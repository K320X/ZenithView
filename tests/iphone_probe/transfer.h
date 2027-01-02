// Streaming and verification used by the same synthetic and WPD tests.
// No resource names from the phone become Windows paths.
#pragma once
#include "wpd_source.h"
#include "digest.h"
#include <cstring>

namespace study {
constexpr uint64_t MiB=1024ull*1024;
constexpr uint64_t boundary=4096*MiB;
constexpr uint64_t sampleLimit=128*MiB;
constexpr uint64_t largeLimit=8*boundary;
constexpr ULONG maxBlock=ULONG(MiB);
constexpr ULONG minBlock=64*1024;
constexpr ULONG stripeSize=4096;

struct LargeProgress {
    ULONGLONG last=GetTickCount64();
    void update(const char* stage,uint64_t done,uint64_t total){
        if(total<=boundary || GetTickCount64()-last<5000) return;
        std::cout<<' '<<stage<<"_percent="<<(done*100/total)<<'\n';
        last=GetTickCount64();
    }
};

struct Handle {
    HANDLE value;
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    explicit Handle(HANDLE h):value(h){
        if(h==INVALID_HANDLE_VALUE) throw Failure{"local-open",HRESULT_FROM_WIN32(GetLastError())};
    }
    ~Handle(){ CloseHandle(value); }
};
inline wstring tempFile(){
    GUID g{};
    check(CoCreateGuid(&g),"temporary-id");
    wchar_t text[40]{};
    ensure(StringFromGUID2(g,text,40)>0,"temporary-name");
    return wstring(L"zv-")+text+L".partial";
}
struct Temporary {
    // Deletion on last handle close includes abnormal process exit. Never replace a file.
    Handle file{CreateFileW(tempFile().c_str(),GENERIC_WRITE|DELETE,FILE_SHARE_READ|FILE_SHARE_DELETE,
                          nullptr,CREATE_NEW,FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_DELETE_ON_CLOSE,nullptr)};
    void write(const BYTE* data,ULONG n){
        DWORD done=0;
        if(!WriteFile(file.value,data,n,&done,nullptr))
            throw Failure{"local-write",HRESULT_FROM_WIN32(GetLastError())};
        ensure(done==n,"short-write");
    }
    void verify(uint64_t expected,const std::string& digest){
        if(!FlushFileBuffers(file.value)) throw Failure{"flush",HRESULT_FROM_WIN32(GetLastError())};
        Handle reader(ReOpenFile(file.value,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                  FILE_FLAG_SEQUENTIAL_SCAN));
        LARGE_INTEGER size{};
        ensure(GetFileSizeEx(reader.value,&size) && uint64_t(size.QuadPart)==expected,"disk-length");
        vector<BYTE> buffer(maxBlock);
        Sha hash;
        uint64_t seen=0;
        LargeProgress progress;
        for(;;){
            DWORD count=0;
            if(!ReadFile(reader.value,buffer.data(),maxBlock,&count,nullptr))
                throw Failure{"disk-reread",HRESULT_FROM_WIN32(GetLastError())};
            if(!count) break;
            hash.add(buffer.data(),count);
            seen+=count;
            progress.update("verifying",seen,expected);
        }
        ensure(seen==expected && hash.end()==digest,"disk-hash");
    }
};

// A small set of fingerprints provides independent checks of IStream::Seek.
// Only hashes survive the sequential read, never the contents of the windows.
struct Stripe {
    uint64_t pos;
    ULONG size;
    vector<BYTE> window;
    std::string digest;
    void append(uint64_t start,const BYTE* data,ULONG n){
        auto left=std::max(start,pos),right=std::min(start+n,pos+size);
        if(left>=right) return;
        window.insert(window.end(),data+(left-start),data+(right-start));
        if(window.size()==size){
            Sha h; h.add(window.data(),size); digest=h.end();
            SecureZeroMemory(window.data(),window.size());
            window.clear();
        }
    }
};
inline vector<Stripe> positions(uint64_t size){
    ensure(size>0,"empty-resource");
    ULONG len=ULONG(std::min<uint64_t>(stripeSize,size));
    std::set<uint64_t> pos{0,(size-len)/2,size-len};
    if(size>boundary){
        pos.insert(boundary-len);
        pos.insert(boundary);
    }
    vector<Stripe> stripes;
    for(auto offset:pos)
        stripes.push_back({offset,ULONG(std::min<uint64_t>(len,size-offset)),{},{}});
    return stripes;
}
struct Verified {
    std::string digest;
    vector<Stripe> stripes;
    uint64_t bytes=0;
    const char* signature="unknown";
};
inline const char* identify(const BYTE* p,ULONG n){
    if(n>=3 && p[0]==0xff && p[1]==0xd8 && p[2]==0xff) return "JPEG";
    if(n>=8 && !std::memcmp(p,"\x89PNG\r\n\x1a\n",8)) return "PNG";
    if(n>=12 && !std::memcmp(p+4,"ftyp",4)){
        if(!std::memcmp(p+8,"hei",3) || !std::memcmp(p+8,"mif1",4)) return "HEIF";
        if(!std::memcmp(p+8,"qt  ",4)) return "QuickTime";
        return "ISO-BMFF";
    }
    if(n>=4 && (!std::memcmp(p,"II*\0",4) || !std::memcmp(p,"MM\0*",4))) return "TIFF-family";
    if(n>=5 && !std::memcmp(p,"<?xml",5)) return "XML";
    return "unknown";
}
inline uint64_t expectedSize(const Item& x,optional<uint64_t> resource,uint64_t limit){
    ensure(x.size && *x.size>0 && *x.size<=limit,"unknown-or-unsafe-length");
    ensure(!resource || *resource==*x.size,"conflicting-lengths");
    return *x.size;
}

template<class Reader,class Writer>
Verified pump(Reader& s,Writer& out,uint64_t expected,ULONG hint){
    ensure(expected && expected<=largeLimit,"read-limit");
    Verified v;
    v.stripes=positions(expected);
    auto block=std::clamp<ULONG>(hint,minBlock,maxBlock);
    LargeProgress progress;
    vector<BYTE> data(block);
    Sha hash;
    for(;;){
        // Ask for one extra byte at the end so overlong responses cannot be confirmed.
        ULONG want=ULONG(std::min<uint64_t>(block,expected-v.bytes+1));
        ULONG n=0;
        auto hr=s.Read(data.data(),want,&n);
        check(hr,"usb-read");
        ensure((hr==S_OK || hr==S_FALSE) && n<=want && n<=expected-v.bytes,"excess-or-invalid-read");
        if(n){
            if(!v.bytes) v.signature=identify(data.data(),n);
            out.write(data.data(),n);
            hash.add(data.data(),n);
            for(auto& stripe:v.stripes) stripe.append(v.bytes,data.data(),n);
            v.bytes+=n;
            progress.update("copying",v.bytes,expected);
        }
        // S_FALSE with bytes is a valid final packet. S_OK with zero also ends WPD streams.
        if(hr==S_FALSE || !n) break;
    }
    ensure(v.bytes==expected,"premature-eof");
    for(const auto& stripe:v.stripes) ensure(!stripe.digest.empty(),"incomplete-stripe");
    v.digest=hash.end();
    out.verify(v.bytes,v.digest);
    return v;
}

template<class Reader> void checkSeeking(Reader& stream,const Verified& ref){
    // End, middle, beginning. This includes backwards movement.
    for(auto it=ref.stripes.rbegin();it!=ref.stripes.rend();++it){
        LARGE_INTEGER where{}; where.QuadPart=LONGLONG(it->pos);
        ULARGE_INTEGER got{};
        check(stream.Seek(where,STREAM_SEEK_SET,&got),"seek-unsupported");
        ensure(got.QuadPart==it->pos,"seek-position");
        std::array<BYTE,stripeSize> buf{};
        ULONG n=0;
        check(stream.Read(buf.data(),it->size,&n),"seek-read");
        ensure(n==it->size,"seek-short");
        Sha hash; hash.add(buf.data(),n);
        ensure(hash.end()==it->digest,"seek-mismatch");
    }
}
} // namespace study
