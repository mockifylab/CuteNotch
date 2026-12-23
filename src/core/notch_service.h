// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "base/dbus.h"
#include "base/signal.h"
#include "core/metrics.h"
#include "core/notch_config.h"

namespace cutefish::isle {

// The notch's half of what the settings window speaks: the bus name
// org.cutefish.Notch1, one object at /org/cutefish/Notch1, whose interface is
// the name itself. Each setting there is a property of its own name and a
// setter of "set" before it, and a setter the value does not fit answers with
// an error, which is what makes the window roll its control back. When a value
// moves the object sends <name>Changed with the new value as text, so a page
// open at the time follows it without asking again.
//
// The height is not a setting: it is the menu bar's own, which the island draws
// to, so it is a property to read and nothing to write.
class NotchService
{
public:
    static constexpr const char *kService = "org.cutefish.Notch1";
    static constexpr const char *kPath = "/org/cutefish/Notch1";
    // What a setter answers with when the value is not its setting's to hold.
    static constexpr const char *kRejected = "org.cutefish.Notch1.Rejected";

    // The bus may be null, as it is with no session bus to reach: nothing is
    // served then, and the notch draws from the settings file all the same.
    NotchService(NotchConfig &config, cutefish::base::dbus::Connection *bus);
    ~NotchService();

    NotchService(const NotchService &) = delete;
    NotchService &operator=(const NotchService &) = delete;

    // Takes the name and exports the object. False when another notch already
    // owns it or there is no bus, which is how a second instance leaves the
    // running one alone.
    bool serve();
    void stop();
    bool isServing() const { return m_object != nullptr; }

    // The band the island keeps, which is the menu bar's height. Says so on the
    // bus, where the settings page reads it out.
    void setMenuBarHeight(int height);
    int menuBarHeight() const { return m_height; }

    // What the notch does when something outside it asks, rather than a setting:
    // the card's own page is opened, and a check for a newer island is started.
    // The window answers them; with nobody to answer, asking simply fails.
    std::function<void()> onOpenSettings;
    std::function<bool()> onCheckUpdates;
    // The welcome, asked for from outside: what the lock screen's own unlock does on the
    // bus, and what a test can do without one.
    std::function<void()> onWelcome;

private:
    // One setting, in the three places it appears: the property, the setter, and
    // the text the change signal carries.
    void addSwitch(const std::string &name, std::function<bool()> read,
                   std::optional<std::string> (NotchConfig::*apply)(bool));
    void addInteger(const std::string &name, std::function<int()> read,
                    std::optional<std::string> (NotchConfig::*apply)(int));
    void addText(const std::string &name, std::function<std::string()> read,
                 std::optional<std::string> (NotchConfig::*apply)(const std::string &));
    void addMembers();

    // Says that one setting moved, however it moved.
    void announce(const std::string &name);
    void refuse(cutefish::base::dbus::MethodCall &call, const std::string &reason) const;

    NotchConfig &m_config;
    cutefish::base::dbus::Connection *m_bus = nullptr;
    std::unique_ptr<cutefish::base::dbus::Object> m_object;
    cutefish::base::Subscription m_follow;
    std::map<std::string, std::function<std::string()>> m_texts;
    int m_height = int(bar::kHeight);
};

} // namespace cutefish::isle
