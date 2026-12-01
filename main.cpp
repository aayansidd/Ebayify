// main.cpp -- driver for the Proxy Bidding Engine.
//
//   auction            run everything (trace, tests, stress)
//   auction trace      Phase 4 dry trace with internal heap/hash state after each step
//   auction tests      purposeful test table (markdown rows: inputs / expected / actual)
//   auction stress     randomized ops cross-checked against a brute-force reference model
//
// Only <cstdio>/<cstring> are used; the reference model in the stress test uses plain
// fixed-size arrays and linear scans on purpose (it is the "obviously correct" baseline).
#include <cstdio>
#include <cstring>
#include "ProxyAuctionEngine.h"

// ============================================================================
// Shared helpers
// ============================================================================
static void statusStr(const ProxyAuctionEngine& e, int id, char* buf, int n) {
    AuctionStatus s;
    Result r = e.getAuctionStatus(id, s);
    if (r != RES_OK) { snprintf(buf, n, "%s", resultName(r)); return; }
    if (s.open) snprintf(buf, n, "open price=%lld leader=%d bids=%d", s.currentPrice, s.leaderID, s.numBidders);
    else        snprintf(buf, n, "closed winner=%d final=%lld", s.winnerID, s.finalPrice);
}

// ============================================================================
// Part 1: dry trace
// ============================================================================
static void showStep(const ProxyAuctionEngine& e, int auction, const char* what, const char* outcome) {
    char st[128];
    statusStr(e, auction, st, sizeof st);
    printf("\n>> %s\n   result : %s\n   status : %s\n   heap   :\n", what, outcome, st);
    e.dumpHeap(auction, stdout);
    printf("   invariants (heap order + pos[] sync + cached price): %s\n",
           e.selfCheck(auction) ? "OK" : "BROKEN");
}

static void runTrace() {
    printf("==================== DRY TRACE ====================\n");
    printf("Bidders: 1=Alice 2=Bob 3=Carol 4=Dave\n");
    ProxyAuctionEngine e;
    char buf[64];

    Result r1 = e.createAuction(101, "Vintage Camera", 50, 5, 100);
    Result r2 = e.createAuction(102, "Desk Lamp", 20, 2, 60);
    Result r3 = e.createAuction(103, "Guitar", 200, 10, 150);
    printf("\ncreateAuction 101 (start 50, inc 5, end 100) -> %s\n", resultName(r1));
    printf("createAuction 102 (start 20, inc 2, end 60)  -> %s\n", resultName(r2));
    printf("createAuction 103 (start 200, inc 10, end 150) -> %s\n", resultName(r3));
    printf("global MinHeap root = auction 102 (earliest endTime 60)\n");

    showStep(e, 101, "t=10 placeProxyBid(101, Alice, max 80)",  resultName(e.placeProxyBid(101, 1, 80, 10)));
    showStep(e, 101, "t=20 placeProxyBid(101, Bob, max 70)",    resultName(e.placeProxyBid(101, 2, 70, 20)));
    showStep(e, 101, "t=30 placeProxyBid(101, Carol, max 120)", resultName(e.placeProxyBid(101, 3, 120, 30)));
    showStep(e, 101, "t=35 placeProxyBid(101, Bob raises to 100)", resultName(e.placeProxyBid(101, 2, 100, 35)));
    showStep(e, 101, "t=40 placeProxyBid(101, Dave, max 100) -- needs >= 105+5",  resultName(e.placeProxyBid(101, 4, 100, 40)));

    Result rb = e.placeProxyBid(102, 4, 25, 45);
    printf("\n>> t=45 placeProxyBid(102, Dave, max 25) -> %s\n", resultName(rb));

    showStep(e, 101, "retractBid(101, Carol)", resultName(e.retractBid(101, 3)));

    int c1 = e.advanceClockAndClose(60);
    statusStr(e, 102, buf, sizeof buf);
    printf("\n>> advanceClockAndClose(60) -> closed %d auction(s)\n   102: %s\n", c1, buf);
    statusStr(e, 101, buf, sizeof buf);  printf("   101: %s\n", buf);
    statusStr(e, 103, buf, sizeof buf);  printf("   103: %s\n", buf);

    showStep(e, 101, "t=70 placeProxyBid(101, Alice raises to 100 -- ties Bob)",
             resultName(e.placeProxyBid(101, 1, 100, 70)));

    int c2 = e.advanceClockAndClose(100);
    printf("\n>> advanceClockAndClose(100) -> closed %d auction(s)\n", c2);
    statusStr(e, 101, buf, sizeof buf);  printf("   101: %s\n", buf);
    statusStr(e, 103, buf, sizeof buf);  printf("   103: %s\n", buf);

    printf("\n>> t=100 placeProxyBid(101, Dave, max 500) -> %s\n",
           resultName(e.placeProxyBid(101, 4, 500, 100)));

    printf("\n");
    e.printAuctionStatus(101);
    e.viewBidHistory(101);
    printf("\n");
    e.viewBidHistory(102);
}

