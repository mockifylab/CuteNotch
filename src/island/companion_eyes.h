// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <random>

namespace cutefish::isle {

// The pair the band wears while nothing else is up. This says what they do; the view
// decides what that looks like. Nothing here knows about pixels or windows, so a test
// can watch a blink come and go without either.
//
// The rule underneath all of it is that the pair is never the main thing. A card, a
// pill, or a word coming up puts them out of the way, and a machine left alone for
// five minutes puts them to sleep.
class CompanionEyes
{
public:
    struct Look
    {
        // How much of an eye is on screen: 1 whole, the design's floor at a blink's
        // bottom, and a line's worth asleep.
        double openness = 1.0;
        // Sideways in pixels, which is a glance.
        double glance = 0.0;
        // Up and down in pixels, which is the record's beat.
        double bob = 0.0;
        // Arch them instead of filling them: the pair when the pointer comes near.
        bool arched = false;
        // How much of the pair is there at all, 0 to 1.
        double alpha = 0.0;
        // A sleepy pair lets a z float off the right hand one; this is how far along.
        bool floating = false;
        double zProgress = 0.0;
    };

    CompanionEyes();

    // Whether the companion is there to be seen. Off, the pair fades and stops.
    void setEnabled(bool on);
    bool enabled() const { return m_enabled; }
    // The pointer came near the band, which is what the pair looks up at.
    void setNear(bool near);
    // The machine is playing something: the pair keeps time with it.
    void setPlaying(bool playing);
    // A pill or a card is up, so the pair steps out of the way.
    void setYielded(bool yielded);
    // The machine was used — a pointer, a key, a tap. Starts the long way down to sleep.
    void noteActivity();
    // A blink with a lean the way asked: -1 left, +1 right. Asked when the card opens and
    // when it has finished closing, so the pair is seen to notice it happening. It outranks
    // the pointer being near, which is the only way it is ever drawn at all on a hover.
    void react(int way);

    // One frame, in seconds. Says whether anything a painter cares about moved, which is
    // what lets a band nobody is looking at stop drawing itself.
    bool advance(double seconds);

    Look look() const { return m_look; }
    bool sleeping() const { return m_sleep; }

private:
    // When the next idle thing is due, and how long the one being done lasts.
    void nextIdle();
    // What the pair is doing when it is not just sitting there. A blink and a glance are
    // waited for; a react is asked for, and is the one move the pointer being near does not
    // cancel, because it is asked for by the pointer.
    enum Move {
        Still = 0,
        Blink,
        Glance,
        React,
        Hop,
        Sweep,
    };

    bool m_enabled = true;
    bool m_near = false;
    bool m_playing = false;
    bool m_yielded = false;
    bool m_sleep = false;

    double m_alpha = 0.0;
    Look m_look;

    // The idle beat: seconds since the last thing, when the next is due, and where the
    // one being done has got to.
    double m_clock = 0.0;
    double m_due = 0.0;
    double m_at = 0.0;
    double m_last = 0.0;
    // How long since the machine was touched, which is the road to sleep.
    double m_sinceUsed = 0.0;
    // What the pair is doing, and which way a glance went.
    int m_doing = Still;
    double m_where = 1.0;
    bool m_again = false; // the second blink of a double
    double m_z = 0.0;

    std::mt19937 m_random;
};

} // namespace cutefish::isle
