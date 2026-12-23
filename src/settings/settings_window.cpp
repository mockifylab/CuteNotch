// SPDX-License-Identifier: BSD-3-Clause

#include "settings/settings_window.h"

#include <cstdio>
#include <utility>

#include "base/process.h"
#include "core/program_paths.h"
#include "core/update_checker.h"
#include "ui/application.h"
#include "ui/color_provider.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace cutefish::isle {

namespace {

// What the page says under its button about where the update stands. Every phase has a
// saying of its own because each one asks something different of the reader: wait, name a
// repository, give a password, or nothing at all.
std::string updateSays(const UpdateChecker::Report &report)
{
    switch (report.phase) {
    case UpdateChecker::Phase::Idle:
        return {};
    case UpdateChecker::Phase::Checking:
        return "Asking the repository what its newest island is…";
    case UpdateChecker::Phase::Current:
        return "This is the newest published island (" + report.installed + ").";
    case UpdateChecker::Phase::Available:
        return "Version " + report.latest + " is published, and this is " + report.installed
                + ". The page takes it down and puts it in from here.";
    case UpdateChecker::Phase::Downloading:
        return "Bringing " + report.latest + " down…";
    case UpdateChecker::Phase::Downloaded:
        return report.latest + " is here, as " + report.file
                + ". Putting it in asks for your password, and the band you are looking at is "
                  "the old one until it is restarted.";
    case UpdateChecker::Phase::Installing:
        return "Installing " + report.latest + "…";
    case UpdateChecker::Phase::Installed:
        return report.latest + " is installed. Restarting the island and this page now.";
    case UpdateChecker::Phase::Unconfigured:
        return report.detail.empty() ? "Name a repository as owner/name first." : report.detail;
    case UpdateChecker::Phase::Offline:
        return "Nothing answered. Check the network and ask again.";
    case UpdateChecker::Phase::Failed:
        return report.detail.empty() ? "The answer was not a release." : report.detail;
    }
    return {};
}

// What the button is called at each stage, which is the one thing the page can press to
// move the update along. Empty means the page's own words, "Check for Update".
std::string updateAction(const UpdateChecker::Report &report)
{
    switch (report.phase) {
    case UpdateChecker::Phase::Available:
        return "Download " + report.latest;
    case UpdateChecker::Phase::Downloading:
        return "Downloading…";
    case UpdateChecker::Phase::Downloaded:
        return "Install " + report.latest;
    case UpdateChecker::Phase::Installing:
        return "Installing…";
    case UpdateChecker::Phase::Installed:
        return "Restart with " + report.latest;
    default:
        return {};
    }
}

} // namespace

SettingsWindow::SettingsWindow(ui::Application &app)
    : m_app(app)
    , m_settings(m_config, app.sessionBus())
    , m_window(std::make_unique<ui::Window>())
    , m_updates(std::make_unique<UpdateChecker>(&app.loop()))
{
    m_window->setTitle("CuteNotch");
    m_window->setMinimumSize({SettingsView::kWidth, SettingsView::kHeight});
    m_window->resize({SettingsView::kWidth, SettingsView::kHeight});
    // Under the key the island's own window keeps nothing; this one is worth remembering,
    // so a reopened page lands where it was left.
    m_window->setRestoreId("isle-notch-settings");
    m_window->setRestoresSize("main");
    // The glass the compositor draws behind the panes is the window's own; the page only
    // shades it, and the recipe follows the theme.
    m_window->setBackgroundColor(ui::ColorId::TranslucentWindowBackground);

    auto page = std::make_unique<SettingsView>();
    m_view = page.get();
    m_window->setContentView(std::move(page));

    m_view->onSwitch = [this](const std::string &name, bool value) { m_settings.write(name, value); };
    m_view->onNumber = [this](const std::string &name, int value) { m_settings.write(name, value); };
    m_view->onText = [this](const std::string &name, const std::string &value) {
        m_settings.write(name, value);
    };
    m_view->onUpdate = [this] { advanceUpdate(); };
    m_view->onStartIsland = [this] { startIsland(); };

    // Whatever the island says about itself — over the bus, or in answer to a row this
    // page moved — is drawn again rather than argued with.
    m_watch.push_back(m_settings.changed.connect([this](const std::string &) { push(); }));
    m_watch.push_back(m_settings.servingChanged.connect([this] { push(); }));
    m_watch.push_back(m_settings.written.connect([this](const std::string &name, bool took) {
        if (!took)
            std::fprintf(stderr, "isle-notch-settings: %s kept its value (%s).\n", name.c_str(),
                         m_settings.refusal().c_str());
        push();
    }));

    m_updates->onReport = [this](const UpdateChecker::Report &report) {
        m_report = report;
        m_updateLine = updateSays(report);
        m_updateAction = updateAction(report);
        // Installed is the one answer the page cannot just draw: the band on the screen is the
        // old island, and only a restart lets the person see the one they asked for.
        if (report.phase == UpdateChecker::Phase::Installed) {
            restartIsland();
            return;
        }
        push();
    };
}

