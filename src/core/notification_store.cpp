// SPDX-License-Identifier: BSD-3-Clause

#include "core/notification_store.h"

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

std::string notificationHistoryPath()
{
    // The centre's file sits beside the island's own settings, in the same directory the
    // shell writes them both to.
    const std::filesystem::path beside = std::filesystem::path(
            cutefish::base::paths::cutefishConfig("isle-notch")).parent_path();
    return (beside / "notification-history.json").string();
}

bool notificationHistoryChanged(double &lastSeen)
{
    return file::writtenSince(notificationHistoryPath(), lastSeen);
}

std::vector<Notice> readNotifications(size_t limit, const std::string &where)
{
    std::vector<Notice> found;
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

    json::Scanner scan {text};
    scan.at = first + 1;
    Notice came;
    double created = 0;
    while (json::eachObject(scan, nullptr, 0, [&](const std::string &name,
                                                  const std::string &value, double number) {
               if (name == "summary")
                   came.title = value;
               else if (name == "body")
                   came.body = value;
               else if (name == "appName")
                   came.app = value;
               else if (name == "created")
                   created = number;
           })) {
        // The centre calls the application after the thing it said, which is the least
        // useful of the names it keeps: the summary is what a person came to read.
        if (!came.title.empty() || !came.body.empty()) {
            if (came.title.empty())
                came.title = came.body;
            came.agoSeconds = created > 0 ? std::max(0.0, (ms - created) / 1000.0) : 0.0;
            found.push_back(came);
        }
        came = {};
        created = 0;
    }

    std::sort(found.begin(), found.end(), [](const Notice &a, const Notice &b) {
        return a.agoSeconds < b.agoSeconds;
    });
    if (found.size() > limit)
        found.resize(limit);
    for (Notice &one: found) {
        one.title = json::clip(one.title, 64);
        one.body = json::clip(one.body, 90);
        one.app = json::clip(one.app, 24);
    }
    return found;
}

} // namespace cutefish::isle
