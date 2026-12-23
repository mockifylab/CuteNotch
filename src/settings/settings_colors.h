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
    // The page behind the cards, and the card itself with its hairline.
    PageBackground = uint16_t(cutefish::ui::ColorId::ApplicationFirst),
    CardBackground,
    CardEdge,
    // The card across the top of a group, which stands a little higher than the rows.
    BannerBackground,
    BannerEdge,
    // The island mark's badge in the bar, its ink, and the glass it is cut from.
    BrandPlate,
    BrandPlateInk,
    BrandPlateEdge,
    // The pill a read-only row's answer sits in, and the pills in the bar.
    ReadingBackground,
    // The one plate a number and the pair of buttons that move it share. Its own colour rather
    // than the toolkit's button, because the buttons' plates have to vanish into it.
    StepPlate,
    StepPlateEdge,
    // The dot in the bar's state pill: lit when an island answers, dull when none does.
    StatusOn,
    StatusIdle,
    // The banner's picture of the screen, and of the island along its top edge.
    PreviewScreen,
    PreviewEdge,
    PreviewBand,
    PreviewRim,
};

void addSettingsColors(cutefish::ui::ColorMixer &mixer, const cutefish::ui::Theme &theme);

// Added before main by every program that names one of the colours.
[[maybe_unused]] inline const bool notchSettingsColorsAdded =
        (cutefish::ui::ColorProvider::addMixer(addSettingsColors), true);

} // namespace cutefish::isle
