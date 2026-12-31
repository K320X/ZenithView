#pragma once
#include "image_loader.h"
#include "device_photos.h"
#include <propkey.h>
#include <atomic>
#include <filesystem>
#include <iterator>
#include <system_error>
#include <thread>
#include <utility>

// A separate, opt-in list. The fast single-directory path in image_loader.h
// never descends into a child or waits for this job.
namespace PhotoFolders {
using Microsoft::WRL::ComPtr;

struct Entry {
    std::wstring name; // absolute path, or a portable device's display path
    DevicePhotos::Id id;
};

inline std::wstring Name(IShellItem* item,SIGDN kind) {
    PWSTR raw=nullptr;
    if (FAILED(item->GetDisplayName(kind,&raw)) || !raw) return {};
    std::wstring text(raw);
    CoTaskMemFree(raw);
    return text;
}

inline bool FromSelection(IShellItem* item,Entry& root) {
    SFGAOF flags=0;
    if (!item || FAILED(item->GetAttributes(SFGAO_FOLDER,&flags)) || !(flags&SFGAO_FOLDER)) return false;
    auto path=Name(item,SIGDN_FILESYSPATH);
    if (!path.empty()) {
        root={std::move(path),{}};
        return true;
    }
    root={Name(item,SIGDN_NORMALDISPLAY),DevicePhotos::Identify(item)};
    return root.id && !root.name.empty();
}

inline HRESULT CreatePicker(ComPtr<IFileOpenDialog>& picker) {
    HRESULT hr=CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker));
    if (FAILED(hr)) return hr;
    // Keep virtual folders selectable, including storage inside a connected phone.
    hr=picker->SetOptions(FOS_PICKFOLDERS|FOS_ALLNONSTORAGEITEMS|FOS_PATHMUSTEXIST|
                          FOS_NOCHANGEDIR|FOS_DONTADDTORECENT);
    if (FAILED(hr)) return hr;
    picker->SetTitle(L"Ver fotos de subcarpetas");
    picker->SetFileNameLabel(L"Carpeta o ruta");
    picker->SetOkButtonLabel(L"Ver fotos");
    ComPtr<IFileDialogCustomize> extra;
    if (SUCCEEDED(picker.As(&extra)))
        extra->AddText(1,L"Elige una carpeta o pega su ruta en la barra superior (Ctrl+L). Se incluirán todos los niveles.");
    return S_OK;
}

inline std::filesystem::path KnownPath(REFKNOWNFOLDERID id) {
    PWSTR raw=nullptr;
    SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&raw);
    std::filesystem::path path=raw ? raw : L"";
    CoTaskMemFree(raw);
    return path;
}

inline bool InInternetCache(const std::filesystem::path& dir) {
    const auto cache=KnownPath(FOLDERID_InternetCache);
    const auto n=cache.native().size();
    const auto& path=dir.native();
    return n && path.size()>=n && (path.size()==n || path[n]==L'\\') &&
           !_wcsnicmp(path.c_str(),cache.c_str(),n);
}

// SetFolder overrides the dialog's remembered location. A photo in a
// recursive gallery belongs to its own folder, even on a portable device.
inline HRESULT SetStartFolder(IFileDialog* picker,const std::wstring& current) {
    auto usePath=[&](const std::filesystem::path& path) {
        ComPtr<IShellItem> dir;
        return !path.empty() && SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&dir))) &&
               SUCCEEDED(picker->SetFolder(dir.Get()));
    };
    if (DevicePhotos::IsDevice(current)) {
        auto item=DevicePhotos::Item(DevicePhotos::Lookup(current));
        ComPtr<IShellItem> parent;
        if (item && SUCCEEDED(item->GetParent(&parent)) && parent &&
            SUCCEEDED(picker->SetFolder(parent.Get()))) return S_OK;
    } else if (!current.empty()) {
        std::error_code ec;
        const auto dir=std::filesystem::absolute(current,ec).lexically_normal().parent_path();
        if (!ec && !InInternetCache(dir) && usePath(dir)) return S_OK;
    }
    if (usePath(KnownPath(FOLDERID_Windows).root_path())) return S_OK;
    ComPtr<IShellItem> desktop;
    const auto hr=SHGetKnownFolderItem(FOLDERID_Desktop,KF_FLAG_DEFAULT,nullptr,IID_PPV_ARGS(&desktop));
    return FAILED(hr) ? hr : picker->SetFolder(desktop.Get());
}

