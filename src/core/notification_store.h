// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

namespace cutefish::isle {

// One thing the desktop has said. The shell keeps these in its own file, so the island can
// say what the notification centre says rather than inventing a list of its own; there is
// no door on the bus to ask through, only the file the centre writes.
struct Notice {
    // What it was called, and what it had to say. The shell's own words, cut short here
    // rather than on the card, so a page of four holds four sentences.
    std::string title;
    std::string body;
    // Which application said it, which is the row's badge.
    std::string app;
    // When it arrived, as the seconds since it did — the file holds a wall-clock
    // millisecond stamp, which is turned into this where it is read.
    double agoSeconds = 0.0;
};

// Where the shell keeps them, for the watch that says when to read again.
std::string notificationHistoryPath();

// The desktop's notification centre, newest first and no more than `limit` of them. Empty
// when there is no file, which is a machine that has said nothing yet. `where` is the
// centre's own file; a test names another.
std::vector<Notice> readNotifications(size_t limit,
                                      const std::string &where = notificationHistoryPath());

// Whether the file has been written since the last look, which is what keeps a card open
// all afternoon from reading it once a second.
bool notificationHistoryChanged(double &lastSeen);

} // namespace cutefish::isle
