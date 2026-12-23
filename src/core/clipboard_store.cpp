// SPDX-License-Identifier: BSD-3-Clause

#include "core/clipboard_store.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "base/paths.h"
#include "core/file_stamp.h"
#include "core/simple_json.h"

namespace cutefish::isle {

namespace {

// What the index calls the kind of a thing: text, an image, or files. The desktop's own
// numbering, read from its file rather than assumed.
enum Kind {
    Text = 0,
    Image = 1,
    Files = 2,
};

// The last part of a path, which is the name a person knows a file by.
std::string nameOf(const std::string &path)
{
    const size_t at = path.find_last_of('/');
    return at == std::string::npos ? path : path.substr(at + 1);
}

} // namespace

std::string clipboardIndexPath()
{
    return (std::filesystem::path(cutefish::base::paths::dataHome())
            / "cutefish" / "clipboard-history" / "index.json")
            .string();
}

bool clipboardIndexChanged(double &lastSeen, const std::string &where)
{
    return file::writtenSince(where, lastSeen);
}

std::vector<Clip> readClips(size_t limit, bool files, const std::string &where)
{
    std::vector<Clip> found;
    std::ifstream file(where);
    if (!file)
        return found;
    const std::string text((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    const size_t first = text.find('[');
    if (first == std::string::npos)
        return found;

    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const double ms = double(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
    // An image is held in a file of its own beside the index, named by its hash, which is the
    // only way the card can show it.
    const std::string beside = std::filesystem::path(where).parent_path().string();

    json::Scanner scan {text};
    scan.at = first + 1;
    const char *const lists[] = {"files"};
    Clip came;
    std::string key;
    std::string imageType;
    double copied = 0;
    int kind = -1;
    while (json::eachObject(scan, lists, 1, [&](const std::string &name,
                                                const std::string &value, double number) {
               if (name == "text")
                   came.text = value;
               else if (name == "files")
                   came.path = value;
               else if (name == "key")
                   key = value;
               else if (name == "imageType")
                   imageType = value;
               else if (name == "copied")
                   copied = number;
               else if (name == "kind")
                   kind = int(number);
           })) {
        // The two halves of the shelf, kept apart because they are asked for apart: what was
        // copied as text goes back on the clipboard, and what was copied as files is something
        // to open.
        const bool wanted = files ? (kind == int(Files) || kind == int(Image))
                                  : (kind == int(Text) && !came.text.empty());
        if (wanted) {
            came.file = files;
            came.image = kind == int(Image);
            if (came.image) {
                // An image has no name of its own — it is a thing that was copied, held in a
                // file under its hash. The card says what it is and keeps the path, which is
                // where a thumbnail would come from.
                came.path = beside + "/" + key;
                const size_t slash = imageType.find('/');
                came.text = slash == std::string::npos
                        ? "Image"
                        : "Image · " + imageType.substr(slash + 1);
            } else if (came.file) {
                // A file is known by the last part of where it lives. A thing copied as words
                // already says what it is, and its name is the words themselves.
                came.text = nameOf(came.path);
            }
            came.agoSeconds = copied > 0 ? std::max(0.0, (ms - copied) / 1000.0) : 0.0;
            found.push_back(came);
        }
        came = {};
        key.clear();
        imageType.clear();
        copied = 0;
        kind = -1;
    }

    std::sort(found.begin(), found.end(), [](const Clip &a, const Clip &b) {
        return a.agoSeconds < b.agoSeconds;
    });
    if (found.size() > limit)
        found.resize(limit);
    // The text is kept whole: a row is cut to what the card can show, but pressing it puts
    // the thing back as it was, newlines and all.
    return found;
}

} // namespace cutefish::isle
