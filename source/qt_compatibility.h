#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace DazStudio6QtCompatibility {

inline constexpr unsigned kMinimumQt6Minor = 8;
inline constexpr unsigned kMinimumQt6Patch = 3;
// Public DAZ Studio 6 releases documented through September 2026 use Qt
// 6.9.x or 6.10.x. Keep 6.8.x for early builds and the oldest ABI test
// runtime; require a new review before injecting into a future Qt minor.
inline constexpr unsigned kMaximumQt6Minor = 10;

inline bool supportedVersion(unsigned major, unsigned minor, unsigned patch,
                             unsigned requiredMajor) noexcept {
    if (major != requiredMajor) return false;
    if (requiredMajor != 6) return true;
    return (minor > kMinimumQt6Minor ||
            (minor == kMinimumQt6Minor && patch >= kMinimumQt6Patch)) &&
           minor <= kMaximumQt6Minor;
}

// DLL probing should return a diagnostic, not a Windows system error dialog.
// Change only this thread's loader policy and restore it on every return path.
class ScopedLoaderErrorMode {
public:
    ScopedLoaderErrorMode() noexcept {
        changed_ = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &previous_);
    }
    ~ScopedLoaderErrorMode() { if (changed_) SetThreadErrorMode(previous_, nullptr); }
    ScopedLoaderErrorMode(const ScopedLoaderErrorMode&) = delete;
    ScopedLoaderErrorMode& operator=(const ScopedLoaderErrorMode&) = delete;
private:
    DWORD previous_ = 0;
    BOOL changed_ = FALSE;
};

inline bool isAmd64Image(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER fileSize{};
    IMAGE_DOS_HEADER dos{};
    DWORD read = 0;
    bool valid = GetFileSizeEx(file, &fileSize) &&
                 fileSize.QuadPart >= static_cast<LONGLONG>(sizeof(IMAGE_NT_HEADERS64)) &&
                 ReadFile(file, &dos, sizeof(dos), &read, nullptr) &&
                 read == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE &&
                 dos.e_lfanew >= static_cast<LONG>(sizeof(dos)) &&
                 dos.e_lfanew <= fileSize.QuadPart - static_cast<LONGLONG>(sizeof(IMAGE_NT_HEADERS64));
    LARGE_INTEGER offset{};
    offset.QuadPart = valid ? dos.e_lfanew : 0;
    valid = valid && SetFilePointerEx(file, offset, nullptr, FILE_BEGIN);
    IMAGE_NT_HEADERS64 nt{};
    if (valid) {
        valid = ReadFile(file, &nt, sizeof(nt), &read, nullptr) &&
                read == sizeof(nt) && nt.Signature == IMAGE_NT_SIGNATURE &&
                nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                nt.FileHeader.SizeOfOptionalHeader >= sizeof(nt.OptionalHeader) &&
                nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
                nt.OptionalHeader.SizeOfImage >=
                    static_cast<DWORD>(dos.e_lfanew) + sizeof(nt);
    }
    CloseHandle(file);
    return valid;
}

inline std::uint64_t fileVersion(const std::wstring& path, unsigned requiredMajor) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size || size > 1024 * 1024) return 0;
    std::vector<BYTE> bytes(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, bytes.data())) return 0;
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(bytes.data(), L"\\", reinterpret_cast<void**>(&info),
                        &length) ||
        length < sizeof(*info) || info->dwSignature != 0xfeef04bd) {
        return 0;
    }
    const DWORD major = HIWORD(info->dwFileVersionMS);
    const DWORD minor = LOWORD(info->dwFileVersionMS);
    const DWORD patch = HIWORD(info->dwFileVersionLS);
    const DWORD build = LOWORD(info->dwFileVersionLS);
    return major == requiredMajor
        ? (std::uint64_t(major) << 48) | (std::uint64_t(minor) << 32) |
              (std::uint64_t(patch) << 16) | build
        : 0;
}

inline bool completeFamily(const std::wstring& root, unsigned major) {
    constexpr std::array<const wchar_t*, 6> modules = {
        L"Core.dll", L"Gui.dll", L"Widgets.dll",
        L"Qml.dll", L"Quick.dll", L"QuickWidgets.dll"};
    const std::wstring prefix = root + L"\\Qt" + std::to_wstring(major);
    const std::uint64_t version = fileVersion(prefix + L"Core.dll", major);
    if (!version || !supportedVersion(static_cast<unsigned>(version >> 48),
                                      static_cast<unsigned>((version >> 32) & 0xffff),
                                      static_cast<unsigned>((version >> 16) & 0xffff),
                                      major)) return false;
    for (const wchar_t* module : modules) {
        const std::wstring path = prefix + module;
        if (!isAmd64Image(path) || fileVersion(path, major) != version) return false;
    }
    return true;
}

