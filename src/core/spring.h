// SPDX-License-Identifier: BSD-3-Clause

#pragma once

namespace cutefish::isle {

// A unit-mass spring on one axis: acceleration is -k(x - target) - c v.
// Integrated in sub-steps so a slow frame cannot destabilise it.
class Spring
{
public:
    Spring(double stiffness, double damping, double value = 0);

    void setTarget(double target);
    // Jumps to the target and stops, for the first frame and for reduced motion.
    void snap(double value);

    // Advances by a whole frame's seconds; the caller clamps the frame length.
    void advance(double seconds);

    double value() const { return m_value; }
    double velocity() const { return m_velocity; }
    double target() const { return m_target; }
    bool settled() const { return m_value == m_target && m_velocity == 0; }

    // Adds a velocity without moving the value, for a nudge.
    void kick(double velocity);

    // Rest tolerances in the units this spring carries.
    void setRest(double distance, double speed);

private:
    double m_stiffness;
    double m_damping;
    double m_value;
    double m_target;
    double m_velocity = 0;
    double m_restDistance = 0.25;
    double m_restSpeed = 2.0;
};

} // namespace cutefish::isle
