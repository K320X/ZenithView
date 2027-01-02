// Feasibility study, not linked to the viewer. Synthetic keys only: this
// does not try to solve the identity of a resource supplied by a phone.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include "iphone_probe/digest.h"
#include <winsqlite3.h>
#include <filesystem>
#include <array>
#include <vector>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
#include <algorithm>
namespace fs=std::filesystem;
using namespace std;

void require(bool ok,const char* why) { if(!ok) throw runtime_error(why); }
struct Db {
    sqlite3* db=nullptr;
    Db(){
        require(sqlite3_open("synthetic.db",&db)==SQLITE_OK,"sqlite open");
        require(value("PRAGMA journal_mode=WAL")=="wal","local WAL");
        exec("PRAGMA synchronous=FULL");
        require(value("PRAGMA synchronous")=="2","FULL");
    }
    ~Db(){ sqlite3_close(db); }
    void exec(const string& sql){
        if(sqlite3_exec(db,sql.c_str(),nullptr,nullptr,nullptr)!=SQLITE_OK)
            throw runtime_error(sqlite3_errmsg(db));
    }
    string value(const string& sql){
        sqlite3_stmt* q=nullptr;
        require(sqlite3_prepare_v2(db,sql.c_str(),-1,&q,nullptr)==SQLITE_OK,"prepare");
        int code=sqlite3_step(q);
        string s=code==SQLITE_ROW ? reinterpret_cast<const char*>(sqlite3_column_text(q,0)) : "";
        sqlite3_finalize(q);
        require(code==SQLITE_ROW || code==SQLITE_DONE,"query");
        return s;
    }
};

struct File {
    HANDLE h;
    File(const fs::path& path,bool write):h(CreateFileW(path.c_str(),write?GENERIC_WRITE:GENERIC_READ,
        FILE_SHARE_READ,nullptr,write?CREATE_NEW:OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr)){
        require(h!=INVALID_HANDLE_VALUE,"file open");
    }
    ~File(){ CloseHandle(h); }
};
using study::Sha;

// One block stays in memory regardless of the total number of bytes.
string stream(const fs::path& path,bool write,uint64_t size,unsigned seed) {
    require(size>=3,"synthetic block needs a three-byte tag");
    File file(path,write);
    Sha hash;
    vector<BYTE> block(size_t(min<uint64_t>(1<<20,size)));
    uint64_t count=0;
    for(;;) {
        DWORD n=0;
        if(write) {
            if(count==size) break;
            auto ask=DWORD(min<uint64_t>(block.size(),size-count));
            block[0]=BYTE(seed); block[1]=BYTE(count>>20); block[2]=BYTE(count>>28);
            require(WriteFile(file.h,block.data(),ask,&n,nullptr) && n==ask,"short write");
        } else {
            require(ReadFile(file.h,block.data(),DWORD(block.size()),&n,nullptr),"read");
            if(!n) break;
        }
        hash.add(block.data(),n);
        count+=n;
    }
    if(write) require(FlushFileBuffers(file.h)!=FALSE,"flush");
    require(count==size,"size mismatch");
    return hash.end();
}

void cut(int point,int requested){
    // Exit only this synthetic command-line worker. No destructors or SQLite close.
    if(point==requested) std::_Exit(83);
}
bool transfer(Db& db,int id,bool recover=false,int stop=0){
    const string key=to_string(id);
    const string final="out/"+key+".bin",tmp=final+".partial";
    const auto size=uint64_t(8192+id);
    const string filter=" where id="+key;
    const auto prior=db.value("select digest from history"+filter);
    if(!prior.empty() && (!recover || fs::exists(final))) return false;
    auto digest=db.value("select digest from intent"+filter);
    if(digest.empty()){
        require(!fs::exists(final),"unrelated final file");
        db.exec("insert into intent values("+key+",'writing')");
        digest="writing";
    }
    if(digest=="writing"){
        if(fs::exists(tmp)) fs::remove(tmp);  // known synthetic partial in the private run
        digest=stream(tmp,true,size,id);
        cut(1,stop);
        require(stream(tmp,false,size,0)==digest,"partial mismatch");
        require(prior.empty() || digest==prior,"recovery source changed");
        db.exec("update intent set digest='"+digest+"'"+filter);
    }
    cut(2,stop);
    if(!fs::exists(final)){
        require(stream(tmp,false,size,0)==digest,"bad partial on restart");
        require(MoveFileExW(fs::path(tmp).c_str(),fs::path(final).c_str(),MOVEFILE_WRITE_THROUGH)!=0,
                "rename without replace");
    }
    cut(3,stop);
    require(stream(final,false,size,0)==digest,"different bytes at final path");
    db.exec("begin immediate");
    if(prior.empty()) db.exec("insert into history values("+key+",'"+digest+"')");
    db.exec("insert into receipt values("+key+")");
    db.exec("delete from intent"+filter);
    cut(4,stop);
    db.exec("commit");
    cut(5,stop);
    return true;
}

