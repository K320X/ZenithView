#pragma once
#include "thumb_worker.h"
#include <propsys.h>
#include <propvarutil.h>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <deque>

namespace AudioView {
struct Track {
    std::wstring title,artist,album;
    double seconds=0;
    ThumbnailBitmapData pixels{};
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
};

// Read only visible rows and the playing track, never the entire music collection.
// Shell calls may block on a disconnected drive; no UI pointers leave this class.
class Library {
    struct Pending {
        std::mutex lock;
        std::deque<std::wstring> jobs;
        std::unordered_map<std::wstring,std::shared_ptr<Track>> ready;
        bool running=false,stop=false;
    };
    std::shared_ptr<Pending> pool;
    std::unordered_map<std::wstring,std::shared_ptr<Track>> cache;
    static std::shared_ptr<Track> Read(const std::wstring& path) {
        auto row=std::make_shared<Track>();
        Microsoft::WRL::ComPtr<IShellItem2> item;
        if(SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item)))){
            auto text=[&](PCWSTR name,std::wstring& out){
                PROPERTYKEY k{};PROPVARIANT p{};
                if(SUCCEEDED(PSGetPropertyKeyFromName(name,&k)) && SUCCEEDED(item->GetProperty(k,&p))){
                    PWSTR s=nullptr;
                    if(SUCCEEDED(PropVariantToStringAlloc(p,&s))&&s){out=s;CoTaskMemFree(s);}
                }
                PropVariantClear(&p);
            };
            text(L"System.Title",row->title);
            text(L"System.Music.Artist",row->artist);
            text(L"System.Music.AlbumTitle",row->album);
            PROPERTYKEY k{};ULONGLONG ticks=0;
            if(SUCCEEDED(PSGetPropertyKeyFromName(L"System.Media.Duration",&k))&&
               SUCCEEDED(item->GetUInt64(k,&ticks)))row->seconds=ticks/1.e7;
        }
        ShellThumbnail(path,128,128,row->pixels);
        return row;
    }
    static void Run(std::shared_ptr<Pending> work) {
        const auto hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        for(;;){
            std::wstring path;
            {
                std::lock_guard guard(work->lock);
                if(work->stop || work->jobs.empty()){work->running=false;break;}
                path=std::move(work->jobs.front());work->jobs.pop_front();
            }
            auto entry=Read(path);
            std::lock_guard guard(work->lock);
            if(!work->stop)work->ready[path]=std::move(entry);
        }
        if(SUCCEEDED(hr))CoUninitialize();
    }
public:
    ~Library(){Clear();}
    void Clear(){
        if(pool){
            auto old=std::move(pool);std::lock_guard guard(old->lock);old->stop=true;
        }
        cache.clear();
    }
    void ResetBitmaps(){for(auto& it:cache)if(it.second)it.second->bitmap.Reset();}
    void Update(){
        if(!pool)return;
        std::lock_guard guard(pool->lock);
        for(auto& [key,v]:pool->ready)cache[key]=std::move(v);
        pool->ready.clear();
        if(cache.size()>180){
            for(auto i=cache.begin();i!=cache.end()&&cache.size()>100;){
                if(i->second)i=cache.erase(i);else ++i;
            }
        }
    }
    Track* Get(const std::wstring& path,ID2D1RenderTarget* canvas,bool current=false){
        auto it=cache.find(path);
        if(it==cache.end()){
            if(!pool)pool=std::make_shared<Pending>();
            std::lock_guard guard(pool->lock);
            if(pool->jobs.size()>=48&&!current)return nullptr;
            cache.emplace(path,nullptr);
            if(current)pool->jobs.push_front(path);else pool->jobs.push_back(path);
            if(!pool->running){
                pool->running=true;
                try{std::thread(Run,pool).detach();}catch(...){pool->running=false;}
            }
            return nullptr;
        }
        auto t=it->second.get();
        if(t&&!t->bitmap&&t->pixels.width&&canvas){
            const auto& p=t->pixels;
            const auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
            canvas->CreateBitmap(D2D1::SizeU(p.width,p.height),p.pixels.data(),4*p.width,props,&t->bitmap);
        }
        return t;
    }
};
}
