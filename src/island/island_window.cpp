// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_window.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <memory>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <sys/statvfs.h>

#include "base/dbus.h"
#include "base/logging.h"
#include "base/process.h"
#include "core/metrics.h"
#include "core/clipboard_store.h"
#include "core/program_paths.h"
#include "island/island_view.h"
#include "ui/application.h"
#include "ui/clipboard.h"

namespace cutefish::isle {

namespace {

// A frame at the display's usual rate; the springs clamp a long one themselves.
constexpr auto kFrame = std::chrono::milliseconds(16);
constexpr double kFrameSeconds = 0.016;

// How long to keep drawing after asking for a room the compositor has not granted
// yet, so a configure that lands late still gets its ink centred on it.
constexpr int kRoomGraceFrames = 10;

// How often the band is drawn once the springs have landed and only the pair is left
// moving. A blink is 130 ms, so three frames of it are on screen: enough to read as an
// eye closing rather than as a flicker, and slow enough that an island nobody is looking
// at is not waking the machine sixty times a second to be occasionally alive.
constexpr auto kBeat = std::chrono::milliseconds(33);
constexpr double kBeatSeconds = 0.033;

// How long the welcome holds before the band goes back to its idle width.
constexpr auto kWelcomeHold = std::chrono::milliseconds(2800);
// The island starts with the session, so a welcome a moment after it is on screen is the
// session saying it has begun rather than a window that appeared for no reason.
constexpr auto kWelcomeOnOpen = std::chrono::milliseconds(900);

// How often the machine is asked what it is doing. The card's System page is a
// readout, not a monitor, and one a second is more than enough for that.
constexpr auto kMachine = std::chrono::seconds(1);

cutefish::base::LogCategory cfIsle("cutefish.isle-notch");

double firstNumber(const std::string &line, size_t skip)
{
    size_t at = line.find_first_of("0123456789", skip);
    if (at == std::string::npos)
        return -1;
    return std::stod(line.substr(at));
}

// The machine's load, memory and traffic are all counters since boot, so none of them
// means anything on one read. The window keeps what it saw last, and what it can say is
// the difference between this look and that one — which is why a first read says nothing
// rather than guessing, and why a restarted watch starts from a clean pair.

// The aggregate cpu line's idle ticks and its total, both since boot. /proc/stat already
// sums every core into that first line, so the load needs no core count to be a share:
// it is the busy part of one, which is what the card's dial says.
bool readCpuTicks(double &held, double &total)
{
    std::fstream stat("/proc/stat");
    std::string line;
    if (!stat.is_open() || !std::getline(stat, line) || line.rfind("cpu ", 0) != 0)
        return false;
    std::istringstream words(line);
    std::string tag;
    words >> tag;
    double values[10] = {};
    int count = 0;
    while (count < 10 && (words >> values[count]))
        ++count;
    if (count < 4)
        return false;
    double idle = values[3];
    if (count > 4)
        idle += values[4]; // waiting on the disk is not the machine working either
    double sum = 0;
    for (int i = 0; i < count; ++i)
        sum += values[i];
    if (sum <= 0)
        return false;
    held = idle;
    total = sum;
    return true;
}

// What the machine holds and what it has, in bytes. The card puts both on the line as
// well as the share, because a percent of memory without the size is a riddle.
bool readMemory(double &used, double &total)
{
    std::fstream mem("/proc/meminfo");
    if (!mem.is_open())
        return false;
    double held = 0, free_ = 0;
    std::string line;
    while (std::getline(mem, line)) {
        if (line.rfind("MemTotal:", 0) == 0)
            held = firstNumber(line, 9);
        else if (line.rfind("MemAvailable:", 0) == 0)
            free_ = firstNumber(line, 13);
    }
    // MemAvailable is what a new program could take without swapping, which is the
    // honest meaning of "free" here; buffers and cache are not held by anything.
    if (held <= 0 || free_ < 0 || free_ > held)
        return false;
    total = held * 1024.0;
    used = (held - free_) * 1024.0;
    return true;
}

// What the machine's own filesystem holds and how much of it there is, in bytes. The root is
// what the card answers for: it is the one mount that is always there, and the number a person
// means when they ask how full the machine is. The arithmetic is df's — what is not free is
// held, against the blocks the filesystem has rather than the ones left to write into.
bool readDisk(double &used, double &total)
{
    struct statvfs probe {};
    if (statvfs("/", &probe) != 0 || probe.f_blocks == 0)
        return false;
    const double block = double(probe.f_frsize ? probe.f_frsize : probe.f_bsize);
    total = double(probe.f_blocks) * block;
    used = total - double(probe.f_bfree) * block;
    return total > 0 && used >= 0;
}

// Whether a sensor's own name says it belongs to the processor. The kernel spells the same
// chip with dashes in one door and underscores in the other, so both are folded before the
// names are looked for. A drive's sensor and a board's are not this reading.
bool namesCpu(const std::string &raw)
{
    std::string name;
    for (char one : raw)
        name += one == '-' ? '_' : char(std::tolower(one));
    static const char *const wanted[] = {"coretemp", "k10temp", "zenpower", "pkg_temp",
                                        "cpu_thermal", "soc_thermal", "acpitz", "cpu_temp"};
    for (const char *one : wanted)
        if (name.find(one) != std::string::npos)
            return true;
    return false;
}

// One number out of a sysfs file, which is how every sensor under the kernel is read.
double readSensor(const std::string &path)
{
    std::fstream file(path);
    std::string line;
    if (!file.is_open() || !std::getline(file, line))
        return -1;
    return firstNumber(line, 0);
}

// The processor's temperature in degrees, or -1 when the kernel has no sensor willing to say
// it is the processor's. Both doors are walked by index rather than listed, because a
// directory cannot be read without a filesystem helper and the indices are few and fixed. The
// files carry millidegrees.
double readThermal()
{
    for (int index = 0; index < 16; ++index) {
        const std::string base = "/sys/class/hwmon/hwmon" + std::to_string(index);
        std::fstream named(base + "/name");
        std::string chip;
        if (!named.is_open() || !std::getline(named, chip) || !namesCpu(chip))
            continue;
        const double milli = readSensor(base + "/temp1_input");
        if (milli > 0)
            return milli / 1000.0;
    }
    for (int index = 0; index < 12; ++index) {
        const std::string base = "/sys/class/thermal/thermal_zone" + std::to_string(index);
        std::fstream named(base + "/type");
        std::string kind;
        if (!named.is_open() || !std::getline(named, kind) || !namesCpu(kind))
            continue;
        const double milli = readSensor(base + "/temp");
        if (milli > 0)
            return milli / 1000.0;
    }
    return -1;
}

// The first battery the machine has, and whether it is on its charger.
void readBattery(int &percent, bool &charging)
{
    percent = -1;
    charging = false;
    std::fstream supplies("/sys/class/power_supply");
    // No directory listing without a filesystem helper, so the usual names are
    // tried: the driver decides which of them exists.
    for (const char *name : {"BAT0", "BAT1", "BAT", "USB"}) {
        const std::string base = std::string("/sys/class/power_supply/") + name;
        std::fstream cap(base + "/capacity");
        if (!cap.is_open())
            continue;
        int value = -1;
        cap >> value;
        if (value < 0)
            continue;
        std::fstream kind(base + "/type");
        std::string type;
        std::getline(kind, type);
        if (type == "Battery") {
            percent = std::clamp(value, 0, 100);
            std::fstream state(base + "/status");
            std::string now;
            std::getline(state, now);
            charging = now == "Charging";
            return;
        }
    }
}

// One interface and the bytes the kernel counted through it, which is what turns into
// the two numbers the card's network line carries.
struct Link
{
    std::string name;
    double in = 0;
    double out = 0;
};

// The interface carrying the default route: the machine's own answer to what it is
// talking through, rather than a list of names this file has to guess at. The route
// table's first column is the name and its second is the destination, so the row whose
// destination is all zeroes is the one everything else goes through.
std::string readGateway()
{
    std::fstream route("/proc/net/route");
    std::string line;
    if (!route.is_open() || !std::getline(route, line))
        return {};
    while (std::getline(route, line)) {
        std::istringstream words(line);
        std::string iface, dest;
        words >> iface >> dest;
        if (!iface.empty() && dest == "00000000")
            return iface;
    }
    return {};
}

// Every interface the kernel counts, in the order the file gives them. The table's own
// columns are eight of receive then eight of transmit, so the byte counts are the first
// of each group. Loopback is left out: it carries traffic the machine only shows itself.
std::vector<Link> readLinks()
{
    std::vector<Link> rows;
    std::fstream dev("/proc/net/dev");
    if (!dev.is_open())
        return rows;
    std::string each;
    while (std::getline(dev, each)) {
        const size_t colon = each.find(':');
        if (colon == std::string::npos)
            continue;
        std::istringstream names(each.substr(0, colon));
        std::string word, name;
        while (names >> word)
            name = word;
        if (name.empty() || name == "lo")
            continue;
        std::istringstream words(each.substr(colon + 1));
        double values[16] = {};
        int count = 0;
        while (count < 16 && (words >> values[count]))
            ++count;
        if (count < 9)
            continue;
        rows.push_back({name, values[0], values[8]});
    }
    return rows;
}

bool linkIsUp(const std::string &name)
{
    std::fstream state(std::string("/sys/class/net/") + name + "/operstate");
    std::string now;
    return state.is_open() && (std::getline(state, now), now == "up");
}

// What the card says the network is called, and the bytes it has carried both ways.
// The route names the interface; where there is no route the first one carrying a
// connection stands, which is what a machine with only a link-local cable has.
std::optional<Link> readLink()
{
    const std::vector<Link> rows = readLinks();
    const std::string gateway = readGateway();
    for (const Link &row : rows)
        if (!gateway.empty() && row.name == gateway)
            return row;
    for (const Link &row : rows)
        if (linkIsUp(row.name))
            return row;
    return {};
}

// The screen's light, which the compositor's services daemon serves to anything on
// the session bus: the same door its own control centre opens. Both the reading and
// the setting are percents, so the card's slider holds one of those. -1 when there is
// no display to dim.
double readBrightness()
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return -1;
    const cutefish::base::dbus::Proxy lights(bus, "org.cutefish.Services",
                                             "/org/cutefish/Services/Brightness",
                                             "org.cutefish.Services.Brightness");
    const int now = lights.property<std::int32_t>("brightness").value_or(-1);
    if (now < 0)
        return -1;
    return std::clamp(double(now) / 100.0, 0.0, 1.0);
}

void writeBrightness(double fraction)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return;
    const cutefish::base::dbus::Proxy lights(bus, "org.cutefish.Services",
                                             "/org/cutefish/Services/Brightness",
                                             "org.cutefish.Services.Brightness");
    // Awaited rather than sent: the card reads the number back on the same gesture,
    // and the daemon has the new one by the time it replies.
    lights.call("setValue", std::int32_t(std::lround(std::clamp(fraction, 0.0, 1.0) * 100)));
}

