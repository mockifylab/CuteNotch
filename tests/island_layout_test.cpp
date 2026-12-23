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

// The room the layout promises for a size, which is what the window asks the
// compositor to hold: the headroom while the springs are still running, and the
// springs' rest distance on top of both so the ink always fits.
double room(double size, bool moving)
{
    return std::ceil(size * (moving ? motion::kRoomHeadroom : 1.0) + motion::kRestDistance);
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

    // The height is the bar's, the top edge is the screen's, and the box is the ink
    // to the pixel it rounds up to.
    EXPECT_DOUBLE_EQ(layout.shape().size.height, bar::kHeight);
    EXPECT_NEAR(layout.box().height, bar::kHeight, 1.0);
    EXPECT_DOUBLE_EQ(layout.origin().y, 0);
    EXPECT_DOUBLE_EQ(layout.inkOffset().y, 0);
    // Measured from the design: 158 wide across the body, corner 10, shoulder 7.
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kInBarWidth);
    EXPECT_DOUBLE_EQ(layout.shape().radius, bar::kInBarRadius);
    EXPECT_DOUBLE_EQ(layout.shape().shoulder, bar::kInBarShoulder);
    // Centred on the output: the room may be a pixel wider than the ink, and the ink
    // keeps the middle of it either way.
    EXPECT_DOUBLE_EQ(layout.origin().x + layout.box().width / 2.0, 1920 / 2.0);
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
    // The ink takes the page's own width; the room the window holds is the widest
    // page's, so no tab change costs a new surface.
    EXPECT_NEAR(layout.shape().size.width, 640 * state::kCardWidthShares[0], 0.5);
    EXPECT_GT(layout.box().width, layout.shape().size.width);
    // The card keeps the design's proportions however wide the page asks for it.
    EXPECT_NEAR(layout.shape().size.height, 640 * state::kCardAspect, 0.01);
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
    // The card itself stops at the margin; only the room it animates inside, which is
    // transparent, runs a little past it.
    EXPECT_NEAR(layout.shape().size.width, 600 - 2 * state::kScreenMargin, 1.0);
    EXPECT_LE(layout.box().width, 600);
    EXPECT_GT(layout.origin().x, 0);
    // A card that narrow keeps the floor rather than the aspect: a strip and a line
    // of content have to fit in it whatever the page says.
    EXPECT_NEAR(layout.shape().size.height, state::kLeastCardHeight, 0.01);
    // A screen too short for that height still leaves the strip and a line of it.
    layout.setOutput({600, 400});
    layout.snap();
    EXPECT_GE(layout.shape().size.height, state::kLeastCardHeight);
    EXPECT_LE(layout.shape().size.height, 400 * 0.62);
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

TEST(IslandLayout, TheRoomIsAskedForOnceWithRoomToOvershootIn)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Compact);
    layout.snap();
    double widest = state::kLeastCardShare;
    for (const double share : state::kCardWidthShares)
        widest = std::max(widest, share);

    // Opening: the box takes the widest page's room at once, with the headroom the
    // spring's overshoot runs into on top, so one configure covers the animation and
    // every page afterwards is already inside it.
    layout.setState(IslandState::Expanded);
    EXPECT_EQ(layout.box().width, room(settings().expandedWidth * widest, true));
    EXPECT_EQ(layout.box().height, room(settings().expandedWidth * state::kCardAspect, true));
    // The ink is still the band's, centred in the room it was given and hanging from
    // its top edge.
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kInBarWidth);
    EXPECT_DOUBLE_EQ(layout.inkOffset().x, (layout.box().width - bar::kInBarWidth) / 2);
    EXPECT_DOUBLE_EQ(layout.inkOffset().y, 0);

    // Every frame of the move fits the room it was asked for, which is what keeps a
    // configure out of the animation and the flicker with it.
    for (int i = 0; i < 90; ++i) {
        const IslandShape here = layout.shape();
        EXPECT_LE(here.size.width, layout.box().width);
        EXPECT_LE(here.size.height, layout.box().height);
        run(layout, 1.0 / 60.0);
    }
    EXPECT_TRUE(layout.settled());
    EXPECT_NEAR(layout.shape().size.width, double(settings().expandedWidth), 0.3);
    // Landed, the room is still the same one. Taking the headroom back would be a
    // configure on the very frame the ink finishes moving, and that is the blink; a card
    // holds the room it was opened with until it is a band again.
    EXPECT_EQ(layout.box().width, room(settings().expandedWidth * widest, true));
    EXPECT_EQ(layout.box().height, room(settings().expandedWidth * state::kCardAspect, true));

    // Closing: the box drops to the band's own line at once, and the window is what
    // holds the card's room until the ink is back inside it.
    layout.setState(IslandState::Compact);
    EXPECT_LT(layout.box().width, double(settings().expandedWidth));
    run(layout, 1.2);
    EXPECT_TRUE(layout.settled());
    EXPECT_EQ(layout.box().width, room(bar::kInBarWidth, false));
    EXPECT_EQ(layout.box().height, room(bar::kHeight, false));
}

