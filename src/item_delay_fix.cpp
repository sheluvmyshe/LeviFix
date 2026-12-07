#include "resolver.hpp"
#include "settings.hpp"
#include <android/log.h>
#include <pl/memory/Patch.hpp>

namespace {
// First change the copy condition, then mark the slot transition. This order
// keeps the original 0/1/2 policy meaningful during install and teardown.
constexpr unsigned char copyAnchor[] = {
    0x60, 0x8a, 0x01, 0xbd, 0xe8, 0x87, 0x9f, 0x1a, 0x3f, 0x05,
    0x00, 0x71, 0x40, 0x00, 0x00, 0x54, 0x68, 0x01, 0x00, 0x34,
    0x60, 0xe2, 0x00, 0x91, 0xe1, 0x03, 0x15, 0xaa};
constexpr unsigned char policyAnchor[] = {
    0x69, 0x6a, 0x41, 0x39, 0x08, 0x01, 0x09, 0x2a, 0xc8, 0x00, 0x00, 0x34,
    0xf6, 0x03, 0x00, 0x2a, 0x60, 0xe2, 0x00, 0x91, 0xe1, 0x03, 0x15, 0xaa};
constexpr uint8_t copyWhenFlagged[] = {0x49, 0x00, 0x00,
                                       0x37}; // tbnz w9,#0,copy_stack
constexpr uint8_t markChangedSlot[] = {0x16, 0x00, 0x17,
                                       0x2a}; // orr w22,w0,w23
constexpr char copyName[] = "levifix.item.copy";
constexpr char policyName[] = "levifix.item.policy";
bool copyInstalled, policyInstalled, enabled;
bool disable() {
  if (policyInstalled && !pl::memory::revertPatch(policyName))
    return false;
  policyInstalled = false;
  if (copyInstalled && !pl::memory::revertPatch(copyName))
    return false;
  copyInstalled = false;
  return true;
}
} // namespace
#define ENTRY extern "C" __attribute__((visibility("default")))
ENTRY bool PLMod_Load(JavaVM *, const PLModInfo *info) {
  return levifix::readEnabled(info, enabled);
}
ENTRY bool PLMod_Enable() {
  if (!enabled || policyInstalled)
    return true;
  if (copyInstalled && !disable())
    return false;
  auto copy = levifix::resolve(copyAnchor, 0xb2ed370);
  auto policy = levifix::resolve(policyAnchor, 0xb2ed218);
  if (!copy || copy != policy) {
    __android_log_print(ANDROID_LOG_ERROR, "ItemDelayFix",
                        "Unsupported module or nonunique renderer signature");
    return false;
  }
  copyInstalled =
      pl::memory::writeBytes(copy + 0xb2ed37c, copyWhenFlagged, copyName);
  if (copyInstalled)
    policyInstalled =
        pl::memory::writeBytes(policy + 0xb2ed224, markChangedSlot, policyName);
  if (!policyInstalled) {
    bool recovered = disable();
    __android_log_print(ANDROID_LOG_ERROR, "ItemDelayFix",
                        "Install failed. Rollback %s",
                        recovered ? "complete" : "failed");
    return false;
  }
  __android_log_print(ANDROID_LOG_INFO, "ItemDelayFix",
                      "Enabled main-hand slot update for 1.26.50.4");
  return true;
}
ENTRY bool PLMod_Disable() { return disable(); }
ENTRY bool PLMod_Unload() { return disable(); }
