// SPDX-License-Identifier: BSD-3-Clause

#include "core/update_checker.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "base/event_loop.h"
#include "base/json.h"
#include "base/process.h"

namespace cutefish::isle {

namespace {

// One version, cut into the numbers it is made of and whether it is a look-ahead
// of its release rather than the release itself.
struct Numbered {
    std::vector<long> parts;
    bool ahead = false;
};

Numbered number(const std::string &text)
{
    std::string body = text;
    while (!body.empty() && std::isspace(static_cast<unsigned char>(body.front())))
        body.erase(body.begin());
    while (!body.empty() && std::isspace(static_cast<unsigned char>(body.back())))
        body.pop_back();
    if (!body.empty() && (body.front() == 'v' || body.front() == 'V'))
        body.erase(body.begin());

    Numbered out;
    // Build metadata says nothing about which is newer, so it goes; what follows
    // the first hyphen says it is a look-ahead, and decides the tie below.
    const auto plus = body.find('+');
    if (plus != std::string::npos)
        body.erase(plus);
    const auto dash = body.find('-');
    if (dash != std::string::npos) {
        out.ahead = true;
        body.erase(dash);
    }

    size_t at = 0;
    while (at <= body.size()) {
        const auto dot = body.find('.', at);
        const std::string part = body.substr(at, dot == std::string::npos ? std::string::npos
                                                                         : dot - at);
        // A part that is not a number ends the reading: "0.1.0-beta" of a scheme
        // this side does not know is compared as far as it can be understood.
        if (part.empty() || !std::all_of(part.begin(), part.end(), [](char c) {
                                return std::isdigit(static_cast<unsigned char>(c)) != 0;
                            }))
            break;
        out.parts.push_back(std::stol(part));
        if (dot == std::string::npos)
            break;
        at = dot + 1;
    }
    return out;
}

// The repository name the API is asked of, so the URL cannot carry anything else.
// GitHub's own rule, checked here rather than left to the answer.
bool usableRepository(const std::string &repo)
{
    const auto slash = repo.find('/');
    if (slash == std::string::npos || slash == 0 || slash != repo.rfind('/') || slash + 1 >= repo.size())
        return false;
    if (repo.size() > 160)
        return false;
    return std::all_of(repo.begin(), repo.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '/';
    });
}

// Whether a published file is a Debian package by the name it was published under. The
// download address is checked for its own safety separately, since that becomes a path.
bool isPackage(const std::string &name)
{
    return name.size() >= 5 && name.rfind(".deb") == name.size() - 4;
}

// A transfer program's exit code, read as the island reads it: 6, 7 and 28 are the host, the
// port and the time running out, which mean nothing could be reached rather than that what was
// asked for is not there.
bool outOfReach(int exitCode)
{
    return exitCode == 6 || exitCode == 7 || exitCode == 28;
}

} // namespace

bool versionNewer(const std::string &candidate, const std::string &installed)
{
    const Numbered wants = number(candidate);
    const Numbered holds = number(installed);
    if (wants.parts.empty())
        return false;
    const size_t both = std::max(wants.parts.size(), holds.parts.size());
    for (size_t i = 0; i < both; ++i) {
        const long up = i < wants.parts.size() ? wants.parts[i] : 0;
        const long down = i < holds.parts.size() ? holds.parts[i] : 0;
        if (up != down)
            return up > down;
    }
    // The same numbers: a release beats the look-ahead that preceded it, and
    // two of the same are not newer than each other.
    if (wants.ahead == holds.ahead)
        return false;
    return holds.ahead;
}

std::string UpdateChecker::asking(const std::string &repo)
{
    return "https://api.github.com/repos/" + repo + "/releases/latest";
}

UpdateChecker::UpdateChecker(base::EventLoop *loop)
    : m_loop(loop)
{}

UpdateChecker::~UpdateChecker() = default;

bool UpdateChecker::isChecking() const
{
    return m_activity == Phase::Checking;
}

bool UpdateChecker::isBusy() const
{
    return m_busy;
}

