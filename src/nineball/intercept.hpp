// NineBall: replacing the computer's shot inside the game's own MISC::_HIT_POOL_CUE_BALL call (1.5.0,
// ai_intercept = 1). Pure code, no Windows: tests\rules_test.cpp runs it.
//
// The plugin works out the computer's 9-ball shot while the balls are at rest and it is the computer's
// turn (a plan). When the pool script then calls MISC::_HIT_POOL_CUE_BALL, a hardware breakpoint on the
// native's handler stops the call before the handler reads its arguments (src\trap.hpp). This decides,
// from the plan, the call's arguments and the table as it stands at that moment, whether the call's
// heading and power are replaced by the plan's: only if the table is exactly the one the plan was made
// for and the computer's own line does not reach the lowest ball first (or, 1.8.0, plan.always: whatever its line).

#pragma once
#include <cmath>

#include "rules.hpp"

namespace nb {

struct ShotTable {
    XY pos[kBalls];
    bool on[kBalls] = {};
};

struct InterceptPlan {
    bool valid = false;
    int sim = -1;        // the simulation id the plan is for
    int target = -1;     // slot of the lowest ball
    int lowest = 0;      // its number
    ShotTable table;     // the balls the plan was made from
    float heading = 0, power = 0;
    int kind = 0;        // aim.hpp ShotKind
    bool always = false; // 1.8.0: replace the call even when its own line reaches the lowest ball first ([ai] difficulty
                         // under 100: every computer shot is the plugin's, played at that skill, src\skill.hpp)
};

enum IcVerdict { kIcLeave = 0, kIcReplace = 1 };

struct IcDecision {
    int verdict = kIcLeave;
    int theirs = -1;         // the first ball on the call's own line
    const char* why = "";
};

// The same balls on the table, each within tol metres.
inline bool sameTable(const ShotTable& a, const ShotTable& b, float tol) {
    for (int i = 0; i < kBalls; i++) {
        if (a.on[i] != b.on[i]) return false;
        if (a.on[i] && (std::fabs(a.pos[i].x - b.pos[i].x) > tol || std::fabs(a.pos[i].y - b.pos[i].y) > tol)) return false;
    }
    return true;
}

// sim, heading, power: the call's arguments. now: the table as the simulation has it at the call.
// cueActive: the player's cue is active (+0xBD0DE): then it is the player's shot, whatever the plan says.
inline IcDecision interceptDecide(const InterceptPlan& p, int sim, float heading, float power, const ShotTable& now, bool cueActive,
                                  float tol = 0.003f) {
    IcDecision d;
    if (!p.valid) {
        d.why = "no plan (not the computer's turn as far as the plugin knows)";
        return d;
    }
    if (sim != p.sim) {
        d.why = "a call for another table";
        return d;
    }
    if (cueActive) {
        d.why = "your cue is active";
        return d;
    }
    if (!std::isfinite(heading) || !std::isfinite(power) || power <= 0.0f || power > 20.0f) {
        d.why = "arguments out of range";
        return d;
    }
    if (p.target <= 0 || p.target >= kBalls || !std::isfinite(p.heading) || !std::isfinite(p.power) || p.power <= 0.0f || p.power > 8.0f) {
        d.why = "the plan is out of range";
        return d;
    }
    if (!sameTable(p.table, now, tol)) {
        d.why = "the balls are not where the plan was made";
        return d;
    }
    d.theirs = firstContact(now.pos, now.on, heading);
    if (d.theirs == p.target && !p.always) {
        d.why = "the computer aims at the lowest ball already";
        return d;
    }
    d.verdict = kIcReplace;
    d.why = d.theirs == p.target ? "replaced (the difficulty's shot)" : "replaced";
    return d;
}

}  // namespace nb
