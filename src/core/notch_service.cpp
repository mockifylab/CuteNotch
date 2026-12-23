// SPDX-License-Identifier: BSD-3-Clause

#include "core/notch_service.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "base/logging.h"
#include "core/update_checker.h"

namespace cutefish::isle {

namespace {

cutefish::base::LogCategory cfService("cutefish.isle-notch");

std::string setterFor(const std::string &name)
{
    return "set" + std::string(1, char(toupper(name[0]))) + name.substr(1);
}

} // namespace

NotchService::NotchService(NotchConfig &config, cutefish::base::dbus::Connection *bus)
    : m_config(config)
    , m_bus(bus)
{
}

NotchService::~NotchService()
{
    stop();
}

bool NotchService::serve()
{
    if (!m_bus)
        return false;
    if (isServing())
        return true;
    // A second notch, which is what happens when the autostart entry runs and
    // the user starts one too: it leaves the running one alone.
    if (!m_bus->requestName(kService)) {
        // Said plainly rather than as a fault: a second notch finding the name taken is
        // what the autostart entry and a launcher click both rely on.
        CF_INFO(cfService) << "another notch already holds " << kService;
        return false;
    }
    m_object = std::make_unique<cutefish::base::dbus::Object>(m_bus, kPath, kService);
    addMembers();
    m_object->publish();
    m_follow = m_config.changed.connect([this](std::string name) { announce(name); });
    return true;
}

void NotchService::stop()
{
    m_follow.reset();
    m_object.reset();
    m_texts.clear();
    if (m_bus)
        m_bus->releaseName(kService);
}

void NotchService::addSwitch(const std::string &name, std::function<bool()> read,
                             std::optional<std::string> (NotchConfig::*apply)(bool))
{
    m_object->addProperty(name, read);
    m_object->addMethod(
            setterFor(name), cutefish::base::dbus::signatureOf<bool>(), std::string(),
            [this, name, apply](cutefish::base::dbus::MethodCall &call) {
                bool value = false;
                if (!call.read(value))
                    return refuse(call, name + " is true or false");
                if (const std::optional<std::string> why = (m_config.*apply)(value))
                    return refuse(call, *why);
                call.reply();
            });
    m_object->addSignal(name + "Changed", cutefish::base::dbus::signatureOf<std::string>());
    m_texts[name] = [read = std::move(read)] { return read() ? "true" : "false"; };
}

void NotchService::addInteger(const std::string &name, std::function<int()> read,
                              std::optional<std::string> (NotchConfig::*apply)(int))
{
    m_object->addProperty(name, [read] { return int32_t(read()); });
    m_object->addMethod(
            setterFor(name), cutefish::base::dbus::signatureOf<int32_t>(), std::string(),
            [this, name, apply](cutefish::base::dbus::MethodCall &call) {
                int32_t value = 0;
                if (!call.read(value))
                    return refuse(call, name + " is a whole number");
                if (const std::optional<std::string> why = (m_config.*apply)(int(value)))
                    return refuse(call, *why);
                call.reply();
            });
    m_object->addSignal(name + "Changed", cutefish::base::dbus::signatureOf<std::string>());
    m_texts[name] = [read = std::move(read)] { return std::to_string(read()); };
}

void NotchService::addText(const std::string &name, std::function<std::string()> read,
                           std::optional<std::string> (NotchConfig::*apply)(const std::string &))
{
    m_object->addProperty(name, read);
    m_object->addMethod(
            setterFor(name), cutefish::base::dbus::signatureOf<std::string>(), std::string(),
            [this, name, apply](cutefish::base::dbus::MethodCall &call) {
                std::string value;
                if (!call.read(value))
                    return refuse(call, name + " is a word");
                if (const std::optional<std::string> why = (m_config.*apply)(value))
                    return refuse(call, *why);
                call.reply();
            });
    m_object->addSignal(name + "Changed", cutefish::base::dbus::signatureOf<std::string>());
    m_texts[name] = std::move(read);
}

void NotchService::addMembers()
{
    addSwitch("enabled", [this] { return m_config.enabled(); }, &NotchConfig::setEnabled);
    addText("shape", [this] { return m_config.shape(); }, &NotchConfig::setShape);
    addInteger("expandedWidth", [this] { return m_config.expandedWidth(); }, &NotchConfig::setExpandedWidth);
    addInteger("cornerRadius", [this] { return m_config.cornerRadius(); }, &NotchConfig::setCornerRadius);
    addSwitch("media", [this] { return m_config.media(); }, &NotchConfig::setMedia);
    addSwitch("timers", [this] { return m_config.timers(); }, &NotchConfig::setTimers);
    addSwitch("assistant", [this] { return m_config.assistant(); }, &NotchConfig::setAssistant);
    addSwitch("bot", [this] { return m_config.bot(); }, &NotchConfig::setBot);
    addSwitch("peek", [this] { return m_config.peek(); }, &NotchConfig::setPeek);
    addSwitch("indicator", [this] { return m_config.indicator(); }, &NotchConfig::setIndicator);
    addSwitch("shelf", [this] { return m_config.shelf(); }, &NotchConfig::setShelf);
    addSwitch("eyes", [this] { return m_config.eyes(); }, &NotchConfig::setEyes);
    addSwitch("concave", [this] { return m_config.concave(); }, &NotchConfig::setConcave);
    addInteger("shelfDays", [this] { return m_config.shelfDays(); }, &NotchConfig::setShelfDays);
    addText("updateRepo", [this] { return m_config.updateRepo(); }, &NotchConfig::setUpdateRepo);

    // What this island is, so a client can compare it against a release without
    // running the notch's own binary.
    m_object->addProperty("version", [] { return std::string(kVersion); });

    // Three things a caller can ask the running island to do. Each answers with whether
    // it happened, because a notch started with --no-window has no card to open, and
    // one already checking has no second check to start.
    m_object->addMethod("openSettings", [this] {
        if (!onOpenSettings)
            return false;
        onOpenSettings();
        return true;
    });
    m_object->addMethod("checkUpdates", [this] { return onCheckUpdates ? onCheckUpdates() : false; });
    m_object->addMethod("welcome", [this] {
        if (!onWelcome)
            return false;
        onWelcome();
        return true;
    });

    // The menu bar owns this one, so it is read from here and never written.
    m_object->addProperty("height", [this] { return int32_t(m_height); });
    m_object->addSignal("heightChanged", cutefish::base::dbus::signatureOf<std::string>());
    m_texts["height"] = [this] { return std::to_string(m_height); };
}

void NotchService::setMenuBarHeight(int height)
{
    if (height <= 0 || height == m_height)
        return;
    m_height = height;
    announce("height");
}

void NotchService::announce(const std::string &name)
{
    if (!m_object)
        return;
    const auto text = m_texts.find(name);
    if (text == m_texts.end())
        return;
    m_object->emitSignal(name + "Changed", text->second());
    m_object->emitPropertiesChanged({name});
}

void NotchService::refuse(cutefish::base::dbus::MethodCall &call, const std::string &reason) const
{
    call.replyError(kRejected, reason);
}

} // namespace cutefish::isle
