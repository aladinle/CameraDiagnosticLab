#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
namespace workbench {
// OpenCV DSHOW can initialize this worker as STA. Acquire a balanced COM reference
// in the existing model instead of treating RPC_E_CHANGED_MODE as no COM support.
class ComApartment {
public:
    HRESULT result;
    ComApartment():result(CoInitializeEx(nullptr,COINIT_MULTITHREADED)) {
        if(result==RPC_E_CHANGED_MODE) result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    }
    ~ComApartment(){if(SUCCEEDED(result))CoUninitialize();}
    ComApartment(const ComApartment&)=delete;
    ComApartment& operator=(const ComApartment&)=delete;
};
}
#endif
