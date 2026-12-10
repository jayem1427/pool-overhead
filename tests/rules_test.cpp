// Tests for src\rules.hpp: the rack and the 9-ball ruling. No game needed. Run with tests\run.cmd.

#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/rules.hpp"

using namespace nb;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        g_checks++;                                                 \
        if (!(c)) {                                                 \
            g_fail++;                                               \
            printf("FAIL line %d: %s\n", __LINE__, #c);             \
        }                                                           \
    } while (0)

static RawEvent emptyEvent() {
    RawEvent e;
    memset(&e, 0, sizeof(e));
    for (int j = 0; j < 4; j++) e.type[j] = -1;
    return e;
}
static void put(RawEvent& e, int slot, int type, int other) {
    e.type[slot] = type;
    e.vel[slot][3] = std::bit_cast<float>(static_cast<int32_t>(other));
}

struct Shot {
    std::vector<RawEvent> rec[kBalls];
    Shot(int frames) {
        for (auto& r : rec) r.assign(frames, emptyEvent());
    }
    ShotFacts facts() const {
        ShotFacts f;
        scanCueBall(rec[0].data(), static_cast<int>(rec[0].size()), f);
        for (int b = 0; b < kBalls; b++) scanBall(b, rec[b].data(), static_cast<int>(rec[b].size()), f);
        return f;
    }
};

static TableState nineBallTable() {
    TableState t;
    for (int i = 0; i < kBalls; i++) {
        t.on[i] = i <= 9;
        t.pocket[i] = -1;
    }
    return t;
}

