#pragma once
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <string>

namespace Edit {
struct Handle {
    HANDLE h=INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE value):h(value) {}
    Handle(const Handle&)=delete;
    ~Handle() { if (h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
    explicit operator bool() const { return h!=INVALID_HANDLE_VALUE; }
};

struct Stamp {
    DWORD volume=0;
    ULONGLONG id=0, size=0, modified=0;
    static Stamp Read(HANDLE h) {
        BY_HANDLE_FILE_INFORMATION b{};
        if (!GetFileInformationByHandle(h,&b) || (b.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return {};
        auto join=[](DWORD hi,DWORD lo) { return ((ULONGLONG)hi<<32)|lo; };
        return {b.dwVolumeSerialNumber,join(b.nFileIndexHigh,b.nFileIndexLow),join(b.nFileSizeHigh,b.nFileSizeLow),
                join(b.ftLastWriteTime.dwHighDateTime,b.ftLastWriteTime.dwLowDateTime)};
    }
    static Stamp Read(const std::wstring& path) {
        Handle f(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                             nullptr,OPEN_EXISTING,0,nullptr));
        return f ? Read(f.h) : Stamp{};
    }
    bool operator==(const Stamp&) const = default;
    bool Matches(const std::wstring& path) const { return size && Read(path)==*this; }
};

inline bool Writable(const std::wstring& path) {
    const DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_DIRECTORY));
}
inline void Notify(const std::wstring& path) {
    SHChangeNotify(SHCNE_UPDATEITEM,SHCNF_PATHW|SHCNF_FLUSHNOWAIT,path.c_str(),nullptr);
}
inline std::wstring Sibling(const std::wstring& path, const wchar_t* suffix) {
    GUID id{};
    wchar_t text[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,text,40)) return {};
    return (std::filesystem::path(path).parent_path()/(std::wstring(L".zenith-")+text+suffix)).wstring();
}

// The encoder writes to a new sibling. Never truncate a name supplied by the
// user, and never fall back to copying over an open or missing destination.
struct Stage {
    std::wstring path;
    explicit Stage(const std::wstring& target) {
        auto temp=Sibling(target,L".tmp");
        if (temp.empty()) return;
        Handle f(CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        if (f) path=std::move(temp);
    }
    Stage(const Stage&)=delete;
    ~Stage() { if (!path.empty()) DeleteFileW(path.c_str()); }
};

struct PhotoUndo {
    std::wstring original, backup;
    Stamp saved, previous;
    DWORD originalAttributes=0;
    PhotoUndo()=default;
    PhotoUndo(const PhotoUndo&)=delete;
    ~PhotoUndo() { Clear(); }
    void Clear() {
        if (!backup.empty() && previous.Matches(backup) && GetFileAttributesW(original.c_str())!=INVALID_FILE_ATTRIBUTES)
            DeleteFileW(backup.c_str());
        backup.clear();
        original.clear();
    }
    bool Commit(const std::wstring& path,Stamp before,Stage& stage) {
        const auto old=Sibling(path,L".undo");
        if (old.empty() || !Writable(path) || !before.Matches(path)) return false;
        if (!ReplaceFileW(path.c_str(),stage.path.c_str(),old.c_str(),0,nullptr,nullptr)) {
            // ReplaceFile can move the original aside before reporting an error.
            if (before.Matches(old) && GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES)
                MoveFileW(old.c_str(),path.c_str());
            return false;
        }
        stage.path.clear();
        Clear();
        original=path;
        backup=old;
        originalAttributes=GetFileAttributesW(old.c_str());
        if (originalAttributes!=INVALID_FILE_ATTRIBUTES)
            SetFileAttributesW(old.c_str(),(originalAttributes&~FILE_ATTRIBUTE_NORMAL)|FILE_ATTRIBUTE_HIDDEN);
        previous=Stamp::Read(old);
        saved=Stamp::Read(path);
        Notify(path);
        return true;
    }
    bool Restore(const std::wstring& path) {
        if (original!=path || !saved.Matches(path) || !previous.Matches(backup) || !Writable(path)) return false;
        if (originalAttributes!=INVALID_FILE_ATTRIBUTES && !SetFileAttributesW(backup.c_str(),originalAttributes)) return false;
        if (!ReplaceFileW(path.c_str(),backup.c_str(),nullptr,0,nullptr,nullptr)) return false;
        backup.clear();
        original.clear();
        Notify(path);
        return true;
    }
};
}
