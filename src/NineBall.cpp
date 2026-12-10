// NineBall: 9-ball for the pool minigame, with a choice of 8-ball or 9-ball when a game starts.
//
// A VISE plugin (.asi in VISE's plugins\ folder, github.com/letilav0/VISE), for game build 1.0.2.1.
//
// What it does, and through what:
//   * Finds the pool game. The game keeps one "pool table simulation" per game of pool; the plugin
//     reads the game's list of them (read-only, ReadProcessMemory on our own process, after checking
//     that the game image is build 1.0.2.1 and that the code it relies on is byte for byte the same).
//   * Asks 8-ball or 9-ball with the game's hint box (VISE::_SHOW_HINT). D-pad left/right and a
//     confirm button, or the keys 8 and 9. Nothing pressed: 8-ball, and the plugin only watches.
//   * 9-ball: puts the balls 1..9 in a diamond and takes 10..15 out of play, with the game's own
//     MISC::_SET_POOL_BALL_POSITION, then calls every shot by the 9-ball rules from the game's own
//     record of the shot (first ball hit, cushions, pockets), and puts the 9 back after a foul.
//   * The game's 8-ball script still runs underneath: it decides who shoots, its own fouls and its
//     own end of game. The plugin cannot change that; README.md says what that means in play.
//
// Everything it sees and decides goes to vise.log with "NineBall:" in front.
// Settings: NineBall.ini beside the .asi. The game facts this is built on: docs\game-notes.md.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include <vise.hpp>
#include <vise_game.hpp>
#include <vise_natives.hpp>

#include "rules.hpp"

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "xinput.lib")

namespace {

namespace N = vise::natives;
using vise::NativeHandle;
using vise::Vec3;

constexpr char kVersion[] = "1.0.0";

HMODULE g_module;
vise::Host g_host(nullptr);
vise::game::NativeInvoker g_inv;
vise_handle_t g_tick{};

void logf(const char* fmt, ...) {
    if (!g_host) return;
    char buf[1100];
    int n = sprintf_s(buf, "NineBall: ");
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    if (m < 0) return;
    size_t len = strnlen(buf, sizeof(buf));
    g_host.log(VISE_LOG_INFO, std::string_view(buf, len));
}

// ---- settings --------------------------------------------------------------------------------------
enum Mode { kAsk, kAlways8, kAlways9 };
enum Confirm { kL3, kL1, kR1, kCreate, kDpadUp, kDpadDown };
const char* const kConfirmNames[] = {"l3", "l1", "r1", "create", "dpad_up", "dpad_down"};
const char* const kConfirmLabels[] = {"L3", "L1", "R1", "Create/View", "D-pad UP", "D-pad DOWN"};

Mode g_mode = kAsk;
int g_promptMs = 8000;
Confirm g_confirm = kL3;
int g_key8 = '8', g_key9 = '9';
float g_tableDist = 4.0f;
bool g_randomRack = true, g_swap89 = false, g_hud = true;
int g_restMs = 800;
bool g_log8 = true, g_logThreads = true, g_verbose = true;

std::wstring pluginDir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(g_module, p, MAX_PATH);
    std::wstring s = p;
    size_t slash = s.find_last_of(L"\\/");
    s.resize(slash == std::wstring::npos ? 0 : slash + 1);
    return s;
}

// NineBall.ini beside the plugin, whatever the plugin file is called (Ignition renames plugins).
std::wstring iniStr(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[128];
    GetPrivateProfileStringW(sec, key, def, buf, 128, ini.c_str());
    std::wstring s = buf;
    size_t cut = s.find_first_of(L";#");  // a comment after the value
    if (cut != std::wstring::npos) s.resize(cut);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    return s;
}
int iniInt(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, int def) {
    std::wstring s = iniStr(ini, sec, key, L"");
    if (s.empty()) return def;
    wchar_t* end = nullptr;
    long v = wcstol(s.c_str(), &end, 0);  // 0x.. works too
    return end == s.c_str() ? def : static_cast<int>(v);
}
float iniFloat(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, float def) {
    std::wstring s = iniStr(ini, sec, key, L"");
    if (s.empty()) return def;
    wchar_t* end = nullptr;
    double v = wcstod(s.c_str(), &end);
    return end == s.c_str() ? def : static_cast<float>(v);
}
bool usableKey(int vk) {
    // Not the keys other mods on this setup use: B (PoolOverhead), F4..F11, Page Up/Down (VISE's
    // trainer), Home and Insert (x3GPS).
    if (vk <= 0 || vk > 0xFE) return false;
    if (vk == 'B' || (vk >= VK_F4 && vk <= VK_F11) || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_HOME || vk == VK_INSERT)
        return false;
    return true;
}

void loadSettings() {
    std::wstring ini = pluginDir() + L"NineBall.ini";
    std::wstring mode = iniStr(ini, L"game", L"mode", L"ask");
    if (mode == L"8" || _wcsicmp(mode.c_str(), L"8ball") == 0) g_mode = kAlways8;
    else if (mode == L"9" || _wcsicmp(mode.c_str(), L"9ball") == 0) g_mode = kAlways9;
    else g_mode = kAsk;
    g_promptMs = std::clamp(iniInt(ini, L"game", L"prompt_seconds", 8), 3, 30) * 1000;
    std::wstring c = iniStr(ini, L"game", L"confirm_button", L"l3");
    for (int i = 0; i < 6; i++) {
        wchar_t w[16];
        swprintf_s(w, L"%hs", kConfirmNames[i]);
        if (_wcsicmp(c.c_str(), w) == 0) g_confirm = static_cast<Confirm>(i);
    }
    int k8 = iniInt(ini, L"game", L"key_8ball", '8'), k9 = iniInt(ini, L"game", L"key_9ball", '9');
    g_key8 = k8 == 0 ? 0 : usableKey(k8) ? k8 : '8';
    g_key9 = k9 == 0 ? 0 : usableKey(k9) ? k9 : '9';
    g_tableDist = std::clamp(iniFloat(ini, L"game", L"table_distance", 4.0f), 1.5f, 15.0f);
    g_randomRack = iniInt(ini, L"nineball", L"random_rack", 1) != 0;
    g_swap89 = iniInt(ini, L"nineball", L"swap_8_and_9", 0) != 0;
    g_hud = iniInt(ini, L"nineball", L"hud", 1) != 0;
    g_restMs = std::clamp(iniInt(ini, L"nineball", L"rest_ms", 800), 300, 5000);
    g_log8 = iniInt(ini, L"debug", L"log_8ball_shots", 1) != 0;
    g_logThreads = iniInt(ini, L"debug", L"log_script_threads", 1) != 0;
    g_verbose = iniInt(ini, L"debug", L"verbose", 1) != 0;
}

// ---- the pad: DualSense from its HID reports, an Xbox pad through XInput ---------------------------
// Read on the script tick with overlapped reads (no thread of our own), and only while the choice
// is on screen. The device is opened shared, so the game and other plugins keep reading it.
struct Pad {
    bool left = false, right = false, up = false, down = false;
    bool l3 = false, l1 = false, r1 = false, create = false;
};

HANDLE g_hid = INVALID_HANDLE_VALUE;
OVERLAPPED g_ov;
BYTE g_report[128];
bool g_pending;
ULONGLONG g_nextOpen;
bool g_dsValid;
BYTE g_dsHat = 8, g_dsBtn = 0;

bool isDualSense(HANDLE h) {
    HIDD_ATTRIBUTES a{sizeof(a)};
    if (!HidD_GetAttributes(h, &a)) return false;
    return a.VendorID == 0x054C && (a.ProductID == 0x0CE6 || a.ProductID == 0x0DF2);
}

