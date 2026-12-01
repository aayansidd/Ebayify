#include "BidHistoryList.h"

BidHistoryList::BidHistoryList() : head_(nullptr), tail_(nullptr), size_(0) {}

BidHistoryList::~BidHistoryList() {
    while (head_) { Node* nx = head_->next; delete head_; head_ = nx; }
}

void BidHistoryList::append(EventType type, long long time, int bidderID, int otherID,
                            long long amount, long long prevAmount) {
    Node* n = new Node{type, time, bidderID, otherID, amount, prevAmount, nullptr};
    if (tail_) tail_->next = n; else head_ = n;   // empty list: new node is both head and tail
    tail_ = n;                                    // tail pointer is what makes append O(1)
    ++size_;
}

int BidHistoryList::count(EventType type) const {
    int c = 0;
    for (const Node* n = head_; n; n = n->next) if (n->type == type) ++c;
    return c;
}

void BidHistoryList::print(FILE* f) const {
    int i = 1;
    for (const Node* n = head_; n; n = n->next, ++i) {
        fprintf(f, "  #%-2d [t=%lld] ", i, n->time);
        switch (n->type) {
        case EV_CREATED:
            fprintf(f, "CREATED        start price %lld, increment %lld\n", n->amount, n->prevAmount);
            break;
        case EV_BID:
            fprintf(f, "BID            bidder %d, proxy max %lld", n->bidderID, n->amount);
            if (n->prevAmount > 0) fprintf(f, " (raised from %lld)", n->prevAmount);
            fprintf(f, "\n");
            break;
        case EV_LEADER_CHANGE:
            if (n->otherID >= 0) fprintf(f, "LEADER_CHANGE  bidder %d -> ", n->otherID);
            else                 fprintf(f, "LEADER_CHANGE  nobody -> ");
            if (n->bidderID >= 0) fprintf(f, "bidder %d", n->bidderID);
            else                  fprintf(f, "nobody");
            fprintf(f, ", price %lld -> %lld\n", n->prevAmount, n->amount);
            break;
        case EV_PRICE_CHANGE:
            fprintf(f, "PRICE_CHANGE   %lld -> %lld (leader bidder %d)\n", n->prevAmount, n->amount, n->bidderID);
            break;
        case EV_RETRACT:
            fprintf(f, "RETRACT        bidder %d withdrew proxy max %lld\n", n->bidderID, n->amount);
            break;
        case EV_CLOSED:
            if (n->bidderID >= 0) fprintf(f, "CLOSED         winner bidder %d at final price %lld\n", n->bidderID, n->amount);
            else                  fprintf(f, "CLOSED         no bids, no winner\n");
            break;
        }
    }
}