// ============================================================================
// Part 2: test table
// ============================================================================
static int g_pass = 0, g_total = 0;

static void row(const char* id, const char* kind, const char* input,
                const char* expected, const char* actual, bool ok) {
    ++g_total;
    if (ok) ++g_pass;
    printf("| %s | %s | %s | %s | %s | %s |\n", id, kind, input, expected, actual, ok ? "PASS" : "FAIL");
}

static void runTests() {
    printf("\n==================== TEST TABLE ====================\n");
    printf("| ID | Type | Input | Expected | Actual | Result |\n");
    printf("|---|---|---|---|---|---|\n");
    char act[256];

    { // T1 normal: second-highest + increment
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        Result a = e.placeProxyBid(1, 1, 80, 10);
        Result b = e.placeProxyBid(1, 2, 70, 20);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s, %s; price=%lld leader=%d", resultName(a), resultName(b), s.currentPrice, s.leaderID);
        row("T1", "Normal", "start 50 inc 5; B1 max 80 @10; B2 max 70 @20",
            "OK, OK; price=75 leader=1", act,
            a == RES_OK && b == RES_OK && s.currentPrice == 75 && s.leaderID == 1 && e.selfCheck(1));
    }
    { // T2 price capped by leader max
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 100, 10);
        Result b = e.placeProxyBid(1, 2, 98, 20);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s; price=%lld leader=%d", resultName(b), s.currentPrice, s.leaderID);
        row("T2", "Boundary (cap)", "B1 max 100 @10; B2 max 98 @20 (98+5 > 100)",
            "OK; price=100 leader=1", act, b == RES_OK && s.currentPrice == 100 && s.leaderID == 1);
    }
    { // T3 tie on maxBid: earlier timestamp wins at the tied amount
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 90, 10);
        Result b = e.placeProxyBid(1, 2, 90, 20);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s; price=%lld leader=%d", resultName(b), s.currentPrice, s.leaderID);
        row("T3", "Boundary (tie)", "B1 max 90 @10; B2 max 90 @20",
            "OK; price=90 leader=1 (earlier wins)", act, b == RES_OK && s.currentPrice == 90 && s.leaderID == 1);
    }
    { // T4 exact minimum bid vs one below
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 80, 10);
        e.placeProxyBid(1, 2, 70, 20);                // price 75 -> min next = 80
        Result lo = e.placeProxyBid(1, 3, 79, 30);
        Result ex = e.placeProxyBid(1, 3, 80, 31);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s, %s; price=%lld leader=%d", resultName(lo), resultName(ex), s.currentPrice, s.leaderID);
        row("T4", "Boundary (exact min)", "price 75 inc 5; B3 max 79 @30; B3 max 80 @31",
            "ERR_BELOW_MIN, OK; price=80 leader=1", act,
            lo == RES_BELOW_MIN && ex == RES_OK && s.currentPrice == 80 && s.leaderID == 1);
    }
    { // T5 first bid exactly at startPrice vs one below
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        Result lo = e.placeProxyBid(1, 1, 49, 10);
        Result ex = e.placeProxyBid(1, 1, 50, 11);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s, %s; price=%lld leader=%d", resultName(lo), resultName(ex), s.currentPrice, s.leaderID);
        row("T5", "Boundary (start price)", "start 50; B1 max 49 @10; B1 max 50 @11",
            "ERR_BELOW_MIN, OK; price=50 leader=1", act,
            lo == RES_BELOW_MIN && ex == RES_OK && s.currentPrice == 50 && s.leaderID == 1);
    }
    { // T6 exact endTime boundary for bids and for closing
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        Result in = e.placeProxyBid(1, 1, 60, 99);
        Result out = e.placeProxyBid(1, 2, 70, 100);
        int c99 = e.advanceClockAndClose(99);
        int c100 = e.advanceClockAndClose(100);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s, %s; closed %d then %d; winner=%d final=%lld",
                 resultName(in), resultName(out), c99, c100, s.winnerID, s.finalPrice);
        row("T6", "Boundary (endTime)", "end 100; bid @99; bid @100; advance(99); advance(100)",
            "OK, ERR_EXPIRED; closed 0 then 1; winner=1 final=50", act,
            in == RES_OK && out == RES_EXPIRED && c99 == 0 && c100 == 1 && s.winnerID == 1 && s.finalPrice == 50);
    }
    { // T7 bid on closed auction
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 60, 10);
        e.advanceClockAndClose(100);
        int before = e.historySize(1);
        Result r = e.placeProxyBid(1, 2, 500, 100);
        Result rr = e.retractBid(1, 1);
        snprintf(act, sizeof act, "%s, %s; history %d->%d", resultName(r), resultName(rr), before, e.historySize(1));
        row("T7", "Invalid", "closed auction; bid max 500; retract B1",
            "ERR_CLOSED, ERR_CLOSED; history unchanged", act,
            r == RES_CLOSED && rr == RES_CLOSED && before == e.historySize(1));
    }
    { // T8 non-existent auction
        ProxyAuctionEngine e;
        Result a = e.placeProxyBid(999, 1, 100, 1);
        Result b = e.retractBid(999, 1);
        AuctionStatus s; Result c = e.getAuctionStatus(999, s);
        Result d = e.viewBidHistory(999, stderr);
        snprintf(act, sizeof act, "%s, %s, %s, %s", resultName(a), resultName(b), resultName(c), resultName(d));
        row("T8", "Invalid", "bid/retract/status/history on auction 999",
            "ERR_NO_AUCTION x4", act,
            a == RES_NO_AUCTION && b == RES_NO_AUCTION && c == RES_NO_AUCTION && d == RES_NO_AUCTION);
    }
    { // T9 retract when not bidding
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 80, 10);
        int before = e.historySize(1);
        Result r = e.retractBid(1, 7);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s; leader=%d history %d->%d", resultName(r), s.leaderID, before, e.historySize(1));
        row("T9", "Invalid", "B1 bidding; retractBid(B7)",
            "ERR_NOT_BIDDING; leader=1, history unchanged", act,
            r == RES_NOT_BIDDING && s.leaderID == 1 && before == e.historySize(1) && e.selfCheck(1));
    }
    { // T10 retract leader -> runner-up takes over, price recomputed from new top two
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 80, 10);
        e.placeProxyBid(1, 2, 70, 20);
        e.placeProxyBid(1, 3, 120, 30);              // leader 3 at 85
        Result r = e.retractBid(1, 3);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s; price=%lld leader=%d bids=%d", resultName(r), s.currentPrice, s.leaderID, s.numBidders);
        row("T10", "Normal (retract)", "B1 80, B2 70, B3 120 (leader @85); retract B3",
            "OK; price=75 leader=1 bids=2", act,
            r == RES_OK && s.currentPrice == 75 && s.leaderID == 1 && s.numBidders == 2 && e.selfCheck(1));
    }
    { // T11 retract down to one bidder, then zero
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 80, 10);
        e.placeProxyBid(1, 2, 70, 20);
        e.retractBid(1, 1);
        AuctionStatus s1; e.getAuctionStatus(1, s1);
        e.retractBid(1, 2);
        AuctionStatus s2; e.getAuctionStatus(1, s2);
        int closed = e.advanceClockAndClose(100);
        AuctionStatus s3; e.getAuctionStatus(1, s3);
        snprintf(act, sizeof act, "price=%lld leader=%d; price=%lld leader=%d; closed %d winner=%d",
                 s1.currentPrice, s1.leaderID, s2.currentPrice, s2.leaderID, closed, s3.winnerID);
        row("T11", "Boundary (retract all)", "B1 80, B2 70; retract B1; retract B2; advance(100)",
            "price=50 leader=2; price=50 leader=-1; closed 1 winner=-1", act,
            s1.currentPrice == 50 && s1.leaderID == 2 && s2.currentPrice == 50 && s2.leaderID == -1
            && closed == 1 && s3.winnerID == -1);
    }
    { // T12 existing bidder must raise by >= increment; outbid bidder must clear visible price
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 80, 10);
        e.placeProxyBid(1, 2, 120, 20);              // leader 2 at 85
        Result lower = e.placeProxyBid(1, 2, 110, 30);
        Result tiny = e.placeProxyBid(1, 2, 124, 31);
        Result under = e.placeProxyBid(1, 1, 88, 32);  // own 80+5 ok, but price 85+5=90 not met
        Result ok = e.placeProxyBid(1, 1, 90, 33);
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "%s, %s, %s, %s; price=%lld leader=%d",
                 resultName(lower), resultName(tiny), resultName(under), resultName(ok), s.currentPrice, s.leaderID);
        row("T12", "Invalid (raise rules)", "leader B2 max 120 @85: B2->110, B2->124, B1->88, B1->90",
            "ERR_NOT_A_RAISE, ERR_NOT_A_RAISE, ERR_BELOW_MIN, OK; price=95 leader=2", act,
            lower == RES_NOT_A_RAISE && tiny == RES_NOT_A_RAISE && under == RES_BELOW_MIN && ok == RES_OK
            && s.currentPrice == 95 && s.leaderID == 2);
    }
    { // T13 createAuction validation
        ProxyAuctionEngine e;
        Result a = e.createAuction(1, "A", 50, 5, 100);
        Result dup = e.createAuction(1, "B", 10, 1, 200);
        Result inc0 = e.createAuction(2, "C", 10, 0, 200);
        Result neg = e.createAuction(3, "D", -1, 1, 200);
        e.advanceClockAndClose(50);
        Result past = e.createAuction(4, "E", 10, 1, 50);
        snprintf(act, sizeof act, "%s, %s, %s, %s, %s", resultName(a), resultName(dup), resultName(inc0),
                 resultName(neg), resultName(past));
        row("T13", "Invalid (create)", "create 1; dup 1; inc 0; start -1; endTime==clock",
            "OK, ERR_DUPLICATE_AUCTION, ERR_BAD_ARGS x3", act,
            a == RES_OK && dup == RES_DUPLICATE_AUCTION && inc0 == RES_BAD_ARGS && neg == RES_BAD_ARGS
            && past == RES_BAD_ARGS);
    }
    { // T14 Min-Heap closes exactly the due auctions, in endTime order, leaves the rest open
        ProxyAuctionEngine e;
        long long ends[6] = {500, 120, 300, 120, 90, 700};
        for (int i = 0; i < 6; ++i) e.createAuction(i + 1, "X", 10, 1, ends[i]);
        int c = e.advanceClockAndClose(300);       // due: ids 5(90), 2(120), 4(120), 3(300)
        int open = 0;
        char ids[64] = "";
        for (int i = 1; i <= 6; ++i) {
            AuctionStatus s; e.getAuctionStatus(i, s);
            if (s.open) { char t[8]; snprintf(t, sizeof t, open ? " %d" : "%d", i); strcat(ids, t); ++open; }
        }
        snprintf(act, sizeof act, "closed %d; still open: %s", c, ids);
        row("T14", "Normal (clock)", "ends 500,120,300,120,90,700; advance(300)",
            "closed 4; still open: 1 6", act, c == 4 && open == 2 && strcmp(ids, "1 6") == 0);
    }
    { // T15 time-ordering guards
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 50, 5, 100);
        e.placeProxyBid(1, 1, 60, 40);
        Result stale = e.placeProxyBid(1, 2, 70, 30);
        e.advanceClockAndClose(50);
        Result beforeClock = e.placeProxyBid(1, 2, 70, 45);
        int back = e.advanceClockAndClose(10);
        snprintf(act, sizeof act, "%s, %s, advance returns %d", resultName(stale), resultName(beforeClock), back);
        row("T15", "Invalid (time)", "bid @40; bid @30; advance(50); bid @45; advance(10)",
            "ERR_STALE_TIME, ERR_STALE_TIME, advance returns -1", act,
            stale == RES_STALE_TIME && beforeClock == RES_STALE_TIME && back == -1);
    }
    { // T16 heap/hash sync under many inserts, raises and middle removals
        ProxyAuctionEngine e;
        e.createAuction(1, "A", 1, 1, 100000);
        bool ok = true;
        long long t = 1;
        for (int b = 0; b < 200; ++b) {                            // forces several grow()/rehash()
            AuctionStatus s; e.getAuctionStatus(1, s);
            e.placeProxyBid(1, b, s.currentPrice + 1 + (b * 37) % 50, t++);
            ok = ok && e.selfCheck(1);
        }
        for (int b = 0; b < 200; b += 3) { e.retractBid(1, b); ok = ok && e.selfCheck(1); }
        AuctionStatus s; e.getAuctionStatus(1, s);
        snprintf(act, sizeof act, "invariants %s after every op; bids=%d", ok ? "held" : "BROKEN", s.numBidders);
        row("T16", "Stress (invariant)", "200 bidders then retract every 3rd; selfCheck after each op",
            "invariants held; bids = 200 - retracted", act, ok);
    }

    printf("\nTests passed: %d / %d\n", g_pass, g_total);
}

