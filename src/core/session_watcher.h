// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <vector>

#include "base/dbus.h"
#include "base/signal.h"

namespace cutefish::isle {

// The session coming back: logind says so when the screen is unlocked, and when a
// session starts under the one already running. The island answers with its welcome,
// which is the one thing it says before anyone asks it for anything.
//
// With no bus to listen on — a test, or a session without logind — nothing is watched
// and nothing is said. The island simply keeps to its band.
class SessionWatcher
{
public:
    explicit SessionWatcher(cutefish::base::dbus::Connection *bus = nullptr);

    // Starts listening. False when there is no bus, or logind would not have the
    // island's ears at all.
    bool watch();

    // The screen came back, or a session opened: whoever is listening may welcome.
    cutefish::base::Signal<> unlocked;

private:
    cutefish::base::dbus::Connection *m_bus = nullptr;
    std::vector<cutefish::base::dbus::Match> m_matches;
};

} // namespace cutefish::isle
