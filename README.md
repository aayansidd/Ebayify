# Assignment 2 — Idea A: eBay-Style Proxy Bidding Engine (C++17, no STL containers)

All dry-trace states and test results below were copied from the real program output in
`sample_output.txt`. Running `auction.exe` again reproduces them exactly, because the stress test uses a fixed RNG seed.

## Files

| File | Role |
|---|---|
| `HashTable.h/.cpp` | Separate-chaining hash table, `int -> int`, power-of-two buckets, rehash at load factor 0.75 |
| `MaxHeap.h/.cpp` | Per-auction array max-heap of proxy bids, with an embedded `HashTable` mapping bidderID to heap slot |
| `MinHeap.h/.cpp` | Global array min-heap of open auctions keyed by `(endTime, auctionID)` |
| `BidHistoryList.h/.cpp` | Singly linked list (head and tail pointers) used as an append-only event log |
| `ProxyAuctionEngine.h/.cpp` | Public API, proxy pricing rule, validation, clock |
| `main.cpp` | Dry trace (`trace`), test table (`tests`), randomized cross-check (`stress`) |
| `sample_output.txt` | Captured output of `auction.exe` |

No `std::vector`, `std::list`, `std::map`, `std::unordered_map`, `std::priority_queue` or `std::string` is used anywhere. The only headers used are `<cstdio>` and `<cstring>`.

---

## 1. Goal States & Phase Breakdown

| Phase | Goal state | Achieved by | Completion evidence |
|---|---|---|---|
| **Phase 1: Core data structures** | Four hand-written structures that compile cleanly and can check their own invariants. | `HashTable`, `MaxHeap` (with the I-POS invariant `pos[a[i].bidderID] == i`), `MinHeap`, `BidHistoryList` | Zero warnings under `-Wall -Wextra -Wpedantic`. `MaxHeap::checkInvariants()` and `MinHeap::checkInvariants()` hold after every one of 20,000 random operations (stress test). |
| **Phase 2: Auctions & proxy bidding** | `createAuction` and `placeProxyBid` apply the proxy price rule, the timestamp tie-break and every rejection rule. | `ProxyAuctionEngine::createAuction`, `placeProxyBid`, `computeState` | T1–T5, T12, T13 pass. |
| **Phase 3: Retraction & clock** | `retractBid` removes any bidder in O(log n) and reprices. `advanceClockAndClose` closes exactly the due auctions using only the Min-Heap root. | `MaxHeap::remove` (hash lookup, then swap-with-last and one sift), `advanceClockAndClose` loop on `openHeap_.peek()` | T6, T7, T9, T10, T11, T14, T15 pass. Auction 103 in the dry trace is never touched by either clock advance. |
| **Phase 4: Queries, verification, documentation** | Status and history are viewable. Behaviour is checked against an independent model. The report is backed by real output. | `getAuctionStatus`, `printAuctionStatus`, `viewBidHistory`, `main.cpp` | 16/16 tests pass. The stress run reports 0 mismatches against a brute-force model. This report. |

---

## 2. Problem Definition

**Problem.** Run many concurrent auctions using eBay-style *proxy bidding*. Each bidder submits a secret maximum, and the system bids on their behalf. The visible price is the lowest amount at which the leader still beats everyone else.

**Inputs (API):**

| Operation | Parameters |
|---|---|
| `createAuction` | `auctionID` (int), `itemName` (C string, at most 63 chars stored), `startPrice` (≥ 0), `minIncrement` (> 0), `endTime` (> current clock) |
| `placeProxyBid` | `auctionID`, `bidderID` (≥ 0), `maxBid` (> 0), `timestamp` |
| `retractBid` | `auctionID`, `bidderID` |
| `advanceClockAndClose` | `newTime` (≥ current clock) |
| `getAuctionStatus` / `viewBidHistory` | `auctionID` |

**Outputs.** Every mutating call returns a `Result` code (`OK`, `ERR_NO_AUCTION`, `ERR_CLOSED`, `ERR_EXPIRED`, `ERR_STALE_TIME`, `ERR_BELOW_MIN`, `ERR_NOT_A_RAISE`, `ERR_NOT_BIDDING`, `ERR_DUPLICATE_AUCTION`, `ERR_BAD_ARGS`). `advanceClockAndClose` returns how many auctions it closed, or −1 if time would go backwards. Status returns an `AuctionStatus` struct with open/closed state, current price, leader, active bid count, winner and final price. History prints the chronological event log.

