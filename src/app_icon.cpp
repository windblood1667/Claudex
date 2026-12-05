#include "app_icon.hpp"

#include "icon_container.hpp"
#include "text_util.hpp"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shlguid.h>
#include <shlobj.h>

#include "exe_icon_patch_windows.hpp"
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#endif

namespace claudex {
namespace {

bool readBinaryFile(const fs::path& path, std::string& bytes,
                    std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "could not open " + pathToUtf8(path);
        return false;
    }
    bytes.assign(std::istreambuf_iterator<char>(input),
                 std::istreambuf_iterator<char>());
    if (input.bad()) {
        error = "could not read " + pathToUtf8(path);
        return false;
    }
    return true;
}

bool writeBinaryFile(const fs::path& path, std::string_view bytes,
                     std::string& error) {
    std::error_code ec;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) {
            error = "could not create " + pathToUtf8(path.parent_path()) +
                    ": " + ec.message();
            return false;
        }
    }

    fs::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream output(temporary,
                             std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "could not write " + pathToUtf8(temporary);
            return false;
        }
        output.write(bytes.data(),
                     static_cast<std::streamsize>(bytes.size()));
        output.flush();
        if (!output) {
            output.close();
            fs::remove(temporary, ec);
            error = "could not finish writing " + pathToUtf8(temporary);
            return false;
        }
    }

#ifdef _WIN32
    if (MoveFileExW(temporary.wstring().c_str(), path.wstring().c_str(),
                    MOVEFILE_REPLACE_EXISTING) == 0) {
        const std::string detail = winErrorMessage(GetLastError());
        fs::remove(temporary, ec);
        error = "could not replace " + pathToUtf8(path) + ": " + detail;
        return false;
    }
#else
    fs::rename(temporary, path, ec);
    if (ec) {
        fs::remove(temporary, ec);
        error = "could not replace " + pathToUtf8(path) + ": " + ec.message();
        return false;
    }
#endif
    return true;
}

#if !defined(_WIN32) && !defined(__APPLE__)
bool writeBinaryFileIfChanged(const fs::path& path, std::string_view bytes,
                              std::string& error) {
    std::string existing;
    std::ifstream input(path, std::ios::binary);
    if (input) {
        existing.assign(std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>());
    }
    if (!input.bad() && std::string_view(existing) == bytes) {
        return true;
    }
    return writeBinaryFile(path, bytes, error);
}
#endif

#if defined(__APPLE__)
bool readFileText(const fs::path& path, std::string& text) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>());
    return !input.bad();
}

bool iconBytesForMac(std::string_view icon, std::string& out,
                     std::string& error) {
    const IconFormat format = detectIconFormat(icon);
    if (format == IconFormat::Png) {
        return pngToIcns(icon, out, error);
    }
    if (format == IconFormat::Icns) {
        out.assign(icon.data(), icon.size());
        return true;
    }
    error = "macOS needs a .icns or .png icon";
    return false;
}

std::string xmlEscape(std::string value) {
    replaceAll(value, "&", "&amp;");
    replaceAll(value, "<", "&lt;");
    replaceAll(value, ">", "&gt;");
    replaceAll(value, "\"", "&quot;");
    return value;
}

std::string bundleIdentifier(const std::string& bundleName) {
    std::string suffix;
    for (char character : bundleName) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0) {
            suffix.push_back(static_cast<char>(
                std::tolower(static_cast<unsigned char>(character))));
        }
    }
    std::string identifier = "io.github.windblood1667.claudex";
    if (!suffix.empty()) {
        identifier += "." + suffix;
    }
    return identifier;
}

std::string makeInfoPlist(const std::string& executableName,
                          const std::string& iconName,
                          const std::string& bundleName) {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
           "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
           "<plist version=\"1.0\">\n"
           "<dict>\n"
           "<key>CFBundleExecutable</key><string>" +
           xmlEscape(executableName) +
           "</string>\n"
           "<key>CFBundleIconFile</key><string>" +
           xmlEscape(iconName) +
           "</string>\n"
           "<key>CFBundleIdentifier</key><string>" +
           xmlEscape(bundleIdentifier(bundleName)) +
           "</string>\n"
           "<key>CFBundleName</key><string>" +
           xmlEscape(bundleName) +
           "</string>\n"
           "<key>CFBundlePackageType</key><string>APPL</string>\n"
           "<key>CFBundleShortVersionString</key><string>1.0.0</string>\n"
           "<key>LSMinimumSystemVersion</key><string>10.15</string>\n"
           "<key>LSUIElement</key><true/>\n"
           "<key>NSHighResolutionCapable</key><true/>\n"
           "</dict>\n"
           "</plist>\n";
}

