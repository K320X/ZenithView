// Read-only WPD adapter for the bounded study. No media paths are taken from the device.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <portabledeviceapi.h>
#include <portabledevice.h>
#include <propkey.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cwctype>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace study {
using Microsoft::WRL::ComPtr;
using std::wstring;
using std::vector;
using std::optional;
struct Failure {
    const char* stage;
    HRESULT error;
};
inline void check(HRESULT hr,const char* stage) {
    if(FAILED(hr)) throw Failure{stage,hr};
}
inline void ensure(bool ok,const char* stage) {
    if(!ok) throw Failure{stage,E_FAIL};
}
inline void report(Failure e) {
    std::cout<<"stage="<<e.stage<<" hr=0x"<<std::hex<<static_cast<unsigned long>(e.error)<<std::dec<<'\n';
}
struct Apartment {
    Apartment(){ check(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"COM"); }
    ~Apartment(){ CoUninitialize(); }
};
template<class T> ComPtr<T> create(REFCLSID clsid) {
    ComPtr<T> p;
    check(CoCreateInstance(clsid,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(p.GetAddressOf())),"COM-create");
    return p;
}
struct Strings {
    vector<LPWSTR> ids;
    explicit Strings(size_t n):ids(n,nullptr){}
    ~Strings(){ for(auto s:ids) CoTaskMemFree(s); }
};
inline wstring getString(IPortableDeviceValues* values,REFPROPERTYKEY key){
    LPWSTR p=nullptr;
    auto hr=values->GetStringValue(key,&p);
    std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> guard(p,CoTaskMemFree);
    return SUCCEEDED(hr) && p ? p : L"";
}
inline optional<uint64_t> getSize(IPortableDeviceValues* values,REFPROPERTYKEY key){
    ULONGLONG n=0;
    if(SUCCEEDED(values->GetUnsignedLargeIntegerValue(key,&n))) return n;
    return {};
}
inline wstring lower(wstring s){
    for(auto& c:s) c=static_cast<wchar_t>(std::towlower(c));
    return s;
}
inline vector<wstring> appleDevices(){
    auto manager=create<IPortableDeviceManager>(CLSID_PortableDeviceManager);
    check(manager->RefreshDeviceList(),"device-refresh");
    DWORD count=0;
    check(manager->GetDevices(nullptr,&count),"device-count");
    if(!count) return {};
    ensure(count<1024,"device-count-limit");
    Strings all(count);
    auto hr=manager->GetDevices(all.ids.data(),&count);
    check(hr,"device-enumeration");
    ensure(hr==S_OK && count<=all.ids.size(),"device-list-changed");
    vector<wstring> out;
    for(DWORD i=0;i<count;++i){
        ensure(all.ids[i]!=nullptr,"null-device");
        if(lower(all.ids[i]).starts_with(L"\\\\?\\usb#vid_05ac&")) out.emplace_back(all.ids[i]);
    }
    return out;
}
inline wstring selectedPhone(){
    wchar_t pnp[1024]{};
    DWORD n=GetEnvironmentVariableW(L"ZV_PROBE_PHONE",pnp,DWORD(std::size(pnp)));
    ensure(n && n<std::size(pnp),"missing-physical-selection");
    auto key=lower(pnp);
    ensure(key.starts_with(L"usb\\vid_05ac&"),"non-apple-selection");
    std::replace(key.begin(),key.end(),L'\\',L'#');
    return L"\\\\?\\"+key+L"#";
}
inline wstring onePhone(const wstring& prefix){
    auto ids=appleDevices();
    if(!prefix.empty()) std::erase_if(ids,[&](const auto& id){return !lower(id).starts_with(prefix);});
    ensure(!ids.empty(),"waiting-iphone");
    ensure(ids.size()==1,"ambiguous-apple-devices");
    return ids[0];
}
inline auto keys(std::initializer_list<PROPERTYKEY> fields){
    auto list=create<IPortableDeviceKeyCollection>(CLSID_PortableDeviceKeyCollection);
    for(const auto& key:fields) check(list->Add(key),"property-key");
    return list;
}
struct Item {
    wstring id,parent,puid,name;
    wstring directoryKey;
    bool conflict=false,duplicateName=false,legacyName=false,possibleLive=false;
    bool fallbackName=false;
    GUID type{},format{},category{};
    optional<uint64_t> size;
    optional<double> modified;
    optional<bool> canDelete;
    bool folder() const {
        return type==WPD_CONTENT_TYPE_FOLDER || type==WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT;
    }
    wstring ext() const {
        auto sep=name.rfind(L'.');
        return sep==wstring::npos ? L"" : lower(name.substr(sep));
    }
    wstring stem() const { return lower(name.substr(0,name.rfind(L'.'))); }
    bool image() const {
        auto e=ext();
        return e==L".heic" || e==L".heif" || e==L".jpg" || e==L".jpeg" || e==L".png" || e==L".dng" ||
               e==L".gif" || e==L".webp";
    }
    bool video() const { auto e=ext(); return e==L".mov" || e==L".mp4" || e==L".m4v"; }
    bool sidecar() const { return ext()==L".aae"; }
    // Never print a free-form extension or name.
    const char* kind() const {
        auto e=ext();
        if(e==L".heic" || e==L".heif") return "HEIF";
        if(e==L".jpg" || e==L".jpeg") return "JPEG";
        if(e==L".png") return "PNG";
        if(e==L".gif") return "GIF";
        if(e==L".webp") return "WebP";
        if(e==L".dng") return "DNG";
        if(e==L".mov") return "MOV";
        if(e==L".mp4" || e==L".m4v") return "MP4";
        if(e==L".aae") return "AAE";
        return "other";
    }
    bool sameMetadata(const Item& b) const {
        return name==b.name && type==b.type && format==b.format && size==b.size && modified==b.modified;
    }
};
struct Scan {
    vector<Item> files;
    unsigned folders=0,storage=0,errors=0;
    bool bounded=false;
    unsigned retries=0;
};

