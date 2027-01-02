// Driver-free integration tests. No real device, profile, or library is opened.
#include "../src/iphone/history.h"
#include <iostream>
#include <fstream>
#include <cstdlib>
#include <map>
#include <psapi.h>
using namespace zenith::iphone;
namespace {
const Text A=L"test-device-a",B=L"test-device-b";
struct Synthetic {
    struct Data {
        unsigned seed;
        Id size;
        unsigned session;
    };
    enum Fault { None, Disconnect, WrongBytes, EarlyEnd, Overrun, Full, Stall, Pause, Locked, Trust };
    std::map<Text,Data> files;
    Text faultKey;
    Fault fault=None;
    int opened=0;
    Text device=A;
    const Text& deviceKey()const{return device;}
    bool deny=false;
    static void generate(BYTE* p,DWORD n,unsigned seed,Id offset) {
        for(DWORD j=0;j<n;++j){
            auto pos=offset+j;
            p[j]=BYTE(seed*13+pos*29+(pos>>17)+(pos>>32));
        }
    }
    Asset make(int index,Id size=513,unsigned variation=0){
        Text key=std::to_wstring(index);
        auto seed=unsigned(index)+variation;
        files[key]={seed,size,42u+unsigned(index)};
        Sha hash;
        std::vector<BYTE> bytes(size_t(std::min<Id>(size,blockSize)));
        for(Id pos=0;pos<size;){
            auto n=DWORD(std::min<Id>(size-pos,blockSize));
            generate(bytes.data(),n,seed,pos);hash.add(bytes.data(),n);pos+=n;
        }
        return {key,finish(hash),size,L"IMG_"+key+L".HEIC",L"2026-12-31",L"Dubái",
                L"Cámara trasera",Kind::Photo,L"",false};
    }
    struct Stream {
        Data file;
        Fault fault;
        Id offset=0;
        DWORD read(BYTE* data,DWORD ask){
            if(offset>0){
                if(fault==Disconnect)throw Interruption::Disconnected;
                if(fault==Locked)throw Interruption::Locked;
                if(fault==Trust)throw Interruption::Trust;
                if(fault==Pause)throw Interruption::Paused;
                if(fault==Full)throw Interruption::DiskFull;
                if(fault==Stall)throw Interruption::Retry;
                if(fault==EarlyEnd)return 0;
            }
            if(fault==Overrun&&offset==file.size)return ask+1;
            DWORD n=DWORD(std::min<Id>({file.size-offset,ask,113*1024}));
            generate(data,n,file.seed,offset);
            if(fault==WrongBytes && offset==0 && n)data[0]^=1;
            offset+=n;return n;
        }
    };
    Stream open(const Asset& a){
        require(!deny,"unexpected reread");
        ++opened;
        return {files.at(a.origin),a.origin==faultKey?fault:None};
    }
};
fs::path scratch(const Text& name){
    auto p=fs::current_path()/name;
    fs::create_directory(p);
    return p;
}
void drain(Queue& q,Synthetic& source,Id now=1){
    for(int i=0;i<500;i++) if(!q.dispatch(source,now))return;
    throw std::runtime_error("dispatch loop");
}
template<class F> void reject(F fn) {
    try{fn();}
    catch(const std::runtime_error&){return;}
    catch(Interruption){return;}
    throw std::runtime_error("expected rejection");
}
Id countFiles(const fs::path& dir){
    Id n=0;
    for(const auto& item:fs::recursive_directory_iterator(dir)){
        if(item.is_regular_file()){
            require(item.path().extension()!=L".partial","unexpected partial");
            n++;
        }
    }
    return n;
}
void incremental(){
    auto dest=scratch(L"incremental");
    auto target=directoryId(dest);
    Synthetic src;
    std::vector<Id> keys;
    {
        Queue q(L"runs.db",A,dest,target);
        for(int i=0;i<100;i++){
            Id id=q.observe(src.make(i,1000+i));
            keys.push_back(id);
            q.request(id,Mode::NewOnly);
        }
        drain(q,src);
        require(q.receipts()==100 && src.opened==100 && !q.outstanding(),"first copy");
        for(int i=0;i<20;i++)require(fs::remove(dest/q.asset(keys[i]).name),"fixture deletion");
    }
    {
        Queue q(L"runs.db",A,dest,target);
        src.opened=0;
        for(int i=104;i>=0;i--){
            auto a=src.make(i,1000+i);
            src.files.at(a.origin).session=7000-i;
            Id id=q.observe(a);
            if(i<100)require(keys[i]==id,"changed session");
            q.request(id,Mode::NewOnly);
        }
        drain(q,src);
        require(src.opened==5 && countFiles(dest)==85 && q.receipts()==105,"100/20/5");
        Filter historical;historical.status=Status::Historical;
        Filter saved;saved.status=Status::Saved;
        require(q.page(historical,128).size()==100 && q.page(saved).size()==5,"presence is per session");
        saved.month=L"2027-01";require(q.page(saved).empty(),"month filter");
        saved.month=L"2026-12";require(q.page(saved).size()==5,"month match");
        for(auto id:keys){q.request(id,Mode::NewOnly);q.audit(id);}
        drain(q,src);
        require(src.opened==5,"unexpected recopy");
        Filter missing;missing.status=Status::Missing;
        auto list=q.page(missing);
        require(list.size()==20,"missing count");
        for(const auto& f:list)q.request(f.id,Mode::RecoverMissing);
        drain(q,src);
        require(src.opened==25 && q.receipts()==105 && q.confirmations()==125 && countFiles(dest)==105 &&
                q.page(missing).empty(),"recover only missing");
        for(auto id:keys)q.request(id,Mode::RecoverMissing);
        require(!q.dispatch(src,1),"repeat restore");
        Filter f;f.status=Status::Saved;f.sort=Sort::Size;f.kind=Kind::Photo;
        f.place=L"Dubái";f.source=L"Cámara trasera";
        require(q.page(f,10,10).front().bytes==1094 && q.page(f,256).size()==105,"paged sort");
        f.sort=Sort::Name;f.descending=false;
        require(q.page(f,5).front().name==L"IMG_0.HEIC","name sort");
        f.place=L"elsewhere";require(q.page(f).empty(),"place");
        reject([&]{q.page(f,9999);});
        q.invalidateDestination();
        require(q.page(historical,128).size()==105 && q.page(missing).empty(),"unknown is not absent");
    }
    {
        Queue q(L"runs.db",B,dest,target);
        require(!q.receipts() && q.page().empty(),"phone separation");
        reject([&]{q.request(keys[0],Mode::Selection);});
    }
    auto second=scratch(L"separate");
    reject([&]{Queue q(L"runs.db",A,second,target);});
    Queue other(L"runs.db",A,second,directoryId(second));
    require(!other.receipts() && other.page().empty(),"target separation");
    std::cout<<"100/20/5 imports=5 repeat=0 missing=20 restored=20 repeat=0 profiles=separate\n";
}
void faults(){
    auto dest=scratch(L"interruptions");
    Text target=directoryId(dest);
    Synthetic src;
    auto first=src.make(301,2*blockSize+13);
    auto second=src.make(302);
    Id a,b;
    {
        Queue q(L"runs.db",A,dest,target);
        a=q.observe(first);b=q.observe(second);
        q.request(a,Mode::NewOnly);q.request(b,Mode::NewOnly);
        src.faultKey=first.origin;src.fault=Synthetic::Disconnect;
        drain(q,src);require(q.paused() && q.outstanding()==2 && !q.receipts(),"disconnect");
        require(!countFiles(dest),"incomplete final");
    }
    {
        Queue q(L"runs.db",A,dest,target);
        require(q.paused() && !q.dispatch(src,1),"pause survived restart");
        src.device=B;q.resumeWaiting();
        const auto initial=src.opened;
        drain(q,src);
        require(q.paused() && src.opened==initial && !q.receipts(),"never open another phone");
        src.device=A;
        for(auto reason:{Synthetic::Full,Synthetic::Pause,Synthetic::Locked,Synthetic::Trust}){
            src.fault=reason;q.resumeWaiting();drain(q,src);
            require(q.paused() && !q.receipts() && !countFiles(dest),"failed wait");
            require(q.cause(a)==(reason==Synthetic::Full?L"space":reason==Synthetic::Locked?L"locked":
                                 reason==Synthetic::Trust?L"trust":L"paused"),"reason for waiting");
        }
        q.resumeWaiting();src.fault=Synthetic::Stall;
        drain(q,src);
        require(q.receipts()==1 && q.state(b)==L"done" && q.state(a)==L"retry","bypass faulty file");
        require(!q.dispatch(src,2),"premature retry");
        src.fault=Synthetic::EarlyEnd;drain(q,src,3);
        src.fault=Synthetic::Overrun;drain(q,src,13);
        src.fault=Synthetic::WrongBytes;drain(q,src,73);
        require(q.state(a)==L"failed" && q.receipts()==1 && q.outstanding()==1,"bounded retries");
        require(!q.dispatch(src,900),"retry storm");
        src.fault=Synthetic::None;q.retryFailed();drain(q,src,910);
        require(q.receipts()==2 && !q.outstanding() && countFiles(dest)==2,"manual retry");
        auto edited=src.make(301,first.bytes,1);
        auto id=q.observe(edited);
        require(id!=a,"new version");
        q.request(id,Mode::NewOnly);drain(q,src);
        require(q.receipts()==3 && countFiles(dest)==3 && q.audit(a)&&q.audit(id),"two versions");
        edited.ambiguous=true;
        require(q.observe(edited)==id,"review key");
        Filter review;review.status=Status::Review;
        require(q.page(review).size()==1 && q.outstanding()==1,"ambiguous not hidden");
    }
    std::cout<<"disconnect pause restart no-space short long mismatch retries=bounded versions=preserved\n";
}
void swappedDirectory(){
    auto dest=scratch(L"replaceable");
    auto away=fs::current_path()/L"temporarily-offline";
    auto target=directoryId(dest);
    Synthetic src;
    Queue q(L"runs.db",A,dest,target);
    auto first=q.observe(src.make(411)),second=q.observe(src.make(412));
    q.request(first,Mode::NewOnly);drain(q,src);
    q.request(second,Mode::NewOnly);
    fs::rename(dest,away);
    reject([&]{q.audit(first);});
    Filter historical;historical.status=Status::Historical;
    Filter missing;missing.status=Status::Missing;
    require(q.page(historical).size()==1 && q.page(missing).empty(),"lost destination is not empty");
    require(fs::create_directory(dest),"replacement");
    drain(q,src);
    require(q.paused() && q.cause(second)==L"destination" && src.opened==1 &&
            !countFiles(dest) && countFiles(away)==1,"replacement directory receives nothing");
    reject([&]{q.resumeWaiting();});
    fs::rename(dest,fs::current_path()/L"unrelated-destination");
    fs::rename(away,dest);
    q.resumeWaiting();drain(q,src);
    require(q.receipts()==2 && src.opened==2 && q.audit(first) && q.audit(second),
            "return of bound destination");
    std::cout<<"locked/trust/paused distinguished, replacement directory refused, original restored\n";
}
void organize(){
    auto dest=scratch(L"folders");
    Synthetic src;
    Queue q(L"runs.db",A,dest,directoryId(dest));
    Layout layout{L"Viajes",{Level::Year,Level::Place,Level::Type}};
    Asset photo=src.make(500);
    photo.name=L"niño 夏.HEIC";photo.pairKey=L"pair-1";
    Asset movie=src.make(501);movie.name=L"niño 夏.MOV";movie.kind=Kind::Video;movie.pairKey=photo.pairKey;
    auto first=q.observe(photo);
    require(q.livePhoto(photo.pairKey)==PairStatus::Incomplete,"orphan photo");
    auto second=q.observe(movie);
    require(q.livePhoto(photo.pairKey)==PairStatus::Pending,"unverified pair");
    q.request(first,Mode::Selection,layout);q.request(second,Mode::Selection,layout);drain(q,src);
    auto place=dest/L"Viajes"/L"2026"/L"Dubái"/L"Live Photos";
    require(present(place/photo.name)&&present(place/movie.name),"pair layout");
    require(q.livePhoto(photo.pairKey)==PairStatus::Verified,"verified pair");
    Filter f;f.paired=true;
    require(q.page(f).size()==2,"group");
    f.kind=Kind::Video;require(q.page(f).size()==1,"video");
    photo.captured=L"2026-02-31";photo.place=L"";
    require(layout.relative(photo)==fs::path(L"Viajes")/L"Sin fecha"/L"Sin ubicación"/L"Live Photos"/photo.name,
            "metadata fallback");
    for(auto invalid:{L"..",L"con.jpg",L"COM1",L"..\\foo",L"file:extra",L"NUL .txt",L"dir.",L"/root"}){
        layout.folder=invalid;reject([&]{layout.relative(photo);});
    }
    auto dup=src.make(502);dup.name=movie.name;
    layout.folder=L"Viajes";dup.pairKey=L"pair-2";
    auto id=q.observe(dup);q.request(id,Mode::Selection,layout);drain(q,src);
    require(countFiles(dest)==3 && q.audit(second) && q.audit(id),"name collision");
    auto changed=place/movie.name;
    {std::fstream out(changed,std::ios::binary|std::ios::out|std::ios::in);out.put('X');}
    reject([&]{q.audit(second);});
    require(q.state(second)==L"review" && q.livePhoto(photo.pairKey)==PairStatus::Review,
            "modified component is not a verified pair");
    q.request(second,Mode::RecoverMissing);
    require(!q.dispatch(src,1),"altered component is not missing");
    q.request(second,Mode::Selection);drain(q,src);
    require(countFiles(dest)==4 && q.audit(second) && q.confirmations()==4 &&
            std::ifstream(changed,std::ios::binary).get()=='X',"reimport preserves local edits");
    auto late=src.make(503);
    auto third=q.observe(late);
    q.request(third,Mode::NewOnly);
    {std::ofstream other(dest/late.name,std::ios::binary);other<<"keep";}
    drain(q,src);
    require(fs::file_size(dest/late.name)==4 && q.audit(third) && countFiles(dest)==6,
            "destination appeared after reservation");
    std::cout<<"organization unicode filters paired-components collisions invalid-paths=ok\n";
}
void crash(int point,bool resume){
    auto leaf=L"cut-"+std::to_wstring(point);
    auto dest=scratch(leaf);
    Synthetic src;
    Queue q(leaf+L".db",A,dest,directoryId(dest));
    auto id=q.observe(src.make(800,2*blockSize+29));
    if(!resume){
        q.request(id,Mode::NewOnly);
        q.dispatch(src,1,[&](Step s){if(int(s)==point)std::_Exit(84);});
        throw std::runtime_error("missing cut");
    }
    src.deny=point!=int(Step::FirstBlock);
    drain(q,src);
    require(q.receipts()==1 && q.confirmations()==1 && !q.outstanding() &&
            q.audit(id) && countFiles(dest)==1,"cut recovery");
    require(src.opened==(src.deny?0:1),"unexpected source attempts");
    std::cout<<"recovered cut="<<point<<" receipts=1 copies=1 source_rereads="<<src.opened<<"\n";
}
void controls(){
    auto dest=scratch(L"control");
    Text target=directoryId(dest);
    Synthetic src;
    auto a=src.make(601),b=src.make(602);
    {
        Queue q(L"runs.db",A,dest,target);
        q.request(q.observe(a),Mode::NewOnly);
        q.request(q.observe(b),Mode::NewOnly);
        require(q.dispatch(src,1),"first dispatch");
        q.cancelPending();
        require(q.receipts()==1 && !q.dispatch(src,2),"safe cancel");
    }
    {
        Queue q(L"runs.db",A,dest,target);
        auto id=q.observe(b);
        q.request(id,Mode::NewOnly);
        require(!q.dispatch(src,3) && q.outstanding()==1,"cancelled stays out of automatic import");
        Filter excluded;excluded.status=Status::Excluded;
        q.request(id,Mode::Full);
        require(!q.dispatch(src,3) && q.page(excluded).size()==1,"full respects cancellation");
        q.request(id,Mode::Selection);drain(q,src);
        require(q.receipts()==2 && !q.outstanding() && countFiles(dest)==2,"explicit re-selection");
    }
    std::cout<<"cancel keeps receipts; explicit selection resumes cancelled item\n";
}
void snapshots(){
    auto dest=scratch(L"snapshot-dest");
    Text target=directoryId(dest);
    auto archive=fs::current_path()/L"historial-ñ.zvhistory";
    Synthetic src;
    auto a=src.make(955),b=src.make(956),c=src.make(957);
    {
        Queue q(L"snapshot-live.db",A,dest,target);
        auto first=q.observe(a);
        q.request(first,Mode::NewOnly);drain(q,src);
        require(fs::remove(dest/a.name),"remove synthetic copy");
        q.request(first,Mode::RecoverMissing);drain(q,src);
        q.request(q.observe(b),Mode::NewOnly);drain(q,src);
        q.request(q.observe(c),Mode::NewOnly);q.cancelPending();
        q.request(q.observe(src.make(958)),Mode::NewOnly);
        History::save(q,archive);
        reject([&]{History::save(q,archive);});
        require(q.receipts()==2 && q.confirmations()==3 && q.outstanding()==2,"unchanged live catalog");
        require(fs::remove(dest/b.name),"removed after export");
    }
    {
        Queue wrong(L"snapshot-restored.db",B,dest,target);
        reject([&]{History::restore(archive,wrong);});
        require(wrong.page().empty(),"restore phone mismatch");
    }
    {
        Queue q(L"snapshot-restored.db",A,dest,target);
        History::restore(archive,q);
        Filter old;old.status=Status::Historical;
        Filter skipped;skipped.status=Status::Excluded;
        require(q.paused() && q.page().size()==3 && q.page(old).size()==2 &&
                q.page(skipped).size()==1 && q.confirmations()==3,"restore historical facts only");
        reject([&]{History::restore(archive,q);});
        q.resumeWaiting();
        src.deny=true;
        for(const auto& item:{a,b,c})q.request(q.observe(item),Mode::NewOnly);
        require(!q.dispatch(src,1) && q.audit(q.observe(a)) && !q.audit(q.observe(b)),
                "relink without recopying or trusting presence");
    }
    {
        Queue q(L"snapshot-reject.db",A,dest,target);
        auto bad=fs::current_path()/L"bad.db";
        fs::copy_file(archive,bad);
        {
            Database test(bad);
            test.sql("UPDATE receipts SET relative='../unsafe' WHERE asset=2;"
                     "UPDATE events SET relative='../unsafe' WHERE asset=2;");
        }
        reject([&]{History::restore(bad,q);});
        require(q.page().empty() && !q.receipts() && !q.confirmations(),"roll back invalid second path");
        fs::resize_file(bad,257);
        reject([&]{History::restore(bad,q);});
        require(q.page().empty(),"reject truncated snapshot");
        History::restore(archive,q);
        require(q.confirmations()==3,"intact archive is still usable");
    }
    std::cout<<"snapshot verified, isolated restore, no active jobs or stale presence, invalid inputs rejected\n";
}
void catalogScale(){
    Catalog c(L"catalog-engine.db",A,L"synthetic-destination");
    Synthetic src;
    // Independent occurrences of identical bytes are intentional.
    auto item=src.make(703);
    auto invalid=item;invalid.name=L"bad:name";
    std::array<Asset,2> bad{item,invalid};
    reject([&]{c.observePage(bad);});
    require(c.page().empty(),"transactional enumeration");
    std::vector<Asset> batch;
    for(int n=0;n<100000;n++){
        item.origin=std::to_wstring(n);
        item.name=L"IMG_"+std::to_wstring(n%10000)+L".HEIC";
        batch.push_back(item);
        if(batch.size()==256 || n==99999){c.observePage(batch);batch.clear();}
    }
    Filter f;
    auto page=c.page(f,64,99970);
    require(page.size()==30 && c.page(f,1,100000).empty(),"large catalog pages");
    std::cout<<"catalog=100000 identical payloads, unique occurrences, pages<=256, rollback=ok\n";
}
void large(){
    auto dest=scratch(L"large-engine");
    Synthetic src;
    Queue q(L"runs.db",A,dest,directoryId(dest));
    auto a=src.make(999,(Id(1)<<32)+17);
    Id id=q.observe(a);q.request(id,Mode::NewOnly);drain(q,src);
    require(q.receipts()==1 && fs::file_size(dest/a.name)==std::uint64_t(a.bytes),"large file");
    std::cout<<"verified synthetic bytes="<<a.bytes<<"\n";
}
}
int main(int argc,char** argv){
    try{
        require(argc==2 && fs::is_regular_file("synthetic-only.marker"),"run via iphone_lab.ps1");
        auto start=GetTickCount64();
        std::string action=argv[1];
        if(action=="core"){incremental();faults();swappedDirectory();organize();controls();snapshots();}
        else if(action=="catalog")catalogScale();
        else if(action=="large")large();
        else if(action.size()==2 && (action[0]=='c'||action[0]=='r') && action[1]>='0'&&action[1]<='5')
            crash(action[1]-'0',action[0]=='r');
        else throw std::runtime_error("mode");
        PROCESS_MEMORY_COUNTERS pm{};
        FILETIME created{},exited{},kernel{},user{};
        require(GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm)) &&
                GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user),"metrics");
        auto ms=[](FILETIME t){return ((std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime)/10000;};
        std::cout<<"elapsed_ms="<<GetTickCount64()-start<<" cpu_ms="<<ms(kernel)+ms(user)
                 <<" peak_KiB="<<pm.PeakWorkingSetSize/1024<<"\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<"test failed: "<<e.what()<<"\n";}
    catch(Interruption e){std::cerr<<"unexpected interruption: "<<int(e)<<"\n";}
    return 1;
}
