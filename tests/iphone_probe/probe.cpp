// Manual research executable. Run via tests/iphone_probe.ps1.
#include "sample.h"
#include "music_capabilities.h"
#include <filesystem>
using namespace study;
struct Metrics {
    ULONGLONG start=GetTickCount64();
    ~Metrics(){
        FILETIME created{},exited{},kernel{},user{};
        PROCESS_MEMORY_COUNTERS memory{};
        if(GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory)) &&
           GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)){
            auto ticks=[](FILETIME f){return (uint64_t(f.dwHighDateTime)<<32)+f.dwLowDateTime;};
            std::cout<<"elapsed_ms="<<GetTickCount64()-start<<" cpu_ms="<<(ticks(kernel)+ticks(user))/10000
                     <<" peak_working_set_kib="<<memory.PeakWorkingSetSize/1024<<'\n';
        }
    }
};
namespace fs=std::filesystem;
static wstring envValue(const wchar_t* name){
    wchar_t buffer[4096]{};
    DWORD n=GetEnvironmentVariableW(name,buffer,DWORD(std::size(buffer)));
    ensure(n<std::size(buffer),"environment-length");
    return n ? buffer : L"";
}
static fs::path profilePath(bool create){
    auto local=envValue(L"LOCALAPPDATA");
    ensure(!local.empty() && fs::path(local).is_absolute(),"profile-root");
    auto dir=fs::path(local)/L"ZenithView-Dev"/L"iphone-profiles";
    if(create) fs::create_directories(dir);
    return dir/L"study.sqlite3";
}
static int showProfiles(){
    auto path=profilePath(false);
    if(!fs::exists(path)){std::cout<<"profiles=0\n"; return 0;}
    // No redirection to the diagnostic log, serials and adapter keys never displayed.
    HANDLE console=GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode=0;
    ensure(GetConsoleMode(console,&mode)!=0,"profiles-local-console-only");
    for(const auto& p:Profiles(path,false).list()){
        auto line=std::to_wstring(p.id)+L"   "+p.name+L"\r\n";
        DWORD written=0;
        ensure(WriteConsoleW(console,line.c_str(),DWORD(line.size()),&written,nullptr)!=0,"profile-console");
    }
    return 0;
}
int main(int argc,char** argv) try {
    std::cout<<std::unitbuf;
    if(argc<2 || argc>3) return 2;
    std::string mode=argv[1],selector=argc==3 ? argv[2] : "";
    if(mode=="musicselftest" && selector.empty()){
        Apartment apartment;
        return music::selfTest();
    }
    if(mode=="musiccapabilities" && (selector.empty() || selector=="selected")){
        Apartment apartment;
        return music::inspect(onePhone(selector.empty() ? L"" : selectedPhone()));
    }
    if(mode=="profiles" && selector.empty()) return showProfiles();
    if(mode!="inspect" && mode!="sample" && mode!="large" && mode!="reconnect" &&
       mode!="register" && mode!="rename") return 2;
    if(mode!="inspect" && (!fs::current_path().filename().wstring().starts_with(L"zv-phone-") ||
                          !fs::is_regular_file("temporary-only.marker"))) return 2;
    bool selected=selector=="selected";
    int profileId=0;
    if(!selector.empty() && !selected){
        if(selector.find_first_not_of("0123456789")!=std::string::npos) return 2;
        profileId=std::stoi(selector);
        if(profileId<=0) return 2;
    }
    if(mode=="rename"){
        ensure(profileId && fs::exists(profilePath(false)),"existing-profile-required");
        Profiles(profilePath(false),true).rename(profileId,envValue(L"ZV_PROBE_ALIAS"));
        std::cout<<"profile_renamed="<<profileId<<'\n';
        return 0;
    }
    Metrics metrics;
    Apartment apartment;
    if(mode=="register"){
        ensure(!profileId,"new-profile-only");
        auto phone=onePhone(selected ? selectedPhone() : L"");
        Session session(phone);
        auto alias=label(envValue(L"ZV_PROBE_ALIAS"));
        auto suggested=alias.empty() ? session.suggestedName() : L"";
        ensure(!session.serial.empty(),"missing-device-identity");
        int id=Profiles(profilePath(true),true).add(session.serial,phone,alias,suggested);
        std::cout<<"registered_profile_id="<<id<<'\n';
        return 0;
    }
    optional<Profile> profile;
    if(profileId) profile=Profiles(profilePath(false),false).byId(profileId);
    return run(mode,selected,profile);
} catch(Failure e){ report(e); return 1; }
  catch(...){ std::cerr<<"unexpected failure\n"; return 1; }
