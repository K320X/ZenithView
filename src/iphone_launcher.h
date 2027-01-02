#pragma once
#ifdef ZENITH_IPHONE_PACKAGE
#include <bcrypt.h>
#include "backup-resource.h"
#pragma comment(lib,"bcrypt.lib")

// The 1.0.x updater accepts exactly seven files. Include Backup in the
// signed viewer and materialize it locally, without running it at install.
namespace IPhoneBackup {
using namespace zenith_setup;
inline constexpr wchar_t name[]=L"ZenithViewBackup.exe";
inline constexpr wchar_t linkName[]=L"ZenithView - Backup de iPhone.lnk";
inline constexpr wchar_t stamp[]=L"BackupSHA256";

struct CheckedFile {
    HANDLE file=INVALID_HANDLE_VALUE;
    ~CheckedFile(){ if(file!=INVALID_HANDLE_VALUE)CloseHandle(file); }
    std::wstring Read(const std::wstring& path) {
        file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if(file==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file,&info) ||
           (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
           info.nNumberOfLinks!=1 || info.nFileSizeHigh || !info.nFileSizeLow ||
           info.nFileSizeLow>16*1024*1024)return {};
        std::vector<BYTE> bytes(info.nFileSizeLow);
        DWORD got=0;
        BYTE hash[32]{};
        if(!ReadFile(file,bytes.data(),info.nFileSizeLow,&got,nullptr) || got!=info.nFileSizeLow ||
           BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),got,hash,sizeof(hash))<0)return {};
        std::wstring result;
        for(BYTE b:hash){
            constexpr wchar_t digits[]=L"0123456789ABCDEF";
            result+=digits[b>>4];result+=digits[b&15];
        }
        return result;
    }
};

inline std::wstring InstalledDigest(){
    wchar_t value[65]{};
    DWORD bytes=sizeof(value);
    if(RegGetValueW(HKEY_CURRENT_USER,kAppKey,stamp,RRF_RT_REG_SZ,nullptr,value,&bytes)!=ERROR_SUCCESS ||
       bytes!=sizeof(value))return {};
    return value;
}

struct Lock {
    HANDLE handle=CreateMutexW(nullptr,FALSE,L"Local\\ZenithView.Backup.Package");
    DWORD result=handle?WaitForSingleObject(handle,0):WAIT_FAILED;
    bool acquired()const{return result==WAIT_OBJECT_0 || result==WAIT_ABANDONED;}
    ~Lock(){if(acquired())ReleaseMutex(handle);if(handle)CloseHandle(handle);}
};

inline bool Materialize(const std::wstring& dir,const std::wstring& previous){
    const DWORD flags=GetFileAttributesW(dir.c_str());
    if(dir.empty() || dir==L"." || flags==INVALID_FILE_ATTRIBUTES ||
       (flags&FILE_ATTRIBUTE_REPARSE_POINT) || !(flags&FILE_ATTRIBUTE_DIRECTORY))return false;
    const auto exe=dir+L"\\"+name;
    const bool replacing=FileExists(exe);
    if(replacing){
        const auto disk=CheckedFile{}.Read(exe);
        if(disk==ZENITH_BACKUP_DIGEST)return true;
        // Never replace an unrelated file, a changed copy or a newer build.
        if(disk.empty() || disk!=previous || FileVersion(exe)>=FileVersion(SelfExe()) ||
           !OpenCopies(exe).empty())return false;
    }
    const auto module=GetModuleHandleW(nullptr);
    HRSRC res=FindResourceW(module,MAKEINTRESOURCEW(201),MAKEINTRESOURCEW(10));
    HGLOBAL data=res?LoadResource(module,res):nullptr;
    const void* src=data?LockResource(data):nullptr;
    DWORD len=res?SizeofResource(module,res):0;
    GUID id{};
    wchar_t token[40]{};
    if(!src || !len || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,token,40))return false;
    const auto tmp=dir+L"\\.zenith-backup-"+token+L".tmp";
    HANDLE f=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    bool ok=WriteFile(f,src,len,&written,nullptr) && written==len && FlushFileBuffers(f);
    CloseHandle(f);
    // Close the verification handle before renaming. It deliberately denies delete sharing.
    const bool verified=ok && CheckedFile{}.Read(tmp)==ZENITH_BACKUP_DIGEST;
    if(verified &&
       MoveFileExW(tmp.c_str(),exe.c_str(),MOVEFILE_WRITE_THROUGH|(replacing?MOVEFILE_REPLACE_EXISTING:0)))
        return true;
    DeleteFileW(tmp.c_str());
    return false;
}

