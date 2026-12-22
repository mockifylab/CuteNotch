// SPDX-License-Identifier: BSD-3-Clause

#include "core/program_paths.h"

#include <filesystem>
#include <system_error>

namespace cutefish::isle {

std::string siblingProgram(const std::string &name)
{
    std::error_code ec;
    const std::filesystem::path here = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        const std::filesystem::path sibling = here.parent_path() / name;
        if (std::filesystem::exists(sibling, ec))
            return sibling.string();
    }
    return name;
}

} // namespace cutefish::isle
