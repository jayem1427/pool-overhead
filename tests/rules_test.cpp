// Tests for src\rules.hpp: the rack and the 9-ball ruling. No game needed. Run with tests\run.cmd.

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/aim.hpp"
#include "../src/bytecode.hpp"
#include "../src/intercept.hpp"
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

    // ---- aim.hpp: kicks and the order of choice ----
    auto nearf = [](float a, float b, float tol) { return std::fabs(a - b) <= tol; };
    // Mirror points across each cushion line, and mirroring twice is the identity.
    {
        XY p{0.2f, 0.3f};
        CHECK(nearf(mirrorAcross(p, 0).x, 2 * kCushX - 0.2f, 1e-5f) && mirrorAcross(p, 0).y == 0.3f);
        CHECK(nearf(mirrorAcross(p, 1).x, -2 * kCushX - 0.2f, 1e-5f) && mirrorAcross(p, 1).y == 0.3f);
        CHECK(mirrorAcross(p, 2).x == 0.2f && nearf(mirrorAcross(p, 2).y, 2 * kCushY - 0.3f, 1e-5f));
        CHECK(mirrorAcross(p, 3).x == 0.2f && nearf(mirrorAcross(p, 3).y, -2 * kCushY - 0.3f, 1e-5f));
        for (int r = 0; r < 4; r++) {
            XY q = mirrorAcross(mirrorAcross(p, r), r);
            CHECK(nearf(q.x, p.x, 1e-5f) && nearf(q.y, p.y, 1e-5f));
        }
        // a point on the line is its own mirror
        XY onLine{kCushX, 0.4f};
        CHECK(nearf(mirrorAcross(onLine, 0).x, kCushX, 1e-5f));
    }
    // Pocket mouths on the cushion lines.
    {
        CHECK(onCushion(XY{kCushX, 0.5f}, 0));
        CHECK(!onCushion(XY{kCushX, 0.05f}, 0));             // side pocket
        CHECK(!onCushion(XY{-kCushX, -1.15f}, 1));           // corner
        CHECK(onCushion(XY{0.0f, kCushY}, 2));
        CHECK(!onCushion(XY{0.52f, -kCushY}, 3));            // corner
    }
    // The trace: a bounce off the +x cushion reaches a ball at the mirrored aim; a pocket mouth stops it.
    {
        XY balls[kBalls] = {};
        bool on[kBalls] = {};
        balls[0] = {0.2f, 0.8f};
        balls[3] = {0.2f, -0.4f};
        on[0] = on[3] = true;
        XY m = mirrorAcross(balls[3], 0);
        float h = headingFor(m.x - balls[0].x, m.y - balls[0].y);
        Trace t = traceShot(balls, on, h, 1);
        CHECK(t.first == 3 && t.cushions == 1 && t.rail[0] == 0 && !t.mouth);
        CHECK(nearf(t.at[0].x, kCushX, 1e-4f) && nearf(t.at[0].y, 0.2f, 1e-3f));  // halfway: angle in = angle out
        CHECK(reaches(balls, on, h, 3, 1) && !reaches(balls, on, h, 3, 0));
        // the length is cue -> cushion -> contact
        float l1 = std::hypot(kCushX - 0.2f, 0.6f);
        CHECK(t.length > l1 && t.length < 2.0f * l1);
        // the cue ball at y = 0.4 to a ball at y = -0.4 by +x meets the cushion at y = 0: the side pocket
        balls[0] = {0.0f, 0.4f};
        balls[3] = {0.0f, -0.4f};
        m = mirrorAcross(balls[3], 0);
        t = traceShot(balls, on, headingFor(m.x - balls[0].x, m.y - balls[0].y), 1);
        CHECK(t.mouth && t.first == -1);
        // straight down the table with nothing in the way: one cushion, no ball, maxCush 0 stops at the cushion
        balls[3] = {0.3f, -0.3f};
        t = traceShot(balls, on, headingFor(0.0f, -1.0f), 0);
        CHECK(t.first == -1 && t.cushions == 0);
        // the same heading with one cushion allowed comes back up the table and misses too
        t = traceShot(balls, on, headingFor(0.0f, -1.0f), 1);
        CHECK(t.cushions == 1 && t.rail[0] == 3 && t.first == -1);
    }
    // The order of choice.
    {
        XY balls[kBalls] = {};
        bool on[kBalls] = {};
        // Open table: a pot.
        balls[0] = {0.0f, 0.6f};
        balls[1] = {0.0f, -0.3f};
        on[0] = on[1] = true;
        ShotChoice s = chooseShot(balls, on, 1);
        CHECK(s.kind == kShotPot && s.pocket >= 0);
        CHECK(firstContact(balls, on, s.heading) == 1);
        // The 1 hidden behind the 5 on the same line, no pot: a one-cushion kick that reaches the 1 first.
        balls[0] = {0.2f, 0.8f};
        balls[1] = {0.2f, -0.4f};
        balls[5] = {0.2f, 0.2f};
        on[5] = true;
        CHECK(widestRun(balls, on, 1, 0).width == 0.0f);  // no straight line at all
        s = chooseShot(balls, on, 1);
        CHECK(s.kind == kShotKick);
        CHECK(s.cushions == 1 && s.rail[0] >= 0 && onCushion(s.railAt[0], s.rail[0]));
        CHECK(reaches(balls, on, s.heading, 1, 1));
        CHECK(s.margin >= kKickMargin);
        CHECK(s.power >= 2.6f && s.power <= 4.6f);
        // the paths are clear of the 5 by a ball diameter
        CHECK(segDist(balls[0], s.railAt[0], balls[5]) >= kBallD && segDist(s.railAt[0], balls[1], balls[5]) >= kBallD * 0.98f);
        // The 1 boxed in by a ring of balls: nothing reaches it first, a soft safety straight at it.
        XY ring[8] = {{0.075f, 0.0f}, {-0.075f, 0.0f}, {0.0f, 0.075f}, {0.0f, -0.075f},
                      {0.053f, 0.053f}, {-0.053f, 0.053f}, {0.053f, -0.053f}, {-0.053f, -0.053f}};
        for (int i = 0; i < 8; i++) {
            balls[2 + i] = XY{balls[1].x + ring[i].x, balls[1].y + ring[i].y};
            on[2 + i] = true;
        }
        s = chooseShot(balls, on, 1);
        CHECK(s.kind == kShotSafety);
        CHECK(s.blocker >= 2 && s.blocker <= 9);
        CHECK(s.power >= 1.8f && s.power <= 2.6f);
        CHECK(nearf(s.heading, headingFor(balls[1].x - balls[0].x, balls[1].y - balls[0].y), 1e-3f));
        // A partly hidden 1 (a thin window past the 5) is still a straight shot when the window is wide
        // enough; when it is narrower than kDirectWindow a kick comes first.
        for (int i = 2; i < 10; i++) on[i] = false;
        balls[0] = {0.0f, 0.8f};
        balls[1] = {0.0f, -0.6f};
        balls[5] = {0.05f, 0.1f};
        on[5] = true;
        Run w = widestRun(balls, on, 1, 0);
        CHECK(w.width > 0.0f);
        CHECK(firstContact(balls, on, w.heading) == 1);
        s = chooseShot(balls, on, 1);
        CHECK(s.kind == kShotPot || s.kind == kShotDirect || s.kind == kShotKick);
        if (s.kind == kShotDirect) CHECK(s.margin * 2.0f >= kDirectWindow);
        // Nothing to choose: cue ball off, target off.
        on[0] = false;
        CHECK(chooseShot(balls, on, 1).kind == kShotNone);
        on[0] = true;
        on[1] = false;
        CHECK(chooseShot(balls, on, 1).kind == kShotNone);
        CHECK(std::string(shotKindName(kShotKick)) == "one-cushion kick");
    }

    // --- the bytecode: the instructions the 1.4.0 trap caught (program 9EDAAB12) ---
    {
        // code+0x17AF69: the pool script's MISC::_HIT_POOL_CUE_BALL call, the trap's ip
        const uint8_t hit[10] = {0x1F, 0xCD, 0xF5, 0xA1, 0x2F, 0x99, 0x9F, 0xD0, 0x7A, 0x08};
        bc::NativeCall n = bc::nativeAt(hit);
        CHECK(n.ok && n.rva == 0x03E891B0 && n.args == 6 && n.rets == 0);
        // code+0x8E8BB: MISC::_GET_NUMBER_OF_BALL_CUSHION_HITS(sim, ball) -> count
        const uint8_t cush[10] = {0x1F, 0xCD, 0xC5, 0xF9, 0x2F, 0x99, 0x0B, 0xB5, 0xDD, 0x0B};
        n = bc::nativeAt(cush);
        CHECK(n.ok && n.rva == 0x03E86940 && n.args == 2 && n.rets == 1);
        // code+0x17AF84: PLAYER::PLAYER_PED_ID() -> a handle in two cells
        const uint8_t ped[10] = {0x1F, 0xCD, 0x05, 0x40, 0x37, 0x22, 0xC1, 0x1A, 0xF6, 0xC2};
        n = bc::nativeAt(ped);
        CHECK(n.ok && n.rva == 0x04504480 && n.args == 0 && n.rets == 2);
        // code+0x17AF15: the entry of the function that makes the call: 4 argument cells, 2 locals
        const uint8_t enter[10] = {0x37, 0xAB, 0x8F, 0x7A, 0x08, 0x7A, 0x08, 0xFB, 0x3C, 0x61};
        int a = -1, l = -1;
        CHECK(bc::enterAt(enter, a, l) && a == 4 && l == 2);
        CHECK(!bc::nativeAt(enter).ok);
        CHECK(!bc::enterAt(hit, a, l));
        // code+0x8E850: 2 argument cells, no locals
        const uint8_t enter2[10] = {0x37, 0xAB, 0x25, 0xB7, 0x8C, 0xD7, 0x32, 0xAA, 0x50, 0x62};
        CHECK(bc::enterAt(enter2, a, l) && a == 2 && l == 0);
        CHECK(bc::handlerOf(0xCD1F) == bc::kHandlerNative && bc::handlerOf(0xAB37) == bc::kHandlerEnter);
    }

    // --- the intercept: replacing the computer's shot inside the game's own call ---
    {
        InterceptPlan p;
        for (int i = 0; i < kBalls; i++) p.table.on[i] = false;
        p.table.on[0] = true;
        p.table.pos[0] = {0.0f, 0.8f};
        p.table.on[3] = true;  // the 3 is the lowest
        p.table.pos[3] = {0.3f, -0.5f};
        p.table.on[7] = true;  // the 7 is on the computer's line
        p.table.pos[7] = {0.0f, -0.4f};
        p.sim = 2;
        p.target = 3;
        p.lowest = 3;
        p.heading = 140.0f;
        p.power = 3.0f;
        p.valid = true;
        ShotTable now = p.table;
        // The computer sends the cue ball straight down the table (travel 270 deg = heading 90) at the 7.
        float theirs = 90.0f;
        CHECK(firstContact(now.pos, now.on, theirs) == 7);
        IcDecision d = interceptDecide(p, 2, theirs, 2.5f, now, false);
        CHECK(d.verdict == kIcReplace && d.theirs == 7);
        // Already at the 3: left alone.
        float at3 = headingFor(0.3f - 0.0f, -0.5f - 0.8f);
        CHECK(firstContact(now.pos, now.on, at3) == 3);
        d = interceptDecide(p, 2, at3, 2.5f, now, false);
        CHECK(d.verdict == kIcLeave && d.theirs == 3);
        // No plan, another table, the player's cue active, odd arguments: left alone.
        InterceptPlan none = p;
        none.valid = false;
        CHECK(interceptDecide(none, 2, theirs, 2.5f, now, false).verdict == kIcLeave);
        CHECK(interceptDecide(p, 3, theirs, 2.5f, now, false).verdict == kIcLeave);
        CHECK(interceptDecide(p, 2, theirs, 2.5f, now, true).verdict == kIcLeave);
        CHECK(interceptDecide(p, 2, std::nanf(""), 2.5f, now, false).verdict == kIcLeave);
        CHECK(interceptDecide(p, 2, theirs, 0.0f, now, false).verdict == kIcLeave);
        // A ball moved 5 mm since the plan, or one more ball on the table: left alone. 2 mm: still the same table.
        ShotTable moved = now;
        moved.pos[7].x += 0.005f;
        CHECK(interceptDecide(p, 2, theirs, 2.5f, moved, false).verdict == kIcLeave);
        moved = now;
        moved.pos[0].y += 0.002f;
        CHECK(interceptDecide(p, 2, theirs, 2.5f, moved, false).verdict == kIcReplace);
        moved = now;
        moved.on[9] = true;
        moved.pos[9] = {0.5f, 0.5f};
        CHECK(interceptDecide(p, 2, theirs, 2.5f, moved, false).verdict == kIcLeave);
        // A plan that is out of range is never played.
        InterceptPlan bad = p;
        bad.power = 50.0f;
        CHECK(interceptDecide(bad, 2, theirs, 2.5f, now, false).verdict == kIcLeave);
        bad = p;
        bad.target = 0;
        CHECK(interceptDecide(bad, 2, theirs, 2.5f, now, false).verdict == kIcLeave);
        // The plan the plugin makes for this table reaches the 3 first.
        ShotChoice c = chooseShot(p.table.pos, p.table.on, 3);
        CHECK(c.kind != kShotNone && firstContact(p.table.pos, p.table.on, c.heading) == 3);
    }

    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
