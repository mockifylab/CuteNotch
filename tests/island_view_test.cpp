// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/island_layout.h"
#include "core/metrics.h"
#include <gtest/gtest.h>
#include "ui/image.h"
#include "ui/label.h"
#include "ui/view.h"
#include "ui/window.h"

using namespace cutefish;

namespace {

constexpr double kBeat = 1.0 / 30.0;
constexpr uint64_t kFrameNs = 1000000000;

// The island's own window: transparent, shadowless, the view as its content. A band is
// drawn and grabbed from it exactly as the session draws one.
struct Stage
{
    Stage()
    {
        window.setBackgroundColor(ui::Color {0, 0, 0, 0});
        window.setCastsShadow(false);
        window.setContentView(std::make_unique<ui::View>());
        view = window.contentView()->addChild<isle::IslandView>();
        window.show();
    }

    // Where the layout says the island is, in the window, and the ink that goes with it.
    ui::Image shoot(const isle::IslandLayout &layout)
    {
        const isle::IslandShape shape = layout.shape();
        window.resize({shape.size.width, shape.size.height});
        view->setShape(shape);
        view->setGeometry({0, 0, shape.size.width, shape.size.height});
        return window.grab(kFrameNs);
    }

    ui::Window window;
    isle::IslandView *view = nullptr;
};

// The parts of a grab that are the pair: runs of near-white, since the housing is dark
// and its own line is a hairline far too faint to be mistaken for an eye.
std::vector<ui::RectF> whites(const ui::Image &image)
{
    const int wide = image.width();
    const int tall = image.height();
    std::vector<bool> seen(size_t(wide) * tall, false);
    std::vector<ui::RectF> found;

    const auto bright = [&image](int x, int y) {
        const uint32_t pixel = image.bits()[size_t(y) * image.width() + x];
        const int alpha = int((pixel >> 24) & 0xff);
        const int r = int((pixel >> 16) & 0xff);
        const int g = int((pixel >> 8) & 0xff);
        const int b = int(pixel & 0xff);
        return alpha > 100 && r > 120 && g > 120 && b > 120;
    };

    for (int y = 0; y < tall; ++y) {
        for (int x = 0; x < wide; ++x) {
            const size_t at = size_t(y) * wide + x;
            if (seen[at] || !bright(x, y))
                continue;
            // Flood the one eye this pixel belongs to, and hold its box.
            ui::RectF box {double(x), double(y), 1, 1};
            std::vector<int> stack {int(at)};
            while (!stack.empty()) {
                const int here = stack.back();
                stack.pop_back();
                const int hx = here % wide;
                const int hy = here / wide;
                box.x = std::min(box.x, double(hx));
                box.y = std::min(box.y, double(hy));
                box.width = std::max(box.width, double(hx + 1) - box.x);
                box.height = std::max(box.height, double(hy + 1) - box.y);
                const int around[4] = {hx > 0 ? here - 1 : -1, hx + 1 < wide ? here + 1 : -1,
                                       hy > 0 ? here - wide : -1,
                                       hy + 1 < tall ? here + wide : -1};
                for (const int neighbour : around) {
                    if (neighbour < 0 || seen[size_t(neighbour)])
                        continue;
                    seen[size_t(neighbour)] = true;
                    if (bright(neighbour % wide, neighbour / wide))
                        stack.push_back(neighbour);
                }
            }
            found.push_back(box);
        }
    }
    std::sort(found.begin(), found.end(),
              [](const ui::RectF &a, const ui::RectF &b) { return a.x < b.x; });
    return found;
}

// Only the eye-shaped runs: the welcome's word is white ink as much as the pair are, and
// it is the eyes this is measuring.
std::vector<ui::RectF> pairIn(Stage &stage, const isle::IslandLayout &layout)
{
    std::vector<ui::RectF> kept;
    for (const ui::RectF &box: whites(stage.shoot(layout))) {
        if (box.width <= isle::companion::kEyeWidth + 2.0
                && box.height >= 6.0 && box.height <= isle::companion::kEyeHeight + 2.0)
            kept.push_back(box);
    }
    return kept;
}

// A band the island is wearing, with the pair awake in it.
void band(Stage &stage, isle::IslandLayout &layout, bool welcoming = false)
{
    layout.setContentWidth(isle::bar::kClockAloneWidth);
    layout.setState(isle::IslandState::Compact);
    layout.setWelcome(welcoming);
    layout.snap();
    stage.view->setEyes(true);
    for (int frame = 0; frame < 10; ++frame)
        stage.view->advanceInk(kBeat);
}

// What was found, for the odd failure to say what it saw rather than only that it saw it.
std::string show(const std::vector<ui::RectF> &boxes)
{
    std::string out;
    for (const ui::RectF &box: boxes)
        out += " [" + std::to_string(int(std::lround(box.x))) + ","
                + std::to_string(int(std::lround(box.y))) + " "
                + std::to_string(int(std::lround(box.width))) + "x"
                + std::to_string(int(std::lround(box.height))) + "]";
    return out;
}

} // namespace

