LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := shadowsa
LOCAL_SRC_FILES := main.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)

LOCAL_CFLAGS := -Wall -Wextra -fvisibility=hidden -O2
LOCAL_CPPFLAGS := -std=c++17

LOCAL_LDLIBS := -llog -landroid -lGLESv3

include $(BUILD_SHARED_LIBRARY)