HANDLE openDualSense() {
    GUID hid;
    HidD_GetHidGuid(&hid);
    HDEVINFO set = SetupDiGetClassDevsW(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;
    HANDLE found = INVALID_HANDLE_VALUE;
    SP_DEVICE_INTERFACE_DATA ifd{sizeof(ifd)};
    for (DWORD i = 0; found == INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(set, nullptr, &hid, i, &ifd); i++) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &need, nullptr);
        if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<BYTE> buf(need);
        auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, need, nullptr, nullptr)) continue;
        HANDLE h = CreateFileW(det->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        if (isDualSense(h)) found = h; else CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

// The byte holding L1 R1 L2 R2 Create Options L3 R3; the byte before it has the D-pad in its low
// four bits (0 up, 2 right, 4 down, 6 left, the odd numbers between, 8 nothing).
int buttonsByte(const BYTE* r, DWORD n) {
    if (n >= 64 && r[0] == 0x01) return 9;   // USB
    if (n >= 11 && r[0] == 0x31) return 10;  // Bluetooth, full report
    if (n >= 7 && r[0] == 0x01) return 6;    // Bluetooth, simple report
    return -1;
}

void hidClose() {
    if (g_hid == INVALID_HANDLE_VALUE) return;
    if (g_pending) {
        DWORD got;
        CancelIoEx(g_hid, &g_ov);
        GetOverlappedResult(g_hid, &g_ov, &got, TRUE);  // the read is over before its buffer can go
        g_pending = false;
    }
    CloseHandle(g_hid);
    g_hid = INVALID_HANDLE_VALUE;
    if (g_ov.hEvent) { CloseHandle(g_ov.hEvent); g_ov.hEvent = nullptr; }
    g_dsValid = false;
    g_dsHat = 8;
    g_dsBtn = 0;
}

void hidPoll() {
    if (g_hid == INVALID_HANDLE_VALUE) {
        ULONGLONG now = GetTickCount64();
        if (now < g_nextOpen) return;
        g_nextOpen = now + 2000;  // not there (or unplugged): look again in two seconds
        g_hid = openDualSense();
        if (g_hid == INVALID_HANDLE_VALUE) return;
        g_ov = OVERLAPPED{};
        g_ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!g_ov.hEvent) { CloseHandle(g_hid); g_hid = INVALID_HANDLE_VALUE; return; }
        g_pending = false;
    }
    for (int i = 0; i < 256; i++) {
        DWORD got = 0;
        if (!g_pending) {
            ResetEvent(g_ov.hEvent);
            if (ReadFile(g_hid, g_report, sizeof(g_report), nullptr, &g_ov)) {
                if (!GetOverlappedResult(g_hid, &g_ov, &got, FALSE)) { hidClose(); return; }
            } else if (GetLastError() == ERROR_IO_PENDING) {
                g_pending = true;
                return;  // nothing newer yet
            } else {
                hidClose();
                return;
            }
        } else {
            if (!HasOverlappedIoCompleted(&g_ov)) return;
            g_pending = false;
            if (!GetOverlappedResult(g_hid, &g_ov, &got, FALSE)) { hidClose(); return; }
        }
        int b = buttonsByte(g_report, got);
        if (b >= 1) {
            g_dsBtn = g_report[b];
            g_dsHat = g_report[b - 1] & 0x0F;
            g_dsValid = true;
        }
    }
}

Pad readPad() {
    Pad p;
    hidPoll();
    if (g_dsValid) {
        BYTE h = g_dsHat;
        p.up = h == 7 || h == 0 || h == 1;
        p.right = h >= 1 && h <= 3;
        p.down = h >= 3 && h <= 5;
        p.left = h >= 5 && h <= 7;
        p.l1 = (g_dsBtn & 0x01) != 0;
        p.r1 = (g_dsBtn & 0x02) != 0;
        p.create = (g_dsBtn & 0x10) != 0;
        p.l3 = (g_dsBtn & 0x40) != 0;
    }
    // XInput: asking an empty slot is slow, so the empty ones are asked again only twice a second.
    static ULONGLONG nextFull;
    static bool connected[XUSER_MAX_COUNT];
    ULONGLONG now = GetTickCount64();
    bool full = now >= nextFull;
    if (full) nextFull = now + 500;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) {
        if (!full && !connected[i]) continue;
        XINPUT_STATE s{};
        connected[i] = XInputGetState(i, &s) == ERROR_SUCCESS;
        if (!connected[i]) continue;
        WORD b = s.Gamepad.wButtons;
        p.left = p.left || (b & XINPUT_GAMEPAD_DPAD_LEFT);
        p.right = p.right || (b & XINPUT_GAMEPAD_DPAD_RIGHT);
        p.up = p.up || (b & XINPUT_GAMEPAD_DPAD_UP);
        p.down = p.down || (b & XINPUT_GAMEPAD_DPAD_DOWN);
        p.l3 = p.l3 || (b & XINPUT_GAMEPAD_LEFT_THUMB);
        p.l1 = p.l1 || (b & XINPUT_GAMEPAD_LEFT_SHOULDER);
        p.r1 = p.r1 || (b & XINPUT_GAMEPAD_RIGHT_SHOULDER);
        p.create = p.create || (b & XINPUT_GAMEPAD_BACK);
    }
    return p;
}

bool confirmHeld(const Pad& p) {
    switch (g_confirm) {
        case kL3: return p.l3;
        case kL1: return p.l1;
        case kR1: return p.r1;
        case kCreate: return p.create;
        case kDpadUp: return p.up;
        case kDpadDown: return p.down;
    }
    return false;
}

// A key, only while the game's window is the one in front.
bool keyHeld(int vk) {
    if (vk == 0 || !(GetAsyncKeyState(vk) & 0x8000)) return false;
    DWORD pid = 0;
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

// ---- the game's pool state, read-only ---------------------------------------------------------------
// Offsets for game build 1.0.2.1 (docs\game-notes.md). Nothing is read until the image at g_base has
// that build's time stamp and size and the code below is byte for byte what these offsets came from.
constexpr DWORD kImageTimeStamp = 0x6AF783D4, kImageSize = 0x0B06D000;
constexpr uintptr_t kRvaSimList = 0x09DC5D20;  // pointer to { sims**, u16 count, u16 room, i32, i32 }
constexpr uintptr_t kSimPockets = 0x20;        // 6 x { x, y, z, radius }
constexpr uintptr_t kSimTable = 0x5E8;         // the table object, 0 until the script names it
constexpr uintptr_t kSimBallObj = 0x600;       // 16 x 16 bytes; the object is the second 8
constexpr uintptr_t kSimBalls = 0x700;         // 16 x 0x80
constexpr uintptr_t kBallPos = 0x30, kBallVel = 0x40, kBallPocket = 0x64, kBallOn = 0x68;
constexpr uintptr_t kSimShots = 0x1700;        // 16 x 0xBB90: 300 positions, 300 x RawEvent, frame count
constexpr uintptr_t kShotSize = 0xBB90, kShotEvents = 0x12C0, kShotFrames = 0xBB80;
constexpr uintptr_t kSimTail = 0xBD020;        // table axes and origin, then the shot state
constexpr size_t kTailSize = 0xD0;
constexpr size_t kTailPower = 0x80, kTailHeading = 0x84, kTailId = 0xA8, kTailFrame = 0xAC;
constexpr size_t kTailAiming = 0xBC, kTailHit = 0xBD, kTailCue = 0xBE;

struct Sig {
    uintptr_t rva;
    int n;
    BYTE bytes[36];
};
const Sig kSigs[] = {
    // START_POOL_TABLE_SIMULATION's body: mov rcx,[the sim list]
    {0x03E94FF0, 8, {0x48, 0x8B, 0x0D, 0x29, 0x0D, 0xF3, 0x05, 0xE9}},
    // find a sim by its id: the list's layout and the id at +0xBD0C8
    {0x03909240, 35, {0x66, 0x85, 0xD2, 0x74, 0x1B, 0x0F, 0xB7, 0xD2, 0x45, 0x31, 0xC9, 0x4A, 0x8B, 0x04, 0xC9, 0x44, 0x39, 0x80,
                      0xC8, 0xD0, 0x0B, 0x00, 0x74, 0x0A, 0x49, 0xFF, 0xC1, 0x4C, 0x39, 0xCA, 0x75, 0xEB, 0x31, 0xC0, 0xC3}},
    // pocket position: pockets at +0x20, table axes at +0xBD020
    {0x0390A190, 15, {0x44, 0x89, 0xC0, 0xC5, 0xF8, 0x28, 0x81, 0x20, 0xD0, 0x0B, 0x00, 0x48, 0xC1, 0xE0, 0x04}},
    // "is this ball in a pocket": balls at +0x700, 0x80 each, pocket at +0x64
    {0x03900E70, 19, {0x48, 0x63, 0xC2, 0x48, 0xC1, 0xE0, 0x07, 0x83, 0xBC, 0x01, 0x64, 0x07, 0x00, 0x00, 0x00, 0x0F, 0x99, 0xC0, 0xC3}},
    // "take this ball out of play": z at +0x38 becomes -0.1835, the on-table byte at +0x68 becomes 0
    {0x03900000, 27, {0x48, 0x63, 0xC2, 0x48, 0xC1, 0xE0, 0x07, 0xC7, 0x84, 0x01, 0x38, 0x07, 0x00, 0x00, 0x6D, 0xE7, 0x3B, 0xBE,
                      0xC6, 0x84, 0x01, 0x68, 0x07, 0x00, 0x00, 0x00, 0xC3}},
};

uintptr_t g_base;
enum MemState { kMemUnknown, kMemOk, kMemNo };
MemState g_mem = kMemUnknown;
int g_memTries;
ULONGLONG g_memNext;

// Reading our own process through ReadProcessMemory: a bad address is an error code, never a fault.
bool rd(uintptr_t addr, void* out, size_t n) {
    if (addr < 0x10000 || n == 0) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), out, n, &got) && got == n;
}