SettingsWindow::~SettingsWindow() = default;

void SettingsWindow::show()
{
    m_settings.follow();
    push();
    m_window->show();
}

IslandState SettingsWindow::state() const
{
    IslandState out;
    out.serving = m_settings.isServing();
    out.enabled = m_settings.boolean("enabled");
    out.media = m_settings.boolean("media");
    out.timers = m_settings.boolean("timers");
    out.assistant = m_settings.boolean("assistant");
    out.bot = m_settings.boolean("bot");
    out.peek = m_settings.boolean("peek");
    out.indicator = m_settings.boolean("indicator");
    out.shelf = m_settings.boolean("shelf");
    out.eyes = m_settings.boolean("eyes");
    out.concave = m_settings.boolean("concave");
    out.shelfDays = m_settings.integer("shelfDays");
    // A notch that has never been asked for its corner says nothing, and 0 is not a radius
    // the page may draw; the file's own value is what the island would start with anyway.
    out.cornerRadius = m_settings.integer("cornerRadius");
    if (out.cornerRadius <= 0)
        out.cornerRadius = m_config.cornerRadius();
    out.version = m_settings.text("version");
    out.updateRepo = m_settings.text("updateRepo");
    out.updateLine = m_updateLine;
    out.updateAction = m_updateAction;
    out.checking = m_updates->isBusy();
    // The band is the menu bar's height, which only a running island knows; with nobody
    // to ask the row is left at the default the page was drawn with.
    if (const int band = m_settings.integer("height"); band > 0)
        out.height = band;
    return out;
}

void SettingsWindow::push()
{
    m_view->setState(state());
}

void SettingsWindow::advanceUpdate()
{
    if (m_updates->isBusy())
        return;

    // The one button does the next thing the update needs, whatever the last answer said that
    // was. Nothing is asked for twice: a stage in flight is refused above, and a package
    // already down is put where it was put.
    switch (m_report.phase) {
    case UpdateChecker::Phase::Available:
        say(UpdateChecker::Phase::Downloading, m_report.latest);
        m_updates->download();
        break;
    case UpdateChecker::Phase::Downloaded:
        say(UpdateChecker::Phase::Installing, m_report.latest);
        m_updates->install();
        break;
    case UpdateChecker::Phase::Installed:
        restartIsland();
        break;
    default:
        checkForUpdate();
        break;
    }
}

// The line and the button said for a stage that has started but not answered yet. The checker
// reports when it is done; a page that sat on the previous answer while a transfer ran would
// look like a page that had not noticed the press.
void SettingsWindow::say(UpdateChecker::Phase phase, const std::string &version)
{
    UpdateChecker::Report now;
    now.phase = phase;
    now.latest = version;
    now.file = m_report.file;
    now.asset = m_report.asset;
    m_report = now;
    m_updateLine = updateSays(now);
    m_updateAction = updateAction(now);
    push();
}

void SettingsWindow::checkForUpdate()
{
    if (m_updates->check(m_settings.text("updateRepo")))
        say(UpdateChecker::Phase::Checking, {});
}

void SettingsWindow::restartIsland()
{
    // The package is in, so the band on the screen is the island the update replaced. It is
    // stopped by name rather than asked: an island of the previous build cannot be told to
    // make room over a protocol it may not speak, and a second one finds the bus name taken
    // and leaves rather than drawing over the first.
    base::Process::startDetached("pkill", {"-x", "isle-notch"});
    m_restart.setSingleShot(true);
    m_restart.onTimeout = [this] {
        base::Process::startDetached(siblingProgram("isle-notch"), {});
        // The page is from the build that was just replaced too, so it goes and comes back as
        // the one now installed. Started before this one quits, because a page that left
        // without starting its successor leaves nothing to open the settings with.
        base::Process::startDetached(siblingProgram("isle-notch-settings"), {});
        m_app.quit();
    };
    m_restart.start(kRestartGap);
}

void SettingsWindow::startIsland()
{
    if (m_settings.isServing())
        return;
    // Detached, in a session of its own: the island outlives this page, and a page that
    // started it is not its parent.
    if (base::Process::startDetached(siblingProgram("isle-notch"), {}) < 0)
        std::fprintf(stderr, "isle-notch-settings: the island could not be started.\n");
}

} // namespace cutefish::isle
