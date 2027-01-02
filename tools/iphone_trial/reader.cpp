// The worker owns the WPD session. Only opaque row numbers return from the UI.
#include "../../tests/iphone_probe/profiles.h"
#include "../../tests/iphone_probe/transfer.h"
#include "../../src/iphone/queue.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <setupapi.h>
#include <devguid.h>
#include <charconv>
#include <sstream>
#include <ctime>
#include <cstring>
#include <map>
#include <chrono>
#include "photo_header.h"

namespace z=zenith::iphone;
namespace fs=std::filesystem;
using study::ensure;
using study::Item;
using study::Scan;
using std::wstring;
using std::string;

static string hex(const BYTE* data,size_t n){
    const char* digits="0123456789abcdef";
    string out;
    out.reserve(2*n);
    for(size_t i=0;i<n;++i){out+=digits[data[i]>>4];out+=digits[data[i]&15];}
    return out;
}
static string encode(const wstring& value){
    return hex(reinterpret_cast<const BYTE*>(value.data()),value.size()*sizeof(wchar_t));
}
static wstring decode(const string& code,size_t limit=80){
    if(code=="-")return L"";
    ensure(!code.empty() && code.size()<=limit*4 && code.size()%4==0,"alias-length");
    wstring text(code.size()/4,0);
    auto dest=reinterpret_cast<BYTE*>(text.data());
    for(size_t i=0;i<code.size();i+=2){
        unsigned n=0;
        auto r=std::from_chars(code.data()+i,code.data()+i+2,n,16);
        ensure(r.ec==std::errc{} && r.ptr==code.data()+i+2,"invalid-alias");
        *dest++=BYTE(n);
    }
    ensure(text.find(L'\0')==wstring::npos,"invalid-field");
    return text;
}
static wstring wideKey(const string& value){return wstring(value.begin(),value.end());}
static int error(const char* reason){std::cout<<std::unitbuf<<"ERROR "<<reason<<'\n';return 2;}

static bool sameObject(const Item& expected,const Item& actual){
    return expected.id==actual.id && expected.parent==actual.parent && expected.puid==actual.puid &&
           expected.sameMetadata(actual);
}
static void checkSame(const Item& expected,const Item& actual){
    if(!sameObject(expected,actual))throw z::Interruption::Identity;
}
static void indexNames(Scan& scan){
    std::map<wstring,size_t> ids,counts;
    std::map<std::pair<wstring,wstring>,size_t> scoped;
    // A same-folder pair is a suggestion, never a shared backup identity.
    std::map<std::pair<wstring,wstring>,std::pair<unsigned,unsigned>> pairs;
    for(const auto& f:scan.files){
        ++ids[f.id];auto name=study::lower(f.name);
        ++counts[name];++scoped[{name,study::lower(f.directoryKey)}];
        auto& candidates=pairs[{f.directoryKey,f.stem()}];
        if(f.ext()==L".mov")++candidates.second;
        else if(f.ext()==L".heic" || f.ext()==L".heif" || f.ext()==L".jpg" || f.ext()==L".jpeg")++candidates.first;
    }
    for(auto& f:scan.files){
        auto name=study::lower(f.name);
        f.conflict=ids[f.id]!=1 || scoped[{name,study::lower(f.directoryKey)}]!=1;
        f.duplicateName=counts[name]>1;
        const auto& candidates=pairs.at({f.directoryKey,f.stem()});
        f.possibleLive=!f.conflict && candidates.first==1 && candidates.second==1 &&
            (f.ext()==L".mov" || f.ext()==L".heic" || f.ext()==L".heif" || f.ext()==L".jpg" || f.ext()==L".jpeg");
    }
}
static bool eligible(const Item& x){
    if(x.conflict || x.id.empty() || !z::safeName(x.name) || !x.size || !*x.size || *x.size>INT64_MAX ||
       (!x.image() && !x.video()))return false;
    for(auto c:x.name)if((c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069))return false;
    return true;
}
static std::vector<unsigned> selection(std::istringstream& input,const Scan& scan){
    std::vector<unsigned> ids;
    std::set<unsigned> unique;
    uint64_t total=0;
    string token;
    while(input>>token){
        unsigned n=0;
        auto r=std::from_chars(token.data(),token.data()+token.size(),n);
        ensure(r.ec==std::errc{} && r.ptr==token.data()+token.size() && n<scan.files.size() &&
               unique.insert(n).second,"invalid-selection");
        auto& item=scan.files[n];
        ensure(eligible(item) && *item.size<=INT64_MAX-total,"invalid-selection");
        total+=*item.size;ids.push_back(n);
    }
    ensure(!ids.empty(),"invalid-selection");
    return ids;
}
static wstring modifiedDate(const Item& file){
    if(!file.modified || !(*file.modified>=1 && *file.modified<2958466))return {};
    using namespace std::chrono;
    auto d=year_month_day(sys_days(year(1899)/12/30)+days(int(*file.modified)));
    wchar_t result[20]{};
    swprintf(result,20,L"%04d-%02u-%02u",int(d.year()),unsigned(d.month()),unsigned(d.day()));
    return result;
}
static fs::path dataRoot(){
#ifdef ZV_TRIAL_TEST
    auto base=fs::current_path();
    ensure(base.filename().wstring().starts_with(L"zv-trial-") &&
           fs::is_regular_file(base/L"trial.marker"),"test-only");
    return base/L"TestData";
#else
    PWSTR p=nullptr;
    study::check(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&p),"local-path");
    std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> guard(p,CoTaskMemFree);
    ensure(p && fs::path(p).is_absolute(),"local-path");
    auto home=fs::path(p)/L"ZenithView-iPhone";
    auto previous=fs::path(p)/L"ZenithView-iPhone-Prueba";
    if(!fs::exists(home/L"perfiles.db") && fs::exists(previous/L"perfiles.db"))return previous;
    return home;
