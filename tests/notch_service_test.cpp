// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/settings.h"
#include "base/timer.h"
#include "core/notch_config.h"
#include "core/notch_service.h"

using namespace cutefish::base;
using namespace cutefish::isle;

namespace {

// One loop for the binary: the session connection the tests call over is made on
// first use and goes with the loop it was made on.
struct BusEnvironment : ::testing::Environment
{
    void SetUp() override { loop = std::make_unique<EventLoop>(); }
    void TearDown() override { loop.reset(); }

    std::unique_ptr<EventLoop> loop;
};

[[maybe_unused]] ::testing::Environment *const bus_environment
        = ::testing::AddGlobalTestEnvironment(new BusEnvironment);

// Runs this thread's loop until the condition holds, for a reply, a property, or
// a change signal to arrive.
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

// The notch serving on a thread with a connection of its own, as it does in its
// own process, so a test's blocking call is answered while the test waits.
class NotchThread
{
public:
    explicit NotchThread(NotchConfig &config)
        : m_config(config)
    {
    }
    ~NotchThread() { stop(); }

    NotchThread(const NotchThread &) = delete;
    NotchThread &operator=(const NotchThread &) = delete;

    // False when the name is held elsewhere, or when there is no bus.
    [[nodiscard]] bool start()
    {
        std::unique_lock lock(m_mutex);
        m_ready = false;
        m_served = false;
        m_thread = std::thread([this] {
            EventLoop loop;
            std::unique_ptr<dbus::Connection> bus
                    = dbus::Connection::open(dbus::Connection::Bus::Session, &loop);
            // The notch follows the file on its own thread, which is where its
            // values are read from as well.
            m_config.followChanges();
            NotchService service(m_config, bus.get());
            const bool served = bus && service.serve();
            {
                std::lock_guard guard(m_mutex);
                m_loop = &loop;
                m_service = served ? &service : nullptr;
                m_served = served;
                m_ready = true;
            }
            m_readyChanged.notify_all();
            loop.run();
            {
                std::lock_guard guard(m_mutex);
                m_loop = nullptr;
                m_service = nullptr;
            }
        });
        m_readyChanged.wait(lock, [this] { return m_ready; });
        return m_served;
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

    // Runs the task on the notch's own thread, which is where its state belongs.
    void post(std::function<void(NotchService &)> task)
    {
        std::lock_guard guard(m_mutex);
        if (!m_loop || !m_service)
            return;
        NotchService *service = m_service;
        m_loop->post([service, task = std::move(task)] { task(*service); });
    }

private:
    NotchConfig &m_config;
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_readyChanged;
    EventLoop *m_loop = nullptr;
    NotchService *m_service = nullptr;
    bool m_ready = false;
    bool m_served = false;
};

// A notch with a settings file of its own, serving, and a client that reads it the
// way the settings window does.
struct NotchServiceTest : ::testing::Test
{
    void SetUp() override
    {
        char pattern[] = "/tmp/isle-notch-service-XXXXXX";
        const char *made = mkdtemp(pattern);
        ASSERT_TRUE(made != nullptr);
        directory = made;
        path = directory + "/isle-notch.conf";
        ASSERT_TRUE(dbus::Connection::session() != nullptr) << "no session bus to serve on";
        config = std::make_unique<NotchConfig>(path, "");
        thread = std::make_unique<NotchThread>(*config);
        ASSERT_TRUE(thread->start()) << "the notch could not take " << NotchService::kService;
    }

    void TearDown() override
    {
        thread.reset();
        config.reset();
        std::remove(path.c_str());
        ::rmdir(directory.c_str());
    }

    dbus::Proxy client() const
    {
        return {dbus::Connection::session(), NotchService::kService, NotchService::kPath,
                NotchService::kService};
    }

    dbus::VariantMap properties() const
    {
        const dbus::Reply reply = client().getAll();
        EXPECT_FALSE(reply.isError());
        return reply.value<dbus::VariantMap>().value_or(dbus::VariantMap());
    }

    int number(const std::string &name) const
    {
        const auto all = properties();
        const auto value = all.find(name);
        return value == all.end() ? -1 : int(value->second.value<int32_t>(-1));
    }

