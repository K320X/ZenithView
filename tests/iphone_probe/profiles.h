// Local profile prototype. A label is presentation only, never a lookup key or a directory.
#pragma once
#include "wpd_source.h"
#include "digest.h"
#include <winsqlite3.h>
#include <filesystem>

namespace study {
inline std::string fingerprint(const char* role,const wstring& value){
    ensure(!value.empty(),"missing-device-identity");
    Sha hash;
    auto tag=std::string("ZenithView/iphone/v1/")+role;
    hash.add(reinterpret_cast<BYTE*>(tag.data()),DWORD(tag.size()));
    auto canonical=lower(value);
    hash.add(reinterpret_cast<BYTE*>(canonical.data()),DWORD(canonical.size()*sizeof(wchar_t)));
    return hash.end();
}
inline wstring label(wstring text){
    auto start=text.find_first_not_of(L" \t\r\n");
    if(start==wstring::npos) return {};
    text=text.substr(start,text.find_last_not_of(L" \t\r\n")-start+1);
    ensure(text.size()<=80,"alias-length");
    for(auto c:text) ensure(c>=32 && c!=127 && !(c>=0x202a && c<=0x202e) &&
                            !(c>=0x2066 && c<=0x2069),"alias-control-character");
    return text;
}
struct Profile {
    int id;
    wstring name;
    std::string device,adapter;
    wstring match(const vector<wstring>& phones) const {
        wstring selected;
        for(const auto& item:phones) if(fingerprint("pnp",item)==adapter){
            ensure(selected.empty(),"profile-ambiguous");
            selected=item;
        }
        ensure(!selected.empty(),"profile-not-connected");
        return selected;
    }
    void verify(const wstring& serial) const {
        ensure(fingerprint("serial",serial)==device,"profile-device-mismatch");
    }
};
class Profiles {
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> db_{nullptr,sqlite3_close};
    struct Sql {
        sqlite3_stmt* q=nullptr;
        Sql(sqlite3* db,const char* text){
            ensure(sqlite3_prepare_v2(db,text,-1,&q,nullptr)==SQLITE_OK,"profiles-sql");
        }
        Sql(const Sql&)=delete;
        ~Sql(){sqlite3_finalize(q);}
        void bind(int i,int n){ensure(sqlite3_bind_int(q,i,n)==SQLITE_OK,"profile-id");}
        void bind(int i,const std::string& value){
            ensure(sqlite3_bind_text(q,i,value.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK,"device-key");
        }
        void bind(int i,const wstring& value){
            ensure(sqlite3_bind_text16(q,i,value.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK,"profile-label");
        }
        bool row(){
            int status=sqlite3_step(q);
            ensure(status==SQLITE_ROW || status==SQLITE_DONE,"profile-conflict-or-disk");
            return status==SQLITE_ROW;
        }
        Profile profile(){
            auto name=static_cast<const wchar_t*>(sqlite3_column_text16(q,1));
            auto device=reinterpret_cast<const char*>(sqlite3_column_text(q,2));
            auto adapter=reinterpret_cast<const char*>(sqlite3_column_text(q,3));
            ensure(name && device && adapter,"invalid-profile");
            return {sqlite3_column_int(q,0),label(name),device,adapter};
        }
    };
public:
    explicit Profiles(const std::filesystem::path& path,bool create){
        auto utf8=path.u8string();
        sqlite3* db=nullptr;
        int flags=create?(SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE):SQLITE_OPEN_READONLY;
        int status=sqlite3_open_v2(reinterpret_cast<const char*>(utf8.c_str()),&db,flags,nullptr);
        db_.reset(db);
        ensure(status==SQLITE_OK,"profile-store-unavailable");
        if(create){
            const char* schema="PRAGMA synchronous=FULL;"
                "CREATE TABLE IF NOT EXISTS phones(id INTEGER PRIMARY KEY AUTOINCREMENT,"
                "alias TEXT NOT NULL,device TEXT NOT NULL UNIQUE,adapter TEXT NOT NULL UNIQUE)";
            ensure(sqlite3_exec(db,schema,nullptr,nullptr,nullptr)==SQLITE_OK,"profile-schema");
        }
    }
    Profile byId(int id) const {
        Sql q(db_.get(),"SELECT id,alias,device,adapter FROM phones WHERE id=?");
        q.bind(1,id);
        ensure(q.row(),"profile-not-found");
        return q.profile();
    }
    vector<Profile> list() const {
        Sql q(db_.get(),"SELECT id,alias,device,adapter FROM phones ORDER BY id");
        vector<Profile> out;
        while(q.row()) out.push_back(q.profile());
        return out;
    }
    int add(const wstring& serial,const wstring& pnp,wstring alias,const wstring& suggested){
        auto name=label(alias);
        if(name.empty()) name=label(suggested);
        if(name.empty()) name=L"iPhone";
        Sql insert(db_.get(),"INSERT INTO phones(alias,device,adapter) VALUES(?,?,?)");
        insert.bind(1,name);
        insert.bind(2,fingerprint("serial",serial));
        insert.bind(3,fingerprint("pnp",pnp));
        insert.row();
        return int(sqlite3_last_insert_rowid(db_.get()));
    }
    void rename(int id,const wstring& name){
        auto alias=label(name);
        ensure(!alias.empty(),"empty-profile-label");
        Sql q(db_.get(),"UPDATE phones SET alias=? WHERE id=?");
        q.bind(1,alias); q.bind(2,id);
        q.row();
        ensure(sqlite3_changes(db_.get())==1,"profile-not-found");
    }
};
} // namespace study