// The machine's sound. Nothing on the bus owns it here, so the card goes through the
// same tool a person would type: a fixed command with a number this file formatted,
// run once a gesture rather than once a frame.
double readVolume(bool &muted)
{
    FILE *out = popen("wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null", "r");
    if (!out)
        return -1;
    std::string line;
    char each[256];
    while (fgets(each, sizeof each, out))
        line += each;
    pclose(out);
    const size_t at = line.find("Volume:");
    if (at == std::string::npos)
        return -1;
    // The same line says whether the sink is muted, so the card's pill and its level come
    // from one read of the tool rather than from two that can disagree.
    muted = line.find("[MUTED]") != std::string::npos;
    const double value = firstNumber(line, at + 7);
    return value < 0 ? -1 : std::clamp(value, 0.0, 1.0);
}

void writeVolume(double fraction)
{
    char command[128];
    std::snprintf(command, sizeof command, "wpctl set-volume @DEFAULT_AUDIO_SINK@ %.3f 2>/dev/null",
                  std::clamp(fraction, 0.0, 1.0));
    std::system(command);
}

void writeMute(bool on)
{
    std::system((std::string("wpctl set-mute @DEFAULT_AUDIO_SINK@ ") + (on ? "1" : "0")
                 + " 2>/dev/null")
                        .c_str());
}