#endif
}
static z::File createLocal(const fs::path& path){
    if(!CreateDirectoryW(path.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)z::diskError();
    return z::directory(path);
}
static void checkLocalFile(const fs::path& path){
    if(!z::present(path))return;
    z::File local(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
                              nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    ensure(local.info().nNumberOfLinks==1,"unsafe-catalog");
}
static fs::path folderFor(int id){return dataRoot()/L"Copias"/(L"iPhone-"+std::to_wstring(id));}

#include "settings.h"
#include "local_matches.h"
// All GUI launches, including an automatic copy on arrival, keep stdin
// open for their lifetime. Scripted requests may close it after sending.
static bool windowGone(){
    DWORD available=0;
    return !PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE),nullptr,0,nullptr,&available,nullptr);
}
struct Clock {
    ULONGLONG last=0;
    bool viewing=false,watchWindow=false;
    void progress(uint64_t bytes,bool retry=false){
        auto now=GetTickCount64();
        if(viewing){
            if(last && now-last<100)return;
            last=now;
            std::cout<<"VIEWREAD "<<bytes<<(retry?" retry":"")<<'\n';
            string reply;
            if(!std::getline(std::cin,reply) || reply!="MORE")throw z::Interruption::Paused;
            return;
        }
        if(watchWindow && windowGone())throw z::Interruption::Paused;
        if(now-last>150){last=now;std::cout<<"BYTES "<<bytes<<'\n';}
    }
};
// Reject a recognizable response for another format before either preview
// or backup accepts it. Some older MOVs have no ftyp, so unknown is not a
// diagnosis. Length, device, property and content checks still apply.
static bool wrongFormat(const Item& file,const BYTE* head){
    std::string_view kind=study::identify(head,12);
    if(kind=="JPEG" || kind=="HEIF" || kind=="PNG")return kind!=file.kind();
    if(kind=="TIFF-family")return file.ext()!=L".dng";
    if(kind=="QuickTime")return !file.video();
    if(kind=="ISO-BMFF")return !file.video() && std::string_view(file.kind())!="HEIF";
    if(!std::memcmp(head,"GIF8",4))return file.ext()!=L".gif";
    if(!std::memcmp(head,"RIFF",4) && !std::memcmp(head+8,"WEBP",4))return file.ext()!=L".webp";
    return false;
}
// Only the opt-in viewer handles these outcomes. A backup still requires
// the same two independent, full, strictly matching reads as before.
struct ViewProblem {
    const char* status;
    bool retry=false;
};
template<class Phone> struct Provider {
    Phone& phone;
    const Item& file;
    wstring key;
    Clock progress;
    const wstring& deviceKey()const{return key;}
    void validate(){
        auto serial=phone.currentSerial();
        if(progress.viewing && serial.empty())throw ViewProblem{"metadata",true};
        if(wideKey(study::fingerprint("serial",serial))!=key){
            if(progress.viewing)throw ViewProblem{"device"};
            throw z::Interruption::Identity;
        }
        auto current=phone.item(file.id);
        if(progress.viewing && !sameObject(file,current)){
            // WPD may return partial properties (S_FALSE). A missing value
            // is never a successful match, nor proof that a file was edited.
            if(current.name.empty() || (!file.fallbackName && current.fallbackName) || !current.size || !*current.size ||
               (file.modified && !current.modified) || (!file.puid.empty() && current.puid.empty()) ||
               (!file.parent.empty() && current.parent.empty()) ||
               (file.format!=GUID_NULL && current.format==GUID_NULL))
                throw ViewProblem{"metadata",true};
            throw ViewProblem{"changed"};
        }
        checkSame(file,current);
        auto resource=phone.resourceSize(file);
        if(resource && resource!=file.size){
            if(progress.viewing)throw ViewProblem{"size"};
            throw z::Interruption::Identity;
        }
    }
    struct Stream {
        Provider& owner;
        study::ComPtr<IStream> handle;
        DWORD hint;
        uint64_t seen=0;
        BYTE first[12]{};
        // When an explicit preview is cancelled near EOF, give WPD the
        // chance to finish the current transaction. Never publish the tail.
        void finishSmallTail(BYTE* scratch,DWORD capacity){
            auto limit=GetTickCount64()+1250;
            uint64_t left=*owner.file.size-seen;
            if(left>4*1024*1024)return;
            while(handle && GetTickCount64()<limit){
                ULONG n=0;
                auto result=handle->Read(scratch,std::min(capacity,hint),&n);
                if(result!=S_OK || !n || n>left)break;
                left-=n;
            }
        }
        DWORD read(BYTE* p,DWORD ask){
            if(!handle)return 0;
            ULONG got=0;
            DWORD amount=std::min(ask,hint);
            auto hr=handle->Read(p,amount,&got);
            if(owner.progress.viewing && FAILED(hr))throw study::Failure{"read",hr};
            if(hr==E_ACCESSDENIED)throw z::Interruption::Locked;
            if(FAILED(hr))throw z::Interruption::Disconnected;
            if(got>amount || seen+got>*owner.file.size){
                if(owner.progress.viewing)throw ViewProblem{"size"};
                throw z::Interruption::Corrupt;
            }
            if(seen<sizeof(first) && got){
                auto used=size_t(seen);
                std::memcpy(first+used,p,std::min<size_t>(got,sizeof(first)-used));
                if(seen+got>=sizeof(first) && wrongFormat(owner.file,first)){
                    if(owner.progress.viewing)throw ViewProblem{"format"};
                    throw z::Interruption::Corrupt;
                }
            }
            seen+=got;
            try{owner.progress.progress(seen);}
            catch(z::Interruption failure){
                if(failure==z::Interruption::Paused && got && hr==S_OK)finishSmallTail(p,ask);
                throw;
            }
            if(owner.progress.viewing && (!got || hr==S_FALSE)){
                // S_FALSE can carry the last bytes. Do not query an exhausted
                // device stream again. Validate after releasing it.
                handle.Reset();
                if(seen!=*owner.file.size)throw ViewProblem{"short"};
                // Retry a missing property, not the whole original.
                try{owner.validate();}
                catch(ViewProblem e){
                    if(!e.retry)throw;
                    Sleep(180);
                    owner.validate();
                }
            }else if(!got){
                handle.Reset();
                try{owner.validate();}catch(study::Failure){throw z::Interruption::Disconnected;}
            }
            return got;
        }
    };
    Stream begin(){
        validate();
        DWORD hint=0;
        auto stream=phone.open(file,hint);
        if(progress.viewing && hint)return {*this,std::move(stream),std::min<DWORD>(hint,z::blockSize)};
        return {*this,std::move(stream),std::clamp<DWORD>(hint,64*1024,z::blockSize)};
    }
    Stream open(const z::Asset& expected){
        if(expected.name!=file.name || expected.bytes!=z::Id(*file.size))
            throw z::Interruption::Identity;
        std::cout<<"WRITE\n";
        try{return begin();}
        catch(study::Failure e){throw e.error==E_ACCESSDENIED?z::Interruption::Locked:z::Interruption::Disconnected;}
    }
    // Reading the same resource twice
    // demonstrates repeatability of the USB bytes, not equivalence to iCloud.
    z::Asset reference(){
        auto r=begin();
        z::Sha hash;
        std::vector<BYTE> block(z::blockSize);
        for(;;){
            auto n=r.read(block.data(),z::blockSize);
            if(!n)break;
            hash.add(block.data(),n);
        }
        if(r.seen!=*file.size)throw z::Interruption::Corrupt;
        return {trial::originOf(file),z::finish(hash),z::Id(r.seen),file.name,modifiedDate(file),L"",L"",
                file.video()?z::Kind::Video:z::Kind::Photo,L"",false};
    }
};

