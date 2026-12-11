#include "workbench/camera_devices.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
namespace workbench {
bool selectable_camera(const CameraCatalog& catalog,const CameraDevice& device) {
    return catalog.complete && catalog.error.empty() && catalog.devices.size()<=CameraCatalog::capacity &&
        device.index>=0 && !device.identity.empty() &&
        std::count_if(catalog.devices.begin(),catalog.devices.end(),[&](const auto& c){return c.identity==device.identity;})==1 &&
        std::count_if(catalog.devices.begin(),catalog.devices.end(),[&](const auto& c){return c.index==device.index;})==1 &&
        std::any_of(catalog.devices.begin(),catalog.devices.end(),[&](const auto& c){return c.identity==device.identity && c.index==device.index;});
}
void require_camera_identity(const std::string& expected,const std::string& observed) {
    if(!expected.empty() && (observed.empty() || observed!=expected))
        throw std::runtime_error("Selected camera identity changed or is unavailable. Refresh cameras and select again.");
}
void require_camera_mapping(const CameraCatalog& catalog,int index,const std::string& expected) {
    for(const auto& c:catalog.devices)
        if(c.index==index && c.identity==expected && selectable_camera(catalog,c))return;
    throw std::runtime_error("Selected camera mapping is missing, ambiguous, or changed. Refresh cameras and select again.");
}
const CameraDevice* CameraSelection::find(const std::string& identity) const {
    for(const auto& c:catalog_.devices)if(c.identity==identity && selectable_camera(catalog_,c))return &c;
    return nullptr;
}
std::size_t CameraSelection::refresh(CameraCatalog catalog) {
    if(catalog.devices.size()>CameraCatalog::capacity) {
        catalog.devices.resize(CameraCatalog::capacity);catalog.complete=false;catalog.error="Camera catalog limit exceeded.";
    }
    catalog_=std::move(catalog);const auto old_size=selected_.size();
    selected_.erase(std::remove_if(selected_.begin(),selected_.end(),[&](const auto& id){return !find(id);}),selected_.end());
    if(std::find(selected_.begin(),selected_.end(),preview_)==selected_.end())preview_=selected_.empty()?"":selected_.front();
    return old_size-selected_.size();
}
bool CameraSelection::select(const std::string& identity,bool enabled) {
    auto it=std::find(selected_.begin(),selected_.end(),identity);
    if(enabled) {
        if(!find(identity))return false;
        if(it!=selected_.end())return true;
        if(selected_.size()==capacity)return false;
        selected_.push_back(identity);if(preview_.empty())preview_=identity;
    }else if(it!=selected_.end()) {
        selected_.erase(it);if(preview_==identity)preview_=selected_.empty()?"":selected_.front();
    }
    return true;
}
bool CameraSelection::set_preview(const std::string& identity) {
    if(std::find(selected_.begin(),selected_.end(),identity)==selected_.end() || !find(identity))return false;
    preview_=identity;return true;
}
bool CameraDiscovery::refresh() {
    if(pending_.valid())return false;
    pending_=std::async(std::launch::async,enumerate_);return true;
}
bool CameraDiscovery::poll(CameraCatalog& catalog) {
    if(!pending_.valid() || pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
    try {catalog=pending_.get();}
    catch(const std::exception& e){catalog={};catalog.error=e.what();}
    catch(...){catalog={};catalog.error="Unknown camera enumeration failure.";}
    return true;
}
#ifndef _WIN32
CameraCatalog enumerate_cameras() {return {{},false,"Camera listing is available on Windows DirectShow in MC1. Linux retains manual index/path selection."};}
#endif
}
