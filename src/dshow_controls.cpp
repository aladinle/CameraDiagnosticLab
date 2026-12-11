#include "workbench/controls.hpp"
#include "workbench/camera_devices.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>
#include "workbench/com_apartment.hpp"
namespace workbench {
namespace {
using Microsoft::WRL::ComPtr;
ComPtr<IMoniker> moniker_at(int index) {
    if(index<0) return {};
    ComPtr<ICreateDevEnum> devices;
    if(FAILED(CoCreateInstance(CLSID_SystemDeviceEnum,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&devices)))) return {};
    ComPtr<IEnumMoniker> enumeration;
    if(devices->CreateClassEnumerator(CLSID_VideoInputDeviceCategory,&enumeration,0)!=S_OK) return {};
    for(int i=0;;++i) {
        ComPtr<IMoniker> item;
        if(enumeration->Next(1,&item,nullptr)!=S_OK) return {};
        if(i==index) return item;
    }
}
std::string moniker_property(IMoniker* moniker,const wchar_t* name) {
    if(!moniker) return {};
    ComPtr<IPropertyBag> properties;
    if(FAILED(moniker->BindToStorage(nullptr,nullptr,IID_PPV_ARGS(&properties)))) return {};
    struct VariantValue {VARIANT value;VariantValue(){VariantInit(&value);}~VariantValue(){VariantClear(&value);}} path;
    if(FAILED(properties->Read(name,&path.value,nullptr)) || path.value.vt!=VT_BSTR || !path.value.bstrVal || SysStringLen(path.value.bstrVal)>4096) return {};
    const int length=static_cast<int>(SysStringLen(path.value.bstrVal));
    if(!length || std::find(path.value.bstrVal,path.value.bstrVal+length,L'\0')!=path.value.bstrVal+length)return {};
    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path.value.bstrVal,length,nullptr,0,nullptr,nullptr);
    if(size<=0)return {};
    std::string result(static_cast<std::size_t>(size),'\0');
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path.value.bstrVal,length,result.data(),size,nullptr,nullptr))return {};
    return result;
}
std::string device_path(IMoniker* moniker) {return moniker_property(moniker,L"DevicePath");}
long property(ControlId id) {
    switch(id) {
    case ControlId::Exposure:return CameraControl_Exposure;
    case ControlId::Gain:return VideoProcAmp_Gain;
    case ControlId::WhiteBalance:return VideoProcAmp_WhiteBalance;
    case ControlId::Focus:return CameraControl_Focus;
    }
    return -1;
}
bool camera_property(ControlId id){return id==ControlId::Exposure || id==ControlId::Focus;}
class DirectShowControls final : public NativeControls {
    ComApartment apartment_; // Outlives all COM interfaces below.
    ComPtr<IBaseFilter> filter_;
    ComPtr<IAMCameraControl> camera_;
    ComPtr<IAMVideoProcAmp> video_;
    ControlList ranges_;
    std::string identity_;
    int index_;
public:
    DirectShowControls(int index,const std::string& expected) : ranges_(unavailable_controls("DirectShow property unavailable.")),index_(index) {
        if(FAILED(apartment_.result)) throw std::runtime_error("Cannot initialize control COM apartment.");
        auto moniker=moniker_at(index);
        identity_=device_path(moniker.Get());
        if(identity_.empty() || expected.empty() || identity_!=expected)
            throw std::runtime_error("Device identity changed/unknown around capture open; controls disabled.");
        if(FAILED(moniker->BindToObject(nullptr,nullptr,IID_PPV_ARGS(&filter_))))
            throw std::runtime_error("Cannot bind DirectShow control filter (device busy or driver limitation).");
        filter_.As(&camera_);filter_.As(&video_);
        for(auto& c:ranges_) {
            long lo=0,hi=0,step=0,def=0,flags=0;
            HRESULT hr=E_NOINTERFACE;
            if(camera_property(c.id) && camera_) hr=camera_->GetRange(property(c.id),&lo,&hi,&step,&def,&flags);
            if(!camera_property(c.id) && video_) hr=video_->GetRange(property(c.id),&lo,&hi,&step,&def,&flags);
            c.units=c.id==ControlId::Exposure ? "DirectShow log2(seconds)" : c.id==ControlId::WhiteBalance ? "DirectShow Kelvin (driver-defined range)" :
                c.id==ControlId::Focus ? "DirectShow nominal mm; verify driver units" : "DirectShow driver gain units; not calibrated dB";
            if(FAILED(hr) || step<=0 || lo>hi || def<lo || def>hi) {c.reason="GetRange failed or returned an invalid range/step.";continue;}
            c.log2_exposure=c.id==ControlId::Exposure;
            c.minimum=lo;c.maximum=hi;c.step=step;c.default_value=def;
            c.manual_supported=(flags&2)!=0;c.auto_supported=(flags&1)!=0;
            c.supported=c.manual_supported || c.auto_supported;
            c.reason=c.supported ? "Range discovered; stream/physical response unverified." : "Driver reports neither manual nor auto mode.";
        }
    }
    ControlList read() override {
        auto result=ranges_;
        for(auto& c:result) {
            if(!c.supported) continue;
            long value=0,flags=0;
            HRESULT hr=camera_property(c.id) ? camera_->Get(property(c.id),&value,&flags) : video_->Get(property(c.id),&value,&flags);
            if(FAILED(hr) || value<c.minimum || value>c.maximum) {c.supported=false;c.reason="DirectShow Get failed or returned an out-of-range value.";continue;}
            c.reported=static_cast<double>(value);
            if(flags==1) c.reported_auto=true;
            else if(flags==2) c.reported_auto=false;
            else c.reason+=" Current mode flags ambiguous.";
        }
        return result;
    }
    ControlReply set(ControlRequest request) override {
        auto current=read();
        const auto& c=current[control_index(request.id)];
        if(!valid_control_request(c,request)) return {false,c.reported,c.reported_auto,"Unsupported mode or invalid range/step value."};
        if(device_path(moniker_at(index_).Get())!=identity_) return {false,{}, {},"Device index mapping changed; restart capture before writing controls."};
        const long flags=request.automatic ? 1L : 2L;
        const long value=static_cast<long>(quantize_control(c,request.value));
        const HRESULT hr=camera_property(request.id) ? camera_->Set(property(request.id),value,flags) : video_->Set(property(request.id),value,flags);
        const auto after=read()[control_index(request.id)];
        return {SUCCEEDED(hr),after.reported,after.reported_auto,SUCCEEDED(hr) ?
            "DirectShow control-filter Set accepted; capture-stream and physical response unverified." : "DirectShow Set rejected by driver."};
    }
    std::string identity() const override {return identity_;}
};
class DisabledControls final : public NativeControls {
    std::string reason_;
public:
    explicit DisabledControls(std::string reason):reason_(std::move(reason)){}
    ControlList read() override {return unavailable_controls(reason_);}
    ControlReply set(ControlRequest) override {return {false,{}, {},reason_};}
    std::string identity() const override{return "Unknown; controls disabled";}
};
}
CameraCatalog enumerate_cameras() {
    CameraCatalog result;
    ComApartment apartment;
    if(FAILED(apartment.result)) {result.error="Cannot initialize discovery COM apartment.";return result;}
    ComPtr<ICreateDevEnum> devices;
    if(FAILED(CoCreateInstance(CLSID_SystemDeviceEnum,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&devices)))) {
        result.error="Cannot create DirectShow device enumerator.";return result;
    }
    ComPtr<IEnumMoniker> enumeration;
    const auto hr=devices->CreateClassEnumerator(CLSID_VideoInputDeviceCategory,&enumeration,0);
    if(hr==S_FALSE) {result.complete=true;return result;}
    if(hr!=S_OK || !enumeration) {result.error="Cannot enumerate DirectShow video devices.";return result;}
    for(int index=0;;++index) {
        ComPtr<IMoniker> item;const auto next=enumeration->Next(1,&item,nullptr);
        if(next==S_FALSE) {result.complete=true;return result;}
        if(next!=S_OK || !item) {result.error="DirectShow device enumeration was interrupted.";return result;}
        if(result.devices.size()==CameraCatalog::capacity) {result.error="Camera catalog limit exceeded.";return result;}
        auto name=moniker_property(item.Get(),L"FriendlyName");
        result.devices.push_back({index,name.empty()?"Unnamed video device":name,device_path(item.Get())});
    }
}
std::string dshow_device_identity(int index) {
    ComApartment apartment;
    if(FAILED(apartment.result)) return {};
    return device_path(moniker_at(index).Get());
}
std::unique_ptr<NativeControls> make_dshow_controls(int index,const std::string& expected) {
    try {return std::make_unique<DirectShowControls>(index,expected);}
    catch(const std::exception& e) {return std::make_unique<DisabledControls>(e.what());}
}
}
#else
namespace workbench {
std::string dshow_device_identity(int) {return {};}
std::unique_ptr<NativeControls> make_dshow_controls(int,const std::string&) {return {};}
}
#endif