**Requirements and rules:**
1. **Price rule** (n = active bids): if n ≤ 1, price = `startPrice`. If n ≥ 2, price = `min(leaderMax, secondMax + minIncrement)`. Every accepted max is ≥ `startPrice`, so the price never drops below it.
2. **Tie-break:** for equal `maxBid`, the earlier `timestamp` leads. For equal timestamps, the earlier arrival leads (global sequence number). The leader then pays exactly the tied amount.
3. **Minimum bid:** the first bid must be ≥ `startPrice`. Any later new bidder, or an outbid bidder raising, must be ≥ `currentPrice + minIncrement`. The current leader may raise their own maximum, but only by ≥ `minIncrement`. Lowering a maximum is not allowed.
4. **Rejections:** non-existent auction, closed auction, `timestamp ≥ endTime`, timestamp earlier than the clock or the auction's last event, below minimum. A rejected call changes nothing (no heap, hash or log mutation).
5. **Retraction** removes the bidder's whole proxy bid, then recomputes leader and price from the remaining bids and logs the event.
6. **Closing:** `advanceClockAndClose(t)` closes every open auction with `endTime ≤ t`. The winner is the leader at close and pays the current price. An auction with no bids closes without a winner.

**Assumptions and boundaries:**
- Money is an integer amount in minor units (cents), capped at 10^15 so `secondMax + increment` cannot overflow.
- One active proxy bid per bidder per auction. A re-bid is a raise of that bid.
- Time is a logical integer clock. Only `advanceClockAndClose` moves the global clock. Bid timestamps must be non-decreasing within an auction, so each history log stays chronological.
- `retractBid` has no timestamp in the required signature, so the event is stamped with the latest time that auction has seen.
- Single-threaded, in memory, no persistence. Closed auctions remain stored so they can still be queried.
- The increment is a fixed per-auction value. Real eBay uses price-tiered increments.

**Source / adaptation note.** The pricing and tie rules are adapted from eBay's public description of automatic (proxy) bidding: the leader pays one increment above the second-highest maximum, and the earlier bidder wins a tie. Simplifications: a fixed increment per auction, a logical clock, and bid retraction allowed at any time while the auction is open. All data structures and code were written for this assignment.

---

## 3. DSA Selection & Comparison

| Need | Structure chosen | Why it fits |
|---|---|---|
| Leader and runner-up after every change | **Custom Max-Heap** per auction, ordered by `(maxBid desc, timestamp asc, seq asc)` | The leader is `a[0]`. The runner-up must be a child of the root, so it is `max(a[1], a[2])`. Both are read in O(1). Insert and raise cost O(log n). |
| Find a given bidder (raise or retract) | **Hash Table** bidderID → heap index, inside `MaxHeap` | A plain heap can only remove its root. With the index table, an arbitrary bidder is found in O(1) average and removed in O(log n). |
| Find an auction by ID | **Hash Table** auctionID → slot in the auction array | O(1) average lookup for every API call. |
| Close auctions in time order | **Global Min-Heap** of `(endTime, auctionID)` | `advanceClockAndClose` only inspects the root, so auctions that are not due cost nothing. |
| Chronological audit log | **Singly Linked List** with a tail pointer | O(1) append and in-order traversal. Nodes are never removed, so back pointers are unnecessary. |

**Keeping the hash synchronized with the heap (I-POS).** Every exchange of two heap slots goes through `MaxHeap::swapNodes`, which rewrites both bidders' `pos` entries. `siftUp`, `siftDown`, `insert` and `remove` never move entries any other way, so the table can never point at a stale slot. `insert` registers the new slot *before* sifting, so the first swap overwrites it correctly. `remove` swaps the victim into the last slot (fixing both entries), deletes the victim's entry, shrinks the heap, and then runs **one** of siftUp or siftDown. The moved leaf came from an unrelated subtree, so it can violate the heap order in only one direction.

**Comparison with alternatives** (n = active bidders in one auction):

