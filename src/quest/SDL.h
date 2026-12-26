// SPDX-License-Identifier: GPL-3.0-or-later
// On the Quest there is no SDL: the few things our code takes from it, done with Android's own means (quest.cpp).
#pragma once
#include <cstdint>
#include <cstdio>
using Uint8 = std::uint8_t; using Uint16 = std::uint16_t; using Uint32 = std::uint32_t; using Uint64 = std::uint64_t;
Uint32 SDL_GetTicks(); void SDL_Delay(Uint32 ms);
struct SDL_Window;
using SDL_AudioDeviceID = Uint32;
struct SDL_AudioSpec { int freq; Uint16 format; Uint8 channels; Uint16 samples; void (*callback)(void *, Uint8 *, int); void *userdata; };
enum { AUDIO_S16SYS = 0x8010, SDL_INIT_AUDIO = 0x10 };
inline int SDL_InitSubSystem(Uint32) { return 0; }
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *, int, const SDL_AudioSpec *want, SDL_AudioSpec *got, int);
void SDL_PauseAudioDevice(SDL_AudioDeviceID, int pause); void SDL_CloseAudioDevice(SDL_AudioDeviceID);
inline const char *SDL_GetError() { return "AAudio"; }
#define SDL_Log(...) (std::fprintf(stderr, __VA_ARGS__), std::fputc('\n', stderr))