// The compositor's night light, which the services daemon answers for on the session bus:
// whether this display can be warmed at all, and whether it is. False when the daemon is
// not there, which is the card leaving the pill off its page rather than drawing one that
// answers to nothing.
bool readNightLight(bool &enabled)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return false;
    const cutefish::base::dbus::Proxy lights(bus, "org.cutefish.Services",
                                             "/org/cutefish/Services/NightLight",
                                             "org.cutefish.Services.NightLight");
    if (!lights.property<bool>("available").value_or(false))
        return false;
    enabled = lights.property<bool>("enabled").value_or(false);
    return true;
}

void writeNightShift(bool on)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return;
    const cutefish::base::dbus::Proxy lights(bus, "org.cutefish.Services",
                                             "/org/cutefish/Services/NightLight",
                                             "org.cutefish.Services.NightLight");
    lights.call("setEnabled", on);
}

// The desktop's own do not disturb, which the shell answers for on the session bus and
// announces when anything moves it. The card's quiet pill says what this says, so the
// desktop's control centre and the island cannot disagree about whether anything is muted.
bool readQuiet(bool &on)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return false;
    const cutefish::base::dbus::Proxy centre(bus, "org.cutefish.Notification", "/Notification",
                                             "org.cutefish.Notification");
    const std::optional<bool> came = centre.property<bool>("doNotDisturb");
    if (!came)
        return false;
    on = *came;
    return true;
}

void writeQuiet(bool on)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus)
        return;
    const cutefish::base::dbus::Proxy centre(bus, "org.cutefish.Notification", "/Notification",
                                             "org.cutefish.Notification");
    centre.call("setDoNotDisturb", on);
}

// A file the shelf holds, opened where it lives. The desktop's own file manager answers for
// this on the session bus and takes the plain paths the history keeps, so the island does not
// need a shell to say what it was asked to run.
void openFile(const std::string &path)
{
    auto *bus = cutefish::base::dbus::Connection::session();
    if (!bus || path.empty())
        return;
    const cutefish::base::dbus::Proxy files(bus, "org.cutefish.FileManager", "/FileManager",
                                            "org.cutefish.FileManager");
    files.call("openFiles", std::vector<std::string> {path});
}

// The keys' own light, which the firmware exports as an LED device. The driver decides
// what the thing is called, so the usual names are tried; there is no listing a plain
// file open can give, and a card that scanned /sys would need a shell to do it.
const char *const kLedNames[] = {
        "asus::kbd_backlight",
        "tpacpi::kbd_backlight",
        "xps::kbd_backlight",
        "ideapad::kbd_backlight",
        "dell::kbd_backlight",
        "kcbacklight",
};

std::string keyboardLed()
{
    for (const char *name : kLedNames) {
        std::fstream max(std::string("/sys/class/leds/") + name + "/max_brightness");
        double top = 0;
        if (!max.is_open() || !(max >> top) || top <= 0)
            continue;
        // Readable is not settable, and a rail that cannot move is worse than no rail:
        // the sysfs node is the driver's, and writing it takes the rule the desktop
        // packager installs. So the probe decides whether the card offers the dial.
        std::fstream probe(std::string("/sys/class/leds/") + name + "/brightness",
                           std::ios::in | std::ios::out);
        if (!probe.is_open())
            continue;
        return name;
    }
    return {};
}

// The keys' light as a fraction of its brightest, or -1 where there is no light the card
// is allowed to touch.
double readKeyboard()
{
    const std::string led = keyboardLed();
    if (led.empty())
        return -1;
    const std::string base = std::string("/sys/class/leds/") + led;
    std::fstream max(base + "/max_brightness");
    std::fstream now(base + "/brightness");
    double top = 0, value = 0;
    if (!max.is_open() || !(max >> top) || top <= 0 || !now.is_open() || !(now >> value))
        return -1;
    return std::clamp(value / top, 0.0, 1.0);
}

void writeKeyboard(double fraction)
{
    const std::string led = keyboardLed();
    if (led.empty())
        return;
    std::fstream max(std::string("/sys/class/leds/") + led + "/max_brightness");
    double top = 0;
    if (!max.is_open() || !(max >> top) || top <= 0)
        return;
    std::ofstream now(std::string("/sys/class/leds/") + led + "/brightness",
                      std::ios::in | std::ios::out);
    if (!now.is_open())
        return;
    // The firmware holds whole steps, so the fraction lands on the nearest one rather
    // than on a number the LED has no way to show.
    now << std::lround(std::clamp(fraction, 0.0, 1.0) * top);
}

