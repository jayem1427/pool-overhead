// NineBall research: catch the pool script in the act ([research] trap = 1, off by default).
// Included by NineBall.cpp after research.hpp.
//
// While a pool game is followed, the four pool natives below get a hardware execute breakpoint each
// (debug registers DR0-DR3 of every thread of the process, set through Get/SetThreadContext from a
// short-lived worker thread; no code is patched, no game memory is written). A vectored exception
// handler answers the breakpoint: it notes the thread, the caller chain (unwound from the exception
// context), the stack, and, when a register holds the script interpreter's run state (its +0x08 is a
// script thread object, docs\game-notes.md), the script thread, the program and the bytecode position.
// Then the native runs as usual. The tick logs one line per distinct caller and writes one small text
// dump per caller. The breakpoints are taken off when the game ends and when the plugin unloads.
// Anything unexpected (a check fails, a debug register already in use, the worker hangs) and it stands
// down for the session.

#include <tlhelp32.h>

namespace trap {

struct Target {
    const char* name;
    uintptr_t rva;  // the native's handler (research.hpp kPoolNatives; build 1.0.2.1)
};
const Target kTargets[4] = {
    {"HIT_POOL_CUE_BALL", 0x03E891B0},
    {"STAT_POOL_GAME_ENDED", 0x04464590},
    {"GET_BALL_FIRST_CONTACT_EVENT", 0x03E84D40},
    {"GET_NUMBER_OF_BALL_CUSHION_HITS", 0x03E86940},
};
constexpr int kSlots = 4;
constexpr int kRing = 48;          // distinct callers recorded per session
constexpr LONG kMaxHits = 20000;   // after this many hits, a thread that hits drops its breakpoints
constexpr int kStackWords = 32;
constexpr int kChain = 8;
constexpr ULONG64 kOurDr7 = 0x55;  // L0..L3; RW/LEN 00 = execute, 1 byte
constexpr ULONG64 kSlotDr7Mask = 0xFFFF00FFull;

// The interpreter's run state (docs\game-notes.md): +0x08 thread, +0x48 call frame; frame +0x00 ip,
// +0x08 program; program +0x10 name hash, +0xE8 code base.
constexpr uint64_t kRunThread = 0x08, kRunFrame = 0x48, kFrameIp = 0x00, kFrameProgram = 0x08;
constexpr int kGprCount = 16;
const char* const kGprName[kGprCount] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                         "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
const int kStateRegs[] = {5, 3, 6, 7, 12, 13, 14, 15};  // rbp first (the interpreter keeps it there)

struct Hit {
    volatile LONG ready;
    int slot;
    DWORD tid;
    uint64_t rip;
    uint64_t gpr[kGprCount];
    uint64_t chain[kChain];
    int nChain;
    int unwound;  // frames found through the image's unwind data (the rest: return address on the stack)
    uint64_t stack[kStackWords];
    int stateReg;  // -1: no register holds a script run state
    uint64_t thread, frame, ip, program, code;
    uint32_t progHash;
    BYTE window[64];  // bytecode from ip - 16
    int haveWindow;
};

// ---- shared with the exception handler (plain data only) --------------------------------------------
volatile LONG g_armed;
uint64_t g_addr[kSlots];
uint64_t g_threads[64];
volatile LONG g_nThreads;
volatile LONG g_hits, g_slotHits[kSlots];
volatile LONG64 g_seen[kRing * 2];
Hit g_ring[kRing];
volatile LONG g_ringHead;

bool vrd(uint64_t a, void* out, size_t n) {
    if (a < 0x10000 || a > 0x7FFFFFFFFFFFull) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(a), out, n, &got) && got == n;
}