static void history(const wstring& device,const Settings& s){
    std::cout<<"HISTORY\n";
    auto file=dataRoot()/L"historial.db";
    if(!fs::exists(file) || s.target.empty())return;
    auto db=trial::readonly(file);
    z::Statement events(db.get(),R"SQL(
        SELECT e.confirmed,e.relative,a.bytes FROM events e JOIN assets a ON e.asset=a.id
        JOIN profiles p ON a.profile=p.id WHERE p.device=? AND p.target=?
        ORDER BY e.id DESC LIMIT 100
    )SQL",device,s.target);
    while(events.row())std::cout<<"EVENT "<<events.number()<<' '<<field(events.text(1))<<' '<<events.number(2)<<'\n';
}
static void sendItem(size_t i,const Item& f,trial::Hint hint){
    bool ok=eligible(f);
    auto date=modifiedDate(f);
    std::cout<<"ITEM "<<i<<' '<<(f.ext()==L".m4v"?"M4V":f.kind())<<' '<<(f.size.value_or(0)<=INT64_MAX?f.size.value_or(0):0)<<' '<<ok<<' '
             <<field(ok?f.name:L"Archivo no disponible")<<' '<<int(hint)<<' '<<field(date)
             <<' '<<(date.empty()?0:static_cast<long long>(*f.modified*86400000))
             <<' '<<field(ok?f.directoryKey:L"")<<'\n';
}