bool isGameImage(uintptr_t base) {
    BYTE h[0x400];
    if (!rd(base, h, sizeof(h)) || h[0] != 'M' || h[1] != 'Z') return false;
    DWORD pe;
    memcpy(&pe, h + 0x3C, 4);
    if (pe > sizeof(h) - 0x60 || memcmp(h + pe, "PE\0\0", 4) != 0) return false;
    WORD machine;
    DWORD stamp, size;
    memcpy(&machine, h + pe + 4, 2);
    memcpy(&stamp, h + pe + 8, 4);
    memcpy(&size, h + pe + 24 + 56, 4);
    return machine == 0x8664 && stamp == kImageTimeStamp && size == kImageSize;
}

// VISE writes "matched target image: ... base=0x..." to vise.log (one folder up) when it starts.
uintptr_t baseFromViseLog() {
    std::wstring path = pluginDir() + L"..\\vise.log";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return 0;
    std::string text(65536, '\0');
    DWORD got = 0;
    if (!ReadFile(f, text.data(), static_cast<DWORD>(text.size()), &got, nullptr)) got = 0;
    CloseHandle(f);
    text.resize(got);
    size_t line = text.find("matched target image:");
    if (line == std::string::npos) return 0;
    size_t eol = text.find('\n', line);
    size_t at = text.find("base=0x", line);
    if (at == std::string::npos || (eol != std::string::npos && at > eol)) return 0;
    return static_cast<uintptr_t>(_strtoui64(text.c_str() + at + 5, nullptr, 16));
}

uintptr_t scanForImage() {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uintptr_t a = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
    const uintptr_t end = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
    MEMORY_BASIC_INFORMATION mbi;
    while (a < end && VirtualQuery(reinterpret_cast<LPCVOID>(a), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        uintptr_t b = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        if (mbi.State == MEM_COMMIT && mbi.AllocationBase == mbi.BaseAddress && mbi.RegionSize >= 0x1000 &&
            !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && isGameImage(b))
            return b;
        uintptr_t next = b + mbi.RegionSize;
        if (next <= a) break;
        a = next;
    }
    return 0;
}

bool sigsMatch(uintptr_t base, int& bad) {
    for (int i = 0; i < static_cast<int>(sizeof(kSigs) / sizeof(kSigs[0])); i++) {
        BYTE b[36];
        if (!rd(base + kSigs[i].rva, b, kSigs[i].n) || memcmp(b, kSigs[i].bytes, kSigs[i].n) != 0) {
            bad = i;
            return false;
        }
    }
    return true;
}

// True once the game's pool state can be read. Tried a few times, then given up for the session.
bool memReady(ULONGLONG now) {
    if (g_mem != kMemUnknown) return g_mem == kMemOk;
    if (now < g_memNext) return false;
    g_memNext = now + 3000;
    g_memTries++;
    const char* how = "its module name";
    uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"game_scarlett_master.exe"));
    if (!base || !isGameImage(base)) {
        how = "vise.log";
        base = baseFromViseLog();
        if (!base || !isGameImage(base)) {
            how = "a search of this process";
            base = scanForImage();
        }
    }
    if (!base) {
        logf("memory: no image of game build 1.0.2.1 found in this process (try %d of 3)", g_memTries);
        if (g_memTries >= 3) {
            g_mem = kMemNo;
            logf("memory: giving up: the plugin can see that a pool game runs (through natives) but not the balls, so 9-ball is off");
        }
        return false;
    }
    int bad = -1;
    if (!sigsMatch(base, bad)) {
        g_mem = kMemNo;
        logf("memory: game image at 0x%016llX (found by %s) is build 1.0.2.1 but code check %d differs: 9-ball is off",
             static_cast<unsigned long long>(base), how, bad);
        return false;
    }
    g_base = base;
    g_mem = kMemOk;
    logf("memory: game image 1.0.2.1 at 0x%016llX (found by %s), all %d code checks match",
         static_cast<unsigned long long>(base), how, static_cast<int>(sizeof(kSigs) / sizeof(kSigs[0])));
    return true;
}

struct SimRef {
    uintptr_t ptr = 0;
    int id = -1;
};

// The pool simulations that exist now. -1: the list could not be read or makes no sense.
int listSims(SimRef* out, int room) {
    uintptr_t list = 0;
    if (!rd(g_base + kRvaSimList, &list, 8)) return -1;
    if (!list) return 0;  // the game has not made its list yet
    BYTE m[0x18];
    if (!rd(list, m, sizeof(m))) return -1;
    uintptr_t arr;
    WORD count;
    memcpy(&arr, m, 8);
    memcpy(&count, m + 8, 2);
    if (count == 0) return 0;
    if (count > 64 || !arr) return -1;
    int n = 0;
    for (int i = 0; i < count && n < room; i++) {
        uintptr_t p = 0;
        int32_t id = -1;
        if (!rd(arr + i * 8ull, &p, 8) || !p || !rd(p + kSimTail + kTailId, &id, 4) || id < 0 || id > 1023) return -1;
        out[n].ptr = p;
        out[n].id = id;
        n++;
    }
    return n;
}

struct Ball {
    float x = 0, y = 0, z = 0;     // table coordinates
    float vx = 0, vy = 0, vz = 0;
    int pocket = -1;
    bool on = false;               // on the bed
    bool obj = false;              // the script gave this slot a ball object
};

struct Snap {
    Ball b[nb::kBalls];
    float right[3] = {}, fwd[3] = {}, up[3] = {}, origin[3] = {};  // the table in the world
    int frame = 0;         // frames since the last hit (stops at 299)
    bool aiming = false, hit = false, cue = false;
    float power = 0, heading = 0;
    bool table = false;
    int objs = 0, onCount = 0;
};

bool finite3(const float* f) {
    return std::isfinite(f[0]) && std::isfinite(f[1]) && std::isfinite(f[2]) && std::fabs(f[0]) < 1e6f &&
           std::fabs(f[1]) < 1e6f && std::fabs(f[2]) < 1e6f;
}

bool readSnap(const SimRef& sim, Snap& s) {
    static BYTE balls[nb::kBalls * 0x80];
    BYTE objs[nb::kBalls * 0x10];
    BYTE tail[kTailSize];
    uintptr_t table = 0;
    if (!rd(sim.ptr + kSimBalls, balls, sizeof(balls)) || !rd(sim.ptr + kSimBallObj, objs, sizeof(objs)) ||
        !rd(sim.ptr + kSimTail, tail, sizeof(tail)) || !rd(sim.ptr + kSimTable, &table, 8))
        return false;
    int32_t id;
    memcpy(&id, tail + kTailId, 4);
    if (id != sim.id) return false;  // not the simulation we were following any more
    s = Snap{};
    memcpy(s.right, tail + 0x00, 12);
    memcpy(s.fwd, tail + 0x10, 12);
    memcpy(s.up, tail + 0x20, 12);
    memcpy(s.origin, tail + 0x30, 12);
    if (!finite3(s.right) || !finite3(s.fwd) || !finite3(s.up) || !finite3(s.origin)) return false;
    memcpy(&s.power, tail + kTailPower, 4);
    memcpy(&s.heading, tail + kTailHeading, 4);
    memcpy(&s.frame, tail + kTailFrame, 4);
    s.aiming = (tail[kTailAiming] & 1) != 0;
    s.hit = tail[kTailHit] == 1;
    s.cue = tail[kTailCue] != 0;
    s.table = table != 0;
    for (int i = 0; i < nb::kBalls; i++) {
        const BYTE* p = balls + i * 0x80;
        float pos[3], vel[3];
        memcpy(pos, p + kBallPos, 12);
        memcpy(vel, p + kBallVel, 12);
        if (!finite3(pos)) return false;
        Ball& b = s.b[i];
        b.x = pos[0]; b.y = pos[1]; b.z = pos[2];
        if (finite3(vel)) { b.vx = vel[0]; b.vy = vel[1]; b.vz = vel[2]; }
        memcpy(&b.pocket, p + kBallPocket, 4);
        b.on = p[kBallOn] == 1;
        uintptr_t o;
        memcpy(&o, objs + i * 0x10 + 8, 8);
        b.obj = o != 0;
        s.objs += b.obj;
        s.onCount += b.on;
    }
    return true;
}

