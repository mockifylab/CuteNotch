// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

namespace cutefish::isle {

// One thing the machine has held. The desktop's clipboard history keeps these in its own
// index, so the island's shelf shows what was actually copied rather than what a card would
// like to have there; there is no door on the bus to ask through, only the file.
struct Clip {
    // What the row says: the snippet for a thing copied as text, the file's name for a thing
    // copied as files.
    std::string text;
    // Where it is, for a file. Empty for a snippet, which has no place to go.
    std::string path;
    bool file = false;
    // Whether the thing is a picture, which is the one kind of file the card can show rather
    // than only name. `path` is the file the centre holds it in, named by its hash.
    bool image = false;
    // How long since it was copied, which is what the shelf's clock is for: the setting says
    // how many days the island is willing to show.
    double agoSeconds = 0.0;
};

// Where the desktop keeps its clipboard index, for the watch that says when to read again.
std::string clipboardIndexPath();

// Whether the index has been written since the last look, which is what keeps a card open all
// afternoon from reading a hundred and seventy entries once a second.
bool clipboardIndexChanged(double &lastSeen,
                           const std::string &where = clipboardIndexPath());

// The shelf, newest first and no more than `limit` of them. `files` asks for the other half:
// what was copied as files rather than as text. Empty when the machine has copied nothing, or
// when the desktop keeps no history.
std::vector<Clip> readClips(size_t limit, bool files,
                            const std::string &where = clipboardIndexPath());

} // namespace cutefish::isle
