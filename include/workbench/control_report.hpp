#pragma once
#include "workbench/controls.hpp"
#include <ostream>
namespace workbench {
void write_controls_json(std::ostream& out,const std::shared_ptr<const ControlState>& state);
}
