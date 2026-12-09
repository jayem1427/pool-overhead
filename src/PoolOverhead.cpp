// PoolOverhead: press R3 at a pool table for a top-down view of the shot.
//
// A ViceHook plugin (.asi). Pressing R3 (DualSense, read straight from the pad's
// HID reports; or an Xbox pad's right-stick click through XInput) while the
// game's own camera is looking down at a table puts a scripted camera straight
// above the table, squared to its rails. It stays on, through shots, until R3
// is pressed again or the player walks away from the table.
//
// Settings in PoolOverhead.ini beside the .asi (all optional):
//   [camera]  height = 2.25   metres above the table surface
//             fov = 72        degrees
//             near_clip = 1.4 nothing nearer the camera than this is drawn (clears the lamp)
//             ahead = 0.5     metres past the cue ball, along the aim, to centre on
//             table_drop = 0.24  how far the table surface is below the player's position
//             key = 0         a keyboard virtual-key code that also works, 0 = none
//             button = r3     r3 or l3
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <xinput.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "natives.h"  // from the ViceHook SDK (SDK/inc)

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "xinput.lib")

namespace {

HMODULE g_module;
HANDLE g_onceMutex;

// ---- settings --------------------------------------------------------------
float g_height = 2.25f, g_fov = 72.0f, g_tableFov = 48.0f, g_tableDrop = 0.24f, g_nearClip = 1.4f, g_ahead = 0.5f;
int g_key = 0;
BYTE g_dsMask = 0x80;          // DualSense buttons byte: L3 0x40, R3 0x80
WORD g_xiMask = XINPUT_GAMEPAD_RIGHT_THUMB;

std::wstring iniPath() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(g_module, p, MAX_PATH);
    std::wstring s = p;
    size_t dot = s.find_last_of(L'.');
    if (dot != std::wstring::npos) s.resize(dot);
    return s + L".ini";
}

float iniFloat(const std::wstring& ini, const wchar_t* key, float def) {
    wchar_t buf[64];
    wchar_t defs[64];
    swprintf_s(defs, L"%g", def);
    GetPrivateProfileStringW(L"camera", key, defs, buf, 64, ini.c_str());
    return static_cast<float>(_wtof(buf));
}

void loadSettings() {
    std::wstring ini = iniPath();
    g_height = iniFloat(ini, L"height", g_height);
    g_fov = iniFloat(ini, L"fov", g_fov);
    g_tableDrop = iniFloat(ini, L"table_drop", g_tableDrop);
    g_tableFov = iniFloat(ini, L"table_fov", g_tableFov);
    g_nearClip = iniFloat(ini, L"near_clip", g_nearClip);
    g_ahead = iniFloat(ini, L"ahead", g_ahead);
    g_key = GetPrivateProfileIntW(L"camera", L"key", 0, ini.c_str());
    wchar_t btn[16];
    GetPrivateProfileStringW(L"camera", L"button", L"r3", btn, 16, ini.c_str());
    if (_wcsicmp(btn, L"l3") == 0) { g_dsMask = 0x40; g_xiMask = XINPUT_GAMEPAD_LEFT_THUMB; }
}

// ---- DualSense stick click from HID input reports ------------------------------------
// Read on the script tick with overlapped reads (no thread of our own, so
// unloading the plugin never leaves code running): each tick drains the
// reports that came in since the last one and keeps the newest.
bool g_dsBtn;
HANDLE g_hid = INVALID_HANDLE_VALUE;
OVERLAPPED g_ov;
BYTE g_report[128];
bool g_pending;
ULONGLONG g_nextOpen;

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
        std::vector<BYTE> buf(need);
        auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, need, nullptr, nullptr)) continue;
        // Read access, shared: the game keeps reading the pad as before.
        HANDLE h = CreateFileW(det->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        if (isDualSense(h)) found = h; else CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

// The byte holding L1 R1 L2 R2 Create Options L3 R3; L3 is 0x40, R3 0x80.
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
    g_dsBtn = false;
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
        if (b >= 0) g_dsBtn = (g_report[b] & g_dsMask) != 0;
    }
}

bool xinputBtn() {
    for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) {
        XINPUT_STATE s{};
        if (XInputGetState(i, &s) == ERROR_SUCCESS && (s.Gamepad.wButtons & g_xiMask)) return true;
    }
    return false;
}

