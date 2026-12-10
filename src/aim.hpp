// NineBall: the computer opponent's 9-ball shot (ai_nine). No Windows, no game calls, so
// tests\rules_test.cpp can run it.
//
// Table coordinates as in rules.hpp. The shot is always at the lowest ball. In order of preference:
//   1. pot:    a ghost-ball shot into a pocket, both paths clear (planShot in rules.hpp);
//   2. direct: a straight line on which the lowest ball is the first ball the cue ball meets, with at
//              least kDirectWindow degrees of headings that do so (a full or a partial hit);
//   3. kick:   off one cushion: the lowest ball mirrored across a cushion, the cue ball sent at the
//              mirror point; the path cue ball -> cushion -> ball must be clear of the other balls and
//              the cushion point must not be in a pocket's mouth;
//   4. kick2:  the same off two cushions (the ball mirrored twice);
//   5. best:   of every heading that reaches the lowest ball first (straight, one or two cushions),
//              the middle of the widest run of such headings ("most margin");
//   6. safety: last resort, a soft hit straight at the lowest ball although a ball is in the way.
// Kicks need margin too: a kick is taken in step 3 or 4 only if the headings within kKickMargin
// degrees either side reach the ball the same way.

#pragma once

#include "rules.hpp"

namespace nb {

// Where a ball's centre turns at a cushion. From the 1.3.0 session's shot records (vise.log): the
// cushion events of all balls clustered at |x| 0.57-0.58 (long cushions, 63 events) and |y| 1.19-1.20
// (short cushions, 29 events), the positions logged to two decimals. A 2:1 bed of about 1.23 x 2.46 m
// between the cushion noses.
inline constexpr float kCushX = 0.578f, kCushY = 1.193f;
// Parts of a cushion next to a pocket, where a kick is not trusted.
inline constexpr float kCornerMouth = 0.12f;  // along each cushion from the corner of the cushion lines
inline constexpr float kSideMouth = 0.10f;    // either side of a side pocket (long cushions, y = 0)

inline constexpr float kDirectWindow = 0.6f;  // degrees of headings that hit the lowest ball first
inline constexpr float kKickMargin = 0.2f;    // degrees either side a kick must survive
inline constexpr float kSweepStep = 0.1f;     // degrees between headings in a sweep

// The four cushions: 0 at x = +kCushX, 1 at x = -kCushX, 2 at y = +kCushY, 3 at y = -kCushY.
inline constexpr const char* kRailName[4] = {"+x", "-x", "+y", "-y"};

// A point mirrored across a cushion line.
inline XY mirrorAcross(XY p, int rail) {
    switch (rail) {
        case 0: return XY{2.0f * kCushX - p.x, p.y};
        case 1: return XY{-2.0f * kCushX - p.x, p.y};
        case 2: return XY{p.x, 2.0f * kCushY - p.y};
        default: return XY{p.x, -2.0f * kCushY - p.y};
    }
}

// A point on a cushion line is on the cushion proper, not in a pocket's mouth.
inline bool onCushion(XY q, int rail) {
    if (rail <= 1) {
        float a = std::fabs(q.y);
        return a < kCushY - kCornerMouth && a > kSideMouth;
    }
    return std::fabs(q.x) < kCushX - kCornerMouth;
}

struct Trace {
    int first = -1;       // the slot of the first ball the cue ball meets, -1 none
    int cushions = 0;     // cushions before that
    int rail[2] = {-1, -1};
    XY at[2];             // where the cue ball's centre meets them
    float length = 0;     // the cue ball's path to the contact (or to where the trace stopped)
    bool mouth = false;   // the path ran into a pocket's mouth
};

// The cue ball (balls[0]) sent along `heading` over the bed: straight, turning at the cushion lines
// with the angle out equal to the angle in (no spin, no loss), at most maxCush cushions, until it meets
// a ball (a swept circle of the ball diameter). on[i] says which slots are on the bed.
inline Trace traceShot(const XY* balls, const bool* on, float heading, int maxCush) {
    Trace t;
    XY p = balls[0];
    XY d = travelOf(heading);
    const float r2 = kBallD * kBallD;
    for (int leg = 0; leg <= maxCush && leg <= 2; leg++) {
        float bestT = 1e9f;
        int bestI = -1;
        for (int i = 1; i < kBalls; i++) {
            if (!on[i]) continue;
            float wx = balls[i].x - p.x, wy = balls[i].y - p.y;
            float along = wx * d.x + wy * d.y;
            if (along <= 0) continue;
            float perp2 = wx * wx + wy * wy - along * along;
            if (perp2 > r2) continue;
            float tHit = along - std::sqrt(r2 - perp2);
            if (tHit < 0) tHit = 0;
            if (tHit < bestT) {
                bestT = tHit;
                bestI = i;
            }
        }
        float tr = 1e9f;
        int rail = -1;
        if (d.x > 1e-6f) { float v = (kCushX - p.x) / d.x; if (v < tr) { tr = v; rail = 0; } }
        if (d.x < -1e-6f) { float v = (-kCushX - p.x) / d.x; if (v < tr) { tr = v; rail = 1; } }
        if (d.y > 1e-6f) { float v = (kCushY - p.y) / d.y; if (v < tr) { tr = v; rail = 2; } }
        if (d.y < -1e-6f) { float v = (-kCushY - p.y) / d.y; if (v < tr) { tr = v; rail = 3; } }
        if (tr < 0) tr = 0;
        if (bestI >= 0 && bestT <= tr) {
            t.first = bestI;
            t.length += bestT;
            return t;
        }
        if (rail < 0) return t;
        t.length += tr;
        if (leg == maxCush || leg >= 2) return t;  // it would need another cushion
        XY q{p.x + d.x * tr, p.y + d.y * tr};
        t.rail[leg] = rail;
        t.at[leg] = q;
        t.cushions++;
        if (!onCushion(q, rail)) {
            t.mouth = true;
            return t;
        }
        if (rail <= 1) d.x = -d.x;
        else d.y = -d.y;
        p = q;
    }
    return t;
}

// The heading reaches `target` first, over exactly `cushions` cushions, clear of the pockets.
inline bool reaches(const XY* balls, const bool* on, float heading, int target, int cushions) {
    Trace t = traceShot(balls, on, heading, cushions);
    return !t.mouth && t.first == target && t.cushions == cushions;
}

// How far (degrees) the heading can turn either way, in kSweepStep steps up to `cap`, and still reach
// the target the same way: the smaller of the two sides.
inline float marginOf(const XY* balls, const bool* on, float heading, int target, int cushions, float cap = 2.0f) {
    float side[2] = {0, 0};
    for (int s = 0; s < 2; s++) {
        float sign = s == 0 ? -1.0f : 1.0f;
        for (float a = kSweepStep; a <= cap + 1e-4f; a += kSweepStep) {
            if (!reaches(balls, on, normDeg(heading + sign * a), target, cushions)) break;
            side[s] = a;
        }
    }
    return side[0] < side[1] ? side[0] : side[1];
}

// Every heading in kSweepStep steps, traced over up to maxCush cushions: the widest run of headings
// whose first contact is the target (one cushion count per run). heading = the run's middle,
// width = its width in degrees (0: no heading reaches the target first).
struct Run {
    float heading = 0, width = 0;
    int cushions = 0;
};
inline Run widestRun(const XY* balls, const bool* on, int target, int maxCush) {
    const int n = static_cast<int>(360.0f / kSweepStep + 0.5f);
    Run best;
    // code per heading: -1 no, else the cushion count
    auto code = [&](int k) {
        float h = normDeg(-180.0f + k * kSweepStep);
        Trace t = traceShot(balls, on, h, maxCush);
        return (!t.mouth && t.first == target) ? t.cushions : -1;
    };
    // Start the scan where the code changes, so a run across -180/+180 is one run.
    int c0 = code(0), start = 0;
    for (int k = 1; k < n; k++)
        if (code(k) != c0) { start = k; break; }
    int runCode = -1, runLen = 0, runStart = 0;
    for (int j = 0; j <= n; j++) {
        int k = (start + j) % n;
        int c = j < n ? code(k) : -2;  // -2 closes the last run
        if (c == runCode && c >= 0) {
            runLen++;
            continue;
        }
        if (runCode >= 0 && runLen > 0) {
            float width = runLen * kSweepStep;
            // prefer fewer cushions when a run is as wide
            if (width > best.width + 1e-4f || (std::fabs(width - best.width) < 1e-4f && runCode < best.cushions)) {
                best.width = width;
                best.cushions = runCode;
                best.heading = normDeg(-180.0f + (runStart + (runLen - 1) * 0.5f) * kSweepStep);
            }
        }
        runCode = c;
        runLen = c >= 0 ? 1 : 0;
        runStart = k;
    }
    return best;
}

enum ShotKind { kShotNone, kShotPot, kShotDirect, kShotKick, kShotKick2, kShotBest, kShotSafety };
inline const char* shotKindName(int k) {
    switch (k) {
        case kShotPot: return "pot";
        case kShotDirect: return "direct hit";
        case kShotKick: return "one-cushion kick";
        case kShotKick2: return "two-cushion kick";
        case kShotBest: return "most-margin hit";
        case kShotSafety: return "safety (blocked)";
        default: return "none";
    }
}

struct ShotChoice {
    int kind = kShotNone;
    int target = -1;
    float heading = 0, power = 0;
    float margin = 0;      // degrees either side that still reach the target the same way
    float length = 0;      // cue ball path to the contact
    int cushions = 0;
    int rail[2] = {-1, -1};
    XY railAt[2];
    int pocket = -1;       // pots
    float cut = 0;         // pots
    XY aim;                // pots: the ghost ball
    int blocker = -1;      // safety: the ball in the way
};

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// Power from the path. The game's own shots in 1.2.1 used 1.65 to 3.65 (5.5 on the break). A kick
// must still carry the target ball to a cushion after the contact.
inline float powerFor(int kind, float length) {
    switch (kind) {
        case kShotDirect: return clampf(2.0f + 1.0f * length, 2.0f, 3.5f);
        case kShotKick: return clampf(2.4f + 0.8f * length, 2.6f, 4.6f);
        case kShotKick2: return clampf(2.8f + 0.8f * length, 3.0f, 5.0f);
        case kShotSafety: return clampf(1.6f + 0.5f * length, 1.8f, 2.6f);
        default: return clampf(2.0f + 1.0f * length, 2.0f, 3.5f);
    }
}

inline void fillFromTrace(ShotChoice& c, const XY* balls, const bool* on, float heading) {
    Trace t = traceShot(balls, on, heading, 2);
    c.heading = heading;
    c.length = t.length;
    c.cushions = t.cushions;
    for (int i = 0; i < 2; i++) {
        c.rail[i] = t.rail[i];
        c.railAt[i] = t.at[i];
    }
}

// One-cushion (cushions = 1) or two-cushion (2) kicks at the mirror points: the best that reaches the
// target with at least minMargin, or kind none.
inline ShotChoice bestKick(const XY* balls, const bool* on, int target, int cushions, float minMargin) {
    ShotChoice best;
    float bestScore = -1e9f;
    const XY c = balls[0];
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 4; b++) {
            if (cushions == 1 && b > 0) break;
            if (cushions == 2 && a == b) continue;
            XY m = cushions == 1 ? mirrorAcross(balls[target], a) : mirrorAcross(mirrorAcross(balls[target], b), a);
            float dx = m.x - c.x, dy = m.y - c.y;
            if (dx * dx + dy * dy < 1e-8f) continue;
            float h = headingFor(dx, dy);
            if (!reaches(balls, on, h, target, cushions)) continue;
            float mg = marginOf(balls, on, h, target, cushions);
            if (mg + 1e-4f < minMargin) continue;
            ShotChoice k;
            k.kind = cushions == 1 ? kShotKick : kShotKick2;
            k.target = target;
            k.margin = mg;
            fillFromTrace(k, balls, on, h);
            float score = clampf(mg, 0.0f, 1.0f) - 0.15f * k.length;
            if (score > bestScore) {
                bestScore = score;
                best = k;
            }
        }
    if (best.kind != kShotNone) best.power = powerFor(best.kind, best.length);
    return best;
}

