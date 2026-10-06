// ============================================================================
//  DAZ Studio Chinese Localizer - Launcher
// ============================================================================
//  This independent launcher starts DAZStudio.exe normally and loads the
//  display localizer without registering a DAZ SDK plug-in. It injects via
//  a remote LoadLibraryW thread after GUI initialization. Original files are
//  never modified. Any command line (including a scene path) is passed
//  through unchanged to DazStudio6.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <string>
#include <vector>

#include "qt_compatibility.h"

namespace {

std::wstring ParentDir(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

bool IsFile(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring ExePath() {
    std::vector<wchar_t> buf(1024);
    while (buf.size() <= 32768) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (!n) return L"";
        if (n < buf.size() - 1) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
    }
    return L"";
}

std::wstring FindDazStudio6Root(const std::wstring& start) {
    std::wstring dir = start;
    for (int depth = 0; depth < 12; ++depth) {
        if (IsFile(dir + L"\\DAZStudio.exe") &&
            DazStudio6QtCompatibility::isAmd64Image(
                dir + L"\\DAZStudio.exe")) return dir;
        std::wstring parent = ParentDir(dir);
        if (parent.empty() || parent == dir) break;
        dir = parent;
    }
    const std::wstring installed = L"C:\\Program Files\\DAZ 3D\\DAZStudio6";
    if (IsFile(installed + L"\\DAZStudio.exe") &&
        DazStudio6QtCompatibility::isAmd64Image(installed + L"\\DAZStudio.exe")) return installed;

    return L"";
}

LPTHREAD_START_ROUTINE ResolveLoadLibrary(DWORD pid) {
    HMODULE local = GetModuleHandleW(L"kernel32.dll");
    if (!local) return nullptr;
    FARPROC fn = GetProcAddress(local, "LoadLibraryW");
    if (!fn) return nullptr;
    // Kernel32 exports can forward into KernelBase. Resolve the owning module
    // before computing its offset in the target process.
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(fn), &owner)) return nullptr;
    wchar_t ownerPath[MAX_PATH]{};
    if (!GetModuleFileNameW(owner, ownerPath, MAX_PATH)) return nullptr;
    const std::wstring ownerName = std::wstring(ownerPath).substr(
        std::wstring(ownerPath).find_last_of(L"\\/") + 1);
    uintptr_t rva = (uintptr_t)fn - (uintptr_t)owner;
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 3; ++attempt) {
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snap != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W mod{}; mod.dwSize = sizeof(mod);
        if (Module32FirstW(snap, &mod)) {
            do {
                if (_wcsicmp(mod.szModule, ownerName.c_str()) == 0 && rva < mod.modBaseSize) {
                    CloseHandle(snap);
                    return (LPTHREAD_START_ROUTINE)((uintptr_t)mod.modBaseAddr + rva);
                }
            } while (Module32NextW(snap, &mod));
        }
        CloseHandle(snap);
    }
    // Never assume a local function has the same address in another process.
    // Failure leaves the interactive host running without the translation DLL.
    return nullptr;
}

bool HasLoadedModule(DWORD pid, const std::wstring& expectedPath) {
    // LoadLibraryW returns a 64-bit module handle, whereas a remote thread exit
    // code is only DWORD. Confirm the module path instead of trusting its low
    // bits (or a nonzero exception exit code).
    for (int attempt = 0; attempt < 3; ++attempt) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
        if (snapshot == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_BAD_LENGTH) continue;
            return false;
        }
        MODULEENTRY32W module{};
        module.dwSize = sizeof(module);
        bool found = false;
        if (Module32FirstW(snapshot, &module)) {
            do {
                if (_wcsicmp(module.szExePath, expectedPath.c_str()) == 0) {
                    found = true;
                    break;
                }
            } while (Module32NextW(snapshot, &module));
        }
        CloseHandle(snapshot);
        return found;
    }
    return false;
}

