#include "resolver.hpp"
#include "settings.hpp"
#include <android/log.h>
#include <pl/memory/Patch.hpp>

namespace {
// First change the copy condition, then mark the slot transition. This order
// keeps the original 0/1/2 policy meaningful during install and teardown.
constexpr unsigned char copyAnchor[] = {
    0x10, 0x20, 0x21, 0x1e, 0xe8, 0x87, 0x9f, 0x1a, 0x3f, 0x5,  0x0, 0x71,
    0x40, 0x0,  0x0,  0x54, 0x88, 0x1,  0x0,  0x34, 0x60, 0x22, 0x1, 0x91};
constexpr unsigned char policyAnchor[] = {
    0x69, 0xaa, 0x41, 0x39, 0x8,  0x1,  0x9, 0x2a, 0xc8, 0x1, 0x0,  0x34,
    0xf6, 0x3,  0x0,  0x2a, 0x60, 0x22, 0x1, 0x91, 0xe1, 0x3, 0x14, 0xaa};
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
  auto copy = levifix::resolve(copyAnchor, 0xb805dac);
  auto policy = levifix::resolve(policyAnchor, 0xb805d24);
  if (!copy || copy != policy) {
    __android_log_print(ANDROID_LOG_ERROR, "ItemDelayFix",
                        "Unsupported module or nonunique renderer signature");
    return false;
  }
  copyInstalled =
      pl::memory::writeBytes(copy + 0xb805db8, copyWhenFlagged, copyName);
  if (copyInstalled)
    policyInstalled =
        pl::memory::writeBytes(policy + 0xb805d30, markChangedSlot, policyName);
  if (!policyInstalled) {
    bool recovered = disable();
    __android_log_print(ANDROID_LOG_ERROR, "ItemDelayFix",
                        "Install failed. Rollback %s",
                        recovered ? "complete" : "failed");
    return false;
  }
  __android_log_print(ANDROID_LOG_INFO, "ItemDelayFix",
                      "Enabled main-hand slot update for 1.26.60.4");
  return true;
}
ENTRY bool PLMod_Disable() { return disable(); }
ENTRY bool PLMod_Unload() { return disable(); }
