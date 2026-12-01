#include "HashTable.h"

HashTable::HashTable(int initialBuckets) : buckets_(nullptr), numBuckets_(8), count_(0) {
    while (numBuckets_ < initialBuckets) numBuckets_ <<= 1;
    buckets_ = new Node*[numBuckets_];
    for (int i = 0; i < numBuckets_; ++i) buckets_[i] = nullptr;
}

HashTable::~HashTable() {
    clear();
    delete[] buckets_;
}

void HashTable::clear() {
    for (int i = 0; i < numBuckets_; ++i) {
        Node* n = buckets_[i];
        while (n) { Node* nx = n->next; delete n; n = nx; }
        buckets_[i] = nullptr;
    }
    count_ = 0;
}

unsigned HashTable::indexFor(int key) const {
    // Knuth multiplicative hash, then fold high bits down: ids that are consecutive
    // integers (typical here) would otherwise land in consecutive buckets.
    unsigned h = static_cast<unsigned>(key) * 2654435761u;
    h ^= h >> 15;
    return h & static_cast<unsigned>(numBuckets_ - 1);
}

bool HashTable::get(int key, int& valueOut) const {
    for (const Node* n = buckets_[indexFor(key)]; n; n = n->next)
        if (n->key == key) { valueOut = n->value; return true; }
    return false;
}

bool HashTable::contains(int key) const {
    int dummy;
    return get(key, dummy);
}

void HashTable::put(int key, int value) {
    unsigned idx = indexFor(key);
    for (Node* n = buckets_[idx]; n; n = n->next)
        if (n->key == key) { n->value = value; return; }   // overwrite: used on every heap swap
    buckets_[idx] = new Node{key, value, buckets_[idx]};    // push-front keeps insert O(1)
    ++count_;
    // Load factor > 0.75 -> double. Keeps chains short, so lookups stay O(1) on average.
    if (count_ * 4 > numBuckets_ * 3) rehash(numBuckets_ * 2);
}

bool HashTable::remove(int key) {
    Node** link = &buckets_[indexFor(key)];   // pointer-to-link avoids a special case for the chain head
    while (*link) {
        if ((*link)->key == key) {
            Node* dead = *link;
            *link = dead->next;
            delete dead;
            --count_;
            return true;
        }
        link = &(*link)->next;
    }
    return false;
}

void HashTable::rehash(int newNumBuckets) {
    Node** old = buckets_;
    int oldN = numBuckets_;
    buckets_ = new Node*[newNumBuckets];
    for (int i = 0; i < newNumBuckets; ++i) buckets_[i] = nullptr;
    numBuckets_ = newNumBuckets;              // indexFor() must see the new size before relinking
    for (int i = 0; i < oldN; ++i) {
        Node* n = old[i];
        while (n) {                           // relink existing nodes; no reallocation of nodes
            Node* nx = n->next;
            unsigned idx = indexFor(n->key);
            n->next = buckets_[idx];
            buckets_[idx] = n;
            n = nx;
        }
    }
    delete[] old;
}
