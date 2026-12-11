// Pool+: the plugin's files. Where the settings come from (PoolPlus.ini, made from NineBall.ini and
// PoolOverhead.ini on the first load after an upgrade) and whether an old copy of a feature is loaded
// as a plugin of its own.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

namespace poolplus::setup {

using LogFn = void (*)(const char* line);

// The folder the plugin is in (VISE's plugins\), with the last backslash.
std::wstring pluginDir(HMODULE self);

// The ini each feature reads. Normally PoolPlus.ini for both.
struct IniPaths {
    std::wstring camera, nineball;
};

// If PoolPlus.ini is missing but NineBall.ini or PoolOverhead.ini is beside the plugin: PoolPlus.ini is
// written from the defaults built into the plugin (src\PoolPlus.ini), then every value of the old files
// on top; each value carried over is logged. The old files are left where they are. If PoolPlus.ini
// cannot be written, each feature reads its old file instead.
IniPaths prepareIni(HMODULE self, LogFn log);

// The file names of loaded modules that are an old copy of a feature as a plugin of its own:
// NineBall.asi, PoolOverhead.asi (also as Ignition's NNN-<name>.asi). Empty: none.
struct OtherCopies {
    std::wstring camera, nineball;
};
OtherCopies findOtherCopies(HMODULE self);

}  // namespace poolplus::setup
