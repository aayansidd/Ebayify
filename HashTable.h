// HashTable.h -- separate-chaining hash table, int key -> int value.
// The engine uses it twice:
//   (1) global:       auctionID -> index into the engine's auction array
//   (2) per auction:  bidderID  -> current index of that bidder in the Max-Heap array
// Raw node chains and a raw bucket array only; no STL.
#ifndef HASHTABLE_H
#define HASHTABLE_H

class HashTable {
public:
    explicit HashTable(int initialBuckets = 8);
    ~HashTable();
    HashTable(const HashTable&) = delete;
    HashTable& operator=(const HashTable&) = delete;

    void put(int key, int value);        // insert, or overwrite if key exists
    bool get(int key, int& valueOut) const;
    bool contains(int key) const;
    bool remove(int key);
    int  size() const { return count_; }
    void clear();

private:
    struct Node { int key; int value; Node* next; };
    Node**   buckets_;
    int      numBuckets_;                // always a power of two (mask instead of modulo)
    int      count_;
    unsigned indexFor(int key) const;
    void     rehash(int newNumBuckets);
};

#endif
