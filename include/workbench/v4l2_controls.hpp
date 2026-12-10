#pragma once
#ifdef __linux__
#include "workbench/controls.hpp"
#include "workbench/v4l2_device.h"
namespace workbench {
// Shared ioctl translation exercised with deterministic simulated callbacks; production uses wb_v4l2_ioctl.
ControlList read_v4l2_controls(int fd, wb_v4l2_ioctl_fn invoke);
ControlReply set_v4l2_control(int fd, ControlRequest request, wb_v4l2_ioctl_fn invoke);
}
#endif
