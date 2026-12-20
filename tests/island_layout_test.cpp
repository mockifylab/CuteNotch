// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "core/island_layout.h"
#include "core/metrics.h"

using namespace cutefish::isle;

namespace {

NotchConfig::Values settings()
{
    return NotchConfig::Values {};
}

// Runs the springs at a frame's worth of time until they come to rest, or for as
// long as the test cares about.
void run(IslandLayout &layout, double seconds, double frame = 1.0 / 60.0)
{
    for (double left = seconds; left > 0; left -= frame)
        layout.advance(frame);
}

} // namespace

TEST(IslandLayout, TheBandIsTheMenuBarExactly)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Compact);
    layout.snap();

    // The height is the bar's, the top edge is the screen's, and the box is the ink.
    EXPECT_DOUBLE_EQ(layout.shape().size.height, bar::kHeight);
    EXPECT_DOUBLE_EQ(layout.box().height, bar::kHeight);
    EXPECT_DOUBLE_EQ(layout.origin().y, 0);
    EXPECT_DOUBLE_EQ(layout.inkOffset().y, 0);
    // Measured from the design: 158 wide across the body, corner 10, shoulder 7.
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kInBarWidth);
    EXPECT_DOUBLE_EQ(layout.shape().radius, bar::kInBarRadius);
    EXPECT_DOUBLE_EQ(layout.shape().shoulder, bar::kInBarShoulder);
    // Centred on the output.
    EXPECT_DOUBLE_EQ(layout.origin().x, (1920 - bar::kInBarWidth) / 2);
}

TEST(IslandLayout, TheShapeSettingPicksTheIdleWidth)
{
    IslandLayout layout;
    NotchConfig::Values values = settings();

    values.shape = "compact";
    layout.setSettings(values);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kInBarWidth);

    values.shape = "wide";
    layout.setSettings(values);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kHangingWidth);

    // Automatic is what the band shows, between the two.
    values.shape = "auto";
    layout.setSettings(values);
    layout.setContentWidth(130);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kInBarWidth);
    layout.setContentWidth(170);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().size.width, 170);
    layout.setContentWidth(900);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kHangingWidth);
}

TEST(IslandLayout, ThePageSetsHowWideTheCardOpens)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    NotchConfig::Values values = settings();
    values.expandedWidth = 640;
    layout.setSettings(values);
    layout.setState(IslandState::Expanded);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.box().width, 640);
    EXPECT_DOUBLE_EQ(layout.shape().size.height, state::kExpandedHeight);
    // The band keeps its own line, so a wide card still starts at the bar's height.
    layout.setState(IslandState::Compact);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().size.height, bar::kHeight);
}

TEST(IslandLayout, ACardWiderThanTheScreenIsKeptInsideIt)
{
    IslandLayout layout;
    layout.setOutput({600, 900});
    NotchConfig::Values values = settings();
    values.expandedWidth = 640;
    layout.setSettings(values);
    layout.setState(IslandState::Expanded);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.box().width, 600 - 2 * 32);
    EXPECT_GT(layout.origin().x, 0);
    // The peek is narrower still, and never wider than the card.
    layout.setState(IslandState::Peek);
    layout.snap();
    EXPECT_LE(layout.box().width, 600 - 2 * 32);
    EXPECT_LE(layout.box().height, state::kExpandedHeight);
}

TEST(IslandLayout, TheIslandHangsFromItsOwnScreensEdge)
{
    IslandLayout layout;
    // A second monitor, off to the right and lower than the first, which is where
    // the compositor's global coordinates would otherwise put the island.
    layout.setOutput({1280, 800}, {1920, 120});
    layout.setState(IslandState::Compact);
    layout.snap();

    EXPECT_DOUBLE_EQ(layout.origin().y, 120);
    EXPECT_DOUBLE_EQ(layout.origin().x, 1920 + (1280 - layout.box().width) / 2.0);
    // A screen with nothing to its left keeps the place it always had.
    layout.setOutput({1280, 800});
    EXPECT_DOUBLE_EQ(layout.origin().y, 0);
    EXPECT_DOUBLE_EQ(layout.origin().x, (1280 - layout.box().width) / 2.0);
}

