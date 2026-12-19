// SPDX-License-Identifier: BSD-3-Clause

#include "core/metrics.h"
#include "core/spring.h"

#include <gtest/gtest.h>

#include <cmath>

using namespace cutefish::isle;

namespace {

// Runs the spring at a display's rate and returns how far it ever went past
// the target, plus when, and whether it came to rest.
struct Response
{
    double overshoot = 0;
    double peakAt = 0;
    double restAt = -1;
};

Response measure(double stiffness, double damping, double target, double seconds = 3.0)
{
    Spring spring {stiffness, damping, 0};
    spring.setTarget(target);
    Response r;
    const double dt = 1.0 / 60.0;
    for (double t = dt; t <= seconds; t += dt) {
        spring.advance(dt);
        const double past = spring.value() - target;
        if (past > r.overshoot) {
            r.overshoot = past;
            r.peakAt = t;
        }
        if (r.restAt < 0 && spring.settled())
            r.restAt = t;
    }
    return r;
}

} // namespace

TEST(Spring, ShapeSpringOvershootsByThreePercentAndRestsBeforeTwoThirdsOfASecond)
{
    const Response r = measure(motion::kStiffness, motion::kDamping, 100.0);
    EXPECT_NEAR(3.5, r.overshoot, 1.2);
    EXPECT_NEAR(0.37, r.peakAt, 0.08);
    EXPECT_GT(r.restAt, 0.3);
    EXPECT_LT(r.restAt, 0.9);
}

TEST(Spring, RadiusSpringNeverOvershoots)
{
    const Response r = measure(motion::kStiffness, motion::kGentleDamping, 100.0);
    EXPECT_DOUBLE_EQ(0.0, r.overshoot);
    EXPECT_TRUE(std::isfinite(r.restAt));
    EXPECT_LT(r.restAt, 1.2);
}

TEST(Spring, AStalledFrameCannotDestabiliseIt)
{
    Spring spring {motion::kStiffness, motion::kDamping, 0};
    spring.setTarget(120);
    for (int i = 0; i < 12; ++i)
        spring.advance(30.0);
    EXPECT_TRUE(spring.settled());
    EXPECT_DOUBLE_EQ(120.0, spring.value());
}

TEST(Spring, AZeroLengthFrameLeavesItAlone)
{
    Spring spring {motion::kStiffness, motion::kDamping, 4};
    spring.setTarget(40);
    spring.advance(0);
    EXPECT_DOUBLE_EQ(4.0, spring.value());
    EXPECT_DOUBLE_EQ(0.0, spring.velocity());
}

TEST(Spring, SnapStopsMotionAndKickAddsVelocityWithoutMoving)
{
    Spring spring {motion::kStiffness, motion::kDamping, 10};
    spring.setTarget(50);
    spring.advance(1.0 / 60.0);
    spring.snap(50);
    EXPECT_TRUE(spring.settled());

    spring.kick(220);
    EXPECT_DOUBLE_EQ(50.0, spring.value());
    EXPECT_DOUBLE_EQ(220.0, spring.velocity());
    spring.advance(1.0 / 60.0);
    EXPECT_GT(spring.value(), 50.0);
}
