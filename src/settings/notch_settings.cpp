// SPDX-License-Identifier: BSD-3-Clause

#include "settings/notch_settings.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <utility>

#include "core/notch_service.h"
#include "core/update_checker.h"

namespace cutefish::isle {

namespace {

// What the notch's interface calls the writer of a setting.
std::string setterFor(const std::string &name)
{
    if (name.empty())
        return {};
    return "set" + std::string(1, char(toupper(name[0]))) + name.substr(1);
}

} // namespace

const std::vector<const char *> &NotchSettings::switchNames()
{
    static const std::vector<const char *> kNames = {"enabled", "media",  "timers",    "assistant",
                                                     "bot",     "peek",   "indicator", "shelf",
                                                     "eyes",    "concave"};
    return kNames;
}

const std::vector<const char *> &NotchSettings::numberNames()
{
    static const std::vector<const char *> kNames = {"shelfDays", "cornerRadius"};
    return kNames;
}

const std::vector<const char *> &NotchSettings::textNames()
{
    static const std::vector<const char *> kNames = {"updateRepo"};
    return kNames;
}

NotchSettings::NotchSettings(NotchConfig &config, cutefish::base::dbus::Connection *bus)
    : m_config(config)
    , m_bus(bus)
{
    // The file is what the island would draw from with nobody on the bus, so it is
    // what a row starts at; the notch's own answer, when it comes, says otherwise.
    const NotchConfig::Values &came = config.values();
    m_values["enabled"] = came.enabled ? "true" : "false";
    m_values["media"] = came.media ? "true" : "false";
    m_values["timers"] = came.timers ? "true" : "false";
    m_values["assistant"] = came.assistant ? "true" : "false";
    m_values["bot"] = came.bot ? "true" : "false";
    m_values["peek"] = came.peek ? "true" : "false";
    m_values["indicator"] = came.indicator ? "true" : "false";
    m_values["shelf"] = came.shelf ? "true" : "false";
    m_values["shelfDays"] = std::to_string(came.shelfDays);
    m_values["eyes"] = came.eyes ? "true" : "false";
    m_values["concave"] = came.concave ? "true" : "false";
    m_values["cornerRadius"] = std::to_string(came.cornerRadius);
    m_values["updateRepo"] = came.updateRepo;
    m_values["version"] = kVersion;
}

void NotchSettings::follow()
{
    if (m_following || !m_bus)
        return;
    m_following = true;
    m_notch = std::make_unique<cutefish::base::dbus::Proxy>(m_bus, NotchService::kService,
                                                      NotchService::kPath, NotchService::kService);
    m_notch->setTimeout(std::chrono::seconds(2));

    // Every setting has its own announcement, which is how a change the notch made for a
    // reason outside this page — a hand edit of the file, the menu bar's height — reaches
    // the row it belongs to. A subscription lives as long as its handle, so the ones this
    // page wants are kept here.
    for (const char *name : switchNames())
        m_watchSignals.push_back(m_notch->onSignal(
                std::string(name) + "Changed", [this, name](const cutefish::base::dbus::Message &came) {
                    std::string value;
                    if (came.read(value))
                        hold(name, value);
                }));
    for (const char *name : numberNames())
        m_watchSignals.push_back(m_notch->onSignal(
                std::string(name) + "Changed", [this, name](const cutefish::base::dbus::Message &came) {
                    std::string value;
                    if (came.read(value))
                        hold(name, value);
                }));
    for (const char *name : textNames())
        m_watchSignals.push_back(m_notch->onSignal(
                std::string(name) + "Changed", [this, name](const cutefish::base::dbus::Message &came) {
                    std::string value;
                    if (came.read(value))
                        hold(name, value);
                }));
    m_watchSignals.push_back(m_notch->onSignal("heightChanged",
                                               [this](const cutefish::base::dbus::Message &came) {
                                                   std::string value;
                                                   if (came.read(value))
                                                       hold("height", value);
                                               }));

    // A notch started after this page was opened is followed without the page being
    // reopened, and one that went is said to have gone.
    m_watchName = m_bus->watchName(NotchService::kService, [this](const std::string &owner) {
        const bool serving = !owner.empty();
        if (serving == m_serving)
            return;
        m_serving = serving;
        if (m_serving)
            refresh();
        servingChanged.emit();
    });
}

void NotchSettings::refresh()
{
    if (!m_notch)
        return;
    // A call in flight is kept by the bus itself until it is answered; the handle only
    // says how to cancel it, and this page never does.
    [[maybe_unused]] const auto all = m_notch->getAllAsync([this](const cutefish::base::dbus::Reply &came) {
        const std::optional<cutefish::base::dbus::VariantMap> all = came.value<cutefish::base::dbus::VariantMap>();
        if (!all)
            return;
        for (const auto &[name, value]: *all) {
            // The notch answers each setting in its own kind, and the change signals
            // carry text, so the two are kept in one shape here: whatever arrives
            // becomes what a row reads back.
            if (const std::optional<bool> bit = value.get<bool>())
                hold(name, *bit ? "true" : "false");
            else if (const std::optional<int32_t> number = value.get<int32_t>())
                hold(name, std::to_string(*number));
            else if (const std::optional<std::string> word = value.get<std::string>())
                hold(name, *word);
        }
    });
}

bool NotchSettings::boolean(const std::string &name) const
{
    const auto value = m_values.find(name);
    return value != m_values.end() && value->second == "true";
}

int NotchSettings::integer(const std::string &name) const
{
    const auto value = m_values.find(name);
    if (value == m_values.end())
        return 0;
    try {
        return std::stoi(value->second);
    } catch (const std::exception &) {
        return 0;
    }
}

std::string NotchSettings::text(const std::string &name) const
{
    const auto value = m_values.find(name);
    return value == m_values.end() ? std::string() : value->second;
}

void NotchSettings::hold(const std::string &name, std::string value)
{
    const auto held = m_values.find(name);
    if (held != m_values.end() && held->second == value)
        return;
    m_values[name] = std::move(value);
    changed.emit(name);
}

void NotchSettings::write(const std::string &name, bool value)
{
    if (m_serving) {
        [[maybe_unused]] const auto awaited = m_notch->callAsync(
                setterFor(name),
                [this, name, text = value ? "true" : "false"](const cutefish::base::dbus::Reply &came) {
                    settled(name, text, came);
                },
                value);
        return;
    }
    const bool took = writeThroughFile(name, value ? "true" : "false");
    if (took)
        hold(name, value ? "true" : "false");
    written.emit(name, took);
}

void NotchSettings::write(const std::string &name, int value)
{
    if (m_serving) {
        [[maybe_unused]] const auto awaited = m_notch->callAsync(
                setterFor(name),
                [this, name, text = std::to_string(value)](const cutefish::base::dbus::Reply &came) {
                    settled(name, text, came);
                },
                int32_t(value));
        return;
    }
    const bool took = writeThroughFile(name, std::to_string(value));
    if (took)
        hold(name, std::to_string(value));
    written.emit(name, took);
}

void NotchSettings::write(const std::string &name, const std::string &value)
{
    if (m_serving) {
        [[maybe_unused]] const auto awaited = m_notch->callAsync(
                setterFor(name),
                [this, name, value](const cutefish::base::dbus::Reply &came) { settled(name, value, came); },
                value);
        return;
    }
    const bool took = writeThroughFile(name, value);
    if (took)
        hold(name, value);
    written.emit(name, took);
}

void NotchSettings::settled(const std::string &name, std::string text,
                            const cutefish::base::dbus::Reply &came)
{
    if (came)
        // The notch took it and says so on its own; the row is left where the user put
        // it until that announcement lands.
        return written.emit(name, true);
    m_refusal = came.error().message;
    // A notch that refused keeps its own value, which is what the row goes back to. One
    // that cannot be reached at all is worth the file's answer instead: the island reads
    // the file when it starts, so the choice is not lost.
    const bool unheard = came.error().name != NotchService::kRejected;
    const bool took = unheard && writeThroughFile(name, text);
    if (took)
        hold(name, std::move(text));
    written.emit(name, took);
}

bool NotchSettings::writeThroughFile(const std::string &name, const std::string &value)
{
    // The config's own setters, reached by name, so the bounds stay the notch's and
    // this page cannot hold what the island would not draw.
    if (name == "enabled")
        return !m_config.setEnabled(value == "true");
    if (name == "media")
        return !m_config.setMedia(value == "true");
    if (name == "timers")
        return !m_config.setTimers(value == "true");
    if (name == "assistant")
        return !m_config.setAssistant(value == "true");
    if (name == "bot")
        return !m_config.setBot(value == "true");
    if (name == "peek")
        return !m_config.setPeek(value == "true");
    if (name == "indicator")
        return !m_config.setIndicator(value == "true");
    if (name == "shelf")
        return !m_config.setShelf(value == "true");
    if (name == "shelfDays")
        return !m_config.setShelfDays(std::atoi(value.c_str()));
    if (name == "updateRepo")
        return !m_config.setUpdateRepo(value);
    return false;
}

} // namespace cutefish::isle