int main() {
    Roles plain, swap;
    swap.swap89 = true;

    // --- the rack ---
    {
        int order[7] = {2, 3, 4, 5, 6, 7, 8};
        RackPlan p;
        CHECK(makeRack(plain, order, p));
        CHECK(p.pos[1].x == 0.0f && p.pos[1].y == kFootY);
        CHECK(p.pos[9].x == 0.0f && std::fabs(p.pos[9].y - (kFootY - 2 * kRowStep)) < 1e-6f);
        for (int s = 1; s <= 9; s++) {
            CHECK(!p.parked[s]);
            CHECK(onBed(p.pos[s].x, p.pos[s].y));
            for (int t = s + 1; t <= 9; t++) {
                float d = std::hypot(p.pos[s].x - p.pos[t].x, p.pos[s].y - p.pos[t].y);
                CHECK(d > kBallD - 0.0002f);  // no two balls overlap
            }
        }
        // each ball of the diamond touches a neighbour
        for (int s = 1; s <= 9; s++) {
            float nearest = 9.0f;
            for (int t = 1; t <= 9; t++)
                if (t != s) nearest = std::fmin(nearest, std::hypot(p.pos[s].x - p.pos[t].x, p.pos[s].y - p.pos[t].y));
            CHECK(nearest < kBallD + 0.0005f);
        }
        for (int s = 10; s < kBalls; s++) {
            CHECK(p.parked[s]);
            CHECK(!onBed(p.pos[s].x, p.pos[s].y));
        }
        int bad[7] = {2, 3, 4, 5, 6, 7, 7};
        CHECK(!makeRack(plain, bad, p));
        int bad2[7] = {1, 3, 4, 5, 6, 7, 8};
        CHECK(!makeRack(plain, bad2, p));
        // with the swap, the game's slot 8 stands in the middle and slot 9 in a free place
        CHECK(makeRack(swap, order, p));
        CHECK(p.pos[8].x == 0.0f && std::fabs(p.pos[8].y - (kFootY - 2 * kRowStep)) < 1e-6f);
        CHECK(p.pos[9].x == kDiamond[8].x && p.pos[9].y == kDiamond[8].y);
        CHECK(swap.roleOf(8) == 9 && swap.roleOf(9) == 8 && swap.slotOf(9) == 8 && swap.roleOf(10) == 0 && swap.roleOf(0) == 0);
    }
    // the game's own rack and the diamond agree on the foot spot; every default place is on the bed
    CHECK(kDefaultRack[1].x == kDiamond[0].x && kDefaultRack[1].y == kDiamond[0].y);
    for (int i = 0; i < kBalls; i++) CHECK(onBed(kDefaultRack[i].x, kDefaultRack[i].y));
    for (int i = 0; i < 6; i++) CHECK(!onBed(kPocket[i].x, kPocket[i].y) || i < 4);
    CHECK(!onBed(kParkA.x, kParkA.y) && !onBed(kParkB.x, kParkB.y));

    // --- rulings ---
    TableState before = nineBallTable();
    {   // legal: the 1 first, a cushion later, nothing down
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        put(s.rec[1][30], 0, kEvCushion, 0);
        Ruling r = rule(plain, before, before, s.facts());
        CHECK(r.valid && !r.foul && !r.keepsTurn && !r.win && r.lowest == 1 && r.firstRole == 1 && r.nextLowest == 1);
    }
    {   // foul: the 1 first, nothing reaches a cushion
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        put(s.rec[0][5], 0, kEvCushion, 0);  // a cushion BEFORE the contact does not count
        Ruling r = rule(plain, before, before, s.facts());
        CHECK(r.foul && r.noRail && !r.scratch && !r.wrongBall && !r.noHit);
    }
    {   // the cue ball's cushion in the contact frame, after the contact, counts
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        put(s.rec[0][10], 1, kEvCushion, 0);
        CHECK(!rule(plain, before, before, s.facts()).foul);
    }
    {   // ... before it in the same frame, does not
        Shot s(50);
        put(s.rec[0][10], 0, kEvCushion, 0);
        put(s.rec[0][10], 1, kEvBall, 1);
        CHECK(rule(plain, before, before, s.facts()).noRail);
    }
    {   // foul: no ball hit
        Shot s(50);
        put(s.rec[0][10], 0, kEvCushion, 0);
        Ruling r = rule(plain, before, before, s.facts());
        CHECK(r.foul && r.noHit && !r.noRail && !r.wrongBall);
    }
    {   // foul: wrong ball first, even with a ball down; the turn is not kept
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 3);
        put(s.rec[3][40], 0, kEvPocket, 2);
        TableState after = before;
        after.on[3] = false;
        after.pocket[3] = 2;
        Ruling r = rule(plain, before, after, s.facts());
        CHECK(r.foul && r.wrongBall && r.firstRole == 3 && !r.keepsTurn && r.nPocketed == 1 && r.pocketed[0] == 3 && r.nextLowest == 1);
    }
    {   // legal: the 1 first, the 5 goes down: keeps the table
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        put(s.rec[5][40], 0, kEvPocket, 2);
        TableState after = before;
        after.on[5] = false;
        after.pocket[5] = 2;
        Ruling r = rule(plain, before, after, s.facts());
        CHECK(!r.foul && r.keepsTurn && !r.win && r.nextLowest == 1);
    }
    {   // win: a combination, the 1 first and the 9 down
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        TableState after = before;
        after.on[9] = false;
        after.pocket[9] = 4;
        Ruling r = rule(plain, before, after, s.facts());
        CHECK(r.win && !r.foul && r.nineDown && !r.respotNine && r.nextLowest == 0);
    }
    {   // the 9 down with a scratch: foul, the 9 comes back; the game has already put the cue ball back
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        put(s.rec[0][45], 0, kEvPocket, 1);
        TableState after = before;
        after.on[9] = false;
        after.pocket[9] = 4;
        Ruling r = rule(plain, before, after, s.facts());
        CHECK(r.foul && r.scratch && !r.win && r.respotNine && r.nextLowest == 1);
    }
    {   // scratch seen from the state only
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        put(s.rec[1][20], 0, kEvCushion, 0);
        TableState after = before;
        after.on[0] = false;
        CHECK(rule(plain, before, after, s.facts()).scratch);
    }
    {   // the 9 down after hitting the 9 first while the 1 is up: foul, respot
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 9);
        TableState after = before;
        after.on[9] = false;
        Ruling r = rule(plain, before, after, s.facts());
        CHECK(r.foul && r.wrongBall && r.respotNine && !r.win);
    }
    {   // later in the game: 1..4 are down, the 5 is on
        TableState b2 = before;
        for (int i = 1; i <= 4; i++) b2.on[i] = false;
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 5);
        put(s.rec[5][20], 0, kEvCushion, 0);
        Ruling r = rule(plain, b2, b2, s.facts());
        CHECK(!r.foul && r.lowest == 5 && r.nextLowest == 5);
        Shot s2(50);
        put(s2.rec[0][10], 0, kEvBall, 6);
        put(s2.rec[6][20], 0, kEvCushion, 0);
        CHECK(rule(plain, b2, b2, s2.facts()).wrongBall);
    }
    {   // a ball that is not in the game hit first (a parked ball came back): wrong ball
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 12);
        put(s.rec[12][20], 0, kEvCushion, 0);
        Ruling r = rule(plain, before, before, s.facts());
        CHECK(r.foul && r.wrongBall && r.firstRole == 0);
    }
    {   // an "other" that is not a ball slot is not taken as a contact
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 77);
        CHECK(rule(plain, before, before, s.facts()).noHit);
    }
    {   // swap: slot 8 is the 9. Slot 8 down on a legal shot wins; slot 9 down is just the 8
        Shot s(50);
        put(s.rec[0][10], 0, kEvBall, 1);
        TableState after = before;
        after.on[8] = false;
        CHECK(rule(swap, before, after, s.facts()).win);
        after = before;
        after.on[9] = false;
        Ruling r = rule(swap, before, after, s.facts());
        CHECK(!r.win && r.keepsTurn && r.pocketed[0] == 8);
    }
    {   // nothing of the 9-ball game on the table: no ruling
        TableState none;
        for (int i = 0; i < kBalls; i++) none.pocket[i] = -1;
        none.on[0] = true;
        Shot s(5);
        CHECK(!rule(plain, none, none, s.facts()).valid);
    }

    // --- the respot ---
    {
        XY spot;
        CHECK(findSpot(nullptr, 0, spot) && spot.x == 0.0f && spot.y == kFootY);
        XY onSpot[1] = {{0.0f, kFootY}};
        CHECK(findSpot(onSpot, 1, spot));
        CHECK(spot.y < kFootY - kBallD && spot.y > kFootY - kBallD - 0.003f && spot.x == 0.0f);
        XY off[1] = {{0.2f, kFootY}};
        CHECK(findSpot(off, 1, spot) && spot.y == kFootY);
        // the whole string behind the spot is full: it goes in front of it
        std::vector<XY> wall;
        for (float y = kFootY; y > -kHalfL; y -= 0.05f) wall.push_back(XY{0.0f, y});
        CHECK(findSpot(wall.data(), static_cast<int>(wall.size()), spot));
        CHECK(spot.y > kFootY + kBallD);
        CHECK(onBed(spot.x, spot.y));
    }

    // --- keeping the cue ball ---
    {
        Ruling legal;
        legal.valid = true;
        Ruling foul = legal;
        foul.foul = true;
        Ruling won = legal;
        won.win = true;
        Ruling invalid;
        CHECK(keepCueAfter(legal, true));
        CHECK(!keepCueAfter(legal, false));
        CHECK(!keepCueAfter(foul, true));
        CHECK(!keepCueAfter(won, true));
        CHECK(!keepCueAfter(invalid, true));
        XY rest{-0.3f, -0.8f};
        CHECK(!cueMoved(rest, true, -0.3f, -0.8f));
        CHECK(!cueMoved(rest, true, -0.305f, -0.8f));
        CHECK(cueMoved(rest, true, 0.0f, 0.646f));
        CHECK(cueMoved(rest, false, -0.3f, -0.8f));
        CHECK(cueBack(rest, true, -0.301f, -0.8f));
        CHECK(!cueBack(rest, true, -0.31f, -0.8f));
        CHECK(!cueBack(rest, false, -0.3f, -0.8f));
        XY others[2] = {{0.0f, 0.0f}, {-0.3f, -0.72f}};
        CHECK(cueSpotFree(others, 2, rest));
        CHECK(!cueSpotFree(others, 2, XY{-0.3f, -0.75f}));
        CHECK(cueSpotFree(nullptr, 0, rest));
    }

    // The cue heading convention, against four shots of the 1.2.1 session (first-tick movement).
    {
        auto near = [](float a, float b, float tol) { return headingGap(a, b) <= tol; };
        CHECK(near(headingFor(0.002f, -0.235f), 90.437f, 1.0f));
        CHECK(near(headingFor(-0.050f, -0.083f), 58.918f, 1.0f));
        CHECK(near(headingFor(-0.090f, 0.219f), -67.669f, 1.0f));
        CHECK(near(headingFor(0.092f, -0.127f), -233.929f, 1.0f));
        XY d = travelOf(90.437f);
        CHECK(std::fabs(d.x) < 0.02f && d.y < -0.99f);
        CHECK(normDeg(540.0f) == 180.0f);
        CHECK(normDeg(-180.0f) == 180.0f);
        CHECK(std::fabs(normDeg(-233.929f) - 126.071f) < 0.001f);
        CHECK(headingGap(179.0f, -179.0f) < 2.01f);
        CHECK(segDist(XY{0, 0}, XY{1, 0}, XY{0.5f, 0.2f}) > 0.199f && segDist(XY{0, 0}, XY{1, 0}, XY{0.5f, 0.2f}) < 0.201f);
        CHECK(segDist(XY{0, 0}, XY{1, 0}, XY{2, 0}) > 0.999f);
    }

    // The opponent's 9-ball shot: aimed at the lowest ball.
    {
        XY balls[kBalls] = {};
        bool on[kBalls] = {};
        // Cue ball on the head spot, the 1 straight down the table on the foot spot: a straight hit.
        balls[0] = {0.0f, 0.6465f};
        balls[1] = {0.0f, -0.6465f};
        on[0] = on[1] = true;
        AimPlan p = planShot(balls, on, 1);
        CHECK(p.ok && p.target == 1);
        CHECK(firstContact(balls, on, p.heading) == 1);
        CHECK(p.power >= 1.7f && p.power <= 4.2f);
        // A ball near the corner pocket 2 (+0.645,-1.261), the cue ball straight behind it: that pocket, no cut.
        balls[1] = {0.5f, -1.0f};
        balls[0] = {0.2f, -0.46f};
        p = planShot(balls, on, 1);
        CHECK(p.ok && p.pocket == 2);
        CHECK(p.cut < 5.0f);
        CHECK(firstContact(balls, on, p.heading) == 1);
        // The 8 in front of the 1: the ghost-ball paths are blocked, the plan still hits the 1 first if it can.
        balls[0] = {0.0f, 0.6f};
        balls[1] = {0.0f, -0.6f};
        balls[8] = {0.0f, 0.0f};
        on[8] = true;
        p = planShot(balls, on, 1);
        CHECK(p.ok);
        CHECK(p.pocket == -1);  // every pocket path from here crosses the 8
        // The 8 a little to one side: a ghost-ball shot that reaches the 1 first.
        balls[8] = {0.3f, 0.0f};
        p = planShot(balls, on, 1);
        CHECK(p.ok && p.pocket >= 0);
        CHECK(firstContact(balls, on, p.heading) == 1);
        // Nothing to plan for: a target not on the table, the cue ball off.
        CHECK(!planShot(balls, on, 2).ok);
        on[0] = false;
        CHECK(!planShot(balls, on, 1).ok);
        // Whose shot: the cue-active rise.
        CHECK(playersShot(true) && !playersShot(false));
    }

    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
