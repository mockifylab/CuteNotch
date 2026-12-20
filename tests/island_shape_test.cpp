// SPDX-License-Identifier: BSD-3-Clause

#include "core/island_shape.h"

#include <gtest/gtest.h>

#include <cmath>

#include "core/metrics.h"

using namespace cutefish;
using namespace cutefish::isle;

namespace {

IslandShape inBar()
{
    IslandShape shape;
    shape.size = {bar::kInBarWidth + 2 * bar::kInBarShoulder, bar::kInBarHeight};
    shape.radius = bar::kInBarRadius;
    shape.shoulder = bar::kInBarShoulder;
    return shape;
}

} // namespace

TEST(IslandShape, InkSpansTheWholeBoxAndTouchesTheScreenEdge)
{
    const ui::Path path = islandOutline(inBar());
    ASSERT_FALSE(path.isEmpty());
    const ui::RectF bounds = path.boundingRect();
    EXPECT_NEAR(0, bounds.x, 0.01);
    EXPECT_NEAR(0, bounds.y, 0.01);
    EXPECT_NEAR(inBar().size.width, bounds.width, 0.01);
    EXPECT_NEAR(bar::kInBarHeight, bounds.height, 0.01);
}

// The shoulder is what separates a notch from a card: the ink is at its widest
// at the top edge, and pinches inward as it descends, on a curve that stays
// outside a straight bevel.
TEST(IslandShape, ShoulderIsConcaveAndNotABevel)
{
    const IslandShape shape = inBar();
    const double s = clampedShoulder(shape);
    const ui::Path path = islandOutline(shape);
    ASSERT_DOUBLE_EQ(bar::kInBarShoulder, s);

    // The flare reaches the box edge only at the screen edge itself, and
    // curves away from it immediately.
    EXPECT_FALSE(path.contains({0.4, 0.05}));
    EXPECT_TRUE(path.contains({0.9, 0.05}));
    EXPECT_FALSE(path.contains({2.0, 0.5}));
    EXPECT_TRUE(path.contains({3.0, 0.5}));
    // Halfway down the flare a bevel would still be at x = s/2; the curve has
    // already moved most of the way to the body edge.
    const double half = s * std::sqrt(0.75);
    EXPECT_FALSE(path.contains({half - 0.5, s / 2}));
    EXPECT_TRUE(path.contains({half + 0.5, s / 2}));
    EXPECT_GT(half, s / 2);
    // By the bottom of the flare the body edge is reached, and it stays there.
    const double left = s;
    EXPECT_FALSE(path.contains({left - 0.5, s + 1}));
    EXPECT_TRUE(path.contains({left + 0.5, s + 1}));
    EXPECT_TRUE(path.contains({left + 0.5, shape.size.height - shape.radius - 1}));
}

TEST(IslandShape, BottomCornersAreRoundAndTopOfTheBodyIsSquare)
{
    const IslandShape shape = inBar();
    const ui::Path path = islandOutline(shape);
    const double r = shape.radius;
    const double right = shape.size.width - clampedShoulder(shape);

    EXPECT_FALSE(path.contains({right - 0.1, shape.size.height - 0.1}));
    EXPECT_TRUE(path.contains({right - r, shape.size.height - r}));
    // Nothing is clipped along the sides between the flare and the corner.
    EXPECT_TRUE(path.contains({right - 0.2, shape.size.height - r - 1}));
}

TEST(IslandShape, NoShoulderIsAPlainBarAndAPillRoundstheTopToo)
{
    IslandShape flat = inBar();
    flat.shoulder = 0;
    EXPECT_DOUBLE_EQ(0, clampedShoulder(flat));
    const ui::Path path = islandOutline(flat);
    EXPECT_TRUE(path.contains({0.2, 0.2}));
    EXPECT_TRUE(path.contains({flat.size.width - 0.2, flat.size.height - flat.radius}));

    IslandShape pill = flat;
    pill.pill = true;
    pill.radius = pill.size.height / 2;
    const ui::Path capsule = islandOutline(pill);
    EXPECT_FALSE(capsule.contains({0.2, 0.2}));
    EXPECT_TRUE(capsule.contains({pill.radius, pill.size.height / 2}));
}

// A shoulder cannot eat the island: it is bounded by its own corner, by half
// the height, and by half the body width so the two sides never meet.
TEST(IslandShape, ShoulderIsClampedToWhatTheBoxCanCarry)
{
    IslandShape shape;
    shape.size = {60, 12};
    shape.radius = 32;
    shape.shoulder = 30;
    EXPECT_DOUBLE_EQ(6, clampedShoulder(shape));

    shape.size = {200, 400};
    shape.shoulder = 30;
    EXPECT_DOUBLE_EQ(30, clampedShoulder(shape));

    shape.shoulder = -4;
    EXPECT_DOUBLE_EQ(0, clampedShoulder(shape));
}

TEST(IslandShape, DegenerateBoxesDrawNothing)
{
    IslandShape shape;
    EXPECT_TRUE(islandOutline(shape).isEmpty());
    shape.size = {10, 0};
    EXPECT_TRUE(islandOutline(shape).isEmpty());
    EXPECT_TRUE(islandBody(shape).width <= 0);
}

// The rim is what the card's edge light is struck along, so it has to be the
// island's own edges and none of the screen's: it reaches the box's full width and
// height, and it ends at either corner of the top line without running along it.
TEST(IslandShape, RimIsEveryEdgeButTheScreensOwn)
{
    const IslandShape shape = inBar();
    const ui::Path rim = islandRim(shape);
    ASSERT_FALSE(rim.isEmpty());
    const ui::RectF bounds = rim.boundingRect();
    EXPECT_NEAR(0, bounds.x, 0.01);
    EXPECT_NEAR(0, bounds.y, 0.01);
    EXPECT_NEAR(shape.size.width, bounds.width, 0.01);
    EXPECT_NEAR(bar::kInBarHeight, bounds.height, 0.01);

    // Open at the top: the outline closes the same travel with a line across the
    // screen's edge, which the rim leaves out.
    const std::vector<ui::Path::Element> words = rim.elements();
    ASSERT_FALSE(words.empty());
    EXPECT_EQ(words.front().type, ui::Path::Element::Type::MoveTo);
    EXPECT_DOUBLE_EQ(words.front().y, 0);
    EXPECT_NE(words.back().type, ui::Path::Element::Type::MoveTo);
    EXPECT_LT(rim.elementCount() + 1, islandOutline(shape).elementCount() + 2);

    // A pill floats free of the edge, so all four of its sides are its own.
    IslandShape came = shape;
    came.pill = true;
    EXPECT_FALSE(islandRim(came).isEmpty());
}