// The island's own page, as the file holds it. Every switch on it is one the card acts
// on, so the page reads as what the island does rather than as a list of wishes.
IslandView::Prefs prefsOf(const NotchConfig::Values &values)
{
    IslandView::Prefs came;
    came.media = values.media;
    came.timers = values.timers;
    came.shelf = values.shelf;
    came.peek = values.peek;
    came.shelfDays = values.shelfDays;
    return came;
}

} // namespace

IslandWindow::IslandWindow(NotchConfig &config, NotchService &service)
    : m_config(config)
    , m_service(service)
{
    m_layout.setSettings(config.values());
    // The band is the menu bar's height, which is what the settings application reads out.
    m_service.setMenuBarHeight(int(bar::kHeight));
    m_hidden = !config.enabled();
    m_follow = config.changed.connect([this](std::string) { applySettings(); });

    m_frame.onTimeout = [this] { tick(); };
    m_beat.onTimeout = [this] { beat(); };
    // One clock for both halves of the welcome: what is owed next depends on whether the
    // band is stretched now, which is what the island itself keeps.
    m_welcome.onTimeout = [this] {
        if (m_welcoming)
            endWelcome();
        else
            welcome();
    };
    m_watch.onTimeout = [this] { watchMachine(); };
    followMedia();

    // Whether a newer island has been published. The island only learns the answer and
    // writes it down; the words about it belong to the settings application.
    m_updates = std::make_unique<UpdateChecker>();
    m_updates->onReport = [](const UpdateChecker::Report &came) {
        if (came.phase == UpdateChecker::Phase::Available) {
            CF_INFO(cfIsle) << "island " << came.latest << " is published at " << came.url;
        } else if (!came.detail.empty()) {
            CF_INFO(cfIsle) << "update check: " << came.detail;
        }
    };
    // The gear, the desktop's entry and a second notch all end here rather than starting
    // another island: what is asked for is the settings application, and this is the
    // process that knows where its own files are.
    m_service.onOpenSettings = [this] { showSettings(); };
    m_service.onCheckUpdates = [this] { return checkForUpdates(); };
    m_service.onWelcome = [this] { welcome(); };
}

IslandWindow::~IslandWindow()
{
    m_frame.stop();
    m_dwell.stop();
    m_beat.stop();
    m_welcome.stop();
    m_watch.stop();
    m_follow.reset();
    m_unlocked.reset();
    m_session.reset();
    m_screens.reset();
    m_mediaChanged.reset();
    m_media.reset();
    m_view = nullptr;
    m_window.reset();
}