void toWorld(const Snap& s, float x, float y, float& wx, float& wy) {
    wx = s.origin[0] + s.right[0] * x + s.fwd[0] * y;
    wy = s.origin[1] + s.right[1] * x + s.fwd[1] * y;
}

// One ball's frames of the last shot. Returns the number of frames, -1 if it could not be read.
int readShot(const SimRef& sim, int ball, nb::RawEvent* ev) {
    uintptr_t rec = sim.ptr + kSimShots + ball * kShotSize;
    int32_t frames = 0;
    if (!rd(rec + kShotFrames, &frames, 4)) return -1;
    if (frames <= 0) return 0;
    if (frames > nb::kMaxFrames) frames = nb::kMaxFrames;
    if (!rd(rec + kShotEvents, ev, static_cast<size_t>(frames) * sizeof(nb::RawEvent))) return -1;
    return frames;
}

// ---- natives -----------------------------------------------------------------------------------------
// The argument layouts are read from the game's own native handlers (docs\game-notes.md).

// MISC::_GET_POCKET_POSITION_ON_POOL_TABLE(sim, pocket 0..5, out) -> bool. The handler writes four
// floats with an aligned store, so the buffer is 16-byte aligned. No such sim: false, nothing done.
bool nativePocket(int sim, int pocket, float out[3]) {
    if (sim < 0 || pocket < 0 || pocket > 5) return false;
    alignas(16) float v[4] = {};
    auto ok = g_inv.try_call<bool>(N::MISC::_GET_POCKET_POSITION_ON_POOL_TABLE, static_cast<int32_t>(sim),
                                   static_cast<int32_t>(pocket), &v[0]);
    if (!ok.has_value() || !*ok) return false;
    out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
    return true;
}

// MISC::_SET_POOL_BALL_POSITION(sim, ball, x and y packed in one cell): world x and y. For an object
// ball the game takes the place as it is; outside the bed it takes the ball out of play.
// Never called for the cue ball (slot 0) or a slot outside 1..15.
bool nativeSetBall(int sim, int slot, float wx, float wy) {
    if (sim < 0 || slot < 1 || slot >= nb::kBalls || !std::isfinite(wx) || !std::isfinite(wy)) return false;
    return g_inv.invoke_void(N::MISC::_SET_POOL_BALL_POSITION, static_cast<int32_t>(sim), static_cast<int32_t>(slot),
                             vise::game::detail::pack_f32_pair(wx, wy));
}

// MISC::_PLACE_POOL_BALLS(sim, false): the game's own 8-ball rack. Only used to undo a failed 9-ball rack.
bool nativeDefaultRack(int sim) {
    if (sim < 0) return false;
    return g_inv.invoke_void(N::MISC::_PLACE_POOL_BALLS, static_cast<int32_t>(sim), false);
}

bool playerPos(Vec3& p) {
    auto me = g_inv.try_call<NativeHandle>(N::PLAYER::PLAYER_PED_ID);
    if (!me.has_value() || !me->valid()) return false;
    auto c = g_inv.try_call<Vec3>(N::ENTITY::GET_ENTITY_COORDS, *me, false);
    if (!c.has_value() || !vise::game::is_finite(*c)) return false;
    p = *c;
    return true;
}

// The game's hint box, through VISE (VISE::_SHOW_HINT(title, body, seconds, 0, 0, 0, 0) -> id).
uint64_t g_hintHash;
int g_hintState;  // 0 not looked up, 1 there, 2 not there

void hint(const char* titleIn, const char* bodyIn, float seconds) {
    logf("hud: [%s] %s", titleIn, bodyIn);
    // The text is kept alive here in case the hint box reads it after the call returns.
    static std::string kept[16];
    static int keptAt;
    std::string& t = kept[keptAt];
    std::string& b = kept[keptAt + 1];
    keptAt = (keptAt + 2) % 16;
    t = titleIn;
    b = bodyIn;
    const char* title = t.c_str();
    const char* body = b.c_str();
    if (!g_hud) return;
    if (g_hintState == 0) {
        g_hintState = g_host.resolve_native_name("VISE::_SHOW_HINT", &g_hintHash) == VISE_OK && g_hintHash ? 1 : 2;
        if (g_hintState == 2) logf("hud: VISE::_SHOW_HINT is not offered by this VISE: nothing is shown on screen, see this log");
    }
    if (g_hintState != 1) return;
    vise::NativeCall nc;
    nc.push_u64(reinterpret_cast<uintptr_t>(title));
    nc.push_u64(reinterpret_cast<uintptr_t>(body));
    nc.push_f32(seconds);
    for (int i = 0; i < 4; i++) nc.push_u32(0);
    if (!g_inv.call_raw(g_hintHash, nc)) {
        logf("hud: the hint call failed");
        return;
    }
    int id = nc.return_i32();
    if (id == 0) logf("hud: the game made no hint (id 0)");
    else if (g_verbose) logf("hud: hint id %d", id);
}

// The scripts that started since the last look: one of them is the pool game's.
std::vector<uint32_t> g_threadsBefore;
bool listThreads(std::vector<uint32_t>& out) {
    out.clear();
    if (!g_inv.invoke_void(N::SCRIPT::SCRIPT_THREAD_ITERATOR_RESET)) return false;
    for (int i = 0; i < 512; i++) {
        auto id = g_inv.try_call<int32_t>(N::SCRIPT::SCRIPT_THREAD_ITERATOR_GET_NEXT_THREAD_ID);
        if (!id.has_value() || *id <= 0) break;
        auto name = g_inv.try_call<uint32_t>(N::SCRIPT::GET_NAME_OF_SCRIPT_WITH_THIS_ID, *id);
        if (name.has_value() && *name) out.push_back(*name);
    }
    return true;
}
void logNewThreads() {
    std::vector<uint32_t> now;
    if (!listThreads(now)) return;
    std::string s;
    int n = 0;
    for (uint32_t h : now)
        if (std::find(g_threadsBefore.begin(), g_threadsBefore.end(), h) == g_threadsBefore.end() && n < 24) {
            char t[16];
            sprintf_s(t, " 0x%08X", h);
            s += t;
            n++;
        }
    logf("scripts: %d running; name hashes not running at the last idle look (%d):%s", static_cast<int>(now.size()), n,
         n ? s.c_str() : " none");
}

// ---- following one pool game -----------------------------------------------------------------------
enum Phase { kIdle, kPrompt, kWait9, kPlay9, kOver9, kWatch8 };
const char* const kPhaseNames[] = {"idle", "prompt", "waiting to rack", "9-ball", "9-ball over", "8-ball"};

Phase g_phase = kIdle;
SimRef g_sim;
Snap g_prev, g_rest, g_before;      // last tick, last tick at rest, before the shot in progress
bool g_prevValid, g_restValid;
int g_readFails;
ULONGLONG g_nextScan, g_nextThreads;
bool g_scanned;                     // one look at the sim list has been taken
int g_farLoggedId = -1;

// the choice
int g_sel = 8;
ULONGLONG g_deadline;
bool g_wasLeft, g_wasRight, g_wasConfirm, g_wasKey8, g_wasKey9;
Snap g_baseline;                    // the balls when the game was first seen whole

// the shot in progress
bool g_inShot, g_hitSeen, g_shotMoved, g_leftRack, g_velTrust = true;
ULONGLONG g_shotStart, g_lastMove, g_lastCueLog;
int g_shots;                        // shots seen in this game
bool g_sawShot;
const char* g_trigger = "";

// 9-ball
nb::Roles g_roles;
nb::RackPlan g_plan;
bool g_verify;
int g_reracks, g_reparks;
ULONGLONG g_rackTime;
int g_ruled;

void leave(const char* why);

