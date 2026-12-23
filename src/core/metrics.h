// SPDX-License-Identifier: BSD-3-Clause
// Island geometry, motion and material constants, measured from the Isle
// Notch design and expressed in the units this replica uses.

#pragma once

#include <cstddef>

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

// The welcome: the band stretched sideways to hold a pair of eyes and a word, and no
// taller than it is all day. It opens from the middle, so the same centring that
// carries the band carries it.
inline constexpr double kWelcomeWidth = 236;
inline constexpr double kWelcomeInset = 22;
inline constexpr double kWelcomeGap = 13;
inline constexpr double kWelcomeWord = 14.5;

} // namespace bar

// The companion: the two eyes the band wears while nothing else is up. Sizes are the
// design's, measured on the band's own line; the timings are what the expressions read
// as character rather than as a clock.
namespace companion {

inline constexpr double kEyeWidth = 6;
inline constexpr double kEyeHeight = 10;
inline constexpr double kEyeRadius = 3;
inline constexpr double kEyeGap = 8;
// How far an eye is at its flattest, which is a blink's bottom rather than a line.
inline constexpr double kBlinkFloor = 0.1;

// The idle beat: something happens every nine tenths of a second to two and a half, which is
// often enough that the pair is never a still image and never a flicker either. A band whose
// pair only moves every nine seconds is a band whose pair nobody ever sees, and one that moves
// every half second is a pair having a seizure.
inline constexpr double kIdleLeast = 0.9;
inline constexpr double kIdleMost = 2.4;
inline constexpr double kBlinkSeconds = 0.13;
inline constexpr double kGlanceLeast = 4.0;
inline constexpr double kGlanceMost = 6.0;
inline constexpr double kGlanceSeconds = 0.24;
inline constexpr double kGlanceHold = 1.2;
// A blink with a lean the way the card went, which is what the band says when it opens and
// when it has finished closing. Longer than a blink and shorter than a look: it has to be
// seen against the housing moving, and it has to be over before the pair steps aside.
inline constexpr double kReactSeconds = 0.44;
// A hop: the pair springs up the band and back. The height is a little more than the
// record's beat, so a hop reads as the pair doing something rather than keeping time.
inline constexpr double kHopSeconds = 0.46;
inline constexpr double kHopMost = 3.0;
// A look about: one way, the other, and back to the middle.
inline constexpr double kSweepSeconds = 1.1;
// The fade that gets out of the way of a pill or a card, and the same coming back.
inline constexpr double kYieldSeconds = 0.15;
// Left alone for this long, the pair lies down until the machine is used again. The island only
// feels the pointer that comes near its own band, so this is the longest the pair can go without
// being told anything, not a reading of whether anyone is at the keyboard.
inline constexpr double kAfkSeconds = 300.0;
// A dozing pair still stirs: once around this clock the lids lift and fall, which is what keeps
// a band that nobody has touched in five minutes a sleeping companion rather than a drawing.
inline constexpr double kDozeSeconds = 14.0;
// The z that floats off a sleepy pair, and how long it takes to be gone.
inline constexpr double kZSeconds = 2.4;
inline constexpr double kZSize = 9;
inline constexpr double kZRise = 14;

inline constexpr ui::Color kWhite {255, 255, 255, 255};

} // namespace companion

