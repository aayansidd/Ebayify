// BidHistoryList.h -- singly linked list used as an append-only audit log.
// head_ for traversal, tail_ so append is O(1). Nodes are never removed individually,
// so a singly linked list is enough (no back pointers needed).
//
// Field meaning per event type (one node layout keeps the list simple):
//   CREATED       amount = startPrice,  prevAmount = minIncrement
//   BID           bidderID, amount = new proxy max, prevAmount = old max (0 if first bid)
//   LEADER_CHANGE bidderID = new leader (-1 none), otherID = old leader, amount = new price, prevAmount = old price
//   PRICE_CHANGE  bidderID = leader, amount = new price, prevAmount = old price
//   RETRACT       bidderID, amount = the proxy max that was withdrawn
//   CLOSED        bidderID = winner (-1 none), amount = final price
#ifndef BIDHISTORYLIST_H
#define BIDHISTORYLIST_H

#include <cstdio>

enum EventType { EV_CREATED, EV_BID, EV_LEADER_CHANGE, EV_PRICE_CHANGE, EV_RETRACT, EV_CLOSED };

class BidHistoryList {
public:
    BidHistoryList();
    ~BidHistoryList();
    BidHistoryList(const BidHistoryList&) = delete;
    BidHistoryList& operator=(const BidHistoryList&) = delete;

    void append(EventType type, long long time, int bidderID, int otherID,
                long long amount, long long prevAmount);     // O(1)
    int  size() const { return size_; }
    int  count(EventType type) const;                         // O(h)
    void print(FILE* f) const;                                // O(h)

private:
    struct Node {
        EventType type; long long time; int bidderID; int otherID;
        long long amount; long long prevAmount; Node* next;
    };
    Node* head_;
    Node* tail_;
    int   size_;
};

#endif
