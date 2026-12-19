// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "core/notch_config.h"

using namespace cutefish::isle;

namespace {

// A file of the test's own, so nothing here touches ~/.config/cutefish, and a
// test run does not depend on what the desktop happens to hold.
struct Scratch
{
    Scratch()
    {
        char pattern[] = "/tmp/isle-notch-tests-XXXXXX";
        const char *made = mkdtemp(pattern);
        directory = made ? made : "/tmp";
        path = directory + "/isle-notch.conf";
    }
    ~Scratch()
    {
        std::remove(path.c_str());
        std::remove(vendorPath().c_str());
        ::rmdir(directory.c_str());
    }

    // What the file says, for a test about a hand edit rather than a setter.
    void overwrite(const std::string &text) const
    {
        std::ofstream out(path);
        out << text;
    }

    void write(const std::string &at, const std::string &text) const
    {
        std::ofstream out(at);
        out << text;
    }

    std::string vendorPath() const
    {
        return directory + "/defaults.conf";
    }

    std::string holds() const
    {
        std::ifstream in(path);
        std::stringstream buffer;
        buffer << in.rdbuf();
        return buffer.str();
    }

    std::string directory;
    std::string path;
};

} // namespace

TEST(NotchConfig, WhatTheFileDoesNotSayIsTheDefault)
{
    Scratch where;
    const NotchConfig config(where.path, {});
    EXPECT_TRUE(config.enabled());
    EXPECT_EQ(config.shape(), "auto");
    EXPECT_EQ(config.expandedWidth(), 420);
    EXPECT_EQ(config.cornerRadius(), 22);
    EXPECT_DOUBLE_EQ(config.glass(), 0.85);
    EXPECT_TRUE(config.media());
    EXPECT_TRUE(config.timers());
    EXPECT_TRUE(config.assistant());
    EXPECT_TRUE(config.bot());
    EXPECT_TRUE(config.peek());
    EXPECT_TRUE(config.indicator());
    EXPECT_TRUE(config.shelf());
    EXPECT_EQ(config.shelfDays(), 7);
}

TEST(NotchConfig, ThePackagedDefaultsComeUnderTheUserFile)
{
    Scratch where;
    where.write(where.vendorPath(), "[Island]\nglass=0.4\nshape=wide\nexpandedWidth=560\n");
    where.overwrite("[Island]\nexpandedWidth=380\n");
    const NotchConfig config(where.path, where.vendorPath());
    // The vendor's for what nobody chose, the user's for what they did, the
    // built-in for what neither mentioned.
    EXPECT_DOUBLE_EQ(config.glass(), 0.4);
    EXPECT_EQ(config.shape(), "wide");
    EXPECT_EQ(config.expandedWidth(), 380);
    EXPECT_EQ(config.shelfDays(), 7);
}

TEST(NotchConfig, APackagedDefaultThatDoesNotFitIsNotUsed)
{
    Scratch where;
    where.write(where.vendorPath(), "[Island]\nexpandedWidth=9999\nshape=round\nglass=0.4\n");
    const NotchConfig config(where.path, where.vendorPath());
    EXPECT_EQ(config.expandedWidth(), 420);
    EXPECT_EQ(config.shape(), "auto");
    EXPECT_DOUBLE_EQ(config.glass(), 0.4);
}

TEST(NotchConfig, ASetterLeavesTheValueInTheFile)
{
    Scratch where;
    {
        NotchConfig config(where.path);
        EXPECT_FALSE(config.setShape("wide").has_value());
        EXPECT_FALSE(config.setExpandedWidth(520).has_value());
        EXPECT_FALSE(config.setGlass(0.4).has_value());
        EXPECT_FALSE(config.setMedia(false).has_value());
    }
    // What the notch wrote is what the next run reads, which is how a change made
    // over D-Bus outlives the notch.
    const NotchConfig again(where.path);
    EXPECT_EQ(again.shape(), "wide");
    EXPECT_EQ(again.expandedWidth(), 520);
    EXPECT_DOUBLE_EQ(again.glass(), 0.4);
    EXPECT_FALSE(again.media());
    EXPECT_NE(where.holds().find("[Island]"), std::string::npos);
    EXPECT_NE(where.holds().find("shape=wide"), std::string::npos);
}