bool HasDazMainWindow(DWORD pid) {
    struct Search { DWORD pid; bool found; } search{pid, false};
    EnumWindows([](HWND window, LPARAM context) -> BOOL {
        auto* state = reinterpret_cast<Search*>(context);
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner != state->pid || !IsWindowVisible(window)) return TRUE;
        wchar_t title[256]{};
        GetWindowTextW(window, title, 256);
        if (wcsncmp(title, L"DAZ Studio", 10) == 0) {
            state->found = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

// DAZ keeps its process alive for several seconds after closing the main
// window while plug-ins and the content manager shut down. A new file launch
// in that interval can make DAZ's short-lived handoff process fail before the
// translation DLL is loaded. Wait for the old instance to exit (or finish
// starting and expose its main window) before creating another process.
bool WaitForExistingDazTransition(const std::wstring& exePath) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true;
    std::vector<std::pair<DWORD, HANDLE>> transitioning;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == GetCurrentProcessId() ||
                _wcsicmp(entry.szExeFile, L"DAZStudio.exe") != 0) continue;
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                                         FALSE, entry.th32ProcessID);
            if (!process) continue;
            std::vector<wchar_t> image(32768);
            DWORD length = static_cast<DWORD>(image.size());
            const bool sameImage = QueryFullProcessImageNameW(process, 0, image.data(), &length) &&
                                   _wcsicmp(std::wstring(image.data(), length).c_str(),
                                            exePath.c_str()) == 0;
            if (sameImage && WaitForSingleObject(process, 0) == WAIT_TIMEOUT &&
                !HasDazMainWindow(entry.th32ProcessID)) {
                transitioning.emplace_back(entry.th32ProcessID, process);
            } else {
                CloseHandle(process);
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    const ULONGLONG deadline = GetTickCount64() + 30000;
    bool ready = true;
    for (const auto& old : transitioning) {
        while (WaitForSingleObject(old.second, 0) == WAIT_TIMEOUT &&
               !HasDazMainWindow(old.first)) {
            if (GetTickCount64() >= deadline) { ready = false; break; }
            Sleep(100);
        }
        if (!ready) break;
    }
    for (const auto& old : transitioning) CloseHandle(old.second);
    return ready;
}

int StartOriginal(const std::wstring& root, const wchar_t* args,
                  const std::wstring& reason) {
    std::wstring command = L"\"" + root + L"\\DAZStudio.exe\"";
    if (args && *args) { command += L" "; command += args; }
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW((root + L"\\DAZStudio.exe").c_str(),
        command.data(), nullptr, nullptr, FALSE, 0, nullptr, root.c_str(), &startup, &process) != FALSE;
    if (started) { CloseHandle(process.hThread); CloseHandle(process.hProcess); }
    const std::wstring message = reason + (started
        ? L"\n已启动原版 DazStudio6，本次未加载汉化。"
        : L"\n原版 DazStudio6 启动也失败，请直接运行原程序检查。");
    MessageBoxW(nullptr, message.c_str(), L"DazStudio6 中文补丁", MB_OK | MB_ICONWARNING);
    return started ? 0 : 3;
}

} // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR cmdLine, int) {
    const std::wstring own = ExePath();
    const std::wstring dir = ParentDir(own);
    const std::wstring root = FindDazStudio6Root(dir);
    const std::wstring exePath = root + L"\\DAZStudio.exe";

    std::wstring dllPath = dir + L"\\DazStudio6ChineseHook.dll";
    if (root.empty() || !IsFile(exePath)) {
        MessageBoxW(nullptr,
                    L"找不到 DAZStudio.exe 或汉化 DLL。\n"
                    L"请重新运行安装程序，修复 ChineseLauncher 目录。",
                    L"DazStudio6 中文补丁", MB_OK | MB_ICONERROR);
        return 1;
    }
    if (!IsFile(dllPath)) return StartOriginal(root, cmdLine, L"找不到汉化 DLL。");
    if (!DazStudio6QtCompatibility::completeFamily(root, 6))
        return StartOriginal(root, cmdLine, L"汉化需要版本一致的 Qt 6.8.3–6.10.x x64 组件。");
    const auto missing = DazStudio6QtCompatibility::missingQtImport(dllPath, root);
    if (!missing.empty()) return StartOriginal(root, cmdLine, missing);

    if (!WaitForExistingDazTransition(exePath)) {
        MessageBoxW(nullptr,
            L"上一个 DAZ Studio 进程仍在启动或关闭。请等它完成后再打开工程。",
            L"DAZ Studio 中文补丁", MB_OK | MB_ICONWARNING);
        return 3;
    }

    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cl = L"\"" + exePath + L"\"";
    if (cmdLine && *cmdLine) { cl += L" "; cl += cmdLine; }
    std::vector<wchar_t> clBuf(cl.begin(), cl.end()); clBuf.push_back(L'\0');

    if (!CreateProcessW(exePath.c_str(), clBuf.data(), nullptr, nullptr, FALSE,
                        0, nullptr, root.c_str(), &si, &pi)) {
        MessageBoxW(nullptr, L"无法启动 DAZStudio.exe。",
                    L"DazStudio6 中文补丁", MB_OK | MB_ICONERROR);
        return 2;
    }

    // Loading Qt Quick from a remote thread before QApplication is constructed
    // can register that thread as Qt 6's main thread. QPixmap then fails during
    // Windows platform initialization. Let the host create its GUI first.
    bool guiReady = false;
    const ULONGLONG deadline = GetTickCount64() + 300000;
    while (GetTickCount64() < deadline) {
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
            DWORD exitCode = 0;
            const bool exitedNormally = GetExitCodeProcess(pi.hProcess, &exitCode) &&
                                        exitCode == 0;
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            if (!exitedNormally) {
                MessageBoxW(nullptr,
                    L"DAZ Studio 在汉化加载前异常退出。请检查原版软件的启动日志。",
                    L"DAZ Studio 中文补丁", MB_OK | MB_ICONWARNING);
                return 3;
            }
            return 0; // Closed normally or handed off to an existing instance.
        }
        // Input-idle can occur while the splash screen is still loading Qt.
        // Inject only after the real main window and QtCore are available.
        if (HasDazMainWindow(pi.dwProcessId) &&
            HasLoadedModule(pi.dwProcessId, root + L"\\Qt6Core.dll")) {
            guiReady = true;
            break;
        }
        Sleep(200);
    }
    if (!guiReady) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        MessageBoxW(nullptr, L"DAZ Studio 未在等待时间内完成界面初始化。本次保留原版运行，请稍后通过中文启动器重新打开。",
                    L"DAZ Studio 中文补丁", MB_OK | MB_ICONWARNING);
        return 3;
    }

    size_t bytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(pi.hProcess, nullptr, bytes,
                                  MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    SIZE_T written = 0;
    bool pathOk = remote &&
        WriteProcessMemory(pi.hProcess, remote, dllPath.c_str(), bytes, &written) &&
        written == bytes;

    auto loadLib = ResolveLoadLibrary(pi.dwProcessId);
    HANDLE thread = nullptr;
    if (pathOk && loadLib)
        thread = CreateRemoteThread(pi.hProcess, nullptr, 0, loadLib, remote, 0, nullptr);

    bool ok = false;
    bool remoteThreadCompleted = false;
    if (thread) {
        DWORD wait = WaitForSingleObject(thread, 30000);
        remoteThreadCompleted = wait == WAIT_OBJECT_0;
        const bool loaded = remoteThreadCompleted &&
                            HasLoadedModule(pi.dwProcessId, dllPath);
        CloseHandle(thread);
        ok = loaded;
    }

    // A timed-out loader may still read the path. Leave that small allocation
    // to process teardown. Never terminate a now-interactive DAZ session.
    if (remote && (!thread || remoteThreadCompleted))
        VirtualFreeEx(pi.hProcess, remote, 0, MEM_RELEASE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!ok) MessageBoxW(nullptr, L"汉化 DLL 未能完成加载，当前 DAZ Studio 会话已保留。请退出软件后修复补丁，再通过中文启动器打开。",
                         L"DAZ Studio 中文补丁", MB_OK | MB_ICONWARNING);
    return ok ? 0 : 3;
}
