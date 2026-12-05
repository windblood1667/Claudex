#pragma once

#include "platform.hpp"

#include <string>

namespace claudex {

struct IconApplyResult {
    bool ok = false;
    // False when this platform has no surface for the requested action, such
    // as a bare macOS binary without a .app bundle.
    bool supported = true;
    bool warning = false;
    std::string message;
};

// Applies the icon to the surfaces this platform can update while the
// launcher is running. Never fails startup: callers log the result.
IconApplyResult applyStartupIcon(const fs::path& executablePath,
                                 const fs::path& iconPath);

// Installs a persistent desktop artifact: a Windows shortcut, the macOS
// bundle icon, or a Linux desktop entry plus icon.
IconApplyResult installIcon(const fs::path& executablePath,
                            const fs::path& iconPath);

// Produces a new branded artifact:
//   Windows: a copy of the executable with rewritten icon resources
//   macOS:   a new .app bundle
//   Linux:   an AppDir, plus an AppImage when appimagetool is available
IconApplyResult brandApplication(const fs::path& executablePath,
                                 const fs::path& iconPath,
                                 const fs::path& outputPath);

}  // namespace claudex
