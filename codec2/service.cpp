/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 *
 * Source replacement for the stock Motorola/MediaTek Codec2 HIDL service
 * executables. The stock binaries were built against the Android 15 Codec2 HIDL
 * wrappers and allocate the wrapper's ComponentStore with the old object size
 * (0x108 bytes), while the Android 17 constructor writes up to this+0x118. That
 * overflow corrupted the heap of both services (Dolby: CFI trap on component
 * teardown, then null derefs on restart). Building main() against the current
 * headers allocates the object correctly; the vendor component stores themselves
 * are still loaded unmodified from the stock libraries.
 */

#define LOG_TAG SCOUT_C2_LOG_TAG

#include <signal.h>

#include <android-base/logging.h>
#include <binder/ProcessState.h>
#include <hidl/HidlTransportSupport.h>
#include <minijail.h>

#include SCOUT_C2_STORE_HEADER

namespace android {
std::shared_ptr<C2ComponentStore> SCOUT_C2_STORE_FACTORY();
}  // namespace android

using namespace ::android::hardware::media::c2::SCOUT_C2_HIDL_VERSION;

int main(int /* argc */, char** /* argv */) {
#ifdef SCOUT_C2_SECCOMP_BASE
    android::SetUpMinijail(SCOUT_C2_SECCOMP_BASE, SCOUT_C2_SECCOMP_EXT);
#endif
    signal(SIGPIPE, SIG_IGN);

    android::ProcessState::initWithDriver("/dev/vndbinder");
    android::ProcessState::self()->startThreadPool();
    android::hardware::configureRpcThreadpool(16, true);

    LOG(DEBUG) << "Instantiating Codec2 IComponentStore " << SCOUT_C2_INSTANCE;
    android::sp<IComponentStore> store =
            new utils::ComponentStore(android::SCOUT_C2_STORE_FACTORY());
    if (store == nullptr) {
        LOG(ERROR) << "Cannot create Codec2 IComponentStore";
    } else if (store->registerAsService(SCOUT_C2_INSTANCE) != android::OK) {
        LOG(ERROR) << "Cannot register Codec2 IComponentStore " << SCOUT_C2_INSTANCE;
    }

    android::hardware::joinRpcThreadpool();
    return 1;
}
