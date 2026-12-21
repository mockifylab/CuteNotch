// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "base/signal.h"
#include "base/timer.h"
#include "core/island_layout.h"
#include "core/media_watcher.h"
#include "core/notch_config.h"
#include "core/notch_service.h"
#include "core/update_checker.h"
#include "ui/window.h"

namespace cutefish::isle {

enum class Tab;
enum class Pref;

class IslandView;

// The island on screen: one window along the output's top edge, centred on it,
// stacked above the menu bar, and exactly as tall as that bar while it is closed.
// Its size comes from IslandLayout, so what is drawn, what the compositor was asked
// for, and where it goes all move together.
//
// The window is an ordinary client window. Placing itself, and sitting above the
// panels, is something the compositor grants by executable rather than by socket:
// it offers cutefish_window_placement_v1 to the binaries on its placement list, of
// which the notch is one. Without that grant the window maps where the compositor
// puts it, which is not the top edge, so the notch says so rather than drawing an
// island in the wrong place.
class IslandWindow
{
public:
    IslandWindow(NotchConfig &config, NotchService &service);
    ~IslandWindow();

    IslandWindow(const IslandWindow &) = delete;
    IslandWindow &operator=(const IslandWindow &) = delete;

    // Maps the island on the screen of that name, which is a wl_output name from
    // Application::screens(); the first screen when the name matches none. False
    // when the session reported no screen at all.
    bool open(const std::string &screenName);
    bool isOpen() const { return m_window != nullptr; }
    // Whether the compositor let the island be placed at its output's top edge.
    bool placed() const { return m_placed; }

    // The strip's clock and day, which the closed band never shows.
    void setClock(const std::string &clock, const std::string &day);

    // Asks where the island is published whether a newer one is out. False when a
    // check is already running; the answer lands on the island's own page either way.
    bool checkForUpdates();
    // Opens the card at the island's own page, which is what the app entry and a
    // second notch ask the running one for.
    void showSettings();

    IslandState state() const { return m_layout.state(); }
    // What the pointer does, split out so a test can drive the states without one.
    void pointerEntered();
    void pointerLeft();
    void tapped();

private:
    // What the page changed, taken as the island's own bounds and material.
    void applySettings();
    // The screen the island hangs from, and its place in the global layout, which
    // the session changes when a monitor comes, goes or moves.
    bool aimAt(const std::string &screenName);
    // Listens to the players, or stops: the page's media switch decides both.
    void followMedia();
    // Reads what the machine says, for the card's System and Controls pages: the load,
    // the memory, the battery, the traffic and the levels, out of /proc and /sys.
    void watchMachine();
    // Hands the island's own settings page what the file holds, and writes what it moves.
    void followPrefs();
    // Puts the release report in front of the person: the version the island is, and
    // the word on the pill that says what can be done about it.
    void tellRelease();
    bool writePref(Pref which, bool value);
    void writeShelfDays(int days);
    void setCardExtent(Tab picked);
    void setState(IslandState state);
    // One frame of spring motion; ends the timer once the shape has landed.
    void tick();
    // The room the window asks the compositor to hold, which is a request the
    // limits have to make good: see reserveRoom.
    void reserveRoom(ui::SizeF box);
    // Asks for the box and the place, then draws the ink into it.
    void commit();

    NotchConfig &m_config;
    NotchService &m_service;
    IslandLayout m_layout;

    std::unique_ptr<ui::Window> m_window;
    IslandView *m_view = nullptr;
    base::Timer m_frame;
    base::Timer m_dwell;
    // What the machine reports, for the card's System page.
    base::Timer m_watch;
    cutefish::base::Subscription m_follow;

    // The music, while the page says the island may show it.
    std::unique_ptr<MediaWatcher> m_media;
    cutefish::base::Subscription m_mediaChanged;

    // The island's own release news, and the last report of it, which is what the
    // settings page's pill says.
    std::unique_ptr<UpdateChecker> m_updates;
    UpdateChecker::Report m_release;

    ui::SizeF m_box {0, 0};
    // What the machine's counters read at the last look, which is what turns /proc's
    // totals into the load and the traffic the card says. Both are kept here rather than
    // in the reader so a restart of the watch starts from a clean pair.
    double m_loadHeld = 0;
    double m_loadTotal = 0;
    std::string m_watched;
    double m_bytesIn = 0;
    double m_bytesOut = 0;
    std::chrono::steady_clock::time_point m_lastSeen {};
    bool m_hasSample = false;
    // Where the compositor last said the island was, which is what a place is asked
    // for or left alone against.
    std::optional<ui::PointF> m_seen;
    bool m_asked = false;
    // Frames to keep drawing while an asked-for room has not arrived yet.
    int m_grace = 0;
    bool m_hidden = false;
    // Whether a tap holds the card open past the pointer leaving it.
    bool m_pinned = false;
    bool m_placed = false;
    std::string m_screen;
    cutefish::base::Subscription m_screens;
};

} // namespace cutefish::isle