// Temporary access failures must not abort the inventory. A different
// phone, in contrast, is never allowed to answer for these rows.
template<class Phone> struct Previews {
    Phone& phone;
    const string& key;
    unsigned misses=0;
    ULONGLONG renewed=0;
    bool available(){
        auto now=GetTickCount64();
        if(misses>=6 && (!renewed || now-renewed>=2500)){
            renewed=now;phone.renewThumbnails();
        }
        auto serial=phone.currentSerial();
        if(serial.empty())return false;
        if(study::fingerprint("serial",serial)!=key)throw z::Interruption::Identity;
        return true;
    }
    void thumbs(const Scan& rows,const std::vector<unsigned>& ids,bool scanning=false){
        const auto start=GetTickCount64();
        bool ready=false;
        try{ready=available();}catch(study::Failure){}
        for(auto i:ids){
            const auto& file=rows.files.at(i);
            std::vector<BYTE> data;
            if(ready)try{
                checkSame(file,phone.item(file.id));
                data=phone.thumbnail(file);
            }catch(study::Failure){}catch(z::Interruption){}
            if(!data.empty()){
                misses=0;
                // WIC does not expose every PNG eXIf/Exif block. These bytes
                // are already in memory, even when the photo is several MB.
                auto embedded=file.image()?photo_header::inspect(data).exif:0;
                std::cout<<"THUMB "<<i<<' '<<hex(data.data(),data.size())<<' '<<embedded<<'\n';
            }else{
                ++misses;std::cout<<"SKIP "<<i<<'\n';
            }
            // Return to metadata promptly. Any remaining tiles are chosen
            // again from the current viewport at the next checkpoint.
            if(scanning && GetTickCount64()-start>=90)break;
        }
    }
    void orientation(const Scan& rows,std::istringstream& input,bool propertiesOnly){
        auto ids=selection(input,rows);
        ensure(ids.size()==1,"invalid-selection");
        unsigned i=ids.front();
        const auto& file=rows.files.at(i);
        ensure(file.image(),"invalid-selection");
        photo_header::Pose pose;
        bool read=false;
        try{
            if(available() && sameObject(file,phone.item(file.id))){
                constexpr unsigned cap=128*1024;
                pose.exif=phone.photoOrientation(file,pose.w,pose.h);
                read=true;
                // Never start a partial transfer for orientation. Only an
                // entire small image can fit within the allowed header budget.
                if(!propertiesOnly && !pose.exif && *file.size<=cap && phone.resourceSize(file)==file.size){
                    DWORD hint=0;
                    auto stream=phone.open(file,hint);
                    std::vector<BYTE> bytes(static_cast<unsigned>(*file.size));
                    unsigned offset=0;
                    while(offset<bytes.size()){
                        ULONG got=0;
                        DWORD ask=std::min<DWORD>(DWORD(bytes.size()-offset),hint?hint:64*1024);
                        auto hr=stream->Read(bytes.data()+offset,ask,&got);
                        if(FAILED(hr) || !got || got>ask)break;
                        offset+=got;
                        if(hr==S_FALSE)break;
                    }
                    if(offset==bytes.size())pose=photo_header::inspect(bytes);
                }
            }
        }catch(study::Failure){}
        std::cout<<"ORIENT "<<i<<' '<<pose.exif<<' '<<pose.w<<' '<<pose.h<<' '<<read<<'\n';
    }
};

