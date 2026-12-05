#include "exe_icon_patch_windows.hpp"

#include "icon_container.hpp"
#include "text_util.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <vector>

namespace claudex {
namespace {

// RT_ICON/RT_GROUP_ICON expand through MAKEINTRESOURCEA when UNICODE is not
// defined. Use explicit wide pseudo-pointers so the W APIs always match.
LPCWSTR const kIconResourceType = MAKEINTRESOURCEW(3);
LPCWSTR const kGroupIconResourceType = MAKEINTRESOURCEW(14);

struct IcoEntry {
    std::uint8_t width = 0;
    std::uint8_t height = 0;
    std::uint8_t colorCount = 0;
    std::uint8_t reserved = 0;
    std::uint16_t planes = 0;
    std::uint16_t bitCount = 0;
    std::uint32_t bytesInRes = 0;
    std::uint32_t imageOffset = 0;
};

std::uint16_t readLe16(const std::vector<std::uint8_t>& bytes,
                       std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[offset]) |
           (static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

std::uint32_t readLe32(const std::vector<std::uint8_t>& bytes,
                       std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

void appendLe16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
}

void appendLe32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
}

bool readAllBytes(const fs::path& path, std::vector<std::uint8_t>& bytes,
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

bool parseIco(const std::vector<std::uint8_t>& ico,
              std::vector<IcoEntry>& entries, std::string& error) {
    if (ico.size() < 6 || readLe16(ico, 0) != 0 ||
        readLe16(ico, 2) != 1) {
        error = "the icon is not a valid .ico file";
        return false;
    }
    const std::uint16_t count = readLe16(ico, 4);
    if (count == 0 || count > 256 ||
        ico.size() < 6 + static_cast<std::size_t>(count) * 16) {
        error = "the .ico file has no usable images";
        return false;
    }

    entries.clear();
    entries.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        const std::size_t offset = 6 + static_cast<std::size_t>(i) * 16;
        IcoEntry entry;
        entry.width = ico[offset];
        entry.height = ico[offset + 1];
        entry.colorCount = ico[offset + 2];
        entry.reserved = ico[offset + 3];
        entry.planes = readLe16(ico, offset + 4);
        entry.bitCount = readLe16(ico, offset + 6);
        entry.bytesInRes = readLe32(ico, offset + 8);
        entry.imageOffset = readLe32(ico, offset + 12);
        if (entry.bytesInRes == 0 ||
            entry.imageOffset > ico.size() ||
            entry.bytesInRes > ico.size() - entry.imageOffset) {
            error = "the .ico file has an invalid image offset";
            return false;
        }
        entries.push_back(entry);
    }
    return true;
}

struct ResourceName {
    bool numeric = false;
    WORD id = 0;
    std::wstring text;

