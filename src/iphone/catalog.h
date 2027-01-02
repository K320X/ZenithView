// Independent Windows import catalog. The viewer does not include this header.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winsqlite3.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace zenith::iphone {
namespace fs = std::filesystem;
using Text = std::wstring;
using Id = std::int64_t;

inline void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
class Statement {
    sqlite3_stmt* s_ = nullptr;
    static void ok(int code) { require(code == SQLITE_OK, "catalog statement"); }
    void bind(int i, Id n) { ok(sqlite3_bind_int64(s_, i, n)); }
    void bind(int i, const Text& s) {
        require(s.size() < 32768 && s.find(L'\0')==Text::npos, "invalid text");
        ok(sqlite3_bind_text16(s_, i, s.data(), int(s.size()*sizeof(wchar_t)), SQLITE_TRANSIENT));
    }
public:
    Statement(const Statement&) = delete;
    template<class... Args> Statement(sqlite3* db, const char* sql, const Args&... args) {
        ok(sqlite3_prepare_v2(db, sql, -1, &s_, nullptr));
        try {
            int i = 0;
            (bind(++i, args), ...);
            require(sqlite3_bind_parameter_count(s_) == i, "parameter count");
        } catch (...) { sqlite3_finalize(s_); throw; }
    }
    ~Statement() { sqlite3_finalize(s_); }
    bool row() {
        int rc = sqlite3_step(s_);
        require(rc == SQLITE_ROW || rc == SQLITE_DONE, "catalog update");
        return rc == SQLITE_ROW;
    }
    Id number(int i=0) const { return sqlite3_column_int64(s_, i); }
    Text text(int i=0) const {
        auto p = static_cast<const wchar_t*>(sqlite3_column_text16(s_, i));
        require(p != nullptr, "missing text");
        return Text(p, sqlite3_column_bytes16(s_, i)/sizeof(wchar_t));
    }
};
class Database {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db_{nullptr, sqlite3_close};
public:
    explicit Database(const fs::path& path) {
        sqlite3* handle = nullptr;
        int rc = sqlite3_open16(path.c_str(), &handle);
        db_.reset(handle);
        require(rc == SQLITE_OK, "catalog open");
        sqlite3_busy_timeout(raw(), 2500);
        auto version = scalar("PRAGMA user_version");
        require((version == 1 && scalar("PRAGMA application_id")==0x5a564950) ||
                (version == 0 && !scalar("SELECT count(*) FROM sqlite_master") &&
                 !scalar("PRAGMA application_id")), "catalog version");
        sql("PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;");
        require(scalar("PRAGMA synchronous")==2 && scalar("PRAGMA foreign_keys")==1, "catalog durability");
        Statement wal(raw(), "PRAGMA journal_mode");
        require(wal.row() && wal.text()==L"wal" && !wal.row(), "catalog requires local WAL");
        if (version == 0) sql(R"SQL(
          BEGIN IMMEDIATE;
          CREATE TABLE profiles(
            id INTEGER PRIMARY KEY, device TEXT NOT NULL, target TEXT NOT NULL,
            paused INTEGER NOT NULL DEFAULT 0, UNIQUE(device,target));
          CREATE TABLE assets(
            id INTEGER PRIMARY KEY, profile INTEGER NOT NULL REFERENCES profiles,
            origin TEXT NOT NULL, sha TEXT NOT NULL, bytes INTEGER NOT NULL CHECK(bytes>0),
            name TEXT NOT NULL, captured TEXT NOT NULL, place TEXT NOT NULL, source TEXT NOT NULL,
            kind INTEGER NOT NULL, pairKey TEXT NOT NULL, ambiguous INTEGER NOT NULL,
            UNIQUE(profile,origin,sha));
          CREATE INDEX by_date ON assets(profile,captured,id);
          CREATE INDEX by_name ON assets(profile,name,id);
          CREATE INDEX by_size ON assets(profile,bytes,id);
          CREATE INDEX by_pair ON assets(profile,pairKey) WHERE pairKey<>'';
          CREATE TABLE jobs(
            asset INTEGER PRIMARY KEY REFERENCES assets, state TEXT NOT NULL,
            relative TEXT NOT NULL, partial TEXT NOT NULL DEFAULT '', attempts INTEGER NOT NULL DEFAULT 0,
            retryAt INTEGER NOT NULL DEFAULT 0, cause TEXT NOT NULL DEFAULT '',
            updated INTEGER NOT NULL DEFAULT 0);
          CREATE INDEX ready ON jobs(state,retryAt,asset);
          CREATE INDEX reserved ON jobs(relative COLLATE NOCASE);
          CREATE TABLE receipts(
            asset INTEGER PRIMARY KEY REFERENCES assets, relative TEXT NOT NULL,
            confirmed INTEGER NOT NULL, missing INTEGER NOT NULL DEFAULT 0, copies INTEGER NOT NULL DEFAULT 1);
          CREATE TABLE events(
            id INTEGER PRIMARY KEY, asset INTEGER NOT NULL REFERENCES assets,
            relative TEXT NOT NULL, confirmed INTEGER NOT NULL);
          CREATE INDEX by_asset ON events(asset,id);
          PRAGMA application_id=0x5a564950;
          PRAGMA user_version=1;
          COMMIT;
        )SQL");
        // A receipt survives restart. A check of the destination does not.
        sql("CREATE TEMP TABLE checked(asset INTEGER PRIMARY KEY, present INTEGER NOT NULL)");
    }
    sqlite3* raw() const { return db_.get(); }
    void sql(const char* statement) {
        require(sqlite3_exec(raw(), statement, nullptr, nullptr, nullptr)==SQLITE_OK, "catalog SQL");
    }
    template<class... Args> void run(const char* sql, const Args&... args) {
        Statement stmt(raw(), sql, args...);
        require(!stmt.row(), "unexpected query result");
    }
    template<class... Args> Id scalar(const char* sql, const Args&... args) const {
        Statement stmt(raw(), sql, args...);
        require(stmt.row(), "catalog lookup");
        return stmt.number();
    }
    template<class F> void atomic(F fn) {
        sql("BEGIN IMMEDIATE");
        try { fn(); sql("COMMIT"); }
        catch (...) { sqlite3_exec(raw(), "ROLLBACK", nullptr, nullptr, nullptr); throw; }
    }
};

