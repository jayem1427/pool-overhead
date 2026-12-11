// NineBall: the computer opponent's 9-ball shot (ai_nine). No Windows, no game calls, so
// tests\rules_test.cpp can run it.
//
// Table coordinates as in rules.hpp. The shot is always at the lowest ball. In order of preference:
//   1. pot:    a ghost-ball shot into a pocket, both paths clear (as planShot in rules.hpp), at the lowest power that
//              still carries the ball into the pocket with kPotArrive to spare, and only if the cue ball, followed
//              after the contact (simulate below), stays out of the pockets at that power and at 10% either side;
//   2. direct: a straight line on which the lowest ball is the first ball the cue ball meets, with at
//              least kDirectWindow degrees of headings that do so (a full or a partial hit), at the lowest power
//              that still sends a ball to a cushion after the contact;
//   3. kick:   off one cushion: around the mirror point, the cue ball followed with the fitted motion (not angle in =
//              angle out); the middle of the widest run of headings that reach the lowest ball first over exactly
//              that cushion, at least kKickMargin degrees either side;
//   4. kick2:  the same off two cushions;
//   5. best:   of every heading that reaches the lowest ball first (straight, one or two cushions),
//              the middle of the widest run of such headings ("most margin");
//   6. safety: last resort, a soft hit straight at the lowest ball although a ball is in the way.
//
// 1.7.1: the balls are followed with a small simulation fitted to the shot records the plugin logs (each cushion, ball
// and pocket event of the cue ball and of the first ball hit, with its frame at 30 frames a second, and where they
// stopped: 23 shots, 154 points of the 1.5.1 and 1.7.0 sessions; rms 0.10 m; tests\rules_test.cpp keeps the data and
// checks the fit):
//   off the cue   1.255 m/s per unit of the game's power, struck in the centre (no spin);
//   sliding       3.0 m/s^2 against the slip until the ball rolls (the usual solid ball: the spin takes up 5/2 of
//                 the friction, so the slip closes 3.5 times as fast and the ball rolls on at 5/7);
//   rolling       0.107 m/s^2 + 0.172/s times the speed;
//   a cushion     speed across it x0.897 (reversed), along it x0.745, the spin across it x0.03: a sliding ball comes
//                 off narrower (shot 7 of 1.7.0: in 40.8, out 36.8 degrees; the model 36.7), a rolling one bends back
//                 towards the cushion (the fit over all shots gave 0.713 along it; 0.745 matches the two logged kicks);
//   two balls     equal masses, the push along the line of centres x0.952, spins kept: a rolling cue ball bends
//                 forward off the tangent line (shot 13 of 1.7.0: off at ~43 degrees, the tangent was 24.6).
// A ball goes in when it crosses a cushion line within kMouthCorner of a corner of the cushion lines or kMouthSide of a
// side pocket's middle (the closest cushion contacts the logs show next to a pocket).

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
inline constexpr float kKickMargin = 1.0f;    // degrees either side a kick must survive (1.7.1; 0.2 before)
inline constexpr float kSweepStep = 0.1f;     // degrees between headings in a sweep

// ---- the fitted ball motion (1.7.1) ---------------------------------------------------------------------------
inline constexpr float kSpeedPerPower = 1.255f;   // m/s off the cue per unit of the game's power
inline constexpr float kSlideDecel = 3.0f;        // m/s^2 while the ball slides
inline constexpr float kRollDecel = 0.107f;       // m/s^2 while it rolls ...
inline constexpr float kRollDrag = 0.172f;        // ... plus this times the speed (1/s)
inline constexpr float kCushAcross = 0.897f;      // a cushion: speed across it kept (reversed)
inline constexpr float kCushAlong = 0.745f;       // ... speed along it kept
inline constexpr float kCushSpin = 0.03f;         // ... spin across it kept
inline constexpr float kBallRestitution = 0.952f;
inline constexpr float kSimStep = 1.0f / 120.0f;  // s
inline constexpr float kSimMaxTime = 14.0f;       // s
inline constexpr float kMouthCorner = 0.045f;     // a ball crossing a cushion line this close to a corner goes in
inline constexpr float kMouthSide = 0.075f;       // ... or this close to a side pocket's middle
inline constexpr float kDangerCorner = 0.10f;     // the cue ball meeting a cushion line this close: "near a pocket"
inline constexpr float kDangerSide = 0.11f;

