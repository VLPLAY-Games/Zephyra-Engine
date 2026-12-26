#pragma once
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>
#include <windows.h>
static std::string windows_argument(const std::string &arg) {
    std::string out = "\"";
    int slashes = 0;
    for (char c : arg) {
        if (c == '\\') {
            slashes++;
            continue;
        }
        if (c == '\"') {
            out.append(slashes * 2 + 1, '\\');
            out += c;
        } else {
            out.append(slashes, '\\');
            out += c;
        }
        slashes = 0;
    }
    out.append(slashes * 2, '\\');
    return out + "\"";
}

static bool windows_command(const std::vector<std::string> &args, void (*log)(const char *, void *),
                            void *user, const std::atomic<bool> *cancelled = nullptr) {
    SECURITY_ATTRIBUTES security = {sizeof(security), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &security, 0))
        return false;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = write;
    si.hStdInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (si.hStdInput == INVALID_HANDLE_VALUE) {
        CloseHandle(read);
        CloseHandle(write);
        return false;
    }
    PROCESS_INFORMATION pi = {};
    std::string command;
    for (const auto &a : args) {
        if (!command.empty())
            command += " ";
        command += windows_argument(a);
    }
    std::wstring wide = std::filesystem::u8path(command).wstring();
    bool ok =
        CreateProcessW(nullptr, wide.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(si.hStdInput);
    CloseHandle(write);
    if (!ok) {
        CloseHandle(read);
        return false;
    }
    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof info);
        AssignProcessToJobObject(job, pi.hProcess);
    }
    std::string line;
    char buf[1024];
    for (;;) {
        DWORD available = 0, n = 0;
        PeekNamedPipe(read, nullptr, 0, nullptr, &available, nullptr);
        if (available && ReadFile(read, buf, std::min<DWORD>(available, sizeof buf), &n, nullptr)) {
            for (DWORD i = 0; i < n; i++) {
                if (buf[i] == '\n') {
                    log(line.c_str(), user);
                    line.clear();
                } else if (buf[i] != '\r')
                    line += buf[i];
            }
        } else if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0)
            break;
        if (cancelled && cancelled->load()) {
            if (job)
                TerminateJobObject(job, 1);
            else
                TerminateProcess(pi.hProcess, 1);
        }
    }
    DWORD status = 1;
    GetExitCodeProcess(pi.hProcess, &status);
    if (!line.empty())
        log(line.c_str(), user);
    CloseHandle(read);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job)
        CloseHandle(job);
    return status == 0 && (!cancelled || !cancelled->load());
}
