// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"
#include "core/notch_config.h"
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
    void checkForUpdate();
    // Asked of a machine with no island up: start one, so the page has something to
    // talk to and the band appears without a logout.
    void startIsland();

    NotchConfig m_config;
    NotchSettings m_settings;
    std::unique_ptr<ui::Window> m_window;
    SettingsView *m_view = nullptr;
    std::unique_ptr<UpdateChecker> m_updates;
    // What the last check came back with, in the words the page says under its button.
    std::string m_updateLine;
    // Held so the subscriptions outlive the constructor; dropping one would unsubscribe.
    std::vector<cutefish::base::Subscription> m_watch;
};

} // namespace cutefish::isle