void logBalls(const char* what, const Snap& s) {
    for (int half = 0; half < 2; half++) {
        char line[700];
        int n = 0;
        for (int i = half * 8; i < half * 8 + 8; i++) {
            const Ball& b = s.b[i];
            if (b.on) n += sprintf_s(line + n, sizeof(line) - n, " %d:(%+.3f,%+.3f)", i, b.x, b.y);
            else n += sprintf_s(line + n, sizeof(line) - n, " %d:off%s(%+.2f,%+.2f,%+.2f p%d)", i, b.obj ? "" : "-noobj", b.x, b.y, b.z, b.pocket);
        }
        logf("balls %s [%s]%s", what, half ? "8-15" : "0-7", line);
    }
}

nb::TableState tableState(const Snap& s) {
    nb::TableState t;
    for (int i = 0; i < nb::kBalls; i++) {
        t.on[i] = s.b[i].on;
        t.pocket[i] = s.b[i].pocket;
    }
    return t;
}

bool allOn(const Snap& s) {
    return s.objs == nb::kBalls && s.onCount == nb::kBalls;
}

// The object balls stand in the game's own 8-ball rack (the cue ball may be anywhere).
bool isDefaultRack(const Snap& s) {
    if (!allOn(s)) return false;
    for (int i = 1; i < nb::kBalls; i++)
        if (std::fabs(s.b[i].x - nb::kDefaultRack[i].x) > 0.005f || std::fabs(s.b[i].y - nb::kDefaultRack[i].y) > 0.005f)
            return false;
    return true;
}

// An object ball has left where it stood when the game was first seen: the break has been taken.
bool movedFromBaseline(const Snap& s) {
    for (int i = 1; i < nb::kBalls; i++) {
        if (!s.b[i].on) return true;
        if (std::fabs(s.b[i].x - g_baseline.b[i].x) > 0.005f || std::fabs(s.b[i].y - g_baseline.b[i].y) > 0.005f) return true;
    }
    return false;
}

// The pockets as the game's native gives them against the same from the table read from memory:
// if they agree, the natives and the memory are talking about the same table, and the rack is laid
// out in the right place. Returns the largest difference in metres, or a negative number if the
// native gave nothing or the simulation has no pockets yet.
float pocketCheck(const SimRef& sim, const Snap& s) {
    float local[6][4];
    if (!rd(sim.ptr + kSimPockets, local, sizeof(local))) return -1.0f;
    float worst = 0.0f;
    for (int i = 0; i < 6; i++) {
        if (std::fabs(local[i][0] - nb::kPocket[i].x) > 0.002f || std::fabs(local[i][1] - nb::kPocket[i].y) > 0.002f) return -2.0f;
        float w[3];
        if (!nativePocket(sim.id, i, w)) return -3.0f;
        float mx, my;
        toWorld(s, nb::kPocket[i].x, nb::kPocket[i].y, mx, my);
        worst = std::max(worst, std::max(std::fabs(w[0] - mx), std::fabs(w[1] - my)));
    }
    // The table's axes must be unit length and square to each other, and the table level.
    float lr = std::hypot(s.right[0], s.right[1]), lf = std::hypot(s.fwd[0], s.fwd[1]);
    float dot = s.right[0] * s.fwd[0] + s.right[1] * s.fwd[1];
    if (std::fabs(lr - 1.0f) > 0.01f || std::fabs(lf - 1.0f) > 0.01f || std::fabs(dot) > 0.01f) return -4.0f;
    return worst;
}

// Before the choice is made or the rack is set: has an object ball been moved by a shot? Object balls
// that change place with no shot seen are the game still setting up: that becomes the new baseline.
bool breakTaken(const Snap& s) {
    if (!movedFromBaseline(s)) return false;
    if (g_shots > 0) return true;
    if (!allOn(s)) return true;
    logf("game: the game placed the balls again before any shot; taking that as the opening layout");
    logBalls("placed again", s);
    g_baseline = s;
    return false;
}

void resetShotTracking() {
    g_inShot = false;
    g_hitSeen = false;
    g_prevValid = false;
    g_restValid = false;
    g_trigger = "";
}

void startPrompt(ULONGLONG now) {
    g_phase = kPrompt;
    g_sel = 8;
    g_deadline = now + g_promptMs;
    g_nextOpen = 0;
    Pad p = readPad();
    g_wasLeft = p.left;
    g_wasRight = p.right;
    g_wasConfirm = confirmHeld(p);
    g_wasKey8 = keyHeld(g_key8);
    g_wasKey9 = keyHeld(g_key9);
    char body[300];
    sprintf_s(body, "D-pad LEFT: 8-ball. D-pad RIGHT: 9-ball. Then %s to confirm. Keyboard: %c or %c. 8-ball if nothing is chosen in %d seconds.",
              kConfirmLabels[g_confirm], g_key8 ? static_cast<char>(MapVirtualKeyW(g_key8, MAPVK_VK_TO_CHAR) & 0x7F) : '-',
              g_key9 ? static_cast<char>(MapVirtualKeyW(g_key9, MAPVK_VK_TO_CHAR) & 0x7F) : '-', g_promptMs / 1000);
    logf("prompt: shown for %d s (DualSense %s)", g_promptMs / 1000, g_dsValid ? "read" : g_hid != INVALID_HANDLE_VALUE ? "open" : "not found yet");
    hint("POOL: 8-BALL OR 9-BALL?", body, static_cast<float>(g_promptMs) / 1000.0f);
}

void choose(int game, const char* how, ULONGLONG now) {
    hidClose();
    logf("choice: %d-ball (%s)", game, how);
    if (game == 9) {
        g_phase = kWait9;
        g_deadline = now + 15000;
        hint("9-BALL", "Setting up the rack...", 3.0f);
    } else {
        g_phase = kWatch8;
        hint("8-BALL", "The game's own 8-ball. NineBall only watches.", 4.0f);
    }
}

// Following a simulation from now on.
void follow(const SimRef& sim, const Snap& s, bool fresh, ULONGLONG now) {
    g_sim = sim;
    g_baseline = s;
    g_shots = 0;
    g_sawShot = false;
    g_leftRack = false;
    g_ruled = 0;
    g_reracks = 0;
    g_reparks = 0;
    g_verify = false;
    g_readFails = 0;
    resetShotTracking();
    g_roles.swap89 = g_swap89;
    if (!fresh) {
        g_phase = kWatch8;
        logf("game: sim %d is already under way (not in the opening rack): left as it is, 8-ball", sim.id);
        return;
    }
    if (g_mode == kAlways8) {
        g_phase = kWatch8;
        logf("choice: 8-ball (mode = 8 in NineBall.ini)");
    } else if (g_mode == kAlways9) {
        g_phase = kWait9;
        g_deadline = now + 15000;
        logf("choice: 9-ball (mode = 9 in NineBall.ini)");
        hint("9-BALL", "Setting up the rack...", 3.0f);
    } else {
        startPrompt(now);
    }
}

void leave(const char* why) {
    logf("game: sim %d left (%s); it was in '%s' with %d shot(s) seen, %d ruled", g_sim.id, why, kPhaseNames[g_phase], g_shots, g_ruled);
    if (g_restValid) logBalls("at the last reading", g_rest);
    hidClose();
    g_phase = kIdle;
    g_sim = SimRef{};
    resetShotTracking();
}

// Something is not as expected: stop touching the game, keep watching it as 8-ball.
void standDown(const char* why) {
    logf("stand down: %s; the game is left alone from here (8-ball)", why);
    hidClose();
    g_phase = kWatch8;
    g_verify = false;
}

// ---- the 9-ball rack -------------------------------------------------------------------------------
bool applyRack(const Snap& s, bool whole) {
    int moved = 0;
    for (int slot = 1; slot < nb::kBalls; slot++) {
        if (!whole && !g_plan.parked[slot]) continue;
        float wx, wy;
        toWorld(s, g_plan.pos[slot].x, g_plan.pos[slot].y, wx, wy);
        if (!nativeSetBall(g_sim.id, slot, wx, wy)) {
            logf("rack: the call for slot %d failed after %d ball(s) were moved", slot, moved);
            if (moved > 0 && whole) {
                bool ok = nativeDefaultRack(g_sim.id);
                logf("rack: asked the game for its own 8-ball rack again: %s", ok ? "call made" : "call failed");
            }
            return false;
        }
        moved++;
        if (g_verbose && whole)
            logf("rack: slot %d (plays the %d) -> table (%+.4f,%+.4f) world (%.3f,%.3f)%s", slot, g_roles.roleOf(slot),
                 g_plan.pos[slot].x, g_plan.pos[slot].y, wx, wy, g_plan.parked[slot] ? " out of play" : "");
    }
    return true;
}

