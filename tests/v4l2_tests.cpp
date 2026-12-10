#include "workbench/v4l2_controls.hpp"
#include "workbench/capture.hpp"
#include <cerrno>
#include <climits>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
using namespace workbench;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Fake {
    int exposure=100,mode=3,gain=100,sets=0;
    int flags=0,step=1,min=0,max=200;
    bool fail_get=false,fail_mode=false,fail_value=false,menu_hole=false,wrong_readback=false;
} fake;
int invoke(int,unsigned long request,void* argument) {
    if(request==VIDIOC_QUERYCTRL) {
        auto& q=*static_cast<v4l2_queryctrl*>(argument);
        const auto id=q.id;
        if(id!=V4L2_CID_EXPOSURE_ABSOLUTE && id!=V4L2_CID_EXPOSURE_AUTO && id!=V4L2_CID_GAIN && id!=V4L2_CID_FOCUS_ABSOLUTE) {errno=EINVAL;return -1;}
        q.minimum=fake.min;q.maximum=fake.max;q.step=fake.step;q.type=V4L2_CTRL_TYPE_INTEGER;q.default_value=0;q.flags=fake.flags;
        if(id==V4L2_CID_EXPOSURE_AUTO) {q.type=V4L2_CTRL_TYPE_MENU;q.minimum=0;q.maximum=3;q.step=1;q.flags=0;}
        if(id==V4L2_CID_EXPOSURE_ABSOLUTE && fake.mode!=1)q.flags|=V4L2_CTRL_FLAG_INACTIVE;
        if(id==V4L2_CID_FOCUS_ABSOLUTE)q.flags|=V4L2_CTRL_FLAG_READ_ONLY;
        return 0;
    }
    if(request==VIDIOC_G_CTRL) {
        auto& v=*static_cast<v4l2_control*>(argument);
        if(fake.fail_get) {errno=EIO;return -1;}
        v.value=v.id==V4L2_CID_EXPOSURE_AUTO ? fake.mode : v.id==V4L2_CID_EXPOSURE_ABSOLUTE ? fake.exposure : fake.gain;
        return 0;
    }
    if(request==VIDIOC_QUERYMENU) {
        auto& menu=*static_cast<v4l2_querymenu*>(argument);
        if(fake.menu_hole && menu.index==1) {errno=EINVAL;return -1;}return 0;
    }
    if(request==VIDIOC_S_CTRL) {
        auto& v=*static_cast<v4l2_control*>(argument);
        ++fake.sets;
        if(v.id==V4L2_CID_EXPOSURE_AUTO) {
            if(fake.fail_mode){errno=EBUSY;return -1;}fake.mode=v.value;
        } else {
            if(fake.fail_value){errno=ERANGE;return -1;}
            if(v.id==V4L2_CID_EXPOSURE_ABSOLUTE)fake.exposure=v.value;
            else fake.gain=fake.wrong_readback ? v.value-1 : v.value;
        }
        return 0;
    }
    errno=ENOTTY;return -1;
}
void capabilities() {
    v4l2_capability c{};c.capabilities=V4L2_CAP_VIDEO_CAPTURE|V4L2_CAP_STREAMING;
    require(wb_v4l2_capture_supported(&c),"Single-planar streaming gate");
    c.capabilities|=V4L2_CAP_DEVICE_CAPS;c.device_caps=V4L2_CAP_META_CAPTURE;
    require(!wb_v4l2_capture_supported(&c),"device_caps overrides physical aggregate capabilities");
    c.device_caps=V4L2_CAP_VIDEO_CAPTURE_MPLANE|V4L2_CAP_STREAMING;
    require(!wb_v4l2_capture_supported(&c),"Multi-planar-only requires another pipeline");
    c.device_caps=V4L2_CAP_VIDEO_CAPTURE|V4L2_CAP_STREAMING|V4L2_CAP_IO_MC;
    require(!wb_v4l2_capture_supported(&c),"MC-centric requires configured topology");
}
void c_contract() {
    fake={};wb_v4l2_control c{};
    require(wb_v4l2_control_read(-1,V4L2_CID_GAIN,&c,invoke)==0 && c.has_value && c.value==100,"Range/value discovery");
    const unsigned denied[]={V4L2_CTRL_FLAG_DISABLED,V4L2_CTRL_FLAG_READ_ONLY,V4L2_CTRL_FLAG_WRITE_ONLY,V4L2_CTRL_FLAG_INACTIVE,V4L2_CTRL_FLAG_GRABBED};
    for(auto flag:denied) {
        fake={};fake.flags=static_cast<int>(flag);
        require(wb_v4l2_control_set(-1,V4L2_CID_GAIN,101,invoke)<0 && fake.sets==0,"Denied flag must prevent write");
    }
    fake={};fake.fail_get=true;
    require(wb_v4l2_control_set(-1,V4L2_CID_GAIN,101,invoke)<0 && fake.sets==0,"Unreadable setting cannot be written");
    fake={};fake.step=3;
    require(wb_v4l2_control_set(-1,V4L2_CID_GAIN,101,invoke)<0 && fake.sets==0,"Step-grid guard");
    fake={};fake.min=INT_MIN;fake.max=INT_MAX;fake.gain=0;fake.step=3;
    require(wb_v4l2_control_set(-1,V4L2_CID_GAIN,INT_MAX,invoke)==0,"int64 difference avoids int32 overflow");
    fake={};fake.menu_hole=true;
    require(wb_v4l2_control_set(-1,V4L2_CID_EXPOSURE_AUTO,1,invoke)<0 && fake.sets==0,"Menu hole is not a legal mode");
    fake={};fake.step=0;
    require(wb_v4l2_control_read(-1,V4L2_CID_GAIN,&c,invoke)<0,"Invalid backend range");
    require(wb_v4l2_open("/tmp/not-a-video-node",0)<0,"Only /dev paths");
    int fd=wb_v4l2_open("/dev/null",0);require(fd>=0,"Actual non-video char node can open");
    v4l2_capability cap{};const int result=wb_v4l2_probe(fd,&cap,wb_v4l2_ioctl);const int error=errno;close(fd);
    require(result<0 && error==ENOTTY,"Actual non-video ioctl error surfaces");
}
void adapter_contract() {
    fake={};auto values=read_v4l2_controls(-1,invoke);
    require(values[0].reported_auto.value_or(false) && values[0].manual_supported && !values[0].log2_exposure,"Linear exposure allows explicit manual mode, disables log2 AE");
    require(!values[3].manual_supported,"Read-only focus disabled");
    require(values[1].manual_supported && !values[1].reported_auto,"No auto controller permits active value writes without inventing a reported mode");
    auto reply=set_v4l2_control(-1,{ControlId::Exposure,120,false},invoke);
    require(reply.accepted && fake.mode==1 && fake.exposure==120 && reply.reported_auto==false,"Mode first, then active manual value");
    fake={};reply=set_v4l2_control(-1,{ControlId::Gain,100.99999999,false},invoke);
    require(reply.accepted && fake.gain==101,"Near-integer request rounds instead of truncates");
    fake={};fake.wrong_readback=true;reply=set_v4l2_control(-1,{ControlId::Gain,101,false},invoke);
    require(reply.accepted && reply.reported==100,"Setter success is separate from readback match");
    fake={};fake.fail_mode=true;reply=set_v4l2_control(-1,{ControlId::Exposure,120,false},invoke);
    require(!reply.accepted && reply.message.find(std::strerror(EBUSY))!=std::string::npos,"Save mode errno before readback changes it");
    fake={};fake.fail_value=true;reply=set_v4l2_control(-1,{ControlId::Exposure,120,false},invoke);
    require(!reply.accepted && fake.mode==1 && reply.reported_auto==false,"Partial mode/value request retains actual state");
    fake={};fake.menu_hole=true;values=read_v4l2_controls(-1,invoke);
    require(!values[0].manual_supported,"Missing manual menu item disables manual requests");
    fake={};fake.fail_get=true;values=read_v4l2_controls(-1,invoke);
    require(!values[0].supported,"Unavailable readback is not invented");
}
}
int main() {
    try {capabilities();c_contract();adapter_contract();std::cout<<"PASS: SIMULATED ioctl capabilities/flags/grid/menu/modes/readback; actual /dev/null failure (no camera verified)\n";return 0;}
    catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