inline constexpr float kPotArrive = 0.45f;        // m/s the object ball must still have at the pocket's mouth
inline constexpr float kPotPowerMin = 1.5f, kPotPowerMax = 4.2f;
inline constexpr float kHitPowerMin = 1.5f, kHitPowerMax = 3.6f;
inline constexpr float kKickPowerMin = 2.2f, kKickPowerMax = 4.6f;
inline constexpr float kPowerStep = 0.1f;
inline constexpr float kTracePower = 3.0f;        // the power traceShot follows the cue ball at by default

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

// A point on a cushion line is on the cushion proper, not in a pocket's mouth (the wide test kicks are held to).
inline bool onCushion(XY q, int rail) {
    if (rail <= 1) {
        float a = std::fabs(q.y);
        return a < kCushY - kCornerMouth && a > kSideMouth;
    }
    return std::fabs(q.x) < kCushX - kCornerMouth;
}

// A point on a cushion line within `corner` of a corner of the cushion lines or `side` of a side pocket's middle.
inline bool inMouth(XY q, int rail, float corner, float side) {
    if (rail <= 1) {
        float a = std::fabs(q.y);
        return a > kCushY - corner || a < side;
    }
    return std::fabs(q.x) > kCushX - corner;
}

// The pocket nearest a point.
inline int nearestPocket(XY q) {
    int best = 0;
    float bd = 1e9f;
    for (int k = 0; k < 6; k++) {
        float d = (q.x - kPocket[k].x) * (q.x - kPocket[k].x) + (q.y - kPocket[k].y) * (q.y - kPocket[k].y);
        if (d < bd) {
            bd = d;
            best = k;
        }
    }
    return best;
}

inline float lenOf(XY a) { return std::sqrt(a.x * a.x + a.y * a.y); }

// ---- the simulation ---------------------------------------------------------------------------------------------
struct SimBall {
    XY p, v, w;           // position, velocity, the velocity the ball's spin alone would roll it at
    int state = 0;        // 0 at rest, 1 moving, 2 in a pocket, 3 not on the bed
};

enum SimMode { kSimCueOnly, kSimFull };

// Where two balls are at the end of each 1/30 s (the game's frames), for the fit in the tests.
inline constexpr int kTrackMax = 420;
struct SimTrack {
    int slot[2] = {0, -1};
    int n = 0;
    XY at[2][kTrackMax];
};

struct SimOut {
    int first = -1;              // the slot the cue ball meets first, -1 none
    float length = 0;            // the cue ball's path to that contact (or to where it stopped)
    int cushionsBefore = 0;      // cue ball cushions before that contact
    int rail[2] = {-1, -1};
    XY railAt[2];                // where the cue ball's centre met them
    bool mouthBefore = false;    // the cue ball met a cushion line off the cushion proper (onCushion) before the contact
    bool railAfter = false;      // a ball met a cushion after the contact
    bool cueIn = false;          // the cue ball went into a pocket
    int cuePocket = -1;
    bool cueNear = false;        // the cue ball met a cushion line within kDangerCorner / kDangerSide of a pocket
    int pocketOf[kBalls];        // the pocket each slot went into, -1 none
    float arrive[kBalls] = {};   // its speed then
    XY rest[kBalls];             // where each ball stopped
    float time = 0;
    SimOut() {
        for (int i = 0; i < kBalls; i++) pocketOf[i] = -1;
    }
};

// One step of friction for a moving ball.
inline void simFriction(SimBall& b, float h) {
    float ux = b.v.x - b.w.x, uy = b.v.y - b.w.y, ul = std::sqrt(ux * ux + uy * uy);
    if (ul > 3.5f * kSlideDecel * h) {
        ux /= ul;
        uy /= ul;
        b.v.x -= kSlideDecel * h * ux;
        b.v.y -= kSlideDecel * h * uy;
        b.w.x += 2.5f * kSlideDecel * h * ux;
        b.w.y += 2.5f * kSlideDecel * h * uy;
        return;
    }
    XY v{(5.0f * b.v.x + 2.0f * b.w.x) / 7.0f, (5.0f * b.v.y + 2.0f * b.w.y) / 7.0f};
    float sp = lenOf(v), dec = (kRollDecel + kRollDrag * sp) * h;
    if (sp <= dec) {
        b.v = b.w = XY{};
        b.state = 0;
        return;
    }
    v.x -= dec * v.x / sp;
    v.y -= dec * v.y / sp;
    b.v = b.w = v;
}