bool IslandWindow::open(const std::string &screenName)
{
    m_screen = screenName;
    if (!aimAt(screenName))
        return false;

    m_window = std::make_unique<ui::Window>();
    m_window->setTitle("Isle Notch");
    m_window->setSkipTaskbar(true);
    m_window->setUserResizable(false);
    // The island draws its own silhouette, so the compositor neither clips it to a
    // rounded rectangle nor casts a shadow for it.
    m_window->setCastsShadow(false);
    m_window->setAlwaysOnTop(true);
    m_window->setLevel(ui::WindowLevel::AboveDock);
    // The island hangs from the middle of its output, so a resize of any state is a
    // resize about that middle. Asking the compositor to anchor the centre is what
    // keeps the band in place while the card around it grows and shrinks, which no
    // amount of repositioning from here could match frame for frame.
    m_window->setResizeAroundCenter(true);
    m_window->setBackgroundColor(ui::Color {0, 0, 0, 0});
    m_window->setContentView(std::make_unique<ui::View>());

    m_view = m_window->contentView()->addChild<IslandView>();
    m_view->onEntered = [this] { pointerEntered(); };
    m_view->onLeft = [this] { pointerLeft(); };
    m_view->onTapped = [this] { tapped(); };
    // The card's own controls, which ask the player the island is watching and
    // nothing else: what comes back is the same signal the card already follows.
    m_view->onPlayPause = [this] {
        if (m_media)
            m_media->playPause();
    };
    m_view->onSkip = [this](bool next) {
        if (m_media)
            m_media->skip(next);
    };
    m_view->onSeek = [this](double fraction) {
        if (!m_media)
            return;
        const NowPlaying &now = m_media->current();
        if (now.lengthUs <= 0)
            return;
        m_media->seekBy(std::int64_t(fraction * double(now.lengthUs)) - now.positionUs);
    };
    // The three rails the machine answers to. Each writes, then reads the number back,
    // so the knob rests where the display, the LED or the sink actually landed rather than
    // where the drag happened to let go.
    m_view->onBrightness = [this](double fraction) {
        writeBrightness(fraction);
        watchMachine();
    };
    m_view->onVolume = [this](double fraction) {
        writeVolume(fraction);
        watchMachine();
    };
    m_view->onKeyboard = [this](double fraction) {
        writeKeyboard(fraction);
        watchMachine();
    };
    // The quick toggles. Two of them ask the machine, and the card reads the answer back
    // on the same press; the companion is the island's own and goes through the settings,
    // so the pill and the file cannot part ways.
    m_view->onMute = [this] {
        bool muted = false;
        if (readVolume(muted) < 0)
            return;
        writeMute(!muted);
        watchMachine();
    };
    m_view->onNightShift = [this] {
        bool enabled = false;
        if (!readNightLight(enabled))
            return;
        writeNightShift(!enabled);
        watchMachine();
    };
    m_view->onEyes = [this](bool on) {
        m_config.setEyes(on);
        if (m_view)
            m_view->setEyes(on);
    };
    // Do not disturb: the desktop's own switch where it has one, and the island's own
    // otherwise. Quiet stops the band raising itself; the card the pointer asked for still
    // opens, because that is what the pill says rather than a lock.
    m_view->onQuiet = [this](bool on) {
        bool now = false;
        if (readQuiet(now))
            writeQuiet(on);
        if (on)
            m_dwell.stop();
    };
    // A row of the shelf puts the thing back rather than what the card could show of it:
    // words go on the clipboard whole, newlines and all, and a file or a picture is opened
    // where it lives.
    m_view->onClipPicked = [](const std::string &text, const std::string &path, bool file) {
        if (file)
            openFile(path);
        else
            cutefish::ui::Clipboard::setText(text);
    };
    // The strip's gear asks for the island's own application. The card keeps none of the
    // switches: a band this short cannot hold a form.
    m_view->onSettings = [this] { showSettings(); };
    // A tab the card picked is a page becoming another, and each page asks for its
    // own room, so the card morphs into the new size through the same two springs
    // that open it. The room is asked for first, as everywhere else, so one
    // configure covers the whole of the change.
    m_view->onTabPicked = [this](Tab picked) {
        setCardExtent(picked);
        if (m_hidden)
            return;
        if (m_window && m_box != m_layout.box())
            reserveRoom(m_layout.box());
        commit();
        m_frame.start(kFrame);
    };

    setCardExtent(m_view->tab());
    followPrefs();
    followFeatures();
    m_view->setEyes(m_config.eyes());
    m_layout.setState(m_hidden ? IslandState::Rest : IslandState::Compact);
    m_layout.snap();
    reserveRoom(m_layout.box());
    commit();
    followMedia();
    watchMachine();
    m_watch.start(kMachine);
    // The compositor only says where the island ended up once it has put it there,
    // which is the moment the place is worth asking for again.
    m_window->onScreenPositionChanged = [this] { commit(); };
    m_window->show();
    commit();
    m_window->setInputTransparent(m_hidden);
    m_window->setOpacity(m_hidden ? 0.0 : 1.0);
    // The island opens at rest, with no springs to land and so no frame to ask what comes
    // next: the pair are started here, or they would sit still until something moved.
    rearmBeat();

    // A monitor that comes, goes or moves takes the island with its own, so the
    // band keeps hanging from the top edge of the screen it was opened on.
    if (auto *app = ui::Application::instance()) {
        m_screens = app->screensChanged.connect([this, screenName] {
            if (!aimAt(screenName) || !m_window)
                return;
            reserveRoom(m_layout.box());
            commit();
        });
    }

    // The session coming back is the one thing the island answers with a word of its own.
    // With no bus, or no logind behind it, the band simply keeps to itself: the welcome is
    // something the island does when it hears, not something it waits on.
    m_session = std::make_unique<SessionWatcher>(cutefish::base::dbus::Connection::session());
    if (m_session->watch())
        m_unlocked = m_session->unlocked.connect([this] { welcome(); });
    // The island opening is the session starting, which is the other half of what the
    // welcome answers. The pause is so it is a greeting rather than the first thing the
    // desktop ever shows.
    m_welcome.setSingleShot(true);
    m_welcome.start(kWelcomeOnOpen);
    return true;
}

// The room the window holds on screen. Asking for it is a request rather than an
// order: the compositor configures a window back to the size it already knows, and
// the toolkit keeps that size unless the window's own limits rule it out. So both
// limits travel with the resize, which is also what tells the compositor the island
// grew. Without them the band keeps the width it mapped with while the ink moves to
// the middle of a card's room, and only its right edge is left on screen.
void IslandWindow::reserveRoom(ui::SizeF box)
{
    m_box = box;
    m_grace = kRoomGraceFrames;
    // A room that changed is an island that moved: the same corner over a narrower room
    // is not the same place, so the middle is asked for again once the configure lands.
    m_aimed.reset();
    m_window->setMinimumSize(box);
    m_window->setMaximumSize(box);
    m_window->resize(box);
}

// The screen's own size, not the work area: the bar's strip is exactly where the
// island goes. False when the session has no screen of that name, which leaves the
// layout on whatever it last knew.
bool IslandWindow::aimAt(const std::string &screenName)
{
    auto *app = ui::Application::instance();
    if (!app)
        return false;
    const auto screens = app->screens();
    if (screens.empty())
        return false;

    const ui::Application::Screen *chosen = &screens.front();
    for (const auto &screen : screens) {
        if (screen.name == screenName)
            chosen = &screen;
    }
    m_layout.setOutput({chosen->geometry.width, chosen->geometry.height},
                       {chosen->geometry.x, chosen->geometry.y});
    return true;
}

void IslandWindow::setClock(const std::string &clock, const std::string &day)
{
    if (!m_view)
        return;
    m_view->setDate(day);
    m_view->setTime(clock);
}