// ============================================================================
// Part 3: randomized cross-check against a brute-force model
// ============================================================================
namespace ref {
const int MAXA = 20, MAXB = 16;
struct Bid { bool active; long long maxBid, ts, seq; };
struct Auc {
    long long start, inc, end; bool open;
    Bid bids[MAXB];
    int winner; long long finalPrice;
};
Auc A[MAXA];
long long seqCounter = 0;

// (maxBid desc, ts asc, seq asc): identical ordering to MaxHeap::better.
bool better(const Bid& x, const Bid& y) {
    if (x.maxBid != y.maxBid) return x.maxBid > y.maxBid;
    if (x.ts != y.ts) return x.ts < y.ts;
    return x.seq < y.seq;
}
// Linear scan for best and second-best -- the O(n) "unsorted array" alternative.
void state(const Auc& a, int& leader, long long& price, int& n) {
    int best = -1, sec = -1; n = 0;
    for (int b = 0; b < MAXB; ++b) {
        if (!a.bids[b].active) continue;
        ++n;
        if (best < 0 || better(a.bids[b], a.bids[best])) { sec = best; best = b; }
        else if (sec < 0 || better(a.bids[b], a.bids[sec])) sec = b;
    }
    leader = best;
    if (best < 0 || sec < 0) { price = a.start; return; }
    long long c = a.bids[sec].maxBid + a.inc;
    price = c < a.bids[best].maxBid ? c : a.bids[best].maxBid;
}
}

