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

    // The window's own glass is left to show through both panes: the page is a shade
    // over it and the sidebar a shade under, which is what keeps a window with a
    // wallpaper behind it reading as one thing rather than two panels glued together.
    mixer[SettingsColor::PageBackground] = dark ? kWhite.withAlpha(0.02) : kWhite.withAlpha(0.30);
    mixer[SettingsColor::SidebarBackground] =
            dark ? withAlpha(ColorId::Background, 0.55) : withAlpha(kBlack, 0.03);

    // The picked row is the accent, as it is in the desktop's own settings; the rest
    // take a film of the page's ink, which is what a hover is over a translucent pane.
    mixer[SettingsColor::SidebarItemCurrent] = ColorId::Highlight;
    mixer[SettingsColor::SidebarItemHovered] = withAlpha(ColorId::Text, dark ? 0.07 : 0.05);

    // A card stands off the page the other way round in each appearance: lighter where
    // the page is dark, where the page is light it is the ink that shows the group.
    mixer[SettingsColor::CardBackground] = dark ? kWhite.withAlpha(0.075) : kWhite.withAlpha(0.72);
    mixer[SettingsColor::CardEdge] = withAlpha(ColorId::Text, dark ? 0.07 : 0.07);

    mixer[SettingsColor::BrandPlate] = ColorId::Highlight;
    mixer[SettingsColor::BrandPlateInk] = ColorId::HighlightedText;

    mixer[SettingsColor::ReadingBackground] = withAlpha(ColorId::Text, dark ? 0.08 : 0.05);
}

} // namespace cutefish::isle
