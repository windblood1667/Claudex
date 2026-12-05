#pragma once

#include "platform.hpp"

#include <string>
#include <string_view>

namespace claudex {

enum class IconFormat { Unknown, Png, Ico, Icns, Svg };

IconFormat detectIconFormat(std::string_view bytes);

// Reads the IHDR size of a PNG without decoding the image.
bool readPngSize(std::string_view png, int& width, int& height);

// Wraps one square PNG in an ICO container. Windows Vista and newer accept
// PNG-compressed icon entries. The ICO directory cannot describe edges above
// 256 pixels, so larger images are rejected instead of being silently scaled.
bool pngToIco(std::string_view png, std::string& out, std::string& error);

// Wraps one square PNG in an ICNS container using the matching PNG-based
// entry type (icp4, icp5, icp6, ic07 ... ic10).
bool pngToIcns(std::string_view png, std::string& out, std::string& error);

struct DesktopEntryFields {
    std::string name = "ClaudeX";
    std::string exec;
    std::string icon;
    std::string comment;
    std::string categories = "Development;Utility;";
};

std::string desktopEntryText(const DesktopEntryFields& fields);

// Returns the CFBundleIconFile value from an Info.plist, or |fallback|.
std::string plistIconName(std::string_view plistXml,
                          std::string_view fallback);

// Recognizes <root>.app/Contents/MacOS/<binary> and returns
// <root>.app/Contents/Resources.
bool macBundleResourcesDir(const fs::path& executablePath,
                           fs::path& resourcesDir);

// CLI beats the environment, which beats the config file. Returns the first
// non-blank value unchanged.
std::string chooseIconValue(const std::string& cli,
                            const std::string& env,
                            const std::string& config);

}  // namespace claudex
