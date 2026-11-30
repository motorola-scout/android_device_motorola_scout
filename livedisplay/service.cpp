/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "ScoutLiveDisplay"

#include "AntiFlicker.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <string>

using aidl::vendor::lineage::livedisplay::AntiFlicker;

int main() {
    // Serve requests serially on the thread that joins the pool below.
    ABinderProcess_setThreadPoolMaxThreadCount(0);

    const auto antiFlicker = ndk::SharedRefBase::make<AntiFlicker>();
    const std::string instance = std::string(AntiFlicker::descriptor) + "/default";
    const auto status = AServiceManager_addService(antiFlicker->asBinder().get(), instance.c_str());
    if (status != EX_NONE) {
        LOG(ERROR) << "Unable to register " << instance << ": " << status;
        return 1;
    }

    ABinderProcess_joinThreadPool();
    return 1;
}