// An incomplete final page can still contain IDs. Process those before S_FALSE.
template<class Enumerator,class Visitor>
void forEachId(Enumerator& enumeration,Visitor visit){
    for(;;){
        Strings batch(8);
        DWORD n=0;
        HRESULT hr=enumeration.Next(DWORD(batch.ids.size()),batch.ids.data(),&n);
        check(hr,"next-batch");
        ensure(n<=batch.ids.size() && (n || hr==S_FALSE),"malformed-batch");
        for(DWORD i=0;i<n;++i){
            ensure(batch.ids[i]!=nullptr,"missing-id");
            if(!visit(batch.ids[i])) return;
        }
        if(hr==S_FALSE) return;
    }
}

// Fetch the *entire* ID list before publishing rows for a folder. A driver
// can fail halfway through Next. No partial IDs have been published on retry,
// and no enumeration is alive when the UI asks for a resource.
struct NoGallery { void operator()(const Scan&)const{} };
template<class Phone,class Progress,class Between=NoGallery>
Scan fullInventory(Phone& phone,Progress progress,Between between={}){
    Scan scan;
    std::set<wstring> visited;
    struct Folder { wstring id,path; };
    vector<Folder> todo{{WPD_DEVICE_OBJECT_ID,L""}},revisit;
    std::map<wstring,std::set<wstring>> firstPass;
    // Retry an isolated folder/property failure once. Bound recovery work
    // across a broken session instead of sleeping for every remaining file.
    auto read=[&](auto fetch,auto& out){
        for(int pass=0;pass<2;++pass){
            try{
                out=fetch();
                return true;
            }catch(Failure e){
                if(e.error==E_ACCESSDENIED || e.error==HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED) ||
                   e.error==static_cast<HRESULT>(0x802a0002))throw;
                if(pass || scan.retries>=8){
                    if(!scan.folders || scan.errors>=2)throw Failure{"lost-inventory",e.error};
                    ++scan.errors;
                    return false;
                }
            }
            ++scan.retries;
            progress(scan);
            phone.recoverInventory();
            ensure(!phone.serial.empty() && phone.currentSerial()==phone.serial,"wrong-device");
        }
        return false;
    };
    while(!todo.empty() || !revisit.empty()){
        bool recheck=todo.empty();
        auto& pending=recheck?revisit:todo;
        auto [dir,path]=std::move(pending.back());
        pending.pop_back();
        if(!recheck && !visited.insert(dir).second){++scan.errors;continue;}
        auto offset=todo.size();
        vector<wstring> children;
        progress(scan);
        if(!read([&]{return phone.childIds(dir,[&]{progress(scan);});},children))continue;
        // Only here and after item() returns. The heartbeat inside Next
        // must never start a second transaction on this connection.
        between(scan);
        if(!recheck)++scan.folders;
        // A successful but short final page is indistinguishable from the
        // end of a directory. Recheck IDs only, never re-read matching items.
        if(!recheck)revisit.push_back({dir,path});
        std::set<wstring> checked;
        for(const auto& id:children){
            progress(scan);
            if(recheck && !checked.insert(id).second){++scan.errors;continue;}
            if(recheck && firstPass[dir].erase(id))continue;
            if(!recheck && !firstPass[dir].insert(id).second){++scan.errors;continue;}
            Item x;
            if(!read([&]{
                auto result=phone.item(id);
                // iOS projects its month folders directly under Storage,
                // even if their declared parent is a virtual DCIM container.
                // Never relax the parent check for an actual photo or video.
                ensure(result.folder() || result.parent.empty() || result.parent==dir,"unexpected-parent");
                return result;
            },x))continue;
            if(x.folder()){
                if(x.category==WPD_FUNCTIONAL_CATEGORY_STORAGE)++scan.storage;
                if(x.type==WPD_CONTENT_TYPE_FOLDER || x.category==WPD_FUNCTIONAL_CATEGORY_STORAGE ||
                   x.category==GUID_NULL){
                    // Never use a phone-supplied folder as a Windows path.
                    auto next=path;
                    if(x.type==WPD_CONTENT_TYPE_FOLDER)next+=std::to_wstring(x.name.size())+L":"+x.name;
                    todo.push_back({x.id,std::move(next)});
                }
            }else if(x.image() || x.video()){
                x.directoryKey=path;
                scan.files.push_back(std::move(x));
            }
            between(scan);
        }
        if(recheck && !firstPass[dir].empty())++scan.errors;
        // Internal Storage exposes month folders. Start with the latest and
        // ask once more for siblings added while the phone was indexing.
        std::stable_sort(todo.begin()+offset,todo.end(),
            [](const Folder& a,const Folder& b){return a.path<b.path;});
    }
    return scan;
}

