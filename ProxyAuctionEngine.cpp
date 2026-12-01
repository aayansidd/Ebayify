#include "ProxyAuctionEngine.h"

namespace {
// Upper bound on any money value so that secondMax + minIncrement can never overflow long long.
const long long MAX_MONEY = 1000000000000000LL;
}

const char* resultName(Result r) {
    switch (r) {
    case RES_OK:                return "OK";
    case RES_BAD_ARGS:          return "ERR_BAD_ARGS";
    case RES_NO_AUCTION:        return "ERR_NO_AUCTION";
    case RES_DUPLICATE_AUCTION: return "ERR_DUPLICATE_AUCTION";
    case RES_CLOSED:            return "ERR_CLOSED";
    case RES_EXPIRED:           return "ERR_EXPIRED";
    case RES_STALE_TIME:        return "ERR_STALE_TIME";
    case RES_BELOW_MIN:         return "ERR_BELOW_MIN";
    case RES_NOT_A_RAISE:       return "ERR_NOT_A_RAISE";
    case RES_NOT_BIDDING:       return "ERR_NOT_BIDDING";
    }
    return "ERR_UNKNOWN";
}

// ---- Auction record --------------------------------------------------------------
struct ProxyAuctionEngine::Auction {
    int       id;
    char      item[64];
    long long startPrice, minInc, endTime;
    bool      open;
    long long currentPrice;      // cached; always equals computeState(bids) (checked by selfCheck)
    int       leaderID;          // cached; -1 if no active bids
    int       winnerID;
    long long finalPrice;
    long long lastTime;          // time of this auction's latest event; history never goes backwards
    MaxHeap         bids;
    BidHistoryList  history;

    Auction(int id_, const char* name, long long sp, long long inc, long long end)
        : id(id_), startPrice(sp), minInc(inc), endTime(end), open(true),
          currentPrice(sp), leaderID(-1), winnerID(-1), finalPrice(0), lastTime(0) {
        snprintf(item, sizeof item, "%s", name ? name : "");
    }
};

ProxyAuctionEngine::ProxyAuctionEngine()
    : auctions_(nullptr), numAuctions_(0), capAuctions_(8), index_(), openHeap_(), now_(0), nextSeq_(0) {
    auctions_ = new Auction*[capAuctions_];
}

ProxyAuctionEngine::~ProxyAuctionEngine() {
    for (int i = 0; i < numAuctions_; ++i) delete auctions_[i];
    delete[] auctions_;
}

ProxyAuctionEngine::Auction* ProxyAuctionEngine::findAuction(int auctionID) const {
    int slot;
    if (!index_.get(auctionID, slot)) return nullptr;
    return auctions_[slot];
}

long long ProxyAuctionEngine::floorTime(const Auction& a) const {
    return a.lastTime > now_ ? a.lastTime : now_;
}

// ---- Pricing ---------------------------------------------------------------------
// Single definition of the proxy rule, shared by recompute() and selfCheck().
// leader price = min(leaderMax, secondMax + minInc), or startPrice when fewer than 2 bids.
// Ties: second.maxBid == leader.maxBid, so secondMax + minInc > leaderMax and the cap
// makes price = leaderMax (the earlier bidder wins at exactly the tied amount).
void ProxyAuctionEngine::computeState(const MaxHeap& h, long long startPrice, long long minInc,
                                      int& leader, long long& price) {
    BidEntry top, sec;
    if (!h.top(top)) { leader = -1; price = startPrice; return; }
    leader = top.bidderID;
    if (!h.second(sec)) { price = startPrice; return; }
    long long cand = sec.maxBid + minInc;
    price = cand < top.maxBid ? cand : top.maxBid;
    if (price < startPrice) price = startPrice;      // defensive; every max >= startPrice already
}

void ProxyAuctionEngine::recompute(Auction& a) {
    computeState(a.bids, a.startPrice, a.minInc, a.leaderID, a.currentPrice);
}

// Called after every accepted bid or retraction. A leader change subsumes the price move
// (the event carries old and new price), otherwise a pure price move is logged separately.
void ProxyAuctionEngine::logChanges(Auction& a, int oldLeader, long long oldPrice, long long t) {
    if (a.leaderID != oldLeader)
        a.history.append(EV_LEADER_CHANGE, t, a.leaderID, oldLeader, a.currentPrice, oldPrice);
    else if (a.currentPrice != oldPrice)
        a.history.append(EV_PRICE_CHANGE, t, a.leaderID, -1, a.currentPrice, oldPrice);
}