// Walks the caller chain from the exception context: the image's unwind data where there is some,
// else the return address on top of the stack. Plain C, guarded.
int walk(const CONTEXT* from, uint64_t* out, int cap, int* unwound) {
    static_assert(sizeof(CONTEXT) < 4096, "on the stack");
    CONTEXT ctx;
    memcpy(&ctx, from, sizeof(ctx));
    int n = 0;
    *unwound = 0;
    __try {
        for (int i = 0; i < cap + 1; i++) {
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
            if (fe) {
                PVOID handlerData = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fe, &ctx, &handlerData, &establisher, nullptr);
                (*unwound)++;
            } else {
                uint64_t ret = 0;
                if (!vrd(ctx.Rsp, &ret, 8)) break;
                ctx.Rip = ret;
                ctx.Rsp += 8;
            }
            if (ctx.Rip < 0x10000) break;
            if (n < cap) out[n++] = ctx.Rip;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

bool seenBefore(int slot, uint64_t caller) {
    LONG64 key = static_cast<LONG64>((caller << 2) | static_cast<uint64_t>(slot)) | 1;
    for (int i = 0; i < kRing * 2; i++) {
        LONG64 v = g_seen[i];
        if (v == key) return true;
        if (v == 0) {
            LONG64 was = InterlockedCompareExchange64(&g_seen[i], key, 0);
            if (was == 0) return false;
            if (was == key) return true;
        }
    }
    return true;  // full: treat as seen
}

LONG CALLBACK onException(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = ep->ContextRecord;
    int slot = -1;
    for (int s = 0; s < kSlots; s++)
        if (g_addr[s] && c->Rip == g_addr[s]) slot = s;
    if (slot < 0) return EXCEPTION_CONTINUE_SEARCH;  // not ours (another breakpoint or a single step)
    c->Dr6 &= ~0xFull;
    c->EFlags |= 0x10000;  // RF: the instruction runs without hitting again
    if (!g_armed) {
        // A breakpoint left behind (taken off everywhere else, or a worker that ran late): off for this thread.
        c->Dr7 &= ~kSlotDr7Mask;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    LONG n = InterlockedIncrement(&g_hits);
    InterlockedIncrement(&g_slotHits[slot]);
    if (n > kMaxHits) {
        c->Dr7 &= ~kSlotDr7Mask;  // this thread stops hitting
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    uint64_t caller = 0;
    vrd(c->Rsp, &caller, 8);
    if (seenBefore(slot, caller)) return EXCEPTION_CONTINUE_EXECUTION;
    LONG idx = InterlockedIncrement(&g_ringHead) - 1;
    if (idx < 0 || idx >= kRing) return EXCEPTION_CONTINUE_EXECUTION;
    Hit& h = g_ring[idx];
    h.slot = slot;
    h.tid = GetCurrentThreadId();
    h.rip = c->Rip;
    const DWORD64 regs[kGprCount] = {c->Rax, c->Rcx, c->Rdx, c->Rbx, c->Rsp, c->Rbp, c->Rsi, c->Rdi,
                                     c->R8,  c->R9,  c->R10, c->R11, c->R12, c->R13, c->R14, c->R15};
    for (int i = 0; i < kGprCount; i++) h.gpr[i] = regs[i];
    h.nChain = walk(c, h.chain, kChain, &h.unwound);
    for (int i = 0; i < kStackWords; i++)
        if (!vrd(c->Rsp + i * 8ull, &h.stack[i], 8)) h.stack[i] = 0;
    h.stateReg = -1;
    LONG nt = g_nThreads;
    for (int r : kStateRegs) {
        uint64_t th = 0;
        if (!vrd(regs[r] + kRunThread, &th, 8) || !th) continue;
        bool known = false;
        for (LONG i = 0; i < nt && i < 64; i++) known = known || g_threads[i] == th;
        if (!known) continue;
        h.stateReg = r;
        h.thread = th;
        vrd(regs[r] + kRunFrame, &h.frame, 8);
        vrd(h.frame + kFrameIp, &h.ip, 8);
        vrd(h.frame + kFrameProgram, &h.program, 8);
        vrd(h.program + research::kProgHash, &h.progHash, 4);
        vrd(h.program + research::kProgCode, &h.code, 8);
        h.haveWindow = vrd(h.ip - 16, h.window, sizeof(h.window));
        break;
    }
    MemoryBarrier();
    h.ready = 1;
    return EXCEPTION_CONTINUE_EXECUTION;
}

// ---- the tick side --------------------------------------------------------------------------------------
int g_state;          // 0 not armed, 1 armed, 2 off for the session
PVOID g_veh;
bool g_pinned;
int g_processed;
ULONGLONG g_armedAt;
int g_rearms;
std::wstring g_dir;
bool g_dirTried;

struct Job {
    bool set;
    int changed, already, conflicts, failed, threads;
};
Job g_job;  // static: a worker that outlives its wait still has it

DWORD WINAPI worker(LPVOID) {
    Job& j = g_job;
    const DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        j.failed = -1;
        return 1;
    }
    THREADENTRY32 te;
    te.dwSize = sizeof(te);
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        j.threads++;
        HANDLE h = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (!h) {
            j.failed++;
            continue;
        }
        if (SuspendThread(h) == static_cast<DWORD>(-1)) {
            CloseHandle(h);
            j.failed++;
            continue;
        }
        alignas(16) CONTEXT ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(h, &ctx)) {
            bool ours = ctx.Dr0 == g_addr[0] && ctx.Dr1 == g_addr[1] && ctx.Dr2 == g_addr[2] && ctx.Dr3 == g_addr[3];
            bool used = (ctx.Dr7 & 0xFF) != 0;
            if (j.set) {
                if (used && !ours) {
                    j.conflicts++;  // someone else's breakpoints: left alone
                } else if (ours && (ctx.Dr7 & kOurDr7) == kOurDr7) {
                    j.already++;
                } else {
                    ctx.Dr0 = g_addr[0];
                    ctx.Dr1 = g_addr[1];
                    ctx.Dr2 = g_addr[2];
                    ctx.Dr3 = g_addr[3];
                    ctx.Dr6 = 0;
                    ctx.Dr7 = (ctx.Dr7 & ~kSlotDr7Mask) | kOurDr7;
                    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
                    if (SetThreadContext(h, &ctx)) j.changed++;
                    else j.failed++;
                }
            } else if (ours) {
                ctx.Dr0 = ctx.Dr1 = ctx.Dr2 = ctx.Dr3 = 0;
                ctx.Dr6 = 0;
                ctx.Dr7 &= ~kSlotDr7Mask;
                ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
                if (SetThreadContext(h, &ctx)) j.changed++;
                else j.failed++;
            }
        } else {
            j.failed++;
        }
        ResumeThread(h);
        CloseHandle(h);
    }
    CloseHandle(snap);
    return 0;
}

// Runs the worker and waits for it. False: it did not finish in time (it may still be running).
bool runJob(bool set) {
    g_job = Job{};
    g_job.set = set;
    HANDLE h = CreateThread(nullptr, 64 * 1024, worker, nullptr, 0, nullptr);
    if (!h) return false;
    DWORD w = WaitForSingleObject(h, 5000);
    CloseHandle(h);
    return w == WAIT_OBJECT_0 && g_job.failed >= 0;
}

std::string where(uint64_t a) {
    char s[160];
    if (a >= g_base && a < g_base + kImageSize) {
        sprintf_s(s, "game+0x%llX", static_cast<unsigned long long>(a - g_base));
        return s;
    }
    HMODULE m = nullptr;
    if (a > 0x10000 && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                          reinterpret_cast<LPCWSTR>(a), &m) && m) {
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(m, path, MAX_PATH);
        const wchar_t* base = path;
        for (DWORD i = 0; i < n; i++)
            if (path[i] == L'\\' || path[i] == L'/') base = path + i + 1;
        sprintf_s(s, "%ls+0x%llX", base, static_cast<unsigned long long>(a - reinterpret_cast<uintptr_t>(m)));
        return s;
    }
    sprintf_s(s, "0x%llX", static_cast<unsigned long long>(a));
    return s;
}

