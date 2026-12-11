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
    bool jumpedBall = false;   // an object ball left the bed without going into a pocket (1.7.0)
    bool isBreak = false, badBreak = false;  // the break: no ball down and fewer than 4 object balls to a cushion
    int breakRails = 0;        // object balls (1..9) that touched a cushion on the break
    bool foul = false;
    int pocketed[9] = {};      // the 9-ball numbers that went into a pocket, lowest first
    int nPocketed = 0;
    int jumped[9] = {};        // the 9-ball numbers that left the bed without a pocket (not "down": not potted)
    int nJumped = 0;
    bool nineDown = false;     // the 9 went into a pocket
    bool nineJumped = false;   // the 9 left the bed without a pocket: a foul, the 9 comes back
    bool win = false;          // the 9 in a pocket on a legal shot
    bool respotNine = false;   // the 9 down on a foul, or jumped: back on the table
    bool keepsTurn = false;    // legal and a ball went into a pocket
    int nextLowest = 0;        // the ball that is on for the next shot (after a respot); 0 none
    // Fouls that cannot be undone by the rest of the shot (the cue ball down, the wrong ball first, a ball off the
    // table) against those that are only known when the balls stop (nothing hit, no cushion, a bad break).
    bool finalFoul() const { return scratch || wrongBall || jumpedBall; }
    bool provisionalFoul() const { return noHit || noRail || badBreak; }
};

// A slot went into a pocket in this shot: the game's pocket index or a pocket event for it.
inline bool pottedIn(int slot, const TableState& before, const TableState& after, const ShotFacts& f) {
    return before.on[slot] && (after.pocket[slot] >= 0 || f.pocketEv[slot]);
}
// A slot left the bed in this shot without any pocket (driven off the table, "jumped").
inline bool jumpedOff(int slot, const TableState& before, const TableState& after, const ShotFacts& f) {
    return before.on[slot] && !after.on[slot] && !(after.pocket[slot] >= 0 || f.pocketEv[slot]);
}
// A slot went down in this shot: it was on the bed before, and now it is off it, or in a pocket,
// or the game recorded a pocket for it (the game may have put the cue ball back already).
inline bool wentDown(int slot, const TableState& before, const TableState& after, const ShotFacts& f) {
    return pottedIn(slot, before, after, f) || jumpedOff(slot, before, after, f);
}

inline int lowestOn(const Roles& roles, const TableState& t) {
    for (int role = 1; role <= 9; role++)
        if (t.on[roles.slotOf(role)]) return role;
    return 0;
}

// World Pool-Billiard Association 9-ball, one shot: the lowest ball must be the first one hit; after
// that contact a ball must go into a pocket or any ball must touch a cushion; the cue ball must stay up;
// no object ball may leave the table (a jumped ball stays off, except the 9, which is spotted); on the break
// (isBreak) a ball must go in or at least four object balls must touch a cushion.
// Not covered: the push-out, the three-foul rule.
inline Ruling rule(const Roles& roles, const TableState& before, const TableState& after, const ShotFacts& f, bool isBreak = false) {
    Ruling r;
    r.lowest = lowestOn(roles, before);
    if (r.lowest == 0) return r;
    r.valid = true;
    r.isBreak = isBreak;
    for (int role = 1; role <= 9; role++) {
        int slot = roles.slotOf(role);
        if (pottedIn(slot, before, after, f)) r.pocketed[r.nPocketed++] = role;
        else if (jumpedOff(slot, before, after, f)) r.jumped[r.nJumped++] = role;
        if (before.on[slot] && f.cushions[slot] > 0) r.breakRails++;
    }
    r.nineDown = pottedIn(roles.slotOf(9), before, after, f);
    r.nineJumped = jumpedOff(roles.slotOf(9), before, after, f);
    r.jumpedBall = r.nJumped > 0;
    r.scratch = wentDown(0, before, after, f);
    r.noHit = f.firstHit < 0;
    r.firstRole = r.noHit ? 0 : roles.roleOf(f.firstHit);
    r.wrongBall = !r.noHit && r.firstRole != r.lowest;
    r.noRail = !r.noHit && r.nPocketed == 0 && !f.railAfter;
    r.badBreak = isBreak && r.nPocketed == 0 && r.breakRails < 4;
    r.foul = r.scratch || r.noHit || r.wrongBall || r.noRail || r.jumpedBall || r.badBreak;
    r.win = r.nineDown && !r.foul;
    r.respotNine = (r.nineDown && r.foul) || r.nineJumped;
    r.keepsTurn = !r.foul && r.nPocketed > 0;
    TableState next = after;
    for (int role = 1; role <= 9; role++)
        if (wentDown(roles.slotOf(role), before, after, f)) next.on[roles.slotOf(role)] = false;
    if (r.respotNine) next.on[roles.slotOf(9)] = true;
    if (r.win) next.on[roles.slotOf(9)] = false;
    r.nextLowest = r.win ? 0 : lowestOn(roles, next);
    return r;
}

