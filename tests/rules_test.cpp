// Tests for src\nineball\rules.hpp: the rack and the 9-ball ruling. No game needed. Run with tests\run.cmd.

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/nineball/aim.hpp"
#include "../src/nineball/bytecode.hpp"
#include "../src/nineball/intercept.hpp"
#include "../src/nineball/skill.hpp"
#include "../src/nineball/rules.hpp"
#include "../src/nineball/takeover.hpp"

using namespace nb;

#include "fit_data.inc"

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

// ---- 1.6.0: a model of the pool script's objects for src\takeover.hpp ----------------------------------------
struct FakeMem {
    static constexpr uint64_t kBase = 0x10000000;
    std::vector<uint8_t> m = std::vector<uint8_t>(0x4000, 0);
    bool rd(uint64_t a, void* out, size_t n) const {
        if (a < kBase || a + n > kBase + m.size()) return false;
        memcpy(out, m.data() + (a - kBase), n);
        return true;
    }
    template <class T>
    void put(uint64_t a, T v) { memcpy(m.data() + (a - kBase), &v, sizeof(v)); }
    template <class T>
    T get(uint64_t a) const {
        T v{};
        memcpy(&v, m.data() + (a - kBase), sizeof(v));
        return v;
    }
    void apply(const take::Write& w) {
        if (w.width == 1) put<uint8_t>(w.addr, static_cast<uint8_t>(w.now));
        else put<uint32_t>(w.addr, w.now);
    }
};
// you, the opponent, the game, the settings, the ball array; as the 8-ball dump of 1.5.1 had them before the break
struct FakeGame {
    FakeMem mem;
    uint64_t you = FakeMem::kBase + 0x100, opp = FakeMem::kBase + 0x500, game = FakeMem::kBase + 0x900, settings = FakeMem::kBase + 0xC00,
             balls = FakeMem::kBase + 0xE00;
    uint32_t size = 0x20;
    FakeGame() {
        for (uint64_t p : {you, opp}) {
            mem.put<uint64_t>(p, 0x258024B000ull);  // the player type
            mem.put<uint64_t>(p + take::kPlayerGame, game);
            mem.put<int32_t>(p + take::kPlayerGroup, take::kOpen);
        }
        mem.put<uint8_t>(you + take::kPlayerIndex, 0);
        mem.put<uint8_t>(opp + take::kPlayerIndex, 0xFF);  // the computer, as in the game
        mem.put<uint64_t>(game, 0x258024B2D0ull);
        mem.put<uint64_t>(game + take::kGameOpponent, opp);
        mem.put<uint64_t>(game + take::kGameShooter, you);
        mem.put<uint64_t>(game + take::kGameYou, you);
        mem.put<uint32_t>(game + take::kGameFlags, 0x28828800u);  // the 8-ball dump's flags at the first shot
        mem.put<uint8_t>(game + take::kGameOver, 0);
        mem.put<int32_t>(game + take::kGameWinner, -1);
        mem.put<uint64_t>(game + take::kGameSettings, settings);
        mem.put<uint64_t>(settings, 0x25802685C8ull);
        mem.put<uint64_t>(settings + take::kSettingsBalls, balls);
        mem.put<int32_t>(settings + take::kSettingsKind, take::kKind8Ball);
        mem.put<uint32_t>(balls + take::kArrCount, kBalls);
        mem.put<uint32_t>(balls + take::kArrSize, size);
        for (int i = 0; i < kBalls; i++) {
            int32_t g = i == 0 ? take::kCueGroup : i == 8 ? take::kOnThe8 : i < 8 ? take::kSolids : take::kStripes;
            mem.put<int32_t>(entry(i) + take::kEntryGroup, g);
            mem.put<int32_t>(entry(i) + take::kEntryState, take::kOnTable);
        }
    }
    uint64_t entry(int i) const { return balls + take::kArrData + static_cast<uint64_t>(i) * size; }
    const char* view(take::View& v, uint64_t self = 0) const {
        char why[160];
        return take::readView([this](uint64_t a, void* out, size_t n) { return mem.rd(a, out, n); }, self ? self : you, v, why, sizeof(why));
    }
};

