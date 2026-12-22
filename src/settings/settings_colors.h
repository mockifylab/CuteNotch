// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>

#include "ui/color_id.h"
#include "ui/color_provider.h"

namespace cutefish::isle {

// The settings application's own colours, after the toolkit's; settings_colors.cpp
// gives them for each theme. A page that named its greys at each use site would have to
// be read twice to find out what it looks like in the other appearance.
enum class SettingsColor : uint16_t {
    // The sidebar's material, which sits under the row it has picked.
    SidebarBackground = uint16_t(cutefish::ui::ColorId::ApplicationFirst),
    SidebarItemCurrent,
    SidebarItemHovered,
    // The page behind the cards, and the card itself with its hairline.
    PageBackground,
    CardBackground,
    CardEdge,
    // The island mark's plate in the sidebar, and the text on it.
    BrandPlate,
    BrandPlateInk,
    // The pill a read-only row's answer sits in.
    ReadingBackground,
};

void addSettingsColors(cutefish::ui::ColorMixer &mixer, const cutefish::ui::Theme &theme);

// Added before main by every program that names one of the colours.
[[maybe_unused]] inline const bool notchSettingsColorsAdded =
        (cutefish::ui::ColorProvider::addMixer(addSettingsColors), true);

} // namespace cutefish::isle
