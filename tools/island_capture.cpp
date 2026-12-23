// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/island_layout.h"
#include "core/metrics.h"
#include "core/update_checker.h"
#include "island/island_view.h"
#include "ui/application.h"
#include "ui/image.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace cutefish;

// island-capture DIR [WALLPAPER] [RELEASE WORDS]
//
// Draws the island the way the session would: its ink over a real wallpaper, at a
// strip the width of the menu bar, for every state and for the frames the springs
// pass through between them. It writes one png per frame, one filmstrip of all of
// them, and a text file with the numbers behind each. Nothing here needs Wayland
// placement, so it shows what the island looks like before the session can hand a
// shell socket over.
namespace {

constexpr uint64_t kFrameNs = 1000000000;
constexpr double kFrameSeconds = 0.016;
// Wide enough for the design's card, so a frame can be judged whole rather than as
// the middle of it.
constexpr int kStripWidth = 1200;
// How tall a row of the sheet is: the band's line plus the card that hangs from it.
constexpr int kRowHeight = int(isle::bar::kHeight) + 300;

ui::Image wallpaperOrFallback(const std::string &path, int width, int height)
{
    ui::Image file;
    if (!path.empty())
        file = ui::Image::fromFile(path);
    ui::Image out(width, height);
    // Nearest pixel: the strip is a backdrop, not something to inspect.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (file.isNull()) {
                const uint32_t shade = 0xffu << 24 | 0x4a << 16 | 0x5a << 8 | 0x7a;
                out.bits()[size_t(y) * width + x] = shade;
                continue;
            }
            const int sx = std::min(file.width() - 1, x * file.width() / width);
            const int sy = std::min(file.height() - 1, y * file.height() / height);
            out.bits()[size_t(y) * width + x] = file.bits()[size_t(sy) * file.width() + sx];
        }
    }
    return out;
}

// The island's ink, drawn over the strip: source-over onto an opaque backdrop.
void blend(ui::Image &onto, const ui::Image &over, int left, int top)
{
    for (int y = 0; y < over.height(); ++y) {
        const int dy = top + y;
        if (dy < 0 || dy >= onto.height())
            continue;
        for (int x = 0; x < over.width(); ++x) {
            const int dx = left + x;
            if (dx < 0 || dx >= onto.width())
                continue;
            const uint32_t src = over.bits()[size_t(y) * over.width() + x];
            const uint32_t dst = onto.bits()[size_t(dy) * onto.width() + dx];
            const double sa = ((src >> 24) & 0xff) / 255.0;
            if (sa <= 0.0)
                continue;
            uint32_t mixed = 0xffu << 24;
            for (const int shift : {16, 8, 0}) {
                const double s = ((src >> shift) & 0xff) / 255.0;
                const double d = ((dst >> shift) & 0xff) / 255.0;
                const uint32_t channel = uint32_t((s * sa + d * (1.0 - sa)) * 255.0 + 0.5);
                mixed |= channel << shift;
            }
            onto.bits()[size_t(dy) * onto.width() + dx] = mixed;
        }
    }
}

struct Frame
{
    std::string name;
    ui::Image ink;
    // Where the ink sits inside the window's box, which is what the window pins
    // to the output's top edge.
    double inkOffset = 0;
    double boxWidth = 0;
    isle::IslandShape shape;
};

// One window, reused: the box and the ink change per frame, as they do on screen.
// `held` is the room the window is keeping, which is the session's own rule rather
// than the layout's answer: grown for whatever the springs still have to travel and
// handed back only once they have landed. A box cut back to the band on the frame the
// close begins clips the card's ink off mid-move, which is the jump, not the motion.
Frame shoot(ui::Window &window, isle::IslandView &view, const isle::IslandLayout &layout,
            const std::string &name, ui::SizeF &held)
{
    const isle::IslandShape shape = layout.shape();
    const ui::SizeF want = layout.box();
    if (layout.settled())
        held = want;
    else {
        held.width = std::max(held.width, want.width);
        held.height = std::max(held.height, want.height);
    }
    const ui::PointF offset = layout.inkOffsetFor(held);
    window.resize(held);
    view.setShape(shape);
    view.setGeometry({offset.x, 0, shape.size.width, shape.size.height});
    view.setContentProgress(layout.contentProgress());
    // The same silhouette the real window asks the compositor to clip to.
    window.setBodyShape(isle::islandOutline(shape).translated(offset.x, 0));
    Frame frame {name, window.grab(kFrameNs), offset.x, held.width, shape};
    return frame;
}