void refreshThreads() {
    research::Thread th[64];
    int n = research::listThreadObjects(th, 64);
    if (n < 0) n = 0;
    g_nThreads = 0;
    MemoryBarrier();
    for (int i = 0; i < n; i++) g_threads[i] = th[i].ptr;
    MemoryBarrier();
    g_nThreads = n;
}

void standDown(const char* why) {
    logf("trap: %s: off for this session", why);
    g_armed = 0;
    if (g_state == 1) runJob(false);
    g_state = 2;
}

bool checkTargets() {
    for (int s = 0; s < kSlots; s++) {
        BYTE b[17];
        uintptr_t a = g_base + kTargets[s].rva;
        if (!rd(a - 1, b, sizeof(b))) return false;
        // a function start: padding (int3 / ret / nop) before it, an instruction at it
        bool pad = b[0] == 0xCC || b[0] == 0xC3 || b[0] == 0x90;
        if (!pad || b[1] == 0xCC || b[1] == 0x00) {
            logf("trap: %s at game+0x%llX does not look like a function start (%02X | %02X %02X %02X %02X)", kTargets[s].name,
                 static_cast<unsigned long long>(kTargets[s].rva), b[0], b[1], b[2], b[3], b[4]);
            return false;
        }
        g_addr[s] = a;
    }
    return true;
}