void ProxyAuctionEngine::closeAuction(Auction& a) {
    a.open = false;
    if (a.leaderID >= 0) { a.winnerID = a.leaderID; a.finalPrice = a.currentPrice; }
    else                 { a.winnerID = -1;          a.finalPrice = 0; }
    a.lastTime = a.endTime;
    a.history.append(EV_CLOSED, a.endTime, a.winnerID, -1, a.finalPrice, 0);
}

// ---- Operations ------------------------------------------------------------------
Result ProxyAuctionEngine::createAuction(int auctionID, const char* itemName, long long startPrice,
                                         long long minIncrement, long long endTime) {
    if (startPrice < 0 || startPrice > MAX_MONEY || minIncrement <= 0 || minIncrement > MAX_MONEY
        || endTime <= now_)                      // an auction that has already ended makes no sense
        return RES_BAD_ARGS;
    if (findAuction(auctionID)) return RES_DUPLICATE_AUCTION;

    if (numAuctions_ == capAuctions_) {          // amortized O(1) growth; slots (hash values) keep their numbers
        int ncap = capAuctions_ * 2;
        Auction** n = new Auction*[ncap];
        for (int i = 0; i < numAuctions_; ++i) n[i] = auctions_[i];
        delete[] auctions_;
        auctions_ = n;
        capAuctions_ = ncap;
    }
    Auction* a = new Auction(auctionID, itemName, startPrice, minIncrement, endTime);
    a->lastTime = now_;
    index_.put(auctionID, numAuctions_);
    auctions_[numAuctions_++] = a;
    EndEntry e = {endTime, auctionID};
    openHeap_.push(e);
    a->history.append(EV_CREATED, now_, -1, -1, startPrice, minIncrement);
    return RES_OK;
}

Result ProxyAuctionEngine::placeProxyBid(int auctionID, int bidderID, long long maxBid, long long timestamp) {
    // Validate everything BEFORE mutating, so a rejected bid leaves heap, hash and log untouched.
    if (bidderID < 0 || maxBid <= 0 || maxBid > MAX_MONEY) return RES_BAD_ARGS;
    Auction* a = findAuction(auctionID);
    if (!a) return RES_NO_AUCTION;
    if (!a->open) return RES_CLOSED;
    if (timestamp >= a->endTime) return RES_EXPIRED;       // endTime itself is already too late
    if (timestamp < floorTime(*a)) return RES_STALE_TIME;

    BidEntry mine;
    bool hasBid = a->bids.find(bidderID, mine);            // O(1) via the heap's hash table
    if (hasBid) {
        // Proxy ceilings only go up, and by at least one increment (no lowering, no no-op bids).
        if (maxBid < mine.maxBid + a->minInc) return RES_NOT_A_RAISE;
        // An outbid bidder raising must also clear the visible price, exactly like a newcomer.
        // (For the leader ownMax >= currentPrice, so the check above already implies this.)
        if (bidderID != a->leaderID && maxBid < a->currentPrice + a->minInc) return RES_BELOW_MIN;
    } else {
        // A new bidder must at least beat the visible price by one increment; the first
        // bidder only has to meet the start price.
        long long minReq = (a->bids.size() == 0) ? a->startPrice : a->currentPrice + a->minInc;
        if (maxBid < minReq) return RES_BELOW_MIN;
    }

    const int oldLeader = a->leaderID;
    const long long oldPrice = a->currentPrice;
    const long long seq = nextSeq_++;
    if (hasBid) a->bids.increaseKey(bidderID, maxBid, timestamp, seq);
    else        a->bids.insert(BidEntry{bidderID, maxBid, timestamp, seq});

    a->history.append(EV_BID, timestamp, bidderID, -1, maxBid, hasBid ? mine.maxBid : 0);
    a->lastTime = timestamp;
    recompute(*a);                                          // only the top two heap entries matter
    logChanges(*a, oldLeader, oldPrice, timestamp);
    return RES_OK;
}

