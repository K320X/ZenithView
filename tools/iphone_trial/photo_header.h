// Read only the bounded beginning of one image. Unsupported, ambiguous or
// incomplete metadata leaves the tile untouched. No pixel or file writes.
#pragma once
#include <span>
namespace photo_header {
using Bytes=std::span<const BYTE>;
struct Pose {unsigned exif=0,w=0,h=0;};
inline unsigned number(Bytes b,size_t at,unsigned length,bool le=false){
    if(at>b.size() || length>b.size()-at)return 0;
    unsigned n=0;
    for(unsigned i=0;i<length;++i)n=(n<<8)|b[at+(le?length-1-i:i)];
    return n;
}
inline bool tag(Bytes b,size_t pos,const char* s,size_t count=4){
    return pos<=b.size() && count<=b.size()-pos && !std::memcmp(b.data()+pos,s,count);
}
inline Pose tiff(Bytes b){
    bool little=tag(b,0,"II",2);
    if((!little && !tag(b,0,"MM",2)) || number(b,2,2,little)!=42)return {};
    size_t base=number(b,4,4,little);
    if(base<8 || base+2>b.size())return {};
    unsigned n=number(b,base,2,little);
    if(n>(b.size()-base-2)/12)return {};
    Pose pose;
    for(size_t p=base+2;n--;p+=12){
        unsigned key=number(b,p,2,little),type=number(b,p+2,2,little);
        if((type!=3 && type!=4) || number(b,p+4,4,little)!=1)continue;
        unsigned value=number(b,p+8,type==3?2:4,little);
        if(key==274 && value>=1 && value<=8)pose.exif=value;
        if(key==256)pose.w=value;
        if(key==257)pose.h=value;
    }
    return pose;
}
inline Pose jpeg(Bytes b){
    Pose pose;
    for(size_t p=2;p<b.size() && b[p]==0xff;){
        while(p<b.size() && b[p]==0xff)++p;
        if(p>=b.size())break;
        unsigned id=b[p++];
        if(id==0xda || id==0xd9)break;
        if(id==1 || (id>=0xd0 && id<=0xd7))continue;
        unsigned n=number(b,p,2);
        if(n<2 || n>b.size()-p)break;
        if(id==0xe1 && n>=8 && tag(b,p+2,"Exif\0\0",6))
            pose.exif=tiff(b.subspan(p+8,n-8)).exif;
        if(id>=0xc0 && id<=0xc3 && n>=8){pose.h=number(b,p+3,2);pose.w=number(b,p+5,2);}
        p+=n;
    }
    return pose;
}
inline Pose png(Bytes b){
    Pose pose;
    for(size_t p=8;p+12<=b.size();){
        unsigned n=number(b,p,4);
        if(n>b.size()-p-12 || tag(b,p+4,"IDAT"))break;
        if(tag(b,p+4,"IHDR") && n>=8){pose.w=number(b,p+8,4);pose.h=number(b,p+12,4);}
        if(tag(b,p+4,"eXIf"))pose.exif=tiff(b.subspan(p+8,n)).exif;
        p+=n+12;
    }
    return pose;
}
// HEIF associates properties with individual images (including thumbnails,
// depth maps and grid tiles). Only consult those of the primary item.
inline Bytes box(Bytes& list){
    size_t n=number(list,0,4);
    if(n<8 || n>list.size()){list={};return {};}
    auto found=list.first(n);
    list=list.subspan(n);return found;
}
inline Bytes child(Bytes list,const char* type){
    while(!list.empty()){
        auto b=box(list);
        if(tag(b,4,type))return b.subspan(8);
    }
    return {};
}
inline Pose heif(Bytes b){
    auto meta=child(b,"meta");
    if(meta.size()<4)return {};
    auto id=child(meta.subspan(4),"pitm"),props=child(meta.subspan(4),"iprp");
    if(id.size()<6 || id[0]>1)return {};
    auto primary=number(id,4,id[0]?4:2);
    auto links=child(props,"ipma"),data=child(props,"ipco");
    if(!primary || links.size()<8 || links[0]>1 || data.empty())return {};
    unsigned idLen=links[0]?4:2,indexLen=(links[3]&1)?2:1;
    auto count=number(links,4,4);
    size_t p=8;
    for(;count && p+idLen<links.size();--count){
        auto item=number(links,p,idLen);p+=idLen;
        unsigned n=links[p++];
        if(n*indexLen>links.size()-p)return {};
        if(item!=primary){p+=n*indexLen;continue;}
        std::vector<Bytes> entries(1);
        while(!data.empty())entries.push_back(box(data));
        Pose pose;
        for(;n--;p+=indexLen){
            unsigned index=number(links,p,indexLen)&(indexLen==2?32767:127);
            if(index>=entries.size())return {};
            auto entry=entries[index];
            if(tag(entry,4,"ispe") && entry.size()>=20){
                pose.w=number(entry,12,4);pose.h=number(entry,16,4);
            }
            if(tag(entry,4,"imir"))return {}; // never guess a compound transform
            if(tag(entry,4,"irot")){
                if(pose.exif || entry.size()!=9 || entry[8]>3)return {};
                constexpr unsigned rotation[]={1,8,3,6};
                pose.exif=rotation[entry[8]];
            }
        }
        return pose;
    }
    return {};
}
inline Pose inspect(Bytes b){
    if(tag(b,0,"\xff\xd8",2))return jpeg(b);
    if(tag(b,0,"\x89PNG\r\n\x1a\n",8))return png(b);
    if(tag(b,4,"ftyp"))return heif(b);
    return tiff(b);
}
} // namespace photo_header