| Structure | Insert bid | Raise bid | Leader + runner-up | Retract arbitrary bidder | Comment |
|---|---|---|---|---|---|
| **Max-Heap + Hash (chosen)** | O(log n) | O(log n) | **O(1)** | O(log n) | Only the top two are needed for pricing, which is exactly what a heap exposes cheaply. |
| Sorted array (by maxBid) | O(n) shift | O(n) shift | O(1) | O(n) find by ID + O(n) shift | Simple, but every bid shifts elements. |
| Unsorted array | O(1) | O(n) find | O(n) scan | O(n) | This is the brute-force reference model in the stress test. |
| Plain (unbalanced) BST by maxBid | O(h) | delete + insert | O(h) | O(h) once found, O(n) to find by ID | Auction bids tend to *increase*, so inserts arrive nearly sorted and the BST degenerates into a chain (h = n). |
| Balanced BST (AVL / red-black) | O(log n) | O(log n) | O(log n) | O(log n) + still needs ID index | Same asymptotics for updates but slower reads of the top two, and far more code to justify in a viva. |
| Scan all auctions on each clock tick (instead of the Min-Heap) | — | — | — | — | O(A) per tick even when nothing closes. The Min-Heap gives O((c+1) log k). |
| Dynamic array for history (instead of the list) | amortized O(1) | — | — | — | Needs occasional O(h) copy on growth. The list never copies, but has worse cache locality. |

**Key benefit.** Pricing needs only the top two bids, and the heap provides them in O(1). With the hash index, every update (new bid, raise, retraction of *any* bidder) costs O(log n).

**Limitation.** The heap is only partially ordered. Listing all bidders in rank order costs O(n log n), and the third-place bidder is not directly available. Hash lookups are O(1) only on average: if many IDs collide, each `swapNodes` call slows down. Memory is never released: closed auctions, heap capacity and history nodes are all kept.

**Realistic improvement: a Doubly Linked List per buyer of auctions they are currently winning.** Keep a hash `bidderID → DLL head`. Each auction stores a pointer to its node in its current leader's list. On a leader change (detected in `logChanges`), unlink the node from the old leader's list in O(1) using its `prev` pointer and push it onto the new leader's list in O(1). The query "what am I currently winning?" then costs O(w), the number of auctions won, instead of O(A). The list must be *doubly* linked because nodes are removed from the middle when someone is outbid. A singly linked list would need an O(w) search to find the predecessor.

---

## 4. Algorithm Steps / Pseudocode

```
better(x, y):                      // strict total order; seq is unique
    if x.maxBid != y.maxBid: return x.maxBid > y.maxBid
    if x.timestamp != y.timestamp: return x.timestamp < y.timestamp
    return x.seq < y.seq

computeState(heap):                // single definition of the price rule
    if heap empty:      leader = -1;          price = startPrice
    elif heap.size==1:  leader = a[0].bidder; price = startPrice
    else:               sec = (size==2 or better(a[1],a[2])) ? a[1] : a[2]
                        leader = a[0].bidder
                        price  = min(a[0].maxBid, sec.maxBid + minInc)

createAuction(id, name, start, inc, end):
    if start<0 or inc<=0 or end<=clock: return ERR_BAD_ARGS
    if index.contains(id): return ERR_DUPLICATE_AUCTION
    append new Auction to array (double capacity if full); index.put(id, slot)
    openHeap.push((end, id)); history.append(CREATED)

placeProxyBid(id, bidder, maxBid, ts):
    validate args; A = index.get(id) else ERR_NO_AUCTION
    if !A.open: ERR_CLOSED;  if ts >= A.end: ERR_EXPIRED
    if ts < max(clock, A.lastTime): ERR_STALE_TIME
    if A.bids.find(bidder) -> mine:                 // O(1) via hash
        if maxBid < mine.maxBid + inc: ERR_NOT_A_RAISE
        if bidder != A.leader and maxBid < A.price + inc: ERR_BELOW_MIN
    else:
        req = (A.bids empty) ? start : A.price + inc
        if maxBid < req: ERR_BELOW_MIN
    -- all checks passed; mutate from here on --
    (oldLeader, oldPrice) = (A.leader, A.price)
    if existing: increaseKey(bidder, maxBid, ts, seq++)   // value only rises -> siftUp
    else:        insert({bidder, maxBid, ts, seq++})      // put pos, then siftUp
    history.append(BID); A.lastTime = ts
    (A.leader, A.price) = computeState(A.bids)
    log LEADER_CHANGE if leader differs, else PRICE_CHANGE if price differs

MaxHeap.remove(bidder):
    idx = pos.get(bidder) else return false
    swapNodes(idx, last)            // updates pos of both entries
    pos.remove(bidder); size--
    if idx < size:
        if idx>0 and better(a[idx], parent): siftUp(idx) else siftDown(idx)

retractBid(id, bidder):
    A = lookup else ERR_NO_AUCTION;  if !A.open: ERR_CLOSED
    (oldLeader, oldPrice) = (A.leader, A.price)
    if !A.bids.remove(bidder): ERR_NOT_BIDDING   // nothing mutated
    t = max(clock, A.lastTime); history.append(RETRACT at t)
    recompute; log leader/price change

advanceClockAndClose(newTime):
    if newTime < clock: return -1
    clock = newTime; closed = 0
    while openHeap not empty and openHeap.peek().endTime <= newTime:
        (end, id) = openHeap.pop(); A = index.get(id)
        A.open = false; A.winner = A.leader; A.final = (leader>=0 ? A.price : 0)
        history.append(CLOSED at end); closed++
    return closed
```

