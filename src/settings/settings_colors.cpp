// SPDX-License-Identifier: BSD-3-Clause

#include "settings/settings_colors.h"

#include "ui/theme.h"

namespace cutefish::isle {

using cutefish::ui::Color;
using cutefish::ui::ColorId;
using cutefish::ui::ColorMixer;
using cutefish::ui::Theme;

namespace {

constexpr Color kWhite = Color::rgb(0xFFFFFF);
constexpr Color kBlack = Color::rgb(0x000000);

} // namespace

void addSettingsColors(ColorMixer &mixer, const Theme &theme)
{
    const bool dark = theme.darkMode;

    // The window's own glass is left to show through the whole page: the page is a shade
    // over it, which is what keeps a window with a wallpaper behind it reading as one
    // thing rather than a plate of them.
    mixer[SettingsColor::PageBackground] = dark ? kWhite.withAlpha(0.02) : kWhite.withAlpha(0.30);

    // A card stands off the page the other way round in each appearance: lighter where
    // the page is dark, where the page is light it is the ink that shows the group.
    mixer[SettingsColor::CardBackground] = dark ? kWhite.withAlpha(0.075) : kWhite.withAlpha(0.72);
    mixer[SettingsColor::CardEdge] = withAlpha(ColorId::Text, 0.07);

    // The banner is the group's headline, so it takes a touch more of the same material
    // than the cards under it and an edge that can be seen against it.
    mixer[SettingsColor::BannerBackground] =
            dark ? kWhite.withAlpha(0.11) : kWhite.withAlpha(0.86);
    mixer[SettingsColor::BannerEdge] = withAlpha(ColorId::Text, 0.09);

    // The badge is the island's own material in either appearance: a dark plate with a
    // thin light rim, because that is what the band on the screen is.
    mixer[SettingsColor::BrandPlate] = kBlack.withAlpha(dark ? 0.55 : 0.82);
    mixer[SettingsColor::BrandPlateInk] = kWhite.withAlpha(0.94);
    mixer[SettingsColor::BrandPlateEdge] = kWhite.withAlpha(0.16);

    mixer[SettingsColor::ReadingBackground] = withAlpha(ColorId::Text, dark ? 0.08 : 0.05);

    // The same green the island uses for what is on, so the bar and the band agree.
    mixer[SettingsColor::StatusOn] = Color::rgb(0x30d158);
    mixer[SettingsColor::StatusIdle] = withAlpha(ColorId::Text, dark ? 0.35 : 0.30);

    mixer[SettingsColor::PreviewScreen] = withAlpha(kBlack, dark ? 0.45 : 0.09);
    mixer[SettingsColor::PreviewEdge] = withAlpha(ColorId::Text, 0.12);
    mixer[SettingsColor::PreviewBand] = kBlack.withAlpha(0.92);
    mixer[SettingsColor::PreviewRim] = kWhite.withAlpha(0.22);
}

} // namespace cutefish::isle
