// Pool+ 9-ball research mode (PoolPlus.ini: [research] research = 1). Included by nineball.cpp.
//
// Read-only. It writes files under <VISE folder>\nineball-research\ that show what the game's pool
// script is and what it keeps in memory, so that a later version can take the rules over:
//   * the script threads and the script programs that are loaded, and which programs mention the
//     pool natives (those are the pool game's code);
//   * for those programs: the program object, its bytecode and what it points to;
//   * the script heap (the memory script objects live in) when a game is found, and at each event
//     after that the cells that changed since the event before.
// The layouts are from the game's code, build 1.0.2.1 (docs\game-notes.md); nothing is read unless
// the code they were taken from is byte for byte the same.

namespace research {

// ---- layout, game build 1.0.2.1 --------------------------------------------------------------------
constexpr uintptr_t kRvaThreads = 0x09DF7858;      // script thread*[]; u16 count at +8
constexpr uintptr_t kThreadProgram = 0x270, kThreadCtx = 0x2A8, kThreadHandleA = 0x2B0, kThreadHandleB = 0x2B4;
constexpr uintptr_t kThreadName = 0x2B8, kThreadState = 0x344, kThreadId = 0x348;
constexpr size_t kThreadDump = 0x600, kCtxDump = 0x2058;
constexpr uintptr_t kProgHash = 0x10, kProgKind = 0x14, kProgCode = 0xE8;  // program object
constexpr size_t kProgDump = 0x400;
constexpr uintptr_t kRvaHeapA = 0x0ABCE178;        // pointer to the 2 MB script region
constexpr uintptr_t kRvaHeapB = 0x0ABCE1E8;        // pointer to the 16 MB script region
constexpr size_t kHeapASize = 0x200000, kHeapBSize = 0x1000000;
constexpr uintptr_t kRvaStore = 0x09DD7BC8;        // the script store: +0x38 entries, +0x40 entry size, +0x60 in-use bits
constexpr uintptr_t kRvaStoreMap = 0x09DD7C48;     // { u32 key, u32 slot, u32 next }[]
constexpr uintptr_t kRvaStoreBuckets = 0x09DD7C58; // u32[]; u32 count at +8

const Sig kSigs[] = {
    // thread iterator: the thread array and its count
    {0x01CD35B0, 26, {0x8B, 0x0D, 0x6A, 0xFF, 0xEE, 0x05, 0x0F, 0xB7, 0x15, 0xA3, 0x42, 0x12, 0x08, 0x31, 0xC0, 0x39, 0xD1, 0x7D,
                      0x5A, 0x48, 0x8B, 0x15, 0x8E, 0x42, 0x12, 0x08}},
    // thread reset: program at +0x270, name hash at +0x2B8
    {0x01C183BA, 20, {0x48, 0x89, 0x9E, 0x70, 0x02, 0x00, 0x00, 0x48, 0x89, 0x9E, 0x78, 0x02, 0x00, 0x00, 0x89, 0xAE, 0xB8, 0x02, 0x00, 0x00}},
    // start script by name hash: the store's map
    {0x029DE995, 30, {0x4C, 0x8B, 0x05, 0xBC, 0x92, 0x3F, 0x07, 0x48, 0x89, 0xD6, 0x89, 0xC8, 0x31, 0xD2, 0xF7, 0x35, 0xB7, 0x92,
                      0x3F, 0x07, 0x41, 0x8B, 0x14, 0x90, 0x83, 0xFA, 0xFF, 0x74, 0x65, 0x48}},
    // store slot lookup: in-use bits at +0x60
    {0x04DA24AE, 29, {0x48, 0x8B, 0x51, 0x60, 0x41, 0x89, 0xC0, 0x41, 0xC1, 0xE8, 0x03, 0x42, 0x0F, 0xB6, 0x14, 0x02, 0x41, 0x89,
                      0xC0, 0x41, 0x83, 0xE0, 0x07, 0x44, 0x0F, 0xA3, 0xC2, 0x73, 0x10}},
    // the 2 MB script region's base
    {0x03DDF441, 7, {0x48, 0x8B, 0x0D, 0x30, 0xED, 0xDE, 0x06}},
    // interpreter call frame: code base at program +0xE8
    {0x03DE23B1, 9, {0x89, 0xF0, 0x48, 0x03, 0x87, 0xE8, 0x00, 0x00, 0x00}},
    // interpreter dispatch: handler = table[(opcode * 0x3315) & 0xFFFF]
    {0x03DE2601, 6, {0x69, 0xC7, 0x15, 0x33, 0x00, 0x00}},
};

// The pool natives: a program that mentions one of these (by hash, or by the address of its
// handler) is part of the pool game.
struct PoolNative {
    const char* name;
    uint64_t hash;
    uintptr_t rva;
};
const PoolNative kPoolNatives[] = {
    {"START_POOL_TABLE_SIMULATION", 0x55BA386B4D608246ull, 0x03E92560}, {"STOP_SIMULATING_POOL_TABLE", 0x25FB18B92A6F2FE1ull, 0x03E92660},
    {"HIT_POOL_CUE_BALL", 0x18CF65CAE4C1D544ull, 0x03E891B0},           {"PLACE_POOL_BALLS", 0x0C684A9E1350568Eull, 0x03E8E9D0},
    {"SET_POOL_BALL_POSITION", 0x70B8F3167CBC667Eull, 0x03E910C0},      {"SET_POOL_AIMING_ENABLED", 0x29D7CBBB791D763Full, 0x03E91070},
    {"SET_POOL_TABLE_CUE_ACTIVE", 0x1447D878C2BBC92Cull, 0x03E91230},   {"GET_BALL_FIRST_CONTACT_EVENT", 0x06453B8AE7AE3E39ull, 0x03E84D40},
    {"GET_NUMBER_OF_BALL_CUSHION_HITS", 0x8BAC713CC3A0E4B8ull, 0x03E86940},
    {"STAT_POOL_GAME_ENDED", 0xC42F5B30F87E8D0Full, 0x04464590},
};

bool g_on, g_full, g_dumps;   // from the ini: research on; whole heap each time; the big dumps (off: only the probe lines)
std::vector<uint32_t> g_probeCells;  // offsets into the script region whose words are logged around every shot
int g_state;                  // 0 not checked, 1 layout matches, 2 off
std::wstring g_dir;           // ...\nineball-research\game-NNN-...\ (with the last backslash)
int g_game, g_seq;
std::vector<BYTE> g_heap, g_heapPrev;   // heap A then heap B
uintptr_t g_heapA, g_heapB;
bool g_havePrev;
FILE* g_index;
ULONGLONG g_lastSnap;
std::vector<std::pair<uint32_t, uintptr_t>> g_progsBefore;  // loaded while no pool game ran

bool ready() {
    if (!g_on || g_state == 2) return false;
    if (g_state == 1) return true;
    for (int i = 0; i < static_cast<int>(sizeof(kSigs) / sizeof(kSigs[0])); i++) {
        BYTE b[36];
        if (!rd(g_base + kSigs[i].rva, b, kSigs[i].n) || memcmp(b, kSigs[i].bytes, kSigs[i].n) != 0) {
            g_state = 2;
            logf("research: code check %d differs from build 1.0.2.1: research mode is off", i);
            return false;
        }
    }
    g_state = 1;
    logf("research: on, all %d code checks match; files go to %lsnineball-research\\", static_cast<int>(sizeof(kSigs) / sizeof(kSigs[0])),
         (pluginDir() + L"..\\").c_str());
    return true;
}

void note(const char* fmt, ...) {
    if (!g_index) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_index, fmt, ap);
    va_end(ap);
    fputc('\n', g_index);
    fflush(g_index);
}