TEST(IslandLayout, TheCardContentComesInBehindTheHousing)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Compact);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.contentProgress(), 0.0);

    layout.setState(IslandState::Expanded);
    // The shell moves on its own first: the ink is still out of the way while it does.
    run(layout, 0.05);
    EXPECT_DOUBLE_EQ(layout.contentProgress(), 0.0);
    EXPECT_GT(layout.shape().size.width, bar::kInBarWidth);
    // Then the content fills in while the housing is still settling, and is whole
    // before the shell lands rather than a long way after it.
    run(layout, 0.2);
    EXPECT_GT(layout.contentProgress(), 0.0);
    EXPECT_LT(layout.contentProgress(), 1.0);
    run(layout, 0.25);
    EXPECT_DOUBLE_EQ(layout.contentProgress(), 1.0);
    EXPECT_FALSE(layout.settled());
    run(layout, 1.0);
    EXPECT_TRUE(layout.settled());

    // Closing keeps the ink with the housing instead of emptying the room ahead of
    // it: the card recedes into the band as one move, and it is out before the band
    // arrives so nothing is left hanging in a room the size of nothing.
    layout.setState(IslandState::Compact);
    run(layout, 0.2);
    EXPECT_GT(layout.contentProgress(), 0.0);
    run(layout, 0.25);
    EXPECT_DOUBLE_EQ(layout.contentProgress(), 0.0);
}

// The way back is one move rather than two: the housing keeps travelling while the
// ink is still on it, the ink is gone before the room is, and the band's own line is
// never broken on the frames the height spring comes up short on.
TEST(IslandLayout, TheCloseIsOneMoveAndNeverThinnerThanTheBar)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Expanded);
    layout.snap();
    ASSERT_GT(layout.shape().size.height, bar::kHeight * 4);

    layout.setState(IslandState::Compact);
    bool sawInkOnAMovingHousing = false;
    for (int i = 0; i < 90; ++i) {
        const bool moving = layout.advance(1.0 / 60.0);
        EXPECT_GE(layout.shape().size.height, bar::kHeight);
        if (moving && layout.contentProgress() > 0.0 && layout.shape().size.height > bar::kHeight + 1)
            sawInkOnAMovingHousing = true;
        if (!moving)
            break;
    }
    EXPECT_TRUE(sawInkOnAMovingHousing);
    EXPECT_TRUE(layout.settled());
    EXPECT_NEAR(layout.shape().size.height, bar::kHeight, 0.01);
    EXPECT_NEAR(layout.shape().size.width, bar::kInBarWidth, 0.5);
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
    EXPECT_LT(squareCard, state::kCardRadius);
    // The card stays the rounder of the two, as in the design.
    EXPECT_GT(squareCard, squareBand);

    values.cornerRadius = 28;
    layout.setSettings(values);
    layout.snap();
    // The design's radii are measured at the page's own default corner radius, so the
    // slider scales every state from there: the card's is 46 where the page sits 22.
    const double unit = double(NotchConfig::Values {}.cornerRadius);
    EXPECT_NEAR(layout.shape().radius, 28.0 * state::kCardRadius / unit, 0.01);
    // A corner cannot eat more than half of what it rounds: the band is the bar tall.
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

