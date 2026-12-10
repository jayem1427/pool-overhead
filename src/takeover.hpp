// NineBall 1.6.0: the rules takeover ([rules] rules = 1). Pure code, no Windows: tests\rules_test.cpp runs
// it on a model of the game's memory and on the pool program's real bytes.
//
// The pool script (program 0x9EDAAB12, build 1.0.2.1) keeps its rules in a few cells of two kinds of
// script objects, mapped from the 1.5.1 trap's watch diffs and the program's bytecode (docs\game-notes.md):
//
//   the player (one per side, 0x2D8 bytes; the self of the script's MISC::_HIT_POOL_CUE_BALL call)
//     +0x168 i32  group: 0x69744F73 open, 0x9EF7DC81 solids, 0x72E737B3 stripes, 0x2A13D29A on the 8
//     +0x260 u8   player index (the one PLAYER::GET_PLAYER_INDEX compares with)
//     +0x278 ptr  the game
//   the game (0x268 bytes)
//     +0x0A4 u8   game over (0x9C as the script names it)
//     +0x0DC u32  flags: bit 5 foul, bit 6 legal pot (keep the table), bit 18 groups given out, bit 27 shot in motion
//     +0x0EC i32  the winner's player index
//     +0x160/+0x168/+0x170 ptr  the opponent, the shooter, you
//     +0x220 ptr  the table settings: +0x38 the ball array (16 entries), +0x7C the game kind (0x931B0408 8-ball)
//   the ball array: +0x08 u32 count, +0x10 u32 entry size, entries from +0x28; an entry: +0x10 group, +0x14 state
//     (0xF1434A31 on the table, 0x31474B47 down, 0xC12C2C84 the 8 settled)
//
// How the script uses them (decoded, see kSigs and the tests):
//   * a ball dropping calls 19C9D8(game, ball); it returns at once unless the ball's state is "on the table";
//     ball 8 goes to 19A8D5 (game over by 8-ball rules), every other ball to 102CC5 (open table: the group of
//     the first ball down, unless bit 18) and 14FE71 (bit 6 if the ball is in the shooter's group or the
//     shooter is open, else bit 5 "wrong group").
//   * when the balls stop (19382B: max speed <= 0.005 and game over 0) it clears bit 27 and calls 19C518,
//     which ends in 1787F5: 15078B gives out the groups (bit 7/8, unless bit 18), then 1775F9 reads bit 5
//     (foul: the other player, ball in hand) and bit 6 (legal pot: the same player again), else the other.
//   * game over set before the balls stop: the script ends the game with the winner in +0xEC (19A8D5's
//     "legal 8" path writes exactly those two cells); 19AB16 hands the win to the other player if bit 5.
//
// What 1.6.0 writes (each write checked and logged by the plugin):
//   base, at every hit and while the balls rest: both players' group = open; flag bit 18 (groups given out:
//     never assigned); ball 8's state = down (the script ignores the black ball: the 8 is a normal ball);
//     the balls 10-15 (out of play) group = "on the 8" (not "stripe": no "STRIPE OFF TABLE").
//   the verdict, every tick while the game has the shot in motion (bit 27): bits 5/6 by the 9-ball ruling
//     of the shot so far (foul: 5; legal with a ball down: 6; else neither).
//   the end: when the ruling so far is a win (the 9 down on a legal shot), winner = the shooter's index and
//     game over = 1; taken back if a foul follows before the balls stop.

#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "bytecode.hpp"
#include "rules.hpp"

