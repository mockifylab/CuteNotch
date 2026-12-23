// SPDX-License-Identifier: BSD-3-Clause

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/metrics.h"
#include "core/update_checker.h"
#include "settings/settings_view.h"
#include "ui/application.h"
#include "ui/image.h"
#include "ui/theme.h"
#include "ui/window.h"

using namespace cutefish;

// settings-capture DIR
//
// Draws the settings page as it would sit on the desktop, in both appearances and for
// every group its bar can switch to, and writes one png each. A page whose ink nobody can
// see until a session hands a socket over is a page nobody can review, so this makes the
// pictures to argue about.
namespace {

constexpr uint64_t kFrameNs = 1000000000;

struct Shot
{
    const char *name;
    isle::Section section;
    // Whether a notch answers on the bus, which is what the bar's state pill and the About
    // page both say plainly.
    bool serving;
    // Whether an update check has come back, and what it found.
    bool checked;
    // Whether the island is drawing at all, which is what the banner's picture dims for.
    bool enabled = true;
    // How the housing is cut, so the preview can be seen doing something other than the
    // default in every picture.
    int corner = 22;
    bool ears = true;
};

const Shot kShots[] = {
    {"island", isle::Section::Island, true, false, true, 22, true},
    {"island-square", isle::Section::Island, true, false, true, 9, false},
    {"island-hidden", isle::Section::Island, true, false, false, 22, true},
    {"modules", isle::Section::Modules, true, false},
    {"updates", isle::Section::Updates, true, true},
    {"about", isle::Section::About, true, false},
    {"no-island", isle::Section::About, false, false},
};

isle::IslandState say(Shot shot)
{
    isle::IslandState state;
    state.serving = shot.serving;
    state.enabled = true;
    state.media = true;
    state.timers = true;
    state.assistant = false;
    state.bot = false;
    state.peek = true;
    state.indicator = true;
    state.shelf = true;
    state.shelfDays = 7;
    state.eyes = true;
    state.concave = true;
    state.cornerRadius = 22;
    state.height = 28;
    state.version = isle::kVersion;
    state.enabled = shot.enabled;
    state.cornerRadius = shot.corner;
    state.concave = shot.ears;
    state.updateRepo = "mockifylab/CuteNotch";
    if (shot.checked)
        state.updateLine = "Version 0.2.0 is published, and this is " + state.version + ". "
                           "Take it from github.com/mockifylab/CuteNotch/releases/latest";
    return state;
}

} // namespace

int main(int argc, char **argv)
{
    const std::string directory = argc > 1 ? argv[1] : "settings-capture";
    ui::Application application(argc, argv, ui::Application::Platform::Headless);
    application.setApplicationId("isle-notch-settings-capture");

    std::vector<std::string> written;
    for (const bool dark : {false, true}) {
        ui::Theme::setCurrent(dark ? ui::Theme::dark() : ui::Theme::light());
        for (const Shot &shot : kShots) {
            ui::Window window;
            window.setTitle("CuteNotch");
            // The colour the compositor's own glass would be over: the page's inks are
            // translucent, and judged against nothing they read as flat grey.
            window.setBackgroundColor(ui::Theme::current().background);
            window.resize({isle::SettingsView::kWidth, isle::SettingsView::kHeight});
            auto page = std::make_unique<isle::SettingsView>();
            page->setSection(shot.section);
            page->setState(say(shot));
            // The pair in the picture come up on a fade of their own, so a frame grabbed the
            // instant the page was made would catch them at nothing. One fade's worth and they
            // are whole, and no idle move is due yet, so the pictures say the same face every
            // time they are made.
            page->advanceEyes(isle::companion::kYieldSeconds);
            window.setContentView(std::move(page));
            window.show();
            const std::string name = directory + "/" + (dark ? "dark-" : "light-") + shot.name;
            if (window.grab(kFrameNs).savePng(name + ".png"))
                written.push_back(name + ".png");
            else
                std::fprintf(stderr, "settings-capture: could not write %s.png\n", name.c_str());
        }
    }

    for (const std::string &path : written)
        std::printf("%s\n", path.c_str());
    return written.size() == std::size(kShots) * 2 ? 0 : 1;
}
