/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/vendor/lineage/livedisplay/BnAntiFlicker.h>

namespace aidl::vendor::lineage::livedisplay {

class AntiFlicker final : public BnAntiFlicker {
  public:
    ndk::ScopedAStatus getEnabled(bool* enabled) override;
    ndk::ScopedAStatus setEnabled(bool enabled) override;
};

}  // namespace aidl::vendor::lineage::livedisplay