void rackNine(const Snap& s, ULONGLONG now) {
    int order[7] = {2, 3, 4, 5, 6, 7, 8};
    if (g_randomRack) {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        std::mt19937 rng(static_cast<uint32_t>(q.QuadPart ^ (q.QuadPart >> 32) ^ now));
        std::shuffle(order, order + 7, rng);
    }
    if (!nb::makeRack(g_roles, order, g_plan)) {
        standDown("the rack could not be laid out");
        return;
    }
    logBalls("before the 9-ball rack", s);
    if (!applyRack(s, true)) {
        standDown("the game did not take the 9-ball rack");
        hint("9-BALL", "Could not set up the rack: playing 8-ball. See vise.log.", 6.0f);
        return;
    }
    g_phase = kPlay9;
    g_verify = true;
    g_rackTime = now;
    resetShotTracking();
}

void verifyRack(const Snap& s) {
    g_verify = false;
    int wrong = 0;
    for (int slot = 1; slot < nb::kBalls; slot++) {
        const Ball& b = s.b[slot];
        bool ok = g_plan.parked[slot] ? !b.on
                                      : b.on && std::fabs(b.x - g_plan.pos[slot].x) < 0.002f && std::fabs(b.y - g_plan.pos[slot].y) < 0.002f;
        if (!ok) {
            wrong++;
            logf("rack: slot %d is %s at (%+.4f,%+.4f,%+.4f), wanted %s (%+.4f,%+.4f)", slot, b.on ? "on the table" : "off the table",
                 b.x, b.y, b.z, g_plan.parked[slot] ? "out of play" : "on the table at", g_plan.pos[slot].x, g_plan.pos[slot].y);
        }
    }
    logBalls("after the 9-ball rack", s);
    if (wrong) {
        bool ok = nativeDefaultRack(g_sim.id);
        logf("rack: %d ball(s) are not where the rack put them; asked the game for its own 8-ball rack again: %s", wrong,
             ok ? "call made" : "call failed");
        standDown("the 9-ball rack did not hold");
        hint("9-BALL", "The rack did not hold: back to 8-ball. See vise.log.", 6.0f);
        return;
    }
    logf("rack: 9-ball rack verified: 1 on the foot spot, 9 in the middle%s, slots 10-15 out of play",
         g_swap89 ? " (the black 8-ball plays the 9, the striped 9 plays the 8)" : "");
    hint("9-BALL", g_swap89 ? "Racked. Hit the lowest ball first. The black ball is the 9 in this game; the striped 9 counts as the 8."
                            : "Racked. Hit the lowest ball first: the 1. Pocket the 9 on a legal shot to win.",
         7.0f);
}

// ---- shots -----------------------------------------------------------------------------------------
enum ShotEvent { kNone, kStarted, kEnded };

ShotEvent trackShot(const Snap& s, ULONGLONG now) {
    bool moving = false;
    float fastest = 0.0f;
    for (int i = 0; i < nb::kBalls; i++) {
        if (!s.b[i].on) continue;
        if (g_velTrust) {
            float v = std::sqrt(s.b[i].vx * s.b[i].vx + s.b[i].vy * s.b[i].vy);
            fastest = std::max(fastest, v);
            if (v > 0.01f) moving = true;
        }
        if (g_inShot && g_prevValid && g_prev.b[i].on &&
            (std::fabs(s.b[i].x - g_prev.b[i].x) > 0.0001f || std::fabs(s.b[i].y - g_prev.b[i].y) > 0.0001f))
            moving = true;
    }
    bool frameBack = g_prevValid && s.frame < g_prev.frame;  // the game sets the frame count to 0 at a hit
    bool hitEdge = s.hit && g_prevValid && !g_prev.hit;       // only the flag coming on: it may stay on
    if (g_prevValid && s.hit != g_prev.hit) logf("turn: hit flag %d->%d (frame %d)", g_prev.hit, s.hit, s.frame);
    if (!g_inShot) {
        const char* trig = hitEdge ? "hit flag" : frameBack ? "frame count went back" : fastest > 0.05f ? "a ball is moving" : nullptr;
        if (!trig) {
            // Not a shot: note what the game does between shots.
            if (g_prevValid) {
                if (s.aiming != g_prev.aiming || s.cue != g_prev.cue)
                    logf("turn: aiming %d->%d, cue %d->%d (frame %d)", g_prev.aiming, s.aiming, g_prev.cue, s.cue, s.frame);
                float dx = s.b[0].x - g_prev.b[0].x, dy = s.b[0].y - g_prev.b[0].y;
                if ((dx * dx + dy * dy > 0.02f * 0.02f || s.b[0].on != g_prev.b[0].on) && now - g_lastCueLog > 1000) {
                    g_lastCueLog = now;
                    logf("cue ball: put at (%+.3f,%+.3f) %s by the game with no shot in progress (was (%+.3f,%+.3f) %s)", s.b[0].x, s.b[0].y,
                         s.b[0].on ? "on" : "off", g_prev.b[0].x, g_prev.b[0].y, g_prev.b[0].on ? "on" : "off");
                }
            }
            g_rest = s;
            g_restValid = true;
            return kNone;
        }
        g_inShot = true;
        g_trigger = trig;
        g_hitSeen = s.hit || frameBack || (g_restValid && g_rest.frame == 0 && s.frame > 0);
        g_shotMoved = moving;
        g_shotStart = now;
        g_lastMove = now;
        g_before = g_restValid ? g_rest : g_prevValid ? g_prev : s;
        g_shots++;
        g_sawShot = true;
        logf("shot %d: started (%s): power %.3f, heading %.3f, frame %d, fastest ball %.2f m/s", g_shots, trig, s.power, s.heading,
             s.frame, fastest);
        return kStarted;
    }
    if (s.hit || frameBack || (g_before.frame == 0 && s.frame > 0)) g_hitSeen = true;
    if (frameBack && now - g_shotStart > 500) logf("shot %d: another hit while the balls were still moving", g_shots);
    if (moving) {
        g_lastMove = now;
        g_shotMoved = true;
    }
    // A hit with nothing moving yet: give the balls five seconds to start.
    if (!g_shotMoved && now - g_shotStart < 5000) g_lastMove = now;
    bool timeout = now - g_shotStart > 90000;
    if (timeout && g_velTrust && moving) {
        g_velTrust = false;  // the velocity values never settle: they are not what they were taken for
        logf("shot %d: still 'moving' after 90 s: ball velocities are ignored from here on", g_shots);
    }
    if ((now - g_lastMove >= static_cast<ULONGLONG>(g_restMs) && now - g_shotStart >= 400) || timeout) {
        g_inShot = false;
        return kEnded;
    }
    return kNone;
}

const char* evName(int t) {
    return t == nb::kEvCushion ? "cushion" : t == nb::kEvBall ? "ball" : t == nb::kEvPocket ? "pocket" : "?";
}

// What the game recorded for the shot that has just ended. False if it could not be read.
bool readFacts(nb::ShotFacts& f) {
    static nb::RawEvent ev[nb::kMaxFrames];
    int frames = readShot(g_sim, 0, ev);
    if (frames < 0) return false;
    nb::scanCueBall(ev, frames, f);
    for (int ball = 0; ball < nb::kBalls; ball++) {
        if (ball > 0) frames = readShot(g_sim, ball, ev);
        if (frames < 0) return false;
        nb::scanBall(ball, ev, frames, f);
        if (!g_verbose) continue;
        char line[900];
        int n = 0, shown = 0;
        for (int k = 0; k < frames && shown < 14; k++)
            for (int j = 0; j < 4 && shown < 14; j++) {
                if (ev[k].type[j] < 0) continue;
                n += sprintf_s(line + n, sizeof(line) - n, " f%d:%s(%d)@(%+.2f,%+.2f)", k, evName(ev[k].type[j]), nb::eventOther(ev[k], j),
                               ev[k].pos[j][0], ev[k].pos[j][1]);
                shown++;
            }
        if (shown) logf("shot %d: ball %d, %d frame(s):%s", g_shots, ball, frames, line);
    }
    return true;
}