TEST(IslandViewEyes, TheBandWearsAPairOfWhiteEyes)
{
    Stage stage;
    isle::IslandLayout layout;
    layout.setOutput({1920, 1080});
    band(stage, layout);

    const std::vector<ui::RectF> eyes = pairIn(stage, layout);
    ASSERT_EQ(eyes.size(), 2u) << "the band is a face, and a face has two eyes:" << show(eyes);

    const double down = layout.shape().size.height;
    for (const ui::RectF &eye: eyes) {
        EXPECT_NEAR(eye.width, isle::companion::kEyeWidth, 1.5);
        EXPECT_NEAR(eye.height, isle::companion::kEyeHeight, 1.5);
        // On the band's own line, whichever way the pair are leaning.
        EXPECT_NEAR(eye.y + eye.height / 2.0, down / 2.0, 2.0);
    }
    // The two, held apart by the design's gap, and the pair in the middle of the band.
    EXPECT_NEAR(eyes[1].x - (eyes[0].x + eyes[0].width), isle::companion::kEyeGap, 2.0);
    const double pair = eyes[1].x + eyes[1].width - eyes[0].x;
    EXPECT_NEAR(eyes[0].x + pair / 2.0, layout.shape().size.width / 2.0, 1.5);
}

TEST(IslandViewEyes, ACardTakesThePairOutOfTheWay)
{
    Stage stage;
    isle::IslandLayout layout;
    layout.setOutput({1920, 1080});
    band(stage, layout);
    ASSERT_EQ(pairIn(stage, layout).size(), 2u);

    // The housing of a card is what yields them, and on the yield's clock rather than at
    // once, so the pair leave with the band rather than after it.
    layout.setState(isle::IslandState::Expanded);
    layout.snap();
    for (int frame = 0; frame < int(isle::companion::kYieldSeconds / kBeat) + 2; ++frame) {
        stage.view->advanceInk(kBeat);
        stage.shoot(layout);
    }
    // Measured on the pair rather than on the grab: a card is full of its own white ink,
    // and it is the eyes that have to be gone, not the pixels.
    EXPECT_DOUBLE_EQ(stage.view->look().alpha, 0.0);
    EXPECT_FALSE(stage.view->eyesAwake());
}