inline std::wstring Shortcut(REFKNOWNFOLDERID folder){
#ifdef ZENITH_SMOKE_TESTS
    return InstallDir()+(IsEqualGUID(folder,FOLDERID_Startup)?L"\\test-startup.lnk":L"\\test-programs.lnk");
#else
    PWSTR p=nullptr;
    std::wstring path;
    if(SUCCEEDED(SHGetKnownFolderPath(folder,0,nullptr,&p)) && p)path=std::wstring(p)+L"\\"+linkName;
    CoTaskMemFree(p);
    return path;
#endif
}
inline bool Link(const std::wstring& path,const std::wstring& exe,bool remove,bool startup=false){
    if(path.empty())return remove;
    const DWORD flags=GetFileAttributesW(path.c_str());
    if(flags==INVALID_FILE_ATTRIBUTES && remove)return true;
    if(flags!=INVALID_FILE_ATTRIBUTES && (flags&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return true;
    ComPtr<IShellLinkW> sl;
    ComPtr<IPersistFile> file;
    if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&sl))) ||
       FAILED(sl.As(&file)))return false;
    if(remove){
        wchar_t target[32768]{},args[512]{},description[512]{};
        if(FAILED(file->Load(path.c_str(),STGM_READ)) ||
           FAILED(sl->GetPath(target,(int)std::size(target),nullptr,SLGP_RAWPATH)) ||
           FAILED(sl->GetArguments(args,512)) || FAILED(sl->GetDescription(description,512)) ||
           _wcsicmp(target,exe.c_str()) || wcscmp(args,startup?L"--startup":L"") ||
           wcscmp(description,L"ZenithView · Backup de iPhone"))return true;
        file.Reset();sl.Reset();
        return DeleteFileW(path.c_str())!=FALSE;
    }
    if(flags!=INVALID_FILE_ATTRIBUTES)return true;
    return SUCCEEDED(sl->SetPath(exe.c_str())) &&
           SUCCEEDED(sl->SetWorkingDirectory(FolderOf(exe).c_str())) &&
           SUCCEEDED(sl->SetDescription(L"ZenithView · Backup de iPhone")) &&
           SUCCEEDED(file->Save(path.c_str(),TRUE));
}

inline bool Install(){
    Lock lock;
    if(!lock.acquired())return false;
    const auto dir=InstallDir(),previous=InstalledDigest();
    if(!Materialize(dir,previous))return false;
    if(previous.empty() && !Link(Shortcut(FOLDERID_Programs),dir+L"\\"+name,false))return false;
    return SetText(kAppKey,stamp,ZENITH_BACKUP_DIGEST)==ERROR_SUCCESS;
}

inline void AfterUpdate(){
    if(InstalledDigest()==ZENITH_BACKUP_DIGEST && FileExists(InstallDir()+L"\\"+name))return;
    if(RunningInstalledCopy())Install();
}

inline bool Uninstall(){
    Lock lock;
    if(!lock.acquired())return false;
    const auto exe=InstallDir()+L"\\"+name;
    if(FileExists(exe)){
        auto value=CheckedFile{}.Read(exe);
        if(value.empty())return false;
        if(value==ZENITH_BACKUP_DIGEST || value==InstalledDigest()){
            if(!OpenCopies(exe).empty() || !DeleteFileW(exe.c_str()))return false;
        }
    }
    return Link(Shortcut(FOLDERID_Programs),exe,true) && Link(Shortcut(FOLDERID_Startup),exe,true,true);
}

inline bool Open(){
    const auto self=SelfExe();
    if(self.empty())return false;
    const auto dir=FolderOf(self),exe=dir+L"\\"+name;
    if(!FileExists(exe)){
        if(RunningInstalledCopy()){if(!Install())return false;}
        else if(!Materialize(dir,{}))return false;
    }
    CheckedFile handle;
    if(handle.Read(exe)!=ZENITH_BACKUP_DIGEST)return false;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION process{};
    // No automatic action is passed when the user opens the application.
    if(!CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,dir.c_str(),&si,&process))return false;
    CloseHandle(process.hThread);CloseHandle(process.hProcess);
    return true;
}
}
#endif