#ifdef ZENITH_SMOKE_TESTS
inline IShellItem* testSelection=nullptr;
inline std::wstring testStartFolder;
#endif

inline HRESULT Pick(HWND owner,const std::wstring& current,Entry& root) {
    ComPtr<IFileOpenDialog> picker;
    HRESULT hr=CreatePicker(picker);
    if (FAILED(hr)) return hr;
    hr=SetStartFolder(picker.Get(),current);
    if (FAILED(hr)) return hr;
#ifdef ZENITH_SMOKE_TESTS
    // Exercise the real picker configuration and selection without opening a
    // modal window during unattended tests.
    ComPtr<IShellItem> folder;
    testStartFolder=SUCCEEDED(picker->GetFolder(&folder)) ? Name(folder.Get(),SIGDN_FILESYSPATH) : L"";
    if (!testSelection) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    return FromSelection(testSelection,root) ? S_OK : E_INVALIDARG;
#else
    hr=picker->Show(owner);
    if (FAILED(hr)) return hr;
    ComPtr<IShellItem> selected;
    hr=picker->GetResult(&selected);
    if (FAILED(hr)) return hr;
    return FromSelection(selected.Get(),root) ? S_OK : E_INVALIDARG;
#endif
}

inline bool Photo(const std::wstring& file) {
    if (file.starts_with(L"._")) return false;
    const auto dot=file.find_last_of(L'.');
    return dot!=file.npos && IsSupportedImageExtension(file.substr(dot));
}

struct Batch {
    std::vector<Entry> photos;
    size_t skipped=0;
    bool done=false;
};

class Search {
    std::mutex guard_;
    Batch batch_;
    std::atomic<bool> stop_=false;
    std::vector<Entry> dirs_;
    size_t skipped_=0;

    static bool Less(const Entry& a,const Entry& b) {
        const auto cmp=StrCmpLogicalW(a.name.c_str(),b.name.c_str());
        return cmp ? cmp<0 : a.name<b.name;
    }

    void Local(const Entry& dir,std::vector<Entry>& photos,std::vector<Entry>& children) {
        auto base=dir.name;
        if (!base.ends_with(L'\\') && !base.ends_with(L'/')) base+=L'\\';
        WIN32_FIND_DATAW data{};
        HANDLE h=FindFirstFileExW((base+L"*").c_str(),FindExInfoBasic,&data,FindExSearchNameMatch,nullptr,
                                  FIND_FIRST_EX_LARGE_FETCH);
        if (h==INVALID_HANDLE_VALUE) {
            if (GetLastError()!=ERROR_FILE_NOT_FOUND) ++skipped_;
            return;
        }
        struct CloseFind { HANDLE value; ~CloseFind() { FindClose(value); } } close{h};
        do {
            if (stop_) return;
            const auto flags=data.dwFileAttributes;
            if (flags&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)) continue;
            // Do not follow symlinks or junctions, including cycles back to the root.
            if ((flags&FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(data.dwReserved0)) continue;
            const std::wstring name=data.cFileName;
            if (flags&FILE_ATTRIBUTE_DIRECTORY) {
                if (name!=L"." && name!=L"..") children.push_back({base+name,{}});
            } else if (Photo(name)) photos.push_back({base+name,{}});
        } while (FindNextFileW(h,&data));
        if (GetLastError()!=ERROR_NO_MORE_FILES) ++skipped_;
    }