---

## 5. Dry Trace

Scenario (from `auction.exe trace`). Bidders: 1 = Alice, 2 = Bob, 3 = Carol, 4 = Dave.
Auctions: **101** Vintage Camera (start 50, inc 5, end 100), **102** Desk Lamp (start 20, inc 2, end 60), **103** Guitar (start 200, inc 10, end 150).

**Global Min-Heap after the three creates.** Push (100,101) gives `[(100,101)]`. Push (60,102) sifts up past its parent, giving `[(60,102),(100,101)]`. Push (150,103) gives `[(60,102),(100,101),(150,103)]`. The root is 102.

Heap columns show `slot: bidder(max, t)`, and `pos[]` is the hash content. All rows below match the printed `heap` dumps, and `selfCheck` printed `OK` after every step.

| # | Operation | Checks / decision | Heap internals (slot → bidder) and pos[] after | Leader, price | Log appended |
|---|---|---|---|---|---|
| 1 | t=10 bid(101, Alice, 80) | First bid: 80 ≥ start 50, OK. Insert at slot 0, no sift. | `0:Alice(80,10)`; pos{1→0} | Alice, **50** (single bidder, so start price) | BID, LEADER_CHANGE nobody→1 |
| 2 | t=20 bid(101, Bob, 70) | New bidder: req = 50+5 = 55 ≤ 70, OK. Insert at slot 1. Parent Alice(80) is better, so no swap. | `0:Alice(80)`, `1:Bob(70)`; pos{1→0, 2→1} | Alice, min(80, 70+5) = **75** | BID, PRICE_CHANGE 50→75 |
| 3 | t=30 bid(101, Carol, 120) | req = 75+5 = 80 ≤ 120, OK. Put pos{3→2}. siftUp: 120 > parent Alice 80, so `swapNodes(2,0)` rewrites pos{3→0, 1→2}. | `0:Carol(120)`, `1:Bob(70)`, `2:Alice(80)` | runner-up = better(Bob 70, Alice 80) = Alice. Carol, min(120, 85) = **85** | BID, LEADER_CHANGE 1→3, 75→85 |
| 4 | t=35 Bob raises to 100 | Existing bidder: 100 ≥ 70+5. Not the leader: 100 ≥ 85+5. OK. `increaseKey` at slot 1. Parent Carol(120) is better, so it stays. | `0:Carol(120)`, `1:Bob(100,35)`, `2:Alice(80)`; pos unchanged | runner-up = Bob 100. Carol, min(120, 105) = **105** | BID (raised from 70), PRICE_CHANGE 85→105 |
| 5 | t=40 bid(101, Dave, 100) | New bidder: req = 105+5 = 110 > 100, so **ERR_BELOW_MIN**. Rejected before any mutation. | unchanged | Carol, 105 | nothing |
| 6 | t=45 bid(102, Dave, 25) | Auction 102, first bid ≥ 20, OK. | 102: `0:Dave(25)` | Dave, 20 | (102) BID, LEADER_CHANGE |
| 7 | retractBid(101, Carol) | pos[3] = 0. `swapNodes(0, 2)` gives `0:Alice`, `2:Carol`, pos{1→0, 3→2}. `pos.remove(3)`, size = 2. Slot 0: Bob(100) at slot 1 beats Alice(80), so siftDown runs `swapNodes(0,1)` and pos{2→0, 1→1}. Stamped t = 35 (latest time 101 has seen). | `0:Bob(100)`, `1:Alice(80)`; pos{2→0, 1→1} | Bob, min(100, 80+5) = **85** (price falls) | RETRACT, LEADER_CHANGE 3→2, 105→85 |
| 8 | advanceClockAndClose(60) | Root (60,102): 60 ≤ 60, so pop and close 102. `pop` moves (150,103) to the root and siftDown swaps it with (100,101). New root (100,101): 100 > 60, so stop. **Auction 103 is never examined.** | MinHeap `[(100,101),(150,103)]` | 102 closed: winner Dave, final 20 | (102) CLOSED |
| 9 | t=70 Alice raises to 100 | Existing: 100 ≥ 80+5. Not the leader: 100 ≥ 85+5. OK. increaseKey at slot 1. Parent Bob(100, t=35) vs Alice(100, t=70): equal max, Bob's timestamp is earlier, so Bob stays the parent. **Tie broken by timestamp.** | `0:Bob(100,35)`, `1:Alice(100,70)` | Bob, min(100, 100+5) = **100** (capped at the leader's max) | BID (raised from 80), PRICE_CHANGE 85→100 |
| 10 | advanceClockAndClose(100) | Root (100,101): 100 ≤ 100 is the **exact endTime boundary**, so close. New root (150,103) > 100, so stop. | MinHeap `[(150,103)]` | 101 closed: **winner Bob, final 100** | CLOSED |
| 11 | t=100 bid(101, Dave, 500) | `!open`, so **ERR_CLOSED** | — | — | nothing |