bool UpdateChecker::run(const std::string &program, const std::vector<std::string> &arguments,
                        Phase whileRunning, Phase onSuccess, const std::string &whatFailed,
                        std::function<void(Report &)> then)
{
    if (m_busy)
        return false;

    m_busy = true;
    m_activity = whileRunning;
    m_process = std::make_unique<base::Process>(m_loop);
    m_process->setStandardErrorForwarded(false);
    m_process->onFinished = [this, onSuccess, whatFailed, then = std::move(then)](int exitCode,
                                                                                 bool crashed) {
        if (!m_busy)
            return;
        m_busy = false;
        m_activity = Phase::Idle;

        Report report = m_found;
        report.installed = kVersion;
        if (crashed || exitCode != 0) {
            report.phase = outOfReach(exitCode) ? Phase::Offline : Phase::Failed;
            report.detail = outOfReach(exitCode) ? "GitHub could not be reached" : whatFailed;
        } else {
            report.phase = onSuccess;
            if (then)
                then(report);
        }
        m_found = report;
        m_process.reset();
        if (onReport)
            onReport(report);
    };

    if (!m_process->start(program, arguments)) {
        m_busy = false;
        m_activity = Phase::Idle;
        m_process.reset();
        Report report = m_found;
        report.phase = Phase::Failed;
        report.detail = "No " + program + " to ask with";
        if (onReport)
            onReport(report);
        return false;
    }
    return true;
}

bool UpdateChecker::check(const std::string &repo)
{
    if (m_busy)
        return false;

    if (!usableRepository(repo)) {
        // Nothing to ask, and the reason is the one thing worth saying.
        Report report;
        report.phase = Phase::Unconfigured;
        report.detail = "Name the repository in Island/updateRepo";
        if (onReport)
            onReport(report);
        return true;
    }

    m_found = Report();
    const std::string asked = asking(repo);
    m_busy = true;
    m_activity = Phase::Checking;
    m_process = std::make_unique<base::Process>(m_loop);
    m_process->setStandardErrorForwarded(false);

    m_process->onFinished = [this, repo, asked](int exitCode, bool crashed) {
        if (!m_busy)
            return;
        m_busy = false;
        m_activity = Phase::Idle;
        const std::string body = m_process ? m_process->standardOutput() : std::string();

        Report report;
        report.url = asked;
        if (crashed || exitCode != 0) {
            report.phase = outOfReach(exitCode) ? Phase::Offline : Phase::Failed;
            report.detail = outOfReach(exitCode) ? "GitHub could not be reached"
                                       : (exitCode == 22 ? "No release is published at " + repo
                                                         : "The transfer failed");
        } else {
            const Published found = parseRelease(body);
            if (found.tag.empty()) {
                report.phase = Phase::Failed;
                report.detail = "The answer was not a release";
            } else {
                report.latest = found.tag;
                report.asset = found.asset;
                report.url = found.url.empty() ? asked : found.url;
                // A newer release with no package beside it is still worth saying, but the
                // page cannot take it, so it is said as the page rather than as an update.
                report.phase = versionNewer(found.tag, kVersion)
                        ? (found.asset.empty() ? Phase::Failed : Phase::Available)
                        : Phase::Current;
                if (found.asset.empty() && versionNewer(found.tag, kVersion))
                    report.detail = "Version " + found.tag + " is published without a package";
            }
        }
        m_found = report;
        m_process.reset();
        if (onReport)
            onReport(report);
    };

    const std::string agent = std::string("isle-notch/") + kVersion;
    if (!m_process->start("curl", {"--silent",
                                   "--show-error",
                                   "--fail",
                                   "--max-time",
                                   "12",
                                   "--user-agent",
                                   agent,
                                   "--header",
                                   "Accept: application/vnd.github+json",
                                   asking(repo)})) {
        m_busy = false;
        m_activity = Phase::Idle;
        m_process.reset();
        Report report;
        report.phase = Phase::Failed;
        report.detail = "No transfer program to ask with";
        report.url = "https://github.com/" + repo + "/releases";
        if (onReport)
            onReport(report);
        return false;
    }
    return true;
}