FILE* openOut(const char* name, const wchar_t* mode) {
    wchar_t w[160];
    swprintf_s(w, L"%hs", name);
    FILE* f = nullptr;
    _wfopen_s(&f, (g_dir + w).c_str(), mode);
    return f;
}

bool writeFile(const char* name, const void* data, size_t n) {
    FILE* f = openOut(name, L"wb");
    if (!f) return false;
    size_t done = fwrite(data, 1, n, f);
    fclose(f);
    return done == n;
}

// Reads as much of [addr, addr+n) as is readable, page by page; the rest stays zero.
size_t readLoose(uintptr_t addr, BYTE* out, size_t n) {
    memset(out, 0, n);
    size_t got = 0;
    for (size_t off = 0; off < n;) {
        size_t chunk = std::min<size_t>(0x10000 - ((addr + off) & 0xFFFF), n - off);
        if (rd(addr + off, out + off, chunk)) got += chunk;
        else
            for (size_t p = 0; p < chunk;) {  // a hole in the chunk: page by page
                size_t part = std::min<size_t>(0x1000 - ((addr + off + p) & 0xFFF), chunk - p);
                if (rd(addr + off + p, out + off + p, part)) got += part;
                p += part;
            }
        off += chunk;
    }
    return got;
}

// How many bytes from addr on are committed, readable, private memory (0: not such a pointer).
size_t readableFrom(uintptr_t addr, size_t cap) {
    if (addr < 0x10000 || (addr & 7)) return 0;
    if (addr >= g_base && addr < g_base + kImageSize) return 0;  // the game image itself: not data of a script
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) != sizeof(mbi)) return 0;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || mbi.Type == MEM_IMAGE) return 0;
    size_t left = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize - addr;
    return std::min(left, cap);
}