// The cue ball (balls[0]) struck at `heading` with `power`, in the centre. kSimCueOnly: only the cue ball moves; it
// stops at the first ball it meets, when it meets a cushion line off the cushion proper, in a pocket, or after
// maxCush cushions. kSimFull: every ball on the bed, until all are at rest (or kSimMaxTime).
inline SimOut simulate(const XY* balls, const bool* on, float heading, float power, int mode, int maxCush = 99, SimTrack* track = nullptr) {
    SimOut o;
    SimBall b[kBalls];
    for (int i = 0; i < kBalls; i++) {
        b[i].p = balls[i];
        b[i].state = on[i] ? 0 : 3;
        o.rest[i] = balls[i];
    }
    if (!on[0]) return o;
    XY d = travelOf(heading);
    float v0 = kSpeedPerPower * power;
    b[0].v = XY{d.x * v0, d.y * v0};
    b[0].state = 1;
    const float D = kBallD;
    bool stop = false;
    int cueCush = 0, steps = 0;
    for (float t = 0; t < kSimMaxTime && !stop; t += kSimStep) {
        if (track && steps > 0 && steps % 4 == 0 && track->n < kTrackMax) {
            for (int k = 0; k < 2; k++) track->at[k][track->n] = track->slot[k] >= 0 ? b[track->slot[k]].p : XY{};
            track->n++;
        }
        steps++;
        bool any = false;
        for (int i = 0; i < kBalls; i++)
            if (b[i].state == 1) {
                simFriction(b[i], kSimStep);
                any = any || b[i].state == 1;
            }
        if (!any) break;
        o.time = t;
        float left = kSimStep;
        for (int iter = 0; iter < 12 && left > 0 && !stop; iter++) {
            // the earliest event in what is left of the step: a cushion line or two balls meeting
            float te = left;
            int kind = 0, ea = -1, eb = -1, erail = -1;
            for (int i = 0; i < kBalls; i++) {
                if (b[i].state != 1) continue;
                const SimBall& a = b[i];
                float lim[4] = {kCushX, -kCushX, kCushY, -kCushY};
                for (int r = 0; r < 4; r++) {
                    float pv = r <= 1 ? a.v.x : a.v.y, pp = r <= 1 ? a.p.x : a.p.y;
                    if ((r % 2 == 0 && pv <= 1e-6f) || (r % 2 == 1 && pv >= -1e-6f)) continue;
                    float tt = (lim[r] - pp) / pv;
                    if (tt < 0) tt = 0;
                    if (tt < te) {
                        te = tt;
                        kind = 1;
                        ea = i;
                        erail = r;
                    }
                }
                for (int j = 0; j < kBalls; j++) {
                    if (j == i || (b[j].state != 0 && b[j].state != 1)) continue;
                    if (b[j].state == 1 && j < i) continue;  // a moving pair once
                    float rx = b[j].p.x - a.p.x, ry = b[j].p.y - a.p.y;
                    float vx = b[j].v.x - a.v.x, vy = b[j].v.y - a.v.y;
                    float closing = rx * vx + ry * vy;
                    if (closing >= 0) continue;
                    float A = vx * vx + vy * vy, B = 2 * closing, C = rx * rx + ry * ry - D * D;
                    float tt;
                    if (C <= 0) tt = 0;  // touching already, and closing
                    else {
                        float disc = B * B - 4 * A * C;
                        if (disc < 0 || A < 1e-12f) continue;
                        tt = (-B - std::sqrt(disc)) / (2 * A);
                        if (tt < 0) tt = 0;
                    }
                    if (tt < te) {
                        te = tt;
                        kind = 2;
                        ea = i;
                        eb = j;
                    }
                }
            }
            for (int i = 0; i < kBalls; i++)
                if (b[i].state == 1) {
                    b[i].p.x += b[i].v.x * te;
                    b[i].p.y += b[i].v.y * te;
                }
            if (b[0].state == 1 && o.first < 0) o.length += lenOf(b[0].v) * te;
            left -= te;
            if (kind == 0) break;
            if (kind == 1) {
                SimBall& a = b[ea];
                XY q = a.p;
                if (erail <= 1) q.x = erail == 0 ? kCushX : -kCushX;
                else q.y = erail == 2 ? kCushY : -kCushY;
                a.p = q;
                if (o.first >= 0) o.railAfter = true;
                if (ea == 0) {
                    if (o.first < 0) {
                        if (o.cushionsBefore < 2) {
                            o.rail[o.cushionsBefore] = erail;
                            o.railAt[o.cushionsBefore] = q;
                        }
                        if (!onCushion(q, erail)) o.mouthBefore = true;
                        o.cushionsBefore++;
                    }
                    if (inMouth(q, erail, kDangerCorner, kDangerSide)) o.cueNear = true;
                    cueCush++;
                    if (mode == kSimCueOnly && (o.mouthBefore || cueCush > maxCush)) {
                        stop = true;
                        break;
                    }
                }
                if (inMouth(q, erail, kMouthCorner, kMouthSide)) {
                    a.state = 2;
                    o.pocketOf[ea] = nearestPocket(q);
                    o.arrive[ea] = lenOf(a.v);
                    a.v = a.w = XY{};
                    if (ea == 0) {
                        o.cueIn = true;
                        o.cuePocket = o.pocketOf[0];
                        if (mode == kSimCueOnly) stop = true;
                    }
                    continue;
                }
                if (erail <= 1) {
                    a.v.x = -kCushAcross * a.v.x;
                    a.v.y *= kCushAlong;
                    a.w.x *= kCushSpin;
                } else {
                    a.v.y = -kCushAcross * a.v.y;
                    a.v.x *= kCushAlong;
                    a.w.y *= kCushSpin;
                }
                continue;
            }
            // two balls meet
            if (ea == 0 && o.first < 0) {
                o.first = eb;
                if (mode == kSimCueOnly) {
                    stop = true;
                    break;
                }
            }
            SimBall& a = b[ea];
            SimBall& c = b[eb];
            float nx = c.p.x - a.p.x, ny = c.p.y - a.p.y, nl = std::sqrt(nx * nx + ny * ny);
            if (nl < 1e-6f) continue;
            nx /= nl;
            ny /= nl;
            float vn = (a.v.x - c.v.x) * nx + (a.v.y - c.v.y) * ny;
            if (vn <= 0) continue;
            float J = 0.5f * (1.0f + kBallRestitution) * vn;
            a.v.x -= J * nx;
            a.v.y -= J * ny;
            c.v.x += J * nx;
            c.v.y += J * ny;
            a.state = c.state = 1;
        }
    }
    for (int i = 0; i < kBalls; i++) o.rest[i] = b[i].p;
    if (track && track->n < kTrackMax) {
        for (int k = 0; k < 2; k++) track->at[k][track->n] = track->slot[k] >= 0 ? b[track->slot[k]].p : XY{};
        track->n++;
    }
    return o;
}

