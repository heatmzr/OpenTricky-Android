/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * ot_sdl_hid_off.c -- SDL is built without HIDAPI here (the controllers come
 * through OpenXR, ot_xr.c), but SDL's Java side (HIDDeviceManager, made in
 * SDLActivity.onCreate whatever the build) still calls its natives: without
 * them the activity dies at start with an UnsatisfiedLinkError. They do
 * nothing: no native side ever asks the manager to scan USB or Bluetooth.
 */
#if defined(__ANDROID__)
#include <jni.h>

#define HID_JNI(name) JNIEXPORT void JNICALL Java_org_libsdl_app_HIDDeviceManager_##name

HID_JNI(HIDDeviceRegisterCallback)(JNIEnv *env, jobject self) { (void)env; (void)self; }
HID_JNI(HIDDeviceReleaseCallback)(JNIEnv *env, jobject self) { (void)env; (void)self; }
HID_JNI(HIDDeviceConnected)(JNIEnv *env, jobject self, jint id, jstring ident, jint vid, jint pid,
                            jstring serial, jint release, jstring manufacturer, jstring product,
                            jint iface, jint iclass, jint isub, jint iproto)
{
    (void)env; (void)self; (void)id; (void)ident; (void)vid; (void)pid; (void)serial; (void)release;
    (void)manufacturer; (void)product; (void)iface; (void)iclass; (void)isub; (void)iproto;
}
HID_JNI(HIDDeviceOpenPending)(JNIEnv *env, jobject self, jint id) { (void)env; (void)self; (void)id; }
HID_JNI(HIDDeviceOpenResult)(JNIEnv *env, jobject self, jint id, jboolean opened)
{
    (void)env; (void)self; (void)id; (void)opened;
}
HID_JNI(HIDDeviceDisconnected)(JNIEnv *env, jobject self, jint id) { (void)env; (void)self; (void)id; }
HID_JNI(HIDDeviceInputReport)(JNIEnv *env, jobject self, jint id, jbyteArray report)
{
    (void)env; (void)self; (void)id; (void)report;
}
HID_JNI(HIDDeviceFeatureReport)(JNIEnv *env, jobject self, jint id, jbyteArray report)
{
    (void)env; (void)self; (void)id; (void)report;
}
#endif
