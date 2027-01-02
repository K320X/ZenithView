#pragma once
// Isolated from copy, preview and restore. The normal session is read-only.
// All identifiers come from the current inventory, never paths supplied by UI.
static bool removable(const Item& x){
    return eligible(x) && x.canDelete.value_or(false) && !x.fallbackName && !x.puid.empty() &&
        !x.parent.empty() && x.parent!=x.id && x.parent!=WPD_DEVICE_OBJECT_ID && x.id!=WPD_DEVICE_OBJECT_ID &&
        x.modified && *x.modified>=1 && *x.modified<2958466 && x.format!=GUID_NULL &&
        ((x.image() && x.type==WPD_CONTENT_TYPE_IMAGE) || (x.video() && x.type==WPD_CONTENT_TYPE_VIDEO));
}
static bool removalReply(HRESULT result,DWORD count,VARTYPE type,SCODE status){
    return result==S_OK && count==1 && type==VT_ERROR && status==S_OK;
}

// Keep possible siblings explicit. This is intentionally broader than the
// Live Photo filter: a JPEG, a HEIC and an edited IMG_E#### can coexist.
static std::vector<size_t> removalGroups(const Scan& scan){
    std::map<std::pair<wstring,wstring>,std::vector<size_t>> groups;
    std::vector<size_t> result(scan.files.size());
    for(size_t i=0;i<scan.files.size();++i){
        const auto& file=scan.files[i];
        auto base=file.stem();
        if(base.size()==9 && base.starts_with(L"img_e") && base.find_first_not_of(L"0123456789",5)==wstring::npos)
            base.erase(4,1);
        groups[{file.parent,base}].push_back(i);
    }
    for(const auto& [key,group]:groups)if(group.size()>1){
        bool image=false,movie=false;
        for(auto index:group){
            image|=scan.files[index].image();
            movie|=scan.files[index].ext()==L".mov";
        }
        if((image && movie) || key.second.starts_with(L"img_"))
            for(auto index:group)result[index]=group.front()+1;
    }
    return result;
}

#ifndef ZV_TRIAL_TEST
namespace study {
struct PhotoRemovalPort {
    Session& phone;
    const wstring& interfaceId;
    bool denied=false;
    bool samePhone(){
        auto devices=appleDevices();
        return devices.size()==1 && devices.front()==interfaceId && !phone.serial.empty() &&
            phone.currentSerial()==phone.serial;
    }
    bool begin(){
        if(!samePhone())return false;
        // No simultaneous device sessions. The caller must exit after this
        // operation, even if opening the dedicated connection fails.
        phone.close();
        auto options=create<IPortableDeviceValues>(CLSID_PortableDeviceValues);
        check(options->SetStringValue(WPD_CLIENT_NAME,L"ZenithView · Eliminar selección"),"name");
        check(options->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS,GENERIC_READ|GENERIC_WRITE),"access");
        check(options->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,SECURITY_IMPERSONATION),"qos");
        phone.device_=create<IPortableDevice>(CLSID_PortableDeviceFTM);
        check(phone.device_->Open(interfaceId.c_str(),options.Get()),"open-removal");
        phone.renewThumbnails();
        if(!samePhone())return false;
        ComPtr<IPortableDeviceCapabilities> caps;
        ComPtr<IPortableDeviceKeyCollection> commands;
        check(phone.device_->Capabilities(&caps),"capabilities");
        if(!caps || caps->GetSupportedCommands(&commands)!=S_OK || !commands)return false;
        DWORD count=0;
        if(commands->GetCount(&count)!=S_OK)return false;
        for(DWORD i=0;i<count;++i){
            PROPERTYKEY k{};
            if(commands->GetAt(i,&k)==S_OK && IsEqualPropertyKey(k,WPD_COMMAND_OBJECT_MANAGEMENT_DELETE_OBJECTS))
                return true;
        }
        return false;
    }
    bool eraseOne(const Item& file){
        auto ids=create<IPortableDevicePropVariantCollection>(CLSID_PortableDevicePropVariantCollection);
        PROPVARIANT id{};id.vt=VT_LPWSTR;id.pwszVal=const_cast<LPWSTR>(file.id.c_str());
        check(ids->Add(&id),"selection");
        ComPtr<IPortableDevicePropVariantCollection> result;
        auto hr=phone.content_->Delete(PORTABLE_DEVICE_DELETE_NO_RECURSION,ids.Get(),&result);
        denied=hr==E_ACCESSDENIED;
        DWORD count=0;
        if(hr!=S_OK || !result || result->GetCount(&count)!=S_OK || count!=1)return false;
        PROPVARIANT v{};
        bool ok=result->GetAt(0,&v)==S_OK && v.vt==VT_ERROR && removalReply(hr,count,v.vt,v.scode);
        PropVariantClear(&v);
        return ok;
    }
};
} // namespace study
#endif