struct Thread {
    uintptr_t ptr = 0, program = 0, ctx = 0;
    uint32_t id = 0, name = 0, handleA = 0, handleB = 0;
    BYTE state = 0;
};

int listThreadObjects(Thread* out, int room) {
    uintptr_t arr = 0;
    WORD count = 0;
    if (!rd(g_base + kRvaThreads, &arr, 8) || !rd(g_base + kRvaThreads + 8, &count, 2) || !arr || count > 512) return -1;
    int n = 0;
    for (int i = 0; i < count && n < room; i++) {
        Thread t;
        if (!rd(arr + i * 8ull, &t.ptr, 8) || !t.ptr) continue;
        if (!rd(t.ptr + kThreadId, &t.id, 4) || t.id == 0) continue;
        rd(t.ptr + kThreadName, &t.name, 4);
        rd(t.ptr + kThreadState, &t.state, 1);
        rd(t.ptr + kThreadProgram, &t.program, 8);
        rd(t.ptr + kThreadCtx, &t.ctx, 8);
        rd(t.ptr + kThreadHandleA, &t.handleA, 4);
        rd(t.ptr + kThreadHandleB, &t.handleB, 4);
        out[n++] = t;
    }
    return n;
}

// The programs in the game's script store, as (key, object). -1: the store could not be read.
int listStore(std::vector<std::pair<uint32_t, uintptr_t>>& out) {
    out.clear();
    uintptr_t map = 0, buckets = 0, entries = 0, bits = 0;
    uint32_t nBuckets = 0, entrySize = 0;
    if (!rd(g_base + kRvaStoreMap, &map, 8) || !rd(g_base + kRvaStoreBuckets, &buckets, 8) ||
        !rd(g_base + kRvaStoreBuckets + 8, &nBuckets, 4) || !rd(g_base + kRvaStore + 0x38, &entries, 8) ||
        !rd(g_base + kRvaStore + 0x40, &entrySize, 4) || !rd(g_base + kRvaStore + 0x60, &bits, 8))
        return -1;
    if (!map || !buckets || !entries || !bits || nBuckets == 0 || nBuckets > (1u << 20) || entrySize < 8 || entrySize > 0x400) return -1;
    std::vector<uint32_t> heads(nBuckets);
    if (!rd(buckets, heads.data(), nBuckets * 4ull)) return -1;
    for (uint32_t b = 0; b < nBuckets && out.size() < 20000; b++) {
        uint32_t at = heads[b];
        for (int guard = 0; at != 0xFFFFFFFFu && guard < 64; guard++) {
            uint32_t e[3];
            if (at > (1u << 22) || !rd(map + at * 12ull, e, 12)) break;
            uint32_t slot = e[1] & 0x3FFFFF;
            BYTE bit = 0;
            uintptr_t obj = 0;
            if (e[1] != 0xFFFFFFFFu && slot != 0x3FFFFF && rd(bits + (slot >> 3), &bit, 1) && (bit >> (slot & 7) & 1) &&
                rd(entries + static_cast<uint64_t>(slot) * entrySize, &obj, 8) && obj)
                out.emplace_back(e[0], obj);
            at = e[2];
        }
    }
    return static_cast<int>(out.size());
}

