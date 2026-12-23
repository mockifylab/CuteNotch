// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/signal.h"
#include "core/notch_config.h"

namespace cutefish::base {
class EventLoop;
}

namespace cutefish::isle {

// What the settings application holds of the notch: the values, the two ways they
// are written, and the news that one of them moved.
//
// A running notch is asked first, because it is the one that draws the island and
// it answers with its own reasons for turning a value down. With nobody on the bus
// the same keys are written to the file the notch reads at its start, so a page on
// a machine whose island is not up still keeps what it was told rather than
// pretending to have applied it. Either way the notch's own bounds are the ones
// that decide, since they are the bounds in NotchConfig.
//
// The values are held as the text the bus carries, which is the shape every change
// announcement arrives in: one copy, whatever kind of setting it is.
class NotchSettings
{
public:
    // The settings a page of rows is made of, in the order a page shows them. How much
    // of the top edge the notch takes and how wide it opens are deliberately absent: that
    // is the island's own business, and a page that offered it would be a page that
    // resizes the screen's furniture. The corner is here, because rounding the housing is
    // how it looks rather than how much there is of it.
    static const std::vector<const char *> &switchNames();
    static const std::vector<const char *> &numberNames();
    static const std::vector<const char *> &textNames();

    // `bus` may be null, as it is with no session bus: the file is then the only
    // way in, and the page never claims the island answered.
    NotchSettings(NotchConfig &config, cutefish::base::dbus::Connection *bus);

    // Whether a notch is on the bus, which the page says outright rather than
    // leaving a row to look dead.
    bool isServing() const { return m_serving; }

    // Takes what the notch says about itself, and starts saying so back when it
    // changes. Safe to call again; the second ask only re-reads. The reply lands on
    // the loop, so the values are the file's until it does.
    void follow();

    bool boolean(const std::string &name) const;
    int integer(const std::string &name) const;
    std::string text(const std::string &name) const;

    // Writes one setting and reports what came of it through written: the name and
    // whether the notch took what it was given. A value out of bounds never is, and
    // the page rolls its control back to what `boolean` and friends still say.
    void write(const std::string &name, bool value);
    void write(const std::string &name, int value);
    void write(const std::string &name, const std::string &value);

    // The notch's reason for the write it turned down most recently, empty where it
    // has turned none down.
    const std::string &refusal() const { return m_refusal; }

    // A setting's value moved, however it moved: this write, a hand edit, or the
    // notch saying it changed.
    cutefish::base::Signal<std::string> changed;
    // Whether a notch answers on the bus changed.
    cutefish::base::Signal<> servingChanged;
    // The page is built once and then follows these, so the answer to a write is
    // said here rather than returned: the name and whether it was taken.
    cutefish::base::Signal<std::string, bool> written;

private:
    // What one key holds, as text.
    void hold(const std::string &name, std::string value);
    // Asks the running notch what it is, and starts listening for its announcements.
    void refresh();
    // What a setter the page sent answered with. `text` is the same value as the page's
    // own text, for the file to be written with when nobody answers at all.
    void settled(const std::string &name, std::string text, const cutefish::base::dbus::Reply &came);
    // The file's own answer, for a machine with no notch to ask.
    bool writeThroughFile(const std::string &name, const std::string &value);

    NotchConfig &m_config;
    cutefish::base::dbus::Connection *m_bus = nullptr;
    std::unique_ptr<cutefish::base::dbus::Proxy> m_notch;
    std::vector<cutefish::base::dbus::Match> m_watchSignals;
    cutefish::base::dbus::NameWatch m_watchName;
    std::map<std::string, std::string> m_values;
    bool m_serving = false;
    bool m_following = false;
    std::string m_refusal;
};

} // namespace cutefish::isle