template<class Phone>
static int removeSelection(Phone& phone,const wstring& interfaceId,const Scan& scan,const std::vector<unsigned>& ids){
    unsigned confirmed=0;
    auto done=[&](const char* why){
        std::cout<<"REMOVED "<<confirmed<<' '<<why<<'\n';return 0;
    };
    bool issued=false;
    try{
        std::map<wstring,unsigned> occurrences;
        const auto groups=removalGroups(scan);
        std::map<size_t,unsigned> selected;
        for(const auto& x:scan.files)++occurrences[x.puid];
        for(auto id:ids){
            const auto& file=scan.files.at(id);
            if(!removable(file) || occurrences[file.puid]!=1)return done("protected");
            if(groups[id])++selected[groups[id]];
        }
        for(auto group:groups)if(group && selected.contains(group)){
            if(!selected[group])return done("protected");
            --selected[group];
        }
        GUID nonce{};
        if(CoCreateGuid(&nonce)!=S_OK)return done("protected");
        string token=hex(reinterpret_cast<const BYTE*>(&nonce),sizeof nonce);
        auto permit=[&](const char* step,unsigned n){
            std::cout<<step<<' '<<token<<' '<<n<<'\n';
            string line;
            return std::getline(std::cin,line) && line==string("APPROVE ")+step+" "+token+" "+std::to_string(n) && !windowGone();
        };
        if(!permit("REVIEWED",unsigned(ids.size())))return done("stopped");
#ifdef ZV_TRIAL_TEST
        auto& port=phone;
        (void)interfaceId;
#else
        study::PhotoRemovalPort port{phone,interfaceId};
#endif
        if(!port.begin())return done("protected");
        auto unchanged=[&](const Item& file){
            auto now=phone.item(file.id);
            return removable(now) && sameObject(file,now);
        };
        // Check the entire original selection before sending the first request.
        unsigned checked=0,lastSent=0;
        auto last=GetTickCount64();
        for(auto id:ids){
            if(windowGone())return done("stopped");
            if(!unchanged(scan.files.at(id)))return done("changed");
            ++checked;
            if(checked==ids.size() || checked-lastSent>=16 || GetTickCount64()-last>800){
                if(!permit("REMOVE_CHECK",checked))return done("stopped");
                lastSent=checked;last=GetTickCount64();
            }
        }
        // Compare with the last known state, not a new baseline per item.
        // Additions (a new shot) are harmless. Other disappearances are not.
        std::map<wstring,std::vector<wstring>> folders;
        auto children=[&](const wstring& parent){
            auto list=phone.childIds(parent,[&]{
                if(GetTickCount64()-last>800){
                    std::cout<<"REMOVE_BUSY\n";last=GetTickCount64();
                }
            });
            std::sort(list.begin(),list.end());
            return list;
        };
        auto containsAll=[](const auto& now,const auto& expected){
            return std::includes(now.begin(),now.end(),expected.begin(),expected.end());
        };
        for(auto id:ids){
            const auto& file=scan.files.at(id);
            auto& expected=folders[file.parent];
            auto before=children(file.parent);
            if(!containsAll(before,expected))return done("related");
            expected=std::move(before);
            if(std::erase(expected,file.id)!=1 || !port.samePhone() || !unchanged(file))return done("changed");
            // One fresh acknowledgement per item. Closing the window or stopping
            // the batch can never authorize the following item.
            if(!permit("REMOVE_ONE",id))return done("stopped");
            if(!port.samePhone() || !unchanged(file) || windowGone())return done("changed");
            issued=true;
            if(!port.eraseOne(file)){
                if(port.denied && port.samePhone() && unchanged(file))return done("protected");
                return done("uncertain");
            }
            if(!port.samePhone())return done("uncertain");
            auto after=children(file.parent);
            if(!containsAll(after,expected))return done("related");
            if(std::binary_search(after.begin(),after.end(),file.id))return done("uncertain");
            expected=std::move(after);
            issued=false;
            std::cout<<"REMOVE_OK "<<id<<' '<<++confirmed<<'\n';
        }
#ifndef ZV_TRIAL_TEST
        Sleep(1200); // Some changes to a related object can be delayed.
#endif
        if(!port.samePhone())return done("unavailable");
        for(const auto& [parent,expected]:folders)
            if(!containsAll(children(parent),expected))return done("related");
        return done("ok");
    }catch(...){return done(issued?"uncertain":"unavailable");}
}
