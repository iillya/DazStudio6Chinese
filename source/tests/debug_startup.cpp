#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <map>
#include <iostream>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    std::cout.setf(std::ios::unitbuf);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS);
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring command = L"\"" + std::wstring(argv[1]) + L"\"";
    if (!CreateProcessW(argv[1], command.data(), nullptr, nullptr, FALSE,
        DEBUG_PROCESS, nullptr, nullptr, &si, &pi)) return 3;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    DebugSetProcessKillOnExit(FALSE);
    std::map<DWORD, HANDLE> processes;
    struct Module { DWORD64 base; DWORD size; std::wstring path; };
    std::map<DWORD, std::map<DWORD64, Module>> modules;
    auto loadModule = [&](DWORD pid, HANDLE file, void* base) {
        wchar_t path[32768]{};
        if (file) GetFinalPathNameByHandleW(file, path, 32768, 0);
        BYTE header[4096]{};
        SIZE_T read = 0;
        if (ReadProcessMemory(processes[pid], base, header, sizeof(header), &read)) {
            auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(header);
            if (dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 && dos->e_lfanew < 3500) {
                auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(header + dos->e_lfanew);
                const auto address = reinterpret_cast<DWORD64>(base);
                modules[pid][address] = {address, nt->OptionalHeader.SizeOfImage, path};
                SymLoadModuleExW(processes[pid], file, path, nullptr, address,
                                 nt->OptionalHeader.SizeOfImage, nullptr, 0);
            }
        }
    };
    const ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < 35000) {
        DEBUG_EVENT e{};
        if (!WaitForDebugEvent(&e, 1000)) continue;
        DWORD status = DBG_CONTINUE;
        if (e.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
            auto& info = e.u.CreateProcessInfo;
            processes[e.dwProcessId] = info.hProcess;
            if (!SymInitialize(info.hProcess, "", FALSE)) std::cout << "SymInitError " << GetLastError() << '\n';
            loadModule(e.dwProcessId, info.hFile, info.lpBaseOfImage);
            if (info.hFile) CloseHandle(info.hFile);
            CloseHandle(info.hThread);
        } else if (e.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT) {
            auto& info = e.u.LoadDll;
            loadModule(e.dwProcessId, info.hFile, info.lpBaseOfDll);
            if (info.hFile) CloseHandle(info.hFile);
        } else if (e.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
            const auto& exception = e.u.Exception;
            const DWORD code = exception.ExceptionRecord.ExceptionCode;
            if (code != EXCEPTION_BREAKPOINT) status = DBG_EXCEPTION_NOT_HANDLED;
            if (code == EXCEPTION_ACCESS_VIOLATION) {
                std::cout << "AV pid=" << e.dwProcessId << " first=" << exception.dwFirstChance << '\n';
                HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, e.dwThreadId);
                CONTEXT context{}; context.ContextFlags = CONTEXT_FULL;
                if (thread && GetThreadContext(thread, &context)) {
                    DWORD64 stack[120]{};
                    SIZE_T read = 0;
                    ReadProcessMemory(processes[e.dwProcessId], reinterpret_cast<void*>(context.Rsp), stack, sizeof(stack), &read);
                    for (DWORD64 address : stack) {
                        auto it = modules[e.dwProcessId].upper_bound(address);
                        if (it == modules[e.dwProcessId].begin()) continue;
                        --it;
                        if (address - it->first < it->second.size)
                            std::wcout << L"stack " << it->second.path << L" + " << std::hex << (address - it->first) << std::dec << '\n';
                    }
                    STACKFRAME64 frame{};
                    frame.AddrPC = {context.Rip, 0, AddrModeFlat};
                    frame.AddrStack = {context.Rsp, 0, AddrModeFlat};
                    frame.AddrFrame = {context.Rbp, 0, AddrModeFlat};
                    for (int i = 0; i < 24; ++i) {
                        char memory[sizeof(SYMBOL_INFO) + 1024]{};
                        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(memory);
                        symbol->SizeOfStruct = sizeof(SYMBOL_INFO); symbol->MaxNameLen = 1024;
                        DWORD64 offset = 0;
                        SymFromAddr(processes[e.dwProcessId], frame.AddrPC.Offset, &offset, symbol);
                        IMAGEHLP_MODULE64 module{}; module.SizeOfStruct = sizeof(module);
                        SymGetModuleInfo64(processes[e.dwProcessId], frame.AddrPC.Offset, &module);
                        std::cout << module.ModuleName << '!' << symbol->Name << "+0x" << std::hex << offset <<
                            " rva=0x" << (frame.AddrPC.Offset - module.BaseOfImage) << std::dec << '\n';
                        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, processes[e.dwProcessId], thread,
                            &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
                    }
                }
                if (thread) CloseHandle(thread);
            }
        } else if (e.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
            std::cout << "exit pid=" << e.dwProcessId << " code=" << std::hex << e.u.ExitProcess.dwExitCode << std::dec << '\n';
            auto it = processes.find(e.dwProcessId);
            if (it != processes.end()) {
                SymCleanup(it->second); CloseHandle(it->second); processes.erase(it);
            }
        }
        ContinueDebugEvent(e.dwProcessId, e.dwThreadId, status);
        if (processes.empty()) break;
    }
    for (auto& entry : processes) {
        DebugActiveProcessStop(entry.first);
        SymCleanup(entry.second); CloseHandle(entry.second);
    }
    return 0;
}