TEST(IslandLayout, GrowingAsksForItsRoomFirstAndClosingWaits)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Compact);
    layout.snap();

    // Opening: the box takes the card's size at once, so one configure covers the
    // whole animation, and the ink grows inside it from the middle.
    layout.setState(IslandState::Expanded);
    EXPECT_DOUBLE_EQ(layout.box().width, double(settings().expandedWidth));
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kInBarWidth);
    EXPECT_DOUBLE_EQ(layout.inkOffset().x, (settings().expandedWidth - bar::kInBarWidth) / 2);
    EXPECT_DOUBLE_EQ(layout.inkOffset().y, 0);

    run(layout, 1.2);
    EXPECT_TRUE(layout.settled());
    EXPECT_NEAR(layout.shape().size.width, double(settings().expandedWidth), 0.3);

    // Closing: the box keeps the room until the ink is back in it, so nothing is
    // cut off on the way down.
    layout.setState(IslandState::Compact);
    EXPECT_GT(layout.box().width, bar::kInBarWidth);
    run(layout, 0.2);
    EXPECT_GT(layout.box().width, bar::kInBarWidth);
    run(layout, 1.2);
    EXPECT_TRUE(layout.settled());
    EXPECT_DOUBLE_EQ(layout.box().width, bar::kInBarWidth);
}

TEST(IslandLayout, TheCornerRadiusMovesEveryStateTogether)
{
    IslandLayout layout;
    NotchConfig::Values values = settings();
    values.cornerRadius = 8;
    layout.setSettings(values);
    layout.setState(IslandState::Compact);
    layout.snap();
    const double squareBand = layout.shape().radius;
    layout.setState(IslandState::Expanded);
    layout.snap();
    const double squareCard = layout.shape().radius;
    EXPECT_LT(squareBand, bar::kInBarRadius);
    EXPECT_LT(squareCard, state::kExpandedRadius);
    // The card stays the rounder of the two, as in the design.
    EXPECT_GT(squareCard, squareBand);

    values.cornerRadius = 28;
    layout.setSettings(values);
    layout.snap();
    EXPECT_NEAR(layout.shape().radius, 28.0 * 32 / 22, 0.01);
    // A corner cannot eat more than half of what it rounds: the band is 26 tall.
    layout.setState(IslandState::Compact);
    layout.snap();
    EXPECT_LE(layout.shape().radius, bar::kHeight / 2);
}

TEST(IslandLayout, TheMotionIsTheDesignsBounceAndLands)
{
    IslandLayout layout;
    layout.setState(IslandState::Compact);
    layout.snap();
    layout.setState(IslandState::Expanded);

    // Isle's spring overshoots a little on the way out, which is the whole point of
    // driving the shape rather than tweening it.
    double widest = 0;
    for (int i = 0; i < 60; ++i) {
        run(layout, 1.0 / 60.0);
        widest = std::max(widest, layout.shape().size.width);
    }
    EXPECT_GT(widest, double(settings().expandedWidth));
    EXPECT_TRUE(layout.settled());
    EXPECT_NEAR(layout.shape().size.width, double(settings().expandedWidth), 0.3);
}

TEST(IslandLayout, TheInkStaysPutWhicheverBoxTheWindowHolds)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Expanded);
    layout.snap();
    const cutefish::ui::SizeF room = layout.box();

    // A closing card is smaller than the room it has not handed back yet. Where the
    // ink lands on the screen may not depend on which of the two it is measured
    // against, or the island slides sideways while the springs run.
    layout.setState(IslandState::Compact);
    layout.snap();
    ASSERT_GT(room.width, layout.box().width);

    EXPECT_DOUBLE_EQ(layout.originFor(room).x + layout.inkOffsetFor(room).x,
                     layout.origin().x + layout.inkOffset().x);
    EXPECT_DOUBLE_EQ(layout.originFor(room).y, layout.origin().y);
    EXPECT_DOUBLE_EQ(layout.inkOffsetFor(room).y, 0);
}
