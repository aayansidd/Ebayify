#include "MaxHeap.h"

// Strict total order: (maxBid desc, timestamp asc, seq asc). Because seq is unique,
// two different entries are never "equal", so sift loops terminate deterministically.
bool MaxHeap::better(const BidEntry& x, const BidEntry& y) {
    if (x.maxBid != y.maxBid) return x.maxBid > y.maxBid;
    if (x.timestamp != y.timestamp) return x.timestamp < y.timestamp;
    return x.seq < y.seq;
}

MaxHeap::MaxHeap() : a_(nullptr), size_(0), cap_(8), pos_() {
    a_ = new BidEntry[cap_];
}

MaxHeap::~MaxHeap() { delete[] a_; }

void MaxHeap::grow() {
    // Slot numbers do not change when we copy into a bigger array, so pos_ stays valid.
    int ncap = cap_ * 2;
    BidEntry* n = new BidEntry[ncap];
    for (int i = 0; i < size_; ++i) n[i] = a_[i];
    delete[] a_;
    a_ = n;
    cap_ = ncap;
}

// The single choke point for moving entries. Updating BOTH positions here (rather than
// inside each sift loop) means I-POS holds after every elementary exchange, so any
// caller that only uses swapNodes() cannot leave the hash pointing at a stale slot.
void MaxHeap::swapNodes(int i, int j) {
    BidEntry t = a_[i];
    a_[i] = a_[j];
    a_[j] = t;
    pos_.put(a_[i].bidderID, i);
    pos_.put(a_[j].bidderID, j);
}

void MaxHeap::siftUp(int i) {
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!better(a_[i], a_[p])) break;     // parent already at least as good: heap order restored
        swapNodes(i, p);
        i = p;
    }
}

void MaxHeap::siftDown(int i) {
    for (;;) {
        int l = 2 * i + 1, r = l + 1, best = i;
        if (l < size_ && better(a_[l], a_[best])) best = l;
        if (r < size_ && better(a_[r], a_[best])) best = r;   // compares against the better of {i, l}
        if (best == i) break;
        swapNodes(i, best);
        i = best;
    }
}

bool MaxHeap::top(BidEntry& out) const {
    if (size_ == 0) return false;
    out = a_[0];
    return true;
}

// In a max-heap the second-best element must be a child of the root (anything deeper
// has a parent that beats it), so no scan is needed.
bool MaxHeap::second(BidEntry& out) const {
    if (size_ < 2) return false;
    out = (size_ == 2 || better(a_[1], a_[2])) ? a_[1] : a_[2];
    return true;
}

bool MaxHeap::find(int bidderID, BidEntry& out) const {
    int idx;
    if (!pos_.get(bidderID, idx)) return false;
    out = a_[idx];
    return true;
}

bool MaxHeap::insert(const BidEntry& e) {
    if (pos_.contains(e.bidderID)) return false;   // one active proxy bid per bidder
    if (size_ == cap_) grow();
    a_[size_] = e;
    pos_.put(e.bidderID, size_);                   // register slot BEFORE sifting so swaps can overwrite it
    ++size_;
    siftUp(size_ - 1);
    return true;
}

// A proxy raise strictly increases maxBid, which makes the entry strictly "better"
// regardless of timestamp. Only ancestors can now be worse than it, so siftUp suffices.
bool MaxHeap::increaseKey(int bidderID, long long newMax, long long newTs, long long newSeq) {
    int idx;
    if (!pos_.get(bidderID, idx)) return false;
    if (newMax <= a_[idx].maxBid) return false;
    a_[idx].maxBid = newMax;
    a_[idx].timestamp = newTs;
    a_[idx].seq = newSeq;
    siftUp(idx);
    return true;
}

bool MaxHeap::remove(int bidderID, BidEntry* removed) {
    int idx;
    if (!pos_.get(bidderID, idx)) return false;
    if (removed) *removed = a_[idx];
    int last = size_ - 1;
    if (idx != last) swapNodes(idx, last);   // park the victim in the last slot; swap fixes both pos entries
    pos_.remove(bidderID);                   // victim now sits at 'last'; drop it from the table
    --size_;
    if (idx < size_) {
        // The element moved into idx came from an unrelated subtree (the last leaf), so it
        // may be better than its new parent (needs siftUp) OR worse than its new children
        // (needs siftDown) -- never both. Decide which, instead of running both blindly.
        if (idx > 0 && better(a_[idx], a_[(idx - 1) / 2])) siftUp(idx);
        else siftDown(idx);
    }
    return true;
}

bool MaxHeap::checkInvariants() const {
    if (pos_.size() != size_) return false;
    for (int i = 0; i < size_; ++i) {
        int p;
        if (!pos_.get(a_[i].bidderID, p) || p != i) return false;          // I-POS
        if (i > 0 && better(a_[i], a_[(i - 1) / 2])) return false;         // heap order
    }
    return true;
}

void MaxHeap::dump(FILE* f) const {
    for (int i = 0; i < size_; ++i) {
        int p = -1;
        pos_.get(a_[i].bidderID, p);
        fprintf(f, "      slot[%d] bidder=%d max=%lld t=%lld   pos[%d]=%d\n",
                i, a_[i].bidderID, a_[i].maxBid, a_[i].timestamp, a_[i].bidderID, p);
    }
    if (size_ == 0) fprintf(f, "      (heap empty)\n");
}