// Searches a buffer for the pool natives. Returns a bit per native found.
uint32_t findPoolNatives(const BYTE* p, size_t n) {
    uint32_t found = 0;
    const int count = static_cast<int>(sizeof(kPoolNatives) / sizeof(kPoolNatives[0]));
    for (size_t i = 0; i + 8 <= n; i += 4) {
        uint64_t v;
        memcpy(&v, p + i, 8);
        if (v == 0) continue;
        for (int k = 0; k < count; k++)
            if (v == kPoolNatives[k].hash || v == g_base + kPoolNatives[k].rva) found |= 1u << k;
    }
    return found;
}

std::string nativeNames(uint32_t bits) {
    std::string s;
    for (int k = 0; k < static_cast<int>(sizeof(kPoolNatives) / sizeof(kPoolNatives[0])); k++)
        if (bits >> k & 1) {
            if (!s.empty()) s += ",";
            s += kPoolNatives[k].name;
        }
    return s;
}

// One program object: what it is, what it points to, whether the pool natives are in it. Programs
// that have them are written out whole.
constexpr size_t kChaseCap = 0x40000, kCodeCap = 0x400000;
uint32_t examineProgram(uintptr_t obj, uint32_t key, const char* from, std::vector<BYTE>& scratch, bool dumpAlways) {
    BYTE head[kProgDump];
    if (readLoose(obj, head, sizeof(head)) < 0x100) {
        note("program key=0x%08X obj=0x%llX from=%s unreadable", key, static_cast<unsigned long long>(obj), from);
        return 0;
    }
    uint32_t hash, kind;
    uintptr_t code;
    memcpy(&hash, head + kProgHash, 4);
    memcpy(&kind, head + kProgKind, 4);
    memcpy(&code, head + kProgCode, 8);
    struct Ref {
        size_t off;
        uintptr_t ptr;
        size_t size;
        uint32_t found;
    };
    std::vector<Ref> refs;
    uint32_t all = findPoolNatives(head, sizeof(head));
    for (size_t off = 0; off + 8 <= sizeof(head); off += 8) {
        uintptr_t p;
        memcpy(&p, head + off, 8);
        size_t size = readableFrom(p, off == kProgCode ? kCodeCap : kChaseCap);
        if (size < 16) continue;
        bool dup = false;
        for (const Ref& r : refs) dup = dup || r.ptr == p;
        if (dup) continue;
        scratch.resize(size);
        readLoose(p, scratch.data(), size);
        uint32_t f = findPoolNatives(scratch.data(), size);
        all |= f;
        refs.push_back(Ref{off, p, size, f});
    }
    note("program key=0x%08X hash=0x%08X kind=%u obj=0x%llX code=0x%llX from=%s refs=%d pool_natives=[%s]", key, hash, kind,
         static_cast<unsigned long long>(obj), static_cast<unsigned long long>(code), from, static_cast<int>(refs.size()),
         nativeNames(all).c_str());
    if (!all && !dumpAlways) return 0;
    char name[96];
    sprintf_s(name, "prog_%08X_obj.bin", hash);
    writeFile(name, head, sizeof(head));
    note("  file %s addr=0x%llX size=0x%zX (the program object)", name, static_cast<unsigned long long>(obj), sizeof(head));
    for (const Ref& r : refs) {
        if (!all && r.off != kProgCode) continue;  // not a pool program: its object and code are enough
        scratch.resize(r.size);
        readLoose(r.ptr, scratch.data(), r.size);
        if (r.off == kProgCode) sprintf_s(name, "prog_%08X_code.bin", hash);
        else sprintf_s(name, "prog_%08X_at%03zX.bin", hash, r.off);
        writeFile(name, scratch.data(), r.size);
        note("  file %s addr=0x%llX size=0x%zX from_offset=0x%zX pool_natives=[%s]%s", name, static_cast<unsigned long long>(r.ptr), r.size,
             r.off, nativeNames(r.found).c_str(), r.off == kProgCode ? " (bytecode: tools\\nbresearch.py disasm)" : "");
    }
    return all;
}

