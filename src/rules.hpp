// NineBall rules and table geometry: no Windows, no game calls, so tests\rules_test.cpp can run it.
//
// Everything here is in the pool table's own coordinates, as the game's pool simulation keeps them
// (game build 1.0.2.1; read from the simulation code, see docs\game-notes.md):
//   x across the table, y along it, origin at the middle of the bed, metres.
//   The cue ball starts on the head spot (0, +0.6465); the rack's apex ball is on the foot spot
//   (0, -0.6465) and the rack runs towards -y.
//   Ball slot 0 is the cue ball; slots 1..15 are the object balls 1..15.

#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

namespace nb {

inline constexpr int kBalls = 16;
inline constexpr float kBallR = 0.0355f;          // ball radius
inline constexpr float kBallD = 0.071f;           // ball diameter: centres of touching balls
inline constexpr float kRowStep = 0.0614878f;     // between rows of a tight rack (D * sin 60)
inline constexpr float kFootY = -0.6465f;
inline constexpr float kHalfW = 0.683f;           // a ball is "on the table" while |x| < kHalfW
inline constexpr float kHalfL = 1.293f;           // and |y| < kHalfL
inline constexpr float kBedZ = 0.0355f;           // height of a ball's centre on the bed
inline constexpr float kOutZ = -0.1835f;          // where the game keeps a ball that is out of play
inline constexpr int kMaxFrames = 300;            // most frames the game records for one shot

struct XY {
    float x = 0.0f, y = 0.0f;
};

// The game's own 8-ball rack, by ball slot (PLACE_POOL_BALLS with its flag off).
inline constexpr XY kDefaultRack[kBalls] = {
    {0.0f, 0.6465f},       {0.0f, -0.6465f},      {-0.0355f, -0.70799f}, {-0.071f, -0.76948f},
    {-0.1065f, -0.83096f}, {0.142f, -0.89245f},   {-0.071f, -0.89245f},  {0.0355f, -0.83096f},
    {0.0f, -0.76948f},     {0.0355f, -0.70799f},  {0.071f, -0.76948f},   {0.1065f, -0.83096f},
    {-0.142f, -0.89245f},  {0.071f, -0.89245f},   {-0.0355f, -0.83096f}, {0.0f, -0.89245f},
};

// The six pockets, by the game's pocket index.
inline constexpr XY kPocket[6] = {
    {0.645f, 1.261f}, {-0.645f, 1.261f}, {0.645f, -1.261f}, {-0.645f, -1.261f}, {0.695f, 0.0f}, {-0.695f, 0.0f},
};

// The nine places of the diamond: 0 the apex on the foot spot, 4 the centre, 8 the back.
inline constexpr XY kDiamond[9] = {
    {0.0f, kFootY},
    {-kBallD * 0.5f, kFootY - kRowStep},      {kBallD * 0.5f, kFootY - kRowStep},
    {-kBallD, kFootY - 2 * kRowStep},         {0.0f, kFootY - 2 * kRowStep},      {kBallD, kFootY - 2 * kRowStep},
    {-kBallD * 0.5f, kFootY - 3 * kRowStep},  {kBallD * 0.5f, kFootY - 3 * kRowStep},
    {0.0f, kFootY - 4 * kRowStep},
};
// The places the balls 2..8 share, in any order.
inline constexpr int kFreePlaces[7] = {1, 2, 3, 5, 6, 7, 8};

// Where a ball taken out of play is put: the middle of a side pocket, which is outside the game's
// "on the table" bounds, so the game itself drops it below the bed and stops simulating it.
inline constexpr XY kParkA = {0.695f, 0.0f};
inline constexpr XY kParkB = {-0.695f, 0.0f};

inline bool onBed(float x, float y) {
    return std::fabs(x) < kHalfW && std::fabs(y) < kHalfL;
}

// Which ball slot plays which 9-ball number. Normally slot n is ball n. With swap89 the game's
// 8-ball (slot 8) plays the 9 and slot 9 plays the 8: a workaround for a game script that ends the
// game when its 8-ball goes down.
struct Roles {
    bool swap89 = false;
    int slotOf(int role) const {
        if (role < 1 || role > 9) return -1;
        if (swap89 && role == 8) return 9;
        if (swap89 && role == 9) return 8;
        return role;
    }
    // 0 for the cue ball and for the slots 10..15, which are not in a 9-ball game.
    int roleOf(int slot) const {
        if (slot < 1 || slot > 9) return 0;
        if (swap89 && slot == 8) return 9;
        if (swap89 && slot == 9) return 8;
        return slot;
    }
};

struct RackPlan {
    XY pos[kBalls];        // slot 0 is not used: the cue ball is left where the game put it
    bool parked[kBalls];   // out of play
};

// order: the balls 2..8 in the order they fill kFreePlaces. False if it is not a permutation of 2..8.
inline bool makeRack(const Roles& roles, const int order[7], RackPlan& plan) {
    bool seen[10] = {};
    for (int i = 0; i < 7; i++) {
        if (order[i] < 2 || order[i] > 8 || seen[order[i]]) return false;
        seen[order[i]] = true;
    }
    for (int s = 0; s < kBalls; s++) {
        plan.pos[s] = XY{};
        plan.parked[s] = false;
    }
    plan.pos[roles.slotOf(1)] = kDiamond[0];
    plan.pos[roles.slotOf(9)] = kDiamond[4];
    for (int i = 0; i < 7; i++) plan.pos[roles.slotOf(order[i])] = kDiamond[kFreePlaces[i]];
    for (int s = 10; s < kBalls; s++) {
        plan.pos[s] = s < 13 ? kParkA : kParkB;
        plan.parked[s] = true;
    }
    return true;
}

// ---- what happened in a shot, from the game's own record of it -----------------------------------
// For each ball the game records up to 300 frames of a shot, and for each frame up to four events.
// One frame's events, as they lie in memory (0x90 bytes):
struct RawEvent {
    float pos[4][4];     // where; the fourth value is not a position
    float vel[4][4];     // the ball's velocity; the fourth value, read as an int, is the other ball
    int32_t type[4];     // -1 none, 0 cushion, 1 another ball, 2 pocket
};
static_assert(sizeof(RawEvent) == 0x90, "one frame's events are 0x90 bytes in the game");

inline constexpr int kEvCushion = 0, kEvBall = 1, kEvPocket = 2;

inline int eventOther(const RawEvent& e, int slot) {
    return std::bit_cast<int32_t>(e.vel[slot][3]);
}

struct ShotFacts {
    int firstHit = -1;        // the slot of the first ball the cue ball touched; -1 none
    int contactFrame = -1;
    int contactEvent = -1;    // which of that frame's four events
    bool railAfter = false;   // a ball touched a cushion after that contact
    bool pocketEv[kBalls] = {};
    int cushions[kBalls] = {};
    int ballHits[kBalls] = {};
};

// The cue ball's frames first: finds the first contact.
inline void scanCueBall(const RawEvent* ev, int frames, ShotFacts& f) {
    for (int k = 0; k < frames && f.firstHit < 0; k++)
        for (int j = 0; j < 4; j++) {
            if (ev[k].type[j] != kEvBall) continue;
            int other = eventOther(ev[k], j);
            if (other < 1 || other >= kBalls) continue;  // not a ball slot: not what we think it is
            f.firstHit = other;
            f.contactFrame = k;
            f.contactEvent = j;
            break;
        }
}

// Then every ball (the cue ball too): cushions, pockets, and whether a cushion came after the contact.
inline void scanBall(int ball, const RawEvent* ev, int frames, ShotFacts& f) {
    if (ball < 0 || ball >= kBalls) return;
    for (int k = 0; k < frames; k++)
        for (int j = 0; j < 4; j++) {
            int t = ev[k].type[j];
            if (t == kEvPocket) f.pocketEv[ball] = true;
            if (t == kEvBall) f.ballHits[ball]++;
            if (t != kEvCushion) continue;
            f.cushions[ball]++;
            if (f.contactFrame < 0) continue;
            // In the contact's own frame the cue ball's events are in order; another ball's cushion
            // in that frame is taken as after it.
            if (k > f.contactFrame || (k == f.contactFrame && (ball != 0 || j > f.contactEvent))) f.railAfter = true;
        }
}

// ---- the ruling ----------------------------------------------------------------------------------
struct TableState {
    bool on[kBalls] = {};      // on the bed
    int pocket[kBalls] = {};   // the pocket it went into, -1 none
};

struct Ruling {
    bool valid = false;        // false: no 9-ball object ball was on the table before the shot
    int lowest = 0;            // the ball that had to be hit first
    int firstRole = 0;         // the 9-ball number of the first ball hit, 0 none or not a 9-ball ball
    bool scratch = false, noHit = false, wrongBall = false, noRail = false;
    bool foul = false;
    int pocketed[9] = {};      // the 9-ball numbers that went down, lowest first
    int nPocketed = 0;
    bool nineDown = false;
    bool win = false;          // the 9 on a legal shot
    bool respotNine = false;   // the 9 on a foul: back on the table
    bool keepsTurn = false;    // legal and a ball went down
    int nextLowest = 0;        // the ball that is on for the next shot (after a respot); 0 none
};

// A slot went down in this shot: it was on the bed before, and now it is off it, or in a pocket,
// or the game recorded a pocket for it (the game may have put the cue ball back already).
inline bool wentDown(int slot, const TableState& before, const TableState& after, const ShotFacts& f) {
    return before.on[slot] && (!after.on[slot] || after.pocket[slot] >= 0 || f.pocketEv[slot]);
}

inline int lowestOn(const Roles& roles, const TableState& t) {
    for (int role = 1; role <= 9; role++)
        if (t.on[roles.slotOf(role)]) return role;
    return 0;
}

// World Pool-Billiard Association 9-ball, one shot: the lowest ball must be the first one hit; after
// that contact a ball must go down or any ball must touch a cushion; the cue ball must stay up.
// Not covered: the push-out, the three-foul rule, balls driven off the table, the break's own
// four-balls-to-a-cushion rule.
inline Ruling rule(const Roles& roles, const TableState& before, const TableState& after, const ShotFacts& f) {
    Ruling r;
    r.lowest = lowestOn(roles, before);
    if (r.lowest == 0) return r;
    r.valid = true;
    for (int role = 1; role <= 9; role++)
        if (wentDown(roles.slotOf(role), before, after, f)) r.pocketed[r.nPocketed++] = role;
    r.nineDown = wentDown(roles.slotOf(9), before, after, f);
    r.scratch = wentDown(0, before, after, f);
    r.noHit = f.firstHit < 0;
    r.firstRole = r.noHit ? 0 : roles.roleOf(f.firstHit);
    r.wrongBall = !r.noHit && r.firstRole != r.lowest;
    r.noRail = !r.noHit && r.nPocketed == 0 && !f.railAfter;
    r.foul = r.scratch || r.noHit || r.wrongBall || r.noRail;
    r.win = r.nineDown && !r.foul;
    r.respotNine = r.nineDown && r.foul;
    r.keepsTurn = !r.foul && r.nPocketed > 0;
    TableState next = after;
    for (int role = 1; role <= 9; role++)
        if (wentDown(roles.slotOf(role), before, after, f)) next.on[roles.slotOf(role)] = false;
    if (r.respotNine) next.on[roles.slotOf(9)] = true;
    if (r.win) next.on[roles.slotOf(9)] = false;
    r.nextLowest = r.win ? 0 : lowestOn(roles, next);
    return r;
}

// Where a ball goes back on the table: the foot spot, or if a ball is in the way, the nearest free
// place on the long string towards the foot rail, and failing that towards the head of the table.
inline bool findSpot(const XY* others, int n, XY& out) {
    const float clear = kBallD + 0.0008f;
    auto freeAt = [&](float y) {
        for (int i = 0; i < n; i++) {
            float dx = others[i].x, dy = others[i].y - y;
            if (dx * dx + dy * dy < clear * clear) return false;
        }
        return true;
    };
    const float lowest = -kHalfL + kBallR + 0.002f, highest = kHalfL - kBallR - 0.002f;
    for (float y = kFootY; y >= lowest; y -= 0.0005f)
        if (freeAt(y)) { out = XY{0.0f, y}; return true; }
    for (float y = kFootY; y <= highest; y += 0.0005f)
        if (freeAt(y)) { out = XY{0.0f, y}; return true; }
    return false;
}

// ---- keeping the cue ball where it stopped -----------------------------------------------------------
// The game's own 8-ball script moves the cue ball between shots (it gives ball in hand by its rules).
// After a shot the 9-ball ruling calls legal, the plugin puts the cue ball back where it stopped.

// Whether a ruling wants the cue ball to stay where the shot left it: a legal shot that did not win
// and left the cue ball on the bed. A foul (a scratch too) leaves the placing to the game.
inline bool keepCueAfter(const Ruling& r, bool cueOn) {
    return r.valid && !r.foul && !r.win && cueOn;
}

// The game moved the cue ball away from where the shot left it (or took it off the bed).
inline bool cueMoved(const XY& rest, bool cueOn, float x, float y, float minDist = 0.02f) {
    if (!cueOn) return true;
    float dx = x - rest.x, dy = y - rest.y;
    return dx * dx + dy * dy >= minDist * minDist;
}

// The cue ball is back at the place the plugin put it (within a few millimetres).
inline bool cueBack(const XY& rest, bool cueOn, float x, float y) {
    return cueOn && !cueMoved(rest, true, x, y, 0.005f);
}

// The place is free of the other balls on the bed.
inline bool cueSpotFree(const XY* others, int n, const XY& spot) {
    const float clear = kBallD * 0.98f;
    for (int i = 0; i < n; i++) {
        float dx = others[i].x - spot.x, dy = others[i].y - spot.y;
        if (dx * dx + dy * dy < clear * clear) return false;
    }
    return true;
}

// ---- the opponent's shot (ai_nine) -------------------------------------------------------------------
// The game's cue heading, as MISC::_HIT_POOL_CUE_BALL takes it and the simulation keeps it at +0xBD0A4,
// is in degrees in table coordinates and points from the cue ball back along the cue: the cue ball
// travels at atan2(dy, dx) = heading - 180. Read from the 1.2.1 session: four shots whose first tick
// moved the cue ball by (+0.002,-0.235) at 90.437, (-0.050,-0.083) at 58.918, (-0.090,+0.219) at
// -67.669 and (+0.092,-0.127) at -233.929 all agree within a degree.
inline constexpr float kPi = 3.14159265358979f;

inline float normDeg(float d) {
    d = std::fmod(d, 360.0f);
    if (d <= -180.0f) d += 360.0f;
    if (d > 180.0f) d -= 360.0f;
    return d;
}

// The heading that sends the cue ball along (dx, dy).
inline float headingFor(float dx, float dy) {
    return normDeg(std::atan2(dy, dx) * 180.0f / kPi + 180.0f);
}

// The direction (unit) the cue ball travels for a heading.
inline XY travelOf(float heading) {
    float a = (heading - 180.0f) * kPi / 180.0f;
    return XY{std::cos(a), std::sin(a)};
}

// The smallest angle between two headings, degrees.
inline float headingGap(float a, float b) {
    return std::fabs(normDeg(a - b));
}

// Distance from point p to the segment a-b.
inline float segDist(XY a, XY b, XY p) {
    float vx = b.x - a.x, vy = b.y - a.y, wx = p.x - a.x, wy = p.y - a.y;
    float l2 = vx * vx + vy * vy;
    float t = l2 > 0 ? (wx * vx + wy * vy) / l2 : 0.0f;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float dx = a.x + t * vx - p.x, dy = a.y + t * vy - p.y;
    return std::sqrt(dx * dx + dy * dy);
}

struct AimPlan {
    bool ok = false;
    int target = -1;      // slot aimed at
    int pocket = -1;      // pocket index, -1 = a plain hit on the target's centre
    XY aim;               // where the cue ball's centre is sent (the ghost ball)
    float cut = 0;        // cut angle, degrees
    float heading = 0, power = 0;
};

// A shot at slot `target` for a cue ball at balls[0]; on[i] says which slots are on the bed.
// Tries every pocket with a ghost-ball aim whose two paths are clear of the other balls and whose
// cut is under 70 degrees, scoring shorter and straighter shots higher. With no such pocket it
// hits the target full in the face (direction cue -> target). Power grows with the distances,
// between 1.7 and 4.2 (the game's own shots in 1.2.1 used 1.65 to 3.65, 5.5 on the break).
inline AimPlan planShot(const XY* balls, const bool* on, int target) {
    AimPlan p;
    if (target <= 0 || target >= kBalls || !on[0] || !on[target]) return p;
    const XY c = balls[0], t = balls[target];
    float best = 1e9f;
    for (int k = 0; k < 6; k++) {
        XY pk = kPocket[k];
        float ux = pk.x - t.x, uy = pk.y - t.y, ul = std::sqrt(ux * ux + uy * uy);
        if (ul < 1e-4f) continue;
        ux /= ul;
        uy /= ul;
        XY g{t.x - kBallD * ux, t.y - kBallD * uy};
        float gx = g.x - c.x, gy = g.y - c.y, gl = std::sqrt(gx * gx + gy * gy);
        if (gl < 1e-4f) continue;
        float cosCut = (gx * ux + gy * uy) / gl;
        float cut = std::acos(cosCut < -1 ? -1 : cosCut > 1 ? 1 : cosCut) * 180.0f / kPi;
        if (cut > 70.0f) continue;
        bool clear = true;
        for (int i = 1; i < kBalls && clear; i++) {
            if (i == target || !on[i]) continue;
            if (segDist(c, g, balls[i]) < kBallD * 0.98f) clear = false;
            if (segDist(t, pk, balls[i]) < kBallD * 0.98f) clear = false;
        }
        if (!clear) continue;
        float score = gl + 1.5f * ul + cut / 25.0f;
        if (score < best) {
            best = score;
            p.ok = true;
            p.pocket = k;
            p.aim = g;
            p.cut = cut;
            float pw = 1.7f + 0.9f * gl + 1.2f * ul / (cosCut > 0.3f ? cosCut : 0.3f);
            p.power = pw < 1.7f ? 1.7f : pw > 4.2f ? 4.2f : pw;
        }
    }
    if (!p.ok) {
        float dx = t.x - c.x, dy = t.y - c.y, d = std::sqrt(dx * dx + dy * dy);
        if (d < 1e-4f) return p;
        p.ok = true;
        p.pocket = -1;
        p.aim = t;
        p.cut = 0;
        float pw = 2.0f + 1.0f * d;
        p.power = pw > 3.5f ? 3.5f : pw;
    }
    p.target = target;
    p.heading = headingFor(p.aim.x - c.x, p.aim.y - c.y);
    return p;
}

// Which ball a cue ball sent along `heading` touches first (a swept circle against the others), or -1.
inline int firstContact(const XY* balls, const bool* on, float heading) {
    XY d = travelOf(heading);
    const XY c = balls[0];
    int bestI = -1;
    float bestT = 1e9f;
    for (int i = 1; i < kBalls; i++) {
        if (!on[i]) continue;
        float wx = balls[i].x - c.x, wy = balls[i].y - c.y;
        float along = wx * d.x + wy * d.y;
        if (along <= 0) continue;
        float perp2 = wx * wx + wy * wy - along * along;
        float r2 = kBallD * kBallD;
        if (perp2 > r2) continue;
        float tHit = along - std::sqrt(r2 - perp2);
        if (tHit < bestT) {
            bestT = tHit;
            bestI = i;
        }
    }
    return bestI;
}

// Whose shot it is: the game makes the player's cue active (+0xBD0DE) when the player's turn
// begins. In 1.2.1 the computer's shots (2, 3, 5, 7, 8, 10, 12, 13, 14) came with no rise of that
// byte since the shot before, the player's (1, 4, 6, 9, 11, 15) each after one.
inline bool playersShot(bool cueSeenSinceLastShot) {
    return cueSeenSinceLastShot;
}

}  // namespace nb