void describeShot(const nb::ShotFacts& f, const Snap& s, ULONGLONG now) {
    char down[120] = "";
    int n = 0;
    for (int i = 0; i < nb::kBalls; i++)
        if (nb::wentDown(i, tableState(g_before), tableState(s), f)) n += sprintf_s(down + n, sizeof(down) - n, " %d", i);
    logf("shot %d: ended after %llu ms (trigger: %s, hit confirmed: %d, frame %d): first ball hit: slot %d at frame %d; cushion after contact: %d; "
         "cue ball cushions: %d; slots down:%s",
         g_shots, static_cast<unsigned long long>(now - g_shotStart), g_trigger, g_hitSeen, s.frame, f.firstHit, f.contactFrame, f.railAfter,
         f.cushions[0], n ? down : " none");
    logBalls("after the shot", s);
}

void nineBallRuling(const nb::ShotFacts& f, const Snap& s) {
    nb::Ruling r = nb::rule(g_roles, tableState(g_before), tableState(s), f);
    if (!r.valid) {
        logf("ruling: no 9-ball ball was on the table before shot %d: nothing to rule", g_shots);
        return;
    }
    g_ruled++;
    char down[64] = "";
    int n = 0;
    for (int i = 0; i < r.nPocketed; i++) n += sprintf_s(down + n, sizeof(down) - n, "%s%d", i ? ", " : "", r.pocketed[i]);
    char why[200] = "";
    n = 0;
    if (r.scratch) n += sprintf_s(why + n, sizeof(why) - n, "cue ball pocketed; ");
    if (r.noHit) n += sprintf_s(why + n, sizeof(why) - n, "no ball hit; ");
    if (r.wrongBall) {
        if (r.firstRole) n += sprintf_s(why + n, sizeof(why) - n, "hit the %d first, the %d was on; ", r.firstRole, r.lowest);
        else n += sprintf_s(why + n, sizeof(why) - n, "hit a ball that is not in the game first, the %d was on; ", r.lowest);
    }
    if (r.noRail) n += sprintf_s(why + n, sizeof(why) - n, "no ball reached a cushion after the hit; ");
    if (n >= 2) why[n - 2] = '\0';
    logf("ruling %d (shot %d): %s | on: %d | first hit: %d | down: %s | scratch %d, no hit %d, wrong ball %d, no cushion %d | 9 down %d | next on: %d",
         g_ruled, g_shots, r.win ? "WIN" : r.foul ? "FOUL" : r.keepsTurn ? "LEGAL, keeps the table" : "LEGAL, turn passes", r.lowest,
         r.firstRole, r.nPocketed ? down : "none", r.scratch, r.noHit, r.wrongBall, r.noRail, r.nineDown, r.nextLowest);

    char body[400];
    if (r.win) {
        g_phase = kOver9;
        sprintf_s(body, "The 9 is down on a legal shot: the shooter wins the rack. The game's own 8-ball goes on underneath; leave the table to end it.");
        hint("9-BALL: RACK WON", body, 10.0f);
        logf("game: 9-ball rack won at shot %d; NineBall only watches from here", g_shots);
        return;
    }
    if (r.respotNine) {
        nb::XY others[nb::kBalls];
        int m = 0;
        int nine = g_roles.slotOf(9);
        for (int i = 0; i < nb::kBalls; i++)
            if (i != nine && s.b[i].on) others[m++] = nb::XY{s.b[i].x, s.b[i].y};
        nb::XY spot;
        if (nb::findSpot(others, m, spot)) {
            float wx, wy;
            toWorld(s, spot.x, spot.y, wx, wy);
            bool ok = nativeSetBall(g_sim.id, nine, wx, wy);
            logf("respot: the 9 (slot %d) back at table (%+.4f,%+.4f): %s", nine, spot.x, spot.y, ok ? "call made" : "call FAILED");
        } else {
            logf("respot: no free place on the long string for the 9: it stays down");
        }
    }
    if (r.foul) {
        sprintf_s(body, "%s. Ball in hand for the incoming player.%s%s", why, r.respotNine ? " The 9 is back on its spot." : "",
                  r.nextLowest ? "" : " No ball left.");
        if (r.nextLowest) sprintf_s(body + strlen(body), sizeof(body) - strlen(body), " On next: the %d.", r.nextLowest);
        hint("9-BALL: FOUL", body, 8.0f);
    } else if (r.keepsTurn) {
        sprintf_s(body, "Down: %s. The shooter keeps the table. On next: the %d.", down, r.nextLowest);
        hint("9-BALL: LEGAL SHOT", body, 6.0f);
    } else {
        sprintf_s(body, "Nothing down. The turn passes. On: the %d.", r.nextLowest);
        hint("9-BALL: LEGAL SHOT", body, 6.0f);
    }
}

void shotEnded(const Snap& s, ULONGLONG now) {
    bool watchOnly = g_phase != kPlay9;
    if (watchOnly && !g_log8) return;
    nb::ShotFacts f;
    if (!readFacts(f)) {
        logf("shot %d: the game's record of the shot could not be read", g_shots);
        if (!watchOnly) standDown("the shot record could not be read");
        return;
    }
    describeShot(f, s, now);
    if (watchOnly) return;
    if (!g_hitSeen) {
        logf("ruling: shot %d had ball movement but no hit was seen: not ruled", g_shots);
        return;
    }
    nineBallRuling(f, s);
}

// ---- each script tick ------------------------------------------------------------------------------
void promptTick(const Snap& s, ULONGLONG now) {
    if (breakTaken(s)) {
        choose(8, "the break was taken before a choice was made", now);
        return;
    }
    Pad p = readPad();
    bool left = p.left, right = p.right, conf = confirmHeld(p), k8 = keyHeld(g_key8), k9 = keyHeld(g_key9);
    bool pl = left && !g_wasLeft, pr = right && !g_wasRight, pc = conf && !g_wasConfirm, p8 = k8 && !g_wasKey8, p9 = k9 && !g_wasKey9;
    g_wasLeft = left; g_wasRight = right; g_wasConfirm = conf; g_wasKey8 = k8; g_wasKey9 = k9;
    if (p8) { choose(8, "key", now); return; }
    if (p9) { choose(9, "key", now); return; }
    if (pc) { choose(g_sel, "confirm button", now); return; }
    int sel = pl && !pr ? 8 : pr && !pl ? 9 : g_sel;
    if (pl || pr) g_deadline = now + g_promptMs;  // a press gives the full time again
    if (sel != g_sel) {
        g_sel = sel;
        logf("prompt: %d-ball selected (D-pad %s), waiting for %s", sel, sel == 8 ? "left" : "right", kConfirmLabels[g_confirm]);
        char body[120];
        sprintf_s(body, "%d-ball selected. Press %s to confirm.", sel, kConfirmLabels[g_confirm]);
        hint("POOL", body, 4.0f);
    }
    if (now >= g_deadline) choose(8, "nothing was confirmed in time", now);
}

void wait9Tick(const Snap& s, ULONGLONG now) {
    if (breakTaken(s)) {
        logf("rack: the break was taken before the 9-ball rack could be set");
        hint("9-BALL", "The break was already taken: this game stays 8-ball.", 6.0f);
        standDown("too late to rack");
        return;
    }
    float diff = -9.0f;
    bool ready = allOn(s) && s.table && !g_inShot && !s.hit;
    if (ready) {
        diff = pocketCheck(g_sim, s);
        ready = diff >= 0.0f && diff < 0.003f;
    }
    if (ready) {
        logf("rack: the table from natives and from memory agree to %.4f m; setting the 9-ball rack", diff);
        rackNine(s, now);
        return;
    }
    if (now >= g_deadline) {
        logf("rack: not ready after 15 s (balls with objects %d, on the table %d, table object %d, pocket check %.4f)", s.objs, s.onCount,
             s.table, diff);
        hint("9-BALL", "Could not set up the rack: playing 8-ball. See vise.log.", 6.0f);
        standDown("the game was never ready for the rack");
    }
}

// The game racked again on the same simulation (a rematch): start over with the choice.
bool newRack(const Snap& s, ULONGLONG now) {
    if (!g_sawShot || !g_leftRack || g_inShot || !isDefaultRack(s)) return false;
    logf("game: sim %d is back in the opening 8-ball rack after %d shot(s): a new game", g_sim.id, g_shots);
    hidClose();
    follow(g_sim, s, true, now);
    return true;
}