void dumpThreads(const char* event) {
    Thread th[64];
    int n = listThreadObjects(th, 64);
    note("threads at %s: %d", event, n);
    static BYTE buf[kCtxDump];
    for (int i = 0; i < n; i++) {
        uint32_t phash = 0, pkind = 0;
        rd(th[i].program + kProgHash, &phash, 4);
        rd(th[i].program + kProgKind, &pkind, 4);
        note("thread id=%u name=0x%08X state=%u obj=0x%llX program=0x%llX program_hash=0x%08X kind=%u ctx=0x%llX handles=0x%08X,0x%08X", th[i].id,
             th[i].name, th[i].state, static_cast<unsigned long long>(th[i].ptr), static_cast<unsigned long long>(th[i].program), phash, pkind,
             static_cast<unsigned long long>(th[i].ctx), th[i].handleA, th[i].handleB);
        char name[96];
        readLoose(th[i].ptr, buf, kThreadDump);
        sprintf_s(name, "thread_%u_%08X_%s.bin", th[i].id, th[i].name, event);
        writeFile(name, buf, kThreadDump);
        if (th[i].ctx && readLoose(th[i].ctx, buf, kCtxDump)) {
            sprintf_s(name, "thread_%u_%08X_%s_ctx.bin", th[i].id, th[i].name, event);
            writeFile(name, buf, kCtxDump);
        }
    }
}

bool readHeap() {
    if (!rd(g_base + kRvaHeapA, &g_heapA, 8) || !rd(g_base + kRvaHeapB, &g_heapB, 8)) return false;
    g_heap.resize(kHeapASize + kHeapBSize);
    size_t a = g_heapA ? readLoose(g_heapA, g_heap.data(), kHeapASize) : 0;
    size_t b = g_heapB ? readLoose(g_heapB, g_heap.data() + kHeapASize, kHeapBSize) : 0;
    note("heap A=0x%llX readable=0x%zX of 0x%zX; B=0x%llX readable=0x%zX of 0x%zX", static_cast<unsigned long long>(g_heapA), a, kHeapASize,
         static_cast<unsigned long long>(g_heapB), b, kHeapBSize);
    return a + b > 0;
}

// While no pool game runs: remember which programs are loaded, to tell the new ones later.
void idle() {
    if (!ready()) return;
    std::vector<std::pair<uint32_t, uintptr_t>> now;
    if (listStore(now) >= 0) g_progsBefore.swap(now);
}