TEST(IslandLayout, TheInkStaysPutWhicheverBoxTheWindowHolds){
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

TEST(IslandLayout, ACollapseStaysCentredOnEveryFrame)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Expanded);
    layout.snap();
    const double screenMiddle = 1920 / 2.0;

    // Letting the card go is a run of frames, not one step, and the room it held is
    // given back only at the end. The middle of the ink may not move across any of
    // them, or the island spends the last few frames of the close drifting to one side
    // of the notch, which is what a collapsed band looks like when it lands wrong.
    layout.setState(IslandState::Compact);
    double widestRoom = layout.box().width;
    for (int frame = 0; frame < 120 && layout.advance(1.0 / 60.0); ++frame) {
        const cutefish::ui::SizeF held {widestRoom, layout.box().height};
        for (const cutefish::ui::SizeF box : {layout.box(), held}) {
            const double inkLeft = layout.originFor(box).x + layout.inkOffsetFor(box).x;
            EXPECT_NEAR(inkLeft + layout.shape().size.width / 2.0, screenMiddle, 0.5)
                    << "frame " << frame << " over a room of " << box.width;
        }
        widestRoom = std::max(widestRoom, layout.box().width);
    }

    ASSERT_TRUE(layout.settled());
    const double left = layout.origin().x + layout.inkOffset().x;
    EXPECT_NEAR(left + layout.shape().size.width / 2.0, screenMiddle, 0.001);
    // Both edges came back the same distance, so the ears close together rather than
    // one of them arriving early.
    EXPECT_NEAR(left, 1920 - left - layout.shape().size.width, 0.001);
}

TEST(IslandLayout, AWelcomeStretchesTheBandAndStaysOnTheBarsLine)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Compact);
    layout.snap();
    const double idle = layout.shape().size.width;

    // The word goes into the band, so the band goes wider and nothing else changes:
    // still the menu bar's height, still the same corners, still the same ears.
    layout.setWelcome(true);
    run(layout, 2.0);
    ASSERT_TRUE(layout.settled());
    EXPECT_GT(layout.shape().size.width, idle);
    EXPECT_DOUBLE_EQ(layout.shape().size.width, bar::kWelcomeWidth);
    EXPECT_DOUBLE_EQ(layout.shape().size.height, bar::kHeight);
    EXPECT_DOUBLE_EQ(layout.shape().radius, bar::kInBarRadius);
    EXPECT_DOUBLE_EQ(layout.shape().shoulder, bar::kInBarShoulder);

    // And it grew from both ends at once, which is the only way a band stretching to
    // hold a word does not end up to one side of the notch it came out of.
    const double left = layout.origin().x + layout.inkOffset().x;
    EXPECT_NEAR(left, 1920 - left - layout.shape().size.width, 0.001);
    EXPECT_NEAR(left + layout.shape().size.width / 2.0, 1920 / 2.0, 0.001);

    // Letting go of the word takes the same width back the same way.
    layout.setWelcome(false);
    run(layout, 2.0);
    EXPECT_DOUBLE_EQ(layout.shape().size.width, idle);
}

TEST(IslandLayout, AWelcomeUnderACardIsOnlyEverTheBand)
{
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(IslandState::Expanded);
    layout.snap();
    const double wide = layout.shape().size.width;

    // A card is already wider than the word, and the pair has no business pushing the
    // housing about from behind it: the welcome leaves a card alone.
    layout.setWelcome(true);
    run(layout, 2.0);
    EXPECT_DOUBLE_EQ(layout.shape().size.width, wide);
    EXPECT_GT(layout.shape().size.height, bar::kHeight);
}

TEST(IslandLayout, TurningTheEarsOffHangsAPlainRectangle)
{
    NotchConfig::Values values = settings();
    values.concave = false;
    IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setSettings(values);
    layout.setState(IslandState::Compact);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().shoulder, 0.0);

    // The card too: the ears are the housing, and the housing is the same decision
    // wherever the island happens to be.
    layout.setState(IslandState::Expanded);
    layout.snap();
    EXPECT_DOUBLE_EQ(layout.shape().shoulder, 0.0);

    values.concave = true;
    layout.setSettings(values);
    layout.snap();
    EXPECT_GT(layout.shape().shoulder, 0.0);
}