#include "preview.h"

// The UI sees rows immediately, but it never interleaves GetStream with
// EnumObjects, Next or object metadata. Selection stays provisional.
struct GalleryStream {
    bool enabled,watchWindow;
    ULONGLONG last=GetTickCount64();
    size_t sent=0;
    unsigned retries=0;
    size_t offered=0;
    ULONGLONG previous=GetTickCount64();
    void publish(const Scan& rows,bool final=false){
        // Detect Stop, F5 and close between metadata calls, even if a long
        // inventory still has thousands of objects to visit.
        if(watchWindow && windowGone())
            throw std::runtime_error("gallery pipe closed");
        if(rows.retries!=retries){
            retries=rows.retries;
            if(enabled)std::cout<<"SCANRETRY\n";
        }
        auto count=rows.files.size();
        auto pending=count-sent;
        if(!enabled || !pending){
            if(GetTickCount64()-last>=350){
                std::cout<<"SCAN "<<count<<' '<<rows.folders<<'\n';last=GetTickCount64();
            }
            return;
        }
        if(!final && pending<(sent==0?4u:sent<32?12u:128u) && GetTickCount64()-last<135)return;
        std::cout<<std::nounitbuf;
        for(;sent<count;++sent)sendItem(sent,rows.files[sent],trial::Hint::None);
        std::cout<<std::unitbuf<<"PAGE "<<sent<<' '<<rows.folders<<'\n';
        last=GetTickCount64();
    }
};