// Targeted logging (research = 1, dumps = 0): the words at a few offsets of the script region,
// written to vise.log as one line. Candidates for the pool script's own state (turn, ball in hand);
// nothing is written to the game.
void probe(const char* event, const char* facts) {
    if (!g_on || g_dumps || g_probeCells.empty() || !ready()) return;
    uintptr_t region = 0;
    if (!rd(g_base + kRvaHeapB, &region, sizeof(region)) || !region) {
        logf("probe %s: the script region pointer is not readable", event);
        return;
    }
    char line[640];
    int n = sprintf_s(line, "probe %s: region 0x%llX |", event, static_cast<unsigned long long>(region));
    for (uint32_t off : g_probeCells) {
        uint32_t w = 0;
        if (n < static_cast<int>(sizeof(line)) - 60) {
            if (readableFrom(region + off, 4) >= 4 && rd(region + off, &w, 4)) {
                float f;
                memcpy(&f, &w, 4);
                n += sprintf_s(line + n, sizeof(line) - n, " +0x%X=%d(%g)", off, static_cast<int>(w), std::isfinite(f) && std::fabs(f) < 1e6f ? f : 0.0f);
            } else {
                n += sprintf_s(line + n, sizeof(line) - n, " +0x%X=unreadable", off);
            }
        }
    }
    logf("%s | %s", line, facts);
}

void close() {
    if (g_index) fclose(g_index);
    g_index = nullptr;
    g_havePrev = false;
    g_heap = std::vector<BYTE>();
    g_heapPrev = std::vector<BYTE>();
}

// A snapshot of the script heap: the first of a game is written whole, later ones as the cells
// (4 bytes each) that changed since the one before.
void snapshot(const char* event, const char* facts) {
    if (!g_index) return;
    ULONGLONG t0 = GetTickCount64();
    g_seq++;
    note("snapshot %03d %s | %s", g_seq, event, facts);
    g_heapPrev.swap(g_heap);
    if (!readHeap()) {
        note("  the script heap could not be read");
        return;
    }
    char name[96];
    if (!g_havePrev || g_full) {
        sprintf_s(name, "%03d_%s_heap.bin", g_seq, event);
        writeFile(name, g_heap.data(), g_heap.size());
        note("  file %s size=0x%zX: heap A (0x%zX bytes) then heap B", name, g_heap.size(), kHeapASize);
    }
    if (g_havePrev && g_heapPrev.size() == g_heap.size()) {
        sprintf_s(name, "%03d_%s_diff.txt", g_seq, event);
        FILE* f = openOut(name, L"w");
        size_t changed = 0;
        const size_t limit = 150000;
        if (f) {
            fprintf(f, "# snapshot %03d %s | %s\n# region+offset: old -> new (as int) | old -> new (as float)\n", g_seq, event, facts);
            const BYTE* a = g_heapPrev.data();
            const BYTE* b = g_heap.data();
            for (size_t i = 0; i + 4 <= g_heap.size(); i += 4) {
                if (memcmp(a + i, b + i, 4) == 0) continue;
                if (++changed > limit) continue;
                int32_t oi, ni;
                float of, nf;
                memcpy(&oi, a + i, 4);
                memcpy(&ni, b + i, 4);
                memcpy(&of, a + i, 4);
                memcpy(&nf, b + i, 4);
                bool inA = i < kHeapASize;
                fprintf(f, "%c+0x%06zX: %d -> %d | %g -> %g\n", inA ? 'A' : 'B', inA ? i : i - kHeapASize, oi, ni, of, nf);
            }
            fprintf(f, "# %zu cells changed%s\n", changed, changed > limit ? " (only the first 150000 are listed)" : "");
            fclose(f);
        }
        note("  file %s: %zu cells changed", name, changed);
    }
    g_havePrev = true;
    g_lastSnap = GetTickCount64();
    logf("research: snapshot %03d %s (%llu ms)", g_seq, event, static_cast<unsigned long long>(g_lastSnap - t0));
}