// ---- the cue ball's path to the first ball (the sweeps) ----------------------------------------------------------
struct Trace {
    int first = -1;       // the slot of the first ball the cue ball meets, -1 none
    int cushions = 0;     // cushions before that
    int rail[2] = {-1, -1};
    XY at[2];             // where the cue ball's centre meets them
    float length = 0;     // the cue ball's path to the contact (or to where the trace stopped)
    bool mouth = false;   // the path ran into a pocket's mouth
};

// The cue ball (balls[0]) sent along `heading` at `power`, followed with the fitted motion (1.7.1: no longer angle in
// = angle out) over at most maxCush cushions until it meets a ball. on[i] says which slots are on the bed.
inline Trace traceShot(const XY* balls, const bool* on, float heading, int maxCush, float power = kTracePower) {
    int mc = maxCush < 0 ? 0 : maxCush > 2 ? 2 : maxCush;
    SimOut s = simulate(balls, on, heading, power, kSimCueOnly, mc);
    Trace t;
    t.first = s.cushionsBefore > mc ? -1 : s.first;
    t.cushions = s.cushionsBefore > mc ? mc : s.cushionsBefore;
    for (int i = 0; i < 2; i++) {
        t.rail[i] = s.rail[i];
        t.at[i] = s.railAt[i];
    }
    t.length = s.length;
    t.mouth = s.mouthBefore || (s.cueIn && s.first < 0);
    return t;
}

