// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace cutefish::base {
class EventLoop;
class Process;
} // namespace cutefish::base

namespace cutefish::isle {

// What this build of the island is, so the island can say which version it is
// and know when a newer one is out. Set by the build; a tree built without the
// define still says it is a development copy rather than claiming a release.
#ifndef ISLE_NOTCH_VERSION
#define ISLE_NOTCH_VERSION "0.0.0-dev"
#endif
inline constexpr const char *kVersion = ISLE_NOTCH_VERSION;

// Whether one dotted version is newer than another, read a number at a time so
// "0.10.0" is newer than "0.9.0" and a leading "v" or a trailing "-dev" is
// whatever the release happened to be called. A part that is not a number ends
// the comparison there, which is what makes 0.2.0-rc1 older than 0.2.0.
bool versionNewer(const std::string &candidate, const std::string &installed);

// The island's own update news, asked of wherever it was published to.
//
// The notch ships as a .deb built from a git repository, and the desktop has no
// part in getting it, so an update is found rather than installed: the checker
// asks the repository for its latest published release and says what it found.
// It is the only network the island does, it runs through the system's own
// transfer program rather than linking one, and nothing is written, replaced or
// restarted here — the file the running island was built from is left alone.
class UpdateChecker
{
public:
    enum class Phase {
        Idle,       // not asked yet
        Checking,   // the transfer is running
        Current,    // what is published is what is installed
        Available,  // a newer release is published
        Unconfigured, // no repository was ever named
        Offline,    // nothing could be reached
        Failed,     // reached, and the answer was not one to read
    };

    struct Report {
        Phase phase = Phase::Idle;
        std::string installed = kVersion;
        // The release's own name as published, empty until one was read.
        std::string latest;
        // Where to read about it and take it, which is the release page.
        std::string url;
        // What went wrong, or what to set, in the phases that need saying.
        std::string detail;
    };

    // The loop the answer is reported on; the calling thread's own when none is
    // given, which is what a program already running one wants.
    explicit UpdateChecker(base::EventLoop *loop = nullptr);
    ~UpdateChecker();

    UpdateChecker(const UpdateChecker &) = delete;
    UpdateChecker &operator=(const UpdateChecker &) = delete;

    bool isChecking() const;

    // Asks `repo`, given as "owner/name", for its latest release. The report
    // arrives through onReport, whether this returns true or not: an empty or
    // unusable repository name reports Unconfigured at once, without touching
    // the network. False when a check is already in flight.
    bool check(const std::string &repo);
    // Stops a check in flight; no report follows.
    void cancel();

    std::function<void(const Report &)> onReport;

    // The published release's tag, and its page, out of the JSON the repository
    // answers with. Empty strings when the body is not a release at all, which
    // is how a login page or an error document reads.
    struct Published {
        std::string tag;
        std::string url;
    };
    static Published parseRelease(const std::string &body);

    // The address the release is read from. The repository's own web page answers
    // an API request with a refusal rather than JSON, so this is the interface and
    // not the page a person would open; the page travels in a report instead.
    static std::string asking(const std::string &repo);

private:
    base::EventLoop *m_loop = nullptr;
    std::unique_ptr<base::Process> m_process;
    bool m_checking = false;
};

} // namespace cutefish::isle
