// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <sys/types.h>

#include "base/signal.h"
#include "base/timer.h"
#include "core/island_layout.h"
#include "core/media_watcher.h"
#include "core/notch_config.h"
#include "core/notch_service.h"
#include "core/session_watcher.h"
#include "core/update_checker.h"
#include "ui/window.h"

namespace cutefish::isle {

enum class Tab;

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
    // check is already running; the answer is the settings application's to say.
    bool checkForUpdates();
    // The band stretched sideways with the pair and a word in it, which is what the
    // island says when the session comes back. Asking again while one is up only holds
    // it longer; a pointer coming near ends it, because the card outranks a greeting.
    void welcome();
    // Starts the island's own settings application, which is what the card's gear, the
    // desktop's entry and a second notch ask the running island for.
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
    // Listens to the players, or stops: the media setting decides both.
    void followMedia();
    // Reads what the machine says, for the card's System and Controls pages: the load,
    // the memory, the battery, the traffic and the levels, out of /proc and /sys.
    void watchMachine();
    // Hands the card what the file holds about which pages it keeps.
    void followPrefs();
    // Hands the card's own page what the run turned out to be: the version, the housing
    // the file asks for, and whether the compositor took the island's geometry.
    void followFeatures();
    void setCardExtent(Tab picked);
    void setState(IslandState state);
    // One frame of spring motion; ends the timer once the shape has landed.
    void tick();
    // The band's slow beat once the springs have landed: the pair still blinks, and
    // nothing else on a closed island moves.
    void beat();
    // Whether the band has a pair worth drawing, which is the only thing the beat is for.
    // Asked whenever the island's own business changes, because the beat used to be started
    // as a side effect of the springs landing — and an island that opens with nothing to
    // animate, or that finishes a welcome without a resize, never landed anything.
    void rearmBeat();
    // Lets the band go back to its idle width, whichever way the welcome ended.
    void endWelcome();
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
    // The band's own slower clock, which keeps the pair alive once the springs have
    // landed without asking for sixty frames a second for a blink.
    base::Timer m_beat;
    // How long the welcome holds before the band goes back.
    base::Timer m_welcome;
    // What the machine reports, for the card's System page.
    base::Timer m_watch;
    cutefish::base::Subscription m_follow;

    // The music, while the page says the island may show it.
    std::unique_ptr<MediaWatcher> m_media;
    cutefish::base::Subscription m_mediaChanged;

    // The island's own release news, asked for over the bus and written to the log.
    std::unique_ptr<UpdateChecker> m_updates;
    // The settings application this island started, or 0 for none. Only an id, kept so a
    // second ask can find the page that is already up; the island is not its parent.
    pid_t m_settingsApp = 0;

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
    // When the desktop's notification file was last written, which is what says there is
    // anything new to read out of it.
    double m_noticeStamp = 0;
    // The same for the clipboard's index, which is the shelf's other file and moves on
    // every copy the desktop records.
    double m_clipStamp = 0;
    // Where the compositor last said the island was, which is what a place is asked
    // for or left alone against.
    std::optional<ui::PointF> m_seen;
    bool m_asked = false;
    // The place last asked for. A room that changed wants the middle again even when
    // the corner of the window did not move, which is what a collapse looks like to the
    // compositor: same corner, narrower island, an island no longer over the middle.
    std::optional<ui::PointF> m_aimed;
    // Frames to keep drawing while an asked-for room has not arrived yet.
    int m_grace = 0;
    bool m_hidden = false;
    // Whether a tap holds the card open past the pointer leaving it.
    bool m_pinned = false;
    bool m_placed = false;
    // Whether the band is stretched for the welcome right now, so a card opening can let
    // the air out of it rather than waiting for its clock.
    bool m_welcoming = false;
    // A card that has been asked to close is owed one more thing at the end of its springs:
    // the pair leaning the way it went, which cannot be said while the housing is still
    // covering them.
    bool m_owedReact = false;
    // The session coming back: logind's unlock, and a session starting under this one.
    std::unique_ptr<SessionWatcher> m_session;
    cutefish::base::Subscription m_unlocked;
    std::string m_screen;
    cutefish::base::Subscription m_screens;
};

} // namespace cutefish::isle
