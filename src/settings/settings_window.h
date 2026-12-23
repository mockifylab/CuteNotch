// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"
#include "base/timer.h"
#include "core/notch_config.h"
#include "core/update_checker.h"
#include "settings/notch_settings.h"
#include "settings/settings_view.h"

namespace cutefish {
namespace base {
class Process;
} // namespace base
namespace ui {
class Application;
class Window;
} // namespace ui
} // namespace cutefish

namespace cutefish::isle {

class UpdateChecker;

// The window the settings application shows.
//
// It owns the three things the page needs to have an answer: the island's file, the
// notch on the bus when one is up, and the checker that asks the repository what the
// newest island published is. The page itself is told nothing about any of them — it is
// handed an IslandState and calls back when a row moves.
class SettingsWindow
{
public:
    explicit SettingsWindow(ui::Application &app);
    // Out of line, where the window and the checker are types with bodies.
    ~SettingsWindow();

    // Puts the window on the screen and starts listening to the island.
    void show();

private:
    // The page drawn from what the island holds now.
    void push();
    IslandState state() const;
    // The update button: the next stage the last answer says is due, which is the ask until a
    // newer release is found, then the take, then the put-in.
    void advanceUpdate();
    void checkForUpdate();
    // What the page says and what its button is called while a stage runs, before the answer.
    void say(UpdateChecker::Phase phase, const std::string &version);
    // After the package has gone in: bring up the island that was just installed, and the page
    // that talks to it, and let go of the pair this build started.
    void restartIsland();
    // Asked of a machine with no island up: start one, so the page has something to
    // talk to and the band appears without a logout.
    void startIsland();

    ui::Application &m_app;
    NotchConfig m_config;
    NotchSettings m_settings;
    std::unique_ptr<ui::Window> m_window;
    SettingsView *m_view = nullptr;
    std::unique_ptr<UpdateChecker> m_updates;
    // What the last answer was, which is what the button aims at next.
    UpdateChecker::Report m_report;
    // What the last check came back with, in the words the page says under its button.
    std::string m_updateLine;
    std::string m_updateAction;
    // How long the island is left dead before the new one is started, which is the old one's
    // own time to release the bus name it holds.
    static constexpr std::chrono::milliseconds kRestartGap {900};
    base::Timer m_restart;
    // Held so the subscriptions outlive the constructor; dropping one would unsubscribe.
    std::vector<cutefish::base::Subscription> m_watch;
};

} // namespace cutefish::isle
