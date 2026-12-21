// SPDX-License-Identifier: BSD-3-Clause

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/timer.h"
#include "core/metrics.h"
#include "core/notch_config.h"
#include "core/notch_service.h"
#include "core/update_checker.h"
#include "island/island_window.h"
#include "ui/application.h"

using namespace cutefish;

namespace {

// Where the notch says it is allowed to place its own window, which its package fills
// in. The compositor reads the directory rather than naming this program, so the island
// can be replaced without the compositor being rebuilt.
constexpr const char *kPlacementDirectory =
        "/usr/share/cutefish/compositor/window-placement-clients.d";

struct Options
{
    // No island, only the settings and the bus: for a machine with no session, and
    // for a test run that checks the contract.
    bool withoutWindow = false;
    std::string output;
    // Started as an application rather than as the session's helper: the island's own
    // page is what is wanted, whether this process draws it or the running one does.
    bool openSettings = false;
    bool showVersion = false;
};

void printHelp(const char *program)
{
    std::printf("Usage: %s [options]\n"
                "A dynamic island for Cutefish, after the Isle Notch design.\n"
                "\n"
                "Options:\n"
                "  -h, --help            Show this help.\n"
                "  --no-window           Serve the settings without drawing an island.\n"
                "  --settings            Open the island's own page, asking the running\n"
                "                        notch for it when another one is already up.\n"
                "  --version             Say which island this is and leave.\n"
                "  --output <name>       The wl_output name to hang the island from.\n"
                "\n"
                "The island places itself. The compositor grants that to executables\n"
                "listed in /usr/share/cutefish/compositor/window-placement-clients.d/,\n"
                "which this program's package fills in with its own path, so the notch\n"
                "can be replaced without the compositor being rebuilt.\n",
                program);
}

bool readOptions(int argc, char **argv, Options &options)
{
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        const auto value = [&](const std::string &name, std::string &out) {
            if (argument == name) {
                if (i + 1 >= argc) {
                    std::fprintf(stderr, "Missing value after '%s'.\n", argument.c_str());
                    return false;
                }
                out = argv[++i];
                return true;
            }
            if (argument.starts_with(name + "=")) {
                out = argument.substr(name.size() + 1);
                return true;
            }
            return false;
        };
        std::string held;
        if (argument == "-h" || argument == "--help") {
            printHelp(argv[0]);
            return false;
        } else if (argument == "--no-window") {
            options.withoutWindow = true;
        } else if (argument == "--settings") {
            options.openSettings = true;
        } else if (argument == "--version") {
            options.showVersion = true;
        } else if (value("--output", held)) {
            options.output = held;
        } else {
            std::fprintf(stderr, "Unknown option '%s'.\n", argument.c_str());
            return false;
        }
    }
    return true;
}

// The card's strip shows the hour, which the closed band never does.
std::string clockText()
{
    const std::time_t now = std::time(nullptr);
    const std::tm *local = std::localtime(&now);
    if (!local)
        return {};
    char text[16];
    std::snprintf(text, sizeof(text), "%02d:%02d", local->tm_hour, local->tm_min);
    return text;
}

// And the day before it, the way the design puts it: "Sun 20 Dec".
std::string dayText()
{
    const std::time_t now = std::time(nullptr);
    const std::tm *local = std::localtime(&now);
    if (!local)
        return {};
    static const char *kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep",
                                    "Oct", "Nov", "Dec"};
    char text[32];
    std::snprintf(text, sizeof(text), "%s %d %s", kDays[local->tm_wday % 7], local->tm_mday,
                  kMonths[local->tm_mon % 12]);
    return text;
}

} // namespace

int main(int argc, char **argv)
{
    Options options;
    if (!readOptions(argc, argv, options))
        return 1;

    if (options.showVersion) {
        std::printf("isle-notch %s\n", isle::kVersion);
        return 0;
    }

    // With no compositor to draw on there is no island to make, but the settings
    // are still worth serving, and an application asked for its page can still be
    // handed to the notch that is already up. Only Wayland needs the display.
    if (const char *display = std::getenv("WAYLAND_DISPLAY"); !display || !*display)
        options.withoutWindow = true;

    // A headless island draws nothing but still answers for its settings, which is
    // what a machine with no session has to fall back on. The toolkit only connects
    // a headless application to the bus when it is told to, and only before it is
    // made.
    if (options.withoutWindow)
        ui::Application::setHeadlessSessionBus(true);

    ui::Application application(argc, argv,
                                options.withoutWindow ? ui::Application::Platform::Headless
                                                      : ui::Application::Platform::Wayland);
    application.setApplicationId("isle-notch");

    // The notch's own file, which the settings window writes and this follows, so a
    // change shows while the island runs.
    isle::NotchConfig config;
    if (!config.followChanges())
        std::fprintf(stderr, "isle-notch: %s is read at start only.\n", config.path().c_str());

    isle::NotchService service(config, application.sessionBus());
    if (application.sessionBus() && !service.serve()) {
        // Another notch is drawing the island already. Asked for the page, this one asks
        // the running island to open it and then leaves; otherwise it has nothing to do.
        if (!options.openSettings)
            return 0;
        base::dbus::Proxy notch(application.sessionBus(), isle::NotchService::kService,
                                isle::NotchService::kPath, isle::NotchService::kService);
        notch.setTimeout(std::chrono::seconds(2));
        // A notch that has hung or just gone would otherwise hold the application the
        // icon was started for, so the asking is given a moment of its own.
        base::Timer leave(&application.loop());
        leave.setSingleShot(true);
        leave.onTimeout = [&application] { application.quit(1); };
        leave.start(std::chrono::milliseconds(2500));
        // Held to the end of the scope: dropping it would unregister the reply, which is
        // the only thing that tells this process the running island answered.
        const auto asked = notch.callAsync(
                "openSettings",
                [&application, &leave](const base::dbus::Reply &came) {
                    leave.stop();
                    application.quit(came ? 0 : 1);
                });
        return application.run();
    }

    isle::IslandWindow window(config, service);
    if (!options.withoutWindow) {
        const auto screens = application.screens();
        if (screens.empty()) {
            std::fprintf(stderr, "isle-notch: the session reported no screen.\n");
        } else {
            std::string name = screens.front().name;
            for (const auto &screen : screens) {
                if (!options.output.empty() && screen.name == options.output)
                    name = screen.name;
            }
            if (!window.open(name)) {
                std::fprintf(stderr, "isle-notch: cannot place the island on %s.\n", name.c_str());
            } else {
                if (!window.placed()) {
                    std::fprintf(stderr,
                                 "isle-notch: the compositor will not let the island place itself, so it"
                                 " sits where the window manager put it. Name this executable in"
                                 " %s, or run a compositor that reads that directory.\n",
                                 kPlacementDirectory);
                }
                // Started as an application, and the only notch: this one draws the page
                // it was asked for.
                if (options.openSettings)
                    window.showSettings();
            }
        }
    }

    // The minute and the day the card's strip shows turn over on their own timer,
    // not every frame.
    base::Timer clock(&application.loop());
    clock.onTimeout = [&window] { window.setClock(clockText(), dayText()); };
    clock.start(std::chrono::seconds(10));

    return application.run();
}