namespace state {

// The card, which is the only thing the band opens into. Measured off the design
// against the display it hangs from: a little over half its width, and about a
// third again as wide as it is tall. The page's own width setting overrides the
// share, and the height follows it so the card keeps its proportions however big
// it is asked to be.
// How much of the page's expanded width each page takes, in the order of the
// card's strip. The height is not in this table: the card is as tall in every page
// as the width the settings asked for, so a tab change moves the sides only.
//
// None of them runs narrower than kLeastCardShare, which is set in the layout rather
// than here: the strip's row of tiles and the machine's cluster are struck at one
// measure in every page, and a page narrower than that row would have to cut it off.
inline constexpr double kCardWidthShares[] = {
    1.00, // Music: the record and its words, laid along the card
    0.97, // Focus: the ring, which needs no width to hold it
    1.00, // Notifications: the design's own box
    1.06, // Shelf: the row of cards, which runs further than it stands
    1.00, // Calendar: seven columns of days
    1.02, // Controls: three rails, each with its word and its number
    1.06, // System: a gauge and its meters, which read better spread out
    1.02, // Overview: two columns, the island's own affairs
};

// The narrowest a page may be, as a share of the page's expanded width: what the
// strip's own row measures across at the card's design width.
inline constexpr double kLeastCardShare = 0.97;

// What a page asks for, by its place in the strip's row of tiles. The window aims the
// springs at it and the card's own ink is measured against it, so the two can never
// disagree about how wide a page is.
inline constexpr double cardWidthShare(size_t which)
{
    constexpr size_t count = sizeof(kCardWidthShares) / sizeof(kCardWidthShares[0]);
    return kCardWidthShares[which < count ? which : count - 1];
}

inline constexpr double kCardWidthOfScreen = 0.533;
inline constexpr double kCardAspect = 0.329;
inline constexpr double kLeastCardHeight = 196;
inline constexpr double kCardRadius = 46;
inline constexpr double kCardShoulder = 26;

// How far from the screen's sides the widest card still leaves desktop to reach.
inline constexpr double kScreenMargin = 32;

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

// Inside the card. Everything here is measured against a card of kCardDesignWidth
// and scaled by the view, so a card the page has made narrower or wider keeps the
// design's proportions rather than its pixel counts.
namespace card {

inline constexpr double kDesignWidth = 820;

// Measured off the design's own card, which is 820 of these units across. The
// strip is the pill's line and a little over it: the pill is 36 tall and nearly
// fills the row, and the card's content begins at the line under it.
inline constexpr double kStripHeight = 40;
inline constexpr double kInset = 30;
inline constexpr double kPillHeight = 36;
inline constexpr double kIconSize = 21;
// Every tile in the strip is the same shape: a horizontal box with real rounded
// corners, not a circle. The tile the page is on is only longer, so it can carry its
// word. Measured off the reference, where the row of tiles reads as one row of the
// same pill at two lengths.
inline constexpr double kTileWidth = 46;
inline constexpr double kTileRadius = 12;
// How far the active tile's icon sits from its own edges.
inline constexpr double kPillPad = 13;
inline constexpr double kPillIconGap = 9;
// The word in the tile the page is on. It rides the icon rather than leading it, so it
// is the quietest thing in the strip that still has to be read.
inline constexpr double kPillLabelSize = 16;
// How much white the tab the page is on carries: the pill is a lightening of the
// housing rather than a colour of its own. On the housing's black it has to be enough
// to see the tile's whole outline, not just the icon in it.
// How much white an inactive tile carries: the same housing lightening as the
// active pill, only less of it.
inline constexpr double kTileFill = 0.12;
inline constexpr double kTabGap = 8;
inline constexpr double kActivePill = 0.20;
inline constexpr double kRowFill = 0.07;
inline constexpr double kRuleAlpha = 0.06;

// The right-hand cluster: the little equaliser, the date, the time and the gear, in
// that order, running back from the card's edge.
inline constexpr double kGearSize = 20;
inline constexpr double kMeterWidth = 21;
inline constexpr double kMeterHeight = 17;
inline constexpr double kMeterBars = 4;
inline constexpr double kClusterGap = 14;
// The day and the hour in the cluster. They are the strip's loudest text after the
// tab's own word, and the hour is heavier than the day.
inline constexpr double kDateSize = 18.5;
inline constexpr double kTimeSize = 20;

// The row of content under the strip. The card's pages start at its line and the
// pages that hold less than the card keeps to itself sit on the row's own axis.
inline constexpr double kContentTopGap = 2;
inline constexpr double kContentBottomPad = 18;
inline constexpr double kHeaderGap = 20;
inline constexpr double kHeaderSize = 19;

// Music: the record's square, the line it is on, and the transport under it.
inline constexpr double kCover = 76;
inline constexpr double kCoverRadius = 18;
inline constexpr double kCoverTextGap = 18;
inline constexpr double kTitleSize = 20.5;
inline constexpr double kArtistSize = 16.5;
inline constexpr double kScrubberHeight = 5;
inline constexpr double kScrubTimeSize = 16;
inline constexpr double kTransportRow = 46;
inline constexpr double kTransportButton = 26;
inline constexpr double kTransportGap = 26;
inline constexpr double kPlayFace = 30;
// The lyric column, which takes the right hand of the card and is where the
// card's width goes when there is a record to show. The line the singer is on is
// larger than the ones it is between.
inline constexpr double kLyricsSplit = 0.375;
inline constexpr double kLyricLine = 38;
inline constexpr double kLyricSize = 19;
inline constexpr double kLyricLeadSize = 22;
inline constexpr double kLyricLines = 4;
// The column is a card of its own inside the card: the same language as the sub-cards on
// the other pages, so the words are visibly a thing the record carries rather than text
// left on the black. Its floor is the wave, which is the record's shape rather than a
// second scrubber.
inline constexpr double kLyricRadius = 20;
inline constexpr double kLyricPad = 18;
inline constexpr double kLyricWave = 30;
inline constexpr int kLyricWaveBars = 26;

// Shelf: the cards dropped and copied, in a row that runs off the card's edge.
inline constexpr double kItemWidth = 175;
inline constexpr double kItemHeight = 130;
inline constexpr double kItemGap = 20;
inline constexpr double kItemRadius = 18;
inline constexpr double kSegmentHeight = 34;
inline constexpr double kToolButton = 36;

// Calendar: the month on the left, the day's events on the right.
inline constexpr double kWeekday = 38;
inline constexpr double kDayRow = 30;
inline constexpr double kEventRow = 34;
inline constexpr double kEventGap = 8;
inline constexpr double kEventRadius = 12;

// Focus: the ring on the left, the steppers that set it, the switch on the right,
// all three on one horizontal line.
inline constexpr double kRing = 141;
inline constexpr double kRingStroke = 6;
inline constexpr double kRingTimeSize = 36;
inline constexpr double kRingLabelSize = 18;
inline constexpr double kStepperHeight = 40;
inline constexpr double kStepperWidth = 192;
inline constexpr double kStepperGap = 8;
inline constexpr double kStepperNameSize = 18;
inline constexpr double kStepperValueSize = 23;
inline constexpr double kStartWidth = 119;
inline constexpr double kStartHeight = 48;
inline constexpr double kStartTextSize = 20;

// Notifications and the shelf: one row per thing, with a rule under it. The title is the
// line a person reads and the body the one they skim, so the two are set a step apart. The
// stamp is a fixed width because four rows of "2h", "12m", "just now" lined up at the right
// hand end is what makes a list read as a list.
inline constexpr double kRowHeight = 44;
inline constexpr double kCheck = 22;
inline constexpr double kRowIcon = 25;
inline constexpr double kRowRadius = 8;
inline constexpr double kRowSenderSize = 21;
inline constexpr double kRowTitleSize = 17.5;
inline constexpr double kRowBodySize = 18;
inline constexpr double kRowTimeSize = 16;
inline constexpr double kRowAgoSize = 15;
inline constexpr double kRowAgoWidth = 58;
// A picture the shelf holds: the block is the row's leading edge, and the file behind it is
// decoded once at twice the block so the corners stay smooth at the display's scale.
inline constexpr double kShelfThumb = 34;
inline constexpr double kShelfThumbRadius = 8;

// System: the three cards the machine is read from, equal in size and struck from the
// room the page has rather than from a design measure. The gauge is the reading now and
// the sparkline the last half-minute of it, so the two together say whether the machine
// is busy or only was.
inline constexpr double kGauge = 118;
inline constexpr double kTelemetryGap = 18;
inline constexpr double kTelemetryRadius = 20;
inline constexpr double kTelemetryPad = 16;
inline constexpr double kSparkBars = 20;
inline constexpr double kSparkHeight = 34;
inline constexpr double kMemorySegments = 10;
// The foot of the page: the two readings the machine has that are not worth a card each — how
// full its own disk is, and what the chip is running at. A single number does not earn the width
// of a card, but it does earn a line, and a machine said only through three cards is a machine
// whose storage nobody can see filling up.
inline constexpr double kTelemetryStrip = 46;
// Past this the temperature is said in amber rather than in white: not a fault, but the point
// where a person would want to know.
inline constexpr double kThermalWarm = 80.0;
// Past this share a disk is said in amber, on the foot's rail and on the summary's line alike:
// the point where free space is worth more attention than the used half.
inline constexpr double kDiskWarm = 0.9;
// The two numbers the network line carries, and the marks they ride.
inline constexpr double kSpeedSize = 15.5;
inline constexpr double kSpeedSign = 12;

// Overview: the island's own summary. Its name and number at the left, the tiles that
// jump to a page under them, and the lines that say what is actually up at the right.
// The tiles are struck as a row that wraps rather than as a grid so a page the switches
// turned off takes its tile out of the row without leaving a hole in it.
inline constexpr double kNameSize = 27;
inline constexpr double kVersionSize = 15;
inline constexpr double kVersionPad = 11;
inline constexpr double kSummarySize = 16.5;
inline constexpr double kJumpTile = 40;
inline constexpr double kJumpGap = 9;
inline constexpr double kJumpIcon = 18;
inline constexpr double kJumpNameSize = 15.5;
inline constexpr double kStatusRow = 32;
inline constexpr double kStatusNameSize = 17;
inline constexpr double kStatusValueSize = 16.5;
inline constexpr double kStatusDot = 7;
// How much of the page the island's own name and its tiles get. The rest is the status
// column, which has the longer words in it.
inline constexpr double kJumpSplit = 0.5;

// Controls: the three rails the machine is set from, one to a line. The track is
// thinner than the record's own scrubber on purpose: three of them stacked make a
// mixer, and a heavy rail turns a panel of levels into a panel of bars. The knob is
// what the finger holds, so it stays generous while the line it sits on does not.
inline constexpr double kLevelRow = 42;
inline constexpr double kLevelTrack = 4;
inline constexpr double kLevelKnob = 12.5;
inline constexpr double kLevelSign = 22;
inline constexpr double kLevelNameWidth = 132;
inline constexpr double kLevelValueWidth = 52;
inline constexpr double kLevelNameSize = 17.5;
inline constexpr double kLevelValueSize = 16.5;

// The quick toggles, which share the page with the rails: the grid at the card's left, the
// levels at its right. Only four of them, and only things the island can answer for with
// one press — a pill that changes nothing is the card lying about itself.
inline constexpr double kToggleSplit = 0.44;
inline constexpr double kToggleRow = 48;
inline constexpr double kToggleGap = 12;
inline constexpr double kTogglePad = 14;
inline constexpr double kToggleRadius = 16;
inline constexpr double kToggleIcon = 19;
inline constexpr double kToggleNameSize = 17;
inline constexpr double kSwitchWidth = 34;
inline constexpr double kSwitchHeight = 20;

} // namespace card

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
// The strip's active pill travelling from the tile it was on to the one the pointer
// picked. Shorter than the page's own change: the pill is the answer, and the answer
// should arrive before the thing it answers to.
inline constexpr int kPillSlideMs = 220;
inline constexpr int kWidthGlideMs = 360;
inline constexpr int kHideUpMs = 260;
inline constexpr int kHideDownMs = 300;

// The card's content lags its housing. The shell starts moving on its own, and
// 80 ms later the ink begins to grow from 0.85 of its size to full and fade in over
// the rest. Going the other way the ink keeps up with the housing rather than
// emptying ahead of it: the boxes are measured off the shape mid-morph, so an ink
// that is still there recedes into the band, which is what makes the close read as
// one move rather than as a card emptied and a black box shrinking on its own.
inline constexpr int kContentDelayMs = 80;
inline constexpr int kContentRiseMs = 320;
inline constexpr int kContentFadeMs = 380;
inline constexpr double kContentScaleFrom = 0.85;

// The visualizer's bars: how many, how fast they settle back, and how much of
// the card's height they are allowed to take.
inline constexpr int kVisualizerBars = 12;
inline constexpr double kVisualizerMaxHeight = 0.72;
inline constexpr double kVisualizerIdle = 0.12;

// The spring's overshoot, as a share of the size it is aimed at, plus a little
// over. The window asks for its room once with this on top so the widest frame of
// the animation still fits it: asking afresh every time the ink grew past the room
// is what made the island flicker on the way out, once per frame.
inline constexpr double kOvershoot = 0.037;
inline constexpr double kRoomHeadroom = 1.06;

} // namespace motion