TEST(IslandViewEyes, AWelcomingBandHoldsItsPairAndGreetingInTheMiddle)
{
    Stage stage;
    isle::IslandLayout layout;
    layout.setOutput({1920, 1080});
    band(stage, layout, true);

    ASSERT_GT(layout.shape().size.width, isle::bar::kWelcomeWidth - 2.0);
    stage.view->setWelcoming(true);

    // The word and the pair are one greeting, so they are held in the middle together: the
    // pair are found at the left of that group rather than at the band's own inset, and the
    // measure of them is an arc's box rather than a pill's, since they are arched for it.
    const double pair = 2 * isle::companion::kEyeWidth + isle::companion::kEyeGap;
    ASSERT_LT(pair, isle::bar::kWelcomeWidth - 2 * isle::bar::kWelcomeInset);
    const std::vector<ui::RectF> found = whites(stage.shoot(layout));
    const auto eyeAt = [&found](double at) -> const ui::RectF * {
        // Measured by the eye's own middle: an arc is stroked, so its box is a line-width
        // wider than the eye it stands for on every side.
        const double centre = at + isle::companion::kEyeWidth / 2.0;
        for (const ui::RectF &box: found) {
            if (std::abs(box.x + box.width / 2.0 - centre) <= 2.0
                    && box.width <= isle::companion::kEyeWidth + 5.0 && box.height >= 4.0)
                return &box;
        }
        return nullptr;
    };
    // Where the group begins, which is the left edge of the leftmost ink there is: the pair are
    // at its head. The inset is a floor on the group rather than an answer for it — a band with
    // the room to hold a greeting in its middle uses that room at both ends.
    const double across = layout.shape().size.width;
    ASSERT_FALSE(found.empty());
    const double from = found.front().x;
    const ui::RectF *left = eyeAt(from);
    const ui::RectF *right = eyeAt(from + isle::companion::kEyeWidth + isle::companion::kEyeGap);
    ASSERT_TRUE(left != nullptr) << show(found);
    ASSERT_TRUE(right != nullptr) << show(found);
    EXPECT_GT(from, isle::bar::kWelcomeInset) << "the greeting kept its inset instead of moving "
                                                 "to the middle"
                                              << show(found);

    // The greeting is glad: the arc crowns the eye rather than hollowing under it, which
    // is the one thing here that a wrong way round on the circle would look much the same.
    const double middle = layout.shape().size.height / 2.0;
    EXPECT_LT(left->y, middle) << show(found);
    EXPECT_LT(std::abs(left->y + left->height - middle), 3.0) << show(found);
    // The same room at either end of it, which is what being centred as one group means. The
    // word's own ink ends a few pixels short of the room it was measured at, so the measure is
    // as loose as that and no looser: a pair left at the inset is off by tens.
    const double to = found.back().x + found.back().width;
    EXPECT_LT(std::abs(from - (across - to)), 9.0) << show(found);
}

TEST(IslandViewEyes, APairTurnedOffLeavesTheBandToItself)
{
    Stage stage;
    isle::IslandLayout layout;
    layout.setOutput({1920, 1080});
    band(stage, layout);

    stage.view->setEyes(false);
    for (int frame = 0; frame < int(isle::companion::kYieldSeconds / kBeat) + 2; ++frame) {
        stage.view->advanceInk(kBeat);
        stage.shoot(layout);
    }
    EXPECT_TRUE(pairIn(stage, layout).empty()) << "a band with the companion off";
    // And with nothing left to move, the band has no reason to keep drawing them.
    EXPECT_FALSE(stage.view->eyesAwake());
    EXPECT_DOUBLE_EQ(stage.view->look().alpha, 0.0);
}

TEST(IslandViewEyes, AShortHousingHasNoRoomForAPair)
{
    Stage stage;
    isle::IslandLayout layout;
    layout.setOutput({1920, 1080});
    layout.setState(isle::IslandState::Rest);
    layout.snap();
    stage.view->setEyes(true);
    for (int frame = 0; frame < 30; ++frame)
        stage.view->advanceInk(kBeat);

    // The tab is a few pixels of housing: the pair stay out of it rather than being cut
    // in half, and the island costs no frames for them.
    EXPECT_FALSE(stage.view->onBand());
    EXPECT_FALSE(stage.view->eyesAwake());
    EXPECT_TRUE(pairIn(stage, layout).empty()) << "the tab is not a face";
}