void play9Tick(const Snap& s, ShotEvent ev, ULONGLONG now) {
    if (g_verify) {
        verifyRack(s);
        return;
    }
    if (ev == kEnded) {
        shotEnded(s, now);
        return;
    }
    if (g_inShot) return;
    if (newRack(s, now)) return;
    // The balls taken out of play must stay out.
    bool back = false;
    for (int slot = 10; slot < nb::kBalls; slot++) back = back || s.b[slot].on;
    if (!back) return;
    if (g_shots == 0 && g_reracks < 3) {
        g_reracks++;
        logf("rack: the game put the balls back before the break (time %d): setting the 9-ball rack again", g_reracks);
        logBalls("as the game put them", s);
        if (applyRack(s, true)) g_verify = true;
        else standDown("the game did not take the 9-ball rack again");
    } else if (g_shots > 0 && g_reparks < 5) {
        g_reparks++;
        logf("rack: a ball of 10-15 is back on the table in mid-game (time %d): taking it out again", g_reparks);
        logBalls("as the game put them", s);
        if (!applyRack(s, false)) standDown("the game did not take the balls out again");
    } else {
        standDown("the game keeps putting the balls 10-15 back");
    }
}

void engagedTick(const SimRef* sims, int n, ULONGLONG now) {
    const SimRef* mine = nullptr;
    for (int i = 0; i < n; i++)
        if (sims[i].id == g_sim.id) mine = &sims[i];
    if (!mine) {
        leave("the game ended its pool simulation");
        return;
    }
    g_sim = *mine;
    Snap s;
    if (!readSnap(g_sim, s)) {
        if (++g_readFails >= 10) {
            logf("memory: the state of sim %d could not be read 10 times in a row", g_sim.id);
            leave("unreadable");
        }
        return;
    }
    g_readFails = 0;
    ShotEvent ev = trackShot(s, now);
    if (!g_leftRack && !isDefaultRack(s)) g_leftRack = true;
    switch (g_phase) {
        case kPrompt: promptTick(s, now); break;
        case kWait9: wait9Tick(s, now); break;
        case kPlay9: play9Tick(s, ev, now); break;
        case kOver9:
        case kWatch8:
            if (ev == kEnded) shotEnded(s, now);
            else if (!g_inShot) newRack(s, now);
            break;
        case kIdle: break;
    }
    g_prev = s;
    g_prevValid = true;
}

void idleTick(const SimRef* sims, int n, ULONGLONG now) {
    bool first = !g_scanned;
    g_scanned = true;
    if (n == 0) {
        g_farLoggedId = -1;
        if (g_logThreads && now >= g_nextThreads) {
            g_nextThreads = now + 5000;
            listThreads(g_threadsBefore);
        }
        return;
    }
    Vec3 me;
    if (!playerPos(me)) return;
    const SimRef* best = nullptr;
    Snap bestSnap;
    float bestDist = 1e9f;
    for (int i = 0; i < n; i++) {
        Snap s;
        if (!readSnap(sims[i], s)) continue;
        // Ready to look at: the script has named the table and all 16 balls.
        if (!s.table || s.objs != nb::kBalls) continue;
        float d = std::hypot(s.origin[0] - me.x, s.origin[1] - me.y);
        if (d < bestDist) {
            bestDist = d;
            best = &sims[i];
            bestSnap = s;
        }
    }
    if (!best) return;
    if (bestDist > g_tableDist) {
        if (g_farLoggedId != best->id) {
            g_farLoggedId = best->id;
            logf("game: pool sim %d exists %.1f m away (table at %.1f,%.1f,%.1f): not followed unless you come within %.1f m", best->id,
                 bestDist, bestSnap.origin[0], bestSnap.origin[1], bestSnap.origin[2], g_tableDist);
        }
        return;
    }
    bool opening = isDefaultRack(bestSnap);
    // A game that was already there when the plugin first looked, or that the player walked up to,
    // counts as new only while it still stands in the opening rack.
    bool fresh = opening || (!first && g_farLoggedId != best->id && allOn(bestSnap));
    logf("game: pool sim %d found (%d in the game's list): table at (%.2f,%.2f,%.2f), you are %.1f m away; balls with objects %d, on the table %d; "
         "%s; aiming %d, cue %d, frame %d%s",
         best->id, n, bestSnap.origin[0], bestSnap.origin[1], bestSnap.origin[2], bestDist, bestSnap.objs, bestSnap.onCount,
         opening ? "the game's opening 8-ball rack" : allOn(bestSnap) ? "all balls up but NOT in the game's opening rack" : "balls already down",
         bestSnap.aiming, bestSnap.cue, bestSnap.frame, first ? "; it was there when NineBall first looked" : "");
    logBalls("when found", bestSnap);
    if (g_logThreads) logNewThreads();
    float w[3];
    bool nat = nativePocket(best->id, 0, w);
    float mx, my;
    toWorld(bestSnap, nb::kPocket[0].x, nb::kPocket[0].y, mx, my);
    logf("game: pocket 0 by native: %s (%.3f,%.3f,%.3f); from memory: (%.3f,%.3f)", nat ? "ok" : "no answer", nat ? w[0] : 0.0f,
         nat ? w[1] : 0.0f, nat ? w[2] : 0.0f, mx, my);
    follow(*best, bestSnap, fresh, now);
}

// Without the memory layer: say when a pool game starts and ends (found through a native), nothing more.
int g_probeId = -1, g_probeNext;
bool g_probeTold;
void nativeOnlyTick() {
    float w[3];
    if (g_probeId >= 0) {
        if (nativePocket(g_probeId, 0, w)) return;
        logf("game: pool sim %d is gone (seen through natives only)", g_probeId);
        g_probeId = -1;
        return;
    }
    for (int i = 0; i < 128; i++) {
        int id = g_probeNext;
        g_probeNext = (g_probeNext + 1) & 1023;
        if (!nativePocket(id, 0, w)) continue;
        g_probeId = id;
        logf("game: pool sim %d exists (pocket 0 at %.2f,%.2f,%.2f), seen through natives only: the balls cannot be read, so this game is 8-ball",
             id, w[0], w[1], w[2]);
        if (!g_probeTold && g_mode != kAlways8) {
            g_probeTold = true;
            hint("NINEBALL", "9-ball is not available with this game build: playing 8-ball. See vise.log.", 6.0f);
        }
        return;
    }
}

void VISE_CALL onTick(void*, double) {
    if (!g_inv.ready()) return;
    ULONGLONG now = GetTickCount64();
    if (g_phase == kIdle) {
        if (now < g_nextScan) return;
        g_nextScan = now + 250;
    }
    if (!memReady(now)) {
        if (g_mem == kMemNo) nativeOnlyTick();
        return;
    }
    SimRef sims[8];
    int n = listSims(sims, 8);
    if (n < 0) {
        static ULONGLONG told;
        if (now - told > 10000) {
            told = now;
            logf("memory: the game's list of pool simulations could not be read");
        }
        if (g_phase != kIdle && ++g_readFails >= 10) leave("the list of simulations is unreadable");
        return;
    }
    if (g_phase == kIdle) idleTick(sims, n, now);
    else engagedTick(sims, n, now);
}

}  // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    const vise::Host api(host);
    if (const auto st = api.check(); st != VISE_OK) return st;
    if (g_host) return VISE_ERR_ALREADY_REGISTERED;
    if (!host->unregister_tick || !api.has_capability("script_tick")) return VISE_ERR_NOT_SUPPORTED;
    if (const auto st = vise::fill_info(info, "NineBall", kVersion, "jayem1427"); st != VISE_OK) return st;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&onTick), &g_module);
    loadSettings();
    if (const auto st = api.register_tick(onTick, nullptr, &g_tick); st != VISE_OK) return st;
    g_host = api;
    g_inv.bind(api);
    logf("%s loaded: mode %s, prompt %d s, confirm %s, keys 0x%02X/0x%02X, table within %.1f m, random rack %d, swap 8 and 9 %d, hud %d",
         kVersion, g_mode == kAsk ? "ask" : g_mode == kAlways8 ? "8" : "9", g_promptMs / 1000, kConfirmNames[g_confirm], g_key8, g_key9,
         g_tableDist, g_randomRack, g_swap89, g_hud);
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (g_host.get() != host) return;
    (void)g_host.unregister_tick(g_tick);
    hidClose();
    logf("unloaded");
    g_host = vise::Host(nullptr);
    g_inv = vise::game::NativeInvoker();
}
