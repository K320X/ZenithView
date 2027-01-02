// Single coordinator, local NTFS only. A provider opens a new sequential
// stream for an already resolved asset. Reader-specific failures use Interruption.
#pragma once
#include "catalog.h"
#include "digest.h"
#include <functional>

namespace zenith::iphone {
enum class Mode { NewOnly, RecoverMissing, Selection, Full };
enum class Interruption { Disconnected, Locked, Trust, DiskFull, Destination, Retry, Corrupt, Paused, Identity };
enum class Step { Written, Verified, Renamed, InTransaction, Committed, FirstBlock };
using Instrument = std::function<void(Step)>;
inline void diskError() {
    DWORD code=GetLastError();
    throw code==ERROR_DISK_FULL || code==ERROR_HANDLE_DISK_FULL?
        Interruption::DiskFull:Interruption::Destination;
}
class File {
    HANDLE value_;
public:
    explicit File(HANDLE h):value_(h) { if (h==INVALID_HANDLE_VALUE) diskError(); }
    File(const File&)=delete;
    File& operator=(const File&)=delete;
    File(File&& f) noexcept :value_(std::exchange(f.value_,INVALID_HANDLE_VALUE)) {}
    ~File(){ if(value_!=INVALID_HANDLE_VALUE) CloseHandle(value_); }
    HANDLE get() const { return value_; }
    BY_HANDLE_FILE_INFORMATION info() const {
        BY_HANDLE_FILE_INFORMATION f{};
        if (!GetFileInformationByHandle(value_,&f)) diskError();
        if (f.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) throw Interruption::Destination;
        return f;
    }
};
inline File directory(const fs::path& path) {
    File handle(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!(handle.info().dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) throw Interruption::Destination;
    return handle;
}
inline Text directoryId(const fs::path& root) {
    require(root.is_absolute() && root==root.lexically_normal() &&
            GetDriveTypeW(root.root_path().c_str())==DRIVE_FIXED, "local target required");
    auto dir=directory(root);
    wchar_t fileSystem[32]{};
    if (!GetVolumeInformationByHandleW(dir.get(),nullptr,0,nullptr,nullptr,nullptr,fileSystem,32))
        diskError();
    require(!_wcsicmp(fileSystem,L"NTFS"),"local NTFS required");
    auto f=dir.info();
    return std::to_wstring(f.dwVolumeSerialNumber)+L"/"+std::to_wstring(f.nFileIndexHigh)
        +L"/"+std::to_wstring(f.nFileIndexLow);
}
inline bool present(const fs::path& path) {
    DWORD attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES){
        auto error=GetLastError();
        if(error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND) return false;
        diskError();
    }
    if(attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) throw Interruption::Destination;
    return true;
}
inline Text finish(Sha& hash) {
    auto sum=hash.end();
    return Text(sum.begin(),sum.end());
}
constexpr DWORD blockSize=1024*1024;
inline File checkedFile(const fs::path& file,const Asset& a) {
    File in(CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                        FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    auto f=in.info();
    if(f.nNumberOfLinks!=1 || (Id(f.nFileSizeHigh)<<32 | f.nFileSizeLow)!=a.bytes)
        throw Interruption::Corrupt;
    std::vector<BYTE> block(blockSize);
    Sha hash;
    Id seen=0;
    for(;;){
        DWORD n=0;
        if(!ReadFile(in.get(),block.data(),blockSize,&n,nullptr)) diskError();
        if(!n) break;
        seen+=n;
        hash.add(block.data(),n);
    }
    if(seen!=a.bytes || finish(hash)!=a.sha) throw Interruption::Corrupt;
    return in;
}
inline Text freshPartial(){
    GUID g{};
    require(SUCCEEDED(CoCreateGuid(&g)),"temporary identifier");
    wchar_t text[40]{};
    require(StringFromGUID2(g,text,40)>0,"temporary name");
    return Text(L".zenith-")+text+L".partial";
}
class Queue : public Catalog {
    fs::path root;
    Text expectedTarget, expectedDevice;
    File writer;
    std::vector<File> pinPaths(const fs::path& relative, bool create) const {
        require(relative.is_relative() && !relative.empty(), "relative target required");
        std::vector<File> pins;
        auto at=root.root_path();
        for (const auto& part:root.relative_path()) {
            require(safeName(part.native()),"invalid root");
            at/=part;
            pins.push_back(directory(at));
        }
        if (directoryId(root)!=expectedTarget) throw Interruption::Destination;
        for(const auto& part:relative) require(safeName(part.native()),"unsafe catalog path");
        for(const auto& part:relative.parent_path()) {
            at/=part;
            if(create) {
                if (!CreateDirectoryW(at.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) diskError();
            } else if(GetFileAttributesW(at.c_str())==INVALID_FILE_ATTRIBUTES){
                auto err=GetLastError();
                if(err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND) break;
                diskError();
            }
            pins.push_back(directory(at));
        }
        return pins;
    }
    std::vector<File> guard(const fs::path& relative, bool create){
        try { return pinPaths(relative,create); }
        catch(Interruption e){
            if(e==Interruption::Destination)invalidateDestination();
            throw;
        }
    }
    void mark(Id id,const Text& state,const Text& cause,Id retry,Id now){
        db.run("UPDATE jobs SET state=?,cause=?,retryAt=?,updated=? WHERE asset=?",
               state,cause,retry,now,id);
    }
    fs::path available(Id id, const fs::path& target) {
        auto path=target;
        for(int i=1;i<=10000;i++){
            if(!present(root/path) && !db.scalar(
                "SELECT EXISTS(SELECT 1 FROM jobs j JOIN assets a ON j.asset=a.id JOIN profiles p ON "
                "p.id=a.profile WHERE p.target=? AND j.relative=? COLLATE NOCASE AND j.asset<>?)",
                expectedTarget,path.native(),id)) return path;
            auto leaf=target.stem().native()+L" ("+std::to_wstring(i+1)+L")"+target.extension().native();
            require(safeName(leaf),"collision name too long");
            path=target.parent_path()/leaf;
        }
        throw Interruption::Destination;
    }
    template<class Source>
    void transfer(const fs::path& temporary, const Asset& a, Source& source, const Instrument& checkpoint) {
        if(source.deviceKey()!=expectedDevice)throw Interruption::Disconnected;
        auto reader=source.open(a);
        File out(CreateFileW(temporary.c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,
                             FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
        // The temporary is still exclusively held. On NTFS, process death while
        // streaming removes only this handle's new file. Disarm after a full flush.
        FILE_DISPOSITION_INFO discard{TRUE};
        if(!SetFileInformationByHandle(out.get(),FileDispositionInfo,&discard,sizeof(discard)))diskError();
        {
            std::vector<BYTE> block(blockSize);
            Sha hash;
            Id done=0;
            for(;;){
                DWORD ask=done==a.bytes?1:DWORD(std::min<Id>(a.bytes-done,blockSize));
                DWORD got=reader.read(block.data(),ask);
                if(got>ask || got>a.bytes-done) throw Interruption::Corrupt;
                if(!got)break;
                DWORD written=0;
                if(!WriteFile(out.get(),block.data(),got,&written,nullptr))diskError();
                if(written!=got)throw Interruption::Destination;
                hash.add(block.data(),got);
                if(done==0)checkpoint(Step::FirstBlock);
                done+=got;
            }
            if(source.deviceKey()!=expectedDevice)throw Interruption::Disconnected;
            if(done!=a.bytes || finish(hash)!=a.sha)throw Interruption::Corrupt;
            if(!FlushFileBuffers(out.get()))diskError();
            discard.DeleteFile=FALSE;
            if(!SetFileInformationByHandle(out.get(),FileDispositionInfo,&discard,sizeof(discard)))diskError();
        }
    }
public:
    Queue(const fs::path& file, const Text& device, const fs::path& destination, const Text& boundTarget)
      :Catalog(file,device,boundTarget),root(destination),expectedTarget(boundTarget),expectedDevice(device),
       writer(CreateFileW((file.native()+L".writer").c_str(),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL,nullptr)) {
        auto pins=guard(L"check",false);
    }
    void request(Id id,Mode mode,const Layout& layout={}){
        Asset a=asset(id);
        if(a.ambiguous)return;
        fs::path path;
        bool saved=false;
        {
            Statement existing(db.raw(),"SELECT state,cause FROM jobs WHERE asset=?",id);
            if(existing.row() && existing.text()!=L"done"){
                bool explicitRetry=mode==Mode::Selection && (existing.text()==L"cancelled" ||
                    (existing.text()==L"review" && existing.text(1)==L"changed-on-disk"));
                if(!explicitRetry)return;
            }
            Statement receipt(db.raw(),"SELECT relative FROM receipts WHERE asset=?",id);
            saved=receipt.row();
            if(saved && mode==Mode::NewOnly)return;
            if(!saved && mode==Mode::RecoverMissing)return;
            path=saved?fs::path(receipt.text()):layout.relative(a);
        }
        // Hash large files outside a write transaction. Only the coordinator
        // holding the writer lease can enqueue or dispatch these jobs.
        if(saved){
            try { if(audit(id))return; }
            catch(Interruption e){
                if(e!=Interruption::Corrupt)throw;
                if(mode==Mode::RecoverMissing)return;
            }
        }
        auto pins=guard(path,false);
        path=available(id,path);
        db.run("INSERT OR REPLACE INTO jobs(asset,state,relative) VALUES(?,'ready',?)",
               id,path.native());
    }
    // Test absence separately from historical success. Unknown destinations never count as missing.
    void invalidateDestination(){db.sql("DELETE FROM temp.checked");}
    bool audit(Id id) {
        const auto a=asset(id);
        fs::path path;
        {
            Statement r(db.raw(),"SELECT relative FROM receipts WHERE asset=?",id);
            require(r.row(),"no receipt");
            path=r.text();
        }
        db.run("DELETE FROM temp.checked WHERE asset=?",id);
        auto pins=guard(path,false);
        const bool exists=present(root/path);
        if(exists){
            try {auto verified=checkedFile(root/path,a);}
            catch(Interruption e){
                if(e==Interruption::Corrupt)
                    db.run("UPDATE jobs SET state='review',cause='changed-on-disk' WHERE asset=? AND state='done'",id);
                throw;
            }
        }
        db.atomic([&]{
            db.run("UPDATE receipts SET missing=? WHERE asset=? AND missing<>?",!exists,id,!exists);
            db.run("INSERT INTO temp.checked(asset,present) VALUES(?,?)",id,exists);
            if(exists)db.run("UPDATE jobs SET state='done',cause='' WHERE asset=? AND "
                             "((state='review' AND cause='changed-on-disk') OR state='cancelled')",id);
        });
        return exists;
    }
    // Controls are serialized between dispatches. A running provider can signal
    // Paused on a block boundary. Never discard an in-flight publish intent.
    void resumeWaiting(){
        auto pins=guard(L"check",false);
        db.atomic([&]{
            db.run("UPDATE jobs SET state='ready',cause='',retryAt=0 WHERE state='waiting' AND "
                   "asset IN (SELECT id FROM assets WHERE profile=?)",profile);
            pause(false);
        });
    }
    void cancelPending(){
        db.run("UPDATE jobs SET state='cancelled',cause='user' WHERE state IN "
               "('ready','waiting','retry','failed') AND asset IN (SELECT id FROM assets WHERE profile=?)",
               profile);
    }
    void retryFailed(){
        db.run("UPDATE jobs SET state='ready',cause='',attempts=0,retryAt=0 WHERE state='failed' AND "
               "asset IN (SELECT id FROM assets WHERE profile=?)",profile);
    }
    Id outstanding()const{
        return db.scalar("SELECT count(*) FROM assets a LEFT JOIN jobs j ON a.id=j.asset "
                         "WHERE a.profile=? AND (a.ambiguous OR j.state<>'done')",profile);
    }
    bool hasReceipt(Id id)const{
        Statement s(db.raw(),"SELECT 1 FROM receipts JOIN assets ON id=asset WHERE profile=? AND asset=?",profile,id);
        return s.row();
    }
    Text state(Id id)const{
        Statement s(db.raw(),"SELECT state FROM jobs JOIN assets ON id=asset WHERE profile=? AND asset=?",profile,id);
        return s.row()?s.text():Text();
    }
    Text cause(Id id)const{
        Statement s(db.raw(),"SELECT cause FROM jobs JOIN assets ON id=asset WHERE profile=? AND asset=?",profile,id);
        return s.row()?s.text():Text();
    }
    // Explicit, bounded trials must not re-enable unrelated work, even after
    // reopening a catalog with a previously interrupted selection.
    void resumeSelection(Id id){
        auto item=asset(id);
        require(!item.ambiguous,"ambiguous selection");
        auto pins=guard(L"check",false);
        db.atomic([&]{
            db.run("UPDATE jobs SET state='ready',cause='',attempts=0,retryAt=0 WHERE asset=? "
                   "AND state IN ('waiting','retry','failed')",id);
            pause(false);
        });
    }
    // A caller supplies time in seconds. One dispatch per wakeup, never a busy retry loop.
    template<class Source>
    bool dispatch(Source& source,Id now,const Instrument& checkpoint=[](Step){},Id selected=0){
        if(paused())return false;
        Id id,attempts;
        Text phase,temp;
        fs::path dest;
        {
            Statement next(db.raw(),
                "SELECT j.asset,j.state,j.relative,j.partial,j.attempts FROM jobs j "
                "JOIN assets a ON a.id=j.asset WHERE a.profile=? AND a.ambiguous=0 "
                "AND j.state IN ('ready','reading','verified','retry') AND j.retryAt<=? "
                "AND (?=0 OR j.asset=?) ORDER BY j.retryAt,j.asset LIMIT 1",profile,now,selected,selected);
            if(!next.row())return false;
            id=next.number();phase=next.text(1);dest=next.text(2);temp=next.text(3);attempts=next.number(4);
        }
        const auto a=asset(id);
        auto part=[&]{return root/dest.parent_path()/temp;};
        try {
            auto pins=guard(dest,true);
            if(!temp.empty())require(safeName(temp) && temp.ends_with(L".partial"),"unsafe partial");
            const bool resumedIntent=phase==L"verified";
            if(phase==L"reading" && !temp.empty() && present(part())){
                // A crash before intent commit may leave a complete file. Never
                // overwrite or delete an unknown or truncated file on restart.
                try { auto checked=checkedFile(part(),a);phase=L"verified"; }
                catch(Interruption e){ if(e!=Interruption::Corrupt)throw; }
            }
            if(phase!=L"verified"){
                temp=freshPartial();
                db.run("UPDATE jobs SET state='reading',partial=?,cause='',updated=? WHERE asset=?",temp,now,id);
                transfer(part(),a,source,checkpoint);
                checkpoint(Step::Written);
                auto checked=checkedFile(part(),a);
            }
            phase=L"verified";
            mark(id,phase,L"",0,now);
            checkpoint(Step::Verified);
            if(present(part())){
                if(resumedIntent){auto checked=checkedFile(part(),a);}
                if(present(root/dest)){
                    dest=available(id,dest);
                    db.run("UPDATE jobs SET relative=? WHERE asset=?",dest.native(),id);
                }
                if(!MoveFileExW(part().c_str(),(root/dest).c_str(),MOVEFILE_WRITE_THROUGH))diskError();
            }else if(!present(root/dest)){
                mark(id,L"ready",L"lost-partial",0,now);
                return true;
            }
            checkpoint(Step::Renamed);
            auto finalFile=checkedFile(root/dest,a);
            db.atomic([&]{
                db.run("INSERT INTO receipts(asset,relative,confirmed) VALUES(?,?,?) ON CONFLICT(asset) "
                       "DO UPDATE SET relative=excluded.relative,confirmed=excluded.confirmed,missing=0,copies=copies+1",
                       id,dest.native(),now);
                db.run("INSERT INTO events(asset,relative,confirmed) VALUES(?,?,?)",id,dest.native(),now);
                db.run("INSERT OR REPLACE INTO temp.checked(asset,present) VALUES(?,1)",id);
                checkpoint(Step::InTransaction);
                db.run("UPDATE jobs SET state='done',partial='',cause='',retryAt=0,updated=? WHERE asset=?",now,id);
            });
            checkpoint(Step::Committed);
        } catch(Interruption e) {
            if(e==Interruption::Destination || e==Interruption::DiskFull || e==Interruption::Disconnected ||
               e==Interruption::Paused || e==Interruption::Locked || e==Interruption::Trust){
                auto cause=e==Interruption::Disconnected?L"usb":e==Interruption::DiskFull?L"space":
                           e==Interruption::Locked?L"locked":e==Interruption::Trust?L"trust":
                           e==Interruption::Paused?L"paused":L"destination";
                db.atomic([&]{
                    if(e==Interruption::Destination)invalidateDestination();
                    mark(id,phase==L"verified"?L"verified":L"waiting",cause,0,now);
                    pause(true);
                });
                return true;
            }
            if(phase==L"verified" || e==Interruption::Identity){
                mark(id,L"review",e==Interruption::Identity?L"identity":L"integrity",0,now);
                return true;
            }
            constexpr Id delay[]={2,10,60};
            db.atomic([&]{
                db.run("UPDATE jobs SET attempts=attempts+1 WHERE asset=?",id);
                mark(id,attempts<3?L"retry":L"failed",e==Interruption::Corrupt?L"integrity":L"read",
                     attempts<3?now+delay[attempts]:0,now);
            });
        }
        return true;
    }
};
} // namespace zenith::iphone
