// NineBall: the game's script bytecode, as much as the plugin needs of it (build 1.0.2.1). Pure code, no
// Windows, no game: tests\rules_test.cpp runs it on the bytes the 1.4.0 trap caught.
//
// An instruction is a 16-bit opcode and its operand bytes. The interpreter (game+0x3DE2550) dispatches
// on handler = (opcode * 0x3315) & 0xFFFF and decodes the 8 bytes after the opcode as
// ((byte[i] XOR key[i]) * 0x6D) & 0xFF. tools\opcodes.json has every handler's length; the plugin only
// needs to recognise one instruction: the native call (handler 139, 6 operand bytes: u32 handler RVA,
// u8 argument cells, u8 return cells). docs\game-notes.md has the rest.

#pragma once
#include <cstdint>

namespace nb::bc {

inline constexpr uint8_t kKey[8] = {0x85, 0x94, 0xA7, 0xB6, 0xC1, 0xD0, 0xE3, 0xF2};
inline constexpr uint8_t kMul = 0x6D;
inline constexpr uint16_t kHandlerNative = 139, kHandlerEnter = 131;

inline uint16_t handlerOf(uint16_t opcode) { return static_cast<uint16_t>(opcode * 0x3315u); }

inline void operands(const uint8_t* raw8, uint8_t* out8) {
    for (int i = 0; i < 8; i++) out8[i] = static_cast<uint8_t>((raw8[i] ^ kKey[i]) * kMul);
}

struct NativeCall {
    bool ok = false;
    uint32_t rva = 0;  // the native's handler, an RVA into the game image
    int args = 0, rets = 0;
};

// The instruction at `at` (10 bytes: opcode then 8 operand bytes) as a native call, or ok = false.
inline NativeCall nativeAt(const uint8_t* at) {
    NativeCall n;
    uint16_t op = static_cast<uint16_t>(at[0] | at[1] << 8);
    if (handlerOf(op) != kHandlerNative) return n;
    uint8_t d[8];
    operands(at + 2, d);
    n.ok = true;
    n.rva = static_cast<uint32_t>(d[0] | d[1] << 8 | d[2] << 16 | static_cast<uint32_t>(d[3]) << 24);
    n.args = d[4];
    n.rets = d[5];
    return n;
}

// The function entry instruction (handler 131): u8 = argument cells << 4 | local cells.
inline bool enterAt(const uint8_t* at, int& args, int& locals) {
    uint16_t op = static_cast<uint16_t>(at[0] | at[1] << 8);
    if (handlerOf(op) != kHandlerEnter) return false;
    uint8_t d[8];
    operands(at + 2, d);
    args = d[0] >> 4;
    locals = d[0] & 15;
    return true;
}


// 1.6.0: enough of the instruction set to walk the windows of the pool program the rules takeover relies on
// (src\takeover.hpp kSigs). Operand byte counts from tools\opcodes.json; -1 for a handler not listed here.
inline int operandBytes(uint16_t h) {
    switch (h) {
        case 2: case 3: case 13: case 14: case 24: case 33: case 34: case 41: case 144: case 155:
        case 201: case 241: case 246: case 288:
            return 0;
        case 12: case 23: case 32: case 51: case 57: case 61: case 62: case 65: case 84: case 99: case 101:
        case 115: case 160: case 163:
            return 1;
        case 367: case 404: case 407: case 408: case 436:
            return 2;
        case 46: case 136: case 159: case 162: case 165: case 169: case 177:
            return 4;
        case 133:
            return 5;
        case 139:
            return 6;
        default:
            return -1;
    }
}

struct Insn {
    uint16_t h = 0;   // handler
    int len = 0;      // operand bytes
    uint8_t d[8] = {};
    uint32_t u32() const { return static_cast<uint32_t>(d[0] | d[1] << 8 | d[2] << 16 | static_cast<uint32_t>(d[3]) << 24); }
    uint16_t u16() const { return static_cast<uint16_t>(d[0] | d[1] << 8); }
    // a jump's target, from the instruction's own offset `pos` (the target is the operand start plus the offset)
    int64_t target(int64_t pos) const {
        int64_t off = len == 1 ? static_cast<int8_t>(d[0]) : static_cast<int32_t>(u32());
        return pos + 2 + off;
    }
    uint32_t callee() const { return static_cast<uint32_t>(d[1] | d[2] << 8 | d[3] << 16 | static_cast<uint32_t>(d[4]) << 24); }
};

// The instruction at `at` (avail bytes there). False: an unknown handler or not enough bytes.
inline bool decodeAt(const uint8_t* at, int avail, Insn& out) {
    if (avail < 2) return false;
    out = Insn{};
    out.h = handlerOf(static_cast<uint16_t>(at[0] | at[1] << 8));
    out.len = operandBytes(out.h);
    if (out.len < 0 || avail < 2 + out.len) return false;
    uint8_t raw[8] = {};
    for (int i = 0; i < out.len; i++) raw[i] = at[2 + i];
    operands(raw, out.d);
    return true;
}

}  // namespace nb::bc