namespace {

// The card's pointer doors are the view's own, so a test that presses a pill has to wear
// the view rather than hold one.
class Probe : public isle::IslandView
{
public:
    void tap(double x, double y)
    {
        ui::PointerEvent at;
        at.position = ui::PointF {x, y};
        at.button = ui::MouseButton::Left;
        pointerPress(at);
        pointerRelease(at);
    }
};

struct Desk
{
    Desk()
    {
        window.setBackgroundColor(ui::Color {0, 0, 0, 0});
        window.setCastsShadow(false);
        window.setContentView(std::make_unique<ui::View>());
        view = window.contentView()->addChild<Probe>();
        window.show();
    }

    ui::Image shoot(const isle::IslandLayout &layout)
    {
        const isle::IslandShape shape = layout.shape();
        window.resize({shape.size.width, shape.size.height});
        view->setShape(shape);
        view->setGeometry({0, 0, shape.size.width, shape.size.height});
        return window.grab(kFrameNs);
    }

    // The card landed on one of the strip's pages, with a machine behind it. `room` is the
    // width the page was asked to open at, which is what decides how much height it has.
    void open(isle::IslandLayout &layout, isle::Tab tab, const isle::Telemetry &machine,
              int room = 720)
    {
        view->setRoom(double(room));
        // The card's own width comes from the settings, which is what decides its height, so a
        // test that wants a roomier card says so there rather than to the view alone.
        isle::NotchConfig::Values held;
        held.expandedWidth = room;
        layout.setSettings(held);
        layout.setOutput({1920, 1080});
        layout.setCardExtent(isle::state::cardWidthShare(size_t(tab)));
        layout.setState(isle::IslandState::Expanded);
        layout.snap();
        view->setTelemetry(machine);
        view->setEyes(true);
        view->setTab(tab);
        for (int frame = 0; frame < 10; ++frame)
            view->advanceInk(kBeat);
    }

    ui::Window window;
    Probe *view = nullptr;
};

// The switches the card says are on. Green is only ever a mini switch's track and the
// Overview page's dots, so on the Controls page a run of it is one toggle resting in the
// on position — which is what says the page reads the machine rather than drawing a shape.
std::vector<ui::RectF> switchesOn(const ui::Image &image)
{
    std::vector<bool> seen(size_t(image.width()) * image.height(), false);
    std::vector<ui::RectF> found;
    const auto green = [&image](int at) {
        const uint32_t pixel = image.bits()[size_t(at)];
        const int r = int((pixel >> 16) & 0xff);
        const int g = int((pixel >> 8) & 0xff);
        const int b = int(pixel & 0xff);
        return ((pixel >> 24) & 0xff) > 120 && g > 150 && g - r > 60 && g - b > 60;
    };
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const int at = y * image.width() + x;
            if (seen[size_t(at)] || !green(at))
                continue;
            ui::RectF box {double(x), double(y), 1, 1};
            std::vector<int> stack {at};
            while (!stack.empty()) {
                const int here = stack.back();
                stack.pop_back();
                const int hx = here % image.width();
                const int hy = here / image.width();
                box.x = std::min(box.x, double(hx));
                box.y = std::min(box.y, double(hy));
                box.width = std::max(box.width, double(hx + 1) - box.x);
                box.height = std::max(box.height, double(hy + 1) - box.y);
                const int around[4] = {hx > 0 ? here - 1 : -1,
                                       hx + 1 < image.width() ? here + 1 : -1,
                                       hy > 0 ? here - image.width() : -1,
                                       hy + 1 < image.height() ? here + image.width() : -1};
                for (const int neighbour : around) {
                    if (neighbour < 0 || seen[size_t(neighbour)])
                        continue;
                    seen[size_t(neighbour)] = true;
                    if (green(neighbour))
                        stack.push_back(neighbour);
                }
            }
            // The knob rides on the track, so one switch is one wide green run. Anything
            // narrower is a stray pixel of antialiasing.
            if (box.width >= 6.0)
                found.push_back(box);
        }
    }
    std::sort(found.begin(), found.end(),
              [](const ui::RectF &a, const ui::RectF &b) { return a.y < b.y; });
    return found;
}