Final history of auction 101 (real output):

```
History of auction 101 "Vintage Camera" (14 events):
  #1  [t=0] CREATED        start price 50, increment 5
  #2  [t=10] BID            bidder 1, proxy max 80
  #3  [t=10] LEADER_CHANGE  nobody -> bidder 1, price 50 -> 50
  #4  [t=20] BID            bidder 2, proxy max 70
  #5  [t=20] PRICE_CHANGE   50 -> 75 (leader bidder 1)
  #6  [t=30] BID            bidder 3, proxy max 120
  #7  [t=30] LEADER_CHANGE  bidder 1 -> bidder 3, price 75 -> 85
  #8  [t=35] BID            bidder 2, proxy max 100 (raised from 70)
  #9  [t=35] PRICE_CHANGE   85 -> 105 (leader bidder 3)
  #10 [t=35] RETRACT        bidder 3 withdrew proxy max 120
  #11 [t=35] LEADER_CHANGE  bidder 3 -> bidder 2, price 105 -> 85
  #12 [t=70] BID            bidder 1, proxy max 100 (raised from 80)
  #13 [t=70] PRICE_CHANGE   85 -> 100 (leader bidder 2)
  #14 [t=100] CLOSED         winner bidder 2 at final price 100
```

---

## 6. Test Plan & Results

Each test builds a fresh engine. "Actual" is printed by the program, not typed by hand. To keep the table narrow, "same" and "x4" stand for output identical to Expected; the full text is in `sample_output.txt`. Notation: `B1 max 80 @10` means bidder 1 bids max 80 at timestamp 10.

