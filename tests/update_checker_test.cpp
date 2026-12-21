// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <string>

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
