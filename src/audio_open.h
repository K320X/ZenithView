#pragma once
#include "image_loader.h"
#include "installer.h"

// A music window advertises itself only while it owns a track. A sender never
// starts a player or touches settings when its request has been accepted.
namespace MusicOpen {
inline constexpr wchar_t Property[] = ZENITH_APP_ID L".MusicWindow.v1";
inline constexpr ULONG_PTR Request = 0x5A564D31; // ZVM1
inline constexpr UINT Play = WM_APP + 107;
inline constexpr size_t MaxChars = 32768;

inline bool SameProgram(HWND window, DWORD& pid) {
    if (!GetWindowThreadProcessId(window, &pid) || !pid) return false;
    if (pid == GetCurrentProcessId()) return true;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    std::wstring path(MaxChars, L'\0');
    DWORD n = (DWORD)path.size();
    const bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &n) != FALSE;
    CloseHandle(process);
    if (!ok) return false;
    path.resize(n);
    return zenith_setup::SameFile(path, zenith_setup::SelfExe());
}

inline void Advertise(HWND window, bool playing) {
    if (playing) SetPropW(window, Property, (HANDLE)1);
    else RemovePropW(window, Property);
}

// Only a single, bounded, absolute audio filename. Never interpret command
// lines, switches, playlists or URLs sent in a window message.
inline bool Read(HWND from, const COPYDATASTRUCT* data, std::wstring& path) {
    if (!data || data->dwData != Request || !data->lpData || data->cbData < 2*sizeof(wchar_t) ||
        data->cbData > MaxChars*sizeof(wchar_t) || data->cbData % sizeof(wchar_t)) return false;
    DWORD pid = 0;
    if (!SameProgram(from, pid)) return false;
    const auto text = static_cast<const wchar_t*>(data->lpData);
    const auto n = data->cbData/sizeof(wchar_t);
    if (text[n-1] || std::wmemchr(text, L'\0', n-1)) return false;
    std::wstring name(text, n-1);
    if (!std::filesystem::path(name).is_absolute() || name.starts_with(L"\\\\.\\") ||
        name.find_first_of(L"\"\r\n") != std::wstring::npos || !IsAudioFile(name)) return false;
    path = std::move(name);
    return true;
}

// Serialize cold starts only until the first window can receive requests.
// Windows releases an abandoned mutex if the first process exits unexpectedly.
class Launch {
    HANDLE gate_ = nullptr;
public:
    Launch() = default;
    Launch(const Launch&) = delete;
    Launch& operator=(const Launch&) = delete;
    ~Launch() {
        if (gate_) { ReleaseMutex(gate_); CloseHandle(gate_); }
    }

    bool Forward(const std::wstring& file, HWND owner = nullptr) {
        if (file.empty() || !IsAudioFile(file) || (owner && GetPropW(owner, Property))) return false;
        std::error_code ec;
        auto path = std::filesystem::absolute(file, ec).wstring();
        if (ec || path.empty() || path.size() >= MaxChars || !zenith_setup::FileExists(path)) return false;

        HANDLE gate = CreateMutexW(nullptr, FALSE, L"Local\\" ZENITH_APP_ID L".MusicStart");
        if (gate) {
            const DWORD wait = WaitForSingleObject(gate, 4000);
            if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) gate_ = gate;
            else CloseHandle(gate);
        }
        HWND target = nullptr;
        while ((target = FindWindowExW(nullptr, target, ZENITH_WINDOW, nullptr))) {
            if (target == owner || !GetPropW(target, Property)) continue;
            DWORD pid = 0;
            if (!SameProgram(target, pid)) continue;
            // Command-line launches have no viewer window of their own.
            HWND sender = owner ? owner : CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0,
                                                          HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!sender) return false;
            COPYDATASTRUCT data{Request, (DWORD)((path.size()+1)*sizeof(wchar_t)), path.data()};
            DWORD_PTR accepted = 0;
            AllowSetForegroundWindow(pid);
            auto sent = SendMessageTimeoutW(target, WM_COPYDATA, (WPARAM)sender, (LPARAM)&data,
                SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT, 2000, &accepted);
            if (!owner) DestroyWindow(sender);
            if (sent && accepted) return true;
        }
        return false;
    }
};
}
