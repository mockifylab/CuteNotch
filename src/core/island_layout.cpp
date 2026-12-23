// SPDX-License-Identifier: BSD-3-Clause

#include "core/island_layout.h"

#include <algorithm>
#include <cmath>

#include "core/metrics.h"

namespace cutefish::isle {

namespace {

// The design's radii are measured at the page's default corner radius, so the
// slider moves every state together rather than the card alone: 10 in the band,
// 46 for the card, where the page sits at 22.
constexpr double kCornerUnit = 22.0;

double radiusRatio(IslandState state)
{
    switch (state) {
    case IslandState::Rest:
        return 0; // the tab is 6 pixels tall; its own rounding is enough
    case IslandState::Compact:
        return 10.0 / kCornerUnit;
    case IslandState::Expanded:
        return state::kCardRadius / kCornerUnit;
    }
    return 1.0;
}

// The states with content beyond the band's own line: a card has ink that has to
// come in behind the housing, while the band and the tab do not.
bool holdsContent(IslandState state)
{
    return state == IslandState::Expanded;
}

} // namespace

IslandLayout::IslandLayout()
    : m_width(motion::kStiffness, motion::kDamping, bar::kInBarWidth)
    , m_height(motion::kStiffness, motion::kDamping, bar::kHeight)
    , m_radius(motion::kStiffness, motion::kGentleDamping, bar::kInBarRadius)
    , m_shoulder(motion::kStiffness, motion::kGentleDamping, bar::kInBarShoulder)
{
    aim();
    snap();
}

void IslandLayout::setSettings(const NotchConfig::Values &values)
{
    // Every one of them shows as it is set, which is what the page's live preview
    // is: an open card takes the new width and corners on the springs, so it
    // glides rather than jumps.
    m_values = values;
    aim();
}

void IslandLayout::setOutput(ui::SizeF size, ui::PointF at)
{
    if (size.width <= 0 || size.height <= 0)
        return;
    m_output = size;
    m_outputOrigin = at;
    aim();
}

void IslandLayout::setCardExtent(double widthShare)
{
    m_widthShare = std::clamp(widthShare, 0.5, 1.5);
    if (m_state == IslandState::Expanded)
        aim();
}

void IslandLayout::setContentWidth(double width)
{
    m_contentWidth = std::max(0.0, width);
    if (m_state == IslandState::Rest || m_state == IslandState::Compact)
        aim();
}

void IslandLayout::setState(IslandState state)
{
    if (state == m_state)
        return;
    const bool hadContent = holdsContent(m_state);
    m_state = state;
    // Opening a card lets its content wait; opening a taller one from a card that
    // already has content does not, because that ink is already on screen and only
    // has to move. Closing takes the delay off too, so a card empties as it goes.
    if (holdsContent(state)) {
        m_contentTarget = 1.0;
        if (!hadContent)
            m_contentDelay = motion::kContentDelayMs / 1000.0;
    } else {
        m_contentTarget = 0.0;
        m_contentDelay = 0.0;
    }
    aim();
}

void IslandLayout::setWelcome(bool on)
{
    if (m_welcome == on)
        return;
    m_welcome = on;
    // Only the band stretches. A card is already wider than the word, and the tab the
    // island leaves itself in when it is turned off is not there to be read.
    if (m_state == IslandState::Compact)
        aim();
}

double IslandLayout::idleWidth() const
{
    if (m_values.shape == "compact")
        return bar::kInBarWidth;
    if (m_values.shape == "wide")
        return bar::kHangingWidth;
    // Automatic: the band is as wide as what it shows, from the design's own
    // minimum to the widest idle shape.
    return std::clamp(m_contentWidth, bar::kInBarWidth, bar::kHangingWidth);
}

double IslandLayout::expandedWidthFor(double share) const
{
    // The page's width with what its own page asks for on top, never so much of the
    // screen that there is nothing left beside it to reach, and never so little that the
    // strip's row of tiles has to be cut to fit.
    return std::min(double(m_values.expandedWidth) * std::max(share, state::kLeastCardShare),
                    m_output.width - 2 * state::kScreenMargin);
}

double IslandLayout::widthFor(IslandState state) const
{
    switch (state) {
    case IslandState::Rest:
        return state::kTabWidth;
    case IslandState::Compact:
        return m_welcome ? std::min(bar::kWelcomeWidth, m_output.width - 2 * state::kScreenMargin)
                         : idleWidth();
    case IslandState::Expanded:
        return expandedWidthFor(m_widthShare);
    }
    return bar::kInBarWidth;
}

double IslandLayout::heightFor(IslandState state) const
{
    switch (state) {
    case IslandState::Rest:
        return state::kTabHeight;
    case IslandState::Compact:
        // The band is the menu bar's height exactly, which is what the page reads
        // out and what makes the two meet at one line.
        return bar::kHeight;
    case IslandState::Expanded:
        // The height is the card's own and belongs to no page: every page is read at
        // the same height, and only its width differs, so a tab change moves the
        // rectangle's sides and bottom edge and nothing else. Measured against the
        // width the page asked for rather than the share this page takes, which is
        // what would otherwise make the ring's page shorter than the record's.
        const double base = std::min(double(m_values.expandedWidth),
                                     m_output.width - 2 * state::kScreenMargin);
        return std::clamp(base * state::kCardAspect, state::kLeastCardHeight,
                          m_output.height * 0.62);
    }
    return bar::kHeight;
}

double IslandLayout::radiusFor(IslandState state) const
{
    const double wanted = m_values.cornerRadius * radiusRatio(state);
    // No corner may eat more than half of what it rounds.
    return std::min(wanted, heightFor(state) / 2.0);
}

double IslandLayout::shoulderFor(IslandState state) const
{
    // The ears are the only part of the housing the page can turn off. Without them the
    // outline's quarter-curves straighten into a rectangle hanging from the screen's edge,
    // which is what clampedShoulder's zero does on its own.
    if (!m_values.concave)
        return 0;
    switch (state) {
    case IslandState::Rest:
    case IslandState::Compact:
        return bar::kInBarShoulder;
    case IslandState::Expanded:
        return state::kCardShoulder;
    }
    return bar::kInBarShoulder;
}

void IslandLayout::aim()
{
    m_width.setTarget(widthFor(m_state));
    m_height.setTarget(heightFor(m_state));
    m_radius.setTarget(radiusFor(m_state));
    m_shoulder.setTarget(shoulderFor(m_state));
}

bool IslandLayout::advance(double seconds)
{
    m_width.advance(seconds);
    m_height.advance(seconds);
    m_radius.advance(seconds);
    m_shoulder.advance(seconds);
    // The content runs on a plain clock rather than a spring: the housing already
    // has the bounce, and the ink landing behind it is what reads as one thing
    // following the other.
    if (m_contentDelay > 0.0) {
        m_contentDelay = std::max(0.0, m_contentDelay - seconds);
    } else if (m_content != m_contentTarget) {
        const bool rising = m_contentTarget > m_content;
        const double rate = seconds * 1000.0 / (rising ? motion::kContentRiseMs
                                                       : motion::kContentFadeMs);
        m_content = rising ? std::min(m_contentTarget, m_content + rate)
                           : std::max(m_contentTarget, m_content - rate);
    }
    return !settled();
}

void IslandLayout::snap()
{
    m_width.snap(m_width.target());
    m_height.snap(m_height.target());
    m_radius.snap(m_radius.target());
    m_shoulder.snap(m_shoulder.target());
    m_content = m_contentTarget;
    m_contentDelay = 0.0;
}

bool IslandLayout::settled() const
{
    return m_width.settled() && m_height.settled() && m_radius.settled()
            && m_shoulder.settled() && m_content == m_contentTarget;
}

IslandShape IslandLayout::shape() const
{
    IslandShape shape;
    // The band is the menu bar's line and nothing else, so the spring aimed at it may
    // arrive from above but may not fall short of it: a band a few pixels shy of the
    // bar's height reads as a step where the two meet, on every frame it undershoots.
    // The width keeps its bounce, because that one is the island's own edge.
    const double tall = m_height.value();
    shape.size = {m_width.value(),
                  m_state == IslandState::Compact ? std::max(tall, bar::kHeight) : tall};
    shape.radius = std::max(0.0, m_radius.value());
    shape.shoulder = std::max(0.0, m_shoulder.value());
    shape.pill = false;
    return shape;
}

ui::SizeF IslandLayout::box() const
{
    // The room the state being aimed at needs, with the headroom the spring's
    // overshoot runs into on top. Measured against the target rather than against
    // the ink this frame so the window asks for its room once per change of state:
    // asking again every time the ink grew past the last answer is a configure per
    // frame, and a configure per frame is what shows as a flicker.
    //
    // A card's room is the widest page's rather than the page it is on, and it keeps
    // its headroom once it has landed. Both of those were asked for again before: on the
    // frame a tab change aimed at a new width, and on the frame the open came to rest,
    // which shrank the room by the overshoot it had allowed for. Each is a new surface
    // from the compositor in the middle of a move, and a new surface is what reads as a
    // blink. The band keeps its exact room, because that is the one the pointer has to
    // find, and the island only holds the card's room while it is a card.
    if (m_state == IslandState::Expanded) {
        double widest = m_widthShare;
        for (const double share : state::kCardWidthShares)
            widest = std::max(widest, share);
        return {std::ceil(expandedWidthFor(widest) * motion::kRoomHeadroom
                              + motion::kRestDistance),
                std::ceil(heightFor(m_state) * motion::kRoomHeadroom + motion::kRestDistance)};
    }
    const double over = settled() ? 1.0 : motion::kRoomHeadroom;
    // Rounded up with the springs' rest distance on top as well: they call it landed
    // a quarter of a pixel short, and a room a fraction shy of the ink clips the
    // frame that arrives with the configure.
    return {std::ceil(widthFor(m_state) * over + motion::kRestDistance),
            std::ceil(heightFor(m_state) * over + motion::kRestDistance)};
}

ui::PointF IslandLayout::origin() const
{
    return originFor(box());
}

ui::PointF IslandLayout::originFor(ui::SizeF here) const
{
    // The box's top left in the compositor's global coordinates: centred across
    // its output and flush with that output's top edge, wherever it sits.
    return {m_outputOrigin.x + (m_output.width - here.width) / 2.0, m_outputOrigin.y};
}

ui::PointF IslandLayout::inkOffset() const
{
    return inkOffsetFor(box());
}

ui::PointF IslandLayout::inkOffsetFor(ui::SizeF here) const
{
    // Centred across the box, and always at its top: the island hangs from the
    // screen's edge, so an ink shorter than its box leaves the room below it.
    return {(here.width - shape().size.width) / 2.0, 0};
}

} // namespace cutefish::isle