// A pool game was found: a folder for it, the threads, the programs, the first heap snapshot.
void gameFound(int simId, uintptr_t simPtr, const char* facts) {
    if (!ready()) return;
    if (!g_dumps) {
        logf("research: game found (sim %d); probe lines only (dumps = 0), %d cell(s)", simId, static_cast<int>(g_probeCells.size()));
        probe("found", facts);
        return;
    }
    close();
    ULONGLONG t0 = GetTickCount64();
    std::wstring root = pluginDir() + L"..\\nineball-research\\";
    CreateDirectoryW(root.c_str(), nullptr);
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t sub[64];
    swprintf_s(sub, L"game-%04d%02d%02d-%02d%02d%02d\\", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    g_dir = root + sub;
    if (!CreateDirectoryW(g_dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        logf("research: could not make the folder %ls", g_dir.c_str());
        return;
    }
    g_index = openOut("index.txt", L"w");
    if (!g_index) {
        logf("research: could not write index.txt in %ls", g_dir.c_str());
        return;
    }
    g_game++;
    g_seq = 0;
    note("NineBall research, game build 1.0.2.1, image base 0x%llX", static_cast<unsigned long long>(g_base));
    note("pool sim id=%d obj=0x%llX | %s", simId, static_cast<unsigned long long>(simPtr), facts);
    for (const PoolNative& p : kPoolNatives)
        note("native %s hash=0x%016llX handler=0x%llX", p.name, static_cast<unsigned long long>(p.hash),
             static_cast<unsigned long long>(g_base + p.rva));
    dumpThreads("found");

    std::vector<BYTE> scratch;
    std::vector<uintptr_t> seen;
    int withPool = 0;
    Thread th[64];
    int nt = listThreadObjects(th, 64);
    for (int i = 0; i < nt; i++) {
        if (!th[i].program || std::find(seen.begin(), seen.end(), th[i].program) != seen.end()) continue;
        seen.push_back(th[i].program);
        char from[32];
        sprintf_s(from, "thread %u", th[i].id);
        withPool += examineProgram(th[i].program, th[i].name, from, scratch, true) != 0;
    }
    std::vector<std::pair<uint32_t, uintptr_t>> store;
    int ns = listStore(store);
    note("store: %d programs loaded, %d were loaded before the pool game", ns, static_cast<int>(g_progsBefore.size()));
    int fresh = 0;
    // The programs that came with the pool game first.
    std::stable_partition(store.begin(), store.end(), [](const std::pair<uint32_t, uintptr_t>& e) {
        return std::find(g_progsBefore.begin(), g_progsBefore.end(), e) == g_progsBefore.end();
    });
    for (const auto& e : store) {
        if (std::find(seen.begin(), seen.end(), e.second) != seen.end()) continue;
        seen.push_back(e.second);
        bool isNew = std::find(g_progsBefore.begin(), g_progsBefore.end(), e) == g_progsBefore.end();
        fresh += isNew;
        uint32_t f = examineProgram(e.second, e.first, isNew ? "store (new with the pool game)" : "store", scratch, isNew && fresh <= 12);
        withPool += f != 0;
        if (GetTickCount64() - t0 > 6000) {
            note("store: stopped after 6 s, %d of %d looked at", static_cast<int>(seen.size()), ns);
            break;
        }
    }
    note("programs that mention pool natives: %d", withPool);
    logf("research: game %d: %d thread(s), %d program(s) in the store (%d new), %d mention pool natives; %llu ms; folder %ls", g_game, nt, ns,
         fresh, withPool, static_cast<unsigned long long>(GetTickCount64() - t0), g_dir.c_str());
    snapshot("found", facts);
}

void event(const char* name, const char* facts) {
    if (!g_dumps) {
        if (ready()) probe(name, facts);
        return;
    }
    if (!g_index) return;
    // Not more often than every 300 ms, and not more than 400 in a game.
    if (g_seq >= 400 || GetTickCount64() - g_lastSnap < 300) {
        note("event %s skipped (too soon or too many) | %s", name, facts);
        return;
    }
    snapshot(name, facts);
}

void gameEnded(const char* facts) {
    if (!g_dumps) {
        if (ready()) probe("end", facts);
        return;
    }
    if (!g_index) return;
    snapshot("end", facts);
    dumpThreads("end");
    close();
}

}  // namespace research