// While the balls still move (1.7.0): a slot off the bed with no pocket yet may be a ball on its way into a
// pocket (the side pockets' centres lie outside the bed's bounds). It is taken as jumped only if it is clear of
// every pocket; when the balls stop the game's pocket index decides.
inline bool nearPocket(float x, float y, float within = 0.15f) {
    for (const XY& p : kPocket)
        if ((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y) < within * within) return true;
    return false;
}
// The table as the motion verdict sees it: a ball off the bed with no pocket yet but near a pocket still counts as
// on the bed (neither down nor jumped) until the game gives it a pocket or it is clear of the pockets.
// 1.7.1: a ball still on the bed with a pocket index but no pocket event in the shot record is not down yet either (the
// game gave it a pocket before it dropped): a scratch is written only once the cue ball's pocket event has happened or it
// has left the bed (shot 9 of 1.7.0: bit 5 at +3969 ms, the cue ball off the bed at +4172).
inline TableState motionTable(const TableState& after, const XY* pos, const ShotFacts& f) {
    TableState t = after;
    for (int i = 0; i < kBalls; i++) {
        if (!t.on[i] && t.pocket[i] < 0 && !f.pocketEv[i] && nearPocket(pos[i].x, pos[i].y)) t.on[i] = true;
        if (t.on[i] && t.pocket[i] >= 0 && !f.pocketEv[i]) t.pocket[i] = -1;
    }
    return t;
}

// The turn bits for a shot still in motion (1.7.0). The pool script reads bits 5/6 while the balls slow down
// (19B8E9: the next shooter is readied early; 19382B: after 3.5 s of the computer's shot bit 5 hands you the
// ball early) and rules in the very frame they stop. So a foul that the rest of the shot can still undo (nothing
// hit yet, no cushion yet, a break that is not yet legal) is written only once the balls are about to stop
// (nearRest); a foul that cannot be undone is written at once.
//
// 1.7.1, the computer's shots: 19382B (code+0x193AB4..193B24) calls F124075(you, 1) when bit 27 is set, the shot timer
// at +0x210 is past 3500 ms, the shooter is not the player and bit 5 is set: you get the ball while the balls still roll
// (shots 7 and 9 of 1.7.0). Bit 5 cannot wait for the rest either: 193BE9 clears bit 27 and rules (19C518 -> 1787F5 ->
// 1775F9) in the same call unless the script's messages are pending, so a foul the script does not see itself (the
// wrong ball first, no cushion) would be lost (shots 8 and 10 of 1.7.0 were ruled "before the first tick after the
// rest"). So on the computer's shots a foul is written only when the shot is about to end: the balls practically
// stopped (aiStop: the largest speed under kAiStopSpeed, latched), or the shot will be over before the 3.5 s
// (aiShort). The keep bit waits with it (a foul known but not yet written keeps neither bit).
struct MotionBits {
    bool foul = false, keep = false;
    bool held = false;  // a foul the ruling has, not written yet (the computer's shot, not about to end)
};
inline constexpr float kAiStopSpeed = 0.02f;    // m/s: a few ticks before the script's own rest (0.005)
inline constexpr float kAiHandMs = 3500.0f;     // 19382B's limit
inline constexpr float kAiHandMarginMs = 600.0f;
inline constexpr float kRestDecelMin = 0.09f;   // m/s^2: the slowest a rolling ball slows (aim.hpp fit: 0.107 + drag)
// The shot will be over (the largest speed run down at the slowest deceleration) well before 19382B's 3.5 s.
inline bool aiShortShot(float msSinceHit, float largestSpeed) {
    return msSinceHit + 1000.0f * largestSpeed / kRestDecelMin < kAiHandMs - kAiHandMarginMs;
}
inline MotionBits motionBits(const Ruling& r, bool nearRest, bool aiShot = false, bool aiEnding = false) {
    MotionBits m;
    if (!r.valid) return m;
    bool foul = r.finalFoul() || (nearRest && r.provisionalFoul());
    if (foul && aiShot && !aiEnding) {
        m.held = true;
        return m;
    }
    m.foul = foul;
    m.keep = !m.foul && r.nPocketed > 0;
    return m;
}

