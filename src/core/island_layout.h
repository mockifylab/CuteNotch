// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/island_shape.h"
#include "core/metrics.h"
#include "core/notch_config.h"
#include "core/spring.h"
#include "ui/geometry.h"

namespace cutefish::isle {

// Where the island is, in the states the design has it.
enum class IslandState {
    // Out of the way: a thin tab along the edge, so the island stays reachable.
    Rest,
    // The band along the top edge: as tall as the menu bar and no taller.
    Compact,
    // What hover opens: the band with a line of content under it.
    Peek,
    // What a click opens: the whole card.
    Expanded,
};

// The island's size for a state, and the motion from one to the next. The settings
// the page writes move it: the shape picks the idle width, the expanded width and
// the corner radius scale the open states, and the glass rides along for the window
// to lay over.
//
// Nothing here knows about Wayland. The window asks for the box and the ink, and
// draws them; a test can do the same.
class IslandLayout
{
public:
    IslandLayout();

    void setSettings(const NotchConfig::Values &values);
    const NotchConfig::Values &settings() const { return m_values; }

    // The output's logical size, which the island is centred on, and where that
    // output sits in the compositor's global coordinates. The island hangs from
    // the output's own top edge, so a second monitor to the right takes its
    // island with it rather than sharing the first one's.
    void setOutput(ui::SizeF size, ui::PointF at = {});
    ui::SizeF output() const { return m_output; }

    // How wide what the band shows is, which is what the automatic shape sizes to.
    void setContentWidth(double width);

    void setState(IslandState state);
    IslandState state() const { return m_state; }

    // One frame's motion, in seconds. False once everything has come to rest.
    bool advance(double seconds);
    // Goes straight to the state's size, for the first frame and for reduced motion.
    void snap();
    bool settled() const;

    // The ink this frame, at the box's own scale.
    IslandShape shape() const;
    // The window's box: room for the ink as it stands and as it is going, so
    // growing takes one configure and shrinking waits for the springs to land.
    ui::SizeF box() const;
    // Where that box sits, in the compositor's global coordinates: flush with the
    // output's top edge and centred across it.
    ui::PointF origin() const;
    // The ink's place inside the box, so it grows from the middle rather than
    // from the left.
    ui::PointF inkOffset() const;

    // The same two measured across a box the window is actually holding, which is
    // wider than box() while a closing card has not given its room back yet. Centring
    // on the box rather than on the ink is what keeps the island from sliding as the
    // springs run.
    ui::PointF originFor(ui::SizeF box) const;
    ui::PointF inkOffsetFor(ui::SizeF box) const;

private:
    double idleWidth() const;
    double widthFor(IslandState state) const;
    double heightFor(IslandState state) const;
    double radiusFor(IslandState state) const;
    double shoulderFor(IslandState state) const;
    // Points the springs at the state's size.
    void aim();

    NotchConfig::Values m_values;
    ui::SizeF m_output {1920, 1080};
    ui::PointF m_outputOrigin {};
    double m_contentWidth = bar::kClockAloneWidth;
    IslandState m_state = IslandState::Compact;
    Spring m_width;
    Spring m_height;
    Spring m_radius;
    Spring m_shoulder;
};

} // namespace cutefish::isle
