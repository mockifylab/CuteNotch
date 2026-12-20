// SPDX-License-Identifier: BSD-3-Clause

#include "core/media_watcher.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <map>

#include "base/event_loop.h"

namespace cutefish::isle {

namespace {

const std::string kPlayerPrefix = "org.mpris.MediaPlayer2.";
const char *kObjectPath = "/org/mpris/MediaPlayer2";
const char *kPlayerInterface = "org.mpris.MediaPlayer2.Player";

// The names players answer on, and how the card should say them.
const std::map<std::string, std::string> kPrettyNames {
        {"amarok", "Amarok"},       {"audacious", "Audacious"}, {"banshee", "Banshee"},
        {"cmus", "cmus"},           {"dragon", "Dragon Player"}, {"elisa", "Elisa"},
        {"haruna", "Haruna"},       {"mpd", "MPD"},             {"mpv", "mpv"},
        {"quodlibet", "Quod Libet"}, {"rhythmbox", "Rhythmbox"}, {"spotify", "Spotify"},
        {"strawberry", "Strawberry"}, {"vlc", "VLC"},
};

std::string prettyName(const std::string &service)
{
    const std::string tail = service.compare(0, kPlayerPrefix.size(), kPlayerPrefix) == 0
                                     ? service.substr(kPlayerPrefix.size())
                                     : service;
    if (const auto found = kPrettyNames.find(tail); found != kPrettyNames.end())
        return found->second;
    if (tail.empty())
        return service;
    std::string came = tail;
    came[0] = char(std::toupper(unsigned(came[0])));
    return came;
}

// A string the player meant as text, whether it sent one or a list of them.
std::string textIn(const cutefish::base::dbus::VariantMap &map, const char *key, const std::string &join)
{
    const auto found = map.find(key);
    if (found == map.end())
        return {};
    if (const std::optional<std::string> one = found->second.get<std::string>())
        return *one;
    if (const std::optional<std::vector<std::string>> many = found->second.get<std::vector<std::string>>()) {
        std::string came;
        for (const std::string &part : *many) {
            if (!came.empty())
                came += join;
            came += part;
        }
        return came;
    }
    return {};
}

std::int64_t intIn(const cutefish::base::dbus::VariantMap &map, const char *key)
{
    const auto found = map.find(key);
    if (found == map.end())
        return 0;
    // Players disagree on the width of a length; any whole number will do.
    if (const std::optional<std::int64_t> wide = found->second.get<std::int64_t>())
        return *wide;
    if (const std::optional<std::int32_t> narrow = found->second.get<std::int32_t>())
        return *narrow;
    if (const std::optional<double> real = found->second.get<double>())
        return std::int64_t(*real);
    return 0;
}

std::string clockText(std::int64_t microseconds)
{
    if (microseconds < 0)
        microseconds = 0;
    const long long seconds = static_cast<long long>(microseconds / 1000000);
    char text[32];
    if (seconds >= 3600)
        std::snprintf(text, sizeof(text), "%lld:%02lld:%02lld", seconds / 3600, (seconds % 3600) / 60,
                      seconds % 60);
    else
        std::snprintf(text, sizeof(text), "%lld:%02lld", seconds / 60, seconds % 60);
    return text;
}

} // namespace

double NowPlaying::progress() const
{
    if (lengthUs <= 0)
        return 0.0;
    return std::clamp(double(positionUs) / double(lengthUs), 0.0, 1.0);
}

std::string NowPlaying::positionText() const
{
    return clockText(positionUs);
}

std::string NowPlaying::lengthText() const
{
    return clockText(lengthUs);
}

MediaWatcher::MediaWatcher(cutefish::base::EventLoop *loop)
    : m_loop(loop)
{
}

MediaWatcher::~MediaWatcher()
{
    stop();
}

bool MediaWatcher::start()
{
    if (m_bus)
        return true;
    m_bus = cutefish::base::dbus::Connection::session(m_loop);
    if (!m_bus)
        return false;

    // A player starting or quitting is the only notice there is: the bus names
    // under org.mpris.MediaPlayer2.* come and go with the applications.
    m_ownerChanged = m_bus->subscribe(
            cutefish::base::dbus::MatchRule {"org.freedesktop.DBus", "/org/freedesktop/DBus",
                                       {}, "org.freedesktop.DBus", "NameOwnerChanged", {}},
            [this](const cutefish::base::dbus::Message &message) {
                std::string name, was, now;
                if (!message.read(name, was, now))
                    return;
                if (name.compare(0, kPlayerPrefix.size(), kPlayerPrefix) != 0)
                    return;
                // Whoever quit takes the card with it; whoever started may take
                // it over if it is the one playing.
                if (name == m_service && now.empty())
                    m_service.clear();
                refreshPlayers();
            });

    // Every player's PropertiesChanged, whoever sent it: the one that starts
    // playing takes the card, and the one followed updates in place.
    refreshPlayers();
    m_position = std::make_unique<cutefish::base::Timer>(m_loop);
    m_position->onTimeout = [this] { pollPosition(); };
    return true;
}

void MediaWatcher::stop()
{
    m_position.reset();
    m_watched.clear();
    m_ownerChanged.reset();
    m_bus = nullptr;
}

void MediaWatcher::watchPlayers()
{
    if (!m_bus)
        return;
    for (auto watched = m_watched.begin(); watched != m_watched.end();) {
        if (std::find(m_players.begin(), m_players.end(), watched->first) == m_players.end())
            watched = m_watched.erase(watched);
        else
            ++watched;
    }
    for (const std::string &name : m_players) {
        if (m_watched.count(name) > 0)
            continue;
        // The subscription is the player's bus name, not whoever answers the
        // signal with: a signal carries the unique name, which says nothing.
        cutefish::base::dbus::Proxy player(m_bus, name, kObjectPath, kPlayerInterface);
        m_watched.emplace(name, player.onPropertiesChanged(
                [this, name](const cutefish::base::dbus::VariantMap &came,
                             const std::vector<std::string> &) {
                    if (name == m_service) {
                        readProperties(came);
                        publish();
                        return;
                    }
                    // Another player takes the card only by playing. The change it
                    // sent need not mention the status, so ask it instead of guessing.
                    cutefish::base::dbus::Proxy other(m_bus, name, kObjectPath, kPlayerInterface);
                    if (other.property<std::string>("PlaybackStatus").value_or("") == "Playing")
                        follow(name);
                }));
    }
}

void MediaWatcher::refreshPlayers()
{
    if (!m_bus)
        return;
    cutefish::base::dbus::Proxy dbus(m_bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                               "org.freedesktop.DBus");
    const cutefish::base::dbus::Reply reply = dbus.call("ListNames");
    std::vector<std::string> found;
    for (const std::string &name : reply.value<std::vector<std::string>>().value_or(std::vector<std::string>{})) {
        if (name.compare(0, kPlayerPrefix.size(), kPlayerPrefix) == 0 && name.size() > kPlayerPrefix.size())
            found.push_back(name);
    }
    std::sort(found.begin(), found.end());
    m_players = found;
    watchPlayers();

    const std::string next = pickPlayer(found);
    if (next.empty()) {
        m_service.clear();
        m_now = {};
        publish();
        return;
    }
    if (next != m_service)
        follow(next);
}

std::string MediaWatcher::pickPlayer(const std::vector<std::string> &found) const
{
    if (found.empty())
        return {};
    // The one that says it is playing wins, in bus-name order when several do.
    for (const std::string &name : found) {
        cutefish::base::dbus::Proxy player(m_bus, name, kObjectPath, kPlayerInterface);
        if (player.property<std::string>("PlaybackStatus").value_or("") == "Playing")
            return name;
    }
    // Nothing playing: keep what the card already holds rather than blanking
    // between tracks, and only then fall back to the first player.
    if (std::find(found.begin(), found.end(), m_service) != found.end())
        return m_service;
    return found.front();
}

void MediaWatcher::follow(const std::string &service)
{
    m_service = service;
    // A different player takes the card with it, rather than the old track
    // staying up under the new one's name.
    m_now = {};
    cutefish::base::dbus::Proxy player(m_bus, m_service, kObjectPath, kPlayerInterface);
    readProperties(player.getAll().value<cutefish::base::dbus::VariantMap>()
                           .value_or(cutefish::base::dbus::VariantMap {}));
    m_now.player = prettyName(m_service);
    publish();

    // Only while something is actually playing: a paused card does not move.
    if (m_now.playing)
        m_position->start(std::chrono::seconds(1));
    else
        m_position->stop();
}

void MediaWatcher::readProperties(const cutefish::base::dbus::VariantMap &came)
{
    if (const auto status = came.find("PlaybackStatus"); status != came.end())
        m_now.playing = status->second.value<std::string>() == "Playing";
    const auto metadata = came.find("Metadata");
    if (metadata == came.end())
        return;
    const cutefish::base::dbus::VariantMap track =
            metadata->second.value<cutefish::base::dbus::VariantMap>();
    const std::string title = textIn(track, "xesam:title", "");
    const std::string artist = textIn(track, "xesam:artist", " / ");
    const std::string album = textIn(track, "xesam:album", "");
    const std::string art = textIn(track, "mpris:artUrl", "");
    const std::int64_t length = intIn(track, "mpris:length");
    // A player that sends the metadata it has, rather than all of it, must not
    // empty the rest of the card.
    if (!title.empty())
        m_now.title = title;
    if (!artist.empty())
        m_now.artist = artist;
    if (!album.empty())
        m_now.album = album;
    if (!art.empty())
        m_now.artUri = art;
    if (length > 0)
        m_now.lengthUs = length;
    m_now.valid = !m_now.title.empty() || !m_now.artist.empty() || m_now.lengthUs > 0;
}

void MediaWatcher::pollPosition()
{
    if (m_service.empty() || !m_now.playing) {
        m_position->stop();
        return;
    }
    cutefish::base::dbus::Proxy player(m_bus, m_service, kObjectPath, kPlayerInterface);
    // Position is a property on most players and a method on a few; either way
    // the card only needs the microseconds.
    std::optional<std::int64_t> at = player.property<std::int64_t>("Position");
    if (!at) {
        if (const cutefish::base::dbus::Reply reply = player.call("GetPosition"); !reply.isError())
            at = reply.value<std::int64_t>();
    }
    if (at && *at != m_now.positionUs) {
        m_now.positionUs = *at;
        publish();
    }
    if (!at)
        m_position->stop();
}

// The controls are sent rather than called and waited for: the island has no
// business blocking its own frame on a player's answer, and every one of them
// shows up again as a PropertiesChanged it is already listening to. A player that
// does not implement one simply does not move.
bool MediaWatcher::playPause()
{
    if (!m_bus || m_service.empty())
        return false;
    cutefish::base::dbus::Proxy player(m_bus, m_service, kObjectPath, kPlayerInterface);
    return player.send("PlayPause");
}

bool MediaWatcher::skip(bool next)
{
    if (!m_bus || m_service.empty())
        return false;
    cutefish::base::dbus::Proxy player(m_bus, m_service, kObjectPath, kPlayerInterface);
    return player.send(next ? "Next" : "Previous");
}

bool MediaWatcher::seekBy(std::int64_t microseconds)
{
    if (!m_bus || m_service.empty())
        return false;
    cutefish::base::dbus::Proxy player(m_bus, m_service, kObjectPath, kPlayerInterface);
    if (!player.send("Seek", microseconds))
        return false;
    // Say so at once rather than wait for the player to notice: the card's own
    // position is what the playhead is drawn from.
    m_now.positionUs = std::max<std::int64_t>(0, m_now.positionUs + microseconds);
    publish();
    return true;
}

void MediaWatcher::publish(){
    const bool same = m_published.valid == m_now.valid && m_published.playing == m_now.playing
            && m_published.title == m_now.title && m_published.artist == m_now.artist
            && m_published.album == m_now.album && m_published.player == m_now.player
            && m_published.artUri == m_now.artUri && m_published.lengthUs == m_now.lengthUs;
    if (same)
        return;
    m_published = m_now;
    changed.emit();
}

} // namespace cutefish::isle
