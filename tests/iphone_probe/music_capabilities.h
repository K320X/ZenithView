// Read capability lists only. A generic WPD create/delete command does not
// imply permission to manage individual tracks in the iOS Music library.
#pragma once
#include "wpd_source.h"

namespace study::music {
using Values=ComPtr<IPortableDevicePropVariantCollection>;
struct Guids {
    vector<GUID> ids;
    bool complete=false;
    const char* has(REFGUID value) const {
        if(!complete) return "unknown";
        return std::find(ids.begin(),ids.end(),value)!=ids.end() ? "yes" : "no";
    }
};
inline Guids unpack(HRESULT hr,const Values& list){
    DWORD count=0;
    if(hr!=S_OK || !list || list->GetCount(&count)!=S_OK || count>4096) return {};
    Guids result;
    result.ids.reserve(count);
    for(DWORD i=0;i<count;++i){
        PROPVARIANT value{};
        auto code=list->GetAt(i,&value);
        const bool ok=code==S_OK && value.vt==VT_CLSID && value.puuid;
        if(ok) result.ids.push_back(*value.puuid);
        PropVariantClear(&value);
        if(!ok) return {};
    }
    result.complete=true;
    return result;
}
inline void commands(IPortableDeviceCapabilities* caps){
    ComPtr<IPortableDeviceKeyCollection> keys;
    DWORD count=0;
    bool valid=caps->GetSupportedCommands(&keys)==S_OK && keys &&
               keys->GetCount(&count)==S_OK && count<4096;
    bool add=false,remove=false,write=false,commit=false;
    for(DWORD i=0;valid && i<count;++i){
        PROPERTYKEY key{};
        valid=keys->GetAt(i,&key)==S_OK;
        add|=IsEqualPropertyKey(key,WPD_COMMAND_OBJECT_MANAGEMENT_CREATE_OBJECT_WITH_PROPERTIES_AND_DATA);
        write|=IsEqualPropertyKey(key,WPD_COMMAND_OBJECT_MANAGEMENT_WRITE_OBJECT_DATA);
        commit|=IsEqualPropertyKey(key,WPD_COMMAND_OBJECT_MANAGEMENT_COMMIT_OBJECT);
        remove|=IsEqualPropertyKey(key,WPD_COMMAND_OBJECT_MANAGEMENT_DELETE_OBJECTS);
    }
    std::cout<<"generic_object_create="<<(!valid?"unknown":add?"yes":"no")
             <<" write="<<(!valid?"unknown":write?"yes":"no")
             <<" commit="<<(!valid?"unknown":commit?"yes":"no")
             <<" generic_object_delete="<<(!valid?"unknown":remove?"yes":"no")<<"\n";
}
inline void storageAccess(IPortableDeviceCapabilities* caps,IPortableDeviceProperties* properties){
    Values stores;
    DWORD count=0;
    if(caps->GetFunctionalObjects(WPD_FUNCTIONAL_CATEGORY_STORAGE,&stores)!=S_OK || !stores ||
       stores->GetCount(&count)!=S_OK || !count || count>128){
        std::cout<<"storage_access=unknown\n";
        return;
    }
    const auto fields=keys({WPD_STORAGE_ACCESS_CAPABILITY});
    for(DWORD i=0;i<count;++i){
        PROPVARIANT id{};
        ComPtr<IPortableDeviceValues> bag;
        DWORD access=MAXDWORD;
        if(stores->GetAt(i,&id)==S_OK && id.vt==VT_LPWSTR && id.pwszVal &&
           SUCCEEDED(properties->GetValues(id.pwszVal,fields.Get(),&bag)) && bag){
            DWORD value=0;
            if(bag->GetUnsignedIntegerValue(WPD_STORAGE_ACCESS_CAPABILITY,&value)==S_OK) access=value;
        }
        PropVariantClear(&id);
        std::cout<<"storage_access="<<(access==WPD_STORAGE_ACCESS_CAPABILITY_READWRITE?"readwrite":
            access==WPD_STORAGE_ACCESS_CAPABILITY_READ_ONLY_WITHOUT_OBJECT_DELETION?"read-only":
            access==WPD_STORAGE_ACCESS_CAPABILITY_READ_ONLY_WITH_OBJECT_DELETION?"read-only-with-delete":"unknown")<<"\n";
    }
}
inline int inspect(const wstring& phone){
    auto options=create<IPortableDeviceValues>(CLSID_PortableDeviceValues);
    check(options->SetStringValue(WPD_CLIENT_NAME,L"ZenithView audio capabilities"),"client-name");
    check(options->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS,GENERIC_READ),"client-access");
    check(options->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,SECURITY_IMPERSONATION),"client-qos");
    auto device=create<IPortableDevice>(CLSID_PortableDeviceFTM);
    check(device->Open(phone.c_str(),options.Get()),"open-read-only");
    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> properties;
    ComPtr<IPortableDeviceValues> info;
    check(device->Content(&content),"content");
    check(content->Properties(&properties),"properties");
    auto fields=keys({WPD_DEVICE_MODEL,WPD_DEVICE_PROTOCOL});
    check(properties->GetValues(WPD_DEVICE_OBJECT_ID,fields.Get(),&info),"device-info");
    ensure(info && lower(getString(info.Get(),WPD_DEVICE_MODEL)).find(L"iphone")!=wstring::npos,"not-iphone");
    auto protocol=lower(getString(info.Get(),WPD_DEVICE_PROTOCOL));
    std::cout<<"iphone=yes access=read-only protocol="<<(protocol.find(L"ptp")!=wstring::npos?"PTP":
        protocol.find(L"mtp")!=wstring::npos?"MTP":"other")<<"\n";
    ComPtr<IPortableDeviceCapabilities> caps;
    check(device->Capabilities(&caps),"capabilities");
    for(bool storage:{false,true}){
        Values list;
        auto hr=caps->GetSupportedContentTypes(storage ? WPD_FUNCTIONAL_CATEGORY_STORAGE : WPD_FUNCTIONAL_CATEGORY_ALL,&list);
        const auto types=unpack(hr,list);
        std::cout<<(storage?"storage":"all")<<" types="<<types.ids.size()
                 <<" audio="<<types.has(WPD_CONTENT_TYPE_AUDIO)<<" playlist="<<types.has(WPD_CONTENT_TYPE_PLAYLIST)
                 <<" image="<<types.has(WPD_CONTENT_TYPE_IMAGE)<<" video="<<types.has(WPD_CONTENT_TYPE_VIDEO)<<"\n";
        if(hr!=S_OK) report({"content-types",hr});
    }
    for(bool audio:{true,false}){
        Values list;
        auto hr=caps->GetSupportedFormats(audio ? WPD_CONTENT_TYPE_AUDIO : WPD_CONTENT_TYPE_ALL,&list);
        auto formats=unpack(hr,list);
        std::cout<<(audio?"audio":"all")<<" formats="<<formats.ids.size()
                 <<" mp3="<<formats.has(WPD_OBJECT_FORMAT_MP3)<<"\n";
        if(hr!=S_OK) report({"formats",hr});
    }
    commands(caps.Get());
    storageAccess(caps.Get(),properties.Get());
    caps.Reset(); properties.Reset(); content.Reset();
    check(device->Close(),"close-read-only");
    std::cout<<"ios_music_library=unverified\n";
    return 0;
}
inline int selfTest(){
    auto list=create<IPortableDevicePropVariantCollection>(CLSID_PortableDevicePropVariantCollection);
    auto empty=unpack(S_OK,list);
    ensure(empty.complete && empty.ids.empty(),"empty-list");
    GUID mp3=WPD_OBJECT_FORMAT_MP3;
    PROPVARIANT v{};
    v.vt=VT_CLSID; v.puuid=&mp3;
    check(list->Add(&v),"mock-format");
    auto valid=unpack(S_OK,list);
    ensure(std::string(valid.has(WPD_OBJECT_FORMAT_MP3))=="yes","present");
    ensure(std::string(valid.has(WPD_CONTENT_TYPE_AUDIO))=="no","absent");
    for(auto code:{S_FALSE,E_ACCESSDENIED})
        ensure(std::string(unpack(code,list).has(mp3))=="unknown","partial-query");
    ensure(!unpack(S_OK,{}).complete,"missing-list");
    auto invalid=create<IPortableDevicePropVariantCollection>(CLSID_PortableDevicePropVariantCollection);
    PROPVARIANT n{};
    n.vt=VT_UI4;
    check(invalid->Add(&n),"mock-invalid");
    ensure(!unpack(S_OK,invalid).complete,"invalid-format");
    std::cout<<"music_capabilities=pass usb=unused\n";
    return 0;
}
} // namespace study::music