// Walks a signature's bytes as instructions. False if any is unknown or the walk does not end on the last byte.
static bool walkSig(const take::CodeSig& sig, std::vector<bc::Insn>& out, std::vector<uint32_t>& at) {
    out.clear();
    at.clear();
    int p = 0;
    while (p < sig.n) {
        bc::Insn i;
        if (!bc::decodeAt(sig.bytes + p, sig.n - p, i)) return false;
        out.push_back(i);
        at.push_back(sig.off + p);
        p += 2 + i.len;
    }
    return p == sig.n;
}
static const take::CodeSig* sigNamed(const char* what) {
    for (const auto& s : take::kSigs)
        if (strcmp(s.what, what) == 0) return &s;
    return nullptr;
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
        after.pocket[8] = 3;
        CHECK(rule(swap, before, after, s.facts()).win);
        after = before;
        after.on[9] = false;
        after.pocket[9] = 3;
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
        // 1.8.0, [ai] difficulty under 100 (plan.always): replaced all the same, the line at the 7 too
        {
            InterceptPlan a = p;
            a.always = true;
            CHECK(interceptDecide(a, 2, at3, 2.5f, now, false).verdict == kIcReplace);
            CHECK(interceptDecide(a, 2, theirs, 2.5f, now, false).verdict == kIcReplace);
            CHECK(interceptDecide(a, 2, at3, 2.5f, now, true).verdict == kIcLeave);  // never on your cue
            a.table.pos[3].x += 0.01f;
            CHECK(interceptDecide(a, 2, at3, 2.5f, now, false).verdict == kIcLeave);  // nor on another table
        }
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


    // --- 1.6.0: the pool program's real bytes (src\takeover.hpp kSigs, from prog_9EDAAB12_code.bin) ---
    {
        std::vector<bc::Insn> in;
        std::vector<uint32_t> at;
        for (const auto& sig : take::kSigs) CHECK(walkSig(sig, in, at));
        // 19C9D8: push arg0; ld.ptr +0x218 (settings); ld.ptr +0x30 (balls); push arg1; index; ldr.i32 +0x14 (state);
        // push 0xF1434A31; jeq past the RETURN
        CHECK(walkSig(*sigNamed("pocket: only balls on the table"), in, at) && in.size() == 8);
        CHECK(in[0].h == 2 && in[1].h == 408 && in[1].u16() == 0x218 && in[2].h == 62 && in[2].d[0] == 0x30 && in[3].h == 3 && in[4].h == 155);
        CHECK(in[5].h == 84 && in[5].d[0] == 0x14 && in[6].h == 46 && static_cast<int32_t>(in[6].u32()) == take::kOnTable);
        CHECK(in[7].h == 165 && in[7].target(at[7]) == 0x19CA19);
        // ... ball 8 to 19A8D5
        CHECK(walkSig(*sigNamed("pocket: ball 8 ends the game"), in, at) && in.size() == 6);
        CHECK(in[3].h == 14 && in[4].h == 41 /* push 8 */ && in[5].h == 165 && in[5].target(at[5]) == 0x19CDCF);
        CHECK(walkSig(*sigNamed("pocket: the call of 19A8D5"), in, at) && in.size() == 2 && in[1].h == 133 && in[1].callee() == 0x19A8D5);
        // 14FE71: ball group (ldr.i32 +0x10) == shooter's group (ld.ptr +0x160, ld.i32 +0x160), or the shooter open
        CHECK(walkSig(*sigNamed("pot: group check"), in, at) && in.size() == 15);
        CHECK(in[5].h == 84 && in[5].d[0] == 0x10 && in[7].h == 408 && in[7].u16() == 0x160 && in[8].h == 407 && in[8].u16() == 0x160);
        CHECK(in[9].h == 165 && in[13].h == 46 && static_cast<int32_t>(in[13].u32()) == take::kOpen && in[14].h == 169 && in[14].target(at[14]) == 0x150031);
        // bit tests: push 1<<n; pop loc; self.i32 +0xD4 (flags at raw +0xDC); and; eq; branch
        auto bitTest = [&](const char* what, int bit, uint16_t branch, int64_t target) {
            return walkSig(*sigNamed(what), in, at) && in[0].h == 51 && in[0].d[0] == bit && in[2].h == 61 && in[2].d[0] + 8 == take::kGameFlags &&
                   in[4].h == 288 && in[6].h == 201 && in[7].h == branch && in[7].target(at[7]) == target;
        };
        CHECK(bitTest("groups: bit 18 skips the assignment", 18, 162, 0x150CE9));  // jnz to the RETURN
        CHECK(bitTest("open table: bit 18 returns", 18, 160, 0x102CDD) && in[8].h == 144);  // jz over the RETURN
        CHECK(bitTest("turn: bit 5 foul", 5, 159, 0x177C72));      // not a foul: to the bit 6 test
        CHECK(bitTest("turn: bit 6 keeps the table", 6, 159, 0x1784ED));  // not a legal pot: the miss path
        CHECK(bitTest("end: a foul hands the win over", 5, 160, 0x19ABB0));
        CHECK(in[10].h == 133 && in[10].callee() == 0x02B494 && in[11].h == 404 && in[11].u16() + 8 == take::kPlayerIndex && in[12].h == 101 &&
              in[12].d[0] + 8 == take::kGameWinner);
        // 19382B at rest: max speed (+0xB8) > 0.005f: still moving; game over (ld.u8 +0x9C) set: no ruling; else clear bit 27, call 19C518
        CHECK(walkSig(*sigNamed("rest: game over checked first"), in, at));
        CHECK(in[0].h == 61 && in[0].d[0] == 0xB8 && in[1].h == 46 && in[1].u32() == 0x3BA3D70A && in[2].h == 177);
        CHECK(in[4].h == 57 && in[4].d[0] + 8 == take::kGameOver && in[5].h == 163 && in[5].target(at[5]) == 0x193C24);
        CHECK(in[7].h == 65 && in[7].d[0] + 8 == take::kGameFlags && in[10].h == 241 && in[11].h == 46 && in[11].u32() == ~take::kInMotion && in[12].h == 288 && in[13].h == 246);
        CHECK(in.back().h == 133 && in.back().callee() == 0x19C518);
        // the legal-8 path's two cells: winner (st.i32 +0xE4) = shooter (ld.ptr +0x160) index (ld.u8 +0x258); game over (st.u8 +0x9C) = 1
        CHECK(walkSig(*sigNamed("end: winner cell"), in, at) && in.size() == 5);
        CHECK(in[2].h == 408 && in[2].u16() + 8 == take::kGameShooter && in[3].h == 404 && in[3].u16() + 8 == take::kPlayerIndex && in[4].h == 101 &&
              in[4].d[0] + 8 == take::kGameWinner);
        CHECK(walkSig(*sigNamed("end: game over cell"), in, at) && in[1].h == 34 && in[2].h == 99 && in[2].d[0] + 8 == take::kGameOver && in[3].h == 144);
        // checkCode: all match on the bytes themselves, a changed byte is found
        std::vector<uint8_t> code(0x1A0000, 0);
        for (const auto& sig : take::kSigs) memcpy(code.data() + sig.off, sig.bytes, sig.n);
        auto crd = [&](uint64_t a, void* out, size_t n) {
            if (a < 0x1000 || a - 0x1000 + n > code.size()) return false;
            memcpy(out, code.data() + (a - 0x1000), n);
            return true;
        };
        CHECK(take::checkCode(crd, 0x1000) == -1);
        code[take::kSigs[3].off + 5] ^= 1;
        CHECK(take::checkCode(crd, 0x1000) == 3);
    }

    // --- 1.6.0: the objects' layout, the base writes ---
    {
        FakeGame g;
        take::View v;
        CHECK(g.view(v) == nullptr);
        CHECK(v.game == g.game && v.player[0] == g.you && v.player[1] == g.opp && v.shooterSide() == 0 && v.index[1] == 0xFF);
        CHECK(g.view(v, g.opp) == nullptr && v.shooterSide() == 0);  // the computer's hit finds the same game
        take::Write w[take::kMaxBaseWrites];
        int n = take::planBase(v, w, take::kMaxBaseWrites);
        // bit 18, ball 8 state, ball 8 group, six balls 10-15 state (both groups already open)
        CHECK(n == 9);
        for (int i = 0; i < n; i++) g.mem.apply(w[i]);
        CHECK(g.view(v) == nullptr);
        CHECK((v.flags & take::kGroupsOut) && (v.flags & ~take::kGroupsOut) == 0x28828800u);
        CHECK(v.ball[8].state == take::kDown && v.ball[9].state == take::kOnTable && v.ball[9].group == take::kStripes);
        // F2: the 8 is no longer "on the 8" (08E71C: hitting it first is legal for an open shooter)
        CHECK(v.ball[8].group == take::kSolids);
        // F1: 10-15 "off the table" (19B8E9 skips them at rest: no "X OFF TABLE" foul); their group is left alone
        for (int i = 10; i < kBalls; i++) CHECK(v.ball[i].group == take::kStripes && v.ball[i].state == take::kSettled);
        for (int i = 1; i <= 7; i++) CHECK(v.ball[i].group == take::kSolids && v.ball[i].state == take::kOnTable);
        CHECK(v.ball[0].group == take::kCueGroup && v.ball[0].state == take::kOnTable);  // the cue ball is not touched
        CHECK(take::planBase(v, w, take::kMaxBaseWrites) == 0);  // nothing more to write
        // the script gave out groups after all (the 1.5.1 game: you stripes, the opponent solids): put back to open
        g.mem.put<int32_t>(g.you + take::kPlayerGroup, take::kStripes);
        g.mem.put<int32_t>(g.opp + take::kPlayerGroup, take::kSolids);
        CHECK(g.view(v) == nullptr && take::planBase(v, w, take::kMaxBaseWrites) == 2 && w[0].now == static_cast<uint32_t>(take::kOpen) &&
              w[1].addr == g.opp + take::kPlayerGroup);
        // an 8 the script already took as down is left as it is
        g.mem.put<int32_t>(g.entry(8) + take::kEntryState, take::kDown);
        g.mem.put<int32_t>(g.you + take::kPlayerGroup, take::kOpen);
        g.mem.put<int32_t>(g.opp + take::kPlayerGroup, take::kOpen);
        CHECK(g.view(v) == nullptr && take::planBase(v, w, take::kMaxBaseWrites) == 0);
        // the room is respected
        FakeGame g2;
        take::View v2;
        CHECK(g2.view(v2) == nullptr && take::planBase(v2, w, 3) == 3);
    }
    {   // every layout check stands down on its own
        struct Case {
            const char* what;
            void (*spoil)(FakeGame&);
        };
        const Case cases[] = {
            {"kind", [](FakeGame& g) { g.mem.put<int32_t>(g.settings + take::kSettingsKind, static_cast<int32_t>(0x5C3F6CAF)); }},
            {"back pointer", [](FakeGame& g) { g.mem.put<uint64_t>(g.opp + take::kPlayerGame, g.settings); }},
            {"type", [](FakeGame& g) { g.mem.put<uint64_t>(g.opp, 0x1234ull); }},
            {"group", [](FakeGame& g) { g.mem.put<int32_t>(g.you + take::kPlayerGroup, 7); }},
            {"index", [](FakeGame& g) { g.mem.put<uint8_t>(g.opp + take::kPlayerIndex, 0); }},
            {"shooter", [](FakeGame& g) { g.mem.put<uint64_t>(g.game + take::kGameShooter, g.settings); }},
            {"count", [](FakeGame& g) { g.mem.put<uint32_t>(g.balls + take::kArrCount, 15); }},
            {"size", [](FakeGame& g) { g.mem.put<uint32_t>(g.balls + take::kArrSize, 4); }},
            {"state", [](FakeGame& g) { g.mem.put<int32_t>(g.entry(5) + take::kEntryState, 99); }},
            {"over", [](FakeGame& g) { g.mem.put<uint8_t>(g.game + take::kGameOver, 7); }},
            {"same players", [](FakeGame& g) { g.mem.put<uint64_t>(g.game + take::kGameOpponent, g.you); }},
            {"no game", [](FakeGame& g) { g.mem.put<uint64_t>(g.you + take::kPlayerGame, 0); }},
        };
        for (const Case& c : cases) {
            FakeGame g;
            c.spoil(g);
            take::View v;
            const char* why = g.view(v);
            CHECK(why != nullptr);
            if (!why) printf("  (layout case '%s' was not caught)\n", c.what);
        }
        FakeGame g;
        take::View v;
        char why[160];
        CHECK(take::readView([&](uint64_t a, void* out, size_t n) { return g.mem.rd(a, out, n); }, g.settings, v, why, sizeof(why)) != nullptr);
    }

    // --- 1.6.0: the turn bits and the end ---
    {
        const uint32_t other = 0x28868A00u;  // bits the takeover must keep (bit 18 among them)
        Ruling r;
        CHECK(take::verdictFlags(other | take::kFoul | take::kLegalPot, r) == other);  // nothing to rule: both cleared
        r.valid = true;
        CHECK(take::verdictFlags(other | take::kLegalPot, r) == other);  // legal, nothing down: the turn passes
        r.keepsTurn = true;
        CHECK(take::verdictFlags(other | take::kFoul, r) == (other | take::kLegalPot));
        r.foul = true;
        r.keepsTurn = false;
        CHECK(take::verdictFlags(other | take::kLegalPot, r) == (other | take::kFoul));
        r.foul = false;
        r.win = true;
        CHECK(take::verdictFlags(other | take::kFoul, r) == (other | take::kLegalPot));  // no bit 5 at the end: 19AB16 would hand the win over

        take::EndWrite e = take::planEnd(r, false, 0, -1, 1, -1);
        CHECK(e.write && e.over == 1 && e.winner == 1);
        CHECK(!take::planEnd(r, true, 1, 1, 1, -1).write);  // already so
        {   // the computer (index 0xFF) pots the 9: the winner cell gets 255, as the script's own path writes it
            take::EndWrite c = take::planEnd(r, false, 0, -1, 0xFF, -1);
            CHECK(c.write && c.winner == 255);
        }
        Ruling f;
        f.valid = true;
        f.foul = true;
        f.respotNine = true;
        e = take::planEnd(f, true, 1, 1, 1, -1);  // a scratch after the 9 went down: taken back
        CHECK(e.write && e.over == 0 && e.winner == -1);
        CHECK(!take::planEnd(f, false, 1, 0, 1, -1).write);  // a game over the takeover did not set is not touched
        CHECK(!take::planEnd(f, false, 0, -1, 1, -1).write);
    }
    {   // the shots of the complaint, ruled by 9-ball: the turn bits follow
        TableState b = nineBallTable();
        {   // the 1 first, the 7 goes in: legal, keeps the table (bit 6), whoever shoots
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[7][40], 0, kEvPocket, -1);
            TableState a = b;
            a.on[7] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.keepsTurn && !r.foul && take::verdictFlags(0, r) == take::kLegalPot);
        }
        {   // a solid first while the 1 is on: foul (bit 5), even with a ball down
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 3);
            put(s.rec[3][40], 0, kEvPocket, -1);
            TableState a = b;
            a.on[3] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.foul && r.wrongBall && take::verdictFlags(take::kLegalPot, r) == take::kFoul);
        }
        {   // the 8 is a normal ball: the 1 first, the 8 down: keeps the table
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[8][45], 0, kEvPocket, -1);
            TableState a = b;
            a.on[8] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.keepsTurn && !r.win && take::verdictFlags(0, r) == take::kLegalPot);
        }
        {   // a combination on the 9: the 1 first, the 9 down: the win; game over and the shooter as winner
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[9][50], 0, kEvPocket, -1);
            TableState a = b;
            a.on[9] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.win);
            take::EndWrite e = take::planEnd(r, false, 0, -1, 0, -1);
            CHECK(e.write && e.over == 1 && e.winner == 0);
        }
        {   // the 9 with a scratch: foul, the 9 back up, no game over
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[9][50], 0, kEvPocket, -1);
            put(s.rec[0][55], 0, kEvPocket, -1);
            TableState a = b;
            a.on[9] = false;
            a.on[0] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.foul && r.scratch && r.respotNine && !r.win);
            CHECK(!take::planEnd(r, false, 0, -1, 0, -1).write);
            CHECK(take::verdictFlags(0, r) == take::kFoul);
        }
        {   // the break: the 1 first, the 9 in: the win on the break
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[2][20], 0, kEvCushion, 0);
            put(s.rec[9][58], 0, kEvPocket, -1);
            TableState a = b;
            a.on[9] = false;
            CHECK(rule(plain, b, a, s.facts()).win);
        }
    }


    // ---- 1.7.0 --------------------------------------------------------------------------------------------
    {   // F1/F2: the base writes on a game as the script racks it, each from the script's own value
        FakeGame g;
        take::View v;
        CHECK(g.view(v) == nullptr);
        take::Write w[take::kMaxBaseWrites];
        int n = take::planBase(v, w, take::kMaxBaseWrites);
        int g8 = 0, off = 0;
        for (int i = 0; i < n; i++) {
            if (w[i].addr == g.entry(8) + take::kEntryGroup) {
                g8++;
                CHECK(w[i].was == static_cast<uint32_t>(take::kOnThe8) && w[i].now == static_cast<uint32_t>(take::kSolids) && w[i].width == 4);
            }
            for (int s2 = 10; s2 < kBalls; s2++)
                if (w[i].addr == g.entry(s2) + take::kEntryState) {
                    off++;
                    CHECK(w[i].was == static_cast<uint32_t>(take::kOnTable) && w[i].now == static_cast<uint32_t>(take::kSettled));
                }
            for (int s2 = 0; s2 < 10; s2++)
                if (s2 != 8) CHECK(w[i].addr != g.entry(s2) + take::kEntryState && w[i].addr != g.entry(s2) + take::kEntryGroup);
        }
        CHECK(g8 == 1 && off == 6);
        // the 8's group is something else than the script's own "on the 8": not written
        FakeGame h;
        h.mem.put<int32_t>(h.entry(8) + take::kEntryGroup, take::kStripes);
        CHECK(h.view(v) == nullptr);
        n = take::planBase(v, w, take::kMaxBaseWrites);
        for (int i = 0; i < n; i++) CHECK(w[i].addr != h.entry(8) + take::kEntryGroup);
        // 10-15 the script already set off the table, or down: left alone
        FakeGame k;
        for (int s2 = 10; s2 < kBalls; s2++) k.mem.put<int32_t>(k.entry(s2) + take::kEntryState, s2 < 13 ? take::kSettled : take::kDown);
        CHECK(k.view(v) == nullptr);
        n = take::planBase(v, w, take::kMaxBaseWrites);
        for (int i = 0; i < n; i++)
            for (int s2 = 10; s2 < kBalls; s2++) CHECK(w[i].addr != k.entry(s2) + take::kEntryState);
        // the new cells read with the view: the two timers
        k.mem.put<uint32_t>(k.game + take::kGameWaitTimer, 0x5E01);
        k.mem.put<uint32_t>(k.game + take::kGameTurnTimer, 0x6101);
        CHECK(k.view(v) == nullptr && v.waitTimer == 0x5E01 && v.turnTimer == 0x6101);
        CHECK(take::groupCode(take::kOnThe8) == '8' && take::stateCode(take::kSettled) == 'X' && std::string(take::stateName(take::kSettled)) == "off the table");
    }
    {   // F6: the re-spotted 9 "on the table" again, from down or off the table
        FakeGame g;
        g.mem.put<int32_t>(g.entry(9) + take::kEntryState, take::kDown);
        take::View v;
        CHECK(g.view(v) == nullptr);
        take::Write w;
        CHECK(take::planRespot(v, 9, w) && w.addr == g.entry(9) + take::kEntryState && w.was == static_cast<uint32_t>(take::kDown) &&
              w.now == static_cast<uint32_t>(take::kOnTable));
        g.mem.put<int32_t>(g.entry(9) + take::kEntryState, take::kSettled);
        CHECK(g.view(v) == nullptr && take::planRespot(v, 9, w) && w.was == static_cast<uint32_t>(take::kSettled));
        g.mem.put<int32_t>(g.entry(9) + take::kEntryState, take::kOnTable);
        CHECK(g.view(v) == nullptr && !take::planRespot(v, 9, w));
        CHECK(!take::planRespot(v, 0, w) && !take::planRespot(v, 16, w));
    }
    {   // F3: has the script ruled? (the shooter, the +0x200 timer, game over, the cap)
        FakeGame g;
        take::View v;
        CHECK(g.view(v) == nullptr);
        const uint64_t hitShooter = g.you;
        CHECK(take::restConsumed(v, hitShooter, 0, 0) == take::kNotYet);
        CHECK(take::restConsumed(v, hitShooter, 0, 1400) == take::kNotYet);
        CHECK(take::restConsumed(v, hitShooter, 0, 1600) == take::kByCap);
        g.mem.put<uint32_t>(g.game + take::kGameWaitTimer, 0x5E01);  // 19C518 waits for the messages: keep on
        CHECK(g.view(v) == nullptr && take::restConsumed(v, hitShooter, 0, 1600) == take::kNotYet);
        CHECK(take::restConsumed(v, hitShooter, 0, 8100) == take::kByCap);
        g.mem.put<uint32_t>(g.game + take::kGameWaitTimer, 0);
        g.mem.put<uint32_t>(g.game + take::kGameTurnTimer, 0x6101);  // 1787F5 registered its timer: ruled (kept the shooter)
        CHECK(g.view(v) == nullptr && take::restConsumed(v, hitShooter, 0, 10) == take::kByTimer);
        CHECK(take::restConsumed(v, hitShooter, 0x6101, 10) == take::kNotYet);  // the same timer as in motion: not a new ruling
        g.mem.put<uint64_t>(g.game + take::kGameShooter, g.opp);  // the turn passed
        CHECK(g.view(v) == nullptr && take::restConsumed(v, hitShooter, 0x6101, 10) == take::kByShooter);
        g.mem.put<uint64_t>(g.game + take::kGameShooter, g.you);
        g.mem.put<uint8_t>(g.game + take::kGameOver, 1);
        CHECK(g.view(v) == nullptr && take::restConsumed(v, hitShooter, 0x6101, 10) == take::kByEnd);
        // the final verdict re-asserted after the rest: the same bits as the ruling at rest
        Ruling legal;
        legal.valid = true;
        legal.keepsTurn = true;
        CHECK(take::verdictFlags(0x20828A00u | take::kFoul, legal) == (0x20828A00u | take::kLegalPot));  // the script's own bit 5 overruled
        CHECK(std::string(take::consumedName(take::kByTimer)).find("timer") != std::string::npos);
    }
    {   // F4: a ball off the table without a pocket is jumped: a foul, not potted; a jumped 9 comes back
        TableState b = nineBallTable();
        {   // the 1 first, the 5 jumps off: foul (WPA), the 5 stays off, nothing "down"
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[1][30], 0, kEvCushion, 0);
            TableState a = b;
            a.on[5] = false;  // pocket -1, no pocket event
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.foul && r.jumpedBall && r.nJumped == 1 && r.jumped[0] == 5 && r.nPocketed == 0 && !r.keepsTurn && !r.win);
            CHECK(r.nextLowest == 1);
            CHECK(take::verdictFlags(0, r) == take::kFoul);
            CHECK(!pottedIn(5, b, a, s.facts()) && jumpedOff(5, b, a, s.facts()) && wentDown(5, b, a, s.facts()));
        }
        {   // the 9 jumps on a legal-looking shot: NOT a win (1.6 called it one, then 19A689 + 19AB16 gave the game away)
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[1][30], 0, kEvCushion, 0);
            TableState a = b;
            a.on[9] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(!r.win && r.foul && r.nineJumped && !r.nineDown && r.respotNine && r.nextLowest == 1);
            CHECK(!take::planEnd(r, false, 0, -1, 0, -1).write);
        }
        {   // the 9 in a pocket and another ball off the table: foul, the 9 comes back
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[9][40], 0, kEvPocket, -1);
            TableState a = b;
            a.on[9] = false;
            a.on[4] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.nineDown && r.foul && r.jumpedBall && !r.win && r.respotNine);
            take::EndWrite e = take::planEnd(r, true, 1, 0, 0, -1);  // the takeover had set the end: taken back
            CHECK(e.write && e.over == 0);
        }
        {   // the cue ball off the table: a scratch
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            put(s.rec[1][30], 0, kEvCushion, 0);
            TableState a = b;
            a.on[0] = false;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(r.scratch && r.foul && !r.jumpedBall);
        }
        {   // a ball in a pocket by the game's pocket index alone, or by the event alone, is potted
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            TableState a = b;
            a.on[3] = false;
            a.pocket[3] = 5;
            Ruling r = rule(plain, b, a, s.facts());
            CHECK(!r.foul && r.keepsTurn && r.nPocketed == 1 && r.nJumped == 0);
            Shot s2(60);
            put(s2.rec[0][10], 0, kEvBall, 1);
            put(s2.rec[3][30], 0, kEvPocket, -1);
            a = b;
            a.on[3] = false;
            CHECK(rule(plain, b, a, s2.facts()).keepsTurn);
        }
        {   // while the balls move: off the bed near a pocket with no pocket yet is not taken as jumped
            Shot s(60);
            put(s.rec[0][10], 0, kEvBall, 1);
            ShotFacts f = s.facts();
            TableState a = b;
            a.on[6] = false;
            a.on[7] = false;
            XY pos[kBalls] = {};
            pos[6] = {0.70f, 0.02f};  // in the side pocket's mouth
            pos[7] = {0.0f, 1.40f};   // past the foot... off the end rail, far from any pocket
            TableState m = motionTable(a, pos, f);
            CHECK(m.on[6] && !m.on[7]);
            Ruling r = rule(plain, b, m, f);
            CHECK(r.jumpedBall && r.nJumped == 1 && r.jumped[0] == 7);
            CHECK(nearPocket(0.645f, -1.261f) && !nearPocket(0.0f, 0.0f));
            // the parked balls 10-15 (at the side pockets) are no 9-ball balls: never a fact
            TableState p = b;
            CHECK(!rule(plain, p, p, f).jumpedBall);
        }
    }
    {   // F7: while in motion, only the fouls the shot cannot undo; the others when the balls are about to stop
        TableState b = nineBallTable();
        Shot none(60);  // nothing hit yet
        Ruling r = rule(plain, b, b, none.facts());
        CHECK(r.noHit && r.provisionalFoul() && !r.finalFoul());
        CHECK(!motionBits(r, false).foul && !motionBits(r, false).keep);
        CHECK(take::motionFlags(take::kFoul | 0x08000000u, r, false) == 0x08000000u);  // bit 5 cleared while far from the rest
        CHECK(motionBits(r, true).foul && take::motionFlags(0x08000000u, r, true) == (0x08000000u | take::kFoul));
        Shot noRail(60);  // the 1 hit, no cushion yet
        put(noRail.rec[0][10], 0, kEvBall, 1);
        r = rule(plain, b, b, noRail.facts());
        CHECK(r.noRail && !motionBits(r, false).foul && motionBits(r, true).foul);
        Shot wrong(60);  // the 3 first: final at once
        put(wrong.rec[0][10], 0, kEvBall, 3);
        r = rule(plain, b, b, wrong.facts());
        CHECK(r.finalFoul() && motionBits(r, false).foul);
        Shot pot(60);  // the 1 first, the 2 in: keep at once
        put(pot.rec[0][10], 0, kEvBall, 1);
        put(pot.rec[2][30], 0, kEvPocket, -1);
        TableState a = b;
        a.on[2] = false;
        r = rule(plain, b, a, pot.facts());
        CHECK(!motionBits(r, false).foul && motionBits(r, false).keep && take::motionFlags(0, r, false) == take::kLegalPot);
        Shot scratch(60);  // ... and then the cue ball goes in: final foul
        put(scratch.rec[0][10], 0, kEvBall, 1);
        put(scratch.rec[2][30], 0, kEvPocket, -1);
        put(scratch.rec[0][50], 0, kEvPocket, -1);
        a.on[0] = false;
        r = rule(plain, b, a, scratch.facts());
        CHECK(motionBits(r, false).foul && !motionBits(r, false).keep);
        Ruling invalid;
        CHECK(!motionBits(invalid, true).foul && take::motionFlags(take::kFoul, invalid, true) == 0);
    }
    {   // F8: the break: a ball in, or four object balls to a cushion
        TableState b = nineBallTable();
        auto breakShot = [&](int rails, bool pot) {
            Shot s(80);
            put(s.rec[0][5], 0, kEvBall, 1);
            for (int i = 0; i < rails; i++) put(s.rec[2 + i][40], 0, kEvCushion, 0);
            TableState a = b;
            if (pot) {
                put(s.rec[8][60], 0, kEvPocket, -1);
                a.on[8] = false;
            }
            return rule(plain, b, a, s.facts(), true);
        };
        Ruling r = breakShot(4, false);
        CHECK(r.isBreak && !r.badBreak && !r.foul && r.breakRails == 4);
        r = breakShot(3, false);
        CHECK(r.badBreak && r.foul && r.breakRails == 3 && r.provisionalFoul() && !r.finalFoul());
        r = breakShot(0, true);
        CHECK(!r.badBreak && !r.foul && r.keepsTurn);
        // the same 3-rail shot is no break foul when it is not the break (a cushion after contact is enough)
        Shot s(80);
        put(s.rec[0][5], 0, kEvBall, 1);
        for (int i = 0; i < 3; i++) put(s.rec[2 + i][40], 0, kEvCushion, 0);
        CHECK(!rule(plain, b, b, s.facts()).foul);
        // the cue ball's cushions do not count for the break
        Shot c(80);
        put(c.rec[0][5], 0, kEvBall, 1);
        for (int k = 0; k < 6; k++) put(c.rec[0][20 + k], 0, kEvCushion, 0);
        CHECK(rule(plain, b, b, c.facts(), true).badBreak);
        // the 9 in on a legal break wins
        Shot w(80);
        put(w.rec[0][5], 0, kEvBall, 1);
        put(w.rec[9][60], 0, kEvPocket, -1);
        TableState a = b;
        a.on[9] = false;
        CHECK(rule(plain, b, a, w.facts(), true).win);
    }
    {   // F5: the cue ball on top of the 8 is moved to the nearest free place inside the cushions
        XY others[3] = {{0.0f, 0.0f}, {0.2f, 0.2f}, {-0.3f, 0.9f}};
        XY cue{0.01f, 0.0f};
        CHECK(cueOverlap(others, 3, cue) == 0);
        CHECK(cueOverlap(others, 3, XY{0.5f, -0.5f}) == -1);
        XY to;
        CHECK(freeCueSpot(others, 3, cue, to));
        CHECK(cueOverlap(others, 3, to) == -1);
        for (int i = 0; i < 3; i++) CHECK(std::hypot(others[i].x - to.x, others[i].y - to.y) >= kBallD + 0.0019f);
        CHECK(std::hypot(to.x - cue.x, to.y - cue.y) < 0.1f);  // near where it was
        CHECK(std::fabs(to.x) <= kCueMaxX && std::fabs(to.y) <= kCueMaxY);
        // in a corner against the cushions it stays inside them
        XY corner[1] = {{0.56f, 1.17f}};
        CHECK(freeCueSpot(corner, 1, XY{0.565f, 1.18f}, to) && std::fabs(to.x) <= kCueMaxX && std::fabs(to.y) <= kCueMaxY);
        CHECK(cueOverlap(corner, 1, to) == -1);
    }
    {   // the 1.7.0 code windows mean what the takeover relies on
        std::vector<bc::Insn> in;
        std::vector<uint32_t> at;
        // 08E71C: ldr.i32 +0x10 (the first ball's group); push "on the 8"; jne past; push arg1 (shooter's group); push "on the 8"; jeq past
        CHECK(walkSig(*sigNamed("first hit: a ball on the 8 first is a foul"), in, at) && in.size() == 6);
        CHECK(in[0].h == 84 && in[0].d[0] == 0x10 && in[1].h == 46 && static_cast<int32_t>(in[1].u32()) == take::kOnThe8 && in[2].h == 169 &&
              in[2].target(at[2]) == 0x08E7CE);
        CHECK(in[3].h == 3 && in[4].h == 46 && static_cast<int32_t>(in[4].u32()) == take::kOnThe8 && in[5].h == 165 && in[5].target(at[5]) == 0x08E7CE);
        CHECK(walkSig(*sigNamed("first hit: an open shooter is legal"), in, at) && in.size() == 3);
        CHECK(in[0].h == 3 && in[1].h == 46 && static_cast<int32_t>(in[1].u32()) == take::kOpen && in[2].h == 169 && in[2].target(at[2]) == 0x08E7DE);
        // 19C1D9: the entry's state (+0x14) = "off the table"
        CHECK(walkSig(*sigNamed("rest: a ball outside the area is set off the table"), in, at) && in.size() == 5);
        CHECK(in[3].h == 46 && static_cast<int32_t>(in[3].u32()) == take::kSettled && in[4].h == 115 && in[4].d[0] == 0x14);
        // 1787F5: ball 8 (push 8) state (+0x14) == "off the table" and 8-ball: RETURN
        CHECK(walkSig(*sigNamed("turn: nothing while the 8 is off the table"), in, at) && in.size() == 8);
        CHECK(in[1].h == 408 && in[1].u16() == 0x218 && in[3].h == 41 && in[5].h == 84 && in[5].d[0] == 0x14 && in[6].h == 46 &&
              static_cast<int32_t>(in[6].u32()) == take::kSettled && in[7].h == 169);
        // 1787F5's end: the timer's handle stored at +0x200 (operand +8), then RETURN
        CHECK(walkSig(*sigNamed("turn: the ruling's timer at +0x200"), in, at));
        CHECK(in[in.size() - 2].h == 436 && in[in.size() - 2].u16() + 8 == take::kGameTurnTimer && in.back().h == 144);
        CHECK(walkSig(*sigNamed("rest: the wait timer at +0x1E4"), in, at));
        CHECK(in[1].h == 46 && in[1].u32() == 1000 && in[in.size() - 2].h == 436 && in[in.size() - 2].u16() + 8 == take::kGameWaitTimer);
    }

    // ---- 1.7.1: the fitted ball motion against the logged shots (fit_data.inc) ----
    {
        double sum = 0;
        int n = 0;
        float g7rest = -1, g12rest = -1, g9first = -1;
        for (const FitShot& f : kFitShots) {
            XY balls[kBalls] = {};
            bool on[kBalls] = {};
            balls[0] = {f.cx, f.cy};
            on[0] = true;
            if (f.target > 0) {
                balls[f.target] = {f.tx, f.ty};
                on[f.target] = true;
            }
            // the logged strike offsets (the computer's -0.1) are not modelled: the plan always strikes the centre
            static SimTrack tr;
            tr = SimTrack{};
            tr.slot[1] = f.target;
            simulate(balls, on, f.heading, f.power, kSimFull, 99, &tr);
            for (int i = 0; i < f.n; i++) {
                const FitPoint& p = f.pt[i];
                int k = p.slot == 0 ? 0 : 1;
                if (tr.n <= 0) continue;
                int idx = p.frame < 0 ? tr.n - 1 : (p.frame < tr.n ? p.frame : tr.n - 1);
                XY q = tr.at[k][idx];
                double d = std::hypot(q.x - p.x, q.y - p.y);
                sum += d * d < 0.09 ? d * d : 0.09;
                n++;
                if (!strcmp(f.name, "g7") && p.frame < 0) g7rest = static_cast<float>(d);
                if (!strcmp(f.name, "g12") && p.slot == 0 && p.frame < 0) g12rest = static_cast<float>(d);
                if (!strcmp(f.name, "g9") && p.slot == 0 && p.frame == 6) g9first = static_cast<float>(d);
            }
        }
        double ms = sum / (n ? n : 1);
        printf("fit: %d points, mean square %.4f (rms %.3f m); shot g7 (5-cushion kick) rest off by %.3f m, g12 rest %.3f m, g9 contact %.3f m\n", n, ms,
               std::sqrt(ms), g7rest, g12rest, g9first);
        CHECK(n >= 110);
        CHECK(ms < 0.014);
        CHECK(g7rest >= 0 && g7rest < 0.20f);
        CHECK(g12rest >= 0 && g12rest < 0.10f);
        CHECK(g9first >= 0 && g9first < 0.03f);
    }
    {   // the cushion law: a sliding ball comes off narrower (shot 7 of 1.7.0: in 40.8, out 36.8 degrees)
        XY balls[kBalls] = {};
        bool on[kBalls] = {};
        balls[0] = {-0.387f, 0.483f};
        on[0] = true;
        static SimTrack tr;
        tr = SimTrack{};
        simulate(balls, on, 40.79f, 3.461f, kSimFull, 99, &tr);
        // the leg from the first cushion (frame 1) to the second (frame 16): logged (-0.58,+0.31) -> (+0.57,-0.55)
        XY a = tr.at[0][2], b = tr.at[0][14];
        float out = std::atan2(std::fabs(b.y - a.y), std::fabs(b.x - a.x)) * 180.0f / kPi;
        printf("fit: shot 7 kick: off the -x cushion at %.1f degrees from the normal (logged 36.8, in 40.8)\n", out);
        CHECK(out > 35.5f && out < 38.0f);
        // two balls: a rolling cue ball bends forward off the tangent line (shot 13 of 1.7.0: off at ~43 degrees)
        XY b2[kBalls] = {};
        bool o2[kBalls] = {};
        b2[0] = {-0.254f, -1.110f};
        b2[8] = {-0.292f, 0.491f};
        o2[0] = o2[8] = true;
        tr = SimTrack{};
        tr.slot[1] = 8;
        SimOut so = simulate(b2, o2, -89.69f, 4.2f, kSimFull, 99, &tr);
        CHECK(so.first == 8);
        int c = -1;  // the frame of the contact: the 8 starts to move
        for (int i = 1; i < tr.n && c < 0; i++)
            if (std::hypot(tr.at[1][i].x - b2[8].x, tr.at[1][i].y - b2[8].y) > 1e-4f) c = i;
        CHECK(c > 0);
        if (c > 0 && c + 12 < tr.n) {
            XY p0 = tr.at[0][c], p1 = tr.at[0][c + 12];
            float ang = std::atan2(p1.y - p0.y, p1.x - p0.x) * 180.0f / kPi;
            printf("fit: shot 13: the cue ball leaves the 8 at %.1f degrees (logged ~43; the stun tangent is 24.6)\n", ang);
            CHECK(ang > 30.0f && ang < 60.0f);
        }
    }

    // ---- 1.7.1: the planner on the tables of the computer's shots in the 1.7.0 game ----
    {
        int differ = 0;
        for (const ReplayShot& rs : kReplay170) {
            XY balls[kBalls] = {};
            bool on[kBalls] = {};
            for (int i = 0; i < 10; i++) {
                balls[i] = rs.pos[i];
                on[i] = rs.on[i];
            }
            int target = rs.lowest;  // slot n is ball n (no swap)
            SimOut old = simulate(balls, on, rs.heading, rs.power, kSimFull);
            ShotChoice c = chooseShot(balls, on, target);
            SimOut now = simulate(balls, on, c.heading, c.power, kSimFull);
            bool changed = headingGap(c.heading, rs.heading) > 0.5f || std::fabs(c.power - rs.power) > 0.15f;
            differ += changed;
            printf("replay shot %2d (the %d): 1.7.0 played heading %8.2f power %.2f -> sim: first %d, cue ball %s%s | 1.7.1: %s heading %8.2f power "
                   "%.2f margin %.1f -> sim: first %d, the %d %s, cue ball %s at (%+.2f,%+.2f)%s%s; %d pot(s) turned down for the cue ball\n",
                   rs.shot, rs.lowest, rs.heading, rs.power, old.first, old.cueIn ? "IN a pocket" : old.cueNear ? "at a pocket mouth" : "up", rs.cueIn170 ? " (scratched in the game)" : "",
                   shotKindName(c.kind), c.heading, c.power, c.margin, now.first, target, now.pocketOf[target] >= 0 ? "in" : "not in",
                   now.cueIn ? "IN a pocket" : "up", now.rest[0].x, now.rest[0].y, c.risky ? ", risky" : "", c.cueNear ? ", near a pocket" : "", c.rejected);
            CHECK(c.kind != kShotNone);
            CHECK(!now.cueIn);  // the new plan never sends the cue ball into a pocket in the model
            if (rs.shot == 13) CHECK(old.cueIn || old.cueNear);  // the model takes the two scratches of 1.7.0 to a pocket's mouth ...
            if (rs.cueIn170) CHECK(changed && c.power < rs.power - 0.5f);  // ... and plays those shots softer
            if (c.kind == kShotPot) CHECK(c.power < 4.2f && now.pocketOf[target] == c.pocket);
            if (c.kind == kShotKick || c.kind == kShotKick2 || c.kind == kShotDirect) CHECK(now.first == target);
            if (rs.shot == 7) CHECK(old.first != 4);  // the 1.7.0 kick at the 4 misses in the model too (it hit nothing)
        }
        printf("replay: the 1.7.1 planner plays %d of the %d logged computer shots differently\n", differ, static_cast<int>(sizeof(kReplay170) / sizeof(kReplay170[0])));
    }
    {   // power: the lowest that still pots (a straight pot does not need 4.2)
        XY balls[kBalls] = {};
        bool on[kBalls] = {};
        balls[0] = {0.0f, 0.3f};
        balls[1] = {0.0f, -0.6f};
        on[0] = on[1] = true;
        ShotChoice c = chooseShot(balls, on, 1);
        CHECK(c.kind == kShotPot);
        CHECK(c.power < 3.0f);
        Played lower = play(balls, on, 1, c.heading, c.power - 0.3f, c.pocket);
        Played at = play(balls, on, 1, c.heading, c.power, c.pocket);
        CHECK(at.potted && !at.cueIn);
        CHECK(!lower.potted || lower.cueIn || play(balls, on, 1, c.heading, (c.power - 0.3f) * 0.9f, c.pocket).cueIn ||
              play(balls, on, 1, c.heading, (c.power - 0.3f) * 1.1f, c.pocket).cueIn);
        // a straight pot into a corner with the cue ball right behind: the stun/follow carries the cue ball in at high power
        XY b2[kBalls] = {};
        bool o2[kBalls] = {};
        b2[0] = {-0.083f, 0.049f};
        b2[1] = {0.50f, -1.00f};
        o2[0] = o2[1] = true;
        float h = headingFor(b2[1].x - b2[0].x, b2[1].y - b2[0].y);
        CHECK(simulate(b2, o2, h, 4.2f, kSimFull).cueIn);  // the 1.7.0 power follows it in
        ShotChoice c2 = chooseShot(b2, o2, 1);
        CHECK(c2.kind != kShotNone && !simulate(b2, o2, c2.heading, c2.power, kSimFull).cueIn);
    }
    {   // the simulation's pockets: a ball sent into a corner goes in, one along a cushion's middle comes back
        XY balls[kBalls] = {};
        bool on[kBalls] = {};
        balls[0] = {0.3f, 0.9f};
        on[0] = true;
        SimOut o = simulate(balls, on, headingFor(kPocket[0].x - 0.3f, kPocket[0].y - 0.9f), 2.0f, kSimFull);
        CHECK(o.cueIn && o.cuePocket == 0);
        o = simulate(balls, on, headingFor(1.0f, 0.0f), 2.0f, kSimFull);
        CHECK(!o.cueIn);
        // into the side pocket straight across
        balls[0] = {0.0f, 0.0f};
        o = simulate(balls, on, headingFor(-1.0f, 0.0f), 2.0f, kSimFull);
        CHECK(o.cueIn && o.cuePocket == 5);
        CHECK(inMouth(XY{kCushX, 0.05f}, 0, kMouthCorner, kMouthSide) && !inMouth(XY{kCushX, 0.5f}, 0, kMouthCorner, kMouthSide));
        CHECK(inMouth(XY{0.55f, kCushY}, 2, kMouthCorner, kMouthSide) && !inMouth(XY{0.50f, kCushY}, 2, kMouthCorner, kMouthSide));
    }

    // ---- 1.7.1: the turn bits on the computer's shots, the win, the late 9, the bih log, the 8's group ----
    {
        TableState b = nineBallTable();
        Shot wrong(60);  // the 3 first: a final foul
        put(wrong.rec[0][10], 0, kEvBall, 3);
        Ruling r = rule(plain, b, b, wrong.facts());
        // your shot: at once, as in 1.7.0
        CHECK(motionBits(r, false).foul && !motionBits(r, false).held);
        // the computer's: held while its shot is not about to end, then written
        MotionBits m = motionBits(r, false, true, false);
        CHECK(!m.foul && !m.keep && m.held);
        CHECK(take::motionFlags(0x08000000u | take::kLegalPot, r, false, true, false) == 0x08000000u);  // neither bit while held
        CHECK(motionBits(r, false, true, true).foul);
        CHECK(take::motionFlags(0x08000000u, r, false, true, true) == (0x08000000u | take::kFoul));
        // a provisional foul on the computer's shot: near the rest and about to end
        Shot none(60);
        Ruling nh = rule(plain, b, b, none.facts());
        CHECK(!motionBits(nh, true, true, false).foul && motionBits(nh, true, true, false).held);
        CHECK(motionBits(nh, true, true, true).foul);
        CHECK(!motionBits(nh, false, true, true).foul && !motionBits(nh, false, true, true).held);  // not yet a foul at all
        // a legal pot on the computer's shot keeps the table at once (nothing held)
        Shot pot(60);
        put(pot.rec[0][10], 0, kEvBall, 1);
        put(pot.rec[2][30], 0, kEvPocket, -1);
        TableState a = b;
        a.on[2] = false;
        Ruling pr = rule(plain, b, a, pot.facts());
        CHECK(motionBits(pr, false, true, false).keep && !motionBits(pr, false, true, false).held);
        // the shot will be over before 19382B's 3.5 s, or not
        CHECK(aiShortShot(1000.0f, 0.10f));    // 1.0 s + 1.1 s
        CHECK(!aiShortShot(1000.0f, 0.30f));   // 1.0 s + 3.3 s
        CHECK(!aiShortShot(3000.0f, 0.01f));
        static_assert(kAiStopSpeed < 0.10f && kAiStopSpeed > 0.005f, "a few ticks before the script's rest");
    }
    {   // the scratch is not taken from a pocket index alone while the cue ball is still on the bed
        TableState b = nineBallTable();
        Shot s(60);
        put(s.rec[0][10], 0, kEvBall, 1);
        TableState a = b;
        a.pocket[0] = 5;  // the game gave it a pocket; no pocket event yet, still on the bed
        XY pos[kBalls] = {};
        pos[0] = {-0.68f, -0.01f};
        ShotFacts f = s.facts();
        CHECK(!rule(plain, b, motionTable(a, pos, f), f).scratch);
        CHECK(rule(plain, b, a, f).scratch);  // at the rest the pocket index counts, as before
        put(s.rec[0][40], 0, kEvPocket, -1);   // the event: now it is a scratch
        f = s.facts();
        CHECK(rule(plain, b, motionTable(a, pos, f), f).scratch);
        TableState off = b;  // off the bed with a pocket index (the record full): a scratch too
        off.on[0] = false;
        off.pocket[0] = 5;
        Shot s2(60);
        put(s2.rec[0][10], 0, kEvBall, 1);
        CHECK(rule(plain, b, motionTable(off, pos, s2.facts()), s2.facts()).scratch);
    }
    {   // the win waits for the cue ball
        CHECK(cueSettled(XY{0.0f, 0.0f}, XY{0.0f, 0.0f}, true));
        CHECK(cueSettled(XY{0.6f, 1.2f}, XY{0.0f, 0.0f}, false));      // off the bed
        CHECK(!cueSettled(XY{0.4f, 1.0f}, XY{0.5f, 0.5f}, true));      // rolling at a corner
        CHECK(cueSettled(XY{0.0f, 0.6f}, XY{0.10f, 0.0f}, true));      // slow, far from every pocket
        CHECK(cueSettled(XY{0.60f, 1.22f}, XY{0.02f, 0.0f}, true));    // practically stopped, even at a pocket
        CHECK(!cueSettled(XY{0.0f, 0.6f}, XY{1.5f, 0.0f}, true));      // fast
        // the 9 down after the script ruled: spotted, not a win
        TableState b = nineBallTable();
        for (int i = 1; i < 9; i++) b.on[i] = false;
        Shot s(60);
        put(s.rec[0][10], 0, kEvBall, 9);
        put(s.rec[9][50], 0, kEvPocket, -1);
        TableState a = b;
        a.on[9] = false;
        Ruling r = rule(plain, b, a, s.facts());
        CHECK(r.win);
        CHECK(lateNine(r, true, false) && !lateNine(r, true, true) && !lateNine(r, false, false));
        Ruling foul = r;
        foul.win = false;
        CHECK(!lateNine(foul, true, false));
        // planEnd: the undo restores the old winner
        take::EndWrite e = take::planEnd(foul, true, 1, 255, 255, -1);
        CHECK(e.write && e.over == 0 && e.winner == -1);
    }
    {   // the bih log line: not in the first second after a hit, not in motion
        CHECK(!bihLogAllowed(false, 200, true));
        CHECK(bihLogAllowed(false, 1500, true));
        CHECK(bihLogAllowed(false, 0, false));
        CHECK(!bihLogAllowed(true, 5000, true));
    }
    {   // the ball 8 group: remembered when written, put back for 8-ball
        FakeGame g;
        take::View v;
        CHECK(g.view(v) == nullptr);
        take::Write w[take::kMaxBaseWrites];
        int n = take::planBase(v, w, take::kMaxBaseWrites);
        uint64_t wrote = 0;
        for (int i = 0; i < n; i++) {
            if (take::isGroup8Write(w[i])) wrote = w[i].addr;
            g.mem.apply(w[i]);
        }
        CHECK(wrote == g.entry(8) + take::kEntryGroup);
        CHECK(g.view(v) == nullptr && v.ball[8].group == take::kSolids);
        take::Write back;
        CHECK(take::planRestore8(v, wrote, back));
        CHECK(back.was == static_cast<uint32_t>(take::kSolids) && back.now == static_cast<uint32_t>(take::kOnThe8) && back.addr == wrote);
        g.mem.apply(back);
        CHECK(g.view(v) == nullptr && v.ball[8].group == take::kOnThe8);
        CHECK(!take::planRestore8(v, wrote, back));               // already "on the 8"
        CHECK(!take::planRestore8(v, 0, back));                   // nothing written in this session
        CHECK(!take::planRestore8(v, wrote + 0x20, back));        // another cell
        // the players' group writes are not taken for the 8's
        for (int i = 0; i < n; i++)
            if (w[i].addr != wrote) CHECK(!take::isGroup8Write(w[i]));
    }

    // ---- 1.8.0: the opponent's skill (src\skill.hpp) -------------------------------------------------------------
    {
        // random mid-game tables: the cue ball and 1 to 7 balls of 1..9 in a row of numbers, the lowest on
        SkillRng g(12345);
        struct Tbl {
            XY b[kBalls];
            bool on[kBalls];
            int target;
            ShotChoice plan;
        };
        std::vector<Tbl> ts;
        while (ts.size() < 150) {
            Tbl t{};
            for (int i = 0; i < kBalls; i++) {
                t.on[i] = false;
                t.b[i] = XY{0.70f, 0};
            }
            auto place = [&](int slot) {
                for (int a = 0; a < 200; a++) {
                    XY p{(g.uni() * 2 - 1) * 0.53f, (g.uni() * 2 - 1) * 1.14f};
                    bool ok = true;
                    for (int j = 0; j < kBalls; j++)
                        if (t.on[j] && lenOf(XY{p.x - t.b[j].x, p.y - t.b[j].y}) < kBallD * 1.1f) ok = false;
                    if (ok) {
                        t.b[slot] = p;
                        t.on[slot] = true;
                        return;
                    }
                }
            };
            place(0);
            int k = 1 + static_cast<int>(g.uni() * 7);
            int start = 1 + static_cast<int>(g.uni() * (10 - k));
            for (int n = start; n < start + k && n <= 9; n++) place(n);
            t.target = -1;
            for (int n = 1; n <= 9 && t.target < 0; n++)
                if (t.on[n]) t.target = n;
            if (t.target < 0) continue;
            t.plan = chooseShot(t.b, t.on, t.target);
            if (t.plan.kind == kShotNone) continue;
            ts.push_back(t);
        }
        // difficulty 100 is the 1.7.1 planner exactly; chooseShot's new allowPot defaults to the old behaviour
        int same = 0, potsPlanned = 0;
        for (size_t i = 0; i < ts.size(); i++) {
            const Tbl& t = ts[i];
            SkillOut o = applySkill(t.b, t.on, t.target, t.plan, 100, i);
            if (!o.changed && !o.safety && o.shot.kind == t.plan.kind && o.shot.heading == t.plan.heading && o.shot.power == t.plan.power) same++;
            potsPlanned += t.plan.kind == kShotPot;
            if (i < 20) {
                ShotChoice again = chooseShot(t.b, t.on, t.target, true);
                CHECK(again.kind == t.plan.kind && again.heading == t.plan.heading && again.power == t.plan.power);
                ShotChoice noPot = chooseShot(t.b, t.on, t.target, false);
                CHECK(noPot.kind != kShotPot);
            }
        }
        CHECK(same == static_cast<int>(ts.size()));
        CHECK(potsPlanned >= 60);
        // the same seed, the same shot; other seeds, other shots
        {
            const Tbl& t = ts[3];
            SkillOut a = applySkill(t.b, t.on, t.target, t.plan, 35, 777), b = applySkill(t.b, t.on, t.target, t.plan, 35, 777);
            CHECK(a.shot.heading == b.shot.heading && a.shot.power == b.shot.power && a.safety == b.safety && a.draws == b.draws);
            int differ = 0;
            for (uint64_t s = 1; s <= 10; s++) differ += applySkill(t.b, t.on, t.target, t.plan, 35, s).shot.heading != a.shot.heading;
            CHECK(differ >= 8);
        }
        // the knobs fall as the difficulty rises
        for (int d = 0; d < 100; d += 5) {
            SkillParams lo = skillParams(d), hi = skillParams(d + 5);
            CHECK(hi.aimSigma <= lo.aimSigma && hi.powerSigma <= lo.powerSigma && hi.safetyChance <= lo.safetyChance && hi.keepFoul <= lo.keepFoul);
        }
        CHECK(skillParams(100).aimSigma == 0 && skillParams(-5).e == 1.0f && skillParams(250).e == 0.0f);
        // over many seeded trials: pots made, fouls, wrong ball first
        const int ds[] = {0, 20, 35, 50, 70, 85, 100};
        float potRate[7] = {}, wrongRate[7] = {}, foulRate[7] = {}, easyRate[7] = {};
        const int K = 8;
        for (int di = 0; di < 7; di++) {
            int shots = 0, made = 0, wrong = 0, legal = 0, safeties = 0, scratch = 0, easy = 0, easyMade = 0;
            for (size_t i = 0; i < ts.size(); i++) {
                const Tbl& t = ts[i];
                for (int r = 0; r < K; r++) {
                    SkillOut o = applySkill(t.b, t.on, t.target, t.plan, ds[di], i * 1000 + r);
                    shots++;
                    if (t.plan.kind == kShotPot && o.potted) made++;
                    if (t.plan.kind == kShotPot && potHardness(t.plan) < 0.25f) {
                        easy++;
                        easyMade += o.potted;
                    }
                    if (t.plan.kind == kShotPot && o.safety) safeties++;
                    wrong += o.first != t.target;
                    legal += o.legal;
                    scratch += o.cueIn;
                    // never an absurd shot: within 6 degrees of the plan (or the safety's)
                    if (!o.safety) CHECK(headingGap(o.shot.heading, t.plan.heading) <= 6.0f + 1e-3f);
                }
            }
            potRate[di] = 100.0f * made / (potsPlanned * K);
            wrongRate[di] = 100.0f * wrong / shots;
            foulRate[di] = 100.0f * (shots - legal) / shots;
            easyRate[di] = easy ? 100.0f * easyMade / easy : 100.0f;
            printf("skill %3d: planned pots made %5.1f%% (easy ones %5.1f%%), turned down for a safety %4.1f%%; fouls %4.1f%% (wrong ball first or "
                   "none %4.1f%%, scratch %4.1f%%) over %d shots\n",
                   ds[di], potRate[di], easyRate[di], 100.0f * safeties / (potsPlanned * K), foulRate[di], wrongRate[di], 100.0f * scratch / shots, shots);
        }
        for (int di = 0; di + 1 < 7; di++) CHECK(potRate[di] <= potRate[di + 1] + 2.0f);  // more pots as it rises
        CHECK(potRate[6] >= 99.0f && foulRate[6] <= 0.5f);                                   // 100: the planner
        CHECK(potRate[2] >= 45.0f && potRate[2] <= 65.0f);                                   // 35: misses a real share
        CHECK(easyRate[2] >= 72.0f && easyRate[2] <= 92.0f);                                 // ... but makes most easy ones
        CHECK(easyRate[5] >= 90.0f);                                                         // 85: nearly all easy ones
        CHECK(potRate[0] >= 15.0f && potRate[0] <= potRate[2]);
        CHECK(foulRate[2] <= 6.0f && foulRate[0] <= 10.0f);                                  // fouls rare-ish
        CHECK(wrongRate[0] <= 4.0f && wrongRate[2] <= 2.0f);                                 // the lowest ball first, mostly
        for (int di = 4; di < 7; di++) CHECK(wrongRate[di] <= 0.5f);                         // 70 and up: practically never
    }

    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