namespace nb::take {

// ---- the cells (raw offsets from the object's start; the script's field operand is the offset - 8) ----------
inline constexpr uint64_t kPlayerGroup = 0x168, kPlayerIndex = 0x260, kPlayerGame = 0x278;
inline constexpr uint64_t kGameOver = 0xA4, kGameFlags = 0xDC, kGameWinner = 0xEC;
inline constexpr uint64_t kGameOpponent = 0x160, kGameShooter = 0x168, kGameYou = 0x170, kGameSettings = 0x220;
inline constexpr uint64_t kSettingsBalls = 0x38, kSettingsKind = 0x7C;
inline constexpr uint64_t kArrCount = 0x08, kArrSize = 0x10, kArrData = 0x28, kEntryGroup = 0x10, kEntryState = 0x14;

inline constexpr int32_t kOpen = 0x69744F73, kSolids = static_cast<int32_t>(0x9EF7DC81u), kStripes = 0x72E737B3,
                         kOnThe8 = 0x2A13D29A, kCueGroup = 0x5D613117;
inline constexpr int32_t kOnTable = static_cast<int32_t>(0xF1434A31u), kDown = 0x31474B47, kSettled = static_cast<int32_t>(0xC12C2C84u);
inline constexpr int32_t kKind8Ball = static_cast<int32_t>(0x931B0408u);
inline constexpr uint32_t kFoul = 1u << 5, kLegalPot = 1u << 6, kGroupsOut = 1u << 18, kInMotion = 1u << 27;
inline constexpr uint32_t kPoolProgram = 0x9EDAAB12;

inline const char* groupName(int32_t g) {
    return g == kOpen ? "open" : g == kSolids ? "solids" : g == kStripes ? "stripes" : g == kOnThe8 ? "on the 8" : g == kCueGroup ? "cue" : "?";
}
inline const char* stateName(int32_t s) {
    return s == kOnTable ? "on the table" : s == kDown ? "down" : s == kSettled ? "settled" : "?";
}

// ---- the program's code the takeover relies on (encoded bytes, from prog_9EDAAB12_code.bin) ----------------
struct CodeSig {
    const char* what;
    uint32_t off;  // from the program's code start
    uint8_t n;
    uint8_t bytes[72];
};
inline constexpr CodeSig kSigs[] = {
    // 19C9D8 (a ball dropped): the ball's state must be "on the table", else RETURN
    {"pocket: only balls on the table", 0x19C9FB, 28,
     {0x7a, 0x08, 0x38, 0xc1, 0xfd, 0x5e, 0xc6, 0x06, 0x75, 0xb7, 0x8c, 0xef, 0x10, 0x04, 0x64, 0x61, 0xf6, 0xc2, 0xd0, 0xa6,
      0xc8, 0xa3, 0x51, 0x3b, 0xdb, 0x94, 0xa7, 0xb6}},
    // ... ball 8 to 19A8D5
    {"pocket: ball 8 ends the game", 0x19CD60, 18,
     {0xb7, 0x8c, 0xa0, 0x87, 0xe0, 0x20, 0xa6, 0x03, 0x56, 0x3b, 0xc5, 0x2d, 0x51, 0x3b, 0xc0, 0x94, 0xa7, 0xb6}},
    {"pocket: the call of 19A8D5", 0x19CDCF, 9, {0x7a, 0x08, 0xb1, 0xb3, 0x85, 0x9d, 0xef, 0x6b, 0xc1}},
    // 14FE71: legal if the ball's group is the shooter's or the shooter is open, else foul
    {"pot: group check", 0x14FE8E, 54,
     {0x7a, 0x08, 0x38, 0xc1, 0xfd, 0x5e, 0xc6, 0x06, 0x75, 0xb7, 0x8c, 0xef, 0x10, 0x04, 0x64, 0xd5, 0x7a, 0x08, 0x38, 0xc1,
      0x65, 0xf1, 0xfb, 0x3c, 0x65, 0xf1, 0x51, 0x3b, 0xc7, 0x94, 0xa7, 0xb6, 0x7a, 0x08, 0x38, 0xc1, 0x65, 0xf1, 0xfb, 0x3c,
      0x65, 0xf1, 0xf6, 0xc2, 0xda, 0xbf, 0x63, 0xdb, 0x45, 0x4c, 0x10, 0xf1, 0xa7, 0xb6}},
    // 15078B: bit 18 set: no groups given out
    {"groups: bit 18 skips the assignment", 0x1507D2, 25,
     {0x27, 0x58, 0x9f, 0x7b, 0xe1, 0x46, 0x89, 0x82, 0x21, 0xdc, 0x32, 0x46, 0xa0, 0xc4, 0xdc, 0x32, 0x46, 0xe5, 0xd3, 0x9a,
      0xae, 0x4f, 0x6d, 0xa7, 0xb6}},
    // 102CC5: bit 18 set: the open-table pot handler returns
    {"open table: bit 18 returns", 0x102CC8, 21,
     {0x27, 0x58, 0x9f, 0xb8, 0x65, 0x89, 0x82, 0x21, 0x19, 0xb7, 0xa0, 0xc4, 0x19, 0xb7, 0xe5, 0xd3, 0x20, 0xa6, 0xaa, 0x50, 0x62}},
    // 1775F9: bit 5 foul, then bit 6 keep the table
    {"turn: bit 5 foul", 0x177612, 25,
     {0x27, 0x58, 0x7c, 0x7b, 0xe1, 0x46, 0x89, 0x82, 0x21, 0xdc, 0x32, 0x46, 0xa0, 0xc4, 0xdc, 0x32, 0x46, 0xe5, 0xd3, 0xe3,
      0x21, 0x12, 0xca, 0xa7, 0xb6}},
    {"turn: bit 6 keeps the table", 0x177C72, 25,
     {0x27, 0x58, 0xdb, 0x7b, 0xe1, 0x9a, 0x89, 0x82, 0x21, 0xdc, 0x32, 0x9a, 0xa0, 0xc4, 0xdc, 0x32, 0x9a, 0xe5, 0xd3, 0xe3,
      0x21, 0xbb, 0xbc, 0xa7, 0xb6}},
    // 19382B: balls stopped and game over 0: clear bit 27, rule (19C518)
    {"rest: game over checked first", 0x193BE0, 68,
     {0x89, 0x82, 0x1d, 0xf6, 0xc2, 0x77, 0x47, 0xe8, 0xf1, 0x2d, 0x6e, 0x94, 0x94, 0xa7, 0xb6, 0x7a, 0x08, 0x95, 0x71, 0x09,
      0xd7, 0x32, 0xa3, 0x7a, 0x08, 0x7d, 0x93, 0x21, 0x7a, 0x08, 0x7d, 0x93, 0x21, 0x6d, 0x7d, 0xf6, 0xc2, 0x1e, 0x0f, 0x3c,
      0xc5, 0xa0, 0xc4, 0x9e, 0x12, 0x7a, 0x08, 0x38, 0xc1, 0xd5, 0x5e, 0x68, 0x40, 0xe0, 0x82, 0xd6, 0x9e, 0x7a, 0x08, 0xdd,
      0x0b, 0xb1, 0xb3, 0x85, 0xec, 0x1e, 0x6b, 0xc1}},
    // 19A8D5's legal-8 path: winner = the shooter's index, then game over = 1
    {"end: winner cell", 0x19A93C, 15, {0x7a, 0x08, 0x7a, 0x08, 0x38, 0xc1, 0x65, 0xf1, 0x44, 0xb0, 0x3d, 0x5e, 0x11, 0x2c, 0x71}},
    {"end: game over cell", 0x19AB0D, 9, {0x7a, 0x08, 0x1a, 0x90, 0x97, 0x23, 0x09, 0x50, 0x62}},
    // 19AB16: bit 5 at the end gives the game to the other player
    {"end: a foul hands the win over", 0x19AB88, 40,
     {0x27, 0x58, 0x7c, 0x7b, 0xe1, 0x39, 0x89, 0x82, 0x21, 0xdc, 0x32, 0x39, 0xa0, 0xc4, 0xdc, 0x32, 0x39, 0xe5, 0xd3, 0x20,
      0xa6, 0xfa, 0x7a, 0x08, 0x7a, 0x08, 0xb1, 0xb3, 0x85, 0xf0, 0xa3, 0x7c, 0xc1, 0x44, 0xb0, 0x3d, 0x5e, 0x11, 0x2c, 0x71}},
};
inline constexpr int kNumSigs = static_cast<int>(sizeof(kSigs) / sizeof(kSigs[0]));

// -1: every signature matches the code at `code` (read through rd); else the index of the first that does not.
template <class Rd>
int checkCode(Rd&& rd, uint64_t code) {
    for (int i = 0; i < kNumSigs; i++) {
        uint8_t b[72];
        if (!rd(code + kSigs[i].off, b, kSigs[i].n) || std::memcmp(b, kSigs[i].bytes, kSigs[i].n) != 0) return i;
    }
    return -1;
}

// ---- the objects, as read ------------------------------------------------------------------------------------
struct Entry {
    int32_t group = 0, state = 0;
};
struct View {
    uint64_t self = 0, game = 0, opponent = 0, shooter = 0, you = 0, settings = 0, balls = 0;
    uint64_t player[2] = {};  // [0] you, [1] the opponent
    int32_t group[2] = {};
    uint8_t index[2] = {};
    uint32_t flags = 0;
    uint8_t over = 0;
    int32_t winner = 0;
    int32_t kind = 0;
    uint32_t count = 0, size = 0;
    Entry ball[kBalls];
    int shooterSide() const { return shooter == player[0] ? 0 : shooter == player[1] ? 1 : -1; }
    uint64_t entry(int slot) const { return balls + kArrData + static_cast<uint64_t>(slot) * size; }
};

inline bool knownGroup(int32_t g) { return g == kOpen || g == kSolids || g == kStripes || g == kOnThe8; }
inline bool knownBallGroup(int32_t g) { return knownGroup(g) || g == kCueGroup; }
inline bool knownState(int32_t s) { return s == kOnTable || s == kDown || s == kSettled; }

// Reads the game from a player object `self` and checks it is laid out as mapped. nullptr: all good; else why not.
// `why` gets details (at least 160 bytes).
template <class Rd>
const char* readView(Rd&& rd, uint64_t self, View& v, char* why, size_t whyLen) {
    auto q = [&](uint64_t a, uint64_t& out) { return rd(a, &out, 8); };
    auto d = [&](uint64_t a, int32_t& out) { return rd(a, &out, 4); };
    why[0] = '\0';
    v = View{};
    v.self = self;
    uint64_t typeSelf = 0, typeGame = 0;
    if (!self || !q(self, typeSelf) || !typeSelf) return "the player object cannot be read";
    if (!q(self + kPlayerGame, v.game) || !v.game || !q(v.game, typeGame) || !typeGame) return "the player has no game object";
    if (!q(v.game + kGameOpponent, v.opponent) || !q(v.game + kGameShooter, v.shooter) || !q(v.game + kGameYou, v.you))
        return "the game's player cells cannot be read";
    if (!v.opponent || !v.you || v.opponent == v.you) return "the game's two players are not two objects";
    if (self != v.opponent && self != v.you) return "the hitting player is not one of the game's two";
    v.player[0] = v.you;
    v.player[1] = v.opponent;
    if (v.shooterSide() < 0) return "the shooter is not one of the two players";
    for (int i = 0; i < 2; i++) {
        uint64_t t = 0, g = 0;
        if (!q(v.player[i], t) || t != typeSelf) return "the two players are not objects of one type";
        if (!q(v.player[i] + kPlayerGame, g) || g != v.game) return "a player does not point back at the game";
        if (!d(v.player[i] + kPlayerGroup, v.group[i]) || !rd(v.player[i] + kPlayerIndex, &v.index[i], 1)) return "a player's cells cannot be read";
        if (!knownGroup(v.group[i])) {
            snprintf(why, whyLen, "player %d group 0x%08X", i, static_cast<unsigned>(v.group[i]));
            return "a player's group is not one of the four known";
        }
        // 0..31 for a player; 0xFF for the computer opponent (no player index: the saved player blocks of
        // the 1.5 games hold FF 00 00 00 here for the computer, 00 00 00 00 for you)
        if (v.index[i] > 31 && v.index[i] != 0xFF) {
            snprintf(why, whyLen, "player %d index %u", i, static_cast<unsigned>(v.index[i]));
            return "a player index is out of range";
        }
    }
    if (v.index[0] == v.index[1]) return "the two players have the same index";
    if (!rd(v.game + kGameFlags, &v.flags, 4) || !rd(v.game + kGameOver, &v.over, 1) || !d(v.game + kGameWinner, v.winner))
        return "the game's rule cells cannot be read";
    if (v.over > 1) return "the game-over cell is not 0 or 1";
    if (!q(v.game + kGameSettings, v.settings) || !v.settings || !d(v.settings + kSettingsKind, v.kind)) return "the table settings cannot be read";
    if (v.kind != kKind8Ball) {
        snprintf(why, whyLen, "kind 0x%08X", static_cast<unsigned>(v.kind));
        return "the game is not the script's 8-ball kind";
    }
    if (!q(v.settings + kSettingsBalls, v.balls) || !v.balls || !rd(v.balls + kArrCount, &v.count, 4) || !rd(v.balls + kArrSize, &v.size, 4))
        return "the ball array cannot be read";
    if (v.count != kBalls) {
        snprintf(why, whyLen, "%u entries", v.count);
        return "the ball array does not have 16 entries";
    }
    if (v.size < 0x18 || v.size > 0x200) {
        snprintf(why, whyLen, "entry size 0x%X", v.size);
        return "the ball array's entry size is not plausible";
    }
    for (int s = 0; s < kBalls; s++) {
        if (!d(v.entry(s) + kEntryGroup, v.ball[s].group) || !d(v.entry(s) + kEntryState, v.ball[s].state)) return "a ball entry cannot be read";
        if (!knownBallGroup(v.ball[s].group) || !knownState(v.ball[s].state)) {
            snprintf(why, whyLen, "ball %d: group 0x%08X state 0x%08X", s, static_cast<unsigned>(v.ball[s].group),
                     static_cast<unsigned>(v.ball[s].state));
            return "a ball entry holds a value not seen in the script";
        }
    }
    return nullptr;
}

// ---- what to write -----------------------------------------------------------------------------------------
struct Write {
    uint64_t addr = 0;
    int width = 4;  // 1 or 4 bytes
    uint32_t was = 0, now = 0;
    const char* what = "";
};

// The base: no groups, the 8 a normal ball, 10-15 not stripes. Only cells that differ. Returns the count.
inline int planBase(const View& v, Write* out, int room) {
    int n = 0;
    auto add = [&](uint64_t a, int w, uint32_t was, uint32_t now, const char* what) {
        if (was != now && n < room) out[n++] = Write{a, w, was, now, what};
    };
    add(v.player[0] + kPlayerGroup, 4, static_cast<uint32_t>(v.group[0]), static_cast<uint32_t>(kOpen), "your group -> open");
    add(v.player[1] + kPlayerGroup, 4, static_cast<uint32_t>(v.group[1]), static_cast<uint32_t>(kOpen), "the opponent's group -> open");
    add(v.game + kGameFlags, 4, v.flags, v.flags | kGroupsOut, "game flags: bit 18 (groups given out: never)");
    if (v.ball[8].state == kOnTable)
        add(v.entry(8) + kEntryState, 4, static_cast<uint32_t>(kOnTable), static_cast<uint32_t>(kDown), "ball 8 state -> down (a normal ball)");
    for (int s = 10; s < kBalls; s++)
        if (v.ball[s].group == kSolids || v.ball[s].group == kStripes)
            add(v.entry(s) + kEntryGroup, 4, static_cast<uint32_t>(v.ball[s].group), static_cast<uint32_t>(kOnThe8), "ball 10-15 group -> on the 8 (out of play)");
    return n;
}

// The turn bits the 9-ball ruling wants: foul -> bit 5; legal with a ball down (or the win) -> bit 6; else neither.
inline uint32_t verdictFlags(uint32_t flags, const Ruling& r) {
    flags &= ~(kFoul | kLegalPot);
    if (!r.valid) return flags;
    if (r.foul) return flags | kFoul;
    if (r.keepsTurn || r.win) return flags | kLegalPot;
    return flags;
}

inline const char* verdictName(const Ruling& r) {
    return !r.valid ? "nothing to rule" : r.win ? "win" : r.foul ? "foul" : r.keepsTurn ? "legal, keeps the table" : "legal, turn passes";
}

// The end of the game. ourOver: the plugin set game over in this shot (and the game had it 0 before).
struct EndWrite {
    bool write = false;
    uint8_t over = 0;
    int32_t winner = -1;
};
inline EndWrite planEnd(const Ruling& r, bool ourOver, uint8_t over, int32_t winner, uint8_t shooterIndex, int32_t winnerBefore) {
    EndWrite e;
    if (r.valid && r.win) {
        if (over != 1 || winner != static_cast<int32_t>(shooterIndex)) {
            e.write = true;
            e.over = 1;
            e.winner = shooterIndex;
        }
    } else if (ourOver && over == 1) {
        e.write = true;  // a foul after the 9 went down: the game goes on
        e.over = 0;
        e.winner = winnerBefore;
    }
    return e;
}

}  // namespace nb::take
