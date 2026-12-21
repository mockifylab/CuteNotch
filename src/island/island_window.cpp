// SPDX-License-Identifier: BSD-3-Clause

#include "island/island_window.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/logging.h"
#include "core/metrics.h"
#include "island/island_view.h"
#include "ui/application.h"

namespace cutefish::isle {

namespace {

// A frame at the display's usual rate; the springs clamp a long one themselves.
constexpr auto kFrame = std::chrono::milliseconds(16);
constexpr double kFrameSeconds = 0.016;

// How long to keep drawing after asking for a room the compositor has not granted
// yet, so a configure that lands late still gets its ink centred on it.
constexpr int kRoomGraceFrames = 10;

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
double readVolume()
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
    // The band is the menu bar's height, which is what the settings page reads out.
    m_service.setMenuBarHeight(int(bar::kHeight));
    m_hidden = !config.enabled();
    m_follow = config.changed.connect([this](std::string) { applySettings(); });

    m_frame.onTimeout = [this] { tick(); };
    m_watch.onTimeout = [this] { watchMachine(); };
    followMedia();

    // What this island is, and whether a newer one has been published. The answer is
    // shown nowhere but the island's own page, and nothing is written or replaced by it.
    m_release.installed = kVersion;
    m_updates = std::make_unique<UpdateChecker>();
    m_updates->onReport = [this](const UpdateChecker::Report &came) {
        m_release = came;
        if (came.phase == UpdateChecker::Phase::Available) {
            CF_INFO(cfIsle) << "island " << came.latest << " is published at " << came.url;
        } else if (!came.detail.empty()) {
            CF_INFO(cfIsle) << "update check: " << came.detail;
        }
        tellRelease();
    };
    // The app entry and a second notch both end here rather than starting another island:
    // the running one is asked to open its own page.
    m_service.onOpenSettings = [this] { showSettings(); };
    m_service.onCheckUpdates = [this] { return checkForUpdates(); };
}

IslandWindow::~IslandWindow()
{
    m_frame.stop();
    m_dwell.stop();
    m_watch.stop();
    m_follow.reset();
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
    // The island's own page: a switch goes to the file and the answer comes back as the
    // same page drawn from what the file now holds.
    m_view->onPref = [this](Pref which, bool value) { writePref(which, value); };
    m_view->onShelfDays = [this](int days) { writeShelfDays(days); };
    // The pill on the island's own page, which asks the same question the app entry and
    // the bus do; a check already running simply says so.
    m_view->onCheckUpdates = [this] { checkForUpdates(); };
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
    tellRelease();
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
    came.volume = readVolume();
    m_hasSample = true;
    m_view->setTelemetry(came);
}

void IslandWindow::pointerEntered()
{
    if (m_hidden || !m_config.peek())
        return;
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
    m_dwell.stop();
    m_pinned = m_layout.state() != IslandState::Expanded;
    setState(m_pinned ? IslandState::Expanded : IslandState::Compact);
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
    // A hand edit of the file, or a change made over the bus, moves the card's own
    // switches too: the page says what the island does, so it reads from the same place.
    followPrefs();
}

// Hands the card what the file holds. The view compares it, so a reload that changed
// nothing leaves the frame alone.
void IslandWindow::followPrefs()
{
    if (!m_view)
        return;
    m_view->setPrefs(prefsOf(m_config.values()));
}

// Writes one of the island's own switches. The config decides whether the value is its
// setting to hold; either way the page is redrawn from what it kept, which is what leaves
// a refused change with its switch still where it was rather than lying about itself.
bool IslandWindow::writePref(Pref which, bool value)
{
    std::optional<std::string> refused;
    switch (which) {
    case Pref::Media:
        refused = m_config.setMedia(value);
        break;
    case Pref::Timers:
        refused = m_config.setTimers(value);
        break;
    case Pref::Shelf:
        refused = m_config.setShelf(value);
        break;
    case Pref::Peek:
        refused = m_config.setPeek(value);
        break;
    }
    followPrefs();
    return !refused;
}

void IslandWindow::writeShelfDays(int days)
{
    if (m_config.setShelfDays(days))
        return;
    followPrefs();
}

// Asks the repository the island was told to look at. Nothing here installs: the answer
// is a word on the card's own page and a line in the log, and taking the newer island is
// the person's to do.
bool IslandWindow::checkForUpdates()
{
    if (!m_updates || m_updates->isChecking())
        return false;
    m_release.phase = UpdateChecker::Phase::Checking;
    tellRelease();
    return m_updates->check(m_config.updateRepo());
}

// Opens the island's own page, which is the only place its affairs are kept. A card that
// is closed is opened first, because a page nobody can see is not an answer to being
// asked for it.
void IslandWindow::showSettings()
{
    if (!m_view || m_hidden)
        return;
    m_view->openSettings();
    setCardExtent(Tab::Settings);
    if (m_layout.state() != IslandState::Expanded) {
        m_pinned = true;
        setState(IslandState::Expanded);
    }
    if (m_window && m_box != m_layout.box())
        reserveRoom(m_layout.box());
    commit();
    m_frame.start(kFrame);
}

// What the page says about the island's release. Each answer is a thing a person can act
// on, rather than a state they have to look up the meaning of.
void IslandWindow::tellRelease()
{
    if (!m_view)
        return;
    std::string word;
    switch (m_release.phase) {
    case UpdateChecker::Phase::Checking:
        // Three dots rather than one ellipsis, as everywhere else on the card: the
        // page's text has stayed in the glyphs every font is sure to carry.
        word = "Checking...";
        break;
    case UpdateChecker::Phase::Current:
        word = "Up to date";
        break;
    case UpdateChecker::Phase::Available: {
        std::string tag = m_release.latest;
        if (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V'))
            tag.erase(tag.begin());
        word = "Update " + tag;
        break;
    }
    case UpdateChecker::Phase::Unconfigured:
        // A result rather than an instruction: the card has no field to type a
        // repository into, so saying "set it here" would point at a control that is
        // not there. Where to name it is the log's and the README's business.
        word = "No repository";
        break;
    case UpdateChecker::Phase::Offline:
        word = "No network";
        break;
    case UpdateChecker::Phase::Failed:
        word = "Nothing found";
        break;
    case UpdateChecker::Phase::Idle:
        word = "Check for updates";
        break;
    }
    m_view->setRelease(m_release.installed, word);
}

// The page's media switch decides whether the island listens to the players at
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
    if (!m_window)
        return;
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
    // A card is the only thing that animates on its own: the playhead, the bars and
    // the focus timer. The band is still, and stops drawing at once.
    const bool live = now == IslandState::Expanded
            && !m_hidden && m_media && m_media->current().playing;
    if (moving || live)
        return;
    m_frame.stop();
    m_window->setInputTransparent(m_hidden);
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
    if (astray && (moved || !m_asked)) {
        m_asked = true;
        m_seen = here;
        m_placed = m_window->setScreenPosition(at);
    }
}

} // namespace cutefish::isle