inline bool supportedRuntime(const char* version, unsigned requiredMajor) noexcept {
    if (!version) return false;
    const char* position = version;
    const char* end = version + std::strlen(version);
    std::array<unsigned, 3> numbers{};
    for (size_t i = 0; i < numbers.size(); ++i) {
        const auto parsed = std::from_chars(position, end, numbers[i]);
        if (parsed.ec != std::errc()) return false;
        position = parsed.ptr;
        if (i + 1 < numbers.size()) {
            if (position == end || *position != '.') return false;
            ++position;
        } else if (position != end) return false;
    }
    return supportedVersion(numbers[0], numbers[1], numbers[2], requiredMajor);
}

// Inspect imports without running the plugin or Qt initializers. Only the
// project's trusted plugin image is inspected here; host exports are queried.
inline std::wstring missingQtImport(const std::wstring& plugin,
                                    const std::wstring& root) {
    ScopedLoaderErrorMode errorMode;
    if (!isAmd64Image(plugin)) return L"汉化 DLL 不是有效的 x64 文件";
    HMODULE image = LoadLibraryExW(plugin.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!image) return L"无法读取汉化 DLL";
    auto* base = reinterpret_cast<BYTE*>(image);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const auto directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    const DWORD rva = directory.VirtualAddress;
    const size_t imageSize = nt->OptionalHeader.SizeOfImage;
    auto inRange = [imageSize](ULONGLONG offset, size_t length) {
        return offset < imageSize && length <= imageSize - static_cast<size_t>(offset);
    };
    auto imageString = [&](ULONGLONG offset) -> const char* {
        if (!inRange(offset, 1)) return nullptr;
        const char* value = reinterpret_cast<const char*>(base + offset);
        return memchr(value, '\0', imageSize - static_cast<size_t>(offset)) ? value : nullptr;
    };
    std::wstring error;
    if (!rva || directory.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR) ||
        !inRange(rva, directory.Size)) error = L"汉化 DLL 导入表无效";
    size_t descriptorOffset = rva;
    for (; error.empty(); descriptorOffset += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        if (descriptorOffset - rva > directory.Size - sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
            error = L"汉化 DLL 导入表缺少结束标记"; break;
        }
        auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + descriptorOffset);
        if (!desc->Name) break;
        const char* name = imageString(desc->Name);
        if (!name) { error = L"汉化 DLL 模块名称无效"; break; }
        if (strncmp(name, "Qt6", 3) != 0) continue;
        if (strcmp(name, "Qt6Core.dll") && strcmp(name, "Qt6Gui.dll") &&
            strcmp(name, "Qt6Widgets.dll") && strcmp(name, "Qt6Qml.dll") &&
            strcmp(name, "Qt6Quick.dll") && strcmp(name, "Qt6QuickWidgets.dll")) {
            error = L"汉化 DLL 请求了未支持的 Qt 模块"; break;
        }
        const std::string narrow(name);
        const std::wstring module(narrow.begin(), narrow.end());
        HMODULE qt = LoadLibraryExW((root + L"\\" + module).c_str(), nullptr,
                                    DONT_RESOLVE_DLL_REFERENCES);
        if (!qt) { error = L"无法读取 " + module; break; }
        if (!desc->OriginalFirstThunk) error = L"汉化 DLL 缺少原始导入表";
        size_t thunkOffset = desc->OriginalFirstThunk;
        for (; error.empty(); thunkOffset += sizeof(IMAGE_THUNK_DATA)) {
            if (!inRange(thunkOffset, sizeof(IMAGE_THUNK_DATA))) {
                error = L"汉化 DLL 接口表越界"; break;
            }
            auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + thunkOffset);
            if (!thunk->u1.AddressOfData) break;
            const bool ordinal = IMAGE_SNAP_BY_ORDINAL(thunk->u1.Ordinal) != 0;
            const char* symbol = ordinal
                ? MAKEINTRESOURCEA(IMAGE_ORDINAL(thunk->u1.Ordinal))
                : (inRange(thunk->u1.AddressOfData, sizeof(WORD) + 1)
                    ? imageString(thunk->u1.AddressOfData + sizeof(WORD)) : nullptr);
            if (!symbol) { error = L"汉化 DLL 接口名称无效"; break; }
            if (!GetProcAddress(qt, symbol)) {
                error = module + L" 缺少接口：";
                if (ordinal) error += std::to_wstring(IMAGE_ORDINAL(thunk->u1.Ordinal));
                else { const std::string s(symbol); error.append(s.begin(), s.end()); }
            }
        }
        FreeLibrary(qt);
    }
    FreeLibrary(image);
    return error;
}

} // namespace DazStudio6QtCompatibility
