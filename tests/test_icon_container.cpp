#include "test_framework.hpp"

#include "icon_container.hpp"

#include <cstdint>

using namespace claudex;

namespace {

void appendBigEndian32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>((value >> 24) & 0xFF));
    out.push_back(static_cast<char>((value >> 16) & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
    out.push_back(static_cast<char>(value & 0xFF));
}

std::uint16_t littleEndian16(const std::string& bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(
        static_cast<unsigned char>(bytes[offset]) |
        (static_cast<unsigned char>(bytes[offset + 1]) << 8));
}

std::uint32_t littleEndian32(const std::string& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(
               static_cast<unsigned char>(bytes[offset])) |
           (static_cast<std::uint32_t>(
                static_cast<unsigned char>(bytes[offset + 1]))
            << 8) |
           (static_cast<std::uint32_t>(
                static_cast<unsigned char>(bytes[offset + 2]))
            << 16) |
           (static_cast<std::uint32_t>(
                static_cast<unsigned char>(bytes[offset + 3]))
            << 24);
}

std::uint32_t bigEndian32(const std::string& bytes, std::size_t offset) {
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

std::string makePng(int width, int height) {
    std::string png;
    const char signature[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1A',
                               '\n'};
    png.append(signature, 8);
    appendBigEndian32(png, 13);  // IHDR length
    png += "IHDR";
    appendBigEndian32(png, static_cast<std::uint32_t>(width));
    appendBigEndian32(png, static_cast<std::uint32_t>(height));
    png.push_back(8);   // bit depth
    png.push_back(6);   // RGBA
    png.push_back(0);   // compression
    png.push_back(0);   // filter
    png.push_back(0);   // interlace
    png.append(4, '\0');  // CRC placeholder, not validated
    return png;
}

}  // namespace

TEST_CASE("icon/detects container formats by signature") {
    CHECK(detectIconFormat(makePng(32, 32)) == IconFormat::Png);
    CHECK(detectIconFormat(std::string("\0\0\1\0\1\0", 6)) ==
          IconFormat::Ico);
    CHECK(detectIconFormat(std::string("icns\0\0\0\x08", 8)) ==
          IconFormat::Icns);
    CHECK(detectIconFormat("<svg xmlns=\"http://www.w3.org/2000/svg\"/>") ==
          IconFormat::Svg);
    CHECK(detectIconFormat("<?xml version=\"1.0\"?><svg/>") ==
          IconFormat::Svg);
    CHECK(detectIconFormat("not an icon") == IconFormat::Unknown);
}

TEST_CASE("icon/reads the PNG pixel size") {
    int width = 0;
    int height = 0;
    REQUIRE(readPngSize(makePng(256, 128), width, height));
    CHECK_EQ(width, 256);
    CHECK_EQ(height, 128);

    CHECK_FALSE(readPngSize("too short", width, height));
}

TEST_CASE("icon/wraps a 256 PNG in an ICO container") {
    const std::string png = makePng(256, 256);
    std::string ico;
    std::string error;
    REQUIRE(pngToIco(png, ico, error));
    CHECK(error.empty());
    CHECK_EQ(ico.size(), 22 + png.size());
    CHECK_EQ(littleEndian16(ico, 0), 0);
    CHECK_EQ(littleEndian16(ico, 2), 1);
    CHECK_EQ(littleEndian16(ico, 4), 1);
    CHECK_EQ(static_cast<unsigned char>(ico[6]), 0);  // 256 encodes as 0
    CHECK_EQ(static_cast<unsigned char>(ico[7]), 0);
    CHECK_EQ(littleEndian16(ico, 10), 1);   // planes
    CHECK_EQ(littleEndian16(ico, 12), 32);  // bpp
    CHECK_EQ(littleEndian32(ico, 14), png.size());
    CHECK_EQ(littleEndian32(ico, 18), 22u);
    CHECK(ico.substr(22) == png);
}

TEST_CASE("icon/ICO rejects oversized and non-square PNGs") {
    std::string ico;
    std::string error;

    CHECK_FALSE(pngToIco(makePng(512, 512), ico, error));
    CHECK_FALSE(error.empty());

    error.clear();
    CHECK_FALSE(pngToIco(makePng(256, 128), ico, error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("icon/wraps PNGs in ICNS with the matching type code") {
    const std::string png = makePng(256, 256);
    std::string icns;
    std::string error;
    REQUIRE(pngToIcns(png, icns, error));
    CHECK(error.empty());
    CHECK(icns.size() == 8 + 8 + png.size());
    CHECK(icns.substr(0, 4) == "icns");
    CHECK_EQ(bigEndian32(icns, 4), icns.size());
    CHECK(icns.substr(8, 4) == "ic08");
    CHECK_EQ(bigEndian32(icns, 12), 8 + png.size());
    CHECK(icns.substr(16) == png);

    std::string small;
    REQUIRE(pngToIcns(makePng(16, 16), small, error));
    CHECK(small.substr(8, 4) == "ic11");
    REQUIRE(pngToIcns(makePng(32, 32), small, error));
    CHECK(small.substr(8, 4) == "ic11");
    REQUIRE(pngToIcns(makePng(64, 64), small, error));
    CHECK(small.substr(8, 4) == "ic12");
}

TEST_CASE("icon/ICNS rejects unsupported sizes") {
    std::string icns;
    std::string error;
    CHECK_FALSE(pngToIcns(makePng(24, 24), icns, error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("icon/builds a terminal desktop entry") {
    DesktopEntryFields fields;
    fields.exec = "/opt/My Launcher/ClaudeX";
    fields.icon = "claudex";
    fields.comment = "Portable launcher";

    const std::string text = desktopEntryText(fields);
    CHECK(text.find("Type=Application\n") != std::string::npos);
    CHECK(text.find("Terminal=true\n") != std::string::npos);
    CHECK(text.find("Exec=\"/opt/My Launcher/ClaudeX\"\n") !=
          std::string::npos);
    CHECK(text.find("Icon=claudex\n") != std::string::npos);
    CHECK(text.find("Comment=Portable launcher\n") != std::string::npos);
}

TEST_CASE("icon/reads CFBundleIconFile from a plist") {
    const std::string plist =
        "<plist><dict><key>CFBundleIconFile</key>"
        "<string>  ClaudeX.icns </string></dict></plist>";
    CHECK_EQ(plistIconName(plist, "Fallback"), "ClaudeX.icns");
    CHECK_EQ(plistIconName("<plist/>", "Fallback"), "Fallback");
}

TEST_CASE("icon/recognizes a macOS bundle layout") {
    fs::path resources;
    CHECK(macBundleResourcesDir(
        "/Applications/ClaudeX.app/Contents/MacOS/ClaudeX", resources));
    CHECK(pathsEqual(resources,
                     "/Applications/ClaudeX.app/Contents/Resources"));

    CHECK_FALSE(macBundleResourcesDir("/usr/local/bin/ClaudeX", resources));
    CHECK_FALSE(macBundleResourcesDir(
        "/Applications/ClaudeX.app/Contents/Frameworks/ClaudeX", resources));
}

TEST_CASE("icon/chooses the CLI icon first") {
    CHECK_EQ(chooseIconValue("cli.png", "env.png", "config.png"), "cli.png");
    CHECK_EQ(chooseIconValue("", "env.png", "config.png"), "env.png");
    CHECK_EQ(chooseIconValue("  ", "env.png", "config.png"), "env.png");
    CHECK_EQ(chooseIconValue("", "", "config.png"), "config.png");
    CHECK_EQ(chooseIconValue("", " ", ""), "");
}