std::string icnsFileName(std::string name) {
    if (name.size() < 5 || name.substr(name.size() - 5) != ".icns") {
        name += ".icns";
    }
    return name;
}

bool isMachOExecutable(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    unsigned char header[4] = {};
    input.read(reinterpret_cast<char*>(header), 4);
    if (!input) {
        return false;
    }
    const std::uint32_t magic =
        (static_cast<std::uint32_t>(header[0]) << 24) |
        (static_cast<std::uint32_t>(header[1]) << 16) |
        (static_cast<std::uint32_t>(header[2]) << 8) |
        static_cast<std::uint32_t>(header[3]);
    return magic == 0xFEEDFACF || magic == 0xFEEDFACE ||
           magic == 0xCFFAEDFE || magic == 0xCEFAEDFE ||
           magic == 0xCAFEBABE || magic == 0xBEBAFECA;
}

std::string macWrapperScript(const std::string& binaryName) {
    return "#!/bin/sh\n"
           "here=$(cd \"$(dirname \"$0\")\" && pwd)\n"
           "exec open -a Terminal \"$here/" +
           binaryName + "\"\n";
}
#endif  // __APPLE__

#if !defined(_WIN32)
void addExecutablePermission(const fs::path& path) {
    std::error_code ec;
    fs::permissions(path,
                    fs::perms::owner_exec | fs::perms::group_exec |
                        fs::perms::others_exec,
                    fs::perm_options::add, ec);
}
#endif

#if !defined(_WIN32) && !defined(__APPLE__)
fs::path xdgDataHome() {
    if (auto value = getEnvUtf8("XDG_DATA_HOME");
        value && !value->empty()) {
        return pathFromUtf8(*value);
    }
    return pathFromUtf8(homeDirectory()) / ".local" / "share";
}

