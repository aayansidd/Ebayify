// ProxyAuctionEngine.h -- eBay-style proxy bidding engine (Idea A).
//
// Per auction:  MaxHeap (+ HashTable bidder->slot inside it) and a BidHistoryList.
// Globally:     HashTable auctionID->slot in the auction array, and a MinHeap of open
//               auctions by endTime.
//
// Pricing rule (n = active bids in the auction):
//   n == 0 : no leader,        price = startPrice
//   n == 1 : leader = that bidder, price = startPrice
//   n >= 2 : price = min(leaderMax, secondMax + minIncrement)   (>= startPrice because every max >= startPrice)
//
// Clock rule: the engine clock only moves via advanceClockAndClose(). A bid must have
// timestamp < endTime (else EXPIRED) and not earlier than the engine clock or the
// auction's last event (else STALE_TIME), which keeps each history chronological.
#ifndef PROXYAUCTIONENGINE_H
#define PROXYAUCTIONENGINE_H

#include <cstdio>
#include "HashTable.h"
#include "MaxHeap.h"
#include "MinHeap.h"
#include "BidHistoryList.h"

enum Result {
    RES_OK,
    RES_BAD_ARGS,
    RES_NO_AUCTION,
    RES_DUPLICATE_AUCTION,
    RES_CLOSED,
    RES_EXPIRED,
    RES_STALE_TIME,
    RES_BELOW_MIN,       // below startPrice (first bid) or below currentPrice + minIncrement
    RES_NOT_A_RAISE,     // existing bidder must raise own max by >= minIncrement
    RES_NOT_BIDDING      // retract by someone with no active bid
};
const char* resultName(Result r);

struct AuctionStatus {
    int       auctionID;
    char      itemName[64];
    bool      open;
    long long startPrice, minIncrement, endTime;
    long long currentPrice;
    int       leaderID;       // -1 if none
    int       numBidders;     // active (non-retracted) proxy bids
    int       winnerID;       // valid when !open; -1 if closed without bids
    long long finalPrice;     // valid when !open
};

class ProxyAuctionEngine {
public:
    ProxyAuctionEngine();
    ~ProxyAuctionEngine();
    ProxyAuctionEngine(const ProxyAuctionEngine&) = delete;
    ProxyAuctionEngine& operator=(const ProxyAuctionEngine&) = delete;

    Result createAuction(int auctionID, const char* itemName, long long startPrice,
                         long long minIncrement, long long endTime);
    Result placeProxyBid(int auctionID, int bidderID, long long maxBid, long long timestamp);
    Result retractBid(int auctionID, int bidderID);
    int    advanceClockAndClose(long long newTime);   // #auctions closed, or -1 if newTime < clock

    Result getAuctionStatus(int auctionID, AuctionStatus& out) const;
    Result printAuctionStatus(int auctionID, FILE* f = stdout) const;
    Result viewBidHistory(int auctionID, FILE* f = stdout) const;

    // Diagnostics used by the demo and tests.
    Result dumpHeap(int auctionID, FILE* f = stdout) const;
    bool   selfCheck(int auctionID) const;            // heap/hash sync + stored price/leader are current
    int    historyCount(int auctionID, EventType t) const;   // -1 if no such auction
    int    historySize(int auctionID) const;                  // -1 if no such auction
    long long clock() const { return now_; }

private:
    struct Auction;                                   // defined in the .cpp
    Auction** auctions_;
    int       numAuctions_;
    int       capAuctions_;
    HashTable index_;                                 // auctionID -> slot in auctions_
    MinHeap   openHeap_;                              // open auctions by endTime
    long long now_;
    long long nextSeq_;

    Auction* findAuction(int auctionID) const;
    long long floorTime(const Auction& a) const;
    static void computeState(const MaxHeap& h, long long startPrice, long long minInc,
                             int& leader, long long& price);
    static void recompute(Auction& a);
    static void logChanges(Auction& a, int oldLeader, long long oldPrice, long long t);
    static void closeAuction(Auction& a);
};

#endif
