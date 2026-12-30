#pragma once

#include "image_loader.h"
#include <array>

namespace Edit {
// ISO BMFF/QuickTime track header. Only an unambiguous, single video track
// with an orthogonal display matrix can be edited. No media samples move.
struct Movie {
    using Matrix=std::array<uint8_t,36>;
    Stamp stamp;
    uint64_t offset=0;
    Matrix raw{};
    UINT orientation=1;
    uint32_t width=0, height=0;
    bool truncated=false;
    bool Valid() const { return offset!=0; }
    static bool IsReflection(UINT o) { return o==2 || o==4 || o==5 || o==7; }
    bool Reflected() const { return IsReflection(orientation); }
    // Applied to the unrotated pixels, in the same order in the player
    // and in an exported copy. A mirror is horizontal in display space.
    static const char* PixelFilter(UINT o) {
        constexpr const char* filters[]={"","", "hflip","hflip,vflip","vflip",
            "transpose=clock,hflip","transpose=clock","transpose=cclock,hflip","transpose=cclock"};
        return o<=8 ? filters[o] : "";
    }
    int Angle() const {
        constexpr int cw[]={0,0,0,180,180,90,90,270,270};
        return cw[orientation];
    }

    static uint32_t U32(const uint8_t* b) {
        return (uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|b[3];
    }
    static bool Read(HANDLE h,uint64_t pos,void* data,DWORD n) {
        LARGE_INTEGER where{}; where.QuadPart=pos;
        DWORD got=0;
        return SetFilePointerEx(h,where,nullptr,FILE_BEGIN) && ReadFile(h,data,n,&got,nullptr) && got==n;
    }
    struct Box { uint64_t pos=0,end=0; };
    struct Reader {
        HANDLE h;
        int remaining=8192;
        bool shortMediaBox=false;
        bool Next(Box& range,Box& box,char (&tag)[5]) {
            uint8_t head[16]{};
            const auto start=range.pos, bytes=range.end-start;
            if (--remaining<0 || bytes<8 || !Read(h,start,head,8)) return false;
            memcpy(tag,head+4,4);
            uint64_t size=U32(head);
            unsigned header=8;
            if (size==0) size=bytes;
            else if (size==1) {
                if (bytes<16 || !Read(h,start+8,head+8,8)) return false;
                header=16;
                size=(uint64_t(U32(head+8))<<32)|U32(head+12);
            }
            if (size<header) return false;
            if (size>bytes) {
                shortMediaBox=!memcmp(tag,"mdat",4) || !memcmp(tag,"moov",4);
                return false;
            }
            box={start+header,start+size};
            range.pos=box.end;
            return true;
        }
        bool Find(Box range,const char* name,Box& out) {
            Box b; char tag[5]{};
            while (range.pos<range.end) {
                if (!Next(range,b,tag)) return false;
                if (!memcmp(tag,name,4)) {
                    if (out.pos) return false;
                    out=b;
                }
            }
            return out.pos!=0;
        }
        uint64_t HeaderMatrix(Box b, bool track) {
            uint8_t version=0;
            if (b.end<=b.pos || !Read(h,b.pos,&version,1) || version>1) return 0;
            const auto at=b.pos+(track ? 40 : 36)+12*version;
            return at+(track ? 44 : 36)<=b.end ? at : 0;
        }
    };

    Matrix Encode(UINT o) const {
        const auto m=OrientationMatrix(o);
        const int unit=65536;
        // Container matrices use row vectors. Translate the upper-left
        // corner back to zero in the displayed frame (16.16 fixed point).
        const uint32_t cells[9]={
            uint32_t(m.a*unit),uint32_t(m.c*unit),0,
            uint32_t(m.b*unit),uint32_t(m.d*unit),0,
            m.a<0 ? width : m.b<0 ? height : 0,
            m.c<0 ? width : m.d<0 ? height : 0,0x40000000u};
        Matrix result{};
        for (int i=0;i<36;i++) result[i]=uint8_t(cells[i/4]>>(24-8*(i%4)));
        return result;
    }

    static Movie Open(const std::wstring& path) {
        const auto ext=ToLowerW(std::filesystem::path(path).extension().wstring());
        if (ext!=L".mp4" && ext!=L".mov" && ext!=L".m4v" && ext!=L".3gp" && ext!=L".3g2") return {};
        return ReadTrack(path);
    }

    // Exports are verified before the temporary file gets a media extension.
    static Movie ReadTrack(const std::wstring& path) {
        Handle f(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            nullptr,OPEN_EXISTING,FILE_FLAG_RANDOM_ACCESS,nullptr));
        if (!f) return {};
        Movie result;
        result.stamp=Stamp::Read(f.h);
        Reader r{f.h};
        Box moov,mvhd;
        if (!r.Find({0,result.stamp.size},"moov",moov)) {
            // Only a top-level media box extending beyond EOF is evidence
            // of missing bytes. Unsupported track layouts are not enough.
            result.truncated=r.shortMediaBox;
            return result;
        }
        if (!r.Find(moov,"mvhd",mvhd)) return {};
        const auto global=r.HeaderMatrix(mvhd,false);
        Matrix identity{};
        if (!global || !Read(f.h,global,identity.data(),36) || identity!=result.Encode(1)) return {};
        char tag[5]{};
        while (moov.pos<moov.end) {
            Box track,media,handler,tkhd;
            if (!r.Next(moov,track,tag)) return {};
            if (memcmp(tag,"trak",4)) continue;
            if (!r.Find(track,"mdia",media) || !r.Find(media,"hdlr",handler) ||
                handler.end-handler.pos<12 || !Read(f.h,handler.pos+8,tag,4)) return {};
            if (memcmp(tag,"vide",4)) continue;
            if (result.Valid() || !r.Find(track,"tkhd",tkhd)) return {};
            result.offset=r.HeaderMatrix(tkhd,true);
            uint8_t dims[8]{};
            if (!result.offset || !Read(f.h,result.offset,result.raw.data(),36) ||
                !Read(f.h,result.offset+36,dims,8)) return {};
            result.width=U32(dims);
            result.height=U32(dims+4);
            if (!result.width || !result.height || result.width>INT32_MAX || result.height>INT32_MAX) return {};
            UINT o=1;
            for (;o<=8;++o) {
                auto expected=result.Encode(o);
                if (expected==result.raw) break;
                // FFmpeg also writes matrices with the origin left at zero.
                memset(expected.data()+24,0,8);
                if (expected==result.raw) break;
            }
            if (o>8) return {};
            result.orientation=o;
        }
        return result;
    }

