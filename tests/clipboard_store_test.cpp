// SPDX-License-Identifier: BSD-3-Clause

#include "core/clipboard_store.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

using namespace cutefish;

namespace {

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

// The desktop's own numbering: 0 for a thing copied as text, 1 for a picture, 2 for files.
std::string stamp(double secondsAgo)
{
    return std::to_string(long(nowMs() - secondsAgo * 1000.0));
}

} // namespace

// The half the shelf shows first: what was copied as words, newest first, and whole. A row
// cuts itself to what the card can show, but the press puts back what was copied.
TEST(ClipboardStore, ReadsTheWordsTheMachineHeld)
{
    const std::string path = write("isle-clips-text.json",
                                   "[{\"key\":\"a\",\"kind\":0,\"copied\":" + stamp(600.0)
                                           + ",\"text\":\"second line\\nand the rest\","
                                             "\"files\":[]},"
                                             "{\"key\":\"b\",\"kind\":0,\"copied\":"
                                             + stamp(30.0)
                                             + ",\"text\":\"the newest one\",\"files\":[]}]");
    const std::vector<isle::Clip> found = isle::readClips(8, false, path);
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].text, "the newest one");
    EXPECT_EQ(found[1].text, "second line\nand the rest");
    EXPECT_FALSE(found[0].file);
    EXPECT_FALSE(found[0].image);
    EXPECT_TRUE(found[0].path.empty());
    EXPECT_NEAR(found[0].agoSeconds, 30.0, 2.0);
    EXPECT_NEAR(found[1].agoSeconds, 600.0, 2.0);
}

// A file is something to open, so the row says what it is called rather than the whole
// directory it lives in. A picture has no name of its own and gets the kind, with the file the
// centre holds it in — named by its hash, beside the index — kept for the card to show.
TEST(ClipboardStore, SeparatesTheFilesFromTheWords)
{
    const std::string path = write("isle-clips-files.json",
                                   "[{\"copied\":" + stamp(45.0)
                                           + ",\"kind\":2,\"files\":[\"/home/one/Desktop/My "
                                             "Resume.pdf\"],\"text\":\"ignored\",\"key\":\"x\","
                                             "\"imageType\":\"\"},"
                                             "{\"kind\":1,\"key\":\"deadbeef\",\"copied\":"
                                             + stamp(900.0)
                                             + ",\"text\":\"\",\"files\":[],\"imageType\":"
                                             "\"image/png\"},"
                                             "{\"kind\":0,\"key\":\"cafef00d\",\"copied\":"
                                             + stamp(5.0)
                                             + ",\"text\":\"a word, not a file\",\"files\":[]}]");
    const std::vector<isle::Clip> words = isle::readClips(8, false, path);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words[0].text, "a word, not a file");

    const std::vector<isle::Clip> things = isle::readClips(8, true, path);
    ASSERT_EQ(things.size(), 2u);
    EXPECT_EQ(things[0].text, "My Resume.pdf");
    EXPECT_EQ(things[0].path, "/home/one/Desktop/My Resume.pdf");
    EXPECT_TRUE(things[0].file);
    EXPECT_FALSE(things[0].image);
    EXPECT_EQ(things[1].text, "Image · png");
    EXPECT_EQ(things[1].path,
              (std::filesystem::temp_directory_path() / "deadbeef").string());
    EXPECT_TRUE(things[1].image);
}

// The list is capped to what the page can hold, and a machine with no history, or one whose
// file says something other than a list, leaves the page empty rather than wrong.
TEST(ClipboardStore, CapsAndToleratesWhatIsMissing)
{
    std::string text = "[";
    for (int i = 0; i < 12; ++i) {
        if (i)
            text += ",";
        text += "{\"kind\":0,\"key\":\"k" + std::to_string(i) + "\",\"copied\":"
                + stamp(double(i) * 60.0) + ",\"text\":\"Line " + std::to_string(i)
                + "\",\"files\":[]}";
    }
    text += "]";
    const std::vector<isle::Clip> found = isle::readClips(5, false, write("isle-clips-many.json", text));
    ASSERT_EQ(found.size(), 5u);
    EXPECT_EQ(found[0].text, "Line 0");
    EXPECT_EQ(found[4].text, "Line 4");

    EXPECT_TRUE(isle::readClips(8, false, "/nonexistent/isle-nothing.json").empty());
    EXPECT_TRUE(isle::readClips(8, true, write("isle-clips-junk.json", "{not a list}")).empty());
}

// The watch is what keeps a card open all afternoon from reading a hundred and seventy entries
// once a second: the file has to have been written to since the last look.
TEST(ClipboardStore, OnlyReadsAgainWhenTheIndexMoved)
{
    const std::string path = write("isle-clips-stamp.json", "[]");
    double seen = 0;
    EXPECT_TRUE(isle::clipboardIndexChanged(seen, path));
    EXPECT_GT(seen, 0.0);
    EXPECT_FALSE(isle::clipboardIndexChanged(seen, path));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const std::string again = write(
            "isle-clips-stamp.json",
            "[{\"kind\":0,\"key\":\"a\",\"copied\":" + stamp(1.0) + ",\"text\":\"new\"}]");
    EXPECT_EQ(again, path);
    double fresh = 0;
    EXPECT_TRUE(isle::clipboardIndexChanged(fresh, path));
    EXPECT_FALSE(isle::clipboardIndexChanged(fresh, path));

    std::error_code code;
    std::filesystem::remove(path, code);
    EXPECT_FALSE(isle::clipboardIndexChanged(fresh, "/nonexistent/isle-nothing.json"));
}
