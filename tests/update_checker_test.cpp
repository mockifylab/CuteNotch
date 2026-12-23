// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/update_checker.h"

using namespace cutefish::isle;

TEST(VersionNewer, ReadsNumbersNotText)
{
    // A number read as text would call 0.10.0 older than 0.9.0, which is the one
    // mistake an update check cannot make.
    EXPECT_TRUE(versionNewer("0.10.0", "0.9.0"));
    EXPECT_TRUE(versionNewer("1.0.0", "0.99.99"));
    EXPECT_FALSE(versionNewer("0.9.0", "0.10.0"));
}

TEST(VersionNewer, IgnoresWhatAReleaseIsCalled)
{
    EXPECT_TRUE(versionNewer("v1.2.0", "1.1.0"));
    EXPECT_TRUE(versionNewer("1.2", "1.1.9"));
    // A part nobody wrote is zero, so 2.0 is the same release as 2.0.0 and older
    // than 2.0.1.
    EXPECT_FALSE(versionNewer("2.0", "2.0.0"));
    EXPECT_FALSE(versionNewer("2.0", "2.0.1"));
    EXPECT_TRUE(versionNewer("2.0.1", "2.0"));
}

TEST(VersionNewer, AReleaseBeatsItsOwnLookAhead)
{
    EXPECT_FALSE(versionNewer("1.2.0-rc1", "1.2.0"));
    EXPECT_TRUE(versionNewer("1.2.0", "1.2.0-rc1"));
    EXPECT_FALSE(versionNewer("1.2.0-rc1", "1.2.0-rc2"));
    // What this tree says it is when it was built without the define.
    EXPECT_TRUE(versionNewer("0.1.0", "0.0.0-dev"));
}

TEST(VersionNewer, SaysNothingWhenItCannotRead)
{
    EXPECT_FALSE(versionNewer("", "0.1.0"));
    EXPECT_FALSE(versionNewer("latest", "0.1.0"));
}

TEST(ParseRelease, TakesTheTagAndThePage)
{
    const auto found = UpdateChecker::parseRelease(R"({
        "tag_name": "v0.2.0",
        "name": "Second island",
        "html_url": "https://github.com/a/b/releases/tag/v0.2.0"
    })");
    EXPECT_EQ(found.tag, "v0.2.0");
    EXPECT_EQ(found.url, "https://github.com/a/b/releases/tag/v0.2.0");
}

TEST(ParseRelease, ReadsNothingFromAnAnswerThatIsNotARelease)
{
    // A captive portal, a rate-limit notice, or the bus's own error page: none of
    // them is a release, and none of them should be read as one.
    EXPECT_EQ(UpdateChecker::parseRelease("<html>").tag, "");
    EXPECT_EQ(UpdateChecker::parseRelease("{}").tag, "");
    EXPECT_EQ(UpdateChecker::parseRelease(R"({"message":"Not Found"})").tag, "");
    EXPECT_EQ(UpdateChecker::parseRelease("").url, "");
}

TEST(ParseRelease, TakesThePackageTheReleaseCarries)
{
    const auto found = UpdateChecker::parseRelease(R"({
        "tag_name": "v0.2.0",
        "html_url": "https://github.com/a/b/releases/tag/v0.2.0",
        "assets": [
            {"name": "SHA256SUMS", "browser_download_url": "https://github.com/a/b/releases/download/v0.2.0/SHA256SUMS"},
            {"name": "cutefish-isle-notch_0.2.0_amd64.deb", "browser_download_url": "https://github.com/a/b/releases/download/v0.2.0/cutefish-isle-notch_0.2.0_amd64.deb"},
            {"name": "cutefish-isle-notch_0.2.0_arm64.deb", "browser_download_url": "https://github.com/a/b/releases/download/v0.2.0/cutefish-isle-notch_0.2.0_arm64.deb"}
        ]
    })");
    // The machine's own architecture, not whichever asset was published first.
    EXPECT_EQ(found.asset,
              "https://github.com/a/b/releases/download/v0.2.0/cutefish-isle-notch_0.2.0_amd64.deb");
}

