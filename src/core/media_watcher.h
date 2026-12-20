// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/signal.h"
#include "base/timer.h"

namespace cutefish::base {
class EventLoop;
}

namespace cutefish::isle {

// What the card shows for music: the track the active player is on, and how far
// into it. Empty rather than wrong when no player answered.
struct NowPlaying
{
    // A player was found and said something.
    bool valid = false;
    bool playing = false;
    // The player's own name, prettified: "VLC", "Haruna", "Spotify".
    std::string player;
    std::string title;
    std::string artist;
    std::string album;
    // A file:// or http:// URI the player serves the cover art at.
    std::string artUri;
    // Microseconds, as MPRIS counts them.
    std::int64_t lengthUs = 0;
    std::int64_t positionUs = 0;

    // 0..1 through the track, and 0 when the track's length is unknown.
    double progress() const;
    // Seconds, for the card's "2:14 / 4:02".
    std::string positionText() const;
    std::string lengthText() const;
};

// Follows org.mpris.MediaPlayer2.* on the session bus: which players are up,
// which one the island should show, what it is playing and how far in.
//
// The one it shows is the one that says it is playing; when none is, the last
// one heard keeps the card rather than the card going blank between tracks.
// Nothing here draws: the island asks for current() and listens for changed.
class MediaWatcher
{
public:
    explicit MediaWatcher(cutefish::base::EventLoop *loop = nullptr);
    ~MediaWatcher();

    MediaWatcher(const MediaWatcher &) = delete;
    MediaWatcher &operator=(const MediaWatcher &) = delete;

    // Listens for players and reads the one that is active. False when there is
    // no session bus to listen on, which leaves current() empty.
    bool start();
    void stop();
    bool isRunning() const { return m_bus != nullptr; }

    const NowPlaying &current() const { return m_now; }
    // After anything in current() came out different.
    cutefish::base::Signal<> changed;

    // The players on the bus now, as bus names. Read again by start(), and by
    // the island when a player comes or goes.
    std::vector<std::string> players() const { return m_players; }

    // What the card's controls ask of the player it is showing. Each is sent and
    // not waited for: the answer comes back as the player's own properties change,
    // which is what moves the card. False when there is no player to ask.
    bool playPause();
    bool skip(bool next);
    // Moves along the track by an amount, which is the seek MPRIS players actually
    // have: an absolute position needs an object path the bus wrapper here cannot
    // send. The island asks for the difference between where the playhead was and
    // where it is being put.
    bool seekBy(std::int64_t microseconds);

private:
    void refreshPlayers();
    // Subscribes to every player on the bus, and to none that left it.
    void watchPlayers();
    // Starts following one player: its properties, then its changes.
    void follow(const std::string &service);
    void readProperties(const cutefish::base::dbus::VariantMap &came);
    void pollPosition();
    // The player to show: one that is playing, else the one already followed,
    // else the first on the bus.
    std::string pickPlayer(const std::vector<std::string> &found) const;
    void publish();

    cutefish::base::EventLoop *m_loop = nullptr;
    cutefish::base::dbus::Connection *m_bus = nullptr;
    std::vector<std::string> m_players;
    std::string m_service;
    NowPlaying m_now;
    NowPlaying m_published;
    cutefish::base::dbus::Match m_ownerChanged;
    // One subscription per player, by its bus name: the bus translates the name
    // to whoever owns it, which a signal's sender never shows.
    std::map<std::string, cutefish::base::dbus::Match> m_watched;
    std::unique_ptr<cutefish::base::Timer> m_position;
};

} // namespace cutefish::isle
