// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/island_shape.h"
#include "core/metrics.h"
#include "core/notch_config.h"
#include "core/spring.h"
#include "ui/geometry.h"

namespace cutefish::isle {

// Where the island is. There are two looks and a way out of the way: the band
// along the menu bar, and the card the band opens into.
enum class IslandState {
    // Out of the way: a thin tab along the edge, so the island stays reachable.
    Rest,
    // The band along the top edge: as tall as the menu bar and no taller.
    Compact,
    // What hover and a click both open: the whole card.
    Expanded,
};

// The island's size for a state, and the motion from one to the next. The settings
// the file holds move it: the shape picks the idle width, the expanded width and
// the corner radius scale the open states. The settings page writes none of them;
// they are the island's own, and a hand edit to the file is how they are retuned.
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

    // The welcome: the band stretched sideways along its own line, for the word the
    // session says when it comes back. It is not a fourth state — the pointer still
    // opens the card off it, and it never grows taller than the menu bar.
    void setWelcome(bool on);
    bool welcoming() const { return m_welcome; }

    // The room the card's page asks for, as shares of the page's expanded width and
    // of the design's proportion. The card morphs between them the same way it
    // morphs between states, because it is the same two springs.
    void setCardExtent(double widthShare);
    double cardWidthShare() const { return m_widthShare; }

    // One frame's motion, in seconds. False once everything has come to rest.
    bool advance(double seconds);
    // Goes straight to the state's size, for the first frame and for reduced motion.
    void snap();
    bool settled() const;

    // The ink this frame, at the box's own scale.
    IslandShape shape() const;
    // The window's box: the room the state being aimed at needs, with the headroom
    // the spring's overshoot runs into on top. It moves when the state does and not
    // every frame after that, which is what keeps a configure out of the animation. For
    // a card it is the widest page's room, so a tab change moves the ink and not the
    // surface under it.
    ui::SizeF box() const;
    // Where that box sits, in the compositor's global coordinates: flush with the
    // output's top edge and centred across it.
    ui::PointF origin() const;
    // The ink's place inside the box, so it grows from the middle rather than
    // from the left.
    ui::PointF inkOffset() const;

    // How far the card's content has come in, 0 to 1. The housing moves first and
    // the ink follows it after a delay, so opening a card shows the shell arriving
    // and the content settling into it rather than both at once. The band's own
    // clock is not content: it is always there.
    double contentProgress() const { return m_content; }

    // The same two measured across a box the window is actually holding, which is
    // wider than box() while a closing card has not given its room back yet. Centring
    // on the box rather than on the ink is what keeps the island from sliding as the
    // springs run.
    ui::PointF originFor(ui::SizeF box) const;
    ui::PointF inkOffsetFor(ui::SizeF box) const;

private:
    double idleWidth() const;
    // The card's width for a page's share, floored by what the strip needs and capped
    // by what the screen has left beside it.
    double expandedWidthFor(double share) const;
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
    double m_widthShare = 1.0;
    IslandState m_state = IslandState::Compact;
    bool m_welcome = false;
    Spring m_width;
    Spring m_height;
    Spring m_radius;
    Spring m_shoulder;
    // The content's own clock, which runs behind the housing's: where the ink has
    // got to, where it is going, and how long it still has to wait for.
    double m_content = 0.0;
    double m_contentTarget = 0.0;
    double m_contentDelay = 0.0;
};

} // namespace cutefish::isle
