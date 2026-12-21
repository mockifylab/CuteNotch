// SPDX-License-Identifier: BSD-3-Clause

#include "core/update_checker.h"

#include <algorithm>
#include <cctype>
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
    return m_checking;
}

bool UpdateChecker::check(const std::string &repo)
{
    if (m_checking)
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

    Report held;
    held.url = "https://github.com/" + repo + "/releases";
    m_checking = true;
    m_process = std::make_unique<base::Process>(m_loop);
    m_process->setStandardErrorForwarded(false);

    const std::string asked = asking(repo);
    m_process->onFinished = [this, repo, asked](int exitCode, bool crashed) {
        if (!m_checking)
            return;
        m_checking = false;
        const std::string body = m_process ? m_process->standardOutput() : std::string();

        Report report;
        report.url = asked;
        if (crashed || exitCode != 0) {
            // 6 and 7 are the host and the port, 28 is the time running out; all
            // three mean the machine could not be reached rather than that the
            // island is behind. 22 is an answer that says there is nothing there.
            const bool outOfReach = exitCode == 6 || exitCode == 7 || exitCode == 28;
            report.phase = outOfReach ? Phase::Offline : Phase::Failed;
            report.detail = outOfReach ? "GitHub could not be reached"
                                       : (exitCode == 22 ? "No release is published at " + repo
                                                         : "The transfer failed");
        } else {
            const Published found = parseRelease(body);
            if (found.tag.empty()) {
                report.phase = Phase::Failed;
                report.detail = "The answer was not a release";
            } else {
                report.latest = found.tag;
                report.url = found.url.empty() ? asked : found.url;
                report.phase = versionNewer(found.tag, kVersion) ? Phase::Available
                                                                : Phase::Current;
            }
        }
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
                                   asked})) {
        m_checking = false;
        m_process.reset();
        Report report;
        report.phase = Phase::Failed;
        report.detail = "No transfer program to ask with";
        report.url = held.url;
        if (onReport)
            onReport(report);
        return false;
    }
    return true;
}

void UpdateChecker::cancel()
{
    if (!m_checking)
        return;
    m_checking = false;
    if (m_process) {
        m_process->kill();
        m_process.reset();
    }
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
    if (found.tag.empty())
        found.url.clear();
    return found;
}

} // namespace cutefish::isle