// A picture for the shelf to wear a face from: written by the test and decoded by the card,
// so a thumbnail in the frame is a file that really was read rather than a box standing in
// for one.
std::string writePicture(const std::string &name)
{
    ui::Image came(64, 40);
    for (int y = 0; y < came.height(); ++y)
        for (int x = 0; x < came.width(); ++x)
            came.setPixel(x, y, ui::Color {uint8_t(240 - x * 3), uint8_t(30 + y * 5),
                                           uint8_t(60 + x * 2), 255});
    const std::string path = (std::filesystem::temp_directory_path() / name).string();
    EXPECT_TRUE(came.savePng(path));
    return path;
}

// The blocks of colour a page drew. The card's ink is white and its glass grey, so a run of
// saturated pixels is a picture rather than something the ink made; anything smaller than a
// row's block is a stray of antialiasing.
std::vector<ui::RectF> faces(const ui::Image &image)
{
    const auto colour = [&image](int at) {
        const uint32_t pixel = image.bits()[size_t(at)];
        const int r = int((pixel >> 16) & 0xff);
        const int g = int((pixel >> 8) & 0xff);
        const int b = int(pixel & 0xff);
        const int top = std::max(r, std::max(g, b));
        const int bottom = std::min(r, std::min(g, b));
        return ((pixel >> 24) & 0xff) > 120 && top - bottom > 40 && top > 60;
    };
    std::vector<bool> seen(size_t(image.width()) * image.height(), false);
    std::vector<ui::RectF> found;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const int at = y * image.width() + x;
            if (seen[size_t(at)] || !colour(at))
                continue;
            ui::RectF box {double(x), double(y), 1, 1};
            std::vector<int> stack {at};
            while (!stack.empty()) {
                const int here = stack.back();
                stack.pop_back();
                const int hx = here % image.width();
                const int hy = here / image.width();
                box.x = std::min(box.x, double(hx));
                box.y = std::min(box.y, double(hy));
                box.width = std::max(box.width, double(hx + 1) - box.x);
                box.height = std::max(box.height, double(hy + 1) - box.y);
                const int around[4] = {hx > 0 ? here - 1 : -1,
                                       hx + 1 < image.width() ? here + 1 : -1,
                                       hy > 0 ? here - image.width() : -1,
                                       hy + 1 < image.height() ? here + image.width() : -1};
                for (const int neighbour : around) {
                    if (neighbour < 0 || seen[size_t(neighbour)])
                        continue;
                    seen[size_t(neighbour)] = true;
                    if (colour(neighbour))
                        stack.push_back(neighbour);
                }
            }
            if (box.width >= 16.0 && box.height >= 16.0)
                found.push_back(box);
        }
    }
    std::sort(found.begin(), found.end(),
              [](const ui::RectF &a, const ui::RectF &b) { return a.y < b.y; });
    return found;
}

// What the machine held: one line of words, two pictures the test wrote, and a file besides
// them. The newest of each half is what the page draws first.
std::vector<isle::Clip> shelf(const std::string &first, const std::string &second)
{
    return {
            {"first line\nand the rest of it", {}, false, false, 30.0},
            {"Image · png", first, true, true, 45.0},
            {"Image · png", second, true, true, 60.0},
            {"My Resume.pdf", "/home/one/Desktop/My Resume.pdf", true, false, 120.0},
    };
}

isle::Telemetry machine()
{
    isle::Telemetry came;
    came.brightness = 0.6;
    came.keyboard = 0.67;
    came.volume = 0.45;
    came.muted = false;
    came.nightLight = true;
    came.nightShift = false;
    return came;
}

// Every word the card is holding up: the pool's leftovers are put away when a page is built, so
// what is visible is what the page says. A test that reads the card this way is checking the
// machine's numbers reached the page, rather than that some ink landed somewhere.
std::vector<std::string> words(ui::View *parent)
{
    std::vector<std::string> said;
    for (const auto &child : parent->children()) {
        auto *one = dynamic_cast<ui::Label *>(child.get());
        if (one && one->isVisible() && !one->text().empty())
            said.push_back(one->text());
    }
    return said;
}

