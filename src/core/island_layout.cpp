// SPDX-License-Identifier: BSD-3-Clause

#include "core/island_layout.h"

#include <algorithm>
#include <cmath>

#include "core/metrics.h"

namespace cutefish::isle {

namespace {

// The design's radii are measured at the page's default corner radius, so the
// slider moves every state together rather than the open card alone: 10 in the
// band, 18 at a peek, 32 for the whole card, where the page sits at 22.
constexpr double kCornerUnit = 22.0;

double radiusRatio(IslandState state)
{
    switch (state) {
    case IslandState::Rest:
        return 0; // the tab is 6 pixels tall; its own rounding is enough
    case IslandState::Compact:
        return 10.0 / kCornerUnit;
    case IslandState::Peek:
        return 18.0 / kCornerUnit;
    case IslandState::Expanded:
        return 32.0 / kCornerUnit;
    }
    return 1.0;
}

// How far from the output's edges the widest card leaves the desktop, so a small
// screen still has something beside it to reach.
constexpr double kScreenMargin = 32.0;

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
    m_state = state;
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

double IslandLayout::widthFor(IslandState state) const
{
    switch (state) {
    case IslandState::Rest:
        return state::kTabWidth;
    case IslandState::Compact:
        return idleWidth();
    case IslandState::Peek:
        return std::min({state::kPeekMaxWidth, double(m_values.expandedWidth),
                         m_output.width - 2 * kScreenMargin});
    case IslandState::Expanded:
        return std::min(double(m_values.expandedWidth), m_output.width - 2 * kScreenMargin);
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
    case IslandState::Peek:
        return state::kPeekHeight;
    case IslandState::Expanded:
        return state::kExpandedHeight;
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
    switch (state) {
    case IslandState::Rest:
    case IslandState::Compact:
        return bar::kInBarShoulder;
    case IslandState::Peek:
        return state::kPeekShoulder;
    case IslandState::Expanded:
        return state::kExpandedShoulder;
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
    return !settled();
}

void IslandLayout::snap()
{
    m_width.snap(m_width.target());
    m_height.snap(m_height.target());
    m_radius.snap(m_radius.target());
    m_shoulder.snap(m_shoulder.target());
}

bool IslandLayout::settled() const
{
    return m_width.settled() && m_height.settled() && m_radius.settled() && m_shoulder.settled();
}

IslandShape IslandLayout::shape() const
{
    IslandShape shape;
    shape.size = {m_width.value(), m_height.value()};
    shape.radius = std::max(0.0, m_radius.value());
    shape.shoulder = std::max(0.0, m_shoulder.value());
    shape.pill = false;
    return shape;
}

ui::SizeF IslandLayout::box() const
{
    // Wide enough for the ink now and for where it is going: a card opening asks
    // for its room first, and a card closing gives it back once the ink is in.
    const double width = std::max(m_width.value(), m_width.target());
    const double height = std::max(m_height.value(), m_height.target());
    return {std::round(width), std::round(height)};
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
