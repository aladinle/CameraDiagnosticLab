#pragma once
#include "workbench/analysis.hpp"
#include <filesystem>
namespace workbench {
// Unique capture bundle: current PNG/metadata, optional reference PNG, metrics JSON.
std::filesystem::path save_analysis(const AnalysisResult& result, const std::filesystem::path& directory);
}
