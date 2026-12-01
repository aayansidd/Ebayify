#include "MinHeap.h"

bool MinHeap::less(const EndEntry& x, const EndEntry& y) {
    if (x.endTime != y.endTime) return x.endTime < y.endTime;
    return x.auctionID < y.auctionID;
}

MinHeap::MinHeap() : a_(nullptr), size_(0), cap_(8) { a_ = new EndEntry[cap_]; }
MinHeap::~MinHeap() { delete[] a_; }

void MinHeap::grow() {
    int ncap = cap_ * 2;
    EndEntry* n = new EndEntry[ncap];
    for (int i = 0; i < size_; ++i) n[i] = a_[i];
    delete[] a_;
    a_ = n;
    cap_ = ncap;
}

void MinHeap::siftUp(int i) {
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!less(a_[i], a_[p])) break;
        EndEntry t = a_[i]; a_[i] = a_[p]; a_[p] = t;
        i = p;
    }
}

void MinHeap::siftDown(int i) {
    for (;;) {
        int l = 2 * i + 1, r = l + 1, best = i;
        if (l < size_ && less(a_[l], a_[best])) best = l;
        if (r < size_ && less(a_[r], a_[best])) best = r;
        if (best == i) break;
        EndEntry t = a_[i]; a_[i] = a_[best]; a_[best] = t;
        i = best;
    }
}

bool MinHeap::peek(EndEntry& out) const {
    if (size_ == 0) return false;
    out = a_[0];
    return true;
}

void MinHeap::push(const EndEntry& e) {
    if (size_ == cap_) grow();
    a_[size_++] = e;
    siftUp(size_ - 1);
}

bool MinHeap::pop(EndEntry& out) {
    if (size_ == 0) return false;
    out = a_[0];
    a_[0] = a_[--size_];       // move last leaf to root, then restore order downward
    if (size_ > 0) siftDown(0);
    return true;
}

bool MinHeap::checkInvariants() const {
    for (int i = 1; i < size_; ++i)
        if (less(a_[i], a_[(i - 1) / 2])) return false;
    return true;
}
