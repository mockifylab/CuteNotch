// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "core/media_watcher.h"

using namespace cutefish::base;
using namespace cutefish::isle;

namespace {

// One loop for the binary, so the session connection the watcher uses is made on
// a loop that outlives every test.
struct BusEnvironment : ::testing::Environment
{
    void SetUp() override { loop = std::make_unique<EventLoop>(); }
    void TearDown() override { loop.reset(); }

    std::unique_ptr<EventLoop> loop;
};

[[maybe_unused]] ::testing::Environment *const bus_environment
        = ::testing::AddGlobalTestEnvironment(new BusEnvironment);

bool waitFor(const std::function<bool()> &condition,
             std::chrono::milliseconds limit = std::chrono::milliseconds(3000))
{
    if (condition())
        return true;
    EventLoop &loop = *EventLoop::current();
    const auto deadline = std::chrono::steady_clock::now() + limit;
    Timer timer(&loop);
    timer.onTimeout = [&] {
        if (condition() || std::chrono::steady_clock::now() >= deadline)
            loop.quit();
    };
    timer.start(std::chrono::milliseconds(5));
    loop.run();
    return condition();
}

// A music player on the bus, answering the way the real ones do: a name of its
// own, the Player interface at /org/mpris/MediaPlayer2, and Metadata and
// PlaybackStatus as properties. It runs on a thread of its own because a
// connection does not hear its own signals, which is how the real players and
// the island are separate processes.
class FakePlayer
{
public:
    explicit FakePlayer(std::string name)
        : m_name(std::move(name))
    {
    }
    ~FakePlayer() { stop(); }

    FakePlayer(const FakePlayer &) = delete;
    FakePlayer &operator=(const FakePlayer &) = delete;

    [[nodiscard]] bool start()
    {
        std::unique_lock lock(m_mutex);
        m_ready = false;
        m_up = false;
        m_thread = std::thread([this] {
            EventLoop loop;
            std::unique_ptr<dbus::Connection> bus
                    = dbus::Connection::open(dbus::Connection::Bus::Session, &loop);
            std::unique_ptr<dbus::Object> object;
            bool took = false;
            if (bus) {
                object = std::make_unique<dbus::Object>(bus.get(), "/org/mpris/MediaPlayer2",
                                                        "org.mpris.MediaPlayer2.Player");
                object->addProperty("PlaybackStatus", [this] { return m_status; });
                object->addProperty("Metadata", [this] { return m_metadata; });
                object->publish();
                took = bus->requestName(m_name);
            }
            {
                std::lock_guard guard(m_mutex);
                m_loop = &loop;
                m_object = object.get();
                dbus::Object *spoken = object.get();
                m_announce = [spoken] { spoken->emitPropertiesChanged({"Metadata", "PlaybackStatus"}); };
                m_up = took;
                m_ready = true;
            }
            m_readyChanged.notify_all();
            loop.run();
            {
                std::lock_guard guard(m_mutex);
                m_loop = nullptr;
                m_object = nullptr;
            }
        });
        m_readyChanged.wait(lock, [this] { return m_ready; });
        return m_up;
    }

    void stop()
    {
        if (!m_thread.joinable())
            return;
        {
            std::lock_guard guard(m_mutex);
            if (m_loop)
                m_loop->post([] { EventLoop::current()->quit(); });
        }
        m_thread.join();
    }

    // Sets a track and says so over the bus, on the player's own thread.
    void playing(const std::string &title, const std::string &artist, std::int64_t lengthUs)
    {
        run([this, title, artist, lengthUs] {
            m_status = "Playing";
            m_metadata = track(title, artist, lengthUs);
            if (m_announce)
                m_announce();
        });
    }

    void paused()
    {
        run([this] {
            m_status = "Paused";
            if (m_announce)
                m_announce();
        });
    }

private:
    static dbus::VariantMap track(const std::string &title, const std::string &artist,
                                  std::int64_t lengthUs)
    {
        dbus::VariantMap came;
        came["xesam:title"] = title;
        came["xesam:artist"] = std::vector<std::string> {artist};
        came["xesam:album"] = std::string("Night Shift");
        came["mpris:artUrl"] = std::string("file:///tmp/cover.png");
        came["mpris:length"] = lengthUs;
        return came;
    }

    // Runs the task on the player's thread and waits, so a test never reads the
    // watcher's answer before the bus sent it.
    void run(std::function<void()> task)
    {
        std::unique_lock lock(m_mutex);
        if (!m_loop)
            return;
        EventLoop *loop = m_loop;
        bool done = false;
        loop->post([this, task = std::move(task), &done] {
            task();
            std::lock_guard guard(m_mutex);
            done = true;
            m_readyChanged.notify_all();
        });
        m_readyChanged.wait(lock, [&done] { return done; });
    }

