#include "workbench/controls.hpp"
#ifdef __linux__
#include "workbench/v4l2_controls.hpp"
#include <cerrno>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace workbench {
namespace {
class Descriptor {
public:
    int fd;
    explicit Descriptor(const std::string& path):fd(wb_v4l2_open(path.c_str(),1)) {
        if(fd<0) throw std::runtime_error("V4L2 open "+path+": "+std::strerror(errno)+". Check node, user/group access and USB forwarding on WSL.");
    }
    ~Descriptor(){if(fd>=0)close(fd);}
    Descriptor(const Descriptor&)=delete;
    Descriptor& operator=(const Descriptor&)=delete;
};
std::string device_identity_for_fd(int fd,const std::string& path) {
    struct v4l2_capability cap{};struct stat opened{},current{};
    if(wb_v4l2_probe(fd,&cap,wb_v4l2_ioctl)<0) throw std::runtime_error(std::string("V4L2 QUERYCAP failed: ")+std::strerror(errno));
    if(!wb_v4l2_capture_supported(&cap)) throw std::runtime_error("V4L2 requires video-node-centric single-planar VIDEO_CAPTURE + STREAMING; metadata/multi-planar-only/MC-centric nodes are unsupported.");
    if(fstat(fd,&opened)<0 || stat(path.c_str(),&current)<0 || !S_ISCHR(current.st_mode) || opened.st_rdev!=current.st_rdev)
        throw std::runtime_error("V4L2 node changed; stop and restart capture.");
    return "V4L2 node="+path+" dev="+std::to_string(major(opened.st_rdev))+":"+std::to_string(minor(opened.st_rdev))+
        " driver="+reinterpret_cast<const char*>(cap.driver)+" card="+reinterpret_cast<const char*>(cap.card)+" bus="+reinterpret_cast<const char*>(cap.bus_info);
}
const uint32_t value_ids[]={V4L2_CID_EXPOSURE_ABSOLUTE,V4L2_CID_GAIN,V4L2_CID_WHITE_BALANCE_TEMPERATURE,V4L2_CID_FOCUS_ABSOLUTE};
const uint32_t mode_ids[]={V4L2_CID_EXPOSURE_AUTO,V4L2_CID_AUTOGAIN,V4L2_CID_AUTO_WHITE_BALANCE,V4L2_CID_FOCUS_AUTO};
const char* units[]={"100 microseconds (linear; log2 AE disabled)","driver-defined gain; not calibrated dB","Kelvin","driver-defined lens position"};
bool writable(const wb_v4l2_control& c,bool allow_inactive=false) {
    const auto denied=V4L2_CTRL_FLAG_DISABLED|V4L2_CTRL_FLAG_READ_ONLY|V4L2_CTRL_FLAG_WRITE_ONLY|V4L2_CTRL_FLAG_GRABBED|(allow_inactive?0:V4L2_CTRL_FLAG_INACTIVE);
    return c.has_value && !(c.range.flags & denied);
}
struct Mode {bool present=false,known=false,can_manual=false,can_auto=false;bool automatic=false;int manual_value=0,auto_value=1;};
Mode mode(int fd,std::size_t index,wb_v4l2_ioctl_fn invoke) {
    wb_v4l2_control c{};Mode result;
    if(wb_v4l2_control_read(fd,mode_ids[index],&c,invoke)<0) {
        if(errno==EINVAL) {result.known=true;result.can_manual=true;} // No standard auto controller: active manual-only value.
        return result;
    }
    result.present=true;
    if(!c.has_value)return result;
    if(index==0 && c.range.type==V4L2_CTRL_TYPE_MENU) {
        result.known=c.value>=V4L2_EXPOSURE_AUTO && c.value<=V4L2_EXPOSURE_APERTURE_PRIORITY;
        result.automatic=c.value==V4L2_EXPOSURE_AUTO || c.value==V4L2_EXPOSURE_APERTURE_PRIORITY;
        result.manual_value=V4L2_EXPOSURE_MANUAL;
        result.auto_value=wb_v4l2_menu_has(fd,mode_ids[index],V4L2_EXPOSURE_APERTURE_PRIORITY,invoke) ? V4L2_EXPOSURE_APERTURE_PRIORITY : V4L2_EXPOSURE_AUTO;
        result.can_manual=writable(c) && wb_v4l2_menu_has(fd,mode_ids[index],(uint32_t)result.manual_value,invoke);
        result.can_auto=writable(c) && wb_v4l2_menu_has(fd,mode_ids[index],(uint32_t)result.auto_value,invoke);
    } else if(index!=0 && c.range.type==V4L2_CTRL_TYPE_BOOLEAN) {
        result.known=c.value==0 || c.value==1;result.automatic=c.value!=0;
        result.can_manual=writable(c);result.can_auto=writable(c);
    }
    return result;
}
class V4l2Controls final:public NativeControls {
    Descriptor device_;
    std::string path_,identity_;
    void verify(){if(::workbench::v4l2_device_identity(path_)!=identity_ || device_identity_for_fd(device_.fd,path_)!=identity_)throw std::runtime_error("V4L2 identity changed; restart capture.");}
public:
    V4l2Controls(std::string path,const std::string& expected):device_(path),path_(std::move(path)),identity_(device_identity_for_fd(device_.fd,path_)) {
        if(expected.empty() || expected!=identity_)throw std::runtime_error("V4L2 node identity changed around capture open.");
    }
    ControlList read() override {return read_v4l2_controls(device_.fd,wb_v4l2_ioctl);}
    ControlReply set(ControlRequest request) override {verify();return set_v4l2_control(device_.fd,request,wb_v4l2_ioctl);}
    std::string identity() const override{return identity_;}
};
class DisabledV4l2Controls final:public NativeControls {
    std::string reason_;
public:
    explicit DisabledV4l2Controls(std::string reason):reason_(std::move(reason)){}
    ControlList read() override{return unavailable_controls(reason_);}
    ControlReply set(ControlRequest) override{return {false,{}, {},reason_};}
    std::string identity() const override{return "Unknown; controls disabled";}
};
}
ControlList read_v4l2_controls(int fd,wb_v4l2_ioctl_fn invoke) {
    ControlList out=unavailable_controls("V4L2 standard control unavailable.");
    for(std::size_t i=0;i<control_count;++i) {
        auto& c=out[i];c.units=units[i];wb_v4l2_control native{};
        if(wb_v4l2_control_read(fd,value_ids[i],&native,invoke)<0 || !native.has_value) {c.reason="V4L2 range/read unavailable; writes disabled.";continue;}
        c.supported=true;c.minimum=native.range.minimum;c.maximum=native.range.maximum;c.step=native.range.step;c.default_value=native.range.default_value;c.reported=native.value;
        const auto m=mode(fd,i,invoke);
        if(m.known && m.present)c.reported_auto=m.automatic; // Absence of an auto controller is not an observed manual mode.
        c.manual_supported=m.known && writable(native,m.present && m.can_manual) && (!m.present || m.can_manual);
        c.auto_supported=m.known && m.present && m.can_auto;
        c.reason="V4L2 auxiliary fd readback; active stream/physical response unverified. Manual writes may change backend mode before value; failures are not atomic. Identity is node/bus scoped, not a permanent serial.";
        if(!m.known)c.reason="V4L2 automatic mode could not be established; writes disabled.";
        else if(!c.manual_supported && !c.auto_supported)c.reason="V4L2 flags or unavailable mode/menu items prohibit writes (inactive/grabbed/read-only).";
        else if(!m.present)c.reason+=" No standard auto controller exposed; active value writes are allowed, but backend mode is unknown and automatic experiments require observed mode.";
        if(native.range.flags & V4L2_CTRL_FLAG_READ_ONLY)c.reason="V4L2 value is read-only.";
    }
    return out;
}
ControlReply set_v4l2_control(int fd,ControlRequest request,wb_v4l2_ioctl_fn invoke) {
    const auto i=control_index(request.id);auto values=read_v4l2_controls(fd,invoke);
    if(!valid_control_request(values[i],request))return {false,values[i].reported,values[i].reported_auto,"Unsupported V4L2 value/mode or invalid range/step."};
    const auto m=mode(fd,i,invoke);
    if(m.present && wb_v4l2_control_set(fd,mode_ids[i],request.automatic?m.auto_value:m.manual_value,invoke)<0) {
        const int error=errno;auto after=read_v4l2_controls(fd,invoke)[i];return {false,after.reported,after.reported_auto,std::string("V4L2 mode write failed: ")+std::strerror(error)};
    }
    const bool accepted=request.automatic || wb_v4l2_control_set(fd,value_ids[i],static_cast<int32_t>(std::llround(request.value)),invoke)==0;
    const int error=errno;auto after=read_v4l2_controls(fd,invoke)[i];
    return {accepted,after.reported,after.reported_auto,accepted ? "V4L2 setter accepted; readback is separate from physical verification." : std::string("V4L2 value write failed (mode may have changed): ")+std::strerror(error)};
}
std::string v4l2_device_identity(const std::string& path) {Descriptor device(path);return device_identity_for_fd(device.fd,path);}
std::unique_ptr<NativeControls> make_v4l2_controls(const std::string& path,const std::string& expected) {
    try{return std::make_unique<V4l2Controls>(path,expected);}catch(const std::exception& e){return std::make_unique<DisabledV4l2Controls>(e.what());}
}
}
#else
namespace workbench {
std::string v4l2_device_identity(const std::string&) {return {};}
std::unique_ptr<NativeControls> make_v4l2_controls(const std::string&,const std::string&) {return {};}
}
#endif
