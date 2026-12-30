#pragma once
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <wrl/client.h>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

// Portable folders in "This PC" need not have drive letters or Win32 paths.
// Pass a Shell ID across apartments, never a COM pointer or a file copied
// into the current directory. Tokens only identify items in the open view.
namespace DevicePhotos {
using Microsoft::WRL::ComPtr;
using Id=std::shared_ptr<ITEMIDLIST>;

inline Id Identify(IShellItem* item) {
    PIDLIST_ABSOLUTE raw=nullptr;
    if (FAILED(SHGetIDListFromObject(item,&raw))) return {};
    return Id(raw,CoTaskMemFree);
}

inline ComPtr<IShellItem> Item(const Id& id) {
    ComPtr<IShellItem> result;
    if (id) SHCreateItemFromIDList(id.get(),IID_PPV_ARGS(&result));
    return result;
}

inline constexpr wchar_t Prefix[]=L"zenith-device:\\";
inline bool IsDevice(const std::wstring& key) { return key.starts_with(Prefix); }
inline std::wstring Display(const std::wstring& key) {
    if (!IsDevice(key)) return key;
    auto at=key.find(L'\\',std::size(Prefix)-1);
    return at==key.npos ? L"" : key.substr(at+1);
}

// The viewer has one gallery per process. Workers keep a reference to the ID
// only while reading it. Never hold the lock during a call to a device.
inline std::mutex guard;
inline std::unordered_map<std::wstring,Id> files;
inline std::wstring Register(std::wstring label,Id id) {
    static uint64_t serial=0;
    std::lock_guard lock(guard);
    auto key=Prefix+std::to_wstring(++serial)+L"\\"+label;
    files.emplace(key,std::move(id));
    return key;
}
inline Id Lookup(const std::wstring& key) {
    std::lock_guard lock(guard);
    const auto it=files.find(key);
    return it==files.end() ? Id{} : it->second;
}
inline void Clear() {
    std::lock_guard lock(guard);
    files.clear();
}

inline bool Read(const std::wstring& key,ComPtr<IStream>& stream) {
    auto item=Item(Lookup(key));
    ComPtr<IStream> src;
    if (!item || FAILED(item->BindToHandler(nullptr,BHID_Stream,IID_PPV_ARGS(&src))) || !src)
        return false;
    // Some phone streams do not implement random access. WIC needs to seek
    // for EXIF, orientation, etc. Buffer just the requested photo in RAM.
    if (FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&stream))) return false;
    BYTE block[65536];
    uint64_t total=0;
    for (;;) {
        ULONG n=0,wrote=0;
        const auto hr=src->Read(block,sizeof(block),&n);
        if (FAILED(hr) || n>sizeof(block)) return false;
        if (!n) break;
        total+=n;
        if (total>512ull*1024*1024 || FAILED(stream->Write(block,n,&wrote)) || wrote!=n) return false;
        if (hr==S_FALSE) break;
    }
    return total && SUCCEEDED(stream->Seek({},STREAM_SEEK_SET,nullptr));
}
} // namespace DevicePhotos
