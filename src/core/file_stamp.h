// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <chrono>
#include <filesystem>
#include <string>

namespace cutefish::isle::file {

// Whether a file has been written to since the last look, keeping `seen` at the moment it was.
// The desktop's histories are read this way rather than watched, because a card left open all
// afternoon has no business pulling a hundred and seventy entries once a second.
//
// The stamp is seconds since the unix epoch, which is what the histories themselves use for
// the times they record. A file clock counts from an epoch of its own, so the two are only
// comparable once the reading has been turned into a wall clock.
inline bool writtenSince(const std::string &path, double &seen)
{
    std::error_code code;
    const auto stamp = std::filesystem::last_write_time(path, code);
    if (code)
        return false;
    const double since
            = double(std::chrono::duration_cast<std::chrono::nanoseconds>(
                             std::chrono::clock_cast<std::chrono::system_clock>(stamp)
                                     .time_since_epoch())
                             .count())
                    / 1e9;
    if (since == seen)
        return false;
    seen = since;
    return true;
}

} // namespace cutefish::isle::file
