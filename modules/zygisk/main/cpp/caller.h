#pragma once

#include <jni.h>

// Who makes the current call.  Android's framework runs in every app, and that of
// a ROM may load the ROM's classes and resources or read its settings there.  An
// app crashes if they are missing, so only the app's own code may not find them.
//
// Without prepare_caller_check(), nobody counts as an app.
bool prepare_caller_check(JNIEnv *env);

// Whether the code that looks something up belongs to the app.
bool called_by_app(JNIEnv *env);
// Whether a class of the ROM's framework is among the callers, before the app.
bool called_by_rom_class(JNIEnv *env);
// Whether a class comes with Android, whatever its name says.
bool is_framework_class(JNIEnv *env, jclass clazz);
// Whether this thread is inside one of these checks, which look up classes.
bool checking_caller();
