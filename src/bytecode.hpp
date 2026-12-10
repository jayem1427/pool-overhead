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

}  // namespace nb::bc
