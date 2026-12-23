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
        EXPECT_LE(std::abs(look.bob), companion::kHopMost + 0.001);
        sawBlink = sawBlink || look.openness < 0.9;
        sawGlance = sawGlance || std::abs(look.glance) > 0.1;
    }

    // Something has to happen: the idle wait is at most a few seconds, and a minute is many
    // of them. Whether it was a blink or a glance is the pair's own choice.
    EXPECT_TRUE(sawBlink || sawGlance);
}

// The band is on screen for seconds at a time and looked at for fractions of them. A pair
// that moves every nine seconds is a pair that never moves as far as anyone watching is
// concerned, so the beat is held short on purpose.
TEST(CompanionEyes, TheIdleBeatIsShortEnoughToBeSeen)
{
    EXPECT_LE(companion::kIdleMost, 4.0);
    EXPECT_GT(companion::kIdleLeast, 0.5);

    CompanionEyes eyes;
    run(eyes, 1.0);
    int sawSomething = 0;
    const int span = int((companion::kIdleMost + 2 * companion::kReactSeconds) / kBeat);
    for (int round = 0; round < 12; ++round) {
        bool moved = false;
        for (int frame = 0; frame < span; ++frame) {
            eyes.advance(kBeat);
            const CompanionEyes::Look look = eyes.look();
            moved = moved || look.openness < 0.9 || std::abs(look.glance) > 0.1
                    || std::abs(look.bob) > 0.1;
        }
        sawSomething += moved ? 1 : 0;
    }
    // Twelve waits of at most a few seconds each: a pair that did nothing in any of them is
    // a pair that stopped being animated.
    EXPECT_GE(sawSomething, 10);
}

// Asked the way a card went, the pair blinks and leans that way — and it does it with the
// pointer on the band, which is exactly when it is asked and the only way it is ever seen.
TEST(CompanionEyes, APairAskedToReactBlinksTheWayItWasTold)
{
    CompanionEyes eyes;
    run(eyes, 1.0);
    eyes.setNear(true);
    run(eyes, 0.2);
    ASSERT_TRUE(eyes.look().arched);

    eyes.react(-1);
    bool shut = false;
    double furthest = 0;
    for (int frame = 0; frame < int(companion::kReactSeconds / kBeat) + 1; ++frame) {
        eyes.advance(kBeat);
        const CompanionEyes::Look look = eyes.look();
        shut = shut || look.openness < 0.5;
        furthest = std::min(furthest, look.glance);
        EXPECT_FALSE(look.arched);
    }
    EXPECT_TRUE(shut);
    // The lean went left, and by a glance's worth rather than a nudge.
    EXPECT_LT(furthest, -1.0);

    // And it is let go of: the pair is back to whole and centred when it is over.
    run(eyes, 1.0);
    EXPECT_DOUBLE_EQ(eyes.look().openness, 1.0);
    EXPECT_LT(std::abs(eyes.look().glance), 0.001);

    // The other way round for the other direction.
    eyes.react(1);
    double right = 0;
    for (int frame = 0; frame < int(companion::kReactSeconds / kBeat) + 1; ++frame) {
        eyes.advance(kBeat);
        right = std::max(right, eyes.look().glance);
    }
    EXPECT_GT(right, 1.0);
}

// A pair that has been put to sleep does not react: a lid that is already down has nowhere
// to close to, and a z floating over a blink is not what the design asks for.
TEST(CompanionEyes, ASleepyPairIsNotWokenByAReact)
{
    CompanionEyes eyes;
    run(eyes, companion::kAfkSeconds + 2 * kBeat);
    ASSERT_TRUE(eyes.sleeping());
    const double asleep = eyes.look().openness;

    eyes.react(1);
    run(eyes, companion::kReactSeconds);
    EXPECT_DOUBLE_EQ(eyes.look().openness, asleep);
    EXPECT_DOUBLE_EQ(eyes.look().glance, 0.0);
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
    // Not arched any more, and the glance a near-miss let go of does not come back. Shorter
    // than the idle beat's least wait on purpose: this is about the look the pointer cancelled,
    // not about whatever the pair decides to do next.
    for (int frame = 0; frame < int(0.6 / kBeat); ++frame)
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

// Asleep is not switched off. The island cannot see the keyboard, only the pointer that comes
// near its own band, so a pair left asleep for the good of an afternoon still has to be seen to
// be alive — and still has to read as asleep rather than as awake.
TEST(CompanionEyes, ASleepingPairStirsNowAndThen)
{
    CompanionEyes eyes;
    run(eyes, companion::kAfkSeconds + 2 * kBeat);
    ASSERT_TRUE(eyes.sleeping());

    int lifted = 0;
    int flat = 0;
    double highest = 0.0;
    for (int frame = 0; frame < int(2.5 * companion::kDozeSeconds / kBeat); ++frame) {
        eyes.advance(kBeat);
        const double open = eyes.look().openness;
        highest = std::max(highest, open);
        lifted = lifted || open > 0.6;
        flat += open < 0.2 ? 1 : 0;
    }
    EXPECT_TRUE(lifted) << "the pair lay perfectly still for two and a half doze turns";
    EXPECT_LE(highest, 1.0);
    EXPECT_GE(flat, int(2.5 * companion::kDozeSeconds / kBeat) * 8 / 10)
            << "a sleeping pair that is open half the time is not sleeping";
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
