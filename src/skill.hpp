// NineBall: the computer opponent's skill (1.8.0, [ai] difficulty). Pure code, no Windows, no game calls:
// tests\rules_test.cpp runs it. Self-contained on top of aim.hpp (Pool+ can take it as it is).
//
// aim.hpp works out the shot a perfect player would take (its simulation is the table's, fitted to the logged
// shots). A person does not play that shot exactly. applySkill turns the planned shot into the one a player of
// the given difficulty (0 to 100) plays:
//   * a hard pot (a thin cut, a long way to the pocket, a long way to the ball) is sometimes turned down for the
//     hit aim.hpp would play without pots (a "safety": the lowest ball first, a cushion after, no pot tried);
//   * the cue is sent off the planned heading by a random angle: normal, sigma growing as the difficulty falls,
//     and larger for thin cuts, long shots and each cushion of a kick (people misjudge those most);
//   * the power is off by a random factor (pots either way; hits and kicks only harder, never too soft to reach
//     a cushion);
//   * a heading error that makes the cue ball meet another ball first, or miss everything, or that scratches, is
//     mostly thrown away and drawn again with less error (a person does not aim at the wrong ball); a small
//     share is kept, more at low difficulty: those are the computer's occasional fouls.
// difficulty 100 returns the planned shot unchanged (the 1.7.1 opponent). Deterministic for a given seed.
// Below 100 the plugin plays every computer shot this way (InterceptPlan.always), also those where the game's own
// aim was already at the lowest ball (at 100 those are left to the game, as in 1.7.1).

#pragma once

#include <cmath>
#include <cstdint>

#include "aim.hpp"

namespace nb {

inline constexpr int kSkillDefault = 35;

// A small deterministic random source (splitmix64), the same on every compiler, unlike <random>'s distributions.
struct SkillRng {
    uint64_t s;
    explicit SkillRng(uint64_t seed) : s(seed ^ 0x6A09E667F3BCC909ull) {}
    uint64_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float uni() { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); }  // [0, 1)
    float normal() {                                                                 // Box-Muller
        float u1 = uni(), u2 = uni();
        if (u1 < 1e-7f) u1 = 1e-7f;
        return std::sqrt(-2.0f * std::log(u1)) * std::cos(2.0f * kPi * u2);
    }
};

// The model's knobs at a difficulty; e = 1 - difficulty / 100 (0 at 100, 1 at 0).
struct SkillParams {
    float e = 0;
    float aimSigma = 0;      // degrees of cue heading error on a straight-in shot of 1 m
    float powerSigma = 0;    // relative power error
    float safetyChance = 0;  // chance of turning down the hardest pots for a plain hit
    float keepFoul = 0;      // chance of keeping a draw that meets another ball first / nothing
    float keepScratch = 0;   // chance of keeping a draw whose cue ball goes in
};

inline int clampDifficulty(int d) { return d < 0 ? 0 : d > 100 ? 100 : d; }

inline SkillParams skillParams(int difficulty) {
    SkillParams p;
    float e = 1.0f - clampDifficulty(difficulty) / 100.0f;
    p.e = e;
    p.aimSigma = 0.03f + 0.40f * std::pow(e, 1.6f);
    if (difficulty >= 100) p.aimSigma = 0;
    p.powerSigma = 0.16f * e;
    p.safetyChance = 0.55f * e;
    p.keepFoul = 0.30f * e;
    p.keepScratch = 0.50f * e;
    return p;
}

// How hard a pot is to a person, 0 (a short straight-in) to about 1.
inline float potHardness(const ShotChoice& s) {
    if (s.kind != kShotPot || s.pocket < 0 || s.pocket > 5) return 0;
    float toPocket = lenOf(XY{kPocket[s.pocket].x - (s.aim.x), kPocket[s.pocket].y - (s.aim.y)});
    float cut = clampf((s.cut - 25.0f) / 40.0f, 0.0f, 1.0f);
    float span = clampf((s.length + toPocket - 1.0f) / 1.6f, 0.0f, 1.0f);
    return clampf(0.65f * cut + 0.45f * span, 0.0f, 1.0f);
}

// The heading error sigma (degrees) for a shot at these knobs.
inline float aimSigmaFor(const SkillParams& p, const ShotChoice& s) {
    if (p.aimSigma <= 0) return 0;
    float cutF = s.kind == kShotPot ? 1.0f + 1.2f * clampf(s.cut / 60.0f, 0.0f, 1.2f) : 1.0f;
    float distF = clampf(0.6f + 0.4f * s.length, 0.6f, 1.6f);
    float cushF = 1.0f + 0.6f * static_cast<float>(s.cushions);
    return p.aimSigma * cutF * distF * cushF;
}

