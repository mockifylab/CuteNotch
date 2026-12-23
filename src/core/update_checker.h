// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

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

// The island's own update news, asked of wherever it was published to and taken from there.
//
// The notch ships as a .deb published on a git repository, and the desktop has no part in
// getting it, so the island asks its own repository what the newest release is, downloads the
// package that release carries, and hands it to the system's package installer, which asks the
// person for leave to write. The stages are separate calls because each one costs something the
// previous one did not: the first is a read, the second is the network's bandwidth, the third is
// the machine. Nothing runs without being asked for, and the checker never decides on its own
// that an update should happen.
class UpdateChecker
{
public:
    enum class Phase {
        Idle,       // not asked yet
        Checking,   // the release list is being read
        Current,    // what is published is what is installed
        Available,  // a newer release is published and has a package to take
        Downloading,// that package is coming down
        Downloaded, // it is on disk and ready to be put in
        Installing, // the package installer has it
        Installed,  // it went in; the island on screen is still the old one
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
        // The published release's own .deb, once a release that carries one has been read.
        std::string asset;
        // Where that package was put, once it has come down.
        std::string file;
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
    // Whether a stage of the update is running, which is what tells a page to leave its
    // button alone until the answer comes.
    bool isBusy() const;

    // Asks `repo`, given as "owner/name", for its latest release. The report
    // arrives through onReport, whether this returns true or not: an empty or
    // unusable repository name reports Unconfigured at once, without touching
    // the network. False when a stage is already in flight.
    bool check(const std::string &repo);
    // Brings down the .deb the last release was found to carry, into the island's own
    // corner of the cache, and reports Downloaded with the file it wrote. Asked of a
    // release whose package was already taken reports that one again rather than
    // fetching it twice. False when a stage is in flight or nothing was found to fetch.
    bool download();
    // Hands the downloaded package to the system's installer, which asks for leave to
    // write. Reports Installed when the installer says it took, Failed when it refused
    // or could not be reached. False when a stage is in flight or there is no package.
    bool install();
    // Stops a stage in flight; no report follows.
    void cancel();

    std::function<void(const Report &)> onReport;

    // What the release's own .deb is called, given its download address, so the file that
    // lands in the cache is recognisable rather than a number. Empty when the address has
    // no name in it, which is what an address that is not a release asset reads as.
    static std::string packageName(const std::string &asset);
    // The island's own corner of the cache, where a package is put before it is installed.
    static std::string cacheDirectory();

    // The published release's tag, its page, and the address of the .deb it carries, out of
    // the JSON the repository answers with. Empty strings when the body is not a release at
    // all, which is how a login page or an error document reads.
    struct Published {
        std::string tag;
        std::string url;
        std::string asset;
    };
    static Published parseRelease(const std::string &body);

    // The address the release is read from. The repository's own web page answers
    // an API request with a refusal rather than JSON, so this is the interface and
    // not the page a person would open; the page travels in a report instead.
    static std::string asking(const std::string &repo);

private:
    // One program run for a stage of the update, with what to say when it comes back
    // well. `then` is a last word on the report before it goes out, for the stages that
    // produce something the page has to know where it put.
    bool run(const std::string &program, const std::vector<std::string> &arguments,
             Phase whileRunning, Phase onSuccess, const std::string &whatFailed,
             std::function<void(Report &)> then = {});

    base::EventLoop *m_loop = nullptr;
    std::unique_ptr<base::Process> m_process;
    // Whether a stage is in flight, and which one, so a second ask cannot start beside the
    // first and so cancel() can tell a transfer to stop.
    bool m_busy = false;
    Phase m_activity = Phase::Idle;
    // What the last release check came back with, which is what download() and install()
    // act on: the address to fetch and the file that came down.
    Report m_found;
};

} // namespace cutefish::isle