Result ProxyAuctionEngine::retractBid(int auctionID, int bidderID) {
    Auction* a = findAuction(auctionID);
    if (!a) return RES_NO_AUCTION;
    if (!a->open) return RES_CLOSED;

    const int oldLeader = a->leaderID;
    const long long oldPrice = a->currentPrice;
    BidEntry removed;
    if (!a->bids.remove(bidderID, &removed)) return RES_NOT_BIDDING;   // hash miss: no mutation happened

    // retractBid carries no timestamp, so stamp with the latest time this auction has seen.
    long long t = floorTime(*a);
    a->lastTime = t;
    a->history.append(EV_RETRACT, t, bidderID, -1, removed.maxBid, 0);
    recompute(*a);               // price can fall: the removed bid may have been leader or runner-up
    logChanges(*a, oldLeader, oldPrice, t);
    return RES_OK;
}

int ProxyAuctionEngine::advanceClockAndClose(long long newTime) {
    if (newTime < now_) return -1;             // the clock never runs backwards
    now_ = newTime;
    int closed = 0;
    EndEntry e;
    // Only the heap root is inspected: cost is O((c + 1) log k) for c auctions actually due,
    // independent of how many open auctions are still waiting.
    while (openHeap_.peek(e) && e.endTime <= newTime) {
        openHeap_.pop(e);
        Auction* a = findAuction(e.auctionID);
        if (a && a->open) { closeAuction(*a); ++closed; }
    }
    return closed;
}

// ---- Queries ---------------------------------------------------------------------
Result ProxyAuctionEngine::getAuctionStatus(int auctionID, AuctionStatus& out) const {
    const Auction* a = findAuction(auctionID);
    if (!a) return RES_NO_AUCTION;
    out.auctionID = a->id;
    snprintf(out.itemName, sizeof out.itemName, "%s", a->item);
    out.open = a->open;
    out.startPrice = a->startPrice;
    out.minIncrement = a->minInc;
    out.endTime = a->endTime;
    out.currentPrice = a->currentPrice;
    out.leaderID = a->leaderID;
    out.numBidders = a->bids.size();
    out.winnerID = a->winnerID;
    out.finalPrice = a->finalPrice;
    return RES_OK;
}

Result ProxyAuctionEngine::printAuctionStatus(int auctionID, FILE* f) const {
    AuctionStatus s;
    Result r = getAuctionStatus(auctionID, s);
    if (r != RES_OK) { fprintf(f, "Auction %d: %s\n", auctionID, resultName(r)); return r; }
    fprintf(f, "Auction %d \"%s\" [%s] start=%lld inc=%lld end=%lld\n", s.auctionID, s.itemName,
            s.open ? "OPEN" : "CLOSED", s.startPrice, s.minIncrement, s.endTime);
    if (s.open) {
        if (s.leaderID >= 0) fprintf(f, "  current price %lld, leader bidder %d, %d active bid(s)\n",
                                     s.currentPrice, s.leaderID, s.numBidders);
        else                 fprintf(f, "  no active bids, opening price %lld\n", s.currentPrice);
    } else {
        if (s.winnerID >= 0) fprintf(f, "  WINNER bidder %d, final price %lld\n", s.winnerID, s.finalPrice);
        else                 fprintf(f, "  closed with no winner\n");
    }
    return RES_OK;
}

Result ProxyAuctionEngine::viewBidHistory(int auctionID, FILE* f) const {
    const Auction* a = findAuction(auctionID);
    if (!a) return RES_NO_AUCTION;
    fprintf(f, "History of auction %d \"%s\" (%d events):\n", a->id, a->item, a->history.size());
    a->history.print(f);
    return RES_OK;
}

Result ProxyAuctionEngine::dumpHeap(int auctionID, FILE* f) const {
    const Auction* a = findAuction(auctionID);
    if (!a) return RES_NO_AUCTION;
    a->bids.dump(f);
    return RES_OK;
}

bool ProxyAuctionEngine::selfCheck(int auctionID) const {
    const Auction* a = findAuction(auctionID);
    if (!a) return false;
    if (!a->bids.checkInvariants()) return false;
    if (!openHeap_.checkInvariants()) return false;
    if (!a->open) return true;                  // cached price/leader are frozen into winner/final on close
    int leader; long long price;
    computeState(a->bids, a->startPrice, a->minInc, leader, price);
    return leader == a->leaderID && price == a->currentPrice;
}

int ProxyAuctionEngine::historyCount(int auctionID, EventType t) const {
    const Auction* a = findAuction(auctionID);
    return a ? a->history.count(t) : -1;
}

int ProxyAuctionEngine::historySize(int auctionID) const {
    const Auction* a = findAuction(auctionID);
    return a ? a->history.size() : -1;
}