bool says(const std::vector<std::string> &found, const std::string &wanted)
{
    return std::find(found.begin(), found.end(), wanted) != found.end();
}

// The words for a failure to say what the page did read out, rather than only that it did not
// say the one thing asked for.
std::string join(const std::vector<std::string> &found)
{
    std::string out = " says:";
    for (const std::string &one : found)
        out += " \"" + one + "\"";
    return out;
}

} // namespace

// The quick toggles, one to a line at the card's left, and the levels it can be asked to
// set at its right. Which of them are on comes from the machine, so the page can be checked
// against the machine rather than against a picture.
TEST(IslandViewControls, ThePillsSayWhatTheMachineSays)
{
    Desk desk;
    isle::IslandLayout layout;
    desk.open(layout, isle::Tab::Controls, machine());

    // Sound is not muted and the companion is awake; night shift is off and the island is
    // not quiet. Two of the four, therefore.
    const ui::Image frame = desk.shoot(layout);
    const std::vector<ui::RectF> on = switchesOn(frame);
    EXPECT_EQ(on.size(), 2u) << show(on);
    for (const ui::RectF &one: on) {
        // The switches sit at the pills' right hand ends, and the pills are the card's left
        // column, so none of them belongs to the rails.
        EXPECT_LT(one.x + one.width, double(frame.width()) * 0.55) << show(on);
        EXPECT_GE(one.height, isle::card::kSwitchHeight * 0.4) << show(on);
    }
    // One above the other rather than shoulder to shoulder: the words each pill says need
    // the line to themselves.
    if (on.size() == 2)
        EXPECT_GT(on[1].y - (on[0].y + on[0].height), 0.0) << show(on);
}

// Do not disturb is the island's own state, and the card is where it is turned over: the
// pill lights, and the window is asked to make it so.
TEST(IslandViewControls, TheQuietPillTurnsOver)
{
    Desk desk;
    isle::IslandLayout layout;
    desk.open(layout, isle::Tab::Controls, machine());
    bool asked = false;
    int times = 0;
    desk.view->onQuiet = [&](bool on) {
        asked = on;
        ++times;
    };
    EXPECT_FALSE(desk.view->quiet());

    // The state, taken from outside — the desktop's own switch moving — lights the pill and
    // asks for nothing, because the card would only be telling the machine what it heard.
    desk.view->setQuiet(true);
    const std::vector<ui::RectF> after = switchesOn(desk.shoot(layout));
    EXPECT_TRUE(desk.view->quiet());
    EXPECT_EQ(after.size(), 3u) << show(after);
    EXPECT_EQ(times, 0) << "the pill was set, not pressed";

    // The middle of the three is the island's own: pressed, it turns back over and says so.
    desk.view->tap(after[1].x - 20.0, after[1].y + after[1].height / 2);
    EXPECT_FALSE(desk.view->quiet());
    EXPECT_FALSE(asked);
    EXPECT_EQ(times, 1);
    EXPECT_EQ(switchesOn(desk.shoot(layout)).size(), 2u);
}

// Where the desktop has its own do not disturb, the pill says what the desktop says rather
// than what the card last set, so the two cannot drift apart.
TEST(IslandViewControls, TheDesktopsQuietOutranksTheCards)
{
    Desk desk;
    isle::IslandLayout layout;
    isle::Telemetry came = machine();
    came.hasQuiet = true;
    came.quiet = true;
    desk.open(layout, isle::Tab::Controls, came);

    // The desktop is quiet and the island is not: the pill follows the desktop.
    EXPECT_EQ(switchesOn(desk.shoot(layout)).size(), 3u);
    came.quiet = false;
    desk.view->setTelemetry(came);
    EXPECT_EQ(switchesOn(desk.shoot(layout)).size(), 2u);
}