#include "phone_removal.h"
static int ignored(){std::cout<<"IGNORED\n";return 0;}
template<class Phone>
static int interactive(Phone& phone,const wstring& interfaceId,bool automatic,bool arrival,bool progressive){
    auto key=study::fingerprint("serial",phone.serial);
    auto adapter=study::fingerprint("pnp",interfaceId);
    auto root=dataRoot(),registry=root/L"perfiles.db";
    wstring name=L"iPhone";
    try{auto suggested=study::label(phone.suggestedName());if(!suggested.empty())name=suggested;}
    catch(study::Failure){}
    int profile=0;
    if(fs::exists(root)){
        auto dir=z::directory(root);
        checkLocalFile(registry);
        if(fs::exists(registry)){
            for(const auto& item:study::Profiles(registry,false).list()){
                if(item.device!=key && item.adapter!=adapter)continue;
                ensure(item.device==key && item.adapter==adapter,"wrong-device");
                name=item.name;
                profile=item.id;
            }
        }
    }
    const auto device=wideKey(key);
    auto prefs=loadSettings(profile);
    if(automatic && (!prefs.configured || !prefs.automatic))return ignored();
    // Recognition and permission to copy are independent. Launch always
    // restores the profile read-only, even for an opted-in device.
    if(arrival && prefs.configured && prefs.automatic)automatic=true;
    if(automatic)std::cout<<"AUTOSTART\n";
    const auto info=phone.details();
    std::cout<<"PHONE "<<field(phone.model)<<' '<<info.capacity<<' '<<info.freeBytes<<' '<<info.battery<<'\n';
    sendConfig(profile,name,prefs);
    Scan scan;
    std::vector<trial::Match> hints;
    bool listed=false;
    const bool live=progressive && !automatic;
    Previews<Phone> previews{phone,key};
    auto saveProfile=[&](std::istringstream& input,size_t length){
        ensure(length<=135000,"invalid-selection");
        string alias,model,color,path,extra;
        int order=0,enabled=0;
        ensure(bool(input>>alias>>model>>color>>path>>order>>enabled) && !(input>>extra) &&
               order>=0 && order<=4 && order!=2 && (enabled==0 || enabled==1),"invalid-selection");
        auto updatedName=study::label(decode(alias));
        ensure(!updatedName.empty(),"invalid-selection");
        Settings next;
        next.model=study::label(decode(model));next.color=study::label(decode(color));
        next.path=decode(path,32767);next.order=order;next.automatic=enabled==1;
        ensure(key==study::fingerprint("serial",phone.currentSerial()),"wrong-device");
        if(!next.path.empty()){
            try{
                auto pins=pinFolder(next.path);
                auto candidate=z::directoryId(next.path);
                auto links=root/L"destinos.db";
                if(fs::exists(links)){
                    auto ref=trial::readonly(links);
                    z::Statement used(ref.get(),"SELECT 1 FROM bindings WHERE target=? AND id<>?",candidate,profile);
                    ensure(!used.row(),"wrong-destination");
                }
            }catch(...){std::cout<<"REJECTED destination\n";return false;}
        }
        auto rootLock=createLocal(root);
        z::directoryId(root);checkLocalFile(registry);
        study::Profiles profiles(registry,true);
        if(!profile)profile=profiles.add(phone.serial,interfaceId,updatedName,L"");
        auto record=profiles.byId(profile);
        ensure(record.device==key && record.adapter==adapter,"wrong-device");
        try{
            prefs=saveSettings(profile,prefs,next);
        }catch(...){std::cout<<"REJECTED destination\n";return false;}
        if(record.name!=updatedName)profiles.rename(profile,updatedName);
        name=updatedName;
        sendConfig(profile,name,prefs);
        return true;
    };
    auto populate=[&]{
        if(!listed){
            std::cout<<"SCAN 0 0\n";
            GalleryStream stream{live,progressive};
            if(live)history(device,prefs);
            auto pulse=[&](const Scan& rows){stream.publish(rows);};
            // WPD serializes a resource read and an enumeration on one device.
            // Yield only after a complete request, never inside EnumObjects/Next.
            auto between=[&](const Scan& rows){
                if(!live)return;
                if(stream.sent==stream.offered && GetTickCount64()-stream.previous<120)return;
                stream.offered=stream.sent;
                std::cout<<"BROWSE "<<stream.sent<<'\n';
                string reply,command;
                if(!std::getline(std::cin,reply) || reply.size()>135000)throw std::runtime_error("gallery pipe closed");
                std::istringstream in(reply);
                in>>command>>std::ws;
                if(command=="SAVE"){
                    if(saveProfile(in,reply.size()))history(device,prefs);
                }else if(command=="VIEW"){
                    auto ids=selection(in,rows);
                    ensure(ids.size()==1 && ids.front()<stream.sent,"invalid-selection");
                    const unsigned id=ids.front();
                    if(!sendDetail(phone,rows,key,id))resumeAfterPreview(phone,rows,key,id);
                }else{
                    ensure(command=="NEXT","invalid-selection");
                    if(!in.eof()){
                        auto ids=selection(in,rows);
                        ensure(ids.size()<=4 && *std::max_element(ids.begin(),ids.end())<stream.sent,"invalid-selection");
                        previews.thumbs(rows,ids,true);
                    }
                }
                stream.previous=GetTickCount64();
            };
            scan=phone.libraryListing(pulse,between);
            stream.publish(scan,true);
            if(live)std::cout<<"INDEX "<<scan.files.size()<<'\n';
            indexNames(scan);
        }
        ensure(key==study::fingerprint("serial",phone.currentSerial()),"wrong-device");
        trial::resolveOrigins(device,prefs.target,scan);
        hints=trial::inspect(profile,device,scan,prefs.path);
        if(listed || !live)history(device,prefs);
        const auto groups=live?removalGroups(scan):std::vector<size_t>{};
        std::cout<<std::nounitbuf;
        for(size_t i=0;i<scan.files.size();++i){
            auto& f=scan.files[i];
            if(listed || live)std::cout<<"BADGE "<<i<<' '<<int(hints[i].hint)<<' '<<eligible(f)<<' '<<f.possibleLive
                                    <<' '<<(live && !scan.errors && removable(f))<<' '<<(live?groups[i]:0)<<'\n';
            else sendItem(i,f,hints[i].hint);
        }
        std::cout<<std::unitbuf;
        if(!listed && live && !scan.errors && !scan.files.empty()){
            // Only after every folder is closed and the badges have
            // invalidated ambiguous IDs. No original gets opened here.
            std::cout<<"COVERS\n";
            string reply;
            if(!std::getline(std::cin,reply) || reply.size()>128)throw std::runtime_error("gallery pipe closed");
            std::istringstream input(reply);
            string cmd;input>>cmd>>std::ws;
            ensure(cmd=="NEXT","invalid-selection");
            if(!input.eof()){
                auto ids=selection(input,scan);
                ensure(ids.size()<=6,"invalid-selection");
                previews.thumbs(scan,ids,true);
            }
        }
        listed=true;
        size_t allowed=0,denied=0;
        for(const auto& f:scan.files)if(f.canDelete.has_value()){
            if(*f.canDelete)++allowed;else ++denied;
        }
        std::cout<<"READY 0 "<<scan.errors<<' '<<allowed<<' '<<denied<<'\n';
    };
    if(prefs.configured)populate();
    else std::cout<<"SETUP\n";
    string line;
    while(std::getline(std::cin,line)){
        if(line=="QUIT")return 0;
        std::istringstream input(line);
        string command;
        input>>command;
        if(command=="SAVE" && !automatic){
            if(saveProfile(input,line.size()))populate();
            continue;
        }
        ensure(prefs.configured && listed,"setup-required");
        if(command=="REMOVE_SELECTION"){
            // This transaction always ends the worker. Never resume or retry it.
            ensure(live && !automatic && !scan.errors && profile>0 && line.size()<=1000000,"invalid-selection");
            auto chosen=selection(input,scan);
            // A positive hint shown in the confirmation must still hold. Absence
            // of a backup is allowed once the user has seen the correct warning.
            Scan known;
            std::vector<unsigned> checked;
            for(auto id:chosen)if(hints[id].hint==trial::Hint::Present){
                known.files.push_back(scan.files[id]);checked.push_back(id);
            }
            if(!checked.empty()){
                auto fresh=trial::inspect(profile,device,known,prefs.path);
                for(size_t i=0;i<checked.size();++i){
                    const auto& original=hints[checked[i]];
                    if(fresh[i].hint!=trial::Hint::Present || original.id!=fresh[i].id ||
                       original.sha!=fresh[i].sha || original.target!=fresh[i].target){
                        std::cout<<"REMOVED 0 backup-changed\n";return 0;
                    }
                }
            }
            return removeSelection(phone,interfaceId,scan,chosen);
        }
        if(command=="VIEW" && !automatic){
            auto ids=selection(input,scan);
            ensure(ids.size()==1,"invalid-selection");
            sendDetail(phone,scan,key,ids.front());
            continue;
        }
        if((command=="ORIENT" || command=="POSE") && live){previews.orientation(scan,input,command=="POSE");continue;}
        if(command=="PREVIEW" && !automatic){
            auto ids=selection(input,scan);
            ensure(ids.size()==1,"invalid-selection");
            previews.thumbs(scan,ids);
            continue;
        }
        string marker;
        input>>marker;
        ensure(marker=="-" && (command=="NEW" || (!automatic && (command=="COPY" || command=="FAST" || command=="RESTORE"))),"invalid-selection");
        auto ids=selection(input,scan);
        ensure(key==study::fingerprint("serial",phone.currentSerial()),"wrong-device");
        auto rootLock=z::directory(root);
        auto current=loadSettings(profile);
        ensure(prefs.target==current.target && current.configured && (!automatic || current.automatic),
               "wrong-destination");
        auto dest=prefs.path;
        auto target=prefs.target;
        auto pins=pinFolder(dest);
        ensure(z::directoryId(dest)==target,"wrong-destination");
        auto catalog=root/L"historial.db";
        checkLocalFile(catalog);
        z::Queue q(catalog,device,dest,target);
        std::cout<<"FOLDER "<<profile<<'\n';
        bool cacheWarning=false;
        for(auto n:ids){
            if(progressive && windowGone())return 0;
            const auto& file=scan.files[n];
            const auto& match=hints[n];
            Provider<Phone> source{phone,file,device,{0,false,progressive}};
            if(command!="COPY" && match.hint==trial::Hint::Present){
                std::cout<<"LOCAL "<<n<<'\n';
                source.validate();
                if(trial::unchanged(q,match,file,target)){
                    std::cout<<"OK "<<n<<" 2\n";
                    continue;
                }
            }
            std::cout<<(match.hint==trial::Hint::None?"READ ":"COMPARE ")<<n<<'\n';
            auto a=source.reference();
            if(command=="RESTORE" && (match.hint!=trial::Hint::Missing || match.sha!=a.sha))
                return error("changed");
            auto id=q.observe(a);
            std::cout<<"CHECK\n";
            if(command=="NEW" && q.hasReceipt(id)){
                // A missing file stays missing until the user explicitly chooses recovery.
                std::cout<<"OK "<<n<<" 3\n";
                continue;
            }
            auto mode=command=="NEW"?z::Mode::NewOnly:
                      command=="RESTORE"?z::Mode::RecoverMissing:z::Mode::Selection;
            q.request(id,mode,prefs.layout());
            bool already=q.state(id)==L"done";
            if(!already){
                ensure(fs::space(dest).available>uint64_t(a.bytes)+64*1024*1024,"no-space");
                q.resumeSelection(id);
                q.dispatch(source,std::time(nullptr),[](z::Step s){
                    if(s==z::Step::Written || s==z::Step::Renamed)std::cout<<"VERIFY\n";
                },id);
                if(q.state(id)!=L"done"){
                    auto cause=q.cause(id);
                    if(cause==L"usb")return error("disconnected");
                    if(cause==L"locked")return error("locked");
                    if(cause==L"space")return error("no-space");
                    if(cause==L"identity")return error("changed");
                    if(cause==L"destination")return error("wrong-destination");
                    return error("integrity");
                }
            }
            try{trial::remember(device,target,file,a);}
            catch(...){cacheWarning=true;}
            std::cout<<"OK "<<n<<' '<<already<<'\n';
        }
        std::cout<<"DONE "<<cacheWarning<<'\n';
        if(automatic)return 0;
        populate();
    }
    return 0;
}

