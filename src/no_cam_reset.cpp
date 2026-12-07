#include "resolver.hpp"
#include "settings.hpp"
#include <android/log.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <jni.h>
#include <link.h>
#include <pl/memory/Hook.hpp>

namespace {
constexpr unsigned char entryBytes[] = {
    0xff, 0x03, 0x02, 0xd1, 0xe9, 0x23, 0x02, 0x6d, 0xfd, 0x7b,
    0x03, 0xa9, 0xf9, 0x23, 0x00, 0xf9, 0xf8, 0x5f, 0x05, 0xa9,
    0xf6, 0x57, 0x06, 0xa9, 0xf4, 0x4f, 0x07, 0xa9, 0xfd, 0xc3,
    0x00, 0x91, 0x59, 0xd0, 0x3b, 0xd5, 0xf8, 0x03, 0x01, 0x2a};
struct Rotation {
  float pitch, yaw;
};
struct Position {
  float x, y, z;
};
using Handler = void (*)(void *, uint8_t, const Position &, const Rotation &,
                         float, int, int);
void *original;
void *target;
uintptr_t localVtable;

void handle(void *player, uint8_t mode, const Position &pos,
            const Rotation &rot, float headYaw, int cause, int source) {
  auto next = reinterpret_cast<Handler>(original);
  if (mode == 2 && cause == 1 && source == 4194391 &&
      *static_cast<uintptr_t *>(player) == localVtable) {
    const Rotation *component;
    memcpy(&component, static_cast<char *>(player) + 0x238, sizeof component);
    if (component) {
      Rotation look = *component;
      if (std::isfinite(look.pitch) && std::isfinite(look.yaw)) {
        __android_log_print(
            ANDROID_LOG_DEBUG, "NoCamReset",
            "Pearl teleport: packet %.2f/%.2f, retained %.2f/%.2f", rot.pitch,
            rot.yaw, look.pitch, look.yaw);
        next(player, mode, pos, look, headYaw, cause, source);
        return;
      }
    }
  }
  next(player, mode, pos, rot, headYaw, cause, source);
}
bool installed, enabled;
} // namespace

#define ENTRY extern "C" __attribute__((visibility("default")))
ENTRY bool PLMod_Load(JavaVM *, const PLModInfo *info) {
  return levifix::readEnabled(info, enabled);
}
ENTRY bool PLMod_Enable() {
  if (!enabled || installed)
    return true;
  target = nullptr;
  auto base = levifix::resolve(entryBytes, 0x10200d28);
  if (base) {
    // The local-player vtable uses a different teleportTo override from
    // ServerPlayer.
    uintptr_t teleportMethod;
    memcpy(&teleportMethod,
           reinterpret_cast<void *>(base + 0x139f6ea0 + 22 * sizeof(void *)),
           sizeof teleportMethod);
    constexpr unsigned char rotationAccessor[] = {0x0,  0x1c, 0x41, 0xf9,
                                                  0xc0, 0x3,  0x5f, 0xd6};
    if (teleportMethod != base + 0xaf60d00 ||
        memcmp(reinterpret_cast<void *>(base + 0xfd869b0), rotationAccessor,
               sizeof rotationAccessor)) {
      __android_log_print(ANDROID_LOG_ERROR, "NoCamReset",
                          "LocalPlayer vtable or rotation accessor differs");
      return false;
    }
    target = reinterpret_cast<void *>(base + 0x10200d28);
    localVtable = base + 0x139f6ea0;
  }
  installed =
      target && pl::memory::hook(target, reinterpret_cast<void *>(handle),
                                 &original) == 0;
  __android_log_print(
      installed ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "NoCamReset",
      installed
          ? "Enabled for 1.26.60.4 arm64"
          : "Disabled: module, Build ID, unique handler or hook unavailable");
  return installed;
}
ENTRY bool PLMod_Disable() {
  if (installed &&
      !pl::memory::unhook(target, reinterpret_cast<void *>(handle)))
    return false;
  installed = false;
  return true;
}
ENTRY bool PLMod_Unload() { return PLMod_Disable(); }
