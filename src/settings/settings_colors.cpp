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

    // The badge is the island's mark on a plate of its own: a blue-slate square with the band
    // drawn in the accent, which is what the design sheet carries in either appearance.
    mixer[SettingsColor::BrandPlate] = dark ? Color::rgb(0x283141) : Color::rgb(0xDCE4F0);
    mixer[SettingsColor::BrandPlateInk] = Color::rgb(0x5B9BF8);
    mixer[SettingsColor::BrandPlateEdge] = withAlpha(ColorId::Text, 0.10);

    mixer[SettingsColor::ReadingBackground] = withAlpha(ColorId::Text, dark ? 0.08 : 0.05);

    // A stepper is the toolkit's buttons and the number between them on one surface, so the
    // surface is the buttons' own colour: their plates disappear into it and the three read as
    // the single control the design draws.
    mixer[SettingsColor::StepPlate] = ColorId::ButtonBackground;
    mixer[SettingsColor::StepPlateEdge] = withAlpha(ColorId::Text, dark ? 0.10 : 0.08);

    // The bar's dot is the page's own accent, which is the blue its switches and its badge
    // wear. The island's status mark stays the green the band uses: this says the application is
    // talking to an island, not that something on the machine is on.
    mixer[SettingsColor::StatusOn] = Color::rgb(0x5B9BF8);
    mixer[SettingsColor::StatusIdle] = withAlpha(ColorId::Text, dark ? 0.35 : 0.30);

    mixer[SettingsColor::PreviewScreen] = withAlpha(kBlack, dark ? 0.45 : 0.09);
    mixer[SettingsColor::PreviewEdge] = withAlpha(ColorId::Text, 0.12);
    mixer[SettingsColor::PreviewBand] = kBlack.withAlpha(0.92);
    mixer[SettingsColor::PreviewRim] = kWhite.withAlpha(0.22);
}

} // namespace cutefish::isle