// A press on a pill is the same door the switch on it opens, and nothing else on the card
// answers to it.
TEST(IslandViewControls, APillIsPressedWhereItIsDrawn)
{
    Desk desk;
    isle::IslandLayout layout;
    desk.open(layout, isle::Tab::Controls, machine());
    int mute = 0;
    int shift = 0;
    desk.view->onMute = [&] { ++mute; };
    desk.view->onNightShift = [&] { ++shift; };

    const std::vector<ui::RectF> on = switchesOn(desk.shoot(layout));
    ASSERT_GE(on.size(), 2u) << show(on);
    // The top pill is Sound, and the pill runs to the left of its switch.
    desk.view->tap(on[0].x - 20.0, on[0].y + on[0].height / 2);
    EXPECT_EQ(mute, 1);
    EXPECT_EQ(shift, 0);

    // The companion's pill is the lowest of the ones that are on, and the pair are awake,
    // so the pill asks for them to go.
    int asked = 0;
    bool wanted = true;
    desk.view->onEyes = [&](bool went) {
        ++asked;
        wanted = went;
    };
    const ui::RectF &last = on.back();
    desk.view->tap(last.x - 20.0, last.y + last.height / 2);
    EXPECT_EQ(asked, 1);
    EXPECT_FALSE(wanted) << "awake eyes are pressed to sleep";
    EXPECT_EQ(mute, 1) << "the second pill did not press the first";
}

// The shelf's two halves, from the desktop's own history: the words on one side, the files
// and the pictures on the other, and a picture wearing its own face.
TEST(IslandViewShelf, TheHalvesKeepApart)
{
    const std::string one = writePicture("isle-shelf-one.png");
    const std::string two = writePicture("isle-shelf-two.png");
    Desk desk;
    isle::IslandLayout layout;
    desk.open(layout, isle::Tab::Shelf, machine());
    desk.view->setClips(shelf(one, two));

    // The words are what the page shows first, and none of them is a picture.
    EXPECT_EQ(desk.view->shelfSegment(), 0);
    EXPECT_TRUE(faces(desk.shoot(layout)).empty());

    desk.view->setShelfSegment(1);
    const ui::Image frame = desk.shoot(layout);
    const std::vector<ui::RectF> drawn = faces(frame);
    ASSERT_EQ(drawn.size(), 2u) << show(drawn);
    // One block to a row at the row's leading edge, which is the card's left column, and the
    // second one below the first rather than beside it.
    for (const ui::RectF &box: drawn)
        EXPECT_LT(box.x, double(frame.width()) * 0.4) << show(drawn);
    EXPECT_GT(drawn[1].y, drawn[0].y + drawn[0].height) << show(drawn);
}

// A row puts the thing back rather than what the card could show of it: the whole snippet,
// newlines and all, or the file where it lives.
TEST(IslandViewShelf, ARowGivesBackWhatItHolds)
{
    const std::string one = writePicture("isle-shelf-three.png");
    const std::string two = writePicture("isle-shelf-four.png");
    Desk desk;
    isle::IslandLayout layout;
    desk.open(layout, isle::Tab::Shelf, machine());
    desk.view->setClips(shelf(one, two));
    std::string said;
    std::string where;
    bool file = false;
    int taps = 0;
    desk.view->onClipPicked
            = [&](const std::string &text, const std::string &path, bool wasFile) {
                  ++taps;
                  said = text;
                  where = path;
                  file = wasFile;
              };
    int closed = 0;
    desk.view->onTapped = [&] { ++closed; };

    // A row of the words, pressed in the band the page draws them: the whole of what was
    // copied comes back, not the line the card had room for.
    desk.view->setShelfSegment(0);
    const ui::Image words = desk.shoot(layout);
    desk.view->tap(double(words.width()) / 2.0, double(words.height()) * 0.62);
    EXPECT_EQ(taps, 1) << "the row was pressed where it is drawn";
    EXPECT_EQ(said, "first line\nand the rest of it");
    EXPECT_FALSE(file);
    EXPECT_EQ(closed, 0) << "a row is not the card's open and close";

    // The first picture of the other half, read from the file the history holds it in.
    desk.view->setShelfSegment(1);
    const std::vector<ui::RectF> drawn = faces(desk.shoot(layout));
    ASSERT_FALSE(drawn.empty()) << show(drawn);
    const ui::RectF &box = drawn[0];
    desk.view->tap(box.x + box.width + 10.0, box.y + box.height / 2.0);
    EXPECT_EQ(taps, 2);
    EXPECT_TRUE(file);
    EXPECT_EQ(where, one);
}

