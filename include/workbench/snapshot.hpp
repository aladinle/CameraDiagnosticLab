#pragma once
#include "workbench/capture.hpp"
#include <filesystem>
namespace workbench {
// Writes an original-resolution PNG and JSON sidecar; throws on failure.
std::filesystem::path save_snapshot(const Frame& frame, const std::filesystem::path& directory);
}