namespace material {

// The housing has no backdrop to speak of: it is the screen's own black, drawn
// opaque, so nothing of the desktop reads through it and no colour the record
// carries is washed over it.
inline constexpr ui::Color kBlackFill {0, 0, 0, 255};

// The housing's own border, drawn inside the silhouette: one pixel of white at
// eight percent, even all the way round. This is the housing's own edge.
inline constexpr double kInnerBorder = 1.0;
inline constexpr double kInnerBorderAlpha = 0.08;

// The edge light, which the card alone wears: a hairline along the two sides, the
// floor, and the two concave shoulders where the housing curves out to meet the
// screen. The line along the top is left out because that line is the display's own
// edge rather than one the housing has, and nothing spills inward from the hairline.
// Three quarters of a pixel — thinner than the housing's own edge, because the card
// is lit by a line and not by a bloom: anything heavier reads as a glow on the
// desktop rather than as an edge.
inline constexpr double kEdgeLineWidth = 0.75;
inline constexpr double kEdgeLineAlpha = 0.42;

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

// The peek's live activity: the cover's own square and the bars beside it, both
// kept below the band's line so the clock in the middle of it stays clear.
inline constexpr double kLiveArt = 34;
inline constexpr double kLiveArtRadius = 9;
inline constexpr double kLiveGap = 11;

// The card's transport and its waveform. The buttons own a line of their own and
// the wave the bottom of the card, with the playhead cut into it.
inline constexpr double kTransport = 26;
inline constexpr double kTransportGap = 7;
inline constexpr double kWaveGap = 12;
inline constexpr double kWaveHeight = 26;
inline constexpr double kWaveBar = 2;
inline constexpr int kWaveSamples = 48;

} // namespace layout

} // namespace cutefish::isle
