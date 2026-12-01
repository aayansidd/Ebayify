// MaxHeap.h -- array-based binary max-heap of proxy bids for ONE auction.
//
// Priority ("better"): larger maxBid first; equal maxBid -> earlier timestamp;
// equal timestamp -> smaller seq (arrival order). seq is unique, so the order is total.
//
// KEY INVARIANT (I-POS): for every i in [0, size): pos_[a_[i].bidderID] == i.
// swapNodes() is the ONLY place two heap slots exchange contents, and it updates
// both hash entries, so siftUp / siftDown / remove cannot desynchronize the table.
#ifndef MAXHEAP_H
#define MAXHEAP_H

#include <cstdio>
#include "HashTable.h"

struct BidEntry {
    int       bidderID;
    long long maxBid;      // the bidder's secret proxy ceiling
    long long timestamp;   // when this maxBid was placed
    long long seq;         // global arrival counter (final tie-breaker)
};

class MaxHeap {
public:
    MaxHeap();
    ~MaxHeap();
    MaxHeap(const MaxHeap&) = delete;
    MaxHeap& operator=(const MaxHeap&) = delete;

    int  size() const  { return size_; }
    bool top(BidEntry& out) const;                  // highest bid           O(1)
    bool second(BidEntry& out) const;               // second-highest bid    O(1): it is a child of the root
    bool find(int bidderID, BidEntry& out) const;   // via hash              O(1) avg
    bool insert(const BidEntry& e);                 // false if bidder already present
    bool increaseKey(int bidderID, long long newMax, long long newTs, long long newSeq);
    bool remove(int bidderID, BidEntry* removed = nullptr);

    bool checkInvariants() const;                   // heap order + I-POS + size agreement (tests)
    void dump(FILE* f) const;                       // prints array slots with pos[] cross-check

private:
    BidEntry*  a_;
    int        size_;
    int        cap_;
    HashTable  pos_;                                // bidderID -> index in a_

    static bool better(const BidEntry& x, const BidEntry& y);
    void swapNodes(int i, int j);
    void siftUp(int i);
    void siftDown(int i);
    void grow();
};

#endif
