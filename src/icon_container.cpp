#include "icon_container.hpp"

#include "text_util.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>

namespace claudex {
namespace {

constexpr unsigned char kPngSignature[8] = {0x89, 0x50, 0x4E, 0x47,
                                             0x0D, 0x0A, 0x1A, 0x0A};

bool hasPrefix(std::string_view bytes, std::string_view prefix) {
    return bytes.size() >= prefix.size() &&
           bytes.substr(0, prefix.size()) == prefix;
}

bool hasPngSignature(std::string_view bytes) {
    if (bytes.size() < sizeof(kPngSignature)) {
        return false;
    }
    for (std::size_t i = 0; i < sizeof(kPngSignature); ++i) {
        if (static_cast<unsigned char>(bytes[i]) != kPngSignature[i]) {
            return false;
        }
    }
    return true;
}

std::uint32_t readBigEndian32(std::string_view bytes, std::size_t offset) {
    return (static_cast<std::uint32_t>(
                static_cast<unsigned char>(bytes[offset]))
            << 24) |
           (static_cast<std::uint32_t>(
                static_cast<unsigned char>(bytes[offset + 1]))
            << 16) |
           (static_cast<std::uint32_t>(
                static_cast<unsigned char>(bytes[offset + 2]))
            << 8) |
           static_cast<std::uint32_t>(
               static_cast<unsigned char>(bytes[offset + 3]));
}

void appendLittleEndian16(std::string& out, std::uint16_t value) {
    out.push_back(static_cast<char>(value & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
}

void appendLittleEndian32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>(value & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
    out.push_back(static_cast<char>((value >> 16) & 0xFF));
    out.push_back(static_cast<char>((value >> 24) & 0xFF));
}

void appendBigEndian32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>((value >> 24) & 0xFF));
    out.push_back(static_cast<char>((value >> 16) & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
    out.push_back(static_cast<char>(value & 0xFF));
}

bool squarePngSize(std::string_view png, int& size, std::string& error) {
    int width = 0;
    int height = 0;
    if (!readPngSize(png, width, height)) {
        error = "not a valid PNG image";
        return false;
    }
    if (width != height) {
        error = "the icon PNG must be square";
        return false;
    }
    size = width;
    return true;
}

std::string icnsTypeForSize(int size) {
    // icp4/icp5/icp6 are legacy 16/32/64 PNG types that macOS iconutil and
    // Finder misparse. Use the modern types: ic11 is the 32px (16@2x) slot,
    // ic12 is 64px (32@2x), and ic07+ cover the larger sizes.
    switch (size) {
        case 16:
        case 32:
            return "ic11";
        case 64:
            return "ic12";
        case 128:
            return "ic07";
        case 256:
            return "ic08";
        case 512:
            return "ic09";
        case 1024:
            return "ic10";
        default:
            return {};
    }
}

std::string quoteDesktopExec(std::string value) {
    std::string quoted = "\"";
    for (char character : value) {
        if (character == '\\' || character == '"') {
            quoted.push_back('\\');
        }
        if (character == '%') {
            // A bare % starts an Exec field code.
            quoted.push_back('%');
        }
        quoted.push_back(character);
    }
    quoted.push_back('"');
    return quoted;
}

std::string stripXmlWhitespace(std::string_view text) {
    std::size_t start = 0;
    while (start < text.size() &&
           std::isspace(static_cast<unsigned char>(text[start]))) {
        ++start;
    }
    std::size_t end = text.size();
    while (end > start &&
           std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(start, end - start));
}

}  // namespace

IconFormat detectIconFormat(std::string_view bytes) {
    if (hasPngSignature(bytes)) {
        return IconFormat::Png;
    }
    if (bytes.size() >= 4 && hasPrefix(bytes, "icns")) {
        return IconFormat::Icns;
    }
    if (bytes.size() >= 6 && bytes[0] == '\0' && bytes[1] == '\0' &&
        bytes[2] == '\x01' && bytes[3] == '\0') {
        return IconFormat::Ico;
    }

    std::string_view text = bytes;
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    if (hasPrefix(text, "<svg") ||
        (hasPrefix(text, "<?xml") &&
         text.find("<svg") != std::string_view::npos)) {
        return IconFormat::Svg;
    }
    return IconFormat::Unknown;
}

bool readPngSize(std::string_view png, int& width, int& height) {
    width = 0;
    height = 0;
    if (png.size() < 24 || !hasPngSignature(png)) {
        return false;
    }
    if (readBigEndian32(png, 8) != 13 || png.substr(12, 4) != "IHDR") {
        return false;
    }
    const std::uint32_t parsedWidth = readBigEndian32(png, 16);
    const std::uint32_t parsedHeight = readBigEndian32(png, 20);
    constexpr std::uint32_t kMaxInt = 0x7FFFFFFF;
    if (parsedWidth == 0 || parsedHeight == 0 ||
        parsedWidth > kMaxInt || parsedHeight > kMaxInt) {
        return false;
    }
    width = static_cast<int>(parsedWidth);
    height = static_cast<int>(parsedHeight);
    return true;
}

bool pngToIco(std::string_view png, std::string& out, std::string& error) {
    error.clear();
    int size = 0;
    if (!squarePngSize(png, size, error)) {
        return false;
    }
    if (size > 256) {
        error = "the ICO format supports images up to 256x256";
        return false;
    }

    out.clear();
    out.reserve(22 + png.size());

    // ICONDIR
    appendLittleEndian16(out, 0);  // reserved
    appendLittleEndian16(out, 1);  // type: icon
    appendLittleEndian16(out, 1);  // image count

    // ICONDIRENTRY. A zero edge encodes 256 pixels.
    out.push_back(static_cast<char>(size == 256 ? 0 : size));
    out.push_back(static_cast<char>(size == 256 ? 0 : size));
    out.push_back('\0');  // palette count
    out.push_back('\0');  // reserved
    appendLittleEndian16(out, 1);  // color planes
    appendLittleEndian16(out, 32);  // bits per pixel
    appendLittleEndian32(out, static_cast<std::uint32_t>(png.size()));
    appendLittleEndian32(out, 22);  // image offset

    out.append(png.data(), png.size());
    return true;
}

bool pngToIcns(std::string_view png, std::string& out, std::string& error) {
    error.clear();
    int size = 0;
    if (!squarePngSize(png, size, error)) {
        return false;
    }
    const std::string type = icnsTypeForSize(size);
    if (type.empty()) {
        error = "the ICNS format needs a square 16, 32, 64, 128, 256, 512, "
                "or 1024 pixel PNG";
        return false;
    }

    const std::uint32_t entryLength =
        static_cast<std::uint32_t>(8 + png.size());
    const std::uint32_t totalLength = entryLength + 8;

    out.clear();
    out.reserve(totalLength);
    out.append("icns", 4);
    appendBigEndian32(out, totalLength);
    out.append(type);
    appendBigEndian32(out, entryLength);
    out.append(png.data(), png.size());
    return true;
}

std::string desktopEntryText(const DesktopEntryFields& fields) {
    std::string text =
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Version=1.0\n";
    text += "Name=" + fields.name + "\n";
    text += "Exec=" + quoteDesktopExec(fields.exec) + "\n";
    if (!fields.icon.empty()) {
        text += "Icon=" + fields.icon + "\n";
    }
    text += "Terminal=true\n";
    if (!fields.categories.empty()) {
        text += "Categories=" + fields.categories + "\n";
    }
    if (!fields.comment.empty()) {
        text += "Comment=" + fields.comment + "\n";
    }
    return text;
}

std::string plistIconName(std::string_view plistXml,
                          std::string_view fallback) {
    const std::string_view key = "<key>CFBundleIconFile</key>";
    const std::size_t keyPosition = plistXml.find(key);
    if (keyPosition == std::string_view::npos) {
        return std::string(fallback);
    }
    const std::size_t stringStart =
        plistXml.find("<string>", keyPosition + key.size());
    if (stringStart == std::string_view::npos) {
        return std::string(fallback);
    }
    const std::size_t valueStart = stringStart + 8;
    const std::size_t valueEnd = plistXml.find("</string>", valueStart);
    if (valueEnd == std::string_view::npos) {
        return std::string(fallback);
    }
    const std::string value =
        stripXmlWhitespace(plistXml.substr(valueStart, valueEnd - valueStart));
    return value.empty() ? std::string(fallback) : value;
}

bool macBundleResourcesDir(const fs::path& executablePath,
                           fs::path& resourcesDir) {
    resourcesDir.clear();
    const fs::path macOsDir = executablePath.parent_path();
    if (macOsDir.filename() != "MacOS") {
        return false;
    }
    const fs::path contentsDir = macOsDir.parent_path();
    if (contentsDir.filename() != "Contents") {
        return false;
    }
    const fs::path bundleDir = contentsDir.parent_path();
    if (bundleDir.extension() != ".app") {
        return false;
    }
    resourcesDir = contentsDir / "Resources";
    return true;
}

std::string chooseIconValue(const std::string& cli,
                            const std::string& env,
                            const std::string& config) {
    if (!trim(cli).empty()) {
        return cli;
    }
    if (!trim(env).empty()) {
        return env;
    }
    if (!trim(config).empty()) {
        return config;
    }
    return {};
}

}  // namespace claudex