    std::string m_name;
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_readyChanged;
    EventLoop *m_loop = nullptr;
    dbus::Object *m_object = nullptr;
    std::function<void()> m_announce;
    std::string m_status = "Paused";
    dbus::VariantMap m_metadata;
    bool m_ready = false;
    bool m_up = false;
};

struct MediaWatcherTest : ::testing::Test
{
    void SetUp() override
    {
        ASSERT_TRUE(dbus::Connection::session() != nullptr) << "no session bus to watch";
        ASSERT_TRUE(watcher.start());
    }

    MediaWatcher watcher;
};

} // namespace

TEST_F(MediaWatcherTest, NothingShowsWhenNoPlayerIsUp)
{
    ASSERT_TRUE(waitFor([this] { return !watcher.current().valid; }));
    EXPECT_FALSE(watcher.current().valid);
    EXPECT_TRUE(watcher.current().title.empty());
    EXPECT_TRUE(watcher.players().empty());
}

TEST_F(MediaWatcherTest, TheCardShowsWhatThePlayerSays)
{
    FakePlayer vlc("org.mpris.MediaPlayer2.vlc");
    ASSERT_TRUE(vlc.start());
    vlc.playing("Night Drive", "The Isles", 254'000'000);

    ASSERT_TRUE(waitFor([this] { return watcher.current().valid; })) << "the card stayed empty";
    EXPECT_EQ(watcher.current().title, "Night Drive");
    EXPECT_EQ(watcher.current().artist, "The Isles");
    EXPECT_EQ(watcher.current().album, "Night Shift");
    EXPECT_EQ(watcher.current().player, "VLC");
    EXPECT_EQ(watcher.current().artUri, "file:///tmp/cover.png");
    EXPECT_TRUE(watcher.current().playing);
    // 254 seconds, and the card's own way of saying it.
    EXPECT_EQ(watcher.current().lengthText(), "4:14");
    EXPECT_EQ(watcher.current().positionText(), "0:00");
    EXPECT_DOUBLE_EQ(watcher.current().progress(), 0.0);
}

TEST_F(MediaWatcherTest, AChangeAtThePlayerMovesTheCard)
{
    FakePlayer haruna("org.mpris.MediaPlayer2.haruna");
    ASSERT_TRUE(haruna.start());
    haruna.playing("First Track", "Aasif", 180'000'000);
    ASSERT_TRUE(waitFor([this] { return watcher.current().title == "First Track"; }));

    int heard = 0;
    auto subscription = watcher.changed.connect([&heard] { ++heard; });
    haruna.paused();
    ASSERT_TRUE(waitFor([&heard] { return heard > 0; })) << "the card did not notice the pause";
    EXPECT_FALSE(watcher.current().playing);
    // The track stays: pausing is not stopping.
    EXPECT_EQ(watcher.current().title, "First Track");
}

TEST_F(MediaWatcherTest, ThePlayingPlayerTakesTheCardFromTheIdleOne){
    FakePlayer cmus("org.mpris.MediaPlayer2.cmus");
    FakePlayer spotify("org.mpris.MediaPlayer2.spotify");
    ASSERT_TRUE(cmus.start());
    ASSERT_TRUE(spotify.start());
    cmus.playing("Cmus Track", "Nobody", 120'000'000);
    ASSERT_TRUE(waitFor([this] { return watcher.current().player == "cmus"; }));

    spotify.playing("Spotify Track", "Somebody", 200'000'000);
    ASSERT_TRUE(waitFor([this] { return watcher.current().title == "Spotify Track"; }))
            << "the player that started did not take the card";
    EXPECT_EQ(watcher.current().player, "Spotify");
    EXPECT_EQ(watcher.players().size(), 2u);
}

// The player goes when its thread does, and the card has nothing left to show.
TEST_F(MediaWatcherTest, TheCardEmptiesWhenThePlayerQuits)
{
    {
        FakePlayer mpv("org.mpris.MediaPlayer2.mpv");
        ASSERT_TRUE(mpv.start());
        mpv.playing("Second Wind", "Aasif", 210'000'000);
        ASSERT_TRUE(waitFor([this] { return watcher.current().valid; }));
    }

    ASSERT_TRUE(waitFor([this] { return !watcher.current().valid; }))
            << "the card kept a track whose player quit";
    EXPECT_TRUE(watcher.players().empty());
    EXPECT_TRUE(watcher.current().title.empty());
}
