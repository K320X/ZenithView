// An explicit click is the only way to open the default USB resource for viewing.
// Keep one owner of WPD. The UI acquires a read-only handle before we release
// the temporary. Closing either process cannot leave a named file behind once
// the last handle is gone. Nothing enters the destination, queue or receipts.
#pragma once
template<class Phone>
static bool sendDetail(Phone& phone,const Scan& rows,const string& key,unsigned i){
    const auto& file=rows.files.at(i);
    const char* status="unavailable";
    HRESULT error=S_OK;
    bool providerStarted=false;
    for(unsigned attempt=0;attempt<2;++attempt)try{
        // The previous stream and temporary have left scope. Ask the window
        // again before touching the device, so Esc also cancels a retry.
        error=S_OK;
        Provider<Phone> provider{phone,file,wideKey(key),{0,true}};
        if(attempt)Sleep(240);
        provider.progress.progress(0,attempt!=0);
        if(attempt)phone.renewThumbnails();
        const auto root=dataRoot();
        auto pin=z::directory(root);
        z::directoryId(root);
        ULARGE_INTEGER available{};
        constexpr uint64_t reserve=64ull*1024*1024;
        if(!GetDiskFreeSpaceExW(root.c_str(),&available,nullptr,nullptr))z::diskError();
        if(available.QuadPart<*file.size+reserve)throw z::Interruption::DiskFull;
        GUID token{};
        wchar_t value[40]{};
        if(FAILED(CoCreateGuid(&token)) || !StringFromGUID2(token,value,40))throw z::Interruption::Destination;
        const wstring label(value);
        auto path=root/(L"vista-"+label+L".tmp");
        z::File out(CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_DELETE,
            nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED|
            FILE_FLAG_DELETE_ON_CLOSE|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
        auto source=provider.begin();
        providerStarted=true;
        std::vector<BYTE> buffer(z::blockSize);
        for(;;){
            DWORD got=source.read(buffer.data(),z::blockSize);
            if(!got)break;
            DWORD written=0;
            if(!WriteFile(out.get(),buffer.data(),got,&written,nullptr))z::diskError();
            if(written!=got)throw z::Interruption::DiskFull;
        }
        if(source.seen!=*file.size)throw ViewProblem{"short"};
        std::cout<<"VIEWFILE "<<i<<' '<<string(label.begin(),label.end())<<'\n';
        string reply;
        status=std::getline(std::cin,reply) && reply=="TAKEN"?"ok":"cancelled";
        break;
    }catch(ViewProblem e){
        status=e.status;
        if(!e.retry || providerStarted)break;
    }catch(study::Failure e){
        error=e.error;
        if(error==E_ACCESSDENIED || error==STG_E_ACCESSDENIED){status="locked";break;}
        if(error==HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED)){status="disconnected";break;}
        if(error==static_cast<HRESULT>(0x80042007)){status="short";break;}
        else if(error==HRESULT_FROM_WIN32(ERROR_BUSY) || error==HRESULT_FROM_WIN32(ERROR_NOT_READY))status="busy";
        else if(!std::strcmp(e.stage,"source-open"))status="open";
        else if(!std::strcmp(e.stage,"read")){status="read";break;}
        else status="metadata";
        if(providerStarted)break;
    }catch(z::Interruption e){
        status=e==z::Interruption::Paused?"cancelled":e==z::Interruption::DiskFull?"space":
               e==z::Interruption::Destination?"local":"unavailable";
        break;
    }catch(const std::exception&){status="local";break;}
    std::cout<<"VIEWEND "<<i<<' '<<status;
    if(FAILED(error))std::cout<<" 0x"<<std::hex<<static_cast<unsigned long>(error)<<std::dec;
    std::cout<<'\n';
    // A cancelled or failed transfer must release the stream before the
    // inventory checks the connection and reads any further folder IDs.
    return !providerStarted || !std::strcmp(status,"ok");
}

// After an interrupted resource read, the next metadata request can be busy
// or incomplete. Probe other known rows because the user can edit or remove
// any one of them on the phone. Never retry a different device or lost access.
template<class Phone>
static void resumeAfterPreview(Phone& phone,const Scan& rows,const string& key,unsigned viewed){
    size_t cursor=0;
    for(unsigned attempt=0;attempt<3;++attempt){
        if(windowGone())throw std::runtime_error("gallery pipe closed");
        try{
            if(attempt)phone.recoverInventory();
            auto serial=phone.currentSerial();
            if(serial.empty())continue;
            ensure(key==study::fingerprint("serial",serial),"wrong-device");
            if(cursor==viewed && (attempt==0 || rows.files.size()>2))cursor=(cursor+1)%rows.files.size();
            const auto& known=rows.files[cursor];
            cursor=(cursor+1)%rows.files.size();
            if(sameObject(known,phone.item(known.id)))return;
        }catch(study::Failure e){
            if(!std::strcmp(e.stage,"wrong-device") || e.error==E_ACCESSDENIED || e.error==STG_E_ACCESSDENIED ||
               e.error==HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED) ||
               e.error==static_cast<HRESULT>(0x802a0002))throw;
        }
    }
    throw study::Failure{"lost-inventory",E_FAIL};
}