// What the System page says about the machine, at the width the island actually opens at: the
// three readings the cards are for, and the chip's temperature on the processor's own line. A
// fourth row would be drawn over the three rather than after them, so the disk — the reading a
// short card has no room for — belongs to the summary page instead.
TEST(IslandViewSystem, SaysWhatTheMachineSays)
{
    Desk desk;
    isle::IslandLayout layout;
    isle::Telemetry came = machine();
    came.cpu = 0.3;
    came.memory = 0.26;
    came.memoryUsed = 4.2 * 1024 * 1024 * 1024;
    came.memoryTotal = 16.0 * 1024 * 1024 * 1024;
    came.diskUsed = 214.0 * 1024 * 1024 * 1024;
    came.diskTotal = 477.0 * 1024 * 1024 * 1024;
    came.thermal = 54;
    came.network = "wlp1s0";
    came.netDown = 2.4 * 1024 * 1024;
    came.netUp = 128 * 1024;
    desk.open(layout, isle::Tab::System, came);
    desk.shoot(layout);

    const std::vector<std::string> found = words(desk.view);
    EXPECT_TRUE(says(found, "CPU")) << join(found);
    EXPECT_TRUE(says(found, "54°C")) << join(found);
    EXPECT_TRUE(says(found, "Memory")) << join(found);
    EXPECT_TRUE(says(found, "26%")) << join(found);
    EXPECT_TRUE(says(found, "4.2")) << join(found);
    EXPECT_TRUE(says(found, "/ 16 GB")) << join(found);
    EXPECT_TRUE(says(found, "Network")) << join(found);
    EXPECT_TRUE(says(found, "wlp1s0")) << join(found);
    EXPECT_TRUE(says(found, "2.4 MB/s")) << join(found);
    EXPECT_TRUE(says(found, "128 KB/s")) << join(found);

    // A machine the island cannot read a temperature from gets no invented one: the line is
    // simply not there, rather than a zero that would say the chip is cold.
    came.thermal = -1;
    came.network.clear();
    desk.open(layout, isle::Tab::System, came);
    desk.shoot(layout);
    const std::vector<std::string> blind = words(desk.view);
    EXPECT_FALSE(says(blind, "°C")) << join(blind);
    EXPECT_TRUE(says(blind, "CPU")) << join(blind);
}

// The reading the cards have no room for is still said, in the machine's own units, where the
// island keeps the rest of what it knows about itself and the box it is running in.
TEST(IslandViewSystem, TheSummarySaysWhatTheDiskHolds)
{
    Desk desk;
    isle::IslandLayout layout;
    isle::Telemetry came = machine();
    came.diskUsed = 214.0 * 1024 * 1024 * 1024;
    came.diskTotal = 477.0 * 1024 * 1024 * 1024;
    desk.open(layout, isle::Tab::Overview, came);
    desk.shoot(layout);

    const std::vector<std::string> found = words(desk.view);
    EXPECT_TRUE(says(found, "Disk")) << join(found);
    EXPECT_TRUE(says(found, "214 / 477 GB")) << join(found);

    // A machine whose disk the island cannot name says that rather than a line of dashes.
    came.diskTotal = 0;
    desk.open(layout, isle::Tab::Overview, came);
    desk.shoot(layout);
    const std::vector<std::string> gone = words(desk.view);
    EXPECT_TRUE(says(gone, "not readable")) << join(gone);
}
