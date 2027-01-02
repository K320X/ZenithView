// Device and directory identity are independent of all display preferences.
#pragma once
struct Settings {
    fs::path path;
    wstring model,color,target;
    int order=0;
    bool automatic=false,configured=false;
    z::Layout layout() const {
        using L=z::Level;
        switch(order){
            case 1:return {L"",{L::Year,L::Month}};
            case 3:return {L"",{L::Type}};
            case 4:return {L"",{L::Year,L::Month,L::Type}};
            default:return {};
        }
    }
};
static string field(const wstring& text){return text.empty()?"-":encode(text);}
static std::vector<z::File> pinFolder(const fs::path& path){
    ensure(path.is_absolute() && path==path.lexically_normal() && path.has_filename() &&
           path.root_name().wstring().size()==2 && GetDriveTypeW(path.root_path().c_str())==DRIVE_FIXED,
           "wrong-destination");
    std::vector<z::File> pins;
    auto at=path.root_path();
    for(const auto& part:path.relative_path()){
        ensure(z::safeName(part.native()),"wrong-destination");
        at/=part;pins.push_back(z::directory(at));
    }
    return pins;
}
static Settings loadSettings(int id){
    Settings settings;
    auto path=dataRoot()/L"destinos.db";
    if(!id)return settings;
    settings.path=folderFor(id);
    if(!fs::exists(path))return settings;
    checkLocalFile(path);
    sqlite3* ptr=nullptr;
    auto u=path.u8string();
    auto rc=sqlite3_open_v2(reinterpret_cast<const char*>(u.c_str()),&ptr,
                          SQLITE_OPEN_READONLY|SQLITE_OPEN_NOFOLLOW,nullptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> db(ptr,sqlite3_close);
    ensure(rc==SQLITE_OK,"lookup");
    z::Statement old(ptr,"SELECT target FROM bindings WHERE id=?",id);
    if(!old.row())return settings;
    settings.target=old.text();
    z::Statement schema(ptr,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='phone_options'");
    if(!schema.row())return settings;
    z::Statement pref(ptr,"SELECT path,model,color,layout,automatic FROM phone_options WHERE id=? AND target=?",
                      id,settings.target);
    if(pref.row()){
        settings.path=pref.text();settings.model=pref.text(1);settings.color=pref.text(2);
        settings.order=int(pref.number(3));
        if(settings.order==2)settings.order=1; // Retired daily option, leave existing files intact.
        ensure(settings.order>=0 && settings.order<=4,"unknown-layout");
        settings.automatic=pref.number(4)==1;
        settings.configured=true;
    }
    return settings;
}
static Settings saveSettings(int id,const Settings& old,Settings next){
    auto path=dataRoot()/L"destinos.db";
    checkLocalFile(path);
    auto lock=createLocal(dataRoot()/L"Copias");
    if(next.path.empty())next.path=folderFor(id);
    if(!old.target.empty() && !_wcsicmp(old.path.c_str(),next.path.c_str())){
        ensure(fs::is_directory(next.path) && z::directoryId(next.path)==old.target,"wrong-destination");
    }else if(next.path==folderFor(id) && !fs::exists(next.path)){
        ensure(CreateDirectoryW(next.path.c_str(),nullptr)!=FALSE,"wrong-destination");
    }else if(next.path==folderFor(id) && old.target.empty()){
        ensure(false,"wrong-destination");
    }
    auto pins=pinFolder(next.path);
    next.target=z::directoryId(next.path);
    ensure(next.target!=z::directoryId(dataRoot()) && next.target!=z::directoryId(dataRoot()/L"Copias"),"wrong-destination");
    z::Database db(path);
    db.sql("CREATE TABLE IF NOT EXISTS bindings(id INTEGER PRIMARY KEY,target TEXT NOT NULL UNIQUE)");
    db.sql("CREATE TABLE IF NOT EXISTS phone_options(id INTEGER PRIMARY KEY,target TEXT NOT NULL,"
           "path TEXT NOT NULL,model TEXT NOT NULL,color TEXT NOT NULL,layout INTEGER NOT NULL,automatic INTEGER NOT NULL)");
    db.atomic([&]{
        ensure(!db.scalar("SELECT count(*) FROM bindings WHERE target=? AND id<>?",next.target,id),"wrong-destination");
        db.run("INSERT INTO bindings(id,target) VALUES(?,?) ON CONFLICT(id) DO UPDATE SET target=excluded.target",
               id,next.target);
        db.run("INSERT OR REPLACE INTO phone_options VALUES(?,?,?,?,?,?,?)",id,next.target,next.path.native(),
               next.model,next.color,next.order,next.automatic);
    });
    next.configured=true;
    return next;
}
static void sendConfig(int id,const wstring& alias,const Settings& s){
    std::cout<<"CONFIG "<<id<<' '<<field(alias)<<' '<<field(s.path.native())<<' '<<field(s.model)
             <<' '<<field(s.color)<<' '<<s.order<<' '<<s.automatic<<' '<<s.configured<<'\n';
}
static bool registeredForAuto(const wstring& pnp){
    auto root=dataRoot(),reg=root/L"perfiles.db";
    if(!fs::exists(reg))return false;
    auto dir=z::directory(root);
    checkLocalFile(reg);
    auto adapter=study::fingerprint("pnp",pnp);
    for(const auto& profile:study::Profiles(reg,false).list())
        if(profile.adapter==adapter)return loadSettings(profile.id).automatic;
    return false;
}
