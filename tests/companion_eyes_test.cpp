// SPDX-License-Identifier: BSD-3-Clause

#include "island/companion_eyes.h"

#include <cmath>

#include "core/metrics.h"
#include <gtest/gtest.h>

namespace cutefish::isle {

namespace {

// The band's own clock, which is the one the island asks the pair to move on.
constexpr double kBeat = 1.0 / 30.0;

// Frames of a band's own clock, for the way the island actually moves the pair.
void run(CompanionEyes &eyes, double seconds)
{
    const int frames = int(seconds / kBeat);
    for (int frame = 0; frame < frames; ++frame)
        eyes.advance(kBeat);
}

} // namespace

TEST(CompanionEyes, APairTurnedOffFadesOutOfTheWay)
{
    CompanionEyes eyes;
    run(eyes, 1.0);
    ASSERT_GT(eyes.look().alpha, 0.9);

    eyes.setYielded(true);
    eyes.advance(kBeat);
    EXPECT_LT(eyes.look().alpha, 1.0);

    // The design's 150 ms, and the pair is gone rather than merely dim.
    run(eyes, companion::kYieldSeconds + kBeat);
    EXPECT_DOUBLE_EQ(eyes.look().alpha, 0.0);
    EXPECT_FALSE(eyes.advance(kBeat));
}

TEST(CompanionEyes, APairComingBackTakesTheSameClock)
{
    CompanionEyes eyes;
    eyes.setYielded(true);
    run(eyes, 1.0);
    ASSERT_DOUBLE_EQ(eyes.look().alpha, 0.0);

    eyes.setYielded(false);
    run(eyes, companion::kYieldSeconds + kBeat);
    EXPECT_DOUBLE_EQ(eyes.look().alpha, 1.0);
}

TEST(CompanionEyes, ALeftAlonePairBlinksAndGlancesWithinItsOwnBounds)
{
    CompanionEyes eyes;
    run(eyes, 1.0);

    bool sawBlink = false;
    bool sawGlance = false;
    for (int frame = 0; frame < int(60.0 / kBeat); ++frame) {
        eyes.advance(kBeat);
        const CompanionEyes::Look look = eyes.look();
        // The floor keeps a shut eye a lid rather than a gap in the band.
        EXPECT_GE(look.openness, companion::kBlinkFloor - 0.001);
        EXPECT_LE(look.openness, 1.0 + 0.001);
        EXPECT_LE(std::abs(look.glance), companion::kGlanceMost + 0.001);
        EXPECT_LE(std::abs(look.bob), 1.5 + 0.001);
        sawBlink = sawBlink || look.openness < 0.9;
        sawGlance = sawGlance || std::abs(look.glance) > 0.1;
    }

    // Something has to happen: the idle wait is at most nine seconds, and a minute is
    // six of them. Whether it was a blink or a glance is the pair's own choice.
    EXPECT_TRUE(sawBlink || sawGlance);
}

TEST(CompanionEyes, APairWithThePointerNearThemLooksUp)
{
    CompanionEyes eyes;
    run(eyes, 1.0);
    eyes.setNear(true);
    eyes.advance(kBeat);
    EXPECT_TRUE(eyes.look().arched);
    EXPECT_DOUBLE_EQ(eyes.look().openness, 1.0);

    eyes.setNear(false);
    // Not arched any more, and the glance a near-miss let go of does not come back.
    for (int frame = 0; frame < 40; ++frame)
        eyes.advance(kBeat);
    EXPECT_FALSE(eyes.look().arched);
    EXPECT_LT(std::abs(eyes.look().glance), 0.2);
}

TEST(CompanionEyes, AMachineLeftAlonePutsThePairToSleep)
{
    CompanionEyes eyes;
    run(eyes, 1.0);
    EXPECT_FALSE(eyes.sleeping());

    run(eyes, companion::kAfkSeconds + 2 * kBeat);
    ASSERT_TRUE(eyes.sleeping());
    EXPECT_LT(eyes.look().openness, 0.2);
    EXPECT_TRUE(eyes.look().floating);

    // The z cycles rather than running away, so a sleeping band costs the same forever.
    const double first = eyes.look().zProgress;
    run(eyes, companion::kZSeconds * 2.0 + kBeat);
    EXPECT_GE(eyes.look().zProgress, 0.0);
    EXPECT_LE(eyes.look().zProgress, 1.0);
    EXPECT_NE(first, eyes.look().zProgress);

    eyes.noteActivity();
    run(eyes, 2 * kBeat);
    EXPECT_FALSE(eyes.sleeping());
    EXPECT_FALSE(eyes.look().floating);
}

TEST(CompanionEyes, APlayingRecordGivesThePairSomethingToDanceTo)
{
    CompanionEyes eyes;
    run(eyes, 1.0);
    eyes.setPlaying(true);

    double farthest = 0;
    for (int frame = 0; frame < int(2.0 / kBeat); ++frame) {
        eyes.advance(kBeat);
        farthest = std::max(farthest, std::abs(eyes.look().bob));
    }
    EXPECT_GT(farthest, 0.5);

    // Stopping the record settles them again rather than leaving them mid-step.
    eyes.setPlaying(false);
    run(eyes, 1.0);
    EXPECT_LT(std::abs(eyes.look().bob), 0.02);
}

} // namespace cutefish::isle
