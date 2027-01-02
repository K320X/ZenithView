// Private recovery snapshots of our own catalog. Never include these in diagnostics.
// Import only the explicitly bound profile into a fresh catalog. Never replace
// the active database or restore executable SQL, queued work or presence checks.
#pragma once
#include "queue.h"

namespace zenith::iphone {
struct History {
private:
    using Handle=std::unique_ptr<sqlite3,decltype(&sqlite3_close)>;
    static Handle open(const fs::path& path,int flags){
        auto name=path.u8string();
        sqlite3* db=nullptr;
        int rc=sqlite3_open_v2(reinterpret_cast<const char*>(name.c_str()),&db,flags|SQLITE_OPEN_NOFOLLOW,nullptr);
        Handle result(db,sqlite3_close);
        require(rc==SQLITE_OK,"snapshot open");
        sqlite3_limit(db,SQLITE_LIMIT_LENGTH,2*1024*1024);
        require(sqlite3_exec(db,"PRAGMA trusted_schema=OFF",nullptr,nullptr,nullptr)==SQLITE_OK,
                "snapshot options");
        return result;
    }
    static void validate(sqlite3* snapshot,sqlite3* reference){
        Statement version(snapshot,"PRAGMA user_version"), app(snapshot,"PRAGMA application_id");
        require(version.row() && version.number()==1 && app.row() && app.number()==0x5a564950,
                "unrecognized snapshot");
        constexpr auto schema="SELECT name,type,coalesce(sql,'') FROM sqlite_master ORDER BY name,type";
        Statement actual(snapshot,schema),expected(reference,schema);
        while(expected.row()){
            require(actual.row() && actual.text()==expected.text() && actual.text(1)==expected.text(1)
                    && actual.text(2)==expected.text(2),"snapshot schema mismatch");
        }
        require(!actual.row(),"unexpected schema object");
        Statement integrity(snapshot,"PRAGMA integrity_check"), foreign(snapshot,"PRAGMA foreign_key_check");
        require(integrity.row() && integrity.text()==L"ok" && !integrity.row() && !foreign.row(),
                "invalid snapshot");
        Statement bad(snapshot,R"SQL(
          SELECT 1 FROM receipts r LEFT JOIN jobs j ON j.asset=r.asset
          WHERE j.asset IS NULL OR r.copies<1 OR r.copies<>(SELECT count(*) FROM events e WHERE e.asset=r.asset)
             OR NOT EXISTS(SELECT 1 FROM events e WHERE e.asset=r.asset AND e.relative=r.relative
                  AND e.confirmed=r.confirmed AND e.id=(SELECT max(id) FROM events WHERE asset=r.asset))
          UNION ALL SELECT 1 FROM events e LEFT JOIN receipts r ON r.asset=e.asset WHERE r.asset IS NULL
          UNION ALL SELECT 1 FROM jobs j LEFT JOIN receipts r ON r.asset=j.asset
              WHERE j.state='done' AND r.asset IS NULL LIMIT 1
        )SQL");
        require(!bad.row(),"inconsistent snapshot history");
    }
    static Text checkedPath(const Text& value){
        fs::path p(value);
        require(!p.empty() && p.is_relative() && !p.has_root_path() &&
                p==p.lexically_normal() && value.size()<32768,"snapshot relative path");
        for(const auto& part:p)require(safeName(part.native()),"invalid snapshot path");
        return value;
    }
public:
    // The destination is a new file in a private local directory. Write to a
    // sibling first, so an interrupted export never appears as a valid backup.
    static void save(const Catalog& from,const fs::path& output){
        require(output.is_absolute() && safeName(output.filename().native()),"snapshot filename");
        auto pin=directory(output.parent_path());
        directoryId(output.parent_path());
        require(!present(output),"snapshot exists");
        auto tmp=output.parent_path()/freshPartial();
        {
            File reserved(CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        }
        {
            auto out=open(tmp,SQLITE_OPEN_READWRITE);
            auto copy=sqlite3_backup_init(out.get(),"main",from.db.raw(),"main");
            require(copy!=nullptr,"snapshot init");
            int rc;
            do{rc=sqlite3_backup_step(copy,256);}while(rc==SQLITE_OK);
            int final=sqlite3_backup_finish(copy);
            require(rc==SQLITE_DONE && final==SQLITE_OK,"snapshot copy");
            Statement journal(out.get(),"PRAGMA journal_mode=DELETE");
            require(journal.row() && journal.text()==L"delete" && !journal.row(),"standalone snapshot");
            validate(out.get(),from.db.raw());
        }
        {
            File sink(CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
            require(sink.info().nNumberOfLinks==1,"snapshot link");
            if(!FlushFileBuffers(sink.get()))diskError();
        }
        if(!MoveFileExW(tmp.c_str(),output.c_str(),MOVEFILE_WRITE_THROUGH))diskError();
    }
    static void restore(const fs::path& snapshot,Queue& to){
        require(snapshot.is_absolute() && present(snapshot),"missing snapshot");
        File pin(CreateFileW(snapshot.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
        require(pin.info().nNumberOfLinks==1,"snapshot link");
        auto src=open(snapshot,SQLITE_OPEN_READONLY);
        require(sqlite3_exec(src.get(),"BEGIN",nullptr,nullptr,nullptr)==SQLITE_OK,"read snapshot");
        auto& db=to.db;
        validate(src.get(),db.raw());
        Statement binding(db.raw(),"SELECT device,target FROM profiles WHERE id=?",to.profile);
        require(binding.row(),"missing binding");
        Statement profile(src.get(),"SELECT id FROM profiles WHERE device=? AND target=?",
                          binding.text(),binding.text(1));
        require(profile.row(),"unmatched phone or destination");
        Statement rows(src.get(),R"SQL(
            SELECT a.id,a.origin,a.sha,a.bytes,a.name,a.captured,a.place,a.source,a.kind,a.pairKey,a.ambiguous,
                   j.state,coalesce(r.relative,j.relative),coalesce(r.copies,0),coalesce(r.confirmed,0)
            FROM assets a JOIN jobs j ON j.asset=a.id LEFT JOIN receipts r ON r.asset=a.id
            WHERE a.profile=? AND (r.asset IS NOT NULL OR j.state='cancelled') ORDER BY a.id
        )SQL",profile.number());
        db.atomic([&]{
            require(!db.scalar("SELECT count(*) FROM assets WHERE profile=?",to.profile),
                    "restore requires an empty profile");
            while(rows.row()){
                Asset a{rows.text(1),rows.text(2),rows.number(3),rows.text(4),rows.text(5),rows.text(6),
                        rows.text(7),Kind(rows.number(8)),rows.text(9),rows.number(10)!=0};
                auto id=to.observe(a);
                auto path=checkedPath(rows.text(12));
                auto state=rows.text(11);
                if(state!=L"done" && state!=L"cancelled")state=L"review";
                db.run("INSERT INTO jobs(asset,state,relative,cause) VALUES(?,?,?,'restored')",id,state,path);
                if(!rows.number(13))continue;
                Statement entries(src.get(),"SELECT relative,confirmed FROM events WHERE asset=? ORDER BY id",
                                  rows.number());
                while(entries.row()){
                    require(entries.number(1)>=0,"invalid receipt time");
                    db.run("INSERT INTO events(asset,relative,confirmed) VALUES(?,?,?)",
                           id,checkedPath(entries.text()),entries.number(1));
                }
                db.run("INSERT INTO receipts(asset,relative,confirmed,copies) VALUES(?,?,?,?)",
                       id,path,rows.number(14),rows.number(13));
            }
            to.pause(true);
        });
    }
};
} // namespace zenith::iphone
