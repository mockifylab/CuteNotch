// SPDX-License-Identifier: BSD-3-Clause

#include "core/session_watcher.h"

#include <algorithm>

#include "base/logging.h"

namespace cutefish::isle {

namespace {

cutefish::base::LogCategory cfSession("cutefish.isle-notch");

constexpr const char *kLogin = "org.freedesktop.login1";

} // namespace

SessionWatcher::SessionWatcher(cutefish::base::dbus::Connection *bus)
    : m_bus(bus)
{
}

bool SessionWatcher::watch()
{
    if (!m_bus)
        return false;

    // The session's own Unlock, wherever the session happens to be under /org/
    // freedesktop/login1, and a session starting. Both mean the same thing to the
    // island: somebody is back at this machine.
    const auto back = [this](const cutefish::base::dbus::Message &) { unlocked.emit(); };
    m_matches.push_back(
            m_bus->subscribe({kLogin, {}, {}, "org.freedesktop.login1.Session", "Unlock", {}}, back));
    m_matches.push_back(
            m_bus->subscribe({kLogin, {}, {}, "org.freedesktop.login1.Manager", "SessionNew", {}}, back));

    const bool heard = std::any_of(m_matches.begin(), m_matches.end(),
                                   [](const cutefish::base::dbus::Match &one) { return !one.isNull(); });
    if (!heard) {
        CF_INFO(cfSession) << "logind has no session signals for the island to listen for";
    }
    return heard;
}

} // namespace cutefish::isle
