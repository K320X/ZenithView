#pragma once
#include "settings.h"
#include "version.h"
#include <ctime>
#include <cwchar>
#include <shlobj.h>
#include <vector>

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

constexpr UINT_PTR DailyTimer=31, BackgroundTimer=32;
constexpr UINT StartupDelayMs=5000;
inline long long LastCheck() {
    wchar_t value[32]{};
    GetPrivateProfileStringW(L"Updates",L"LastCheck",L"0",value,32,StateFile().c_str());
    return std::wcstoll(value,nullptr,10);
}
inline UINT Delay(long long last,long long now,long long openedAt=0) {
    // Each new session checks once. A check already made while this window
    // was opening (by hand or by another window) covers this launch too.
    if (last<=0 || last<openedAt || now<last || now-last>=86400) return 0;
    return UINT((86400-(now-last))*1000);
}
inline bool ClaimCheck(long long now,bool manual,long long openedAt=0) {
    HANDLE lock=CreateMutexW(nullptr,FALSE,L"Local\\" ZENITH_APP_ID L"-UpdateCheck");
    if (!lock) return false;
    const auto acquired=WaitForSingleObject(lock,0);
    bool due=false;
    if (acquired==WAIT_OBJECT_0 || acquired==WAIT_ABANDONED) {
        due=manual || (Enabled() && !Delay(LastCheck(),now,openedAt));
        if (due && !Write(L"LastCheck",std::to_wstring(now).c_str())) due=manual;
        ReleaseMutex(lock);
    }
    CloseHandle(lock);
    return due;
}

enum class State { Checking, Current, Offer, Downloading, Verifying, Ready, Failed, Busy, Trial, Preference, Recovery,
                   Install, Upgrade, Installing, Installed, InstallError, Dialog };
constexpr UINT ShowPanel=WM_APP+108;
constexpr UINT AutoCheck=WM_APP+109, RestartViewer=WM_APP+110, ConfirmSetup=WM_APP+111, SetupProgress=WM_APP+112;
inline void Show(HWND owner,State state) { PostMessageW(owner,ShowPanel,(WPARAM)state,0); }

// One-shot state, passed only in the new viewer's environment, never in the
// network request or settings. Remove it before starting other processes.
struct Resume {
    std::wstring path;
    double seconds=0;
    bool paused=false;
};
inline Resume TakeResume() {
    auto take=[](const wchar_t* name) {
        std::wstring s(32768,0);
        DWORD n=GetEnvironmentVariableW(name,s.data(),(DWORD)s.size());
        SetEnvironmentVariableW(name,nullptr);
        s.resize(n<s.size() ? n : 0);
        return s;
    };
    auto path=take(L"ZENITH_REOPEN_FILE");
    auto ms=take(L"ZENITH_REOPEN_MS");
    auto pause=take(L"ZENITH_REOPEN_PAUSED");
    auto time=std::wcstoull(ms.c_str(),nullptr,10);
    if (path.empty() || PathIsRelativeW(path.c_str()) || GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES)
        return {};
    return {path,time<=8640000000ULL ? time/1000.0 : 0.0,pause==L"1"};
}

