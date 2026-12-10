#ifndef WORKBENCH_V4L2_DEVICE_H
#define WORKBENCH_V4L2_DEVICE_H
/* Linux UAPI-only C helpers. The callback lets headless tests inject labeled ioctl results. */
#include <stdint.h>
#include <time.h>
#include <linux/videodev2.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*wb_v4l2_ioctl_fn)(int, unsigned long, void*);
struct wb_v4l2_control {
    struct v4l2_queryctrl range;
    int32_t value;
    int has_value;
};
int wb_v4l2_ioctl(int fd, unsigned long request, void* argument);
int wb_v4l2_open(const char* path, int writable);
int wb_v4l2_probe(int fd, struct v4l2_capability* capability, wb_v4l2_ioctl_fn invoke);
int wb_v4l2_capture_supported(const struct v4l2_capability* capability);
int wb_v4l2_control_read(int fd, uint32_t id, struct wb_v4l2_control* control, wb_v4l2_ioctl_fn invoke);
int wb_v4l2_control_set(int fd, uint32_t id, int32_t value, wb_v4l2_ioctl_fn invoke);
int wb_v4l2_menu_has(int fd, uint32_t id, uint32_t index, wb_v4l2_ioctl_fn invoke);
#ifdef __cplusplus
}
#endif
#endif