    void Portable(const Entry& dir,std::vector<Entry>& photos,std::vector<Entry>& children) {
        auto folder=DevicePhotos::Item(dir.id);
        ComPtr<IEnumShellItems> items;
        if (!folder || FAILED(folder->BindToHandler(nullptr,BHID_EnumItems,IID_PPV_ARGS(&items))) || !items) {
            ++skipped_;
            return;
        }
        while (!stop_) {
            ComPtr<IShellItem> item;
            ULONG got=0;
            const auto hr=items->Next(1,&item,&got);
            if (FAILED(hr)) { ++skipped_; return; }
            if (!got || !item) return;
            SFGAOF attr=0;
            constexpr auto skip=SFGAO_HIDDEN|SFGAO_SYSTEM|SFGAO_LINK|SFGAO_FILESYSTEM;
            if (FAILED(item->GetAttributes(SFGAO_FOLDER|skip,&attr))) { ++skipped_; continue; }
            // Never descend into local drives through a virtual aggregate like This PC.
            if (attr&skip) continue;
            auto name=Name(item.Get(),SIGDN_NORMALDISPLAY);
            const bool folderItem=(attr&SFGAO_FOLDER)!=0;
            if (!folderItem && !Photo(name)) {
                // Explorer may hide the extension in the display label.
                ComPtr<IShellItem2> props;
                PWSTR file=nullptr;
                if (SUCCEEDED(item.As(&props)) && SUCCEEDED(props->GetString(PKEY_FileName,&file)) && file) {
                    name=file;
                    CoTaskMemFree(file);
                }
                if (!Photo(name)) name=Name(item.Get(),SIGDN_PARENTRELATIVEPARSING);
                if (!Photo(name)) continue;
            }
            if (name.empty() || name==L"." || name==L".." || name.find_first_of(L"/\\")!=name.npos) continue;
            auto id=DevicePhotos::Identify(item.Get());
            if (!id) { ++skipped_; continue; }
            if (folderItem && !ILIsParent(dir.id.get(),id.get(),TRUE)) { ++skipped_; continue; }
            (folderItem ? children : photos).push_back({dir.name+L"\\"+name,std::move(id)});
        }
    }

    void Walk() {
        while (!stop_ && !dirs_.empty()) {
            auto dir=std::move(dirs_.back());
            dirs_.pop_back();
            std::vector<Entry> photos,children;
            if (dir.id) Portable(dir,photos,children);
            else Local(dir,photos,children);
            if (stop_) return;
            std::sort(children.begin(),children.end(),Less);
            // Process a whole folder before its children, then append. Late
            // results never re-sort the file being viewed or its thumbnails.
            for (auto it=children.rbegin();it!=children.rend();++it) dirs_.push_back(std::move(*it));
            if (photos.empty()) continue;
            std::sort(photos.begin(),photos.end(),Less);
            std::lock_guard lock(guard_);
            if (batch_.photos.empty()) batch_.photos.swap(photos);
            else batch_.photos.insert(batch_.photos.end(),std::make_move_iterator(photos.begin()),
                                      std::make_move_iterator(photos.end()));
        }
    }
public:
    // The job owns the directory handles. Closing the window or choosing
    // another folder never waits for a slow network share or a disconnected phone.
    static std::shared_ptr<Search> Start(Entry root) {
        auto self=std::make_shared<Search>();
        self->dirs_.push_back(std::move(root));
        try {
            std::thread([self] {
                SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
                const bool shell=!!self->dirs_.front().id;
                const auto co=shell ? CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED) : E_FAIL;
                try {
                    if (!shell || SUCCEEDED(co)) self->Walk();
                    else ++self->skipped_;
                } catch (...) { ++self->skipped_; }
                if (SUCCEEDED(co)) CoUninitialize();
                std::lock_guard lock(self->guard_);
                self->batch_.skipped=self->skipped_;
                self->batch_.done=true;
            }).detach();
        } catch (const std::system_error&) { return {}; }
        return self;
    }
    void Stop() { stop_=true; }
    Batch Take() {
        std::lock_guard lock(guard_);
        return std::exchange(batch_,{});
    }
};
} // namespace PhotoFolders