struct SkillOut {
    ShotChoice shot;          // what is played (heading, power; kind as planned, or the safety's)
    int difficulty = 100;
    bool changed = false;     // anything differs from the plan
    bool safety = false;      // a pot turned down for a plain hit
    float sigma = 0;          // heading error sigma used (degrees)
    float aimErr = 0;         // heading played - heading planned (of the shot kept), degrees
    float powerScale = 1;     // power played / power planned
    int draws = 0;            // error draws made
    bool keptFoul = false;    // the kept draw meets another ball first or nothing (by the model)
    bool keptScratch = false; // ... or its cue ball goes in
    // what the model says the played shot does
    int first = -1;
    bool potted = false;      // the target into the planned pocket
    bool cueIn = false;
    bool legal = false;
};

// What the model says the shot in o.shot does (first ball, pot, scratch, legal).
inline void skillOutcome(const XY* balls, const bool* on, int target, SkillOut& o) {
    SimOut fin = simulate(balls, on, o.shot.heading, o.shot.power, kSimFull);
    bool anyIn = false;
    for (int i = 1; i < kBalls; i++)
        if (on[i] && fin.pocketOf[i] >= 0) anyIn = true;
    o.first = fin.first;
    o.cueIn = fin.cueIn;
    o.potted = o.shot.kind == kShotPot && fin.first == target && fin.pocketOf[target] == o.shot.pocket;
    o.legal = fin.first == target && (fin.railAfter || anyIn) && !fin.cueIn;
}

// The shot played by a player of `difficulty` for the planned shot `plan` at slot `target`. outcome = false skips
// the final simulation (o.first, potted, cueIn, legal stay unset) where only the shot is wanted.
inline SkillOut applySkill(const XY* balls, const bool* on, int target, const ShotChoice& plan, int difficulty, uint64_t seed,
                           bool outcome = true) {
    SkillOut o;
    o.shot = plan;
    o.difficulty = clampDifficulty(difficulty);
    if (plan.kind == kShotNone || target <= 0 || target >= kBalls) return o;
    if (o.difficulty >= 100) {
        if (outcome) skillOutcome(balls, on, target, o);
        return o;
    }
    const SkillParams p = skillParams(o.difficulty);
    SkillRng rng(seed);
    ShotChoice base = plan;
    // 1. a hard pot turned down for a plain hit (the hit as aim.hpp would choose it with no pot)
    if (plan.kind == kShotPot) {
        float hard = potHardness(plan);
        float u = rng.uni();
        if (hard > 0.35f && u < p.safetyChance * hard * hard) {
            ShotChoice alt = chooseShot(balls, on, target, false);
            if (alt.kind != kShotNone && alt.kind != kShotSafety && !alt.cueIn) {
                base = alt;
                o.safety = true;
            }
        }
    }
    // 2. heading and power error, drawn again (with less error) when it fouls, mostly
    float sigma = aimSigmaFor(p, base);
    o.sigma = sigma;
    float cap = 6.0f;
    float bestH = base.heading, bestP = base.power;
    bool found = false;
    for (int d = 0; d < 6 && !found; d++) {
        o.draws = d + 1;
        float err = rng.normal() * sigma;
        float lim = sigma * 3.0f < cap ? sigma * 3.0f : cap;
        err = clampf(err, -lim, lim);
        float pn = rng.normal() * p.powerSigma;
        float ps = base.kind == kShotPot ? clampf(1.0f + pn, 0.85f, 1.35f) : clampf(1.0f + std::fabs(pn), 1.0f, 1.45f);
        float h = normDeg(base.heading + err);
        float pw = clampf(base.power * ps, 0.8f, 5.0f);
        SimOut s = simulate(balls, on, h, pw, kSimFull);
        bool wrong = s.first != target;
        bool keep = true;
        if (wrong) keep = rng.uni() < p.keepFoul;
        else if (s.cueIn) keep = rng.uni() < p.keepScratch;
        if (keep) {
            bestH = h;
            bestP = pw;
            found = true;
            o.keptFoul = wrong;
            o.keptScratch = !wrong && s.cueIn;
        }
        sigma *= 0.7f;
    }
    o.shot = base;
    o.shot.heading = bestH;
    o.shot.power = bestP;
    o.aimErr = normDeg(bestH - base.heading);
    o.powerScale = base.power > 0 ? bestP / base.power : 1.0f;
    o.changed = o.safety || std::fabs(o.aimErr) > 1e-5f || std::fabs(bestP - plan.power) > 1e-5f;
    if (outcome) skillOutcome(balls, on, target, o);
    return o;
}

}  // namespace nb
