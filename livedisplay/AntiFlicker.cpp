/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "ScoutAntiFlicker"

#include "AntiFlicker.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>

#include <string>

namespace aidl::vendor::lineage::livedisplay {
namespace {

// Use the target of /sys/class/drm/card0-DSI-1 to avoid following the sysfs symlink.
constexpr char kPanelDcPath[] =
        "/sys/devices/platform/soc/14000000.dispsys-config/drm/card0/card0-DSI-1/panelDC";
constexpr char kPanelDescriptor[] = "com.motorola.hardware.display.panel.IDisplayPanel";
constexpr char kPanelInstance[] = "com.motorola.hardware.display.panel.IDisplayPanel/default";

// Motorola's V1 AIDL method is int setDcMode(PanelDcMode mode).
constexpr transaction_code_t kSetDcMode = FIRST_CALL_TRANSACTION + 3;

}  // namespace

ndk::ScopedAStatus AntiFlicker::getEnabled(bool* enabled) {
    std::string value;
    if (!android::base::ReadFileToString(kPanelDcPath, &value)) {
        PLOG(ERROR) << "Unable to read panelDC";
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    value = android::base::Trim(value);
    if (value != "0" && value != "1") {
        LOG(ERROR) << "Unexpected panelDC value: " << value;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    *enabled = value == "1";
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus AntiFlicker::setEnabled(bool enabled) {
    // Lookup on each call so a panel HAL restart does not leave a stale proxy.
    ndk::SpAIBinder panel(AServiceManager_checkService(kPanelInstance));
    if (!panel.get()) {
        LOG(ERROR) << "Motorola panel HAL is unavailable";
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    static const AIBinder_Class* const panelClass = AIBinder_Class_define(
            kPanelDescriptor, [](void* args) { return args; }, [](void*) {},
            [](AIBinder*, transaction_code_t, const AParcel*, AParcel*) {
                return static_cast<binder_status_t>(STATUS_UNKNOWN_TRANSACTION);
            });
    if (!panelClass || !AIBinder_associateClass(panel.get(), panelClass)) {
        LOG(ERROR) << "Motorola panel HAL descriptor mismatch";
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    ndk::ScopedAParcel request;
    ndk::ScopedAParcel reply;
    binder_status_t status = AIBinder_prepareTransaction(panel.get(), request.getR());
    if (status == STATUS_OK) {
        status = AParcel_writeInt32(request.get(), enabled ? 1 : 0);
    }
    if (status == STATUS_OK) {
        status = AIBinder_transact(panel.get(), kSetDcMode, request.getR(), reply.getR(), 0);
    }

    ndk::ScopedAStatus replyStatus;
    if (status == STATUS_OK) {
        status = AParcel_readStatusHeader(reply.get(), replyStatus.getR());
    }
    if (status != STATUS_OK) {
        LOG(ERROR) << "Motorola setDcMode IPC failed: " << status;
        return ndk::ScopedAStatus::fromStatus(status);
    }
    if (!replyStatus.isOk()) {
        LOG(ERROR) << "Motorola setDcMode returned an AIDL error: " << replyStatus.getDescription();
        return replyStatus;
    }

    int32_t result;
    status = AParcel_readInt32(reply.get(), &result);
    if (status != STATUS_OK) {
        LOG(ERROR) << "Unable to read Motorola setDcMode result: " << status;
        return ndk::ScopedAStatus::fromStatus(status);
    }
    if (result != 0) {
        LOG(ERROR) << "Motorola setDcMode failed: " << result;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::vendor::lineage::livedisplay
