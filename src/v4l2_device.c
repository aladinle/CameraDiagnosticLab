#include "workbench/v4l2_device.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

int wb_v4l2_ioctl(int fd, unsigned long request, void* argument) {
    int result = -1;
    int attempt;
    for(attempt=0; attempt<8; ++attempt) {
        result=ioctl(fd,request,argument);
        if(result>=0 || errno!=EINTR) break;
    }
    return result; /* Retries are bounded; a single driver call can still block. */
}
int wb_v4l2_open(const char* path, int writable) {
    int fd;
    struct stat info;
    if(!path || strncmp(path,"/dev/",5)!=0) {errno=EINVAL;return -1;}
    fd=open(path,(writable ? O_RDWR : O_RDONLY)|O_NONBLOCK|O_CLOEXEC);
    if(fd<0) return -1;
    if(fstat(fd,&info)<0) {int saved=errno;close(fd);errno=saved;return -1;}
    if(!S_ISCHR(info.st_mode)) {close(fd);errno=ENODEV;return -1;}
    return fd;
}
int wb_v4l2_probe(int fd, struct v4l2_capability* c, wb_v4l2_ioctl_fn invoke) {
    memset(c,0,sizeof(*c));
    if(invoke(fd,VIDIOC_QUERYCAP,c)<0) return -1;
    c->driver[sizeof(c->driver)-1]=0;c->card[sizeof(c->card)-1]=0;c->bus_info[sizeof(c->bus_info)-1]=0;
    return 0;
}
int wb_v4l2_capture_supported(const struct v4l2_capability* c) {
    uint32_t caps=(c->capabilities & V4L2_CAP_DEVICE_CAPS) ? c->device_caps : c->capabilities;
    return (caps & V4L2_CAP_VIDEO_CAPTURE) && (caps & V4L2_CAP_STREAMING) && !(caps & V4L2_CAP_IO_MC);
}
int wb_v4l2_control_read(int fd, uint32_t id, struct wb_v4l2_control* out, wb_v4l2_ioctl_fn invoke) {
    struct v4l2_control value;
    memset(out,0,sizeof(*out));out->range.id=id;
    if(invoke(fd,VIDIOC_QUERYCTRL,&out->range)<0) return -1;
    out->range.name[sizeof(out->range.name)-1]=0;
    if((out->range.flags & V4L2_CTRL_FLAG_DISABLED) ||
       (out->range.type!=V4L2_CTRL_TYPE_INTEGER && out->range.type!=V4L2_CTRL_TYPE_BOOLEAN && out->range.type!=V4L2_CTRL_TYPE_MENU) ||
       out->range.minimum>out->range.maximum || out->range.step<=0) {errno=ENOTSUP;return -1;}
    memset(&value,0,sizeof(value));value.id=id;
    if(!(out->range.flags & V4L2_CTRL_FLAG_WRITE_ONLY) && invoke(fd,VIDIOC_G_CTRL,&value)==0) {
        if(value.value<out->range.minimum || value.value>out->range.maximum) {errno=ERANGE;return -1;}
        out->value=value.value;out->has_value=1;
    }
    return 0;
}
int wb_v4l2_menu_has(int fd, uint32_t id, uint32_t index, wb_v4l2_ioctl_fn invoke) {
    struct v4l2_querymenu menu;
    memset(&menu,0,sizeof(menu));menu.id=id;menu.index=index;
    return invoke(fd,VIDIOC_QUERYMENU,&menu)==0;
}
int wb_v4l2_control_set(int fd, uint32_t id, int32_t value, wb_v4l2_ioctl_fn invoke) {
    struct wb_v4l2_control control;
    struct v4l2_control request;
    uint32_t denied=V4L2_CTRL_FLAG_DISABLED|V4L2_CTRL_FLAG_READ_ONLY|V4L2_CTRL_FLAG_WRITE_ONLY|V4L2_CTRL_FLAG_INACTIVE|V4L2_CTRL_FLAG_GRABBED;
    if(wb_v4l2_control_read(fd,id,&control,invoke)<0) return -1;
    if(!control.has_value || (control.range.flags & denied)) {errno=EACCES;return -1;}
    if(value<control.range.minimum || value>control.range.maximum ||
       ((int64_t)value-control.range.minimum)%control.range.step) {errno=ERANGE;return -1;}
    if(control.range.type==V4L2_CTRL_TYPE_MENU && !wb_v4l2_menu_has(fd,id,(uint32_t)value,invoke)) {errno=EINVAL;return -1;}
    memset(&request,0,sizeof(request));request.id=id;request.value=value;
    return invoke(fd,VIDIOC_S_CTRL,&request);
}