bool UpdateChecker::download()
{
    if (m_busy)
        return false;

    const std::string name = packageName(m_found.asset);
    if (name.empty()) {
        Report report = m_found;
        report.phase = Phase::Failed;
        report.detail = "No package was found to take";
        if (onReport)
            onReport(report);
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(cacheDirectory(), ec);
    const std::string into = (std::filesystem::path(cacheDirectory()) / name).string();

    // A package brought down before is put where it was put, so a person who was asked for
    // leave and did not give it does not pay for the download twice.
    if (!ec && std::filesystem::exists(into) && std::filesystem::file_size(into, ec) > 0) {
        Report report = m_found;
        report.phase = Phase::Downloaded;
        report.file = into;
        m_found = report;
        if (onReport)
            onReport(report);
        return true;
    }

    const std::string asset = m_found.asset;
    const std::string agent = std::string("isle-notch/") + kVersion;
    return run("curl",
               {"--silent", "--show-error", "--fail", "--location", "--max-time", "300",
                "--user-agent", agent, "--output", into, asset},
               Phase::Downloading, Phase::Downloaded, "The package could not be brought down",
               [into, asset](Report &report) {
                   report.asset = asset;
                   report.file = into;
               });
}

bool UpdateChecker::install()
{
    if (m_busy)
        return false;

    const std::string file = m_found.file;
    if (file.empty() || !std::filesystem::exists(file)) {
        Report report = m_found;
        report.phase = Phase::Failed;
        report.detail = "The package is not here to install";
        if (onReport)
            onReport(report);
        return false;
    }

    // dpkg rather than apt: this puts the island's own package in and touches nothing else,
    // so asking for an update cannot quietly move the desktop under the person asking. The
    // installer is pkexec's, which is the session's own way of being asked for a password.
    return run("pkexec", {"/usr/bin/dpkg", "--install", file}, Phase::Installing,
               Phase::Installed, "The installer refused, or the package does not fit",
               [file](Report &report) { report.file = file; });
}

void UpdateChecker::cancel()
{
    if (!m_busy)
        return;
    m_busy = false;
    m_activity = Phase::Idle;
    if (m_process) {
        m_process->kill();
        m_process.reset();
    }
}

std::string UpdateChecker::packageName(const std::string &asset)
{
    const auto last = asset.find_last_of('/');
    if (last == std::string::npos)
        return {};
    std::string name = asset.substr(last + 1);
    // An address carries its query after a "?" or a "#"; the name is what precedes them.
    for (const char cut : {'?', '#'}) {
        const auto at = name.find(cut);
        if (at != std::string::npos)
            name.erase(at);
    }
    // Only a Debian package is worth taking, and only a plain name is worth writing down:
    // a path, or a name that could become one, is not this island's business.
    if (!isPackage(name) || name.find("..") != std::string::npos
        || name.find('/') != std::string::npos)
        return {};
    return name;
}

std::string UpdateChecker::cacheDirectory()
{
    if (const char *xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg)
        return std::string(xdg) + "/cutefish/isle-notch";
    if (const char *home = std::getenv("HOME"); home && *home)
        return std::string(home) + "/.cache/cutefish/isle-notch";
    return "/tmp/isle-notch";
}

UpdateChecker::Published UpdateChecker::parseRelease(const std::string &body)
{
    Published found;
    const auto read = base::json::Value::parse(body);
    if (!read || !read->isObject())
        return found;

    found.tag = (*read)["tag_name"].toString();
    found.url = (*read)["html_url"].toString();
    // A release answers with its tag; anything else, a login page or an error
    // document included, has no tag to speak of.
    if (found.tag.empty()) {
        found.url.clear();
        return found;
    }

    // The release's own files, of which the island wants the Debian package. One built for
    // this machine's architecture is preferred, because a release that carries several
    // publishes them all; a release that carries one package of no architecture said is
    // taken as it comes rather than being passed over.
    const auto &assets = (*read)["assets"];
    if (assets.isArray()) {
        std::vector<std::string> takes;
        for (const auto &one : assets.toArray()) {
            const std::string named = one["name"].toString();
            const std::string down = one["browser_download_url"].toString();
            if (!isPackage(named) || packageName(down).empty())
                continue;
            takes.push_back(down);
        }
        const auto ours = std::find_if(takes.begin(), takes.end(), [](const std::string &down) {
            return packageName(down).find("amd64") != std::string::npos;
        });
        found.asset = ours != takes.end() ? *ours : (takes.empty() ? std::string() : takes.front());
    }
    return found;
}

} // namespace cutefish::isle