// The card's System page reads what the machine says rather than what the design
// shows, so an idle machine draws an idle gauge.
// What the machine says, taken once a second and handed to the card. Every number here
// is a difference between this read and the last, so the first pass says nothing rather
// than inventing a rate out of counters that started at boot.
void IslandWindow::watchMachine()
{
    if (!m_view)
        return;
    Telemetry came;

    double held = 0, total = 0;
    if (readCpuTicks(held, total)) {
        if (m_hasSample && total > m_loadTotal)
            came.cpu = std::clamp((total - m_loadTotal - (held - m_loadHeld)) / (total - m_loadTotal),
                                  0.0, 1.0);
        m_loadHeld = held;
        m_loadTotal = total;
    }

    double used = 0, size = 0;
    if (readMemory(used, size)) {
        came.memory = std::clamp(used / size, 0.0, 1.0);
        came.memoryUsed = used;
        came.memoryTotal = size;
    }

    readBattery(came.battery, came.charging);
    readDisk(came.diskUsed, came.diskTotal);
    came.thermal = readThermal();

    if (const std::optional<Link> link = readLink()) {
        came.network = link->name;
        const auto now = std::chrono::steady_clock::now();
        const double secs = std::chrono::duration<double>(now - m_lastSeen).count();
        if (m_hasSample && link->name == m_watched && secs > 0.2) {
            came.netDown = std::max(0.0, (link->in - m_bytesIn) / secs);
            came.netUp = std::max(0.0, (link->out - m_bytesOut) / secs);
        }
        m_watched = link->name;
        m_bytesIn = link->in;
        m_bytesOut = link->out;
        m_lastSeen = now;
    } else {
        // Nothing is carrying a connection, so the counters are about to start again on
        // a different interface and a difference across the change would be nonsense.
        m_watched.clear();
        m_bytesIn = m_bytesOut = 0;
    }

    came.brightness = readBrightness();
    came.keyboard = readKeyboard();
    came.volume = readVolume(came.muted);
    came.nightLight = readNightLight(came.nightShift);
    came.hasQuiet = readQuiet(came.quiet);
    m_hasSample = true;
    m_view->setTelemetry(came);
    // What the desktop's centre has said, taken whenever the file has been written to. The
    // island has no door to ask through, only the file the centre keeps, so the stamp is
    // what says whether there is anything new to read.
    if (notificationHistoryChanged(m_noticeStamp))
        m_view->setNotices(readNotifications(4));
    // The shelf, both halves in one list and newest first: the page shows one half at a
    // time and the row's own flag says which. Merged and sorted here rather than kept as
    // two lists because a file copied under a list of words that have not moved is still
    // something the open page has to hear about.
    if (clipboardIndexChanged(m_clipStamp)) {
        std::vector<Clip> all = readClips(8, false);
        const std::vector<Clip> things = readClips(8, true);
        all.insert(all.end(), things.begin(), things.end());
        std::sort(all.begin(), all.end(), [](const Clip &a, const Clip &b) {
            return a.agoSeconds < b.agoSeconds;
        });
        m_view->setClips(all);
    }
    // The desktop's switch is the one that counts where it exists, whichever way it moved:
    // the control centre, the shell's own shortcut, or the pill on this very page.
    if (came.hasQuiet && m_view->quiet() != came.quiet)
        m_view->setQuiet(came.quiet);
}

void IslandWindow::pointerEntered()
{
    if (m_hidden || !m_config.peek())
        return;
    // Whoever is coming back is here now: the card outranks the greeting it came for.
    endWelcome();
    // The dwell is the design's: passing through a corner is not a request. Hover
    // opens the whole card — there is no half-way look to come through.
    m_dwell.setSingleShot(true);
    m_dwell.onTimeout = [this] {
        if (m_layout.state() != IslandState::Expanded)
            setState(IslandState::Expanded);
    };
    m_dwell.start(std::chrono::milliseconds(state::kHoverRestMs));
}

void IslandWindow::pointerLeft()
{
    if (m_hidden)
        return;
    m_dwell.setSingleShot(true);
    // A card the user tapped stays open until they tap it shut; what only hover
    // raised goes back to the band.
    m_dwell.onTimeout = [this] {
        if (!m_pinned)
            setState(IslandState::Compact);
    };
    m_dwell.start(std::chrono::milliseconds(state::kLeaveCloseMs));
}

void IslandWindow::tapped()
{
    if (m_hidden)
        return;
    endWelcome();
    m_dwell.stop();
    m_pinned = m_layout.state() != IslandState::Expanded;
    setState(m_pinned ? IslandState::Expanded : IslandState::Compact);
}

// The band stretched sideways with the pair and a word in it. Nothing about it is taller
// than the menu bar: it is the same band with room for one sentence, so it opens from the
// middle and closes back the same way.
void IslandWindow::welcome()
{
    if (!m_window || !m_view || m_hidden || !m_config.eyes())
        return;
    // Quiet is the pill's answer to the island raising itself, which is exactly what a
    // greeting is. What the pointer asks for is still answered.
    if (m_view->quiet())
        return;
    // A card the pointer is holding outranks a greeting, and a card being opened has no
    // room for one anyway.
    if (m_layout.state() == IslandState::Expanded)
        return;
    m_welcoming = true;
    m_view->setWelcoming(true);
    m_layout.setWelcome(true);
    if (m_box != m_layout.box())
        reserveRoom(m_layout.box());
    commit();
    m_beat.stop();
    m_frame.start(kFrame);
    m_welcome.setSingleShot(true);
    m_welcome.start(kWelcomeHold);
}

void IslandWindow::endWelcome()
{
    m_welcome.stop();
    if (!m_welcoming)
        return;
    m_welcoming = false;
    if (m_view)
        m_view->setWelcoming(false);
    m_layout.setWelcome(false);
    if (!m_window || m_box == m_layout.box()) {
        // Nothing to animate, so nothing will ever reach the tail of a frame to ask for the
        // pair back. The welcome stopped them; this is where they are let go again.
        rearmBeat();
        return;
    }
    reserveRoom(m_layout.box());
    commit();
    m_frame.start(kFrame);
}

// The band's own clock once the springs have landed: the pair blinking, and nothing else.
void IslandWindow::beat()
{
    if (!m_window || !m_view)
        return;
    m_view->advanceInk(kBeatSeconds);
}