// The opponent's shot at slot `target` (the lowest ball), cue ball at balls[0].
inline ShotChoice chooseShot(const XY* balls, const bool* on, int target) {
    ShotChoice none;
    if (target <= 0 || target >= kBalls || !on[0] || !on[target]) return none;
    const XY c = balls[0], t = balls[target];
    float dx = t.x - c.x, dy = t.y - c.y;
    if (dx * dx + dy * dy < 1e-8f) return none;

    // 1. pot
    AimPlan p = planShot(balls, on, target);
    if (p.ok && p.pocket >= 0 && firstContact(balls, on, p.heading) == target) {
        ShotChoice s;
        s.kind = kShotPot;
        s.target = target;
        s.heading = p.heading;
        s.power = p.power;
        s.pocket = p.pocket;
        s.cut = p.cut;
        s.aim = p.aim;
        s.margin = marginOf(balls, on, p.heading, target, 0, 1.0f);
        float gx = p.aim.x - c.x, gy = p.aim.y - c.y;
        s.length = std::sqrt(gx * gx + gy * gy);
        return s;
    }
    // 2. direct: a full hit if the line is clear, else the middle of the widest straight window
    float full = headingFor(dx, dy);
    Run straight = widestRun(balls, on, target, 0);
    if (reaches(balls, on, full, target, 0) && marginOf(balls, on, full, target, 0, 1.0f) * 2.0f >= kDirectWindow) {
        ShotChoice s;
        s.kind = kShotDirect;
        s.target = target;
        s.margin = marginOf(balls, on, full, target, 0, 2.0f);
        fillFromTrace(s, balls, on, full);
        s.power = powerFor(kShotDirect, s.length);
        return s;
    }
    if (straight.width >= kDirectWindow) {
        ShotChoice s;
        s.kind = kShotDirect;
        s.target = target;
        s.margin = straight.width * 0.5f;
        fillFromTrace(s, balls, on, straight.heading);
        s.power = powerFor(kShotDirect, s.length);
        return s;
    }
    // 3, 4. kicks at the mirror points
    ShotChoice k1 = bestKick(balls, on, target, 1, kKickMargin);
    if (k1.kind != kShotNone) return k1;
    ShotChoice k2 = bestKick(balls, on, target, 2, kKickMargin);
    if (k2.kind != kShotNone) return k2;
    // 5. whatever reaches it first with the most margin
    Run any = widestRun(balls, on, target, 2);
    if (any.width > 0) {
        ShotChoice s;
        s.kind = kShotBest;
        s.target = target;
        s.margin = any.width * 0.5f;
        fillFromTrace(s, balls, on, any.heading);
        s.power = powerFor(any.cushions == 0 ? kShotDirect : any.cushions == 1 ? kShotKick : kShotKick2, s.length);
        return s;
    }
    // 6. safety: soft, straight at it
    ShotChoice s;
    s.kind = kShotSafety;
    s.target = target;
    s.heading = full;
    s.blocker = firstContact(balls, on, full);
    s.length = std::sqrt(dx * dx + dy * dy);
    s.power = powerFor(kShotSafety, s.length);
    return s;
}

}  // namespace nb