TEST(ParseRelease, TakesASinglePackageWhateverItIsCalled)
{
    const auto found = UpdateChecker::parseRelease(R"({
        "tag_name": "v0.2.0",
        "assets": [{"name": "island.deb", "browser_download_url": "https://github.com/a/b/releases/download/v0.2.0/island.deb"}]
    })");
    EXPECT_EQ(found.asset, "https://github.com/a/b/releases/download/v0.2.0/island.deb");
}

TEST(ParseRelease, SaysThereIsNothingToTake)
{
    // A release with notes and sources but no built package: the island can still say the
    // newer version exists, but there is no update it could perform.
    const auto found = UpdateChecker::parseRelease(R"({
        "tag_name": "v0.2.0",
        "assets": [{"name": "source.tar.gz", "browser_download_url": "https://github.com/a/b/archive/v0.2.0.tar.gz"}]
    })");
    EXPECT_EQ(found.tag, "v0.2.0");
    EXPECT_EQ(found.asset, "");
}

TEST(PackageName, OnlyWritesDownAPlainPackage)
{
    EXPECT_EQ(UpdateChecker::packageName("https://host/a/b/releases/download/v1/island_amd64.deb"),
              "island_amd64.deb");
    // A query or a fragment is not part of the name, and an address with no name in it is
    // nothing the island will make a path from.
    EXPECT_EQ(UpdateChecker::packageName("https://host/a/island.deb?token=abc"), "island.deb");
    EXPECT_EQ(UpdateChecker::packageName("https://host/a/island.deb#sha"), "island.deb");
    EXPECT_EQ(UpdateChecker::packageName("island.deb"), "");
    EXPECT_EQ(UpdateChecker::packageName("https://host/a/island.tar.gz"), "");
    // The name that would escape the cache, which is why the address is read rather than asked.
    EXPECT_EQ(UpdateChecker::packageName("https://host/a/..%2F..%2Fevil.deb"), "");
    EXPECT_EQ(UpdateChecker::packageName("https://host/a/../../etc/passwd"), "");
    EXPECT_EQ(UpdateChecker::packageName(""), "");
}

TEST(Stages, RefuseWithoutSomethingToActOn)
{
    // Nothing has been asked, so there is no package to fetch and no file to install. The
    // answer is said through onReport rather than only through the return value, because it is
    // the answer the page draws.
    UpdateChecker checker;
    std::vector<UpdateChecker::Phase> said;
    checker.onReport = [&said](const UpdateChecker::Report &report) {
        said.push_back(report.phase);
    };
    EXPECT_FALSE(checker.download());
    EXPECT_FALSE(checker.install());
    ASSERT_EQ(said.size(), 2u);
    EXPECT_EQ(said[0], UpdateChecker::Phase::Failed);
    EXPECT_EQ(said[1], UpdateChecker::Phase::Failed);
    EXPECT_FALSE(checker.isBusy());
}

TEST(Asking, NamesTheInterfaceRatherThanThePage)
{
    // GitHub's own release page answers a request that asks for JSON with a refusal,
    // so the address asked of and the address the card links to are not the same one.
    EXPECT_EQ(UpdateChecker::asking("a/b"),
              std::string("https://api.github.com/repos/a/b/releases/latest"));
}

TEST(Check, ReportsAnUnsetRepositoryWithoutAskingAnyone)
{
    UpdateChecker checker;
    UpdateChecker::Report came;
    int reports = 0;
    checker.onReport = [&](const UpdateChecker::Report &report) {
        came = report;
        ++reports;
    };
    // Nothing was named, so no transfer runs and no loop is needed to answer.
    for (const char *unset : {"", "justaname", "two/slashes/here", "/no-owner", "no-name/"}) {
        reports = 0;
        EXPECT_TRUE(checker.check(unset)) << unset;
        EXPECT_EQ(reports, 1) << unset;
        EXPECT_EQ(came.phase, UpdateChecker::Phase::Unconfigured) << unset;
        EXPECT_FALSE(checker.isChecking()) << unset;
    }
}

TEST(Check, SaysWhichIslandThisIs)
{
    UpdateChecker::Report idle;
    EXPECT_EQ(idle.installed, std::string(kVersion));
}
