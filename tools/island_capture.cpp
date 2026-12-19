// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/island_layout.h"
#include "core/metrics.h"
#include "island/island_view.h"
#include "ui/application.h"
#include "ui/image.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace cutefish;

// island-capture DIR [WALLPAPER]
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
// The strip is the menu bar's height, which is what the band must match.
constexpr int kStripWidth = 640;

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
Frame shoot(ui::Window &window, isle::IslandView &view, const isle::IslandLayout &layout,
            const std::string &name, double glass)
{
    const isle::IslandShape shape = layout.shape();
    const ui::SizeF box = layout.box();
    const ui::PointF offset = layout.inkOffset();
    window.resize(box);
    view.setShape(shape);
    view.setGeometry({offset.x, 0, shape.size.width, shape.size.height});
    view.setGlass(glass);
    // The same silhouette the real window asks the compositor to clip to.
    window.setBodyShape(isle::islandOutline(shape).translated(offset.x, 0));
    Frame frame {name, window.grab(kFrameNs), offset.x, box.width, shape};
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
    const std::string clock = "9:41 AM";

    ui::Window window;
    window.setTitle("Isle Notch");
    window.setBackgroundColor(ui::Color {0, 0, 0, 0});
    window.setCastsShadow(false);
    window.setContentView(std::make_unique<ui::View>());
    isle::IslandView &view = *window.contentView()->addChild<isle::IslandView>();
    view.setClock(clock);
    window.show();

    isle::NotchConfig::Values values;
    values.shape = "auto";
    values.expandedWidth = 420;
    values.cornerRadius = 22;
    values.glass = 0.85;

    std::vector<Frame> frames;
    std::string dump;

    // The band as it sits all day, then the frames of each move.
    isle::IslandLayout layout;
    layout.setSettings(values);
    layout.setOutput({1920, 1080});
    layout.setContentWidth(isle::bar::kClockAloneWidth);
    layout.setState(isle::IslandState::Compact);
    layout.snap();
    frames.push_back(shoot(window, view, layout, "band", values.glass));
    dump += "band compact settled=" + std::string(layout.settled() ? "yes" : "no") + "\n";

    // The music the watcher reports: the card shows it, while the band and the
    // peek are too short for the block and keep the clock.
    const std::string art = writeCover(directory);
    view.setNowPlaying(track(art, "Midnight Patrol", "The Isles"));

    const std::pair<const char *, isle::IslandState> moves[] = {
        {"peek", isle::IslandState::Peek},
        {"card", isle::IslandState::Expanded},
    };
    for (const auto &[prefix, state] : moves) {
        layout.setState(state);
        int step = 0;
        for (int i = 0; i < 60; ++i) {
            const bool moving = layout.advance(kFrameSeconds);
            // Six frames of the move, then the landing.
            if (i % 8 == 0 || !moving) {
                char name[64];
                std::snprintf(name, sizeof(name), "%s-%02d", prefix, step++);
                frames.push_back(shoot(window, view, layout, name, values.glass));
            }
            if (!moving)
                break;
        }
        dump += std::string(prefix) + " settled=" + std::string(layout.settled() ? "yes" : "no") + "\n";
    }

    // The card's music at rest: the cover, a track with no art at all, and one
    // whose title is too long for the column.
    frames.push_back(shoot(window, view, layout, "media-card", values.glass));
    view.setNowPlaying(track("", "Midnight Patrol", "The Isles"));
    frames.push_back(shoot(window, view, layout, "media-no-art", values.glass));
    view.setNowPlaying(track(art, "A Title Far Too Long For This Card To Hold",
                             "An Artist With A Long Name As Well"));
    frames.push_back(shoot(window, view, layout, "media-long", values.glass));
    view.setNowPlaying({});

    // The three idle shapes and the glass slider's ends, at rest.
    for (const char *shape : {"compact", "auto", "wide"}) {
        values.shape = shape;
        layout.setSettings(values);
        layout.setContentWidth(shape[0] == 'a' ? isle::bar::kClockAloneWidth
                                               : (shape[0] == 'c' ? isle::bar::kInBarWidth
                                                                   : isle::bar::kHangingWidth));
        layout.setState(isle::IslandState::Compact);
        layout.snap();
        frames.push_back(shoot(window, view, layout, std::string("shape-") + shape, values.glass));
    }
    for (const double glass : {0.0, 0.5, 1.0}) {
        char name[32];
        std::snprintf(name, sizeof(name), "glass-%02d", int(glass * 100));
        frames.push_back(shoot(window, view, layout, name, glass));
    }

    // The tab the island leaves when it is turned off.
    layout.setState(isle::IslandState::Rest);
    layout.snap();
    frames.push_back(shoot(window, view, layout, "rest-tab", values.glass));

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
    const int rowHeight = int(isle::bar::kHeight) + 210;
    ui::Image strip = wallpaperOrFallback(wallpaper, kStripWidth, rowHeight);
    ui::Image sheet(kStripWidth, rowHeight * int(frames.size()));
    for (size_t i = 0; i < frames.size(); ++i) {
        const int top = int(i) * rowHeight;
        for (int y = 0; y < rowHeight; ++y)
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

    // The media card at full size over the backdrop, for reading the ink without
    // zooming into the strip.
    for (const Frame &frame : frames) {
        if (!frame.name.starts_with("media-") || frame.ink.isNull())
            continue;
        ui::Image over = wallpaperOrFallback(wallpaper, kStripWidth, rowHeight);
        blend(over, frame.ink, (kStripWidth - frame.ink.width()) / 2, 0);
        over.savePng(directory + "/" + frame.name + "-over.png");
    }

    if (FILE *file = fopen((directory + "/island-frames.txt").c_str(), "w")) {
        fputs(dump.c_str(), file);
        fclose(file);
    }
    std::printf("isle-notch-capture: %d frames, sheet %s\n", written,
                sheetSaved ? "written" : "failed");
    return written ? 0 : 1;
}