static unsigned long long g_rng = 0x9E3779B97F4A7C15ULL;
static int rnd(int n) {                    // xorshift64*, deterministic across runs
    g_rng ^= g_rng >> 12; g_rng ^= g_rng << 25; g_rng ^= g_rng >> 27;
    return static_cast<int>(((g_rng * 2685821657736338717ULL) >> 33) % static_cast<unsigned long long>(n));
}

static void runStress() {
    printf("\n==================== STRESS (vs brute-force model) ====================\n");
    using namespace ref;
    ProxyAuctionEngine e;
    for (int i = 0; i < MAXA; ++i) {
        Auc& a = A[i];
        a.start = 10 + rnd(50); a.inc = 1 + rnd(5); a.end = 2000 + rnd(25000); a.open = true;
        a.winner = -1; a.finalPrice = 0;
        for (int b = 0; b < MAXB; ++b) a.bids[b].active = false;
        e.createAuction(i, "R", a.start, a.inc, a.end);
    }
    long long t = 1;
    int ops = 0, mismatches = 0, accepted = 0, rejected = 0, retracts = 0, closes = 0;
    for (int it = 0; it < 20000; ++it) {
        t += rnd(3);
        int ai = rnd(MAXA), bi = rnd(MAXB);
        Auc& a = A[ai];
        int roll = rnd(100);
        ++ops;
        if (roll < 75) {                                    // bid
            int leader, n; long long price;
            state(a, leader, price, n);
            long long maxBid = price + rnd(40) - 8;
            if (maxBid < 1) maxBid = 1;
            Result expect;
            if (!a.open) expect = RES_CLOSED;
            else if (t >= a.end) expect = RES_EXPIRED;
            else if (a.bids[bi].active) {
                if (maxBid < a.bids[bi].maxBid + a.inc) expect = RES_NOT_A_RAISE;
                else if (bi != leader && maxBid < price + a.inc) expect = RES_BELOW_MIN;
                else expect = RES_OK;
            } else {
                long long req = (n == 0) ? a.start : price + a.inc;
                expect = (maxBid < req) ? RES_BELOW_MIN : RES_OK;
            }
            Result got = e.placeProxyBid(ai, bi, maxBid, t);
            if (got != expect) ++mismatches;
            if (expect == RES_OK) {
                ++accepted;
                a.bids[bi].active = true; a.bids[bi].maxBid = maxBid; a.bids[bi].ts = t; a.bids[bi].seq = seqCounter++;
            } else ++rejected;
        } else if (roll < 90) {                             // retract
            Result expect = !a.open ? RES_CLOSED : (a.bids[bi].active ? RES_OK : RES_NOT_BIDDING);
            Result got = e.retractBid(ai, bi);
            if (got != expect) ++mismatches;
            if (expect == RES_OK) { a.bids[bi].active = false; ++retracts; }
        } else {                                            // advance clock
            int expectClosed = 0;
            for (int i = 0; i < MAXA; ++i) {
                if (A[i].open && A[i].end <= t) {
                    int l, n; long long p; state(A[i], l, p, n);
                    A[i].open = false; A[i].winner = l; A[i].finalPrice = (l >= 0) ? p : 0;
                    ++expectClosed;
                }
            }
            int got = e.advanceClockAndClose(t);
            if (got != expectClosed) ++mismatches;
            closes += got;
        }
        // Full state comparison for the touched auction after every operation.
        AuctionStatus s; e.getAuctionStatus(ai, s);
        if (!e.selfCheck(ai)) ++mismatches;
        if (a.open) {
            int l, n; long long p; state(a, l, p, n);
            if (!s.open || s.leaderID != l || s.currentPrice != p || s.numBidders != n) ++mismatches;
        } else if (s.open || s.winnerID != a.winner || s.finalPrice != a.finalPrice) ++mismatches;
    }
    printf("ops=%d accepted bids=%d rejected bids=%d retractions=%d auctions closed=%d\n",
           ops, accepted, rejected, retracts, closes);
    printf("mismatches vs reference model: %d  -> %s\n", mismatches, mismatches == 0 ? "PASS" : "FAIL");
    ++g_total; if (mismatches == 0) ++g_pass;
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "all";
    bool all = strcmp(mode, "all") == 0;
    if (all || strcmp(mode, "trace") == 0)  runTrace();
    if (all || strcmp(mode, "tests") == 0)  runTests();
    if (all || strcmp(mode, "stress") == 0) runStress();
    return g_pass == g_total ? 0 : 1;
}