    LPCWSTR parameter() const {
        return numeric ? MAKEINTRESOURCEW(id) : text.c_str();
    }
};

struct ResourceRef {
    LPCWSTR type = nullptr;
    ResourceName name;
    WORD language = 0;
};

struct LanguageContext {
    ResourceName name;
    LPCWSTR type = nullptr;
    std::vector<ResourceRef>* refs = nullptr;
};

BOOL CALLBACK enumLanguageCallback(HMODULE, LPCWSTR, LPCWSTR, WORD language,
                                   LONG_PTR parameter) {
    auto* context = reinterpret_cast<LanguageContext*>(parameter);
    ResourceRef ref;
    ref.type = context->type;
    ref.name = context->name;
    ref.language = language;
    context->refs->push_back(std::move(ref));
    return TRUE;
}

BOOL CALLBACK enumNameCallback(HMODULE module, LPCWSTR type, LPWSTR name,
                               LONG_PTR parameter) {
    auto* context = reinterpret_cast<LanguageContext*>(parameter);
    ResourceName resourceName;
    if (IS_INTRESOURCE(name)) {
        resourceName.numeric = true;
        resourceName.id = static_cast<WORD>(
            reinterpret_cast<ULONG_PTR>(name));
    } else {
        resourceName.text = name;
    }

    LanguageContext languageContext;
    languageContext.name = resourceName;
    languageContext.type = type;
    languageContext.refs = context->refs;
    EnumResourceLanguagesW(module, type, name, enumLanguageCallback,
                           reinterpret_cast<LONG_PTR>(&languageContext));
    return TRUE;
}

bool collectIconResources(const fs::path& executable,
                          std::vector<ResourceRef>& refs,
                          std::string& error) {
    HMODULE module = LoadLibraryExW(
        executable.wstring().c_str(), nullptr,
        LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (module == nullptr) {
        error = "could not inspect " + pathToUtf8(executable) + ": " +
                winErrorMessage(GetLastError());
        return false;
    }

    LanguageContext context;
    context.refs = &refs;
    const bool groups = EnumResourceNamesW(
        module, kGroupIconResourceType, enumNameCallback,
        reinterpret_cast<LONG_PTR>(&context));
    const bool icons = EnumResourceNamesW(
        module, kIconResourceType, enumNameCallback,
        reinterpret_cast<LONG_PTR>(&context));
    const DWORD lastError = GetLastError();
    FreeLibrary(module);

    if (!groups && !icons && lastError != ERROR_RESOURCE_TYPE_NOT_FOUND) {
        error = "could not enumerate the existing icon resources: " +
                winErrorMessage(lastError);
        return false;
    }
    return true;
}

std::vector<std::uint8_t> buildIconGroup(
    const std::vector<IcoEntry>& entries) {
    std::vector<std::uint8_t> group;
    group.reserve(6 + entries.size() * 14);
    appendLe16(group, 0);  // reserved
    appendLe16(group, 1);  // type: icon
    appendLe16(group, static_cast<std::uint16_t>(entries.size()));
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const IcoEntry& entry = entries[i];
        group.push_back(entry.width);
        group.push_back(entry.height);
        group.push_back(entry.colorCount);
        group.push_back(entry.reserved);
        appendLe16(group, entry.planes);
        appendLe16(group, entry.bitCount);
        appendLe32(group, entry.bytesInRes);
        appendLe16(group, static_cast<std::uint16_t>(i + 1));
    }
    return group;
}

}  // namespace

bool patchExecutableIcon(const fs::path& sourceExe, const fs::path& iconFile,
                         const fs::path& outputExe, std::string& error) {
    error.clear();

    std::error_code ec;
    if (pathsEqual(sourceExe, outputExe)) {
        error = "the output path must differ from the running executable";
        return false;
    }
    if (fs::exists(outputExe, ec) && !ec) {
        error = pathToUtf8(outputExe) + " already exists";
        return false;
    }

    std::vector<std::uint8_t> iconBytes;
    if (!readAllBytes(iconFile, iconBytes, error)) {
        return false;
    }
    if (iconBytes.empty()) {
        error = pathToUtf8(iconFile) + " is empty";
        return false;
    }

    std::vector<std::uint8_t> ico = iconBytes;
    const IconFormat format = detectIconFormat(std::string_view(
        reinterpret_cast<const char*>(iconBytes.data()), iconBytes.size()));
    if (format == IconFormat::Png) {
        std::string converted;
        if (!pngToIco(std::string_view(
                          reinterpret_cast<const char*>(iconBytes.data()),
                          iconBytes.size()),
                      converted, error)) {
            return false;
        }
        ico.assign(converted.begin(), converted.end());
    } else if (format != IconFormat::Ico) {
        error = "--brand on Windows needs a .ico or .png icon";
        return false;
    }

    std::vector<IcoEntry> entries;
    if (!parseIco(ico, entries, error)) {
        return false;
    }

    if (!outputExe.parent_path().empty()) {
        fs::create_directories(outputExe.parent_path(), ec);
        if (ec) {
            error = "could not create " + pathToUtf8(outputExe.parent_path()) +
                    ": " + ec.message();
            return false;
        }
    }
    fs::copy_file(sourceExe, outputExe, fs::copy_options::overwrite_existing,
                  ec);
    if (ec) {
        error = "could not copy the executable: " + ec.message();
        return false;
    }

    std::vector<ResourceRef> oldResources;
    if (!collectIconResources(outputExe, oldResources, error)) {
        fs::remove(outputExe, ec);
        return false;
    }

    HANDLE update = BeginUpdateResourceW(outputExe.wstring().c_str(), FALSE);
    if (update == nullptr) {
        error = "could not open " + pathToUtf8(outputExe) +
                " for resource updates: " + winErrorMessage(GetLastError());
        fs::remove(outputExe, ec);
        return false;
    }

    bool ok = true;
    for (const ResourceRef& resource : oldResources) {
        if (UpdateResourceW(update, resource.type,
                            resource.name.parameter(), resource.language,
                            nullptr, 0) == FALSE) {
            error = "could not remove an old icon resource: " +
                    winErrorMessage(GetLastError());
            ok = false;
            break;
        }
    }

    if (ok) {
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const IcoEntry& entry = entries[i];
            if (UpdateResourceW(
                    update, kIconResourceType,
                    MAKEINTRESOURCEW(static_cast<WORD>(i + 1)),
                    MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                    ico.data() + entry.imageOffset, entry.bytesInRes) ==
                FALSE) {
                error = "could not write a new icon resource: " +
                        winErrorMessage(GetLastError());
                ok = false;
                break;
            }
        }
    }

    if (ok) {
        const std::vector<std::uint8_t> group = buildIconGroup(entries);
        if (UpdateResourceW(
                update, kGroupIconResourceType,
                MAKEINTRESOURCEW(1),
                MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), group.data(),
                static_cast<DWORD>(group.size())) == FALSE) {
            error = "could not write the icon group: " +
                    winErrorMessage(GetLastError());
            ok = false;
        }
    }

    if (EndUpdateResourceW(update, ok ? FALSE : TRUE) == FALSE && ok) {
        error = "could not finish writing the icon resources: " +
                winErrorMessage(GetLastError());
        ok = false;
    }

    if (!ok) {
        fs::remove(outputExe, ec);
    }
    return ok;
}

}  // namespace claudex