enum class Kind { Photo=1, Video, Adjustment };
enum class PairStatus { Incomplete, Pending, Verified, Review };
enum class Status { Any, New, Saved, Missing, Pending, Failed, Review, Historical, Excluded };
enum class Sort { Date, Name, Size };
enum class Level { Year, Month, Day, Place, Type, Source };
struct Asset {
    // The catalog accepts resolved local identity evidence, never a WPD session ID.
    // sha is a reference digest from the provider. Uncertain matches require review.
    Text origin, sha;
    Id bytes = 0;
    Text name, captured, place, source;
    Kind kind = Kind::Photo;
    Text pairKey;
    bool ambiguous = false;
};
struct Filter {
    Status status = Status::Any;
    Sort sort = Sort::Date;
    bool descending = true;
    std::optional<Kind> kind;
    Text place, source, month;
    bool paired = false;
};
struct Row { Id id; Text name; Id bytes; Status status; Text pairKey; };

inline bool safeName(const Text& s) {
    if (s.empty() || s.size()>240 || s.back()==L' ' || s.back()==L'.') return false;
    for (auto ch : s) if (ch<32 || std::wcschr(L"<>:\"/\\|?*",ch)) return false;
    Text stem = s.substr(0,s.find(L'.'));
    while (!stem.empty() && stem.back()==L' ') stem.pop_back();
    for (auto& ch : stem) if (ch>=L'a' && ch<=L'z') ch-=32;
    if (stem==L"CON" || stem==L"PRN" || stem==L"AUX" || stem==L"NUL" ||
        stem==L"CONIN$" || stem==L"CONOUT$") return false;
    return !(stem.size()==4 && (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
             std::wcschr(L"0123456789\u00b9\u00b2\u00b3",stem.back()));
}
struct Layout {
    Text folder;
    std::vector<Level> levels;
    fs::path relative(const Asset& item) const {
        fs::path path;
        auto add = [&](const Text& s) { require(safeName(s), "unsafe Windows filename"); path /= s; };
        if (!folder.empty()) add(folder);
        require(levels.size()<=4, "folder depth");
        const auto& d = item.captured;
        bool dated = d.size()>=10 && d[4]==L'-' && d[7]==L'-';
        if (dated) {
            for (int i=0; i<10; i++) if (i!=4 && i!=7 && (d[i]<L'0' || d[i]>L'9')) dated=false;
            if (dated) {
                using namespace std::chrono;
                dated = year_month_day(year(std::stoi(d.substr(0,4))),month(std::stoul(d.substr(5,2))),
                                       day(std::stoul(d.substr(8,2)))).ok();
            }
        }
        bool undated=false;
        for (auto it=levels.begin(); it!=levels.end(); ++it) {
            require(std::find(levels.begin(),it,*it)==it, "duplicate level");
            if (*it<=Level::Day && !dated) {
                if (!undated) add(L"Sin fecha");
                undated=true;
                continue;
            }
            switch (*it) {
                case Level::Year: add(d.substr(0,4)); break;
                case Level::Month: add(d.substr(5,2)); break;
                case Level::Day: add(d.substr(8,2)); break;
                case Level::Place: add(item.place.empty()?L"Sin ubicación":item.place); break;
                case Level::Source: add(item.source.empty()?L"Sin clasificar":item.source); break;
                case Level::Type:
                    add(!item.pairKey.empty()?L"Live Photos":item.kind==Kind::Video?L"Vídeos":
                        item.kind==Kind::Photo?L"Fotos":L"Ajustes"); break;
            }
        }
        add(item.name);
        return path;
    }
};

class Catalog {
    friend struct History;
protected:
    Database db;
    Id profile;
public:
    Catalog(const fs::path& file, const Text& device, const Text& target) : db(file) {
        require(!device.empty() && !target.empty(), "missing profile");
        db.run("INSERT OR IGNORE INTO profiles(device,target) VALUES(?,?)",device,target);
        profile=db.scalar("SELECT id FROM profiles WHERE device=? AND target=?",device,target);
    }
    Id observe(const Asset& a) {
        require(a.kind>=Kind::Photo && a.kind<=Kind::Adjustment && !a.origin.empty() &&
                a.bytes>0 && safeName(a.name) && a.sha.size()==64 &&
                a.sha.find_first_not_of(L"0123456789abcdef")==Text::npos, "incomplete reference");
        db.run(R"SQL(INSERT OR IGNORE INTO assets(profile,origin,sha,bytes,name,captured,place,source,kind,pairKey,ambiguous)
                   VALUES(?,?,?,?,?,?,?,?,?,?,?))SQL",profile,a.origin,a.sha,a.bytes,a.name,a.captured,
                   a.place,a.source,int(a.kind),a.pairKey,a.ambiguous);
        Statement match(db.raw(),"SELECT id,bytes FROM assets WHERE profile=? AND origin=? AND sha=?",
                        profile,a.origin,a.sha);
        require(match.row() && match.number(1)==a.bytes, "inconsistent reference");
        Id id=match.number();
        if (a.ambiguous) db.run("UPDATE assets SET ambiguous=1 WHERE id=?",id);
        return id;
    }
    Asset asset(Id id) const {
        Statement a(db.raw(),"SELECT origin,sha,bytes,name,captured,place,source,kind,pairKey,ambiguous "
                              "FROM assets WHERE id=? AND profile=?",id,profile);
        require(a.row(),"asset outside profile");
        return {a.text(),a.text(1),a.number(2),a.text(3),a.text(4),a.text(5),a.text(6),
                Kind(a.number(7)),a.text(8),a.number(9)!=0};
    }
    // One small enumeration page is a transaction. An invalid last item cannot
    // accidentally leave a partial page visible or advance a caller's cursor.
    void observePage(std::span<const Asset> batch) {
        require(batch.size()<=256,"input page bounds");
        db.atomic([&]{for(const auto& item:batch)observe(item);});
    }
    std::vector<Row> page(const Filter& filter={}, Id limit=64, Id offset=0) const {
        require(limit>=1 && limit<=256 && offset>=0, "page bounds");
        std::string sql=R"SQL(WITH catalog AS (
          SELECT a.id,a.name,a.bytes,a.captured,a.pairKey,
            CASE WHEN a.ambiguous OR j.state='review' THEN 6
                 WHEN j.state='cancelled' THEN 8 WHEN j.state='failed' THEN 5
                 WHEN j.state<>'done' THEN 4 WHEN r.asset IS NULL THEN 1
                 WHEN c.asset IS NULL THEN 7 WHEN c.present THEN 2 ELSE 3 END AS status
          FROM assets a LEFT JOIN receipts r ON r.asset=a.id LEFT JOIN jobs j ON j.asset=a.id
          LEFT JOIN temp.checked c ON c.asset=a.id
          WHERE a.profile=? AND (?=0 OR a.kind=?) AND (?='' OR a.place=?)
            AND (?='' OR a.source=?) AND (?=0 OR a.pairKey<>'') AND (?='' OR substr(a.captured,1,7)=?))
          SELECT id,name,bytes,status,pairKey FROM catalog WHERE (?=0 OR status=?) ORDER BY )SQL";
        sql+=filter.sort==Sort::Name?"name COLLATE NOCASE":filter.sort==Sort::Size?"bytes":"captured";
        sql+=filter.descending?" DESC,id DESC":" ASC,id ASC";
        sql+=" LIMIT ? OFFSET ?";
        const int kind=filter.kind?int(*filter.kind):0, status=int(filter.status);
        Statement stmt(db.raw(),sql.c_str(),profile,kind,kind,filter.place,filter.place,filter.source,
                       filter.source,filter.paired,filter.month,filter.month,status,status,limit,offset);
        std::vector<Row> result;
        while (stmt.row()) result.push_back({stmt.number(),stmt.text(1),stmt.number(2),
                                             Status(stmt.number(3)),stmt.text(4)});
        return result;
    }
    bool paused() const { return db.scalar("SELECT paused FROM profiles WHERE id=?",profile)!=0; }
    // Only use a trusted shared component ID here. Same filename is insufficient.
    PairStatus livePhoto(const Text& key) const {
        require(!key.empty(),"missing pair key");
        Statement q(db.raw(), R"SQL(
          SELECT a.kind, a.ambiguous, j.state='review',
                 j.state='done' AND r.asset IS NOT NULL AND c.present=1
          FROM assets a LEFT JOIN jobs j ON j.asset=a.id LEFT JOIN receipts r ON r.asset=a.id
          LEFT JOIN temp.checked c ON c.asset=a.id
          WHERE a.profile=? AND a.pairKey<>'' AND a.pairKey=?
        )SQL",profile,key);
        unsigned photos=0,videos=0;
        bool pending=false;
        while(q.row()){
            if(q.number(1) || q.number(2))return PairStatus::Review;
            photos+=Kind(q.number())==Kind::Photo;
            videos+=Kind(q.number())==Kind::Video;
            pending|=!q.number(3);
        }
        if(photos>1 || videos>1)return PairStatus::Review;
        if(!photos || !videos)return PairStatus::Incomplete;
        return pending?PairStatus::Pending:PairStatus::Verified;
    }
    void pause(bool value) { db.run("UPDATE profiles SET paused=? WHERE id=?",value,profile); }
    Id receipts() const {
        return db.scalar("SELECT count(*) FROM receipts JOIN assets ON id=asset WHERE profile=?",profile);
    }
    Id confirmations() const {
        return db.scalar("SELECT count(*) FROM events e JOIN assets a ON a.id=e.asset WHERE a.profile=?",profile);
    }
};
} // namespace zenith::iphone
