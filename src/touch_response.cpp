#include "resolver.hpp"
#include "settings.hpp"
#include <android/input.h>
#include <android/log.h>
#include <pl/memory/Hook.hpp>

namespace {
constexpr unsigned char touchEntry[] = {
    0xfd, 0x7b, 0xbe, 0xa9, 0xf4, 0x4f, 0x01, 0xa9, 0xfd, 0x03, 0x00,
    0x91, 0x22, 0x04, 0x00, 0xb4, 0x48, 0x5c, 0x40, 0xf9, 0xf3, 0x03,
    0x02, 0xaa, 0xc8, 0x03, 0x00, 0xb4, 0xa8, 0x63, 0x40, 0xb9};
constexpr unsigned char build60[] = {0xeb, 0x29, 0x1b, 0x88, 0x3d, 0xfd, 0xfa,
                                     0xff, 0x70, 0xc4, 0x99, 0x9c, 0x2e, 0xab,
                                     0xd6, 0x18, 0x85, 0xae, 0x3e, 0x15};

jmethodID getWindow, getDecorView, requestUnbufferedDispatch, getToolType;
void *original;
void *target;
bool enabled;
bool reported;

bool clearFailure(JNIEnv *env) {
  if (!env->ExceptionCheck())
    return false;
  env->ExceptionClear();
  return true;
}

jmethodID method(JNIEnv *env, const char *type, const char *name,
                 const char *descriptor) {
  auto cls = env->FindClass(type);
  if (clearFailure(env) || !cls)
    return nullptr;
  auto id = env->GetMethodID(cls, name, descriptor);
  env->DeleteLocalRef(cls);
  return clearFailure(env) ? nullptr : id;
}

void requestDelivery(JNIEnv *env, jobject activity, jobject event) {
  // All calls run on the dispatching UI thread. Keep neither the event nor the
  // activity.
  if (env->ExceptionCheck())
    return;
  auto tool = env->CallIntMethod(event, getToolType, 0);
  if (clearFailure(env) || tool != AMOTION_EVENT_TOOL_TYPE_FINGER)
    return;
  auto window = env->CallObjectMethod(activity, getWindow);
  if (clearFailure(env) || !window)
    return;
  auto view = env->CallObjectMethod(window, getDecorView);
  env->DeleteLocalRef(window);
  if (clearFailure(env) || !view)
    return;
  env->CallVoidMethod(view, requestUnbufferedDispatch, event);
  env->DeleteLocalRef(view);
  if (!clearFailure(env) && !reported) {
    reported = true;
    __android_log_print(ANDROID_LOG_INFO, "TouchResponse",
                        "Requested unbuffered delivery for a finger gesture");
  }
}

// GameActivity 4.4.2 instance JNI:
// (JLandroid/view/MotionEvent;IIIIIJJIIIIIIFF)Z
jboolean JNICALL dispatch(JNIEnv *env, jobject activity, jlong handle,
                          jobject event, jint pointers, jint history,
                          jint device, jint source, jint action, jlong time,
                          jlong down, jint flags, jint meta, jint actionButton,
                          jint buttons, jint classification, jint edges,
                          float xPrecision, float yPrecision) {
  if (action == AMOTION_EVENT_ACTION_DOWN && pointers > 0 && event &&
      activity && handle &&
      (source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN) {
    requestDelivery(env, activity, event);
  }
  return reinterpret_cast<decltype(&dispatch)>(original)(
      env, activity, handle, event, pointers, history, device, source, action,
      time, down, flags, meta, actionButton, buttons, classification, edges,
      xPrecision, yPrecision);
}
} // namespace

#define ENTRY extern "C" __attribute__((visibility("default")))
ENTRY bool PLMod_Load(JavaVM *vm, const PLModInfo *info) {
  if (!levifix::readEnabled(info, enabled))
    return false;
  if (!enabled)
    return true;
  JNIEnv *env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK)
    return false;
  getWindow = method(env, "android/app/Activity", "getWindow",
                     "()Landroid/view/Window;");
  getDecorView = method(env, "android/view/Window", "getDecorView",
                        "()Landroid/view/View;");
  requestUnbufferedDispatch =
      method(env, "android/view/View", "requestUnbufferedDispatch",
             "(Landroid/view/MotionEvent;)V");
  getToolType = method(env, "android/view/MotionEvent", "getToolType", "(I)I");
  return getWindow && getDecorView && requestUnbufferedDispatch && getToolType;
}
ENTRY bool PLMod_Enable() {
  if (!enabled || target)
    return true;
  uintptr_t va = 0x7f79e00;
  auto base = levifix::resolve(touchEntry, va);
  if (!base) {
    va = 0x82e8030;
    base = levifix::resolve(touchEntry, va, build60);
  }
  if (!base ||
      pl::memory::hook(reinterpret_cast<void *>(base + va),
                       reinterpret_cast<void *>(dispatch), &original) != 0) {
    __android_log_print(
        ANDROID_LOG_ERROR, "TouchResponse",
        "Unsupported touch handler or hook installation failed");
    return false;
  }
  target = reinterpret_cast<void *>(base + va);
  reported = false;
  __android_log_print(ANDROID_LOG_INFO, "TouchResponse", "Enabled");
  return true;
}
ENTRY bool PLMod_Disable() {
  if (target && !pl::memory::unhook(target, reinterpret_cast<void *>(dispatch)))
    return false;
  target = nullptr;
  return true;
}
ENTRY bool PLMod_Unload() { return PLMod_Disable(); }
