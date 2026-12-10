#include "workbench/controls.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace workbench {
std::size_t control_index(ControlId id) {
    const auto index=static_cast<std::size_t>(id);
    if(index>=control_count) throw std::invalid_argument("Unknown control ID.");
    return index;
}
const char* control_name(ControlId id) {
    switch(id) {
    case ControlId::Exposure:return "Exposure";
    case ControlId::Gain:return "Gain";
    case ControlId::WhiteBalance:return "White balance temperature";
    case ControlId::Focus:return "Focus";
    }
    return "Unknown";
}
ControlList unavailable_controls(const std::string& reason) {
    ControlList result{};
    for(std::size_t i=0;i<result.size();++i) {result[i].id=static_cast<ControlId>(i);result[i].reason=reason;}
    return result;
}
bool valid_control_request(const ControlInfo& c,const ControlRequest& r) {
    if(!c.supported || c.id!=r.id || !std::isfinite(r.value) || !std::isfinite(c.minimum) ||
        !std::isfinite(c.maximum) || !std::isfinite(c.step) || c.step<=0 || c.minimum>c.maximum || !std::isfinite(c.maximum-c.minimum) ||
        r.value<c.minimum || r.value>c.maximum || (r.automatic ? !c.auto_supported : !c.manual_supported)) return false;
    const double steps=(r.value-c.minimum)/c.step;
    return std::abs(steps-std::round(steps))<=1e-6;
}
double quantize_control(const ControlInfo& c,double value) {
    if(!std::isfinite(value) || !std::isfinite(c.minimum) || !std::isfinite(c.maximum) ||
        !std::isfinite(c.step) || c.step<=0 || c.minimum>c.maximum || !std::isfinite(c.maximum-c.minimum)) throw std::invalid_argument("Invalid control range/value.");
    const double maximum_step=std::floor((c.maximum-c.minimum)/c.step);
    const double index=std::clamp(std::round((value-c.minimum)/c.step),0.0,maximum_step);
    return c.minimum+index*c.step;
}
}
