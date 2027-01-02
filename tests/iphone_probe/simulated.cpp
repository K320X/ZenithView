// Driver-free tests. This program never initializes WPD or enumerates USB devices.
#include "sample.h"
#include "../../src/iphone/queue.h"
#include <filesystem>
using namespace study;
namespace {
struct Fake {
    uint64_t size, offset=0;
    bool wrongSeek=false;
    HRESULT error=S_OK;
    ULONG chunk=maxBlock;
    bool zeroAtEnd=false;
    bool changed=false;
    bool wrapAt4GiB=false;
    bool canSeek=true;
    HRESULT Read(void* dst,ULONG ask,ULONG* got){
        if(offset && FAILED(error)) return error;
        auto n=ULONG(std::min<uint64_t>(size-offset,std::min(chunk,ask)));
        auto bytes=static_cast<BYTE*>(dst);
        for(ULONG i=0;i<n;++i){
            auto k=offset+i;
            bytes[i]=BYTE(k*7+(k>>12)+(k>>32)*37);
        }
        if(changed && n && !offset) bytes[0]^=1;
        offset+=n;
        *got=n;
        if(offset==size && n<ask && !zeroAtEnd) return S_FALSE;
        return S_OK;
    }
    HRESULT Seek(LARGE_INTEGER p,DWORD from,ULARGE_INTEGER* got){
        if(!canSeek) return E_NOTIMPL;
        if(p.QuadPart<0 || uint64_t(p.QuadPart)>size || from!=STREAM_SEEK_SET) return E_INVALIDARG;
        got->QuadPart=uint64_t(p.QuadPart);
        offset=wrongSeek ? 1 : got->QuadPart;
        if(wrapAt4GiB) offset=uint32_t(offset);
        return S_OK;
    }
};
template<class F> void expect(const char* stage,F call){
    try { call(); } catch(Failure e){ensure(!std::strcmp(stage,e.stage),"unexpected-failure");return;}
    throw Failure{"unnoticed-error",E_FAIL};
}
inline void noTemps(){
    for(const auto& e:std::filesystem::directory_iterator("."))
        ensure(e.path().extension()!=L".partial","leftover");
}
struct Target {
    Temporary file;
    bool corrupt=false,full=false;
    void write(BYTE* p,ULONG n){
        if(full) throw Failure{"disk-full",HRESULT_FROM_WIN32(ERROR_DISK_FULL)};
        if(corrupt && n){
            p[0]^=1; file.write(p,n); p[0]^=1;
        }else file.write(p,n);
    }
    void verify(uint64_t size,const std::string& digest){file.verify(size,digest);}
};
Verified copy(Fake fake,uint64_t expected,bool corrupt=false,bool full=false) {
    Target target;
    target.corrupt=corrupt;
    target.full=full;
    return pump(fake,target,expected,minBlock);
}
Item fixture(const wchar_t* name,const wchar_t* id,uint64_t size){
    Item x;
    x.name=name; x.id=id; x.puid=id; x.size=size; x.parent=L"folder";
    return x;
}
struct Pages {
    DWORD remaining;
    HRESULT Next(DWORD count,LPWSTR* ids,DWORD* n){
        *n=std::min(count,remaining);
        for(DWORD i=0;i<*n;++i){
            ids[i]=static_cast<LPWSTR>(CoTaskMemAlloc(2*sizeof(wchar_t)));
            if(!ids[i]) return E_OUTOFMEMORY;
            ids[i][0]=L'1'; ids[i][1]=0;
        }
        remaining-=*n;
        return *n<count ? S_FALSE:S_OK;
    }
};
struct Device {
    struct Pointer {
        Fake data;
        Fake* Get(){ return &data; }
        Fake* operator->(){ return &data; }
    };
    Item current;
    bool modified=false,available=true,contentChanged=false;
    bool canSeek=true;
    unsigned opens=0;
    optional<Item> lookup(const wstring& puid) const {
        if(puid!=current.puid) return {};
        return current;
    }
    Scan sampleListing() const { return Scan{{current}}; }
    optional<uint64_t> resourceSize(const Item& x) const { return x.size; }
    Item item(const wstring& id) const {
        ensure(current.id==id,"stale-item");
        auto x=current;
        if(modified) x.modified=42;
        return x;
    }
    Pointer open(const Item& x,DWORD& hint) {
        ++opens;
        ensure(x.id==current.id,"stale-session");
        hint=0;
        Fake stream{*x.size};
        if(!available) stream.error=HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED);
        stream.changed=contentChanged;
        stream.canSeek=canSeek;
        return {stream};
    }
};
// Match the bounded WPD study to the persistent queue. Only a synthetic Device
// is accepted here. The real WPD reader has no entry point into the queue.
namespace backup=zenith::iphone;
struct ProbeSource {
    Device& device;
    Scan initial,now;
    wstring deviceKey() const { return L"synthetic-device"; }
    struct Stream {
        Device& device;
        Item opened;
        Device::Pointer data;
        DWORD read(BYTE* p,DWORD ask){
            ULONG got=0;
            auto hr=data->Read(p,std::min<DWORD>(ask,minBlock),&got);
            if(hr==HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED))throw backup::Interruption::Disconnected;
            if(FAILED(hr))throw backup::Interruption::Retry;
            // A final S_FALSE can include data. Forward it and recheck the
            // binding at EOF. The queue checks both the total and the digest.
            if(!got){
                if(device.current.id!=opened.id)throw backup::Interruption::Identity;
                auto end=device.item(opened.id);
                if(!end.sameMetadata(opened) || end.parent!=opened.parent || end.puid!=opened.puid)
                    throw backup::Interruption::Identity;
            }
            return got;
        }
    };
    Stream open(const backup::Asset& a){
        if(initial.bounded || now.bounded || initial.errors || now.errors)
            throw backup::Interruption::Identity;
        try {
            // The original scan has one known occurrence. Never choose by a
            // recycled object ID or persistent ID on the reconnected phone.
            ensure(initial.files.size()==1 && a.origin==L"resolved-occurrence","fixture-binding");
            Plan plan{initial.files.front(),{}};
            auto candidate=afterReplug(initial,now,plan);
            auto bytes=expectedSize(candidate,device.resourceSize(candidate),sampleLimit);
            ensure(candidate.name==a.name && bytes==uint64_t(a.bytes),"wrong-occurrence");
            DWORD hint=0;
            return {device,candidate,device.open(candidate,hint)};
        }catch(Failure){throw backup::Interruption::Identity;}
    }
};
void queuedReplugTests(){
    namespace fs=std::filesystem;
    auto dir=fs::current_path()/L"queued";
    ensure(fs::create_directory(dir),"synthetic-dir");
    const auto target=backup::directoryId(dir);
    constexpr auto size=2*minBlock+17;
    auto item=fixture(L"sim.MOV",L"old",size);
    auto digest=copy(Fake{size},size).digest;
    backup::Asset asset{L"resolved-occurrence",wstring(digest.begin(),digest.end()),size,item.name,
                        L"2026-01-02",L"",L"",backup::Kind::Video,L"",false};
    Device device{item};
    device.available=false;
    ProbeSource provider{device,Scan{{item}},Scan{{item}}};
    backup::Id id;
    {
        backup::Queue q(L"bridge.db",provider.deviceKey(),dir,target);
        id=q.observe(asset);
        q.request(id,backup::Mode::NewOnly);
        ensure(q.dispatch(provider,1) && q.paused() && q.cause(id)==L"usb" && !q.receipts()
               && fs::is_empty(dir),"no-success-after-disconnect");
    }
    device.current.id=L"new-session";
    device.current.parent=L"other-parent";
    device.current.puid=L"new-puid";
    device.available=true;
    provider.now.files={fixture(L"unrelated.HEIC",item.puid.c_str(),size),device.current};
    {
        backup::Queue q(L"bridge.db",provider.deviceKey(),dir,target);
        ensure(q.paused() && q.observe(asset)==id,"restart-retains-binding");
        q.resumeWaiting();
        ensure(q.dispatch(provider,2) && q.audit(id) && q.confirmations()==1 &&
               device.opens==2 && !q.outstanding(),"verified-reconnected-copy");
        q.request(id,backup::Mode::NewOnly);
        ensure(!q.dispatch(provider,3) && device.opens==2,"no-duplicate-after-replug");
    }
    auto alt=fs::current_path()/L"ambiguous";
    ensure(fs::create_directory(alt),"other-synthetic-dir");
    {
        auto duplicate=device.current;
        duplicate.id=L"another";
        duplicate.puid=item.puid;
        provider.now.files.push_back(duplicate);
        backup::Queue q(L"bridge.db",provider.deviceKey(),alt,backup::directoryId(alt));
        auto uncertain=q.observe(asset);
        q.request(uncertain,backup::Mode::NewOnly);
        ensure(q.dispatch(provider,4) && q.cause(uncertain)==L"identity" && q.state(uncertain)==L"review" &&
               q.outstanding()==1 && !q.receipts() && device.opens==2 && fs::is_empty(alt),
               "no-guess-on-ambiguous-replug");
    }
    std::cout<<"OK simulated WPD to queue, disconnect, cold restart, ID reuse, single receipt and ambiguous hold\n";
}
void familyTests(){
    const std::filesystem::path path=L"family.sqlite3";
    ensure(!std::filesystem::exists(path),"test-db-exists");
    const wstring a=L"synthetic-interface-A",b=L"synthetic-interface-B";
    const wstring keyA=L"synthetic-device-A",keyB=L"synthetic-device-B";
    int idA=0,idB=0;
    {
        Profiles profiles(path,true);
        idA=profiles.add(keyA,a,L"",L"iPhone");
        idB=profiles.add(keyB,b,L"iPhone",L"");
        ensure(idA!=idB && profiles.list().size()==2,"distinct-devices");
        ensure(profiles.byId(idA).name==profiles.byId(idB).name,"aliases-may-coincide");
        expect("profile-conflict-or-disk",[&]{profiles.add(keyA,L"third-interface",L"",L"");});
        expect("profile-conflict-or-disk",[&]{profiles.add(L"third-phone",b,L"",L"");});
        expect("missing-device-identity",[&]{profiles.add(L"",a,L"X",L"");});
        expect("empty-profile-label",[&]{profiles.rename(idA,L"  ");});
        expect("alias-control-character",[&]{profiles.rename(idA,L"name\nsecond line");});
        expect("profile-not-found",[&]{profiles.rename(999,L"Unknown");});
        profiles.rename(idA,L"  Tel\u00e9fono A  ");
        profiles.rename(idB,L"Familiar B");
        auto noName=profiles.add(L"synthetic-device-C",L"synthetic-interface-C",L"",L"");
        ensure(profiles.byId(noName).name==L"iPhone","unknown-device-name");
        profiles.rename(noName,L"Nuevo");
        ensure(profiles.byId(noName).name==L"Nuevo","renamed-unknown-device");
    }
    {
        Profiles profiles(path,false);
        const auto first=profiles.byId(idA),second=profiles.byId(idB);
        ensure(first.name==L"Tel\u00e9fono A" && second.name==L"Familiar B","profile-persistence");
        ensure(first.match({b,a})==a && second.match({a,b})==b,"device-order");
        first.verify(keyA);
        second.verify(keyB);
        expect("profile-device-mismatch",[&]{first.verify(keyB);});
        expect("profile-not-connected",[&]{second.match({a});});
        expect("profile-ambiguous",[&]{first.match({a,a});});
        ensure(first.device!=second.device && first.adapter!=second.adapter,"profile-fingerprints");
        expect("profile-not-found",[&]{profiles.byId(999);});
    }
    std::cout<<"OK two profiles, identical labels, Unicode rename, reopen, reverse order, absent or mismatched phone\n";
}
// Drive the same traversal used by a Windows WPD session. No USB calls.
struct InventoryPhone {
    wstring serial=L"inventory-device";
    enum Fault { ShortPage, BusyFolder, BusyObject, Moved, Missing, Gone, Lost, Switched, Denied } fault;
    unsigned passes=0,renewals=0,reads=0;
    bool enumerating=false;
    unsigned offers=0;
    explicit InventoryPhone(Fault f):fault(f){}
    wstring currentSerial()const{return fault==Switched?L"replacement":serial;}
    void recoverInventory(){++renewals;}
    template<class Pulse>
    vector<wstring> childIds(const wstring& dir,Pulse pulse){
        ensure(!enumerating,"overlapping-enumerations");
        struct Guard { bool& active; ~Guard(){active=false;} } guard{enumerating};
        enumerating=true;
        if(dir==WPD_DEVICE_OBJECT_ID)return {L"store"};
        if(dir==L"store")return {L"folder"};
        ++passes;
        if(fault==Denied)throw Failure{"next-batch",E_ACCESSDENIED};
        unsigned count=(fault==ShortPage && passes==1) || (fault==Gone && passes==2)?498:521;
        vector<wstring> ids;
        for(unsigned i=0;i<count;++i){
            if((fault==BusyFolder || fault==Switched) && i==498 && passes==1)
                throw Failure{"next-batch",HRESULT_FROM_WIN32(ERROR_BUSY)};
            if(i%8==0)pulse();
            ids.push_back(std::to_wstring(i));
        }
        return ids;
    }
    Item item(const wstring& id){
        Item x;
        x.id=id;x.name=id;
        if(id==L"store"){
            x.parent=WPD_DEVICE_OBJECT_ID;x.type=WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT;
            x.category=WPD_FUNCTIONAL_CATEGORY_STORAGE;
        }else if(id==L"folder"){
            x.parent=L"virtual-dcim";x.type=WPD_CONTENT_TYPE_FOLDER;
        }else{
            ++reads;
            if(fault==Lost || (id==L"498" && (fault==Missing || (fault==BusyObject && !renewals))))
                throw Failure{"object-properties",E_FAIL};
            x.parent=fault==Moved && id==L"498"?L"unexpected":L"folder";
            x.name+=L".JPG";x.size=1024;
        }
        return x;
    }
};
void inventoryTests(){
    auto enumerate=[](InventoryPhone& phone){
        size_t last=0;
        return fullInventory(phone,[&](const Scan& view){
            ensure(last<=view.files.size(),"count-regressed");last=view.files.size();
        },[&](const Scan& view){
            ensure(!phone.enumerating,"gallery-turn-during-enumeration");
            if(!view.files.empty())++phone.offers;
        });
    };
    for(auto fault:{InventoryPhone::ShortPage,InventoryPhone::BusyFolder,InventoryPhone::BusyObject}){
        InventoryPhone p(fault);
        auto s=enumerate(p);
        InventoryPhone baseline(fault);
        auto reference=fullInventory(baseline,[](const Scan&){});
        ensure(p.offers>=521 && reference.folders==s.folders && reference.errors==s.errors &&
            reference.retries==s.retries && reference.files.size()==s.files.size(),"safe-gallery-turns");
        for(size_t i=0;i<s.files.size();++i)
            ensure(reference.files[i].id==s.files[i].id && s.files[i].sameMetadata(reference.files[i]),"listing-order");
        std::set<wstring> ids;
        for(auto& x:s.files)ids.insert(x.id);
        ensure(!s.errors && ids.size()==521 && s.files.size()==521 && s.folders==3 &&
            p.renewals==(fault==InventoryPhone::ShortPage?0u:1u) &&
            p.reads==(fault==InventoryPhone::BusyObject?522u:521u),"inventory-recovery");
    }
    for(auto fault:{InventoryPhone::Missing,InventoryPhone::Moved,InventoryPhone::Gone}){
        InventoryPhone p(fault);auto s=enumerate(p);
        ensure(s.errors==1 && s.files.size()==(fault==InventoryPhone::Gone?521u:520u),"incomplete-inventory");
    }
    InventoryPhone lost(InventoryPhone::Lost),other(InventoryPhone::Switched),denied(InventoryPhone::Denied);
    expect("lost-inventory",[&]{enumerate(lost);});
    expect("wrong-device",[&]{enumerate(other);});
    expect("next-batch",[&]{enumerate(denied);});
    ensure(lost.reads<=6 && !other.reads && !denied.renewals,"stop-unsafe-session");
    std::cout<<"OK inventory: 498 to 521, short page, busy folder and item, moved, missing, switched and lost device, safe gallery checkpoints and matching rows\n";
}
void sessionTests(){
    inventoryTests();
    Pages pages{65};
    unsigned visited=0;
    forEachId(pages,[&](LPCWSTR){++visited; return true;});
    ensure(visited==65,"missed-final-page");
    Pages stopped{10000};
    visited=0;
    forEachId(stopped,[&](LPCWSTR){return ++visited<64;});
    ensure(visited==64 && stopped.remaining==9936,"excess-pages");
    std::cout<<"OK final ID in partial page, bounded metadata enumeration\n";
    Device device{fixture(L"test.MOV",L"1",2*minBlock+17)};
    Scan initial{{device.current}};
    Plan plan{device.current,{}};
    verifyOne(device,device.current,plan,sampleLimit);
    device.current.id=L"2";
    optional<Scan> fallback;
    Item second=resolve(device,initial,fallback,plan);
    ensure(second.id==L"2" && !fallback,"persistent-resolution");
    verifyOne(device,second,plan,sampleLimit);
    interrupt(device,second,[&]{device.available=false;});
    noTemps();
    expect("usb-read",[&]{verifyOne(device,second,plan,sampleLimit);});
    device.available=true;
    device.current.id=L"3";
    device.current.puid=L"replacement";
    Item third=resolve(device,initial,fallback,plan);
    ensure(third.id==L"3" && fallback.has_value(),"rescan-required");
    device.contentChanged=true;
    expect("changed-source-hash",[&]{verifyOne(device,third,plan,sampleLimit);});
    device.contentChanged=false;
    device.modified=true;
    expect("source-changed",[&]{verifyOne(device,third,plan,sampleLimit);});
    device.modified=false;
    verifyOne(device,third,plan,sampleLimit);
    ensure(plan.confirmations==3 && plan.resolved==1 && plan.stable==2 && plan.seekable==3,"session-counts");
    device.canSeek=false;
    auto opens=device.opens;
    Plan sequential{third,{}};
    verifyOne(device,third,sequential,sampleLimit);
    ensure(device.opens==opens+1 && sequential.confirmations==1 && sequential.seekable==0,
           "seek-must-not-open-another-MTP-stream");
    noTemps();
    std::cout<<"OK simulated sessions, PUID resolution/rescan, interrupted retry, edited bytes and version guarded\n";
}
void cableTests(){
    // Reproduce three WPD objects, with stable IDs for warm reopen and
    // both IDs changing when the same phone is physically reconnected.
    const Scan before{{fixture(L"A.HEIC",L"1",minBlock+3),
                       fixture(L"B.MOV",L"2",2*minBlock+17),
                       fixture(L"C.JPG",L"3",minBlock+9)}};
    Scan fresh=before;
    for(size_t i=0;i<fresh.files.size();++i){
        auto& item=fresh.files[i];
        item.parent=L"other-parent";
        item.id=L"session-"+std::to_wstring(i);
        item.puid=L"replacement-"+std::to_wstring(i);
    }
    std::reverse(fresh.files.begin(),fresh.files.end());
    for(const auto& item:before.files){
        Device device{item};
        device.canSeek=false;
        Plan plan{item,{}};
        verifyOne(device,item,plan,sampleLimit);
        optional<Scan> fallback;
        auto second=resolve(device,before,fallback,plan);
        verifyOne(device,second,plan,sampleLimit);
        if(item.video()) interrupt(device,second,[&]{device.available=false;});
        const Item next=afterReplug(before,fresh,plan);
        ensure(next.id!=item.id && next.puid!=item.puid && next.name==item.name,"new-both-ids");
        device.current=next;
        device.available=true;
        verifyOne(device,next,plan,sampleLimit);
        ensure(plan.confirmations==3 && plan.resolved==1 && plan.relisted==0 &&
               plan.stable==2 && !plan.seekable,"physical-replug-pattern");
    }

    Plan plan{before.files[1],{}};
    Device device{plan.first};
    verifyOne(device,plan.first,plan,sampleLimit);
    auto recycled=fresh;
    recycled.files[0].puid=plan.first.puid;
    auto match=afterReplug(before,recycled,plan);
    ensure(match.video() && !plan.relisted,"unrelated-reused-puid");
    device.current=match;
    device.contentChanged=true;
    expect("changed-source-hash",[&]{verifyOne(device,match,plan,sampleLimit);});
    ensure(plan.confirmations==1,"wrong-bytes-counted");

    // Two objects look the same, and only one has the old identifier. Neither is safe to select.
    auto duplicate=match;
    duplicate.id=L"other";
    duplicate.puid=plan.first.puid;
    auto ambiguous=fresh;
    ambiguous.files.push_back(duplicate);
    expect("ambiguous-after-reconnect",[&]{afterReplug(before,ambiguous,plan);});
    auto initial=before;
    initial.files.push_back(match);
    expect("ambiguous-before-reconnect",[&]{afterReplug(initial,fresh,plan);});
    expect("reconnect-access-or-listing",[&]{afterReplug(before,Scan{},plan);});
    noTemps();
    std::cout<<"OK physical replug pattern, cold PUID churn/reuse, ambiguity and changed content\n";
}
void tests(){
    constexpr uint64_t n=3*minBlock+17;
    auto good=copy(Fake{n},n);
    ensure(good.bytes==n,"last-packet-size");
    Fake fragmented{n};
    fragmented.chunk=311;
    fragmented.zeroAtEnd=true;
    ensure(copy(fragmented,n).digest==good.digest,"fragmented");
    auto exactly=copy(Fake{minBlock},minBlock);
    ensure(exactly.bytes==minBlock,"exact-block");
    std::cout<<"OK last 17 bytes S_FALSE, exact block, fragmented reads and S_OK zero\n";
    expect("premature-eof",[&]{copy(Fake{n-1},n);});
    expect("excess-or-invalid-read",[&]{copy(Fake{n+1},n);});
    expect("disk-hash",[&]{copy(Fake{n},n,true);});
    expect("disk-full",[&]{copy(Fake{n},n,false,true);});
    for(auto error:{HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED),E_ACCESSDENIED,HRESULT_FROM_WIN32(ERROR_CANCELLED)}){
        Fake interrupted{n};
        interrupted.error=error;
        expect("usb-read",[&]{copy(interrupted,n);});
        noTemps();
        ensure(copy(Fake{n},n).digest==good.digest,"recovery");
    }
    std::cout<<"OK short/overlong source, changed disk bytes, disk full, unplug/denied/cancel and retry\n";
    Fake seek{n};
    checkSeeking(seek,good);
    seek.wrongSeek=true;
    expect("seek-mismatch",[&]{checkSeeking(seek,good);});
    auto stripes=positions(boundary+17);
    ensure(stripes.back().pos==boundary && stripes.back().size==17,"4-GiB-position");
    std::cout<<"OK seek/backseek, false seek detected, 64-bit boundary\n";
    auto still=fixture(L"IMG_01.HEIC",L"1",20);
    auto mov=fixture(L"IMG_01.MOV",L"2",30);
    auto another=fixture(L"IMG_02.PNG",L"3",20);
    auto edit=fixture(L"IMG_01.AAE",L"4",9);
    auto big=fixture(L"IMG_03.MOV",L"5",boundary+17);
    auto unknown=fixture(L"unknown.MOV",L"6",0);
    unknown.size.reset();
    Scan s{{mov,edit,another,still,big,unknown}};
    auto picks=select(s,false);
    ensure(picks.size()==4 && picks[0].first.image() && picks[1].first.video(),"pair");
    ensure(select(s,true).size()==1 && select(s,true)[0].first.id==big.id,"large-separate");
    expect("conflicting-lengths",[&]{expectedSize(still,19,sampleLimit);});
    expect("unknown-or-unsafe-length",[&]{expectedSize(unknown,0,sampleLimit);});
    expect("unknown-or-unsafe-length",[&]{expectedSize(big,big.size,sampleLimit);});
    auto other=still; other.id=L"new-session";
    Scan refreshed{{other}};
    auto match=uniqueCandidate(refreshed,still);
    ensure(match && match->id==other.id,"changed-session-id");
    Plan after{still,{}};
    ensure(afterReplug(Scan{{still}},refreshed,after).id==other.id && after.relisted==1,"replug-relist");
    refreshed.files.push_back(still);
    ensure(!uniqueCandidate(refreshed,still) && !uniquePuid(refreshed,still),"ambiguous-identity");
    expect("ambiguous-after-reconnect",[&]{afterReplug(Scan{{still}},refreshed,after);});
    auto edited=still; edited.modified=1;
    ensure(!edited.sameMetadata(still),"edit");
    Scan overBudget;
    for(unsigned i=0;i<64;i++){
        auto v=mov; v.id=std::to_wstring(i); v.size=sampleLimit;
        overBudget.files.push_back(v);
    }
    overBudget.files.push_back(still);
    auto budget=select(overBudget,false);
    ensure(budget.size()==1 && budget[0].first.id==still.id,"bounded");
    ensure(select(Scan{},false).empty(),"empty-not-complete");
    noTemps();
    std::cout<<"OK selection cap, missing/conflicting sizes, changed ID, changed version, duplicate identity, no partials\n";
}
}
int main(int argc,char** argv) try {
    namespace fs=std::filesystem;
    ensure(fs::current_path().filename().wstring().starts_with(L"zv-phone-") &&
           fs::is_regular_file("temporary-only.marker"),"run-test-script");
    ensure(argc==2,"mode-required");
    if(std::string(argv[1])=="simulatelarge"){
        // Use the real transfer loop, storage and verifier, replacing only the USB stream.
        constexpr uint64_t bytes=boundary+17;
        Fake source{bytes};
        auto reference=[&]{
            Temporary target;
            return pump(source,target,bytes,maxBlock);
        }();
        ensure(reference.bytes==bytes,"large-total");
        checkSeeking(source,reference);
        source.wrapAt4GiB=true;
        expect("seek-mismatch",[&]{checkSeeking(source,reference);});
        noTemps();
        std::cout<<"OK synthetic 4 GiB + 17 bytes, SHA-256 disk reread, seek both sides, 32-bit wrap rejected\n";
        return 0;
    }
    ensure(std::string(argv[1])=="simulate","invalid-test-mode");
    tests();
    sessionTests();
    cableTests();
    queuedReplugTests();
    familyTests();
    return 0;
} catch(Failure e){ report(e); return 1; }
  catch(...){ std::cerr<<"unexpected test failure\n"; return 1; }