struct Metrics {
    ULONGLONG start=GetTickCount64();
    ~Metrics(){
        FILETIME created{},exited{},kernel{},user{};
        PROCESS_MEMORY_COUNTERS memory{};
        if(GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory)) &&
           GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)){
            auto ticks=[](FILETIME f){return (uint64_t(f.dwHighDateTime)<<32)+f.dwLowDateTime;};
            cout<<"ElapsedMs="<<(GetTickCount64()-start)<<" CpuMs="<<(ticks(kernel)+ticks(user))/10000
                <<" PeakWorkingSetKiB="<<memory.PeakWorkingSetSize/1024<<'\n';
        }
    }
};

int main(int argc,char** argv) try {
    Metrics metrics;
    require(argc==2 && fs::current_path().filename().string().starts_with("zv-lab-") &&
            fs::exists("synthetic-only.marker"),"run via iphone_lab.ps1");
    string mode=argv[1];
    if(mode=="large"){
        constexpr uint64_t bytes=(uint64_t{1}<<32)+17;
        auto digest=stream("out/large.partial",true,bytes,137);
        require(stream("out/large.partial",false,bytes,0)==digest,"large hash");
        require(MoveFileExW(L"out/large.partial",L"out/large.bin",MOVEFILE_WRITE_THROUGH)!=0,"large rename");
        require(fs::file_size("out/large.bin")==bytes,"large file size");
        cout<<"OK NTFS synthetic write, flush, independent SHA-256 read, rename: "<<bytes<<" bytes, 1 MiB blocks\n";
        return 0;
    }
    Db db;
    if(mode=="history"){
        require(fs::create_directory("out"),"fresh sandbox");
        db.exec("create table history(id integer primary key,digest text not null);"
                "create table receipt(id integer not null);"
                "create table intent(id integer primary key,digest text not null)");
        auto batch=[&](int count,bool restore) {
            int copied=0;
            for(int i=1;i<=count;i++) copied+=transfer(db,i,restore);
            return copied;
        };
        require(batch(100,false)==100,"initial 100");
        for(int i=1;i<=20;i++) require(fs::remove("out/"+to_string(i)+".bin"),"remove synthetic file");
        require(batch(105,false)==5 && batch(105,false)==0,"only new files");
        require(distance(fs::directory_iterator("out"),fs::directory_iterator{})==85,"85 present");
        require(batch(105,true)==20 && batch(105,true)==0,"restore missing");
        require(db.value("select count(*) from history")=="105" && db.value("select count(*) from receipt")=="125","history");
        cout<<"OK WinSQLite "<<sqlite3_libversion()<<" WAL FULL, 100 - 20 + 5: new=5, repeat=0, present=85, restored=20, repeat=0\n";
    } else if(mode=="cuts") {
        for(int i=1;i<=5;i++){
            int id=200+i;
            const auto key=to_string(id);
            const string final="out/"+key+".bin",tmp=final+".partial";
            const string filter=" where id="+key;
            const auto intent=db.value("select digest from intent"+filter);
            require(i==1 ? intent=="writing" : i==5 ? intent.empty() : intent.size()==64,"interrupted intent");
            require(fs::exists(final)==(i>=3) && fs::exists(tmp)==(i<3),"interrupted file state");
            require(db.value("select count(*) from receipt"+filter)==(i==5?"1":"0"),"interrupted receipt");
            require(db.value("select count(*) from history"+filter)==(i==5?"1":"0"),"interrupted history");
            require(transfer(db,id)==(i<5),"resume only unfinished work");
            require(!transfer(db,id) && !fs::exists(tmp),"duplicated work or leftover partial");
            require(db.value("select count(*) from receipt where id="+key)=="1","duplicate receipt");
            require(stream("out/"+key+".bin",false,8192+id,0)==db.value("select digest from history where id="+key),"lost file");
        }
        require(db.value("select count(*) from intent")=="0" && db.value("pragma integrity_check")=="ok","journal recovery");
        cout<<"OK five process exits: no duplicate receipts, no lost files, SQLite integrity_check=ok\n";
    } else if(mode=="clashes"){
        auto digest=stream("out/existing.bin",true,2048,1);
        auto alternate=stream("out/other.partial",true,2048,2);
        require(digest!=alternate,"content mismatch");
        require(!MoveFileExW(L"out/other.partial",L"out/existing.bin",MOVEFILE_WRITE_THROUGH),"overwrite");
        require(stream("out/existing.bin",false,2048,0)==digest &&
                stream("out/other.partial",false,2048,0)==alternate,"unexpected change");
        cout<<"OK same size, different bytes: refused overwrite, both contents intact\n";
    } else if(mode=="catalog"){
        db.exec("begin; create table inventory(id integer primary key,name text,bytes integer);"
                "with recursive n(v) as (values(1) union all select v+1 from n where v<100000)"
                "insert into inventory select v,printf('IMG_%04d',v%10000),4294967313 from n;commit");
        require(db.value("select count(*) from inventory")=="100000" &&
                db.value("select count(distinct name) from inventory")=="10000" &&
                db.value("select sum(bytes) from inventory")=="429496731300000","inventory");
        cout<<"OK 100000 synthetic rows, 10000 repeated names, 64-bit totals\n";
    } else {
        require(mode.size()==1 && mode[0]>='1' && mode[0]<='5',"unknown experiment");
        int i=mode[0]-'0';
        transfer(db,200+i,false,i);
        throw runtime_error("expected interrupted process");
    }
    return 0;
} catch(const exception& e){ cerr<<"FAIL "<<e.what()<<'\n'; return 1; }
