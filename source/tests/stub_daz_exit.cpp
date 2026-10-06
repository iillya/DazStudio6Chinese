// Isolated launcher test host: never loads Qt or touches a real DAZ install.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdlib>

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t marker[32768]{};
    const DWORD length = GetEnvironmentVariableW(L"DAZ_TEST_MARKER", marker, 32768);
    if (!length || length >= 32768) return 98;
    HANDLE file = CreateFileW(marker, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 97;
    const char contents[] = "started";
    DWORD written = 0;
    const BOOL wrote = WriteFile(file, contents, sizeof(contents) - 1, &written,
                                 nullptr);
    CloseHandle(file);
    if (!wrote || written != sizeof(contents) - 1) return 96;
    wchar_t sleepMs[16]{};
    if (GetEnvironmentVariableW(L"DAZ_TEST_SLEEP_MS", sleepMs, 16)) {
        const DWORD duration = wcstoul(sleepMs, nullptr, 10);
        if (duration > 0 && duration <= 10000) Sleep(duration);
    }
    wchar_t exitCode[8]{};
    return GetEnvironmentVariableW(L"DAZ_TEST_EXIT", exitCode, 8) &&
                   exitCode[0] == L'0'
        ? 0 : 17;
}