bool held() {
    hidPoll();
    if (g_dsBtn) return true;
    if (g_key && (GetAsyncKeyState(g_key) & 0x8000)) return true;
    static ULONGLONG nextPad;  // XInput polling of empty slots is slow: twice a second is plenty when idle
    static bool padWas;
    ULONGLONG now = GetTickCount64();
    if (padWas || now >= nextPad) {
        padWas = xinputBtn();
        nextPad = now + 500;
    }
    return padWas;
}

// ---- the camera ------------------------------------------------------------
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) {
        h += static_cast<uint8_t>(tolower(static_cast<unsigned char>(*s)));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

Vector3 vec(float x, float y, float z) {
    Vector3 v;
    v.x = x; v.y = y; v.z = z;
    return v;
}

int g_cam = -1;
float g_useFov;
bool g_on;                 // toggled on by the button
Vector3 g_pose;
float g_poseYaw, g_poseFov;

float angleGap(float a, float b) {
    float d = fmodf(a - b, 6.2831853f);
    if (d < 0) d += 6.2831853f;
    return d > 3.1415927f ? 6.2831853f - d : d;
}

// A straight-down ray at (x, y) through the table surface. TRUE with the table's
// centre, surface height and heading when it hits an object whose origin is well
// below the surface (a table, not a ball resting on it).
bool probeTable(const Entity& me, float x, float y, float surface, float& tx, float& ty, float& tz, float& th) {
    int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(vec(x, y, surface + 0.6f),
                                                                          vec(x, y, surface - 0.6f), -1, me, 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    int state = static_cast<int>(SHAPETEST::GET_SHAPE_TEST_RESULT(
        test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal),
        reinterpret_cast<Any>(ent), FALSE));
    if (state != 2 || (hit[0] & 0xFF) == 0) return false;
    Vector3 e, n;
    std::memcpy(&e, end, sizeof(e));
    std::memcpy(&n, normal, sizeof(n));
    Entity obj;
    obj.a = ent[0];
    obj.b = ent[1];
    if (!obj.valid() || n.z < 0.9f || !ENTITY::IS_ENTITY_AN_OBJECT(obj)) return false;
    Vector3 o = ENTITY::GET_ENTITY_COORDS(obj, FALSE);
    if (o.z > e.z - 0.3f) return false;  // a ball or something else lying on the table
    float ox = o.x - x, oy = o.y - y;
    if (ox * ox + oy * oy > 2.5f * 2.5f) return false;
    tx = o.x;
    ty = o.y;
    tz = e.z;
    th = ENTITY::GET_ENTITY_HEADING(obj);
    return true;
}

bool findTable(const Entity& me, float x, float y, float surface, float& tx, float& ty, float& tz, float& th) {
    // Right where the game camera looks first; then a little to each side, in case a ball is there.
    static const float off[][2] = {{0, 0}, {0.2f, 0}, {-0.2f, 0}, {0, 0.2f}, {0, -0.2f}, {0.4f, 0.4f}, {-0.4f, -0.4f}};
    for (auto& d : off)
        if (probeTable(me, x + d[0], y + d[1], surface, tx, ty, tz, th)) return true;
    return false;
}

// Where the overhead camera goes, from the game camera: the point its view ray
// meets the table surface. False when it isn't looking down at a table near the player.
bool overheadPose(Vector3& pos, float& yaw) {
    if (!CAM::IS_GAMEPLAY_CAM_RENDERING()) return false;  // the pool game's own shot camera is on
    Entity me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) return false;
    if (ENTITY::GET_ENTITY_SPEED(me) > 0.5f) return false;  // walking or running: not at a table
    Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    Vector3 c = CAM::GET_FINAL_RENDERED_CAM_COORD();
    Vector3 r = CAM::GET_FINAL_RENDERED_CAM_ROT(2);  // radians: x pitch, z yaw
    float pitch = r.x;
    yaw = r.z;
    if (pitch > -0.15f) return false;  // not looking down
    float dx = -sinf(yaw) * cosf(pitch), dy = cosf(yaw) * cosf(pitch), dz = sinf(pitch);
    float surface = p.z - g_tableDrop;
    float t = (surface - c.z) / dz;
    if (t <= 0.0f || t > 5.0f) return false;
    float hx = c.x + dx * t, hy = c.y + dy * t;
    float ddx = hx - p.x, ddy = hy - p.y;
    if (ddx * ddx + ddy * ddy > 3.0f * 3.0f) return false;
    // Best: find the table under that point and square the view to it, long sides across the screen.
    float tx, ty, tz, th;
    if (findTable(me, hx, hy, surface, tx, ty, tz, th)) {
        // Of the two yaws that put the table's length across the screen, the one facing the way
        // the player looks: the player stays at the bottom of the picture.
        float a = th + 1.5707963f, b = th - 1.5707963f;
        yaw = angleGap(a, yaw) <= angleGap(b, yaw) ? a : b;
        pos = vec(tx, ty, tz + g_height);
        g_useFov = g_tableFov;
        return true;
    }
    // No table found: centre a little past the cue ball, along the aim, turned with the aim.
    float hl = sqrtf(dx * dx + dy * dy);
    if (hl > 0.01f) { hx += dx / hl * g_ahead; hy += dy / hl * g_ahead; }
    pos = vec(hx, hy, surface + g_height);
    g_useFov = g_fov;
    return true;
}

