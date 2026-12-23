// SPDX-License-Identifier: BSD-3-Clause

#include "island/companion_eyes.h"

#include <algorithm>
#include <cmath>

#include "core/metrics.h"

namespace cutefish::isle {

namespace {

// The easing a glance lands with: out fast, then a long way to go that takes no time at
// all. A linear glance reads as a wobble; this reads as the pair deciding.
double outCubic(double at)
{
    const double left = 1.0 - std::clamp(at, 0.0, 1.0);
    return 1.0 - left * left * left;
}

} // namespace

CompanionEyes::CompanionEyes()
    : m_random(std::random_device {}())
{
    nextIdle();
}

void CompanionEyes::setEnabled(bool on)
{
    m_enabled = on;
}

void CompanionEyes::setNear(bool near)
{
    if (m_near == near)
        return;
    m_near = near;
    noteActivity();
}

void CompanionEyes::setPlaying(bool playing)
{
    m_playing = playing;
}

void CompanionEyes::setYielded(bool yielded)
{
    m_yielded = yielded;
}

void CompanionEyes::noteActivity()
{
    m_sinceUsed = 0.0;
}

void CompanionEyes::nextIdle()
{
    std::uniform_real_distribution<double> wait(companion::kIdleLeast, companion::kIdleMost);
    m_due = wait(m_random);
    m_clock = 0.0;
}

bool CompanionEyes::advance(double seconds)
{
    const Look before = m_look;
    const double beforeAlpha = m_alpha;

    // Out of the way comes first: a card that arrived mid-blink still takes the pair with
    // it, and they come back on the same clock.
    const double owed = m_enabled && !m_yielded ? 1.0 : 0.0;
    if (m_alpha != owed) {
        const double step = seconds / companion::kYieldSeconds;
        m_alpha = owed > m_alpha ? std::min(owed, m_alpha + step)
                                 : std::max(owed, m_alpha - step);
    }
    m_look.alpha = m_alpha;

    m_sinceUsed += seconds;
    const bool off = m_sinceUsed >= companion::kAfkSeconds;
    if (off != m_sleep) {
        m_sleep = off;
        m_z = 0.0;
        m_clock = 0.0;
        nextIdle();
    }

    if (m_sleep) {
        // Flat, and the z going up and away on its own clock.
        m_z += seconds;
        if (m_z > companion::kZSeconds)
            m_z = 0.0;
        m_look.openness = 0.14;
        m_look.arched = false;
        m_look.glance = 0.0;
        m_look.bob = 0.0;
        m_look.floating = m_alpha > 0.5;
        m_look.zProgress = m_z / companion::kZSeconds;
        m_last = seconds;
        return std::abs(before.openness - m_look.openness) > 0.001
                || std::abs(before.alpha - m_look.alpha) > 0.001 || before.floating != m_look.floating
                || std::abs(before.zProgress - m_look.zProgress) > 0.001;
    }
    m_look.floating = false;
    m_look.arched = m_near;

    // The record's beat, which the pair ride rather than keep time to on their own.
    if (m_playing && !m_near) {
        m_clock += seconds;
        m_look.bob = std::sin(m_clock * 2.0 * M_PI * 1.9) * 1.5;
    } else {
        m_look.bob += (0.0 - m_look.bob) * std::min(1.0, seconds * 8.0);
    }

    // The pointer near the band is the pair looking up: no blinking over that, and the
    // glance is let go of rather than finished.
    if (m_near) {
        m_look.glance += (0.0 - m_look.glance) * std::min(1.0, seconds * 10.0);
        m_look.openness = 1.0;
        m_doing = 0;
        m_at = 0.0;
        nextIdle();
        m_last = seconds;
    } else if (m_doing == 1) {
        // A blink: whole, to the floor, whole again, over the design's 130 ms.
        m_at += seconds;
        const double at = m_at / companion::kBlinkSeconds;
        if (at >= 1.0) {
            if (m_again) {
                m_again = false;
                m_at = 0.0;
            } else {
                m_doing = 0;
                m_at = 0.0;
                nextIdle();
            }
            m_look.openness = 1.0;
        } else {
            // The cosine closes and opens the eye in one move, and the floor keeps the
            // lid off the bottom of the band so a blink is a blink rather than a gap.
            m_look.openness = std::max(companion::kBlinkFloor, std::abs(std::cos(M_PI * at)));
        }
    } else if (m_doing == 2) {
        // A glance: out, held, back. The pair looks at something and then not at it.
        m_at += seconds;
        const double away = companion::kGlanceSeconds;
        const double hold = away + companion::kGlanceHold;
        if (m_at <= away) {
            m_look.glance = m_where * companion::kGlanceMost * outCubic(m_at / away);
        } else if (m_at <= hold) {
            m_look.glance = m_where * companion::kGlanceMost;
        } else if (m_at <= hold + away) {
            m_look.glance = m_where * companion::kGlanceMost * (1.0 - outCubic((m_at - hold) / away));
        } else {
            m_doing = 0;
            m_at = 0.0;
            m_look.glance = 0.0;
            nextIdle();
        }
    } else {
        m_look.openness = 1.0;
        m_clock += seconds;
        if (m_clock >= m_due) {
            std::uniform_int_distribution<int> which(0, 9);
            const int picked = which(m_random);
            m_at = 0.0;
            if (picked < 6) {
                m_doing = 1;
                // Two in a row a fifth of the time: it is the more human of the two.
                m_again = picked == 5;
            } else {
                m_doing = 2;
                std::uniform_real_distribution<double> howFar(companion::kGlanceLeast,
                                                              companion::kGlanceMost);
                std::uniform_real_distribution<double> side(0.0, 1.0);
                // The distance is folded into the unit the view scales by, so a glance
                // keeps its size against the eye rather than the screen.
                m_where = (side(m_random) < 0.5 ? -1.0 : 1.0) * howFar(m_random)
                        / companion::kGlanceMost;
            }
        }
    }
    m_last = seconds;

    return std::abs(before.openness - m_look.openness) > 0.001
            || std::abs(before.glance - m_look.glance) > 0.001
            || std::abs(before.bob - m_look.bob) > 0.001
            || std::abs(before.alpha - m_look.alpha) > 0.001 || before.arched != m_look.arched
            || before.floating != m_look.floating
            || std::abs(before.zProgress - m_look.zProgress) > 0.001
            || std::abs(beforeAlpha - m_alpha) > 0.001;
}

} // namespace cutefish::isle