// Whether the band has a pair worth drawing, and the beat that draws them. The springs get
// the fast clock and the pair get this one, so whoever stops the springs has to say what
// becomes of the slow one: it used to be started only from the tail of a frame, which an
// island that opened with nothing to animate, or that let a welcome out without a resize,
// never reached — and a band that never reached it wore two eyes that did nothing at all.
void IslandWindow::rearmBeat()
{
    const bool owed = m_window && m_view && !m_hidden
            && m_layout.state() != IslandState::Expanded && !m_frame.isActive()
            && m_view->eyesAwake();
    if (owed)
        m_beat.start(kBeat);
    else
        m_beat.stop();
}

void IslandWindow::applySettings()
{
    m_layout.setSettings(m_config.values());
    const bool wasHidden = m_hidden;
    m_hidden = !m_config.enabled();
    if (wasHidden != m_hidden) {
        m_pinned = false;
        setState(m_hidden ? IslandState::Rest : IslandState::Compact);
    }
    if (m_window) {
        m_window->setOpacity(m_hidden ? 0.0 : 1.0);
        // Off is off: nothing to see, and the pointer goes through to the bar.
        m_window->setInputTransparent(m_hidden);
    }
    followMedia();
    // The companion is a setting like any other: turned off, the pair fades out of the
    // band and the island stops drawing itself for them. The welcome goes with them,
    // since it is the pair with a word next to it.
    if (m_view)
        m_view->setEyes(m_config.eyes());
    if (!m_config.eyes())
        endWelcome();
    // A hand edit of the file, or a change made over the bus, moves which pages the card
    // keeps: the island says what it does, so it reads from the same place.
    followPrefs();
    followFeatures();
    // The companion is the one setting that decides whether the band has anything to draw at
    // all, so the beat is asked about here rather than left to a frame that may never come.
    rearmBeat();
}

// What the island's own page is told about itself. The version is the one it was built
// with, the rest is what the file and the compositor have actually agreed to this run: a
// summary page that repeated the design's promises instead of the machine's answers would
// be the card lying about itself.
void IslandWindow::followFeatures()
{
    if (!m_view)
        return;
    Features came;
    came.version = ISLE_NOTCH_VERSION;
    came.concave = m_config.concave();
    came.placed = m_placed;
    came.bandHeight = bar::kHeight;
    came.cornerRadius = double(m_config.cornerRadius());
    m_view->setFeatures(came);
}

// Hands the card what the file holds. The view compares it, so a reload that changed
// nothing leaves the frame alone.
void IslandWindow::followPrefs()
{
    if (!m_view)
        return;
    m_view->setPrefs(prefsOf(m_config.values()));
}

// Asks the repository the island was told to look at. Nothing here installs: the answer
// is a line in the log and what the settings application says, and taking the newer
// island is the person's to do.
bool IslandWindow::checkForUpdates()
{
    if (!m_updates || m_updates->isChecking())
        return false;
    return m_updates->check(m_config.updateRepo());
}

// Opens the island's own application, which is where its affairs are kept now. Started
// apart from the island, so restarting the notch leaves the page the person was filling
// in where it is; its id is kept only so a second ask finds that page rather than
// stacking another one over it.
void IslandWindow::showSettings()
{
    if (m_settingsApp > 0 && ::kill(m_settingsApp, 0) == 0)
        return;
    m_settingsApp = 0;
    const pid_t started = base::Process::startDetached(siblingProgram("isle-notch-settings"));
    if (started < 0) {
        std::fprintf(stderr, "isle-notch: the settings application could not be started.\n");
        return;
    }
    m_settingsApp = started;
}

// The media setting decides whether the island listens to the players at
// all: off leaves the card to the clock.
void IslandWindow::followMedia()
{
    if (!m_config.media()) {
        m_mediaChanged.reset();
        m_media.reset();
        if (m_view)
            m_view->setNowPlaying({});
        return;
    }
    if (m_media)
        return;
    m_media = std::make_unique<MediaWatcher>();
    if (!m_media->start()) {
        // No session bus to listen on: the card stays on the clock.
        m_media.reset();
        return;
    }
    m_mediaChanged = m_media->changed.connect([this] {
        if (m_view)
            m_view->setNowPlaying(m_media->current());
        // A track that starts while the card is already open needs the frames back,
        // since nothing else is asking for them.
        if (m_media->current().playing && m_layout.state() == IslandState::Expanded)
            m_frame.start(kFrame);
    });
    if (m_view)
        m_view->setNowPlaying(m_media->current());
}

// Which page the card is on decides how much of the screen it takes. The table is
// the design's own, in the order of the strip.
void IslandWindow::setCardExtent(Tab picked)
{
    m_layout.setCardExtent(state::cardWidthShare(size_t(picked)));
}

void IslandWindow::setState(IslandState state)
{
    if (m_layout.state() == state)
        return;
    if (state == IslandState::Expanded)
        endWelcome();
    // The pair are told which way the housing is going: left as the card opens, and the
    // right lean owed to them once a close has finished. Asked here rather than from the
    // pointer, because a tap, a drag and a hover all open the same way from here.
    if (state == IslandState::Expanded) {
        if (m_view)
            m_view->reactEyes(-1);
    } else if (m_layout.state() == IslandState::Expanded) {
        m_owedReact = true;
    }
    // The card opens on the record, wherever the last look left it. Before the room
    // is asked for, because each page is a width of its own and the animation is
    // measured against the room it lands in.
    if (state == IslandState::Expanded && m_view && m_view->tab() != Tab::Music) {
        m_view->setTab(Tab::Music);
        setCardExtent(Tab::Music);
    }
    m_layout.setState(state);
    // The room is asked for before the ink moves into it, so one configure covers
    // the whole animation. Asking first is also what keeps the ink on screen: the
    // card is clipped to the surface, and the box the ink is centred in is already
    // the one it is growing towards.
    //
    // Only ever grown, though. A closing card is still the card's ink for the
    // half-second its springs take, and a room cut back to the band at once clips the
    // ink off mid-move and drags the window's position with the resize; tick hands
    // the room back when everything has landed, which is the only moment it is safe.
    const ui::SizeF want = m_layout.box();
    if (m_window && (want.width > m_box.width || want.height > m_box.height))
        reserveRoom(want);
    commit();
    m_frame.start(kFrame);
}