| ID | Type | Purpose | Input | Expected | Actual | Result |
|---|---|---|---|---|---|---|
| T1 | Normal | Second-highest + increment rule | start 50 inc 5; B1 max 80 @10; B2 max 70 @20 | OK, OK; price=75 leader=1 | OK, OK; price=75 leader=1 | PASS |
| T2 | Boundary | Price capped at leader's max | B1 max 100 @10; B2 max 98 @20 (98+5 > 100) | OK; price=100 leader=1 | OK; price=100 leader=1 | PASS |
| T3 | Boundary | Equal max: earlier timestamp wins | B1 max 90 @10; B2 max 90 @20 | OK; price=90 leader=1 | OK; price=90 leader=1 | PASS |
| T4 | Boundary | Exact minimum (price+inc) vs one below | price 75 inc 5; B3 max 79 @30; B3 max 80 @31 | ERR_BELOW_MIN, OK; price=80 leader=1 | ERR_BELOW_MIN, OK; price=80 leader=1 | PASS |
| T5 | Boundary | First bid exactly at startPrice vs one below | start 50; B1 max 49 @10; B1 max 50 @11 | ERR_BELOW_MIN, OK; price=50 leader=1 | ERR_BELOW_MIN, OK; price=50 leader=1 | PASS |
| T6 | Boundary | Exact endTime: bid at end rejected, close at end | end 100; bid @99; bid @100; advance(99); advance(100) | OK, ERR_EXPIRED; closed 0 then 1; winner=1 final=50 | OK, ERR_EXPIRED; closed 0 then 1; winner=1 final=50 | PASS |
| T7 | Invalid | Bid and retract on closed auction, no side effects | closed auction; bid max 500; retract B1 | ERR_CLOSED, ERR_CLOSED; history unchanged | ERR_CLOSED, ERR_CLOSED; history 4->4 | PASS |
| T8 | Invalid | Non-existent auction, every API | bid/retract/status/history on auction 999 | ERR_NO_AUCTION x4 | ERR_NO_AUCTION x4 | PASS |
| T9 | Invalid | Retract when not bidding | B1 bidding; retractBid(B7) | ERR_NOT_BIDDING; leader=1, history unchanged | ERR_NOT_BIDDING; leader=1 history 3->3 | PASS |
| T10 | Normal | Retract leader, reprice from the new top two | B1 80, B2 70, B3 120 (leader @85); retract B3 | OK; price=75 leader=1 bids=2 | OK; price=75 leader=1 bids=2 | PASS |
| T11 | Boundary | Retract down to 1 and then 0 bids, close with no winner | B1 80, B2 70; retract B1; retract B2; advance(100) | price=50 leader=2; price=50 leader=-1; closed 1 winner=-1 | same | PASS |
| T12 | Invalid | Lowering, raise smaller than increment, outbid bidder below visible price | leader B2 max 120 @85: B2→110, B2→124, B1→88, B1→90 | ERR_NOT_A_RAISE, ERR_NOT_A_RAISE, ERR_BELOW_MIN, OK; price=95 leader=2 | same | PASS |
| T13 | Invalid | createAuction validation | create 1; dup 1; inc 0; start −1; endTime==clock | OK, ERR_DUPLICATE_AUCTION, ERR_BAD_ARGS x3 | same | PASS |
| T14 | Normal | Min-Heap closes only due auctions, including equal endTimes | ends 500,120,300,120,90,700; advance(300) | closed 4; still open: 1 6 | closed 4; still open: 1 6 | PASS |
| T15 | Invalid | Time going backwards | bid @40; bid @30; advance(50); bid @45; advance(10) | ERR_STALE_TIME, ERR_STALE_TIME, −1 | same | PASS |
| T16 | Stress | I-POS heap/hash sync through grow, rehash and middle removals | 200 bidders, then retract every 3rd; `selfCheck` after each op | invariants held | invariants held after every op; bids=133 | PASS |
| S1 | Randomized | Whole engine vs an O(n) brute-force model (unsorted arrays, linear scan) | 20,000 ops over 20 auctions × 16 bidders (fixed seed) | 0 mismatches | 7205 accepted, 7812 rejected, 1556 retractions, 15 closes; **0 mismatches** | PASS |

Program summary line: `Tests passed: 16 / 16`, then the stress result `PASS`. The process exits with code 0.

---

## 7. Time & Space Complexity

Definitions: **n** = active bids in the auction being operated on, **k** = open auctions (Min-Heap size), **A** = total auctions ever created, **h** = history events in an auction, **c** = auctions closed by one `advanceClockAndClose` call.