// Two anonymous pipes. 'Y' authorises a manual download. Only 'R' after
// verification requests a relaunch. Dismissing a notice never sends it.
struct Channel {
    HANDLE status=nullptr,answer=nullptr;
    int percent=-1;
    std::wstring progress;
    Channel()=default;
    Channel(const Channel&)=delete;
    ~Channel() { Close(); }
    void Take(Channel& from) {
        Close();
        std::swap(status,from.status);
        std::swap(answer,from.answer);
        std::swap(progress,from.progress);
        std::swap(percent,from.percent);
    }
    void Close() {
        if (status) CloseHandle(status);
        if (answer) CloseHandle(answer);
        status=answer=nullptr;
        progress.clear();
        percent=-1;
    }
    bool Approve() {
        DWORD wrote=0;
        return answer && WriteFile(answer,"Y",1,&wrote,nullptr) && wrote==1;
    }
    bool Restart(const Resume& r) {
        if (!answer || r.path.size()>32760) return false;
        const auto ms=r.seconds>0 && r.seconds<=8640000 ? (ULONGLONG)(r.seconds*1000+.5) : 0;
        const WORD count=(WORD)r.path.size();
        std::vector<BYTE> data(12+count*sizeof(wchar_t));
        data[0]='R'; data[1]=r.paused;
        memcpy(data.data()+2,&ms,8);
        memcpy(data.data()+10,&count,2);
        memcpy(data.data()+12,r.path.data(),count*sizeof(wchar_t));
        DWORD wrote=0;
        return WriteFile(answer,data.data(),(DWORD)data.size(),&wrote,nullptr) && wrote==data.size();
    }
    State Poll(State current,std::wstring& version) {
        // Consume queued progress packets without delaying a final verdict.
        for (int n=0;n<200;++n) {
            DWORD available=0;
            if (!status || !PeekNamedPipe(status,nullptr,0,nullptr,&available,nullptr)) return State::Failed;
            if (available<20) return current;
            auto next=Receive(current,version);
            if (next!=current) return next;
        }
        return current;
    }
    State Receive(State current,std::wstring& version) {
        DWORD read=0;
        char data[20]{}; // ASCII code, up to 17 data characters, zero padding
        if (!ReadFile(status,data,sizeof(data),&read,nullptr) || read!=sizeof(data)) return State::Failed;
        if (current==State::Verifying && data[0]!='R') return State::Failed;
        if (current==State::Downloading) {
            if (data[0]=='V') return State::Verifying;
            if ((data[0]!='D' && data[0]!='T') || (data[1]!='%' && data[1]!='K') || !data[2]) return State::Failed;
            int amount=0;
            for (size_t i=2;i<sizeof(data) && data[i];++i) {
                if (i>=8 || data[i]<'0' || data[i]>'9') return State::Failed;
                amount=10*amount+data[i]-'0';
            }
            percent=data[1]=='%' ? std::min(amount,100) : -1;
            progress=data[0]=='D' ? L"Aplicación" : L"Motor multimedia";
            progress+=L"  ·  "+std::to_wstring(amount)+(percent<0 ? L" KB" : L" %");
            return current;
        }
        if (data[0]=='U') return State::Current;
        if (data[0]=='B') return State::Busy;
        if ((data[0]!='O' && data[0]!='R') || !data[1] || data[18]) return State::Failed;
        version.clear();
        for (size_t i=1;data[i];++i) {
            if ((data[i]<'0' || data[i]>'9') && data[i]!='.') return State::Failed;
            version.push_back(data[i]);
        }
        return data[0]=='R' ? State::Ready : State::Offer;
    }
};

// The update engine is a build resource, not an executable found via PATH.
// It has no window and can wait for the viewer to close independently.
inline bool Launch(Channel& channel,bool manual) {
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
    auto cmd=L"\""+exe+L"\" "+std::to_wstring(GetCurrentProcessId())+
             (manual ? L" manual public" : L" auto public");
    STARTUPINFOEXW si{};
    si.StartupInfo.cb=sizeof(si);
    Edit::Handle send(INVALID_HANDLE_VALUE),receive(INVALID_HANDLE_VALUE);
    std::vector<BYTE> storage;
    HANDLE inherit[2]{};
    DWORD flags=CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
    {
        channel.Close();
        if (!CreatePipe(&channel.status,&send.h,nullptr,8192) || !CreatePipe(&receive.h,&channel.answer,nullptr,65536))
            return false;
        inherit[0]=send.h;
        inherit[1]=receive.h;
        for (HANDLE handle:inherit) {
            if (!SetHandleInformation(handle,HANDLE_FLAG_INHERIT,HANDLE_FLAG_INHERIT)) return false;
            cmd+=L" "+std::to_wstring((uintptr_t)handle);
        }
        // Never give the helper other inheritable handles held by the player.
        SIZE_T size=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        storage.resize(size);
        auto list=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(list,1,0,&size)) return false;
        if (!UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherit,sizeof(inherit),nullptr,nullptr)) {
            DeleteProcThreadAttributeList(list);
            return false;
        }
        si.lpAttributeList=list;
        flags|=EXTENDED_STARTUPINFO_PRESENT;
    }
    PROCESS_INFORMATION pi{};
    const BOOL created=CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,flags,
                                      nullptr,dir.c_str(),&si.StartupInfo,&pi);
    if (si.lpAttributeList) DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!created) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

inline void Check(HWND owner,bool manual) {
#if defined(ZENITH_TEST_BUILD) || defined(ZENITH_SMOKE_TESTS)
    if (manual) Show(owner,State::Trial);
#else
    if (manual) Show(owner,State::Checking);
    else PostMessageW(owner,AutoCheck,0,0);
#endif
}

inline void ShowRecoveryIfNeeded(HWND owner) {
    wchar_t failure[2]{};
    if (GetPrivateProfileStringW(L"Updates",L"LastFailure",L"",failure,2,StateFile().c_str()))
        Show(owner,State::Recovery);
}
} // namespace Updates
