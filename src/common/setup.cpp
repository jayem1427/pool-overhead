// Pool+: the plugin's files (see setup.hpp).

#include "setup.hpp"

#include <psapi.h>

#include <cstdio>
#include <cwctype>
#include <string>
#include <vector>

namespace poolplus::setup {
namespace {

constexpr int kDefaultIniResource = 101;  // src\PoolPlus.rc

bool fileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// The zero-separated, double-zero-terminated lists the profile functions return.
std::vector<std::wstring> splitList(const wchar_t* buf, DWORD n) {
    std::vector<std::wstring> out;
    for (DWORD i = 0; i < n && buf[i];) {
        std::wstring item = buf + i;
        i += static_cast<DWORD>(item.size()) + 1;
        out.push_back(item);
    }
    return out;
}

std::vector<std::wstring> sectionsOf(const std::wstring& ini) {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetPrivateProfileSectionNamesW(buf.data(), static_cast<DWORD>(buf.size()), ini.c_str());
    return splitList(buf.data(), n);
}

std::vector<std::wstring> keysOf(const std::wstring& ini, const std::wstring& section) {
    std::vector<wchar_t> buf(32768);
    DWORD n = GetPrivateProfileStringW(section.c_str(), nullptr, L"", buf.data(), static_cast<DWORD>(buf.size()), ini.c_str());
    return splitList(buf.data(), n);
}

std::wstring valueOf(const std::wstring& ini, const std::wstring& section, const std::wstring& key) {
    wchar_t buf[1024];
    GetPrivateProfileStringW(section.c_str(), key.c_str(), L"", buf, 1024, ini.c_str());
    return buf;
}

// The defaults built into the plugin (src\PoolPlus.ini), as a new file. False if it could not be made.
bool writeDefaults(HMODULE self, const std::wstring& path) {
    HRSRC res = FindResourceW(self, MAKEINTRESOURCEW(kDefaultIniResource), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!res) return false;
    HGLOBAL h = LoadResource(self, res);
    DWORD size = SizeofResource(self, res);
    const void* data = h ? LockResource(h) : nullptr;
    if (!data || size == 0) return false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    BOOL ok = WriteFile(f, data, size, &put, nullptr) && put == size;
    CloseHandle(f);
    if (!ok) DeleteFileW(path.c_str());
    return ok != FALSE;
}

// Every value of an old ini (its [camera] section only, or every section but [camera]) into PoolPlus.ini,
// one log line per section. The number of values that could not be written.
int carryOver(const std::wstring& from, const wchar_t* fromName, const std::wstring& to, bool cameraOnly, LogFn log) {
    int failed = 0;
    for (const std::wstring& sec : sectionsOf(from)) {
        bool camera = _wcsicmp(sec.c_str(), L"camera") == 0;
        if (camera != cameraOnly) continue;
        std::string line = "Pool+: settings: from " + narrow(fromName) + " [" + narrow(sec) + "]:";
        int n = 0;
        std::vector<std::wstring> have = keysOf(to, sec);
        for (const std::wstring& key : keysOf(from, sec)) {
            std::wstring v = valueOf(from, sec, key);
            // the same as the default already there: left as written (WritePrivateProfileString drops the space after '=')
            bool there = false;
            for (const std::wstring& k : have) there = there || _wcsicmp(k.c_str(), key.c_str()) == 0;
            bool same = there && valueOf(to, sec, key) == v;
            if (!same && !WritePrivateProfileStringW(sec.c_str(), key.c_str(), v.c_str(), to.c_str())) {
                failed++;
                line += " (" + narrow(key) + " NOT written)";
                continue;
            }
            line += (n++ ? ", " : " ") + narrow(key) + " = " + narrow(v);
        }
        if (n == 0) line += " nothing";
        log(line.c_str());
    }
    return failed;
}

}  // namespace

std::wstring pluginDir(HMODULE self) {
    wchar_t p[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, p, MAX_PATH);
    std::wstring s(p, n);
    size_t slash = s.find_last_of(L"\\/");
    s.resize(slash == std::wstring::npos ? 0 : slash + 1);
    return s;
}

IniPaths prepareIni(HMODULE self, LogFn log) {
    std::wstring dir = pluginDir(self);
    std::wstring ini = dir + L"PoolPlus.ini", nb = dir + L"NineBall.ini", po = dir + L"PoolOverhead.ini";
    IniPaths paths{ini, ini};
    if (fileExists(ini)) return paths;
    bool haveNb = fileExists(nb), havePo = fileExists(po);
    if (!haveNb && !havePo) return paths;  // nothing to carry over: the built-in defaults
    if (!writeDefaults(self, ini)) {
        char msg[200];
        sprintf_s(msg, "Pool+: settings: PoolPlus.ini could not be made (%lu): this session reads %s%s%s", GetLastError(),
                  havePo ? "PoolOverhead.ini for the camera" : "", havePo && haveNb ? " and " : "", haveNb ? "NineBall.ini for 9-ball" : "");
        log(msg);
        if (havePo) paths.camera = po;
        if (haveNb) paths.nineball = nb;
        return paths;
    }
    log("Pool+: settings: no PoolPlus.ini yet: made from the defaults, with the values of the old settings files below "
        "(they stay where they are; delete them when you like)");
    int failed = 0;
    if (havePo) failed += carryOver(po, L"PoolOverhead.ini", ini, true, log);
    if (haveNb) failed += carryOver(nb, L"NineBall.ini", ini, false, log);
    if (failed) {
        char msg[120];
        sprintf_s(msg, "Pool+: settings: %d value(s) could not be written to PoolPlus.ini: those keep their defaults", failed);
        log(msg);
    }
    return paths;
}

OtherCopies findOtherCopies(HMODULE self) {
    OtherCopies found;
    std::vector<HMODULE> mods(1024);
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods.data(), static_cast<DWORD>(mods.size() * sizeof(HMODULE)), &need)) return found;
    size_t count = need / sizeof(HMODULE);
    if (count > mods.size()) count = mods.size();
    for (size_t i = 0; i < count; i++) {
        if (mods[i] == self) continue;
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(mods[i], path, MAX_PATH);
        if (n == 0) continue;
        std::wstring file(path, n);
        size_t slash = file.find_last_of(L"\\/");
        if (slash != std::wstring::npos) file.erase(0, slash + 1);
        // Ignition's NNN-<name>.asi
        std::wstring name = file;
        size_t digits = 0;
        while (digits < name.size() && iswdigit(name[digits])) digits++;
        if (digits > 0 && digits < name.size() && name[digits] == L'-') name.erase(0, digits + 1);
        if (_wcsicmp(name.c_str(), L"NineBall.asi") == 0 && found.nineball.empty()) found.nineball = file;
        if (_wcsicmp(name.c_str(), L"PoolOverhead.asi") == 0 && found.camera.empty()) found.camera = file;
    }
    return found;
}

}  // namespace poolplus::setup