void startOverhead(const Vector3& pos, float yaw) {
    g_cam = CAM::CREATE_CAMERA(joaat("DEFAULT_SCRIPTED_CAMERA"), FALSE);
    if (g_cam <= 0 || !CAM::DOES_CAM_EXIST(g_cam)) { g_cam = -1; return; }
    CAM::SET_CAM_COORD(g_cam, pos, TRUE);
    CAM::SET_CAM_ROT(g_cam, vec(-1.5707f, 0.0f, yaw), 2, TRUE);
    CAM::SET_CAM_FOV(g_cam, g_useFov);
    // Above the table hangs a lamp: start drawing past it.
    CAM::SET_CAM_NEAR_CLIP(g_cam, g_nearClip);
    CAM::SET_CAM_ACTIVE(g_cam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
}

void stopOverhead() {
    if (g_cam < 0) return;
    if (CAM::DOES_CAM_EXIST(g_cam)) {
        // Only hand the view back if ours is still the one shown: if the pool game switched to its
        // own shot camera meanwhile, leave that alone.
        if (CAM::IS_CAM_ACTIVE(g_cam)) {
            CAM::SET_CAM_ACTIVE(g_cam, FALSE);
            if (!CAM::IS_GAMEPLAY_CAM_RENDERING()) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
        }
        CAM::DESTROY_CAM(g_cam, FALSE);
    }
    g_cam = -1;
}

void scriptMain() {
    loadSettings();
    char msg[160];
    sprintf_s(msg, "PoolOverhead: R3 toggles the overhead view at a pool table (height %.2f m, fov %.0f)", g_height,
              g_tableFov);
    logLine(msg);
    showNotification("PoolOverhead ready: press R3 at a pool table");
    bool was = false;
    for (;;) {
        bool h = held();
        bool pressed = h && !was;
        was = h;
        if (pressed) {
            if (g_on) {
                g_on = false;
                stopOverhead();
            } else {
                Vector3 pos;
                float yaw;
                if (overheadPose(pos, yaw)) {
                    g_on = true;
                    g_pose = pos;
                    g_poseYaw = yaw;
                    g_poseFov = g_useFov;
                    startOverhead(pos, yaw);
                }
            }
        } else if (g_on) {
            Entity me = PLAYER::PLAYER_PED_ID();
            Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            float dx = p.x - g_pose.x, dy = p.y - g_pose.y;
            if (dx * dx + dy * dy > 4.0f * 4.0f) {
                // Walked away from the table: off.
                g_on = false;
                stopOverhead();
            } else if (g_cam >= 0 && (!CAM::DOES_CAM_EXIST(g_cam) || !CAM::IS_CAM_RENDERING(g_cam))) {
                // The pool game's shot camera (or a cutscene) took over: drop ours without touching
                // what is shown, and come back once the game's own camera is back.
                if (CAM::DOES_CAM_EXIST(g_cam)) CAM::DESTROY_CAM(g_cam, FALSE);
                g_cam = -1;
            } else if (g_cam < 0 && CAM::IS_GAMEPLAY_CAM_RENDERING()) {
                g_useFov = g_poseFov;
                startOverhead(g_pose, g_poseYaw);
            }
        }
        WAIT(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        // LarpCity v1.2.4 loads .asi files in mods\ itself and ViceHook loads them again:
        // only the first copy in the process does anything.
        wchar_t name[64];
        swprintf_s(name, L"Local\\PoolOverhead-%lu", GetCurrentProcessId());
        g_onceMutex = CreateMutexW(nullptr, FALSE, name);
        if (!g_onceMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (g_onceMutex) CloseHandle(g_onceMutex);
            g_onceMutex = nullptr;
            return TRUE;
        }
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH && g_onceMutex) {
        scriptUnregister(module);
        hidClose();
        CloseHandle(g_onceMutex);
        g_onceMutex = nullptr;
    }
    return TRUE;
}