// The heading reaches `target` first, over exactly `cushions` cushions, clear of the pockets.
inline bool reaches(const XY* balls, const bool* on, float heading, int target, int cushions, float power = kTracePower) {
    Trace t = traceShot(balls, on, heading, cushions, power);
    return !t.mouth && t.first == target && t.cushions == cushions;
}

// How far (degrees) the heading can turn either way, in kSweepStep steps up to `cap`, and still reach
// the target the same way: the smaller of the two sides.
inline float marginOf(const XY* balls, const bool* on, float heading, int target, int cushions, float cap = 2.0f, float power = kTracePower) {
    float side[2] = {0, 0};
    for (int s = 0; s < 2; s++) {
        float sign = s == 0 ? -1.0f : 1.0f;
        for (float a = kSweepStep; a <= cap + 1e-4f; a += kSweepStep) {
            if (!reaches(balls, on, normDeg(heading + sign * a), target, cushions, power)) break;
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
inline Run widestRun(const XY* balls, const bool* on, int target, int maxCush, float power = kTracePower) {
    const int n = static_cast<int>(360.0f / kSweepStep + 0.5f);
    Run best;
    auto code = [&](int k) {
        float h = normDeg(-180.0f + k * kSweepStep);
        Trace t = traceShot(balls, on, h, maxCush, power);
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

// The widest run of headings within `span` degrees of `around` that reach the target first over exactly `cushions`
// cushions at `power`. width 0: none.
inline Run localRun(const XY* balls, const bool* on, int target, int cushions, float around, float span, float power) {
    const int n = static_cast<int>(2.0f * span / kSweepStep + 0.5f) + 1;
    Run best;
    int runLen = 0, runStart = 0;
    for (int k = 0; k <= n; k++) {
        bool ok = k < n && reaches(balls, on, normDeg(around - span + k * kSweepStep), target, cushions, power);
        if (ok) {
            if (runLen == 0) runStart = k;
            runLen++;
            continue;
        }
        if (runLen > 0 && runLen * kSweepStep > best.width + 1e-4f) {
            best.width = runLen * kSweepStep;
            best.cushions = cushions;
            best.heading = normDeg(around - span + (runStart + (runLen - 1) * 0.5f) * kSweepStep);
        }
        runLen = 0;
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
    // 1.7.1: what the simulation says the chosen shot does
    bool cueIn = false;    // the cue ball goes into a pocket at this power (a scratch)
    bool cueNear = false;  // ... meets a cushion line near a pocket
    bool risky = false;    // the cue ball goes in at 10% less or more power
    XY cueRest;            // where the cue ball stops
    int rejected = 0;      // pots turned down because the cue ball followed the object ball in at every power
};

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// Power from the path (the 1.6 rule of thumb; 1.7.1 uses it only to start a kick's sweep, and for the safety).
inline float powerFor(int kind, float length) {
    switch (kind) {
        case kShotDirect: return clampf(2.0f + 1.0f * length, 2.0f, 3.5f);
        case kShotKick: return clampf(2.4f + 0.8f * length, 2.6f, 4.6f);
        case kShotKick2: return clampf(2.8f + 0.8f * length, 3.0f, 5.0f);
        case kShotSafety: return clampf(1.6f + 0.5f * length, 1.8f, 2.6f);
        default: return clampf(2.0f + 1.0f * length, 2.0f, 3.5f);
    }
}

inline void fillFromTrace(ShotChoice& c, const XY* balls, const bool* on, float heading, float power = kTracePower) {
    Trace t = traceShot(balls, on, heading, 2, power);
    c.heading = heading;
    c.length = t.length;
    c.cushions = t.cushions;
    for (int i = 0; i < 2; i++) {
        c.rail[i] = t.rail[i];
        c.railAt[i] = t.at[i];
    }
}

// A whole shot as the simulation plays it.
struct Played {
    bool legal = false;    // the target first, then a cushion or a ball in, the cue ball up
    bool potted = false;   // `pocket` got the target with kPotArrive to spare
    bool cueIn = false, cueNear = false;
    XY cueRest;
};
inline Played play(const XY* balls, const bool* on, int target, float heading, float power, int pocket) {
    SimOut s = simulate(balls, on, heading, power, kSimFull);
    Played p;
    bool anyIn = false;
    for (int i = 1; i < kBalls; i++)
        if (on[i] && s.pocketOf[i] >= 0) anyIn = true;
    p.legal = s.first == target && (s.railAfter || anyIn) && !s.cueIn;
    p.potted = pocket >= 0 && s.first == target && s.pocketOf[target] == pocket && s.arrive[target] >= kPotArrive;
    p.cueIn = s.cueIn;
    p.cueNear = s.cueNear;
    p.cueRest = s.rest[0];
    return p;
}

// The lowest power in [lo, hi] (kPowerStep steps) at which ok() holds and the cue ball stays up, also at 10% less and
// more power; failing that, the lowest at which ok() holds and the cue ball stays up at that power only (risky).
// -1: none.
template <class Ok>
inline float lowestPower(const XY* balls, const bool* on, int target, float heading, int pocket, float lo, float hi, Ok ok, bool& risky,
                         Played& out) {
    float firstUp = -1;
    Played firstP;
    for (int k = 0;; k++) {
        float pw = lo + k * kPowerStep;
        if (pw > hi + 1e-4f) break;
        Played p = play(balls, on, target, heading, pw, pocket);
        if (!ok(p) || p.cueIn) continue;
        if (firstUp < 0) {
            firstUp = pw;
            firstP = p;
        }
        if (!play(balls, on, target, heading, pw * 0.9f, pocket).cueIn && !play(balls, on, target, heading, pw * 1.1f, pocket).cueIn) {
            risky = false;
            out = p;
            return pw;
        }
    }
    risky = firstUp >= 0;
    out = firstP;
    return firstUp;
}

// One-cushion (cushions = 1) or two-cushion (2) kicks: around each mirror point, the widest run of headings that reach
// the target over exactly those cushions (the cue ball followed with the fitted motion), at the lowest power that keeps
// the shot legal; the best with at least minMargin degrees either side whose cue ball stays up, or kind none.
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
            float h0 = headingFor(dx, dy);
            float pw0 = powerFor(cushions == 1 ? kShotKick : kShotKick2, std::sqrt(dx * dx + dy * dy));
            Run r = localRun(balls, on, target, cushions, h0, 10.0f, pw0);
            if (r.width <= 0) continue;
            bool risky = false;
            Played pl;
            float lp = lowestPower(balls, on, target, r.heading, -1, kKickPowerMin, kKickPowerMax, [](const Played& p) { return p.legal; }, risky, pl);
            if (lp < 0) continue;
            Run r2 = localRun(balls, on, target, cushions, r.heading, 6.0f, lp);  // the path bends with the power
            if (r2.width <= 0) continue;
            float mg = r2.width * 0.5f;
            if (mg + 1e-4f < minMargin) continue;
            Played fin = play(balls, on, target, r2.heading, lp, -1);
            if (fin.cueIn || !fin.legal) continue;
            ShotChoice k;
            k.kind = cushions == 1 ? kShotKick : kShotKick2;
            k.target = target;
            k.margin = mg;
            k.power = lp;
            fillFromTrace(k, balls, on, r2.heading, lp);
            k.cueNear = fin.cueNear;
            k.risky = risky;
            k.cueRest = fin.cueRest;
            float score = clampf(mg, 0.0f, 3.0f) - 0.15f * k.length - (risky ? 1.0f : 0.0f) - (fin.cueNear ? 0.3f : 0.0f);
            if (score > bestScore) {
                bestScore = score;
                best = k;
            }
        }
    return best;
}

// The opponent's shot at slot `target` (the lowest ball), cue ball at balls[0]. allowPot = false (1.8.0, src\skill.hpp:
// a weaker player turning down a hard pot) skips step 1 and plays the hit that steps 2 to 6 choose.
inline ShotChoice chooseShot(const XY* balls, const bool* on, int target, bool allowPot = true) {
    ShotChoice none;
    if (target <= 0 || target >= kBalls || !on[0] || !on[target]) return none;
    const XY c = balls[0], t = balls[target];
    float dx = t.x - c.x, dy = t.y - c.y;
    if (dx * dx + dy * dy < 1e-8f) return none;

    // 1. pot: every pocket with clear paths and a cut under 70 degrees, scored as in planShot (shorter, straighter),
    //    at the lowest power that pots it with speed to spare and leaves the cue ball up at that power and 10% either side
    int rejected = 0;
    if (allowPot) {
        ShotChoice bestPot;
        float bestScore = 1e9f;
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
            float h = headingFor(gx, gy);
            if (firstContact(balls, on, h) != target) continue;
            bool risky = false;
            Played pl;
            float pw = lowestPower(balls, on, target, h, k, kPotPowerMin, kPotPowerMax, [](const Played& p) { return p.potted; }, risky, pl);
            if (pw < 0) {
                for (int q = 0; q < 10; q++)
                    if (play(balls, on, target, h, kPotPowerMin + q * 0.3f, k).potted) {
                        rejected++;  // it pots, but the cue ball follows at every power
                        break;
                    }
                continue;
            }
            float score = gl + 1.5f * ul + cut / 25.0f + (risky ? 1.5f : 0.0f) + (pl.cueNear ? 0.4f : 0.0f);
            if (score < bestScore) {
                bestScore = score;
                ShotChoice s;
                s.kind = kShotPot;
                s.target = target;
                s.heading = h;
                s.power = pw;
                s.pocket = k;
                s.cut = cut;
                s.aim = g;
                s.length = gl;
                s.risky = risky;
                s.cueNear = pl.cueNear;
                s.cueRest = pl.cueRest;
                bestPot = s;
            }
        }
        if (bestPot.kind == kShotPot) {
            bestPot.margin = marginOf(balls, on, bestPot.heading, target, 0, 1.0f, bestPot.power);
            bestPot.rejected = rejected;
            return bestPot;
        }
    }
    auto hitPower = [&](ShotChoice& s) {
        bool risky = false;
        Played pl;
        float pw = lowestPower(balls, on, target, s.heading, -1, kHitPowerMin, kHitPowerMax, [](const Played& p) { return p.legal; }, risky, pl);
        if (pw < 0) {
            s.power = powerFor(kShotDirect, s.length);
            Played p = play(balls, on, target, s.heading, s.power, -1);
            s.cueIn = p.cueIn;
            s.cueNear = p.cueNear;
            s.cueRest = p.cueRest;
            s.risky = true;
            return;
        }
        s.power = pw;
        s.risky = risky;
        s.cueNear = pl.cueNear;
        s.cueRest = pl.cueRest;
    };
    // 2. direct: a full hit if the line is clear, else the middle of the widest straight window
    float full = headingFor(dx, dy);
    if (reaches(balls, on, full, target, 0) && marginOf(balls, on, full, target, 0, 1.0f) * 2.0f >= kDirectWindow) {
        ShotChoice s;
        s.kind = kShotDirect;
        s.target = target;
        s.margin = marginOf(balls, on, full, target, 0, 2.0f);
        fillFromTrace(s, balls, on, full);
        hitPower(s);
        s.rejected = rejected;
        if (!s.cueIn) return s;
    }
    Run straight = widestRun(balls, on, target, 0);
    if (straight.width >= kDirectWindow) {
        ShotChoice s;
        s.kind = kShotDirect;
        s.target = target;
        s.margin = straight.width * 0.5f;
        fillFromTrace(s, balls, on, straight.heading);
        hitPower(s);
        s.rejected = rejected;
        if (!s.cueIn) return s;
    }
    // 3, 4. kicks
    ShotChoice k1 = bestKick(balls, on, target, 1, kKickMargin);
    if (k1.kind != kShotNone) {
        k1.rejected = rejected;
        return k1;
    }
    ShotChoice k2 = bestKick(balls, on, target, 2, kKickMargin);
    if (k2.kind != kShotNone) {
        k2.rejected = rejected;
        return k2;
    }
    // 5. whatever reaches it first with the most margin
    Run any = widestRun(balls, on, target, 2);
    if (any.width > 0) {
        ShotChoice s;
        s.kind = kShotBest;
        s.target = target;
        s.margin = any.width * 0.5f;
        fillFromTrace(s, balls, on, any.heading);
        s.power = powerFor(any.cushions == 0 ? kShotDirect : any.cushions == 1 ? kShotKick : kShotKick2, s.length);
        Played p = play(balls, on, target, s.heading, s.power, -1);
        s.cueIn = p.cueIn;
        s.cueNear = p.cueNear;
        s.cueRest = p.cueRest;
        s.rejected = rejected;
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
    s.rejected = rejected;
    return s;
}

}  // namespace nb
