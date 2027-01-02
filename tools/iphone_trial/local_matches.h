// Advisory index for the gallery. A hint is never a new receipt.
// Keep it separate from the durable history so older confirmed copies survive
// upgrades. A restored/legacy catalog falls back to a full source comparison.
#pragma once
#include <bit>
#include <cmath>

namespace trial {
enum class Hint { None, Present, Legacy, Compare, Missing };
struct Match {
    Hint hint=Hint::None;
    z::Id id=0;
    wstring sha;
    wstring target;
};
inline wstring originOf(const Item& x){return x.directoryKey.empty() || x.legacyName?wideKey(study::fingerprint("trial-name",x.name)):
    wideKey(study::fingerprint("phone-path",x.directoryKey+L"/"+x.name));}
inline wstring versionOf(const Item& x){
    // WPD session IDs can be reassigned on this phone. Use the exact modification
    // date as exposed by the driver, without converting to local time or rounding.
    if(!x.modified || !std::isfinite(*x.modified) || *x.modified<=0)return {};
    return std::to_wstring(std::bit_cast<uint64_t>(*x.modified))+L"/"+
        wideKey(hex(reinterpret_cast<const BYTE*>(&x.type),sizeof(x.type)))+L"/"+
        wideKey(hex(reinterpret_cast<const BYTE*>(&x.format),sizeof(x.format)));
}
using ReadHandle=std::unique_ptr<sqlite3,decltype(&sqlite3_close)>;
inline ReadHandle readonly(const fs::path& path){
    checkLocalFile(path);
    sqlite3* db=nullptr;
    auto s=path.u8string();
    auto rc=sqlite3_open_v2(reinterpret_cast<const char*>(s.c_str()),&db,
                            SQLITE_OPEN_READONLY|SQLITE_OPEN_NOFOLLOW,nullptr);
    ReadHandle handle(db,sqlite3_close);
    ensure(rc==SQLITE_OK,"lookup");
    return handle;
}

// Preserve receipts from the original flat import. Otherwise the folder is
// always part of the key, even if a duplicate in a different folder vanishes.
inline void resolveOrigins(const wstring& device,const wstring& target,Scan& scan){
    auto file=dataRoot()/L"historial.db";
    if(!fs::exists(file) || target.empty())return;
    std::set<wstring> previous;
    auto db=readonly(file);
    z::Statement rows(db.get(),R"SQL(
        SELECT a.origin FROM assets a JOIN profiles p ON a.profile=p.id
        WHERE p.device=? AND p.target=?
    )SQL",device,target);
    while(rows.row())previous.insert(rows.text());
    for(auto& x:scan.files){
        x.legacyName=false;
        if(!eligible(x) || x.directoryKey.empty() || x.duplicateName)continue;
        if(previous.contains(wideKey(study::fingerprint("trial-name",x.name))) &&
           !previous.contains(originOf(x)))x.legacyName=true;
    }
}
inline Match lookup(sqlite3* catalog,sqlite3* index,bool available,const wstring& device,
                    const wstring& target,const fs::path& dest,const Item& x){
    auto origin=originOf(x);
    z::Statement match(catalog,R"SQL(
        SELECT a.id,a.sha,a.name,a.ambiguous,coalesce(j.state,''),coalesce(r.relative,'')
        FROM profiles p JOIN assets a ON p.id=a.profile
        LEFT JOIN receipts r ON r.asset=a.id LEFT JOIN jobs j ON j.asset=a.id
        WHERE p.device=? AND p.target=? AND a.origin=? AND a.bytes=? LIMIT 2
    )SQL",device,target,origin,z::Id(*x.size));
    if(!match.row())return {};
    Match result{Hint::Compare,match.number(),match.text(1),target};
    const auto name=match.text(2),relative=match.text(5);
    if(match.number(3) || match.text(4)!=L"done" || name!=x.name ||
       relative.empty() || !fs::path(relative).is_relative() || match.row())return result;

    // Avoid reading any media payload when drawing the gallery. Actual local
    // bytes are verified against the receipt only for the explicit selection.
    auto file=dest;
    std::vector<z::File> pins;
    for(const auto& part:fs::path(relative)){
        if(!z::safeName(part.native()))return result;
        file/=part;
        if(file!=dest/relative){
            if(!fs::exists(file)){result.hint=Hint::Missing;return result;}
            pins.push_back(z::directory(file));
        }
    }
    if(!z::present(file)){result.hint=Hint::Missing;return result;}
    z::File handle(CreateFileW(file.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
                              nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    auto info=handle.info();
    if(info.nNumberOfLinks!=1 || (uint64_t(info.nFileSizeHigh)<<32 | info.nFileSizeLow)!=*x.size)
        return result;
    auto version=versionOf(x);
    if(version.empty())return result;
    if(!available){result.hint=Hint::Legacy;return result;}
    z::Statement record(index,"SELECT stamp,sha FROM trial_versions WHERE device=? AND target=? AND origin=?",
                         device,target,origin);
    if(!record.row())result.hint=Hint::Legacy;
    else if(record.text()==version && record.text(1)==result.sha)result.hint=Hint::Present;
    return result;
}
inline std::vector<Match> inspect(int profile,const wstring& device,const Scan& scan,const fs::path& dest){
    std::vector<Match> result(scan.files.size());
    if(!profile || scan.errors)return result;
    try{
        const auto root=dataRoot();
        auto rootLock=z::directory(root);
        auto pins=pinFolder(dest);
        auto target=z::directoryId(dest);
        auto links=readonly(root/L"destinos.db"),catalog=readonly(root/L"historial.db");
        z::Statement binding(links.get(),"SELECT target FROM bindings WHERE id=?",profile);
        if(!binding.row() || binding.text()!=target)return result;
        z::Statement schema(links.get(),"SELECT 1 FROM sqlite_master WHERE type='table' AND name='trial_versions'");
        bool available=schema.row();
        ULONGLONG last=GetTickCount64();
        for(size_t i=0;i<scan.files.size();++i)if(eligible(scan.files[i])){
            if(GetTickCount64()-last>600){std::cout<<"MATCH "<<i<<' '<<scan.files.size()<<'\n';last=GetTickCount64();}
            try{result[i]=lookup(catalog.get(),links.get(),available,device,target,dest,scan.files[i]);}
            catch(...){result[i].hint=Hint::Compare;}
        }
    }catch(...){return std::vector<Match>(scan.files.size());}
    return result;
}
inline bool unchanged(z::Queue& q,const Match& match,const Item& x,const wstring& target){
    if(match.hint!=Hint::Present || match.target!=target)return false;
    auto a=q.asset(match.id);
    if(a.ambiguous || a.sha!=match.sha || a.name!=x.name || a.origin!=originOf(x) ||
       a.bytes!=z::Id(*x.size) || q.state(match.id)!=L"done")return false;
    try{return q.audit(match.id);}
    catch(z::Interruption reason){
        if(reason==z::Interruption::Corrupt)return false;
        throw;
    }
}
// Only record a shortcut after a fresh full source read AND a successful
// check of the destination. A quick check must never refresh its own evidence.
inline void remember(const wstring& device,const wstring& target,const Item& x,const z::Asset& asset){
    auto stamp=versionOf(x);
    if(stamp.empty())return;
    auto path=dataRoot()/L"destinos.db";
    checkLocalFile(path);
    z::Database db(path);
    db.sql("CREATE TABLE IF NOT EXISTS trial_versions(device TEXT NOT NULL,target TEXT NOT NULL,"
           "origin TEXT NOT NULL,sha TEXT NOT NULL,stamp TEXT NOT NULL,PRIMARY KEY(device,target,origin))");
    db.run("INSERT OR REPLACE INTO trial_versions(device,target,origin,sha,stamp) VALUES(?,?,?,?,?)",
           device,target,asset.origin,asset.sha,stamp);
}
} // namespace trial
