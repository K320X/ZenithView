// Shared by the copy engine and read-only transport study.
#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <stdexcept>
#include <string>

namespace zenith::iphone {
struct Sha {
    BCRYPT_HASH_HANDLE h=nullptr;
    Sha(const Sha&)=delete;
    Sha& operator=(const Sha&)=delete;
    static void require(bool ok,const char* why){ if(!ok) throw std::runtime_error(why); }
    Sha(){ require(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&h,nullptr,0,nullptr,0,0)>=0,"sha init"); }
    ~Sha(){ BCryptDestroyHash(h); }
    void add(BYTE* p,DWORD n){ require(BCryptHashData(h,p,n,0)>=0,"sha input"); }
    std::string end(){
        std::array<BYTE,32> bytes{};
        require(BCryptFinishHash(h,bytes.data(),DWORD(bytes.size()),0)>=0,"sha result");
        std::string result;
        for(auto b:bytes){
            constexpr char digits[]="0123456789abcdef";
            result+=digits[b>>4]; result+=digits[b&15];
        }
        return result;
    }
};
} // namespace zenith::iphone