std::optional<fs::path> findInPath(const std::string& name) {
    const auto pathValue = getEnvUtf8("PATH");
    if (!pathValue) {
        return std::nullopt;
    }
    std::istringstream stream(*pathValue);
    std::string directory;
    while (std::getline(stream, directory, ':')) {
        if (directory.empty()) {
            continue;
        }
        const fs::path candidate = pathFromUtf8(directory) / name;
        std::error_code ec;
        if (!fs::is_regular_file(candidate, ec) || ec) {
            continue;
        }
        const fs::perms permissions = fs::status(candidate, ec).permissions();
        if (!ec && (permissions & fs::perms::owner_exec) !=
                       fs::perms::none) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::string linuxAppImageArch() {
    const std::string arch = archName();
    if (arch == "arm64") {
        return "aarch64";
    }
    if (arch == "x86") {
        return "i686";
    }
    return arch;
}
#endif

}  // namespace

#ifdef _WIN32
namespace {

HICON g_appIcon = nullptr;

bool prepareWindowsIcon(const fs::path& iconPath, const fs::path& icoOutput,
                        bool copyNative, fs::path& usableIcon,
                        std::string& error) {
    std::string bytes;
    if (!readBinaryFile(iconPath, bytes, error)) {
        return false;
    }
    const IconFormat format = detectIconFormat(bytes);
    if (format == IconFormat::Ico) {
        if (copyNative) {
            if (!writeBinaryFile(icoOutput, bytes, error)) {
                return false;
            }
            usableIcon = icoOutput;
        } else {
            usableIcon = iconPath;
        }
        return true;
    }
    if (format == IconFormat::Png) {
        std::string converted;
        if (!pngToIco(bytes, converted, error)) {
            return false;
        }
        if (!writeBinaryFile(icoOutput, converted, error)) {
            return false;
        }
        usableIcon = icoOutput;
        return true;
    }
    error = "Windows needs a .ico or .png icon";
    return false;
}

}  // namespace

IconApplyResult applyStartupIcon(const fs::path&, const fs::path& iconPath) {
    IconApplyResult result;
    if (iconPath.empty()) {
        result.ok = true;
        return result;
    }

    const fs::path temporary =
        fs::temp_directory_path() /
        ("claudex-icon-" + std::to_string(GetCurrentProcessId()) + ".ico");
    fs::path usableIcon;
    std::string error;
    if (!prepareWindowsIcon(iconPath, temporary, false, usableIcon, error)) {
        result.warning = true;
        result.message = error;
        return result;
    }

    HICON icon = static_cast<HICON>(LoadImageW(
        nullptr, usableIcon.wstring().c_str(), IMAGE_ICON, 0, 0,
        LR_LOADFROMFILE | LR_DEFAULTSIZE));
    if (usableIcon == temporary) {
        std::error_code ec;
        fs::remove(temporary, ec);
    }
    if (icon == nullptr) {
        result.warning = true;
        result.message = "Windows could not load " + pathToUtf8(iconPath);
        return result;
    }

    HWND window = GetConsoleWindow();
    if (window == nullptr) {
        DestroyIcon(icon);
        result.warning = true;
        result.message = "there is no console window to update";
        return result;
    }

    if (g_appIcon != nullptr) {
        DestroyIcon(g_appIcon);
    }
    g_appIcon = icon;
    SendMessageW(window, WM_SETICON, ICON_BIG,
                 reinterpret_cast<LPARAM>(g_appIcon));
    SendMessageW(window, WM_SETICON, ICON_SMALL,
                 reinterpret_cast<LPARAM>(g_appIcon));

    result.ok = true;
    result.message = "console window icon updated";
    if (auto session = getEnvUtf8("WT_SESSION");
        session && !session->empty()) {
        result.message += " (Windows Terminal may keep its own tab icon)";
    }
    return result;
}

IconApplyResult installIcon(const fs::path& executablePath,
                            const fs::path& iconPath) {
    IconApplyResult result;

    fs::path iconForShortcut = executablePath;
    std::string error;
    if (!iconPath.empty()) {
        const fs::path icoBesideExe =
            executablePath.parent_path() / "claudex-icon.ico";
        if (!prepareWindowsIcon(iconPath, icoBesideExe, true,
                                iconForShortcut, error)) {
            result.warning = true;
            result.message = error;
            return result;
        }
    }

    const HRESULT initialized =
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninitialize = SUCCEEDED(initialized);

    IShellLinkW* link = nullptr;
    HRESULT status = CoCreateInstance(
        CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
        reinterpret_cast<void**>(&link));
    if (FAILED(status) || link == nullptr) {
        if (shouldUninitialize) {
            CoUninitialize();
        }
        result.warning = true;
        result.message = "could not create the Windows shortcut";
        return result;
    }

    link->SetPath(executablePath.wstring().c_str());
    link->SetWorkingDirectory(
        executablePath.parent_path().wstring().c_str());
    link->SetDescription(L"ClaudeX portable launcher");
    link->SetIconLocation(iconForShortcut.wstring().c_str(), 0);

    fs::path shortcut = executablePath;
    shortcut.replace_extension(".lnk");
    IPersistFile* persist = nullptr;
    status = link->QueryInterface(IID_IPersistFile,
                                  reinterpret_cast<void**>(&persist));
    if (SUCCEEDED(status) && persist != nullptr) {
        status = persist->Save(shortcut.wstring().c_str(), TRUE);
        persist->Release();
    }
    link->Release();
    if (shouldUninitialize) {
        CoUninitialize();
    }

    if (FAILED(status)) {
        result.warning = true;
        result.message = "could not save " + pathToUtf8(shortcut);
        return result;
    }

    result.ok = true;
    result.message = "shortcut written to " + pathToUtf8(shortcut);
    return result;
}

IconApplyResult brandApplication(const fs::path& executablePath,
                                 const fs::path& iconPath,
                                 const fs::path& outputPath) {
    IconApplyResult result;
    std::string error;
    if (iconPath.empty()) {
        result.message = "--brand needs an icon (.ico or .png)";
        return result;
    }
    fs::path output = outputPath;
    if (output.extension().empty()) {
        output += ".exe";
    }
    if (!patchExecutableIcon(executablePath, iconPath, output, error)) {
        result.message = error;
        return result;
    }
    result.ok = true;
    result.message = "branded executable written to " +
                     pathToUtf8(output);
    return result;
}

#elif defined(__APPLE__)

IconApplyResult applyStartupIcon(const fs::path& executablePath,
                                 const fs::path& iconPath) {
    IconApplyResult result;
    if (iconPath.empty()) {
        result.ok = true;
        return result;
    }

    fs::path resources;
    if (!macBundleResourcesDir(executablePath, resources)) {
        result.ok = false;
        result.supported = false;
        result.message =
            "the bare binary has no Finder icon; run from ClaudeX.app or "
            "use --brand";
        return result;
    }

    std::string plist;
    std::string name = "ClaudeX";
    if (readFileText(resources.parent_path() / "Info.plist", plist)) {
        name = plistIconName(plist, "ClaudeX");
    }
    const std::string fileName = icnsFileName(name);

    std::string iconBytes;
    std::string error;
    if (!readBinaryFile(iconPath, iconBytes, error)) {
        result.warning = true;
        result.message = error;
        return result;
    }
    std::string icns;
    if (!iconBytesForMac(iconBytes, icns, error)) {
        result.warning = true;
        result.message = error;
        return result;
    }

    const fs::path target = resources / fileName;
    std::string existing;
    std::ifstream input(target, std::ios::binary);
    if (input) {
        existing.assign(std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>());
    }
    if (existing == icns) {
        result.ok = true;
        result.message = "bundle icon is already up to date";
        return result;
    }
    if (!writeBinaryFile(target, icns, error)) {
        result.warning = true;
        result.message = error;
        return result;
    }
    result.ok = true;
    result.message = "bundle icon updated at " + pathToUtf8(target);
    return result;
}

IconApplyResult installIcon(const fs::path& executablePath,
                            const fs::path& iconPath) {
    fs::path resources;
    if (!macBundleResourcesDir(executablePath, resources)) {
        IconApplyResult result;
        result.supported = false;
        result.message =
            "the bare binary has no bundle icon; use --brand to create a "
            ".app";
        return result;
    }
    if (iconPath.empty()) {
        IconApplyResult result;
        result.ok = true;
        result.message = "the bundle already carries its icon";
        return result;
    }
    return applyStartupIcon(executablePath, iconPath);
}

IconApplyResult brandApplication(const fs::path& executablePath,
                                 const fs::path& iconPath,
                                 const fs::path& outputPath) {
    IconApplyResult result;
    if (iconPath.empty()) {
        result.message = "--brand needs an .icns or .png icon";
        return result;
    }

    fs::path output = outputPath;
    if (output.extension() != ".app") {
        output += ".app";
    }
    std::error_code ec;
    if (fs::exists(output, ec) && !ec) {
        result.message = pathToUtf8(output) + " already exists";
        return result;
    }

    std::string iconBytes;
    std::string error;
    if (!readBinaryFile(iconPath, iconBytes, error)) {
        result.message = error;
        return result;
    }
    std::string icns;
    if (!iconBytesForMac(iconBytes, icns, error)) {
        result.message = error;
        return result;
    }

    fs::path resources;
    const bool inBundle = macBundleResourcesDir(executablePath, resources);
    std::string iconName = "ClaudeX";
    if (inBundle) {
        std::string plist;
        if (readFileText(resources.parent_path() / "Info.plist", plist)) {
            iconName = plistIconName(plist, "ClaudeX");
        }
        const fs::path sourceBundle =
            resources.parent_path().parent_path();
        if (!output.parent_path().empty()) {
            fs::create_directories(output.parent_path(), ec);
            if (ec) {
                result.message = "could not create " +
                                 pathToUtf8(output.parent_path()) + ": " +
                                 ec.message();
                return result;
            }
        }
        fs::copy(sourceBundle, output, fs::copy_options::recursive, ec);
        if (ec) {
            result.message = "could not copy the bundle: " + ec.message();
            return result;
        }

        // Older bundles put the TUI binary directly in Contents/MacOS, which
        // makes Finder bounce the Dock icon without opening a terminal.
        // Convert that layout to the wrapper + <name>-bin form.
        const fs::path macOs = output / "Contents" / "MacOS";
        const fs::path executable = macOs / executablePath.filename();
        if (isMachOExecutable(executable)) {
            const fs::path realBinary =
                macOs / (executablePath.filename().string() + "-bin");
            fs::remove(realBinary, ec);
            ec.clear();
            fs::rename(executable, realBinary, ec);
            if (ec) {
                result.message = "could not prepare the terminal wrapper: " +
                                 ec.message();
                return result;
            }
            if (!writeBinaryFile(executable,
                                 macWrapperScript(realBinary.filename()
                                                      .string()),
                                 error)) {
                result.message = error;
                return result;
            }
            addExecutablePermission(executable);
            addExecutablePermission(realBinary);
        } else {
            addExecutablePermission(executable);
        }
    } else {
        const fs::path macOs = output / "Contents" / "MacOS";
        const fs::path outputResources =
            output / "Contents" / "Resources";
        fs::create_directories(macOs, ec);
        if (ec) {
            result.message = "could not create " + pathToUtf8(macOs) +
                             ": " + ec.message();
            return result;
        }
        fs::create_directories(outputResources, ec);
        if (ec) {
            result.message = "could not create " + pathToUtf8(outputResources) +
                             ": " + ec.message();
            return result;
        }

        const fs::path destination = macOs / "ClaudeX-bin";
        fs::copy_file(executablePath, destination,
                      fs::copy_options::overwrite_existing, ec);
        if (ec) {
            result.message = "could not copy the executable: " + ec.message();
            return result;
        }
        addExecutablePermission(destination);

        const fs::path wrapper = macOs / "ClaudeX";
        if (!writeBinaryFile(wrapper, macWrapperScript("ClaudeX-bin"),
                             error)) {
            result.message = error;
            return result;
        }
        addExecutablePermission(wrapper);

        const std::string bundleName =
            output.stem().empty() ? std::string("ClaudeX")
                                  : output.stem().string();
        const std::string plist =
            makeInfoPlist("ClaudeX", iconName, bundleName);
        if (!writeBinaryFile(output / "Contents" / "Info.plist", plist,
                             error)) {
            result.message = error;
            return result;
        }
    }

    const std::string fileName = icnsFileName(iconName);
    const fs::path iconTarget = output / "Contents" / "Resources" / fileName;
    if (!writeBinaryFile(iconTarget, icns, error)) {
        result.message = error;
        return result;
    }

    result.ok = true;
    result.message = "branded app bundle written to " + pathToUtf8(output);
    return result;
}

#else  // Linux and other Unix systems

IconApplyResult applyStartupIcon(const fs::path& executablePath,
                                 const fs::path& iconPath) {
    IconApplyResult result;
    if (iconPath.empty()) {
        result.ok = true;
        return result;
    }

    const fs::path desktopFile =
        xdgDataHome() / "applications" / "claudex.desktop";
    std::error_code ec;
    if (!fs::exists(desktopFile, ec) || ec) {
        result.ok = false;
        result.supported = false;
        result.message =
            "no desktop entry yet; run --install-icon to create one";
        return result;
    }

    std::string error;
    std::string bytes;
    if (!readBinaryFile(iconPath, bytes, error)) {
        result.warning = true;
        result.message = error;
        return result;
    }
    const IconFormat format = detectIconFormat(bytes);
    if (format != IconFormat::Png && format != IconFormat::Svg) {
        result.warning = true;
        result.message = "Linux desktop icons need a .png or .svg file";
        return result;
    }

    DesktopEntryFields fields;
    fields.name = "ClaudeX";
    fields.exec = pathToUtf8(executablePath);
    fields.icon = pathToUtf8(iconPath);
    fields.comment = "Portable launcher";
    if (!writeBinaryFileIfChanged(desktopFile, desktopEntryText(fields),
                                  error)) {
        result.warning = true;
        result.message = error;
        return result;
    }
    result.ok = true;
    result.message = "desktop entry refreshed at " + pathToUtf8(desktopFile);
    return result;
}

IconApplyResult installIcon(const fs::path& executablePath,
                            const fs::path& iconPath) {
    IconApplyResult result;
    fs::path source = iconPath;
    if (source.empty()) {
        source = executablePath.parent_path() / "claudex-icon.png";
    }

    std::string bytes;
    std::string error;
    if (!readBinaryFile(source, bytes, error)) {
        result.message = error;
        return result;
    }
    const IconFormat format = detectIconFormat(bytes);
    if (format != IconFormat::Png && format != IconFormat::Svg) {
        result.message = "Linux desktop icons need a .png or .svg file";
        return result;
    }

    const fs::path dataHome = xdgDataHome();
    const std::string extension =
        format == IconFormat::Svg ? ".svg" : ".png";
    const char* sizeDirectory =
        format == IconFormat::Svg ? "scalable" : "256x256";
    const fs::path iconDirectory =
        dataHome / "icons" / "hicolor" / sizeDirectory / "apps";
    const fs::path installedIcon =
        iconDirectory / ("claudex" + extension);
    if (!writeBinaryFileIfChanged(installedIcon, bytes, error)) {
        result.message = error;
        return result;
    }

    DesktopEntryFields fields;
    fields.name = "ClaudeX";
    fields.exec = pathToUtf8(executablePath);
    fields.icon = "claudex";
    fields.comment = "Portable launcher";
    const fs::path desktopFile =
        dataHome / "applications" / "claudex.desktop";
    if (!writeBinaryFileIfChanged(desktopFile, desktopEntryText(fields),
                                  error)) {
        result.message = error;
        return result;
    }

    result.ok = true;
    result.message = "desktop entry installed at " +
                     pathToUtf8(desktopFile);
    return result;
}

IconApplyResult brandApplication(const fs::path& executablePath,
                                 const fs::path& iconPath,
                                 const fs::path& outputPath) {
    IconApplyResult result;
    if (iconPath.empty()) {
        result.message = "--brand needs a .png or .svg icon";
        return result;
    }

    std::string iconBytes;
    std::string error;
    if (!readBinaryFile(iconPath, iconBytes, error)) {
        result.message = error;
        return result;
    }
    const IconFormat format = detectIconFormat(iconBytes);
    if (format != IconFormat::Png && format != IconFormat::Svg) {
        result.message = "Linux AppDir needs a .png or .svg icon";
        return result;
    }
    const std::string extension =
        format == IconFormat::Svg ? ".svg" : ".png";
    const char* sizeDirectory =
        format == IconFormat::Svg ? "scalable" : "256x256";

    const fs::path appDir = outputPath;
    std::error_code ec;
    if (fs::exists(appDir, ec) && !ec) {
        result.message = pathToUtf8(appDir) + " already exists";
        return result;
    }
    const fs::path binDirectory = appDir / "usr" / "bin";
    const fs::path iconDirectory =
        appDir / "usr" / "share" / "icons" / "hicolor" / sizeDirectory /
        "apps";
    fs::create_directories(binDirectory, ec);
    if (ec) {
        result.message = "could not create " + pathToUtf8(binDirectory) +
                         ": " + ec.message();
        return result;
    }
    fs::create_directories(iconDirectory, ec);
    if (ec) {
        result.message = "could not create " + pathToUtf8(iconDirectory) +
                         ": " + ec.message();
        return result;
    }

    const fs::path executableName = executablePath.filename();
    const fs::path copiedExecutable = binDirectory / executableName;
    fs::copy_file(executablePath, copiedExecutable,
                  fs::copy_options::overwrite_existing, ec);
    if (ec) {
        result.message = "could not copy the executable: " + ec.message();
        return result;
    }
    addExecutablePermission(copiedExecutable);

    if (!writeBinaryFile(iconDirectory / ("ClaudeX" + extension), iconBytes,
                         error) ||
        !writeBinaryFile(appDir / ("ClaudeX" + extension), iconBytes,
                         error) ||
        !writeBinaryFile(appDir / ".DirIcon", iconBytes, error)) {
        result.message = error;
        return result;
    }

    const std::string appRun =
        "#!/bin/sh\n"
        "set -e\n"
        "here=$(dirname \"$0\")\n"
        "exec \"$here/usr/bin/" +
        executableName.string() + "\" \"$@\"\n";
    if (!writeBinaryFile(appDir / "AppRun", appRun, error)) {
        result.message = error;
        return result;
    }
    addExecutablePermission(appDir / "AppRun");

    DesktopEntryFields fields;
    fields.name = appDir.filename().empty()
                      ? std::string("ClaudeX")
                      : appDir.filename().string();
    fields.exec = "ClaudeX";
    fields.icon = "ClaudeX";
    fields.comment = "Portable launcher";
    if (!writeBinaryFile(appDir / "ClaudeX.desktop",
                         desktopEntryText(fields), error)) {
        result.message = error;
        return result;
    }

    const auto appImageTool = findInPath("appimagetool");
    if (!appImageTool) {
        result.ok = true;
        result.message =
            "AppDir written to " + pathToUtf8(appDir) +
            "; install appimagetool to build an AppImage";
        return result;
    }

    fs::path appImage = appDir;
    if (appImage.extension() == ".AppDir") {
        appImage.replace_extension();
    }
    appImage += ".AppImage";

    const std::string command =
        "env APPIMAGE_EXTRACT_AND_RUN=1 ARCH=" + linuxAppImageArch() + " " +
        quoteShellArgument(pathToUtf8(*appImageTool)) + " " +
        quoteShellArgument(pathToUtf8(appDir)) + " " +
        quoteShellArgument(pathToUtf8(appImage)) + " --no-appstream";
    const int status = std::system(command.c_str());
    if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        result.message =
            "AppDir written to " + pathToUtf8(appDir) +
            ", but appimagetool failed; run: " + command;
        return result;
    }

    result.ok = true;
    result.message = "AppImage written to " + pathToUtf8(appImage);
    return result;
}

#endif

}  // namespace claudex
