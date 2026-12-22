// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>

namespace cutefish::isle {

// The path to one of this project's own programs, by the name its package installs it
// under: looked for beside this process first, so a notch run out of a build tree opens
// that build's settings rather than the installed ones, and left as a bare name for PATH
// when it is not there.
std::string siblingProgram(const std::string &name);

} // namespace cutefish::isle
