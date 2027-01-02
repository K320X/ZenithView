// Optional, metadata-free WPD discovery. No IPortableDevice, Open, Content
// or media enumeration. Never print device IDs, user names or serial numbers.
#define NOMINMAX
#include <windows.h>
#include <portabledeviceapi.h>
#include <wrl/client.h>
#include <vector>
#include <iostream>

static HRESULT countDevices() {
    Microsoft::WRL::ComPtr<IPortableDeviceManager> manager;
    HRESULT hr=CoCreateInstance(CLSID_PortableDeviceManager,nullptr,CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(manager.GetAddressOf()));
    if(FAILED(hr)) return hr;
    hr=manager->RefreshDeviceList();
    if(FAILED(hr)) return hr;
    DWORD count=0;
    hr=manager->GetDevices(nullptr,&count);
    if(FAILED(hr)) return hr;
    if(count==0){ std::cout<<"WPD=0 AppleUSB=0\n"; return S_OK; }
    std::vector<LPWSTR> ids(count,nullptr);
    hr=manager->GetDevices(ids.data(),&count);
    DWORD actual=0,apple=0;
    for(auto raw:ids){
        if(!raw) continue;
        ++actual;
        // USB vendor only. This is neither a stable key nor proof of access.
        constexpr wchar_t prefix[]=L"\\\\?\\usb#vid_05ac&";
        if(_wcsnicmp(raw,prefix,std::size(prefix)-1)==0) ++apple;
        CoTaskMemFree(raw);
    }
    if(hr!=S_OK || actual!=count) return FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_RETRY);
    std::cout<<"WPD="<<count<<" AppleUSB="<<apple<<". Device sessions opened=0.\n";
    return S_OK;
}

int main() {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(SUCCEEDED(hr)){
        hr=countDevices();
        CoUninitialize();
    }
    if(FAILED(hr)) std::cerr<<"Discovery failed, HRESULT=0x"<<std::hex<<static_cast<unsigned long>(hr)<<'\n';
    return FAILED(hr) ? 1 : 0;
}