// The 9 is down on a legal shot: whether the win may be written yet (1.7.1). A cue ball still rolling may follow it
// into a pocket; the script then rests within a tick of the drop (19C9D8 sets the cue ball "down") and 19B8E9 runs
// 19AB16 with bit 5 set and game over still 1: the other player wins outright. The win is written once the cue ball
// cannot reach a pocket any more: off the bed (a scratch: no win anyway), stopping distance v^2 / (2 kRestDecelMin)
// short of the nearest pocket (less 0.10 m), or practically stopped.
inline bool cueSettled(XY cue, XY vel, bool cueOn) {
    if (!cueOn) return true;
    float v2 = vel.x * vel.x + vel.y * vel.y;
    if (v2 < 0.03f * 0.03f) return true;
    float best = 1e9f;
    for (const XY& p : kPocket) {
        float d = std::sqrt((cue.x - p.x) * (cue.x - p.x) + (cue.y - p.y) * (cue.y - p.y));
        if (d < best) best = d;
    }
    return v2 / (2.0f * kRestDecelMin) < best - 0.10f;
}

// The 9 went down after the pool script had ruled the shot (a rolling ball the script does not wait for: the 8, kept
// "down" all game): no game over was written, the script has passed or kept the turn. 1.7.1: the 9 is spotted and the
// turn stays as the script gave it (the plugin must not call it a win the game never ends).
inline bool lateNine(const Ruling& r, bool scriptRuled, bool scriptOver) {
    return r.valid && r.win && scriptRuled && !scriptOver;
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

// ---- the cue ball on top of a ball the game does not see (1.7.0) --------------------------------------
// The takeover keeps the 8 "down" in the script's ball table all game, so the game's own ball-in-hand placement
// (16BDA8) and its computer's placement do not avoid it. The plugin moves the cue ball off it.
inline constexpr float kCueMaxX = 0.570f, kCueMaxY = 1.185f;  // inside the cushion lines (aim.hpp 0.578 / 1.193)

// "rules: bih:" is not logged within this long of a hit (1.7.1): the struck cue ball jumps more than 2 cm a tick before
// the script sets bit 27.
inline constexpr unsigned kBihQuietMs = 1000;
inline bool bihLogAllowed(bool inMotion, unsigned long long msSinceHit, bool hitSeen) {
    return !inMotion && (!hitSeen || msSinceHit >= kBihQuietMs);
}

// The first ball (index into others) the cue ball at `cue` overlaps, or -1.
inline int cueOverlap(const XY* others, int n, const XY& cue) {
    const float clear = kBallD * 0.98f;
    for (int i = 0; i < n; i++) {
        float dx = others[i].x - cue.x, dy = others[i].y - cue.y;
        if (dx * dx + dy * dy < clear * clear) return i;
    }
    return -1;
}

// The nearest place to `cue` (rings of 5 mm, 32 directions, up to 0.6 m) that is inside the cushions and clear of
// every other ball by a diameter and 2 mm. False if there is none.
inline bool freeCueSpot(const XY* others, int n, const XY& cue, XY& out) {
    const float clear = kBallD + 0.002f;
    for (int ring = 1; ring <= 120; ring++) {
        float r = 0.005f * ring;
        for (int k = 0; k < 32; k++) {
            float a = 2.0f * 3.14159265f * k / 32.0f;
            XY p{cue.x + r * std::cos(a), cue.y + r * std::sin(a)};
            if (std::fabs(p.x) > kCueMaxX || std::fabs(p.y) > kCueMaxY) continue;
            bool ok = true;
            for (int i = 0; i < n && ok; i++) {
                float dx = others[i].x - p.x, dy = others[i].y - p.y;
                if (dx * dx + dy * dy < clear * clear) ok = false;
            }
            if (ok) {
                out = p;
                return true;
            }
        }
    }
    return false;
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
