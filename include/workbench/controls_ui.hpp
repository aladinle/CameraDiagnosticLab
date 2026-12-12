#pragma once
#include "workbench/capture.hpp"
#include <functional>
namespace workbench {
class ControlPanel {
public:
    void draw(CaptureSession& capture,const CaptureStatus& status,bool& scene_confirmed,bool closing,
              const std::function<bool(ControlCommand)>& dispatch={});
private:
    std::uint64_t run_ = 0;
    std::array<double,control_count> requested_{};
    std::array<bool,control_count> automatic_{};
    float target_ = 128;
    std::string message_;
};
}