TEST(NotchConfig, AValueThatDoesNotFitIsRefusedAndStaysAsItWas)
{
    Scratch where;
    NotchConfig config(where.path);
    EXPECT_TRUE(config.setExpandedWidth(200).has_value());
    EXPECT_TRUE(config.setExpandedWidth(700).has_value());
    EXPECT_TRUE(config.setCornerRadius(3).has_value());
    EXPECT_TRUE(config.setShelfDays(0).has_value());
    EXPECT_TRUE(config.setGlass(1.5).has_value());
    EXPECT_TRUE(config.setShape("notch").has_value());
    EXPECT_EQ(config.expandedWidth(), 420);
    EXPECT_EQ(config.cornerRadius(), 22);
    EXPECT_EQ(config.shelfDays(), 7);
    EXPECT_DOUBLE_EQ(config.glass(), 0.85);
    EXPECT_EQ(config.shape(), "auto");
    // A refusal writes nothing, so the file stays as the settings window last
    // left it rather than holding a value the notch will not use.
    EXPECT_EQ(where.holds().find("expandedWidth"), std::string::npos);
    EXPECT_EQ(where.holds().find("shape"), std::string::npos);
    // The reason says what to do about it, which is what the window shows.
    const std::optional<std::string> why = config.setExpandedWidth(100);
    ASSERT_TRUE(why.has_value());
    EXPECT_NE(why->find("320"), std::string::npos);
    EXPECT_NE(config.setShape("notch")->find("compact"), std::string::npos);
}

TEST(NotchConfig, AHandEditOutsideItsBoundsReadsAsTheDefault)
{
    Scratch where;
    where.overwrite("[Island]\n"
                    "expandedWidth=90\n"
                    "shape=banana\n"
                    "glass=3\n"
                    "cornerRadius=notanumber\n"
                    "shelf=true\n"
                    "shelfDays=4\n");
    const NotchConfig config(where.path);
    // Each value is its own: one the notch cannot use falls back, and the rest of
    // the file still counts.
    EXPECT_EQ(config.expandedWidth(), 420);
    EXPECT_EQ(config.shape(), "auto");
    EXPECT_DOUBLE_EQ(config.glass(), 0.85);
    EXPECT_EQ(config.cornerRadius(), 22);
    EXPECT_TRUE(config.shelf());
    EXPECT_EQ(config.shelfDays(), 4);
}

TEST(NotchConfig, ReloadNamesWhatMoved)
{
    Scratch where;
    NotchConfig config(where.path);
    std::vector<std::string> moved;
    auto follow = config.changed.connect([&moved](std::string name) { moved.push_back(std::move(name)); });

    where.overwrite("[Island]\n"
                    "expandedWidth=480\n"
                    "shape=compact\n"
                    "timers=false\n");
    config.reload();
    EXPECT_EQ(moved, (std::vector<std::string> {"shape", "expandedWidth", "timers"}));

    // Reading the same file again moves nothing.
    moved.clear();
    config.reload();
    EXPECT_TRUE(moved.empty());
}

TEST(NotchConfig, ARejectionLeavesTheSignalQuiet)
{
    Scratch where;
    NotchConfig config(where.path);
    std::vector<std::string> moved;
    auto follow = config.changed.connect([&moved](std::string name) { moved.push_back(std::move(name)); });
    EXPECT_TRUE(config.setCornerRadius(100).has_value());
    EXPECT_TRUE(moved.empty());
    EXPECT_FALSE(config.setCornerRadius(16).has_value());
    EXPECT_EQ(moved, (std::vector<std::string> {"cornerRadius"}));
}