void IslandWindow::tick()
{
    const bool moving = m_layout.advance(kFrameSeconds);
    if (!m_window) {
        m_frame.stop();
        m_beat.stop();
        return;
    }
    // The ink has its own clock once it is on screen: the playhead and the bars
    // move whether or not the housing still is.
    if (m_view)
        m_view->advanceInk(kFrameSeconds);
    // The room keeps up with the ink the moment it is exceeded, which is what the
    // spring's overshoot needs, and is only given back once everything has come to
    // rest so a closing card never clips the way down.
    const ui::SizeF want = m_layout.box();
    if (want.width > m_box.width || want.height > m_box.height)
        reserveRoom(want);
    else if (!moving && m_box != want)
        reserveRoom(want);
    commit();
    // The room asked for is not yet the room held until the configure says so, and
    // the ink has to be centred on the one that arrives rather than the one hoped
    // for; a few more frames cover the round trip.
    if (m_box != m_window->size() && m_grace > 0) {
        --m_grace;
        return;
    }
    // A card with a track in it keeps drawing after the springs have landed, which
    // is the only way its playhead moves; a closed one stops at once.
    const IslandState now = m_layout.state();
    // A card is the only thing that animates on its own: the playhead, the bars, the focus
    // timer, and the strip's pill travelling to the page that was picked. The band is still,
    // and stops drawing at once.
    const bool live = now == IslandState::Expanded && !m_hidden
            && ((m_media && m_media->current().playing) || (m_view && m_view->inkMoving()));
    if (moving || live) {
        m_beat.stop();
        return;
    }
    m_frame.stop();
    m_window->setInputTransparent(m_hidden);
    // The card is gone, so the pair can be seen again: a close is answered with the same
    // lean the open was, the other way, once there is a band left to lean on.
    if (m_owedReact && !moving) {
        m_owedReact = false;
        if (m_view)
            m_view->reactEyes(1);
    }
    // The band is still, but the pair in it is not. They go on their own slower clock,
    // which stops the moment there is nothing left to move: a card, or an island turned
    // off, costs no frames at all.
    rearmBeat();
}

void IslandWindow::commit()
{
    if (!m_window || !m_view)
        return;
    const IslandShape shape = m_layout.shape();
    // Everything is centred on the room the window actually holds rather than the one
    // it asked for: the two differ while a configure is in flight, and centring on the
    // wrong of them slides the island sideways mid-animation.
    const ui::SizeF room = m_window->size();
    const ui::PointF offset = m_layout.inkOffsetFor(room);
    m_view->setShape(shape);
    // The ink is measured against the width the page asked for rather than the one
    // mid-morph, so the icons hold their size while the rectangle's sides move.
    m_view->setRoom(double(m_layout.settings().expandedWidth));
    // The ink hangs from the top edge and stays centred across the box as it grows.
    m_view->setGeometry({offset.x, 0, shape.size.width, shape.size.height});

    // The outline the compositor clips to. Nothing is blurred behind the island and
    // nothing of the desktop shows through it: the housing is the screen's own black,
    // so the bar has no backdrop to bleed into.
    const ui::Path outline = islandOutline(shape).translated(offset.x, 0);
    m_window->setBodyShape(outline);
    m_view->setContentProgress(m_layout.contentProgress());
    // The place is asked for whenever the island is not where it belongs, which is
    // the middle of its output flush with its top edge: a request made before the
    // window is mapped goes nowhere, and the compositor places a window of its own
    // accord until told otherwise. Measured across the middle rather than the corner
    // so a resize in flight, which moves the corner and not the island, asks for
    // nothing; the centre anchor is what carries the island through it.
    const ui::PointF at = m_layout.originFor(room);
    const double middle = at.x + room.width / 2.0;
    const auto here = m_window->screenPosition();
    const bool astray = !here || std::abs(here->x + room.width / 2.0 - middle) > 1.0
            || std::abs(here->y - at.y) > 1.0;
    const bool moved = here && (!m_seen
            || std::abs(here->x - m_seen->x) > 1.0 || std::abs(here->y - m_seen->y) > 1.0);
    // Handing the room back keeps the window's corner where it was and takes the width
    // from the inside, so the band that closes is centred in a room no longer over the
    // screen's middle. The corner tells nothing about that: the target does. So an ask is
    // owed again once the room has landed, which is what stops a closed island resting to
    // one side of the notch.
    const bool landed = m_box.width == room.width && m_box.height == room.height;
    const bool owed = !m_aimed || std::abs(m_aimed->x - at.x) > 1.0 || std::abs(m_aimed->y - at.y) > 1.0;
    if (astray && (moved || !m_asked || (landed && owed))) {
        m_asked = true;
        m_seen = here;
        m_aimed = landed ? std::optional<ui::PointF>(at) : std::nullopt;
        const bool was = m_placed;
        m_placed = m_window->setScreenPosition(at);
        // The summary page says whether the display took the island's geometry, so the
        // answer has to reach it the moment it changes rather than at the next reload.
        if (m_placed != was)
            followFeatures();
    }
}

} // namespace cutefish::isle
