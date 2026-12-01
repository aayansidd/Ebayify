// MinHeap.h -- global array-based min-heap of OPEN auctions keyed by endTime.
// advanceClockAndClose only ever touches the root, so closed/unexpired-later auctions
// are never scanned. Ties on endTime are broken by auctionID for determinism.
#ifndef MINHEAP_H
#define MINHEAP_H

struct EndEntry {
    long long endTime;
    int       auctionID;
};

class MinHeap {
public:
    MinHeap();
    ~MinHeap();
    MinHeap(const MinHeap&) = delete;
    MinHeap& operator=(const MinHeap&) = delete;

    int  size() const { return size_; }
    bool peek(EndEntry& out) const;      // earliest-ending auction, O(1)
    void push(const EndEntry& e);        // O(log k)
    bool pop(EndEntry& out);             // O(log k)
    bool checkInvariants() const;

private:
    EndEntry* a_;
    int       size_;
    int       cap_;
    static bool less(const EndEntry& x, const EndEntry& y);
    void siftUp(int i);
    void siftDown(int i);
    void grow();
};

#endif
