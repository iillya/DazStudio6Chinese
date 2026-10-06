#include "../launcher.cpp"
#include <iostream>
int wmain(int argc, wchar_t** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (argc != 3) return 2;
    const auto localLoadLibrary = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    if (ResolveLoadLibrary(GetCurrentProcessId()) !=
        reinterpret_cast<LPTHREAD_START_ROUTINE>(localLoadLibrary) ||
        ResolveLoadLibrary(MAXDWORD) != nullptr) return 4;
    std::wcout << L"remote loader address validation=PASS\n";
    using namespace DazStudio6QtCompatibility;
    constexpr const char* documentedDaz6Versions[] = {
        "6.9.0", "6.9.1", "6.9.2", "6.10.0", "6.10.1", "6.10.3"};
    for (const char* version : documentedDaz6Versions)
        if (!supportedRuntime(version, 6)) return 3;
    if (!supportedVersion(6, 8, 3, 6) || !supportedVersion(6, 9, 0, 6) ||
        !supportedVersion(6, 10, 3, 6) || supportedVersion(6, 8, 2, 6) ||
        supportedVersion(6, 11, 0, 6)) return 3;
    if (!supportedRuntime("6.8.3", 6) || !supportedRuntime("6.10.2", 6) ||
        supportedRuntime("5.15.2", 6) || supportedRuntime("6.5.3", 6) ||
        supportedRuntime("6.8.0", 6) || supportedRuntime("6.8.2", 6) ||
        supportedRuntime("6.11.0", 6) ||
        supportedRuntime("6.10.bad", 6) || supportedRuntime("6.10.3.extra", 6) ||
        supportedRuntime("6", 6) || supportedRuntime(nullptr, 6)) return 3;
    const bool family = completeFamily(argv[2], 6);
    auto error = missingQtImport(argv[1], argv[2]);
    std::wcout << L"family=" << family << L" imports=" << (error.empty() ? L"PASS" : error) << '\n';
    return family && error.empty() ? 0 : 1;
}
