#pragma once
#include <future>
#include <functional>
#include <string>
#include <vector>
namespace workbench {
struct CameraDevice {
    int index = -1;
    std::string name, identity;
};
struct CameraCatalog {
    static constexpr std::size_t capacity = 64;
    std::vector<CameraDevice> devices;
    bool complete = false;
    std::string error;
};
// Windows DirectShow metadata only: no stream/filter is opened. Other OSes report unsupported.
CameraCatalog enumerate_cameras();
bool selectable_camera(const CameraCatalog& catalog,const CameraDevice& device);
void require_camera_identity(const std::string& expected,const std::string& observed);
void require_camera_mapping(const CameraCatalog& catalog,int index,const std::string& expected);
class CameraSelection {
public:
    static constexpr std::size_t capacity = 2; // Initial selection target; simultaneous capture belongs to MC2.
    const CameraCatalog& catalog() const {return catalog_;}
    const std::vector<std::string>& selected() const {return selected_;}
    const std::string& preview() const {return preview_;}
    const CameraDevice* find(const std::string& identity) const;
    std::size_t refresh(CameraCatalog catalog); // Preserves identities, never old numeric indices.
    bool select(const std::string& identity,bool enabled);
    bool set_preview(const std::string& identity);
private:
    CameraCatalog catalog_;
    std::vector<std::string> selected_;
    std::string preview_;
};
// One pending metadata enumeration; owner polls on the UI thread. Destruction can wait
// for a blocking platform enumeration; no portable cancellation is claimed.
class CameraDiscovery {
public:
    explicit CameraDiscovery(std::function<CameraCatalog()> enumerate = enumerate_cameras) : enumerate_(std::move(enumerate)) {}
    bool refresh();
    bool poll(CameraCatalog& catalog);
    bool busy() const {return pending_.valid();}
private:
    std::function<CameraCatalog()> enumerate_;
    std::future<CameraCatalog> pending_;
};
}
