// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <optional>
#include <string>

#include "base/file_watcher.h"
#include "base/signal.h"

namespace cutefish::base {
class Settings;
}

namespace cutefish::isle {

// The notch's own settings, in the file the settings window writes and this
// reads: ~/.config/cutefish/isle-notch.conf's [Island] section. The bounds are
// the settings window's schema's, so what either side accepts is what stays, and
// a hand edit outside them reads as the default rather than as an island drawn
// wrong. A change made over D-Bus is written back, so it outlives the notch.
//
// There is no glass among them: the housing is the screen's own black and drawn
// opaque, so there is nothing behind it to thin and no amount of it to ask for.
class NotchConfig
{
public:
    // What one run of the notch holds, and the file's defaults where it holds
    // nothing.
    struct Values
    {
        bool enabled = true;
        std::string shape = "auto";
        int expandedWidth = 720;
        int cornerRadius = 22;
        bool media = true;
        bool timers = true;
        bool assistant = true;
        bool bot = true;
        bool peek = true;
        bool indicator = true;
        bool shelf = true;
        // The companion: two eyes the band wears while nothing else is up, and the
        // welcome it stretches into when the session comes back.
        bool eyes = true;
        // The concave ears where the housing meets the screen's edge. Off, the island
        // is a rectangle hanging from the edge with its bottom corners rounded.
        bool concave = true;
        int shelfDays = 7;
        // Where the island's releases are published, as "owner/name". Empty means
        // nobody has said yet, which the settings page says rather than guesses.
        std::string updateRepo;
    };

    // The file the notch keeps its settings in.
    NotchConfig();
    // A file of the caller's, which is how a test stays out of the home
    // directory. `vendor` is where the packaged defaults are; the caller's file
    // wins over it, and an empty path reads none.
    explicit NotchConfig(std::string path, std::string vendor = kVendorDefaults);

    const std::string &path() const { return m_path; }
    const Values &values() const { return m_values; }

    bool enabled() const { return m_values.enabled; }
    const std::string &shape() const { return m_values.shape; }
    int expandedWidth() const { return m_values.expandedWidth; }
    int cornerRadius() const { return m_values.cornerRadius; }
    bool media() const { return m_values.media; }
    bool timers() const { return m_values.timers; }
    bool assistant() const { return m_values.assistant; }
    bool bot() const { return m_values.bot; }
    bool peek() const { return m_values.peek; }
    bool indicator() const { return m_values.indicator; }
    bool shelf() const { return m_values.shelf; }
    bool eyes() const { return m_values.eyes; }
    bool concave() const { return m_values.concave; }
    int shelfDays() const { return m_values.shelfDays; }
    const std::string &updateRepo() const { return m_values.updateRepo; }

    // Follows the file, so a change the settings window made arrives while the
    // notch runs. The directory has to exist, which it does once the session has
    // written any setting. False when it cannot be watched.
    bool followChanges();

    // Reads the file again, and emits changed for every setting that came out
    // different. A value that is not the setting's kind, or beyond its bounds,
    // is left in the file and the default is used.
    void reload();

    // The names the interface uses: these are its setters without their "set".
    // Nothing is written and the reason comes back when the value is not the
    // setting's to hold, so the settings window rolls its control back.
    std::optional<std::string> setEnabled(bool value);
    std::optional<std::string> setShape(const std::string &value);
    std::optional<std::string> setExpandedWidth(int value);
    std::optional<std::string> setCornerRadius(int value);
    std::optional<std::string> setMedia(bool value);
    std::optional<std::string> setTimers(bool value);
    std::optional<std::string> setAssistant(bool value);
    std::optional<std::string> setBot(bool value);
    std::optional<std::string> setPeek(bool value);
    std::optional<std::string> setIndicator(bool value);
    std::optional<std::string> setShelf(bool value);
    std::optional<std::string> setEyes(bool value);
    std::optional<std::string> setConcave(bool value);
    std::optional<std::string> setShelfDays(int value);
    std::optional<std::string> setUpdateRepo(const std::string &value);

    // The name of each setting that changed, as the interface calls it:
    // "expandedWidth", "shape", and the rest.
    cutefish::base::Signal<std::string> changed;

    // What the settings window's schema says, kept here so the two agree.
    static constexpr int kLeastExpandedWidth = 360;
    static constexpr int kMostExpandedWidth = 1600;
    static constexpr int kLeastCornerRadius = 8;
    static constexpr int kMostCornerRadius = 28;
    static constexpr int kLeastShelfDays = 1;
    static constexpr int kMostShelfDays = 30;
    // Long enough for any repository's name, short enough that a hand edit cannot
    // turn the setting into a request nobody meant to make.
    static constexpr int kMostUpdateRepoLength = 160;

    // Where the packaged defaults live, so the desktop can retune the island
    // without writing into anyone's home directory.
    static constexpr const char *kVendorDefaults =
            "/usr/share/cutefish/isle-notch/defaults.conf";

private:
    // The file's key for a setting's name: "Island/expandedWidth".
    static std::string key(const std::string &name);

    // What the file says now, with the defaults where it says nothing usable.
    Values read() const;
    // Takes what one file says, as its own kinds and within their bounds.
    static void apply(const cutefish::base::Settings &file, Values &came);
    void write(const std::string &name, const std::string &value);

    std::string m_path;
    std::string m_vendor;
    cutefish::base::FileWatch m_watch;
    Values m_values;
};

} // namespace cutefish::isle
