// Pool+ camera: the overhead view at a pool table (PoolOverhead until Pool+ 3.0). src\PoolPlus.cpp
// calls these; everything else in src\camera\camera.cpp is the feature's own.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

#include <vise.hpp>

namespace poolplus::camera {

// Reads [camera] from ini and binds to the host. Before the first tick.
void attach(const vise::Host& host, HMODULE module, const std::wstring& ini);
// Each script tick.
void VISE_CALL tick(void* user, double dt);
// The extra keyboard key ([camera] key), 0 = none.
int key();
// Switch the feature off from a tick (natives allowed): the game's camera back, then detach().
void stop();
// From the plugin's shutdown (no natives): close the pad, forget the host.
void detach();

}  // namespace poolplus::camera