void arm(const char* when) {
    if (!g_trapWanted || g_state == 2 || g_mem != kMemOk || !g_base) return;
    if (g_state == 0) {
        // The script runtime layout it reads (threads, run state) is research mode's: the same code checks.
        for (const auto& sig : research::kSigs) {
            BYTE b[36];
            if (!rd(g_base + sig.rva, b, sig.n) || memcmp(b, sig.bytes, sig.n) != 0) {
                g_state = 2;
                logf("trap: a script runtime code check differs from build 1.0.2.1: off for this session");
                return;
            }
        }
        if (!checkTargets()) {
            g_state = 2;
            logf("trap: the native handlers are not where build 1.0.2.1 has them: off for this session");
            return;
        }
        if (!g_pinned) {
            // The handler must outlive any breakpoint left behind: once armed, the plugin stays loaded
            // until the game exits.
            HMODULE self = nullptr;
            g_pinned = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                          reinterpret_cast<LPCWSTR>(&onException), &self) != 0;
        }
        if (!g_pinned) {
            g_state = 2;
            logf("trap: the plugin could not be kept loaded (pin): off for this session");
            return;
        }
        if (!g_veh) g_veh = AddVectoredExceptionHandler(1, onException);
        if (!g_veh) {
            g_state = 2;
            logf("trap: no exception handler could be added: off for this session");
            return;
        }
    }
    refreshThreads();
    MemoryBarrier();
    g_armed = 1;
    if (!runJob(true)) {
        standDown("the thread worker did not finish in 5 s");
        return;
    }
    bool first = g_state == 0;
    g_state = 1;
    if (first) g_armedAt = GetTickCount64();
    logf("trap: armed (%s): %d thread(s), breakpoints set on %d, already on %d, %d with other debug registers in use (left alone), %d failed; "
         "%d script thread object(s) known; handlers %s, %s, %s, %s",
         when, g_job.threads, g_job.changed, g_job.already, g_job.conflicts, g_job.failed, static_cast<int>(g_nThreads),
         where(g_addr[0]).c_str(), where(g_addr[1]).c_str(), where(g_addr[2]).c_str(), where(g_addr[3]).c_str());
    if (first && g_job.changed == 0) standDown("no thread took the breakpoints");
}

void disarm(const char* why) {
    if (g_state != 1) return;
    g_armed = 0;
    bool ok = runJob(false);
    g_state = ok ? 0 : 2;
    logf("trap: off (%s): breakpoints taken off %d thread(s)%s; %ld hit(s): %s %ld, %s %ld, %s %ld, %s %ld; %ld distinct caller(s)", why,
         g_job.changed, ok ? "" : " (the worker did not finish: off for this session)", static_cast<long>(g_hits), kTargets[0].name,
         static_cast<long>(g_slotHits[0]), kTargets[1].name, static_cast<long>(g_slotHits[1]), kTargets[2].name,
         static_cast<long>(g_slotHits[2]), kTargets[3].name, static_cast<long>(g_slotHits[3]),
         static_cast<long>(std::min<LONG>(static_cast<LONG>(g_ringHead), kRing)));
}

void gameFound() {
    if (!g_trapWanted) return;
    g_rearms = 0;
    arm("pool game found");
}

void gameLeft() { disarm("the pool game ended"); }

