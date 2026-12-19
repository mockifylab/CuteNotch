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
#include "island/island_window.h"
#include "ui/application.h"
#include "ui/trusted_connection.h"

using namespace cutefish;

namespace {

struct Options
{
    // No island, only the settings and the bus: for a machine with no session, and
    // for a test run that checks the contract.
    bool withoutWindow = false;
    // The descriptor the session left the trusted socket on, or -1.
    int shellFd = -1;
    std::string output;
};

void printHelp(const char *program)
{
    std::printf("Usage: %s [options]\n"
                "A dynamic island for Cutefish, after the Isle Notch design.\n"
                "\n"
                "Options:\n"
                "  -h, --help            Show this help.\n"
                "  --no-window           Serve the settings without drawing an island.\n"
                "  --shell-fd <n>        The descriptor the session left the trusted\n"
                "                        Wayland socket on (ISLE_NOTCH_SHELL_FD).\n"
                "  --output <name>       The wl_output name to hang the island from.\n",
                program);
}

bool readOptions(int argc, char **argv, Options &options)
{
    if (const char *fromEnvironment = std::getenv("ISLE_NOTCH_SHELL_FD"))
        options.shellFd = std::atoi(fromEnvironment);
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
        } else if (value("--shell-fd", held)) {
            options.shellFd = std::atoi(held.c_str());
        } else if (value("--output", held)) {
            options.output = held;
        } else {
            std::fprintf(stderr, "Unknown option '%s'.\n", argument.c_str());
            return false;
        }
    }
    return true;
}

// The band shows the time, which is all the closed island carries.
std::string clockText()
{
    const std::time_t now = std::time(nullptr);
    const std::tm *local = std::localtime(&now);
    if (!local)
        return {};
    char text[16];
    const int hour = local->tm_hour % 12 == 0 ? 12 : local->tm_hour % 12;
    std::snprintf(text, sizeof(text), "%d:%02d %s", hour, local->tm_min,
                  local->tm_hour < 12 ? "AM" : "PM");
    return text;
}

} // namespace

int main(int argc, char **argv)
{
    Options options;
    if (!readOptions(argc, argv, options))
        return 1;

    ui::Application application(argc, argv,
                                options.withoutWindow && options.shellFd < 0 ? ui::Application::Platform::Headless
                                                                             : ui::Application::Platform::Wayland);
    application.setApplicationId("isle-notch");

    // The notch's own file, which the settings window writes and this follows, so a
    // change shows while the island runs.
    isle::NotchConfig config;
    if (!config.followChanges())
        std::fprintf(stderr, "isle-notch: %s is read at start only.\n", config.path().c_str());

    isle::NotchService service(config, application.sessionBus());
    if (application.sessionBus() && !service.serve()) {
        // Another notch is drawing the island already; this one has nothing to do.
        return 0;
    }

    std::unique_ptr<ui::TrustedConnection> trusted;
    if (!options.withoutWindow && options.shellFd >= 0)
        trusted = ui::TrustedConnection::fromFd(options.shellFd);

    isle::IslandWindow window(config, service, trusted.get());
    if (!options.withoutWindow) {
        if (!trusted || !trusted->hasShell()) {
            std::fprintf(stderr,
                         "isle-notch: no trusted shell socket, so no island is drawn."
                         " The session passes one as a descriptor (--shell-fd or ISLE_NOTCH_SHELL_FD).\n");
        } else {
            const auto outputs = trusted->outputs();
            if (outputs.empty()) {
                std::fprintf(stderr, "isle-notch: the session reported no output.\n");
            } else {
                std::string name = outputs.front().name;
                for (const auto &output : outputs) {
                    if (!options.output.empty() && output.name == options.output)
                        name = output.name;
                }
                if (!window.open(name))
                    std::fprintf(stderr, "isle-notch: cannot place the island on %s.\n", name.c_str());
            }
        }
    }

    // The minute the band shows turns over on its own timer, not every frame.
    base::Timer clock(&application.loop());
    clock.onTimeout = [&window] { window.setClock(clockText()); };
    clock.start(std::chrono::seconds(10));

    return application.run();
}
