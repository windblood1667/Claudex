#pragma once

#include "platform.hpp"

#include <string>

namespace claudex {

// Copies |sourceExe| to |outputExe| and replaces the copy's icon resources
// with |iconFile| (.ico or .png). The running executable is never modified.
bool patchExecutableIcon(const fs::path& sourceExe, const fs::path& iconFile,
                         const fs::path& outputExe, std::string& error);

}  // namespace claudex
