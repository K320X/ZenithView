#pragma once
#include "image_loader.h"
#include "installer.h"

// Only an active player accepts external opens, and only for its own media type.
// The sender needs neither a playback engine nor access to the user's settings.
namespace MediaOpen {
enum class Kind { None, Audio, Video };
inline constexpr wchar_t AudioProperty[] = ZENITH_APP_ID L".MusicWindow.v1";
inline constexpr wchar_t VideoProperty[] = ZENITH_APP_ID L".VideoWindow.v1";
inline constexpr ULONG_PTR AudioRequest = 0x5A564D31; // ZVM1
inline constexpr ULONG_PTR VideoRequest = 0x5A565631; // ZVV1
inline constexpr UINT Play = WM_APP + 107;
inline constexpr size_t MaxChars = 32768;

inline Kind FileKind(const std::wstring& file) {
    const auto ext = std::filesystem::path(file).extension().wstring();
    if (IsVideoExtension(ext)) return Kind::Video;
    if (IsAudioExtension(ext)) return Kind::Audio;
    return Kind::None;
}

inline ULONG_PTR Request(Kind kind) {
    return kind==Kind::Video ? VideoRequest : AudioRequest;
}

inline const wchar_t* Property(Kind kind) {
    return kind==Kind::Video ? VideoProperty : AudioProperty;
}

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

// A pinned window may stay above the one the user actually used last.
inline void TouchVideo(HWND window) {
    SetPropW(window, VideoProperty, reinterpret_cast<HANDLE>(GetTickCount64()+1));
}

inline void Advertise(HWND window, Kind kind) {
    if (kind!=Kind::Audio) RemovePropW(window, AudioProperty);
    if (kind!=Kind::Video) RemovePropW(window, VideoProperty);
    if (kind==Kind::Audio) SetPropW(window, AudioProperty, (HANDLE)1);
    if (kind==Kind::Video) TouchVideo(window);
}

// Only a single, bounded, absolute filename. Never interpret command
// lines, switches, playlists or URLs sent in a window message.
inline bool Read(HWND from, const COPYDATASTRUCT* data, Kind kind, std::wstring& path) {
    if (kind==Kind::None || !data || data->dwData != Request(kind) || !data->lpData || data->cbData < 2*sizeof(wchar_t) ||
        data->cbData > MaxChars*sizeof(wchar_t) || data->cbData % sizeof(wchar_t)) return false;
    DWORD pid = 0;
    if (!SameProgram(from, pid)) return false;
    const auto text = static_cast<const wchar_t*>(data->lpData);
    const auto n = data->cbData/sizeof(wchar_t);
    if (text[n-1] || std::wmemchr(text, L'\0', n-1)) return false;
    std::wstring name(text, n-1);
    if (!std::filesystem::path(name).is_absolute() || name.starts_with(L"\\\\.\\") ||
        name.find_first_of(L"\"\r\n") != std::wstring::npos || FileKind(name)!=kind) return false;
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

    bool Forward(const std::wstring& file, HWND owner = nullptr, bool separateVideo = false) {
        const Kind kind = FileKind(file);
        // A drop or Ctrl+O already has an explicit destination for video.
        // Shift affects only a video launched from outside the viewer.
        if (kind==Kind::None || (kind==Kind::Video && (owner || separateVideo)) ||
            (kind==Kind::Audio && owner && GetPropW(owner, AudioProperty))) return false;
        std::error_code ec;
        auto path = std::filesystem::absolute(file, ec).wstring();
        if (ec || path.empty() || path.size() >= MaxChars || !zenith_setup::FileExists(path)) return false;

        HANDLE gate = CreateMutexW(nullptr, FALSE, kind==Kind::Video ?
            L"Local\\" ZENITH_APP_ID L".VideoStart" : L"Local\\" ZENITH_APP_ID L".MusicStart");
        if (gate) {
            const DWORD wait = WaitForSingleObject(gate, 4000);
            if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) gate_ = gate;
            else CloseHandle(gate);
        }
        const auto property = Property(kind);
        HWND target = nullptr, candidate = nullptr;
        DWORD pid = 0;
        ULONG_PTR latest = 0;
        while ((candidate = FindWindowExW(nullptr, candidate, ZENITH_WINDOW, nullptr))) {
            const auto time = reinterpret_cast<ULONG_PTR>(GetPropW(candidate, property));
            DWORD process = 0;
            if (candidate==owner || time<=latest || !SameProgram(candidate, process)) continue;
            target = candidate;
            pid = process;
            latest = time;
            if (kind==Kind::Audio) break;
        }
        if (!target) return false;
        // Command-line launches have no viewer window of their own.
        HWND sender = owner ? owner : CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0,
                                                      HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!sender) return false;
        COPYDATASTRUCT data{Request(kind), (DWORD)((path.size()+1)*sizeof(wchar_t)), path.data()};
        DWORD_PTR accepted = 0;
        AllowSetForegroundWindow(pid);
        auto sent = SendMessageTimeoutW(target, WM_COPYDATA, (WPARAM)sender, (LPARAM)&data,
            SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT, 2000, &accepted);
        if (!owner) DestroyWindow(sender);
        return sent && accepted;
    }
};
}
