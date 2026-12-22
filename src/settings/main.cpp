// SPDX-License-Identifier: BSD-3-Clause

#include <cstdio>
#include <cstdlib>
#include <string>

#include "settings/settings_window.h"
#include "ui/application.h"

using namespace cutefish;

namespace {

void printHelp(const char *program)
{
    std::printf("Usage: %s [options]\n"
                "The settings for CuteNotch, the dynamic island for Cutefish.\n"
                "\n"
                "Options:\n"
                "  -h, --help   Show this help.\n"
                "\n"
                "The page speaks to the notch already running, so what you move takes\n"
                "effect at once. With no notch up it writes the island's own file\n"
                "instead, and the island picks it up when it starts.\n",
                program);
}

} // namespace

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            printHelp(argv[0]);
            return 0;
        }
        std::fprintf(stderr, "isle-notch-settings: unknown option '%s'.\n", argument.c_str());
        return 1;
    }

    // A window needs the session to be drawn in. This is not the case for a headless
    // island, which has settings to serve; a person at a tty has nothing to see.
    if (const char *display = std::getenv("WAYLAND_DISPLAY"); !display || !*display) {
        std::fprintf(stderr, "isle-notch-settings: no Wayland session to draw in.\n");
        return 1;
    }

    ui::Application application(argc, argv, ui::Application::Platform::Wayland);
    application.setApplicationId("isle-notch-settings");

    isle::SettingsWindow window(application);
    window.show();
    return application.run();
}