FILE* openDump(int idx, const char* name) {
    if (!g_dirTried) {
        g_dirTried = true;
        std::wstring root = pluginDir() + L"..\\nineball-research\\";
        CreateDirectoryW(root.c_str(), nullptr);
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t sub[64];
        swprintf_s(sub, L"trap-%04d%02d%02d-%02d%02d%02d\\", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        g_dir = root + sub;
        if (!CreateDirectoryW(g_dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) g_dir.clear();
    }
    if (g_dir.empty()) return nullptr;
    wchar_t file[96];
    swprintf_s(file, L"caller_%02d_%hs.txt", idx + 1, name);
    FILE* f = nullptr;
    _wfopen_s(&f, (g_dir + file).c_str(), L"w");
    return f;
}

void hexLines(FILE* f, uint64_t at, const BYTE* p, size_t n) {
    for (size_t i = 0; i < n; i += 16) {
        fprintf(f, "  %016llX ", static_cast<unsigned long long>(at + i));
        for (size_t k = i; k < i + 16 && k < n; k++) fprintf(f, " %02X", p[k]);
        fputc('\n', f);
    }
}

void report(int idx, const Hit& h) {
    const char* name = kTargets[h.slot].name;
    std::string chain;
    for (int i = 0; i < h.nChain; i++) {
        if (i) chain += " <- ";
        chain += where(h.chain[i]);
    }
    // What called: the script interpreter (a register holds a run state whose thread runs that program),
    // VISE (a plugin's or a Luau script's native call), or other game code.
    std::string kind;
    research::Thread th[64];
    int nt = research::listThreadObjects(th, 64);
    const research::Thread* t = nullptr;
    for (int i = 0; i < nt; i++)
        if (h.stateReg >= 0 && th[i].ptr == h.thread) t = &th[i];
    char buf[400];
    if (t) {
        long long off = h.code && h.ip >= h.code ? static_cast<long long>(h.ip - h.code) : -1;
        sprintf_s(buf, "SCRIPT: thread id %u name 0x%08X (thread program %s this one), program 0x%llX hash 0x%08X, ip 0x%llX = code+0x%llX, run state in %s",
                  t->id, t->name, t->program == h.program ? "is" : "is NOT", static_cast<unsigned long long>(h.program), h.progHash,
                  static_cast<unsigned long long>(h.ip), off, kGprName[h.stateReg]);
        kind = buf;
    } else {
        std::string c0 = h.nChain ? where(h.chain[0]) : "";
        if (c0.rfind("game+", 0) == 0) kind = "GAME CODE (no script run state in the registers)";
        else kind = "NOT THE GAME (" + c0 + "): a VISE plugin or Luau native call";
    }
    logf("trap: %s caller %d: %s | thread %lu | chain %s (%d unwound)", name, idx + 1, kind.c_str(), h.tid, chain.c_str(), h.unwound);
    FILE* f = openDump(idx, name);
    if (!f) return;
    fprintf(f, "NineBall trap: %s (handler %s), caller %d\n%s\nwindows thread %lu\n\nregisters at the handler's first instruction:\n", name,
            where(h.rip).c_str(), idx + 1, kind.c_str(), h.tid);
    for (int i = 0; i < kGprCount; i++)
        fprintf(f, "  %-3s %016llX  %s\n", kGprName[i], static_cast<unsigned long long>(h.gpr[i]), where(h.gpr[i]).c_str());
    fprintf(f, "\ncaller chain (%d frame(s) from unwind data):\n", h.unwound);
    for (int i = 0; i < h.nChain; i++) fprintf(f, "  %d %016llX %s\n", i, static_cast<unsigned long long>(h.chain[i]), where(h.chain[i]).c_str());
    fprintf(f, "\nstack from rsp:\n");
    for (int i = 0; i < kStackWords; i++) {
        uint64_t v = h.stack[i];
        bool code = v >= g_base && v < g_base + kImageSize;
        fprintf(f, "  +%03X %016llX%s%s\n", i * 8, static_cast<unsigned long long>(v), code ? "  " : "", code ? where(v).c_str() : "");
    }
    if (h.stateReg >= 0) {
        fprintf(f, "\nscript run state (%s = %016llX): thread %016llX frame %016llX ip %016llX program %016llX hash %08X code %016llX\n",
                kGprName[h.stateReg], static_cast<unsigned long long>(h.gpr[h.stateReg]), static_cast<unsigned long long>(h.thread),
                static_cast<unsigned long long>(h.frame), static_cast<unsigned long long>(h.ip), static_cast<unsigned long long>(h.program),
                h.progHash, static_cast<unsigned long long>(h.code));
        if (h.haveWindow) {
            fprintf(f, "bytecode at the hit (ip - 16 .. ip + 48, as read in the handler):\n");
            hexLines(f, h.ip - 16, h.window, sizeof(h.window));
        }
        static BYTE big[0x600];
        if (h.ip > 0x200 && research::readLoose(h.ip - 0x200, big, 0x400)) {
            fprintf(f, "bytecode ip - 0x200 .. ip + 0x200 (read later; code does not change):\n");
            hexLines(f, h.ip - 0x200, big, 0x400);
        }
        if (research::readLoose(h.thread, big, 0x600)) {
            fprintf(f, "script thread object (0x600 bytes, read later):\n");
            hexLines(f, h.thread, big, 0x600);
        }
        if (h.frame && research::readLoose(h.frame, big, 0x38)) {
            fprintf(f, "call frame (0x38 bytes, read later):\n");
            hexLines(f, h.frame, big, 0x38);
        }
    }
    fclose(f);
}

// Each script tick: report new callers; put the breakpoints on threads that started since (twice).
void tick(ULONGLONG now) {
    LONG head = std::min<LONG>(static_cast<LONG>(g_ringHead), kRing);
    while (g_processed < head && g_ring[g_processed].ready) {
        report(g_processed, g_ring[g_processed]);
        g_processed++;
    }
    if (g_state == 1 && ((g_rearms == 0 && now - g_armedAt > 10000) || (g_rearms == 1 && now - g_armedAt > 60000))) {
        g_rearms++;
        arm(g_rearms == 1 ? "again after 10 s, for new threads" : "again after 60 s, for new threads");
    }
}

void shutdown() {
    disarm("the plugin is unloading");
    if (g_state != 2 && g_veh) {
        RemoveVectoredExceptionHandler(g_veh);
        g_veh = nullptr;
    }
}

}  // namespace trap