| Operation | Average / amortized | Worst case | Why |
|---|---|---|---|
| `createAuction` | O(log k) amortized | O(A + log k) | Hash put O(1) average. Array doubling and rehash are O(A) but happen rarely, so they cost O(1) amortized. Min-Heap push O(log k). |
| `placeProxyBid` | O(log n) | O(n log n), or O(n) extra on a heap grow/rehash | Auction lookup O(1). Bidder lookup O(1). `insert`/`increaseKey` sift through ≤ ⌊log₂ n⌋ levels, and each swap performs 2 hash `put`s, O(1) average. Pricing reads `a[0..2]` in O(1). The worst case assumes every bidder ID lands in one bucket, so each `put` costs O(n). |
| `retractBid` | O(log n) | O(n log n) | Hash lookup, one swap, one siftUp **or** siftDown of ≤ log n levels, O(1) repricing. |
| `advanceClockAndClose` | O((c+1) log k) | O((c+1)(log k + A)) | Each due auction costs one pop, O(log k), and one hash lookup. The non-due auctions are never visited, so the cost does not depend on k − c beyond the log factor. |
| `getAuctionStatus` | O(1) | O(A) | One hash lookup plus field copies. |
| `viewBidHistory` | O(h) | O(h) | Linear traversal from head. Append is O(1) thanks to the tail pointer. |
| Leader / runner-up read | O(1) | O(1) | `a[0]` and `max(a[1], a[2])`. |

The worst cases come from hash collisions, which the multiplicative hash plus 0.75 load-factor rehash make unlikely. The heap itself always costs O(log n) per operation in the worst case.

**Space:** O(A + Σ nᵢ + Σ hᵢ + k).
- Each auction stores a heap array whose capacity is < 2 × (peak n), a bidder hash with O(peak n) buckets and nodes, and h history nodes.
- The global structures are the auction pointer array O(A), the auction-ID hash O(A) and the Min-Heap O(k).
- Nothing shrinks. Heap capacity and hash buckets stay at their peak size, and history and closed auctions are kept so they can still be queried.

---

## 8. Evaluation & Compile/Run Instructions

**What works.** Every required operation works. The tie-break is deterministic, all specified invalid cases are rejected without side effects, the Min-Heap close never scans auctions that are not due, and retraction works for the leader, the runner-up or any other bidder. Self-checks (heap order, I-POS sync, cached price = recomputed price) pass after every operation in both the unit tests and the 20,000-operation randomized comparison with a brute-force model.

**Limitations.**
- The increment is fixed per auction, unlike eBay's price-tiered table.
- `retractBid` has no timestamp parameter, so its event is stamped with the auction's latest seen time. In the trace, Carol's retraction shows t=35.
- A retraction removes the whole proxy bid. It does not reinstate the bidder's previous maximum.
- Memory is never reclaimed for closed auctions, and heap and hash capacity never shrink.
- Hash performance depends on key distribution. The worst case is linear.
- Single-threaded with no persistence.

**Realistic improvement.** Add a per-buyer Doubly Linked List of currently-winning auctions, maintained in O(1) on every leader change (see Section 3). Other options are a tiered increment function and a `timestamp` parameter on `retractBid`.

**Build and run** (g++ 14.2 on Windows/MSYS2 was used; any C++17 compiler works):

```
g++ -std=c++17 -Wall -Wextra -Wpedantic -O2 -o auction main.cpp ProxyAuctionEngine.cpp MaxHeap.cpp MinHeap.cpp HashTable.cpp BidHistoryList.cpp

./auction            # everything (on Windows PowerShell: .\auction.exe)
./auction trace      # Phase 4 dry trace with heap/pos[] dumps
./auction tests      # test table (markdown rows)
./auction stress     # randomized cross-check vs brute-force model
```

The build produces zero warnings. The exit code is 0 only if every test and the stress check pass.

**AI / sources / contribution statement (template, fill in honestly):**

> **AI use:** I used [tool name(s), e.g. Claude / Kiro] to [e.g. draft the module skeletons, suggest test cases, review invariants, help word this report]. I reviewed, compiled and ran all code myself, and I can explain every function, invariant and complexity claim.
> **Sources:** eBay Help, "Automatic bidding" (proxy bidding rules). Course notes on heaps and hashing: [details]. [Any other references.]
> **Contribution:** [Name / student ID]: [parts implemented, tested, documented]. [Partner, if any]: [parts].
> **Verification:** All results in Sections 5 and 6 were produced by `auction.exe` on [date] and saved in `sample_output.txt`.
