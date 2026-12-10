#pragma once
#include "workbench/capture.hpp"
#include <filesystem>
#include <vector>

namespace workbench {
struct DiagnosticFaults {
    bool open_error = false;
    int error_at = -1, empty_at = -1, freeze_at = -1;
    int delay_every = 0, delay_ms = 0;
    bool enabled() const;
};
struct DiagnosticConfig {
    SourceConfig source;
    int duration_ms = 1000, cycles = 1;
    int startup_ms = 2000, gap_ms = 250, frozen_frames = 5;
    double frozen_epsilon = 0;
    bool expect_motion = false, recover = false;
    DiagnosticFaults faults;
};
void validate_diagnostic_config(const DiagnosticConfig& config);
// Diagnostic-only wrapper; fault settings never enter the desktop capture path.
std::unique_ptr<CaptureSource> make_diagnostic_source(const DiagnosticConfig& config, bool inject);
struct DiagnosticEvent {
    std::string kind, detail;
    double elapsed_ms = 0;
    std::uint64_t frame_id = 0;
    std::int64_t captured_ns = 0;
};
struct DiagnosticRun {
    bool recovery = false, injected = false;
    bool workers_joined = false;
    bool missing = false, delayed = false, frozen_suspected = false, capture_error = false;
    std::string error;
    std::uint64_t observed = 0, skipped_ids = 0, equal_pairs = 0;
    double elapsed_ms = 0, stop_ms = 0, max_capture_gap_ms = 0;
    CaptureStatus terminal;
    std::vector<DiagnosticEvent> events; // At most 16 summary events, not per-frame logs.
    std::shared_ptr<const Frame> first, last, finding;
    std::string first_json, last_json, finding_json; // Evidence metadata retained after PNGs release pixels.
    bool passed() const;
};
DiagnosticRun run_diagnostic(CaptureSession& session, const DiagnosticConfig& config, bool recovery = false,
                             const std::function<void(const DiagnosticRun&)>& checkpoint = {});
// Caller reserves a unique directory. Writes report.json and at most three PNGs/run.
void write_diagnostic_report(const DiagnosticConfig& config, std::vector<DiagnosticRun>& runs,
                             const std::filesystem::path& directory, bool complete = false);
}
