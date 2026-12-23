// SPDX-License-Identifier: BSD-3-Clause

#include "core/notch_config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

#include "base/logging.h"
#include "base/paths.h"
#include "base/settings.h"

namespace cutefish::isle {

namespace {

cutefish::base::LogCategory cfIsle("cutefish.isle-notch");

const std::vector<std::string> kShapes {"compact", "auto", "wide"};

// "owner/name" and nothing else, because the name goes into the address the
// island asks for its release. Empty is the setting's own value for unset.
bool holdsRepository(const std::string &repo)
{
    if (repo.empty() || repo.size() > NotchConfig::kMostUpdateRepoLength)
        return false;
    const auto slash = repo.find('/');
    if (slash == std::string::npos || slash == 0 || slash != repo.rfind('/')
        || slash + 1 >= repo.size())
        return false;
    for (const char c : repo) {
        const unsigned char ch = static_cast<unsigned char>(c);
        // No scheme, no host, no path, no query: what a repository is called.
        if (!std::isalnum(ch) && c != '.' && c != '_' && c != '-' && c != '/')
            return false;
    }
    return true;
}

std::string boolText(bool value)
{
    return value ? "true" : "false";
}

} // namespace

std::string NotchConfig::key(const std::string &name)
{
    return "Island/" + name;
}

NotchConfig::NotchConfig()
    : NotchConfig(cutefish::base::paths::cutefishConfig("isle-notch"))
{
}

NotchConfig::NotchConfig(std::string path, std::string vendor)
    : m_path(std::move(path))
    , m_vendor(std::move(vendor))
{
    reload();
}

bool NotchConfig::followChanges()
{
    m_watch = cutefish::base::FileWatch::file(m_path, [this] { reload(); });
    if (m_watch.isActive())
        return true;
    CF_WARNING(cfIsle) << "cannot watch " << m_path << "; changes arrive at the next start";
    return false;
}

NotchConfig::Values NotchConfig::read() const
{
    Values came;
    // The packaged defaults first, then the user's file over them, so a vendor
    // can retune the island and a person's choice still decides.
    if (!m_vendor.empty() && std::filesystem::exists(m_vendor))
        apply(cutefish::base::Settings(m_vendor), came);
    apply(cutefish::base::Settings(m_path), came);
    return came;
}

void NotchConfig::apply(const cutefish::base::Settings &file, Values &came)
{
    // Each value is taken only as its own kind and within its own bounds, so a
    // hand edit that reads as nothing sensible leaves the default in place.
    came.enabled = file.boolValue(key("enabled"), came.enabled);
    if (const std::optional<std::string> stored = file.rawValue(key("shape"));
        stored && std::find(kShapes.begin(), kShapes.end(), *stored) != kShapes.end())
        came.shape = *stored;
    const int64_t width = file.intValue(key("expandedWidth"), came.expandedWidth);
    if (width >= kLeastExpandedWidth && width <= kMostExpandedWidth)
        came.expandedWidth = int(width);
    const int64_t radius = file.intValue(key("cornerRadius"), came.cornerRadius);
    if (radius >= kLeastCornerRadius && radius <= kMostCornerRadius)
        came.cornerRadius = int(radius);
    came.media = file.boolValue(key("media"), came.media);
    came.timers = file.boolValue(key("timers"), came.timers);
    came.assistant = file.boolValue(key("assistant"), came.assistant);
    came.bot = file.boolValue(key("bot"), came.bot);
    came.peek = file.boolValue(key("peek"), came.peek);
    came.indicator = file.boolValue(key("indicator"), came.indicator);
    came.shelf = file.boolValue(key("shelf"), came.shelf);
    came.eyes = file.boolValue(key("eyes"), came.eyes);
    came.concave = file.boolValue(key("concave"), came.concave);
    const int64_t days = file.intValue(key("shelfDays"), came.shelfDays);
    if (days >= kLeastShelfDays && days <= kMostShelfDays)
        came.shelfDays = int(days);
    const std::string repo = file.stringValue(key("updateRepo"), came.updateRepo);
    if (holdsRepository(repo))
        came.updateRepo = repo;
}

void NotchConfig::reload()
{
    const Values before = m_values;
    m_values = read();
    const std::tuple<bool, std::string, int, int> numbers {
            m_values.enabled, m_values.shape, m_values.expandedWidth, m_values.cornerRadius};
    const std::tuple<bool, std::string, int, int> was {
            before.enabled, before.shape, before.expandedWidth, before.cornerRadius};
    if (std::get<0>(numbers) != std::get<0>(was))
        changed.emit("enabled");
    if (std::get<1>(numbers) != std::get<1>(was))
        changed.emit("shape");
    if (std::get<2>(numbers) != std::get<2>(was))
        changed.emit("expandedWidth");
    if (std::get<3>(numbers) != std::get<3>(was))
        changed.emit("cornerRadius");
    for (const auto &[name, now, was] : std::vector<std::tuple<std::string, bool, bool>> {
             {"media", m_values.media, before.media},
             {"timers", m_values.timers, before.timers},
             {"assistant", m_values.assistant, before.assistant},
             {"bot", m_values.bot, before.bot},
             {"peek", m_values.peek, before.peek},
             {"indicator", m_values.indicator, before.indicator},
             {"shelf", m_values.shelf, before.shelf},
             {"eyes", m_values.eyes, before.eyes},
             {"concave", m_values.concave, before.concave},
         }) {
        if (now != was)
            changed.emit(name);
    }
    if (m_values.shelfDays != before.shelfDays)
        changed.emit("shelfDays");
    if (m_values.updateRepo != before.updateRepo)
        changed.emit("updateRepo");
}

void NotchConfig::write(const std::string &name, const std::string &value)
{
    cutefish::base::Settings file(m_path);
    file.setValue(key(name), std::string_view(value));
}

std::optional<std::string> NotchConfig::setEnabled(bool value)
{
    m_values.enabled = value;
    write("enabled", boolText(value));
    changed.emit("enabled");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setShape(const std::string &value)
{
    if (std::find(kShapes.begin(), kShapes.end(), value) == kShapes.end())
        return "shape is one of compact, auto or wide";
    m_values.shape = value;
    write("shape", value);
    changed.emit("shape");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setExpandedWidth(int value)
{
    if (value < kLeastExpandedWidth || value > kMostExpandedWidth)
        return "expanded width is between " + std::to_string(kLeastExpandedWidth) + " and "
               + std::to_string(kMostExpandedWidth) + " pixels";
    m_values.expandedWidth = value;
    write("expandedWidth", std::to_string(value));
    changed.emit("expandedWidth");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setCornerRadius(int value)
{
    if (value < kLeastCornerRadius || value > kMostCornerRadius)
        return "corner radius is between " + std::to_string(kLeastCornerRadius) + " and "
               + std::to_string(kMostCornerRadius) + " pixels";
    m_values.cornerRadius = value;
    write("cornerRadius", std::to_string(value));
    changed.emit("cornerRadius");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setMedia(bool value)
{
    m_values.media = value;
    write("media", boolText(value));
    changed.emit("media");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setTimers(bool value)
{
    m_values.timers = value;
    write("timers", boolText(value));
    changed.emit("timers");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setAssistant(bool value)
{
    m_values.assistant = value;
    write("assistant", boolText(value));
    changed.emit("assistant");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setBot(bool value)
{
    m_values.bot = value;
    write("bot", boolText(value));
    changed.emit("bot");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setPeek(bool value)
{
    m_values.peek = value;
    write("peek", boolText(value));
    changed.emit("peek");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setIndicator(bool value)
{
    m_values.indicator = value;
    write("indicator", boolText(value));
    changed.emit("indicator");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setShelf(bool value)
{
    m_values.shelf = value;
    write("shelf", boolText(value));
    changed.emit("shelf");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setEyes(bool value)
{
    m_values.eyes = value;
    write("eyes", boolText(value));
    changed.emit("eyes");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setConcave(bool value)
{
    m_values.concave = value;
    write("concave", boolText(value));
    changed.emit("concave");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setShelfDays(int value)
{
    if (value < kLeastShelfDays || value > kMostShelfDays)
        return "the shelf keeps between " + std::to_string(kLeastShelfDays) + " and "
               + std::to_string(kMostShelfDays) + " days";
    m_values.shelfDays = value;
    write("shelfDays", std::to_string(value));
    changed.emit("shelfDays");
    return std::nullopt;
}

std::optional<std::string> NotchConfig::setUpdateRepo(const std::string &value)
{
    // Clearing it is allowed: an island with nowhere to look says so instead of
    // asking a name nobody meant.
    if (!value.empty() && !holdsRepository(value))
        return "the repository is written owner/name";
    m_values.updateRepo = value;
    write("updateRepo", value);
    changed.emit("updateRepo");
    return std::nullopt;
}

} // namespace cutefish::isle
