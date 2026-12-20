// SPDX-License-Identifier: BSD-3-Clause
// Island geometry, motion and material constants, measured from the Isle
// Notch design and expressed in the units this replica uses.

#pragma once

#include "ui/geometry.h"

namespace cutefish::isle {

// Sizes are in device-independent pixels at 100% text zoom; the window
// multiplies them by its own scale.
namespace bar {

// The island is flush with the screen edge, stacked above the menu bar, and
// exactly as tall as it: this is the compositor's MenuBarWindow::kHeight, and
// changing one without the other shows as a step at the bar's line.
inline constexpr double kHeight = 28;

// In-bar: kHeight tall band, 158 wide across the body, corner 10, shoulder 7.
inline constexpr double kInBarHeight = kHeight;
inline constexpr double kInBarWidth = 158;
inline constexpr double kInBarRadius = 10;
inline constexpr double kInBarShoulder = 7;

// Kept for the case with no bar to sit in, where the island hangs from the
// edge with a header of its own.
inline constexpr double kHangingWidth = 176;
inline constexpr double kHangingRadius = 16;
inline constexpr double kHangingShoulder = 10;
inline constexpr double kHangingDepth = 30;

inline constexpr double kClockAloneWidth = 140;
inline constexpr double kLargeExtraHeight = 2;
inline constexpr double kLargeExtraRadius = 1;

} // namespace bar

namespace state {

// Every open state keeps the bar's line: the band stays kHeight and the island
// grows downward from it.
inline constexpr double kPeekMaxWidth = 380;
inline constexpr double kPeekHeight = bar::kHeight + 50;
inline constexpr double kPeekRadius = 18;
inline constexpr double kPeekShoulder = 13;

inline constexpr double kExpandedWidth = 600;
inline constexpr double kExpandedPageHeight = 150;
inline constexpr double kExpandedPad = 20;
inline constexpr double kExpandedHeight = bar::kHeight + kExpandedPageHeight + kExpandedPad;
inline constexpr double kExpandedRadius = 32;
inline constexpr double kExpandedShoulder = 22;

inline constexpr double kVoiceStartWidth = 280;
inline constexpr double kVoiceMaxWidth = 600;
inline constexpr double kVoiceRadius = 26;

// Rest state: a thin tab so the island stays reachable when hidden.
inline constexpr double kTabWidth = 64;
inline constexpr double kTabHeight = 6;
inline constexpr double kTabRadius = 3;

// Hover dwell before a rest becomes attention, and the leave delay.
inline constexpr int kHoverRestMs = 120;
inline constexpr int kLeaveCloseMs = 300;
inline constexpr int kDragOpenDistance = 120;

} // namespace state

namespace motion {

// Isle drives its shape with a unit-mass spring, a = -k x - c v. Width and
// height bounce (3.5% overshoot, settled by 0.57 s); radius, shoulder and
// answer heights use the gentler damping, which does not overshoot.
inline constexpr double kStiffness = 155.0;
inline constexpr double kDamping = 18.0;
inline constexpr double kGentleDamping = 25.0;

// Integration: sub-steps of at most 1/240 s, frames clamped to 0.25 s, and a
// spring rests at 0.25 px of target with 2 px/s of velocity.
inline constexpr double kMaxStepSeconds = 1.0 / 240.0;
inline constexpr double kMaxFrameSeconds = 0.25;
inline constexpr double kRestDistance = 0.25;
inline constexpr double kRestSpeed = 2.0;

inline constexpr int kCrossFadeOutMs = 160;
inline constexpr int kCrossFadeInMs = 320;
inline constexpr int kCrossFadeDelayMs = 120;
inline constexpr int kPageChangeMs = 260;
inline constexpr int kWidthGlideMs = 360;
inline constexpr int kHideUpMs = 260;
inline constexpr int kHideDownMs = 300;

} // namespace motion

namespace material {

// Opaque black is the default; glass and clear keep the same shape with a
// blurred, tinted backdrop. The dark tint end is blur 40 with no sheen.
inline constexpr double kBlurRadius = 14.0;
inline constexpr ui::Color kBlackFill {0, 0, 0, 255};
inline constexpr ui::Color kSmokeTint {8, 10, 13, 56};
inline constexpr ui::Color kClearTint {5, 6, 9, 18};
inline constexpr ui::Color kDarkTint {5, 6, 8, 77};

// Hairline rim: white, 1.1 px, brighter at the top than the bottom.
inline constexpr double kRimWidth = 1.1;
inline constexpr double kRimAlphaTop = 0.16;
inline constexpr double kRimAlphaBottom = 0.10;
inline constexpr double kPillHairlineTop = 0.10;
inline constexpr double kPillHairlineBottom = 0.04;

// Lens bends inward 26 px within a 24 px band, with slight chromatic split.
inline constexpr double kBend = 26.0;
inline constexpr double kBendBand = 24.0;
inline constexpr double kChroma = 0.7;

} // namespace material

namespace ink {

// Fill greys and the signal accents, on dark.
inline constexpr ui::Color kEntry = ui::Color::rgb(0x1c1c1e);
inline constexpr ui::Color kButton = ui::Color::rgb(0x2c2c2e);
inline constexpr ui::Color kButtonHover = ui::Color::rgb(0x3a3a3c);
inline constexpr ui::Color kButtonActive = ui::Color::rgb(0x48484a);
inline constexpr ui::Color kAccent = ui::Color::rgb(0x0a84ff);
inline constexpr ui::Color kGreen = ui::Color::rgb(0x30d158);
inline constexpr ui::Color kRed = ui::Color::rgb(0xff453a);
inline constexpr ui::Color kOrange = ui::Color::rgb(0xff9f0a);
inline constexpr ui::Color kIndigo = ui::Color::rgb(0x5e5ce6);
inline constexpr ui::Color kPurple = ui::Color::rgb(0xbf5af2);

inline constexpr ui::Color text(double alpha = 1.0)
{
    return ui::Color {255, 255, 255, 255}.withAlpha(alpha);
}

} // namespace ink

namespace type {

// Inter, semilucid tracking, tabular figures where digits change.
inline constexpr const char *kFamily = "Inter";
inline constexpr double kClock = 16;
inline constexpr double kClockHanging = 17;
inline constexpr double kClockWeight = 600;
inline constexpr double kAmPm = 12.8;
inline constexpr double kDate = 16;
inline constexpr double kCountdown = 13.5;
inline constexpr double kSong = 13.5;
// The card's times: small, tabular, and dimmer than the track they belong to.
inline constexpr double kTime = 10.5;
inline constexpr double kPeekTitle = 14;
inline constexpr double kPeekSubtitle = 12;
inline constexpr double kPeekValue = 18;
inline constexpr double kTab = 13;

} // namespace type

namespace layout {

inline constexpr double kSign = 24;
inline constexpr double kSignPill = 22;
inline constexpr double kSignClear = 2;
inline constexpr double kClockGapInBar = 28;
inline constexpr double kClockGapHanging = 30;
inline constexpr double kPrivacyDot = 7;
inline constexpr double kPrivacyDotGap = 4;
inline constexpr double kMoon = 14;
inline constexpr double kBot = 19;
inline constexpr double kExpandedInset = 20;
inline constexpr double kCardWidth = 152;
inline constexpr double kCardGap = 8;
inline constexpr double kCardRadius = 12;

// The card's music: the cover's box and corner, the gap to its text, and the
// rule the track rides.
inline constexpr double kCover = 62;
inline constexpr double kCoverRadius = 12;
inline constexpr double kCoverGap = 12;
inline constexpr double kProgress = 3;
inline constexpr double kProgressGap = 8;

} // namespace layout

} // namespace cutefish::isle
