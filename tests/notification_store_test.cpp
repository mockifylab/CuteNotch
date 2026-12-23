// SPDX-License-Identifier: BSD-3-Clause

#include "core/notification_store.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace cutefish;

namespace {

// The centre writes one long line of objects whose keys come in whatever order its own
// dictionary held them. A file of the machine's is not something the card can ask to be
// tidy, so the test writes one that is not.
std::string write(const std::string &name, const std::string &text)
{
    const std::string path = std::filesystem::temp_directory_path() / name;
    std::ofstream file(path);
    file << text;
    file.close();
    return path;
}

double nowMs()
{
    return double(std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count());
}

} // namespace

// What the page shows is what the file said, in the order a person wants: newest first, and
// the summary rather than the application's name.
TEST(NotificationStore, ReadsTheCentresOwnFile)
{
    const std::string path = write("isle-notices-one.json",
                                   "[{\"body\":\"Installed. Restart to take it.\",\"appName\":"
                                   "\"Settings\",\"created\":"
                                   + std::to_string(long(nowMs() - 90'000))
                                   + ",\"summary\":\"Updates\",\"image\":\"\",\"service\":\":1.9\"},"
                                     "{\"summary\":\"Finished \\\"this\\\" turn\\nand \\u00e9\","
                                     "\"appName\":\"Qoder\",\"created\":"
                                   + std::to_string(long(nowMs() - 40'000)) + ",\"body\":\"\"}]");

    const std::vector<isle::Notice> found = isle::readNotifications(8, path);
    ASSERT_EQ(found.size(), 2u);
    // The newest is first, whichever order the file put them in.
    EXPECT_EQ(found[0].title, "Finished \"this\" turn and é");
    EXPECT_EQ(found[0].app, "Qoder");
    EXPECT_NEAR(found[0].agoSeconds, 40.0, 5.0);
    EXPECT_EQ(found[1].title, "Updates");
    EXPECT_EQ(found[1].body, "Installed. Restart to take it.");
    EXPECT_NEAR(found[1].agoSeconds, 90.0, 5.0);
}

// A thing with no name of its own is still a thing that was said, and the row has to hold
// something.
TEST(NotificationStore, FallsBackToWhatItHas)
{
    const std::string path = write("isle-notices-two.json",
                                   "[{\"body\":\"Only a sentence\",\"appName\":\"Notes\",\"created\":"
                                   + std::to_string(long(nowMs())) + "}]");
    const std::vector<isle::Notice> found = isle::readNotifications(8, path);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].title, "Only a sentence");
}

// The card holds four rows, so the file is cut to four — and a machine that has said nothing,
// or whose centre has written no file yet, says so by having nothing on the page.
TEST(NotificationStore, KeepsTheNewestAndNoMore)
{
    std::string text = "[";
    for (int i = 0; i < 9; ++i) {
        if (i)
            text += ",";
        text += "{\"summary\":\"Line " + std::to_string(i) + "\",\"body\":\"\",\"appName\":\"A\","
                + "\"created\":" + std::to_string(long(nowMs()) - i * 1000) + "}";
    }
    text += "]";
    const std::vector<isle::Notice> found = isle::readNotifications(4, write("isle-notices-three.json", text));
    ASSERT_EQ(found.size(), 4u);
    EXPECT_EQ(found[0].title, "Line 0");
    EXPECT_EQ(found[3].title, "Line 3");

    EXPECT_TRUE(isle::readNotifications(4, "/nonexistent/isle-nothing.json").empty());
    EXPECT_TRUE(isle::readNotifications(4, write("isle-notices-four.json", "not json at all")).empty());
}