struct PhoneInfo {
    uint64_t capacity=0,freeBytes=0;
    int battery=-1;
};
class Session {
    friend struct PhotoRemovalPort;
    ComPtr<IPortableDevice> device_;
    ComPtr<IPortableDeviceContent> content_;
    ComPtr<IPortableDeviceProperties> properties_;
    ComPtr<IPortableDeviceResources> resources_;
    ComPtr<IPortableDeviceKeyCollection> itemKeys_;
    auto values(const wstring& id,IPortableDeviceKeyCollection* list) const {
        ComPtr<IPortableDeviceValues> v;
        // S_FALSE is normal when only part of the requested fields are supported.
        check(properties_->GetValues(id.c_str(),list,&v),"object-properties");
        ensure(v.Get()!=nullptr,"empty-properties");
        return v;
    }
public:
    wstring serial,model;
    const char* protocol="other/unknown";
    explicit Session(const wstring& pnp,bool inspectPermissions=false){
        auto options=create<IPortableDeviceValues>(CLSID_PortableDeviceValues);
        check(options->SetStringValue(WPD_CLIENT_NAME,L"ZenithView USB study"),"client-name");
        check(options->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS,GENERIC_READ),"client-read-only");
        check(options->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,SECURITY_IMPERSONATION),"client-qos");
        device_=create<IPortableDevice>(CLSID_PortableDeviceFTM);
        check(device_->Open(pnp.c_str(),options.Get()),"open-read-only");
        renewThumbnails();
        auto info=values(WPD_DEVICE_OBJECT_ID,keys({WPD_DEVICE_MODEL,WPD_DEVICE_PROTOCOL,WPD_DEVICE_SERIAL_NUMBER}).Get());
        model=getString(info.Get(),WPD_DEVICE_MODEL);
        ensure(lower(model).find(L"iphone")!=wstring::npos,"not-identifiable-as-iphone");
        auto proto=lower(getString(info.Get(),WPD_DEVICE_PROTOCOL));
        if(proto.find(L"ptp")!=wstring::npos) protocol="PTP";
        else if(proto.find(L"mtp")!=wstring::npos) protocol="MTP";
        serial=getString(info.Get(),WPD_DEVICE_SERIAL_NUMBER);
        itemKeys_=keys({WPD_OBJECT_CONTENT_TYPE,WPD_OBJECT_FORMAT,WPD_OBJECT_ORIGINAL_FILE_NAME,
                        WPD_OBJECT_NAME,WPD_OBJECT_SIZE,WPD_OBJECT_PERSISTENT_UNIQUE_ID,
                        WPD_OBJECT_DATE_MODIFIED,WPD_OBJECT_PARENT_ID,WPD_FUNCTIONAL_OBJECT_CATEGORY});
        if(inspectPermissions)check(itemKeys_->Add(WPD_OBJECT_CAN_DELETE),"delete-property");
    }
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    wstring currentSerial() const {
        auto info=values(WPD_DEVICE_OBJECT_ID,keys({WPD_DEVICE_SERIAL_NUMBER}).Get());
        return getString(info.Get(),WPD_DEVICE_SERIAL_NUMBER);
    }
    // Refresh dependent interfaces on the current open connection. Do not
    // close a device while a folder enumerator or a transfer may depend on it.
    void renewThumbnails(){
        ComPtr<IPortableDeviceContent> content;
        ComPtr<IPortableDeviceProperties> properties;
        ComPtr<IPortableDeviceResources> resources;
        check(device_->Content(&content),"content");
        check(content->Properties(&properties),"properties");
        check(content->Transfer(&resources),"resources");
        content_=std::move(content);properties_=std::move(properties);resources_=std::move(resources);
    }
    // Never fall back to WPD_RESOURCE_DEFAULT while listing thumbnails.
    vector<BYTE> thumbnail(const Item& x) const {
        constexpr DWORD limit=512*1024;
        ComPtr<IPortableDeviceValues> attrs;
        if(SUCCEEDED(resources_->GetResourceAttributes(x.id.c_str(),WPD_RESOURCE_THUMBNAIL,&attrs)) && attrs &&
           getSize(attrs.Get(),WPD_RESOURCE_ATTRIBUTE_TOTAL_SIZE).value_or(0)>limit)return {};
        DWORD hint=0;
        ComPtr<IStream> input;
        if(FAILED(resources_->GetStream(x.id.c_str(),WPD_RESOURCE_THUMBNAIL,STGM_READ,&hint,&input)) || !input)
            return {};
        vector<BYTE> buffer;
        vector<BYTE> chunk(std::min<DWORD>(64*1024,hint?hint:64*1024));
        bool overflow=false;
        for(;;){
            ULONG got=0;
            DWORD ask=static_cast<DWORD>(chunk.size());
            HRESULT hr=input->Read(chunk.data(),ask,&got);
            if(FAILED(hr) || got>ask)return {};
            // Some devices omit the length. Finish a thumbnail response
            // before the next request, but never retain more than 512 KiB.
            if(buffer.size()+got>limit)overflow=true;
            if(!overflow)buffer.insert(buffer.end(),chunk.begin(),chunk.begin()+got);
            if(!got || hr==S_FALSE)break;
        }
        if(overflow || buffer.size()<12)return {};
        bool jpeg=buffer[0]==0xff && buffer[1]==0xd8;
        bool png=buffer[0]==0x89 && buffer[1]=='P' && buffer[2]=='N' && buffer[3]=='G';
        bool webp=buffer[0]=='R' && buffer[1]=='I' && buffer[2]=='F' && buffer[3]=='F' &&
                  buffer[8]=='W' && buffer[9]=='E' && buffer[10]=='B' && buffer[11]=='P';
        if(!jpeg && !png && !webp)return {};
        return buffer;
    }
    // Ask only for properties of a visible item, not the prefetch margin.
    // Dimensions help distinguish a rotated thumbnail from encoded pixels.
    unsigned photoOrientation(const Item& x,unsigned& width,unsigned& height) const {
        auto v=values(x.id,keys({PKEY_Photo_Orientation,WPD_MEDIA_WIDTH,WPD_MEDIA_HEIGHT,
                                PKEY_Image_HorizontalSize,PKEY_Image_VerticalSize}).Get());
        DWORD w=0,h=0;
        auto pair=[&](REFPROPERTYKEY X,REFPROPERTYKEY Y){
            return v->GetUnsignedIntegerValue(X,&w)==S_OK && v->GetUnsignedIntegerValue(Y,&h)==S_OK && w && h;
        };
        if(pair(WPD_MEDIA_WIDTH,WPD_MEDIA_HEIGHT) || pair(PKEY_Image_HorizontalSize,PKEY_Image_VerticalSize)){
            width=w;height=h;
        }
        PROPVARIANT value{};
        unsigned code=0;
        if(v->GetValue(PKEY_Photo_Orientation,&value)==S_OK){
            if(value.vt==VT_UI2)code=value.uiVal;
            if(value.vt==VT_UI4)code=value.ulVal;
            if(value.vt==VT_UI1)code=value.bVal;
            if(value.vt==VT_I2 && value.iVal>0)code=value.iVal;
            if(value.vt==VT_I4 && value.lVal>0)code=value.lVal;
        }
        PropVariantClear(&value);
        return code<=8?code:0;
    }
    PhoneInfo details() const {
        PhoneInfo out;
        try{
            auto info=values(WPD_DEVICE_OBJECT_ID,keys({WPD_DEVICE_POWER_LEVEL}).Get());
            DWORD n=0;
            if(info->GetUnsignedIntegerValue(WPD_DEVICE_POWER_LEVEL,&n)==S_OK && n<=100)out.battery=int(n);
        }catch(Failure){}
        // Only ask for the storage object. Do not enumerate folders or media here.
        try{
            ComPtr<IPortableDeviceCapabilities> caps;
            ComPtr<IPortableDevicePropVariantCollection> ids;
            check(device_->Capabilities(&caps),"capabilities");
            check(caps->GetFunctionalObjects(WPD_FUNCTIONAL_CATEGORY_STORAGE,&ids),"storage");
            DWORD n=0;
            if(ids->GetCount(&n)!=S_OK || n!=1)return out;
            PROPVARIANT value{};
            auto hr=ids->GetAt(0,&value);
            wstring id=SUCCEEDED(hr) && value.vt==VT_LPWSTR && value.pwszVal?value.pwszVal:L"";
            PropVariantClear(&value);
            if(id.empty())return out;
            auto storage=values(id,keys({WPD_STORAGE_CAPACITY,WPD_STORAGE_FREE_SPACE_IN_BYTES}).Get());
            auto size=getSize(storage.Get(),WPD_STORAGE_CAPACITY);
            auto free=getSize(storage.Get(),WPD_STORAGE_FREE_SPACE_IN_BYTES);
            if(size && *size && free && *free<=*size && *size<=INT64_MAX){
                out.capacity=*size;out.freeBytes=*free;
            }
        }catch(Failure){}
        return out;
    }
    wstring suggestedName() const {
        return getString(values(WPD_DEVICE_OBJECT_ID,keys({WPD_DEVICE_FRIENDLY_NAME}).Get()).Get(),
                         WPD_DEVICE_FRIENDLY_NAME);
    }
    void close(){
        resources_.Reset(); properties_.Reset(); content_.Reset();
        if(device_){device_->Close();device_.Reset();}
    }
    ~Session(){close();}
    Item item(const wstring& id) const {
        auto v=values(id,itemKeys_.Get());
        Item x;
        x.id=id;
        x.parent=getString(v.Get(),WPD_OBJECT_PARENT_ID);
        x.puid=getString(v.Get(),WPD_OBJECT_PERSISTENT_UNIQUE_ID);
        x.name=getString(v.Get(),WPD_OBJECT_ORIGINAL_FILE_NAME);
        BOOL allowed=FALSE;
        if(v->GetBoolValue(WPD_OBJECT_CAN_DELETE,&allowed)==S_OK)x.canDelete=allowed!=FALSE;
        if(x.name.empty()){x.name=getString(v.Get(),WPD_OBJECT_NAME);x.fallbackName=true;}
        check(v->GetGuidValue(WPD_OBJECT_CONTENT_TYPE,&x.type),"missing-object-type");
        v->GetGuidValue(WPD_OBJECT_FORMAT,&x.format);
        if(x.type==WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT)
            v->GetGuidValue(WPD_FUNCTIONAL_OBJECT_CATEGORY,&x.category);
        x.size=getSize(v.Get(),WPD_OBJECT_SIZE);
        PROPVARIANT date{};
        if(SUCCEEDED(v->GetValue(WPD_OBJECT_DATE_MODIFIED,&date)) && date.vt==VT_DATE)
            x.modified=date.date;
        PropVariantClear(&date);
        return x;
    }
    // Only the interactive inventory uses this path. The diagnostic sample
    // keeps its original limits, including cancellation inside a page.
    template<class Pulse>
    vector<wstring> childIds(const wstring& dir,Pulse pulse) const {
        ComPtr<IEnumPortableDeviceObjectIDs> enumeration;
        check(content_->EnumObjects(0,dir.c_str(),nullptr,&enumeration),"enumerate");
        ensure(enumeration.Get()!=nullptr,"null-enumeration");
        vector<wstring> ids;
        forEachId(*enumeration.Get(),[&](LPCWSTR id){
            ids.emplace_back(id);
            if(ids.size()%8==0)pulse();
            return true;
        });
        return ids;
    }
    void recoverInventory(){
        Sleep(240);
        renewThumbnails();
    }
    template<class Progress,class Between> Scan libraryListing(Progress progress,Between between){
        return fullInventory(*this,progress,between);
    }
    Scan sampleListing() const {
        Scan scan;
        std::set<wstring> visited;
        // Bound both the metadata read and the number of returned IDs. No whole-library walk.
        auto walk=[&](auto&& self,const wstring& dir,unsigned depth)->void{
            if(scan.bounded || scan.folders>=32){scan.bounded=true;return;}
            if(depth>8 || !visited.insert(dir).second){ ++scan.errors; return; }
            ComPtr<IEnumPortableDeviceObjectIDs> enumeration;
            check(content_->EnumObjects(0,dir.c_str(),nullptr,&enumeration),"enumerate");
            ++scan.folders;
            ensure(enumeration.Get()!=nullptr,"null-enumeration");
            forEachId(*enumeration.Get(),[&](LPCWSTR id){
                try {
                    auto x=item(id);
                    if(x.folder()){
                        if(x.category==WPD_FUNCTIONAL_CATEGORY_STORAGE) ++scan.storage;
                        if(x.type==WPD_CONTENT_TYPE_FOLDER || x.category==WPD_FUNCTIONAL_CATEGORY_STORAGE ||
                           x.category==GUID_NULL) self(self,x.id,depth+1);
                    } else scan.files.push_back(std::move(x));
                } catch(Failure e) { ++scan.errors; report(e); }
                scan.bounded=scan.bounded || scan.folders>=32 || scan.files.size()>=64 || scan.errors>=4;
                return !scan.bounded;
            });
        };
        walk(walk,WPD_DEVICE_OBJECT_ID,0);
        return scan;
    }
    optional<Item> lookup(const wstring& puid) const {
        if(puid.empty()) return {};
        auto from=create<IPortableDevicePropVariantCollection>(CLSID_PortableDevicePropVariantCollection);
        PROPVARIANT pv{};
        pv.vt=VT_LPWSTR;
        pv.pwszVal=const_cast<LPWSTR>(puid.c_str()); // Add copies the value.
        check(from->Add(&pv),"puid-input");
        ComPtr<IPortableDevicePropVariantCollection> to;
        check(content_->GetObjectIDsFromPersistentUniqueIDs(from.Get(),&to),"puid-lookup");
        ensure(to.Get()!=nullptr,"no-puid-result");
        PROPVARIANT result{};
        check(to->GetAt(0,&result),"puid-output");
        wstring id;
        if(result.vt==VT_LPWSTR && result.pwszVal) id=result.pwszVal;
        PropVariantClear(&result);
        if(id.empty()) return {};
        return item(id);
    }
    optional<uint64_t> resourceSize(const Item& x) const {
        ComPtr<IPortableDeviceValues> attrs;
        auto hr=resources_->GetResourceAttributes(x.id.c_str(),WPD_RESOURCE_DEFAULT,&attrs);
        if(FAILED(hr) || !attrs) return {};
        return getSize(attrs.Get(),WPD_RESOURCE_ATTRIBUTE_TOTAL_SIZE);
    }
    ComPtr<IStream> open(const Item& x,DWORD& hint) const {
        ComPtr<IStream> s;
        check(resources_->GetStream(x.id.c_str(),WPD_RESOURCE_DEFAULT,STGM_READ,&hint,&s),"source-open");
        ensure(s.Get()!=nullptr,"no-stream");
        return s;
    }
};
inline void summarize(const Scan& scan){
    unsigned photos=0,videos=0,edits=0,known=0,puid=0,same=0,large=0,dated=0;
    std::set<wstring> unique;
    for(const auto& x:scan.files){
        photos+=x.image(); videos+=x.video(); edits+=x.sidecar(); known+=x.size.has_value();
        if(!x.puid.empty()){ ++puid; unique.insert(x.puid); same+=x.id==x.puid; }
        large+=x.video() && x.size.value_or(0)>(uint64_t{1}<<32);
        dated+=x.modified.has_value();
    }
    std::cout<<"limited_scan storage="<<scan.storage<<" folders="<<scan.folders<<" files="<<scan.files.size()
             <<" photos="<<photos<<" videos="<<videos<<" sidecars="<<edits<<" large_videos="<<large
             <<" errors="<<scan.errors<<" stopped_at_limit="<<scan.bounded<<'\n'
             <<"known_sizes="<<known<<" modified_dates="<<dated<<" puid="<<puid
             <<" unique_puid="<<unique.size()<<" puid_same_as_session_id="<<same<<'\n';
}
} // namespace study
