// Only compiled into the synthetic test reader. No WPD adapter is created.
#pragma once
#include <fstream>
struct FakePhone {
    wstring serial=fs::exists("another-phone")?L"fixture-alternate":L"fixture-device";
    wstring model=fs::exists("model-known")?L"Apple iPhone 15 Pro":L"Apple iPhone";
    study::PhoneInfo details()const{return {256000000000,68000000000,76};}
    FakePhone(){
        if(fs::exists("legacy-fixture")){
            z::Database db(dataRoot()/L"destinos.db");
            db.sql("DROP TABLE IF EXISTS phone_options");
        }
    }
    unsigned opens=0;
    unsigned renewals=0;
    bool stale=fs::exists("stale-thumbnails");
    bool removalTest=fs::exists("removal-test");
    bool interactive=fs::exists("interactive-list"),inEnumeration=false;
    bool cancelTest=fs::exists("cancel-test");
    unsigned inventoryRecoveries=0;
    void recoverInventory(){
        ++inventoryRecoveries;
        if(cancelTest)std::cout<<"TEST_RECOVERY "<<inventoryRecoveries<<'\n';
    }
    bool denied=false;
    std::set<wstring> removed;
    bool samePhone()const{return !fs::exists("remove-other");}
    bool begin()const{return removalTest && samePhone() && !fs::exists("remove-denied");}
    unsigned folderReads=0;
    template<class Pulse> std::vector<wstring> childIds(const wstring&,Pulse pulse){
        ++folderReads;
        if(removed.count(L"96") && ((folderReads==2 && fs::exists("live-side-effect")) ||
                                   (folderReads==3 && fs::exists("live-late"))))removed.insert(L"97");
        if(folderReads==5 && fs::exists("late-after-last"))removed.insert(L"45");
        std::vector<wstring> ids;
        inEnumeration=true;
        // A short first pass is repaired by the ID-only repeat. The last
        // object must reach the window even if a preview was cancelled.
        unsigned count=interactive && folderReads==1?156:157;
        for(unsigned i=0;i<count;++i){
            if(interactive && i%8==0)pulse();
            if(!removed.count(std::to_wstring(i)))ids.push_back(std::to_wstring(i));
        }
        inEnumeration=false;
        if(folderReads>1 && fs::exists("new-photo"))ids.push_back(L"new");
        return ids;
    }
    bool eraseOne(const Item& x){
        if(!removalTest || !samePhone() || removed.count(x.id))throw std::runtime_error("invalid simulated request");
        std::ofstream("mock-requests",std::ios::app)<<std::stoi(x.id)<<'\n';
        if(fs::exists("remove-ongoing"))Sleep(400);
        if(fs::exists("request-denied")){denied=true;return false;}
        if(fs::exists("second-denied") && !removed.empty())return removalReply(S_FALSE,1,VT_ERROR,E_ACCESSDENIED);
        if(fs::exists("missing-result"))return removalReply(S_OK,0,VT_EMPTY,S_OK);
        if(!fs::exists("still-listed"))removed.insert(x.id);
        return removalReply(S_OK,1,VT_ERROR,S_OK);
    }
    void renewThumbnails(){++renewals;if(!fs::exists("locked-device"))stale=false;}
    uint64_t payload=0;
    ~FakePhone(){std::cout<<"TEST_TOTAL "<<opens<<' '<<payload<<'\n';}
    wstring currentSerial()const{
        if(cancelTest && opens && !inventoryRecoveries){
            if(fs::exists("empty-once"))return {};
            if(fs::exists("busy-once"))throw study::Failure{"serial",HRESULT_FROM_WIN32(ERROR_BUSY)};
            if(fs::exists("after-unplug"))throw study::Failure{"serial",HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED)};
            if(fs::exists("after-denied"))throw study::Failure{"serial",E_ACCESSDENIED};
        }
        return fs::exists("switch-after-open") && opens?L"replacement":serial;
    }
    wstring suggestedName()const{return L"iPhone de prueba";}
    static fs::path previewFile(int n){
        return n==0?L"detail.jpg":n==1?L"detail.mov":L"";
    }
    template<class Progress,class Between> Scan libraryListing(Progress progress,Between between){
        if(interactive){
            // Use the production folder walk and checkpoints, not the flat
            // fixtures below used by the copy and removal scenarios.
            auto result=study::fullInventory(*this,progress,[&](const Scan& rows){
                ensure(!inEnumeration,"turn-with-open-enumerator");
                between(rows);
                if(rows.files.size()%4==0)Sleep(rows.files.size()>=100?140:105);
            });
            ensure(inventoryRecoveries==1 && folderReads==2,"interactive-scan-recovery");
            return result;
        }
        Scan scan;
        int count=fs::exists("small-set")?7:fs::exists("many-items")?10003:157;
        bool slow=fs::exists("slow-list");
        for(int i=0;i<count;++i){
            scan.files.push_back(fileAt(i));scan.folders=unsigned(i/17+1);
            progress(scan);
            between(scan);
            if(slow && i==23)Sleep(950);
        }
        if(fs::exists("partial-list"))scan.errors=1;
        return scan;
    }
    Item fileAt(int i)const{
        Item file;
        if(i%3!=2)file.canDelete=i%3==0;
        file.id=std::to_wstring(i);
        if(!fs::exists("no-date"))file.modified=46000.25+i+(fs::exists("fresh-date")?5:0);
        file.name=L"IMG_"+std::to_wstring(3000+i)+(i%3==1?L".MOV":i%3==2?L".HEIC":L".JPG");
        if(i==100)file.name=L"TEST_100.gif";
        if(i==101)file.name=L"TEST_101.WEBP";
        if(i==98)file.name=L"TEST_098.DNG";
        if(i==96)file.name=L"TEST_PAIR.HEIC";
        if(i==97)file.name=L"TEST_PAIR.MOV";
        if(i==2)file.name=L"Montaña 夏.HEIC";
        file.size=(i==15?5ull*1024*1024*1024:i==14?0:uint64_t(70001+i*19337));
        if(i>=20 && i<26 && fs::exists("large-set"))file.size=24ull*1024*1024;
        if(i==12 || i==13){file.name=L"repeated.JPG";file.size=123;}
        if(fs::exists("folders"))file.directoryKey=L"folder";
        if(i==32 || (i==90 && !fs::exists("single-folder"))){file.name=L"collision.JPG";file.directoryKey=file.id;}
        if((i==0 || i==1) && fs::exists(previewFile(i)))file.size=fs::file_size(previewFile(i));
        if(fs::exists("header-check") && file.image()){
            auto path=fs::path("metadata-"+std::to_string(i%8)+".bin");
            if(fs::exists(path))file.size=fs::file_size(path);
        }
        if(removalTest){
            file.parent=L"folder";file.puid=L"persistent-"+file.id;
            if(i==52)file.name=L"IMG_E3051.JPG";
            if(i==55)file.name=L"IMG_3054.MOV";
            if(i==56)file.name=L"IMG_3054.HEIC";
            file.type=file.image()?WPD_CONTENT_TYPE_IMAGE:WPD_CONTENT_TYPE_VIDEO;
            file.format=WPD_OBJECT_FORMAT_EXIF;
            file.canDelete=true;
            if(i==5)file.canDelete=false;
            if(i==6)file.canDelete.reset();
            if(i==7)file.puid.clear();
        }
        return file;
    }
    Item item(const wstring& id)const{
        if(interactive && id==L"27" && !inventoryRecoveries)
            throw study::Failure{"object-properties",HRESULT_FROM_WIN32(ERROR_BUSY)};
        auto x=fileAt(std::stoi(id));
        if(cancelTest && opens){
            if(fs::exists("after-partial") || (!inventoryRecoveries && fs::exists("partial-once")))x.size.reset();
            if(id==L"0" && fs::exists("reference-deleted"))
                throw study::Failure{"object-properties",HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)};
            if(id==L"0" && fs::exists("reference-edited"))x.name=L"edited.jpg";
        }
        if(removalTest && id==L"1" && fs::exists("remove-switched-id"))x.puid=L"replacement";
        if(fs::exists("metadata-missing") || (!renewals && fs::exists("metadata-retry")))x.modified.reset();
        if(fs::exists("reused-id"))x.name=L"DIFFERENT.JPG";
        return x;
    }
    std::optional<uint64_t> resourceSize(const Item& x)const{
        if(fs::exists("resource-size"))return *x.size+1;
        return x.size;
    }
    unsigned photoOrientation(const Item& x,unsigned& w,unsigned& h)const{
        if(fs::exists("orientation-property")){
            if(x.id==L"0" || x.id==L"3"){w=4032;h=3024;return 6;}
            if(x.id==L"2")return 8;
        }
        return 0;
    }
    std::vector<BYTE> thumbnail(const Item& x)const{
        if(stale || fs::exists("locked-device"))return {};
        auto p=fs::path("thumb-"+std::to_string(std::stoul(x.id)%8)+".jpg");
        if(!fs::exists(p))return {};
        std::ifstream image(p,std::ios::binary);
        return {std::istreambuf_iterator<char>(image),std::istreambuf_iterator<char>()};
    }
    study::ComPtr<IStream> open(const Item& x,DWORD& hint){
        ++opens;
        if(fs::exists("view-locked"))throw study::Failure{"source-open",E_ACCESSDENIED};
        if(!renewals && fs::exists("view-busy"))throw study::Failure{"source-open",HRESULT_FROM_WIN32(ERROR_BUSY)};
        if(fs::exists("view-incomplete"))throw study::Failure{"source-open",static_cast<HRESULT>(0x80042007)};
        if(fs::exists("header-check")){
            if(*x.size>128*1024)throw std::runtime_error("partial original opened for orientation");
            auto path=fs::path("metadata-"+std::to_string(std::stoul(x.id)%8)+".bin");
            if(!x.image())throw std::runtime_error("header for movie");
            if(!fs::exists(path))throw study::Failure{"header",E_ACCESSDENIED};
            study::ComPtr<IStream> stream;
            ensure(SUCCEEDED(SHCreateStreamOnFileEx(path.c_str(),STGM_READ|STGM_SHARE_DENY_WRITE,
                0,FALSE,nullptr,&stream)),"test-header");
            hint=4096;return stream;
        }
        if(fs::exists("forbid-media"))throw std::runtime_error("unexpected USB read");
        if(fs::exists("slow-preview"))Sleep(130);
        auto detail=previewFile(std::stoi(x.id));
        if(!detail.empty() && fs::exists(detail)){
            study::ComPtr<IStream> stream;
            ensure(SUCCEEDED(SHCreateStreamOnFileEx(detail.c_str(),STGM_READ|STGM_SHARE_DENY_WRITE,
                0,FALSE,nullptr,&stream)),"test-detail");
            hint=65536;return stream;
        }
        payload+=*x.size;
        hint=65536;
        if(fs::exists("unplug") && opens==2)throw study::Failure{"unplug",E_FAIL};
        ensure(*x.size<=24ull*1024*1024,"test-size");
        std::vector<BYTE> bytes(size_t(*x.size),BYTE(37+std::stoul(x.id)));
        if(fs::exists("short-always") || (!renewals && fs::exists("short-once")))bytes.resize(bytes.size()/2);
        if(fs::exists("wrong-kind")){bytes[0]=0xff;bytes[1]=0xd8;bytes[2]=0xff;}
        if(fs::exists("new-version"))bytes[bytes.size()/2]^=127;
        if(fs::exists("changed") && opens==2)bytes.back()^=1;
        study::ComPtr<IStream> result;
        result.Attach(SHCreateMemStream(bytes.data(),UINT(bytes.size())));
        ensure(result.Get()!=nullptr,"create-test-stream");
        return result;
    }
};