    std::string directory;
    std::string path;
    std::unique_ptr<NotchConfig> config;
    std::unique_ptr<NotchThread> thread;
};

} // namespace

TEST(NotchServiceStandalone, KeepsItsSettingsWithoutABus)
{
    // A run with nowhere to serve, as headless: the island still draws from the
    // file, and the service says it is not there.
    char pattern[] = "/tmp/isle-notch-nobus-XXXXXX";
    const char *made = mkdtemp(pattern);
    ASSERT_TRUE(made != nullptr);
    const std::string directory = made;
    const std::string path = directory + "/isle-notch.conf";
    NotchConfig config(path, "");
    NotchService service(config, nullptr);
    EXPECT_FALSE(service.serve());
    EXPECT_FALSE(service.isServing());
    EXPECT_EQ(service.menuBarHeight(), int(bar::kHeight));
    std::remove(path.c_str());
    ::rmdir(directory.c_str());
}

TEST_F(NotchServiceTest, ServesEveryPropertyTheWindowReads)
{
    const dbus::VariantMap all = properties();
    for (const char *name : {"enabled", "shape", "expandedWidth", "cornerRadius", "media", "timers",
                             "assistant", "bot", "peek", "indicator", "shelf", "shelfDays", "height"})
        EXPECT_NE(all.find(name), all.end()) << "no property named " << name;
    // The kinds the window's reader takes: a bool, a word, whole pixels.
    EXPECT_TRUE(all.at("enabled").value<bool>(false));
    EXPECT_EQ(all.at("shape").value<std::string>(), "auto");
    EXPECT_EQ(all.at("expandedWidth").value<int32_t>(-1), 720);
    EXPECT_EQ(all.at("cornerRadius").value<int32_t>(-1), 22);
    EXPECT_EQ(all.at("shelfDays").value<int32_t>(-1), 7);
    // The band is as tall as the menu bar, which is what the page reads out.
    EXPECT_EQ(all.at("height").value<int32_t>(-1), int(bar::kHeight));
}

TEST_F(NotchServiceTest, WritesWhatTheWindowSetsIntoItsOwnFile)
{
    std::vector<std::string> heard;
    dbus::Match watch = client().onSignal("expandedWidthChanged",
                                          [&heard](const dbus::Message &signal) {
                                              heard.push_back(signal.argument<std::string>().value_or(""));
                                          });
    const dbus::Reply reply = client().call("setExpandedWidth", int32_t(520));
    ASSERT_FALSE(reply.isError()) << reply.error().message;
    EXPECT_TRUE(waitFor([&] { return number("expandedWidth") == 520; }));
    // The change is said on the bus, with the value the window set.
    ASSERT_TRUE(waitFor([&] { return !heard.empty(); }));
    EXPECT_EQ(heard.front(), "520");
    // And it is in the file, which is how it outlives the notch.
    const Settings file(path);
    EXPECT_EQ(file.intValue("Island/expandedWidth"), 520);
}

TEST_F(NotchServiceTest, RefusesWhatDoesNotFitAndKeepsWhatItHad)
{
    const dbus::Reply reply = client().call("setExpandedWidth", int32_t(200));
    ASSERT_TRUE(reply.isError());
    EXPECT_EQ(reply.error().name, NotchService::kRejected);
    // The reason names the bounds, which is what the page shows the user.
    EXPECT_NE(reply.error().message.find("360"), std::string::npos);
    EXPECT_EQ(number("expandedWidth"), 720);

    const dbus::Reply shape = client().call("setShape", std::string("square"));
    ASSERT_TRUE(shape.isError());
    EXPECT_NE(shape.error().message.find("compact"), std::string::npos);
    EXPECT_EQ(properties().at("shape").value<std::string>(), "auto");

    const dbus::Reply radius = client().call("setCornerRadius", int32_t(44));
    ASSERT_TRUE(radius.isError());
    EXPECT_EQ(properties().at("cornerRadius").value<int32_t>(-1), 22);
}

TEST_F(NotchServiceTest, TakesTheShapeAndSwitchesItAsksFor)
{
    EXPECT_FALSE(client().call("setShape", std::string("compact")).isError());
    EXPECT_FALSE(client().call("setMedia", false).isError());
    EXPECT_FALSE(client().call("setShelfDays", int32_t(3)).isError());
    EXPECT_TRUE(waitFor([&] {
        const dbus::VariantMap all = properties();
        return all.at("shape").value<std::string>() == "compact" && !all.at("media").value<bool>(true)
                && all.at("shelfDays").value<int32_t>(-1) == 3;
    }));
}

TEST_F(NotchServiceTest, FollowsAHandEditInTheFile)
{
    std::vector<std::string> heard;
    dbus::Match watch
            = client().onSignal("cornerRadiusChanged", [&heard](const dbus::Message &signal) {
                  heard.push_back(signal.argument<std::string>().value_or(""));
              });
    // Someone changed the file rather than the page. The notch watches it, so the
    // property moves and the page hears about it.
    Settings file(path);
    file.setValue("Island/cornerRadius", std::string_view("25"));
    file.sync();
    ASSERT_TRUE(waitFor([&] { return number("cornerRadius") == 25; }));
    EXPECT_TRUE(waitFor([&] { return !heard.empty(); }));
    EXPECT_EQ(heard.front(), "25");
}

TEST_F(NotchServiceTest, ReportsTheHeightTheMenuBarKeeps)
{
    std::vector<std::string> heard;
    dbus::Match watch = client().onSignal("heightChanged", [&heard](const dbus::Message &signal) {
        heard.push_back(signal.argument<std::string>().value_or(""));
    });
    thread->post([](NotchService &service) { service.setMenuBarHeight(30); });
    EXPECT_TRUE(waitFor([&] { return number("height") == 30; }));
    ASSERT_TRUE(waitFor([&] { return !heard.empty(); }));
    EXPECT_EQ(heard.front(), "30");
    // The height is not a setting: the window has no way to write it.
    EXPECT_TRUE(client().call("setHeight", int32_t(40)).isError());
}

TEST_F(NotchServiceTest, LeavesTheNameToTheNotchAlreadyRunning)
{
    // The autostart entry and a hand-started notch: the second one gives up rather
    // than drawing a second island over the first.
    NotchService second(*config, dbus::Connection::session());
    EXPECT_FALSE(second.serve());
    EXPECT_FALSE(second.isServing());
}
