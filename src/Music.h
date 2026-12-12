#pragma once
#include <cstdint>

// The two Kodi modules have separate C++ settings and scene types. Only this value snapshot
// and an opaque handle cross the module boundary. Kodi calls the interface on the GUI thread.
struct StarlightAudio
{
  float bass = 0, high = 0, loudness = 0, bassHit = 0, transientHit = 0;
  std::uint32_t bassSerial = 0, transientSerial = 0;
  float intensity = 1;
};
struct StarlightMusic
{
  void* (*create)(const char* data, const char* cache, std::uint32_t seed);
  const char* (*draw)(void* handle, const StarlightAudio* audio, const float* colours, float seconds, bool reset);
  void (*destroy)(void* handle);
};
extern "C" __attribute__((visibility("default"))) const StarlightMusic* StarlightMusicV1();
