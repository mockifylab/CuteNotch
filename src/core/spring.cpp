// SPDX-License-Identifier: BSD-3-Clause

#include "core/spring.h"

#include <algorithm>
#include <cmath>

#include "core/metrics.h"

namespace cutefish::isle {

Spring::Spring(double stiffness, double damping, double value)
    : m_stiffness(stiffness)
    , m_damping(damping)
    , m_value(value)
    , m_target(value)
{
}

void Spring::setTarget(double target)
{
    m_target = target;
}

void Spring::snap(double value)
{
    m_value = value;
    m_target = value;
    m_velocity = 0;
}

void Spring::kick(double velocity)
{
    m_velocity += velocity;
}

void Spring::setRest(double distance, double speed)
{
    m_restDistance = distance;
    m_restSpeed = speed;
}

void Spring::advance(double seconds)
{
    if (settled())
        return;

    double left = std::min(seconds, motion::kMaxFrameSeconds);
    while (left > 0) {
        const double step = std::min(left, motion::kMaxStepSeconds);
        // Semi-implicit Euler: the velocity is updated first, so the energy
        // stays bounded even at the low end of the damping range.
        m_velocity += (-m_stiffness * (m_value - m_target) - m_damping * m_velocity) * step;
        m_value += m_velocity * step;
        left -= step;
    }

    if (std::abs(m_value - m_target) < m_restDistance && std::abs(m_velocity) < m_restSpeed) {
        m_value = m_target;
        m_velocity = 0;
    }
}

} // namespace cutefish::isle
