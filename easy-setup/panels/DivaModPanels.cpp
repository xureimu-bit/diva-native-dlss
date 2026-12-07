#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <string>

namespace {
std::atomic<bool> initialized{false};
HMODULE launcherModule = nullptr;

void Log(const std::wstring& folder, const char* message, DWORD value = 0)
{
    const auto path = folder + L"DivaModPanels.log";
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    char line[160];
    const int count = std::snprintf(line, sizeof(line), "[game %lu] %s %lu\r\n", GetCurrentProcessId(), message, value);
    if (count > 0 && static_cast<size_t>(count) < sizeof(line)) {
        DWORD written;
        WriteFile(file, line, static_cast<DWORD>(count), &written, nullptr);
    }
    CloseHandle(file);
}

std::wstring SettingsExecutable()
{
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(launcherModule, path, static_cast<DWORD>(_countof(path)));
    if (!length || length >= _countof(path)) return {};
    std::wstring file(path, length);
    const auto separator = file.find_last_of(L"\\/");
    if (separator == std::wstring::npos) return {};
    file.resize(separator + 1);
    file += L"Diva Mod Settings.exe";
    return file;
}

HANDLE StartSettings(const std::wstring& executable, DWORD gameId, DWORD& settingsId, bool startHidden)
{
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + executable + L"\" --game-pid " + std::to_wstring(gameId);
    if (startHidden) command += L" --hidden";
    const auto folder = executable.substr(0, executable.find_last_of(L"\\/"));
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, folder.c_str(), &startup, &process)) {
        OutputDebugStringW(L"Diva Mod Panels could not start Diva Mod Settings.exe.\n");
        return nullptr;
    }
    CloseHandle(process.hThread);
    settingsId = process.dwProcessId;
    return process.hProcess;
}

DWORD WINAPI Listen(void*)
{
    try {
        const auto executable = SettingsExecutable();
        if (executable.empty()) return 0;
        const auto folder = executable.substr(0, executable.find_last_of(L"\\/") + 1);
        if (GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES) {
            Log(folder, "settings executable missing; Win32 error", GetLastError());
            return 0;
        }
        const DWORD gameId = GetCurrentProcessId();
        const auto eventName = L"Local\\Diva.ModPanels." + std::to_wstring(gameId);
        HANDLE toggle = CreateEventW(nullptr, FALSE, FALSE, eventName.c_str());
        if (!toggle) {
            Log(folder, "session event creation failed; Win32 error", GetLastError());
            return 0;
        }
        Log(folder, "launcher ready; Ctrl+F8");
        HANDLE settings = nullptr;
        DWORD settingsId = 0;
        bool wasDown = false;
        bool prewarmed = false;
        const ULONGLONG prewarmAt = GetTickCount64() + 2500;
        for (;;) {
            if (!prewarmed && !settings && GetTickCount64() >= prewarmAt) {
                prewarmed = true;
                settings = StartSettings(executable, gameId, settingsId, true);
                if (settings) Log(folder, "settings prewarmed", settingsId);
                else Log(folder, "settings prewarm failed");
            }
            const bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F8) & 0x8000);
            if (settings && WaitForSingleObject(settings, 0) == WAIT_OBJECT_0) {
                CloseHandle(settings);
                settings = nullptr;
                settingsId = 0;
                ResetEvent(toggle);
            }
            if (down && !wasDown) {
                DWORD foreground = 0;
                GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
                if (foreground == gameId || (settingsId && foreground == settingsId)) {
                    if (settings) SetEvent(toggle);
                    else {
                        prewarmed = true;
                        settings = StartSettings(executable, gameId, settingsId, false);
                        if (settings) Log(folder, "settings process started", settingsId);
                        else Log(folder, "settings process failed to start");
                    }
                }
            }
            wasDown = down;
            Sleep(25);
        }
    } catch (...) {
        OutputDebugStringW(L"Diva Mod Panels launcher stopped.\n");
    }
    return 0;
}
}

extern "C" __declspec(dllexport) void Init()
{
    if (initialized.exchange(true)) return;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&Init), &launcherModule))
        return;
    if (HANDLE thread = CreateThread(nullptr, 0, Listen, nullptr, 0, nullptr))
        CloseHandle(thread);
}