    enum class Result { Saved, Failed, Busy, Changed, CheckFile };
    Result Save(const std::wstring& path,UINT target,const Matrix& next) {
        if (!Valid() || !Writable(path)) return Result::Failed;
        if (!stamp.Matches(path)) return Result::Changed;
        // Deny other writers and renames for the duration of this small edit.
        Handle f(CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                             OPEN_EXISTING,FILE_FLAG_WRITE_THROUGH,nullptr));
        if (!f) return GetLastError()==ERROR_SHARING_VIOLATION ? Result::Busy : Result::Failed;
        if (Stamp::Read(f.h)!=stamp) return Result::Changed;
        Matrix check{};
        if (!Read(f.h,offset,check.data(),36) || check!=raw) return Result::Changed;
        auto put=[&](const Matrix& m) {
            LARGE_INTEGER where{}; where.QuadPart=offset;
            DWORD wrote=0;
            return SetFilePointerEx(f.h,where,nullptr,FILE_BEGIN) && WriteFile(f.h,m.data(),36,&wrote,nullptr)
                && wrote==36 && FlushFileBuffers(f.h) && Read(f.h,offset,check.data(),36) && check==m;
        };
        if (!put(next)) {
            if (!put(raw)) return Result::CheckFile;
            return Result::Failed;
        }
        raw=next;
        orientation=target;
        CloseHandle(f.h); f.h=INVALID_HANDLE_VALUE;
        stamp=Stamp::Read(path);
        Notify(path);
        return Result::Saved;
    }
};
}
