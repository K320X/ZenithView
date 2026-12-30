#pragma once
#include "settings.h"
#include "version.h"
#include <ctime>
#include <cwchar>
#include <shlobj.h>

namespace Updates {
// Stored independently: a second window saving its geometry can't re-enable
// automatic checks or overwrite a check performed in another instance.
inline std::wstring StateFile() { return AppSettings::DataDir()+L"\\updates.ini"; }
inline bool Enabled() {
    return GetPrivateProfileIntW(L"Updates",L"Automatic",1,StateFile().c_str())!=0;
}
inline bool Write(const wchar_t* name,const wchar_t* value) {
    auto dir=AppSettings::DataDir();
    if (dir==L".") return false;
    CreateDirectoryW(dir.c_str(),nullptr);
    return WritePrivateProfileStringW(L"Updates",name,value,StateFile().c_str())!=0;
}

inline bool ClaimCheck(long long now,bool manual) {
    HANDLE lock=CreateMutexW(nullptr,FALSE,L"Local\\" PACHIRI_APP_ID L"-UpdateCheck");
    if (!lock) return false;
    const auto acquired=WaitForSingleObject(lock,0);
    bool due=false;
    if (acquired==WAIT_OBJECT_0 || acquired==WAIT_ABANDONED) {
        wchar_t value[32]{};
        GetPrivateProfileStringW(L"Updates",L"LastCheck",L"0",value,32,StateFile().c_str());
        const auto last=std::wcstoll(value,nullptr,10);
        due=manual || (Enabled() && (last<=0 || now<last || now-last>=86400));
        if (due && !Write(L"LastCheck",std::to_wstring(now).c_str())) due=manual;
        ReleaseMutex(lock);
    }
    CloseHandle(lock);
    return due;
}

// The update engine is a build resource, not an executable found via PATH.
// It exits after each check and can wait for the viewer to close independently.
inline bool Launch(bool manual) {
    const auto dir=AppSettings::DataDir();
    if (dir==L".") return false;
    CreateDirectoryW(dir.c_str(),nullptr);
    auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(200),RT_RCDATA);
    auto size=resource ? SizeofResource(nullptr,resource) : 0;
    auto bytes=size ? LockResource(LoadResource(nullptr,resource)) : nullptr;
    if (!bytes) return false;
    GUID id{};
    wchar_t text[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,text,40)) return false;
    const auto tmp=dir+L"\\update-"+text+L".tmp", exe=dir+L"\\ZenithView.Update.exe";
    HANDLE f=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f==INVALID_HANDLE_VALUE) return false;
    DWORD wrote=0;
    const bool ready=WriteFile(f,bytes,size,&wrote,nullptr) && wrote==size;
    CloseHandle(f);
    if (!ready || !MoveFileExW(tmp.c_str(),exe.c_str(),MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    const bool git=GetPrivateProfileIntW(L"Updates",L"PrivateGit",0,StateFile().c_str())==1;
    auto cmd=L"\""+exe+L"\" "+std::to_wstring(GetCurrentProcessId())+
             (manual ? L" manual" : L" auto")+(git ? L" private" : L" public");
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,
                        nullptr,dir.c_str(),&si,&pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

inline void Check(HWND owner,bool manual) {
#if defined(PACHIRI_TEST_BUILD) || defined(ZENITH_SMOKE_TESTS)
    if (manual) MessageBoxW(owner,L"La edición de prueba no instala actualizaciones.",ZENITH_TITLE,MB_OK);
#else
    if (ClaimCheck(std::time(nullptr),manual) && !Launch(manual) && manual)
        MessageBoxW(owner,L"No se pudo iniciar otra comprobación. Inténtalo de nuevo en unos instantes.",
                    ZENITH_TITLE,MB_OK|MB_ICONINFORMATION);
#endif
}
} // namespace Updates