#ifdef ZV_TRIAL_TEST
#include "fake_phone.h"
#else
// A USB node can exist several seconds before the WPD manager can open
// it. This hint is for status only, never for identifying a saved profile.
static bool portableApplePresent(){
    auto devices=SetupDiGetClassDevsW(&GUID_DEVCLASS_WPD,L"USB",nullptr,DIGCF_PRESENT);
    if(devices==INVALID_HANDLE_VALUE)return false;
    SP_DEVINFO_DATA info{};info.cbSize=sizeof(info);
    bool present=false;
    for(DWORD i=0;SetupDiEnumDeviceInfo(devices,i,&info);++i){
        wchar_t id[512]{};
        if(SetupDiGetDeviceInstanceIdW(devices,&info,id,DWORD(std::size(id)),nullptr) &&
           !_wcsnicmp(id,L"USB\\VID_05AC&",13)){present=true;break;}
    }
    SetupDiDestroyDeviceInfoList(devices);
    return present;
}
#endif
int main(int argc,char** argv) try {
    bool progressive=argc==3 && string(argv[2])=="--gallery";
    bool watch=argc>=2 && string(argv[1])=="--watch";
    bool automatic=watch || (argc>=2 && string(argv[1])=="--auto");
    bool arrival=argc>=2 && string(argv[1])=="--arrival";
    bool setup=argc>=2 && string(argv[1])=="--setup";
    if((argc!=2 && !progressive) || (!automatic && !arrival && !setup && string(argv[1])!="--interactive") ||
       GetFileType(GetStdHandle(STD_INPUT_HANDLE))!=FILE_TYPE_PIPE ||
       GetFileType(GetStdHandle(STD_OUTPUT_HANDLE))!=FILE_TYPE_PIPE)return 3;
    std::cout<<std::unitbuf;
    study::Apartment com;
#ifdef ZV_TRIAL_TEST
    auto interfaceId=fs::exists("different-usb")?L"other-interface":L"test-only-interface";
    if(automatic && !registeredForAuto(interfaceId))return ignored();
    FakePhone phone;
    return interactive(phone,interfaceId,automatic,arrival,progressive);
#else
    auto phones=study::appleDevices();
    if(phones.empty() && (arrival || watch || (!automatic && portableApplePresent()))){
        std::cout<<"WAITUSB\n";
        for(unsigned n=0;n<25 && phones.empty();++n){
            if(progressive && windowGone())return 0;
            Sleep(600);
            phones=study::appleDevices();
        }
        if(phones.empty() && portableApplePresent())return error("not-ready");
    }
    if(automatic && (phones.size()!=1 || !registeredForAuto(phones.front())))return ignored();
    if(phones.empty() && (setup || arrival))return ignored();
    if(phones.empty())return error("missing");
    if(phones.size()!=1)return error("multiple");
    study::Session phone(phones.front(),progressive && !automatic);
    return interactive(phone,phones.front(),automatic,arrival,progressive);
#endif
} catch(study::Failure e){
    if(!std::strcmp(e.stage,"lost-inventory"))return error("lost-inventory");
    if(e.error==HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED) ||
       e.error==static_cast<HRESULT>(0x802a0002))return error("disconnected");
    for(auto stage:{"wrong-device","invalid-selection","setup-required","wrong-destination","no-space"})
        if(!std::strcmp(e.stage,stage))return error(stage);
    if(!std::strcmp(e.stage,"missing-device-identity") || !std::strcmp(e.stage,"not-identifiable-as-iphone"))
        return error("identity");
    if(e.error==E_ACCESSDENIED || e.error==STG_E_ACCESSDENIED || !std::strcmp(e.stage,"open-read-only"))return error("locked");
    return error("reader");
} catch(z::Interruption e){
    if(e==z::Interruption::Disconnected)return error("disconnected");
    if(e==z::Interruption::Locked)return error("locked");
    if(e==z::Interruption::Identity)return error("changed");
    if(e==z::Interruption::Corrupt)return error("integrity");
    return error(e==z::Interruption::DiskFull?"no-space":"wrong-destination");
} catch(...){return error("local");}