// A cover the card can load from disk, so the file:// path the watcher reports is
// the one the ink reads.
std::string writeCover(const std::string &directory)
{
    const int side = 300;
    ui::Image art(side, side);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const uint32_t r = uint32_t(28 + 92 * x / side);
            const uint32_t g = uint32_t(20 + 40 * y / side);
            const uint32_t b = uint32_t(64 + 150 * (side - y) / side);
            art.bits()[size_t(y) * side + x] = 0xffu << 24 | r << 16 | g << 8 | b;
        }
    }
    const std::string path = std::filesystem::absolute(directory + "/cover.png").string();
    return art.savePng(path) ? "file://" + path : std::string();
}

isle::NowPlaying track(const std::string &artUri, const std::string &title, const std::string &artist)
{
    isle::NowPlaying came;
    came.valid = true;
    came.playing = true;
    came.player = "VLC";
    came.title = title;
    came.artist = artist;
    came.album = "Night Shift";
    came.artUri = artUri;
    // 4:14 long, a third of the way in.
    came.lengthUs = 254'000'000;
    came.positionUs = 88'000'000;
    return came;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s DIR [WALLPAPER]\n", argv[0]);
        return 1;
    }
    ui::Application application(argc, argv, ui::Application::Platform::Headless);
    application.setApplicationId("isle-notch-capture");

    const std::string directory = argv[1];
    const std::string wallpaper = argc > 2 ? argv[2] : std::string();

    ui::Window window;
    window.setTitle("Isle Notch");
    window.setBackgroundColor(ui::Color {0, 0, 0, 0});
    window.setCastsShadow(false);
    window.setContentView(std::make_unique<ui::View>());
    isle::IslandView &view = *window.contentView()->addChild<isle::IslandView>();
    // The same moment the design's screenshots were taken.
    view.setDate("Sun 20 Dec");
    view.setTime("09:27");
    window.show();

    isle::NotchConfig::Values values;
    values.shape = "auto";
    values.expandedWidth = 720;
    view.setRoom(double(values.expandedWidth));
    values.cornerRadius = 22;

    std::vector<Frame> frames;
    // The room the window keeps, shared by every frame: see shoot().
    ui::SizeF held {};
    std::string dump;

    // The band as it sits all day, then the frames of each move.
    isle::IslandLayout layout;
    layout.setSettings(values);
    layout.setOutput({1920, 1080});
    layout.setContentWidth(isle::bar::kClockAloneWidth);
    layout.setState(isle::IslandState::Compact);
    layout.snap();
    frames.push_back(shoot(window, view, layout, "band", held));
    dump += "band compact settled=" + std::string(layout.settled() ? "yes" : "no") + "\n";

    // The companion. The pair fades in over the yield's clock, so the band is stepped
    // along until they are whole; what they do after that is their own choice, which is
    // why the blink and the glance are waited for rather than asked for.
    {
        for (int i = 0; i < 8; ++i)
            view.advanceInk(0.033);
        frames.push_back(shoot(window, view, layout, "band-eyes", held));

        bool sawBlink = false;
        bool sawGlance = false;
        for (int i = 0; i < int(180.0 / 0.033) && !(sawBlink && sawGlance); ++i) {
            view.advanceInk(0.033);
            const isle::CompanionEyes::Look look = view.look();
            if (!sawBlink && look.openness < 0.7) {
                frames.push_back(shoot(window, view, layout, "band-eyes-blink", held));
                sawBlink = true;
            } else if (!sawGlance && std::abs(look.glance) > 2.5) {
                frames.push_back(shoot(window, view, layout, "band-eyes-glance", held));
                sawGlance = true;
            }
        }
        dump += "eyes blink=" + std::string(sawBlink ? "yes" : "no")
                + " glance=" + std::string(sawGlance ? "yes" : "no") + "\n";

        // A machine left alone: the pair flat, and the z up and away from them.
        view.advanceInk(isle::companion::kAfkSeconds + 1.4);
        frames.push_back(shoot(window, view, layout, "band-eyes-sleepy", held));
        view.noteActivity();
        for (int i = 0; i < 8; ++i)
            view.advanceInk(0.033);
    }

    // The welcome: the same band, stretched sideways for the word, on the springs rather
    // than landed, so the frame shows what the session says coming back.
    {
        layout.setWelcome(true);
        view.setWelcoming(true);
        int step = 0;
        for (int i = 0; i < 60; ++i) {
            const bool moving = layout.advance(kFrameSeconds);
            view.advanceInk(kFrameSeconds);
            if (i % 10 == 0 || !moving) {
                char name[64];
                std::snprintf(name, sizeof(name), "welcome-%02d", step++);
                frames.push_back(shoot(window, view, layout, name, held));
            }
            if (!moving)
                break;
        }
        frames.push_back(shoot(window, view, layout, "band-welcome", held));
        dump += "welcome settled=" + std::string(layout.settled() ? "yes" : "no") + "\n";
        layout.setWelcome(false);
        layout.snap();
        view.setWelcoming(false);
    }

    // The music the watcher reports: the card shows it, while the band is too short
    // for anything but its own line.
    const std::string art = writeCover(directory);
    view.setNowPlaying(track(art, "Midnight Patrol", "The Isles"));

    isle::Telemetry machine;
    machine.cpu = 0.28;
    machine.memory = 0.61;
    machine.memoryUsed = 9.8e9;
    machine.memoryTotal = 16.0e9;
    machine.battery = 74;
    machine.charging = false;
    machine.network = "wlan0";
    machine.netDown = 2.4 * 1024 * 1024;
    machine.netUp = 128 * 1024;
    machine.brightness = 0.6;
    machine.keyboard = 0.67;
    machine.volume = 0.45;
    // The Controls page's pills: a sink that is not muted and a display that can be warmed
    // but is not, so two of the four are lit and the page says what the machine says.
    machine.muted = false;
    machine.nightLight = true;
    machine.nightShift = false;
    machine.hasQuiet = true;
    machine.quiet = false;
    // The System page's foot. The harness is told rather than reading the machine itself, so a
    // picture of the card is the same picture whoever made it and whatever they had running.
    machine.diskUsed = 214.0 * 1024 * 1024 * 1024;
    machine.diskTotal = 477.0 * 1024 * 1024 * 1024;
    machine.thermal = 54;
    // The load the System page draws its sparkline from: the card keeps what it is told, so
    // a history is what a machine that has been running for a minute reads as.
    for (int i = 0; i < 14; ++i) {
        machine.cpu = 0.28 + 0.22 * std::sin(double(i) * 0.7);
        view.setTelemetry(machine);
    }
    machine.cpu = 0.28;
    view.setTelemetry(machine);

    // What the island says about itself on its own page: the numbers this run actually
    // has, rather than the design's promises.
    // What the desktop's centre would say, written by hand so the sheet shows the page with
    // something on it. The island reads the real file; the capture does not, because a
    // screenshot of whatever happened to be on the machine is not a design reference.
    const std::vector<isle::Notice> said {
            {"Build Finished", "cutefish-shell-0.12 installed. Restart to take it.", "Settings", 40.0},
            {"Main-Top Menu", "The Agent finished this turn.", "Qoder App", 62.0 * 12},
            {"Battery Low", "6% left and the charger is not in.", "Power", 60.0 * 60 * 3},
            {"Weekly Note", "The widget grid takes three sizes now.", "Notes", 60.0 * 60 * 27},
    };
    view.setNotices(said);

    // The shelf's own two halves, likewise written by hand. The pictures are files the
    // desktop ships, so the thumbnail a row draws is a real decode of a real file rather than
    // a grey box standing in for one; the names are what the history would have said.
    // text, path, whether it was copied as a file, whether it is a picture, how long ago
    const std::vector<isle::Clip> copied {
            {"git commit -m \"The shelf reads the desktop's own history\"", {}, false, false,
             45.0},
            {"Reion Wong <reionwong@gmail.com>", {}, false, false, 60.0 * 22},
            {"SPDX-License-Identifier: BSD-3-Clause", {}, false, false, 60.0 * 60 * 5},
            {"The notch is 28 pixels because the menu bar is.", {}, false, false, 60.0 * 60 * 30},
            {"Image · jpeg", "/usr/share/backgrounds/cutefishos/wallpaper-10.jpg", true, true,
             60.0 * 8},
            {"Muhammad Irfan Ullah - CV.pdf", "/home/cosmire/Desktop/Muhammad Irfan Ullah - CV.pdf",
             true, false, 60.0 * 60 * 20},
            {"Image · jpeg", "/usr/share/backgrounds/cutefishos/default.jpg", true, true,
             60.0 * 60 * 26},
            {"helium-bin_0.23.4.1-1_amd64.deb", "/home/cosmire/Downloads/helium-bin_0.23.4.1-1_amd64.deb",
             true, false, 60.0 * 60 * 50},
    };
    view.setClips(copied);

    isle::Features self;
    self.version = ISLE_NOTCH_VERSION;
    self.concave = true;
    self.placed = true;
    self.bandHeight = isle::bar::kHeight;
    self.cornerRadius = double(values.cornerRadius);
    view.setFeatures(self);

    // The band opens straight into the card: one move, and the frames of it.
    {
        layout.setState(isle::IslandState::Expanded);
        int step = 0;
        for (int i = 0; i < 60; ++i) {
            const bool moving = layout.advance(kFrameSeconds);
            // Six frames of the move, then the landing.
            if (i % 8 == 0 || !moving) {
                char name[64];
                std::snprintf(name, sizeof(name), "card-%02d", step++);
                frames.push_back(shoot(window, view, layout, name, held));
            }
            if (!moving)
                break;
        }
        dump += "card settled=" + std::string(layout.settled() ? "yes" : "no") + "\n";
    }

    // The card's music at rest: the cover, a track with no art at all, and one
    // whose title is too long for the column.
    frames.push_back(shoot(window, view, layout, "media-card", held));
    view.setNowPlaying(track("", "Midnight Patrol", "The Isles"));
    frames.push_back(shoot(window, view, layout, "media-no-art", held));
    view.setNowPlaying(track(art, "A Title Far Too Long For This Card To Hold",
                             "An Artist With A Long Name As Well"));
    frames.push_back(shoot(window, view, layout, "media-long", held));
    view.setNowPlaying({});
    frames.push_back(shoot(window, view, layout, "media-none", held));
    // The record is back for the pages, which are judged with a track on the machine
    // rather than with the card's own empty state.
    view.setNowPlaying(track(art, "Midnight Patrol", "The Isles"));

    // One frame per page, so each can be set against its own screenshot. The card
    // is already landed, so only the page changes — and a page changes the ink's width
    // as well, which is what the window aims its springs at when a tab is picked. The
    // room stays the one the card opened with.
    const std::pair<const char *, isle::Tab> pages[] = {
        {"tab-music", isle::Tab::Music},
        {"tab-focus", isle::Tab::Focus},
        {"tab-notifications", isle::Tab::Notifications},
        {"tab-shelf", isle::Tab::Shelf},
        {"tab-calendar", isle::Tab::Calendar},
        {"tab-controls", isle::Tab::Controls},
        {"tab-system", isle::Tab::System},
        {"tab-overview", isle::Tab::Overview},
    };
    for (const auto &[name, tab] : pages) {
        layout.setCardExtent(isle::state::cardWidthShare(size_t(tab)));
        layout.snap();
        view.setTab(tab);
        frames.push_back(shoot(window, view, layout, name, held));
    }
    // The shelf's other half, which the page only reaches by its own segment: the files and
    // the pictures, each picture with the face it was copied from.
    layout.setCardExtent(isle::state::cardWidthShare(size_t(isle::Tab::Shelf)));
    layout.snap();
    view.setTab(isle::Tab::Shelf);
    view.setShelfSegment(1);
    frames.push_back(shoot(window, view, layout, "tab-shelf-files", held));
    view.setShelfSegment(0);

    view.setTab(isle::Tab::Music);
    layout.setCardExtent(isle::state::cardWidthShare(0));
    view.setNowPlaying(track(art, "Midnight Patrol", "The Isles"));

    // The way back, frame by frame: the close judged against the open it reverses.
    {
        layout.setState(isle::IslandState::Compact);
        int step = 0;
        for (int i = 0; i < 60; ++i) {
            const bool moving = layout.advance(kFrameSeconds);
            if (i % 6 == 0 || !moving) {
                char name[64];
                std::snprintf(name, sizeof(name), "back-%02d", step++);
                frames.push_back(shoot(window, view, layout, name, held));
            }
            if (!moving)
                break;
        }
        dump += "back settled=" + std::string(layout.settled() ? "yes" : "no") + "\n";
    }

    // The three idle shapes, at rest.
    for (const char *shape : {"compact", "auto", "wide"}) {
        values.shape = shape;
        layout.setSettings(values);
        layout.setContentWidth(shape[0] == 'a' ? isle::bar::kClockAloneWidth
                                               : (shape[0] == 'c' ? isle::bar::kInBarWidth
                                                                   : isle::bar::kHangingWidth));
        layout.setState(isle::IslandState::Compact);
        layout.snap();
        frames.push_back(shoot(window, view, layout, std::string("shape-") + shape, held));
    }

    // The tab the island leaves when it is turned off.
    layout.setState(isle::IslandState::Rest);
    layout.snap();
    frames.push_back(shoot(window, view, layout, "rest-tab", held));

    int written = 0;
    for (const Frame &frame : frames) {
        const std::string path = directory + "/" + frame.name + ".png";
        if (!frame.ink.isNull() && frame.ink.savePng(path))
            ++written;
        char line[256];
        std::snprintf(line, sizeof(line),
                      "%-12s ink %.0fx%.0f r=%.1f shoulder=%.1f pill=%s box=%.0f offset=%.0f\n",
                      frame.name.c_str(), frame.shape.size.width, frame.shape.size.height,
                      frame.shape.radius, frame.shape.shoulder, frame.shape.pill ? "yes" : "no",
                      frame.boxWidth, frame.inkOffset);
        dump += line;
    }

    // One strip with every frame in it, each hung from a bar-height line.
    ui::Image strip = wallpaperOrFallback(wallpaper, kStripWidth, kRowHeight);
    ui::Image sheet(kStripWidth, kRowHeight * int(frames.size()));
    for (size_t i = 0; i < frames.size(); ++i) {
        const int top = int(i) * kRowHeight;
        for (int y = 0; y < kRowHeight; ++y)
            for (int x = 0; x < kStripWidth; ++x)
                sheet.bits()[size_t(top + y) * kStripWidth + x] =
                    strip.bits()[size_t(y) * kStripWidth + x];
        // A hairline where the menu bar ends, so the band's height can be judged.
        for (int x = 0; x < kStripWidth; ++x) {
            const uint32_t pixel = sheet.bits()[size_t(top + int(isle::bar::kHeight)) * kStripWidth + x];
            sheet.bits()[size_t(top + int(isle::bar::kHeight)) * kStripWidth + x] =
                (pixel & 0x00ffffffu) | (0x60u << 24);
        }
        const Frame &frame = frames[i];
        if (frame.ink.isNull())
            continue;
        blend(sheet, frame.ink, (kStripWidth - frame.ink.width()) / 2, top);
    }
    const bool sheetSaved = sheet.savePng(directory + "/island-sheet.png");

    // The frames worth reading whole over the backdrop rather than as a row of the
    // strip: the record's card, the pages, the band with its pair in it and the welcome.
    for (const Frame &frame : frames) {
        const std::string &name = frame.name;
        const bool whole = name.starts_with("media-") || name.starts_with("tab-")
                || name.starts_with("band-eyes") || name == "band-welcome";
        if (!whole || frame.ink.isNull())
            continue;
        // A band is judged on its own line, so its picture is that line and a little of what
        // hangs below it; anything that leans past the bar gets the whole row.
        const bool band = frame.ink.height() <= int(isle::bar::kHeight) + 1;
        const int tall = band ? 5 * int(isle::bar::kHeight) : kRowHeight;
        ui::Image over = wallpaperOrFallback(wallpaper, kStripWidth, tall);
        blend(over, frame.ink, (kStripWidth - frame.ink.width()) / 2, 0);
        over.savePng(directory + "/" + name + "-over.png");
    }

    if (FILE *file = fopen((directory + "/island-frames.txt").c_str(), "w")) {
        fputs(dump.c_str(), file);
        fclose(file);
    }
    std::printf("isle-notch-capture: %d frames, sheet %s\n", written,
                sheetSaved ? "written" : "failed");
    return written ? 0 : 1;
}
