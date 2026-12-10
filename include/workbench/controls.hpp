#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>
namespace workbench {
enum class ControlId { Exposure, Gain, WhiteBalance, Focus };
constexpr std::size_t control_count = 4;
std::size_t control_index(ControlId id);
const char* control_name(ControlId id);
struct ControlRequest { ControlId id = ControlId::Exposure; double value = 0; bool automatic = false; };
struct ControlInfo {
    ControlId id = ControlId::Exposure;
    bool supported = false, manual_supported = false, auto_supported = false, simulated = false;
    bool log2_exposure = false;
    double minimum = 0, maximum = 0, step = 1, default_value = 0;
    std::optional<double> reported, requested;
    std::optional<bool> reported_auto, requested_auto, last_set_accepted;
    std::string units, reason;
};
using ControlList = std::array<ControlInfo,control_count>;
ControlList unavailable_controls(const std::string& reason);
bool valid_control_request(const ControlInfo& info, const ControlRequest& request);
double quantize_control(const ControlInfo& info, double value);
struct ControlReply {
    bool accepted = false;
    std::optional<double> reported;
    std::optional<bool> reported_auto;
    std::string message;
};
struct ControlFeedback { double brightness = 0, sharpness = 0; };
struct FocusSample { double requested = 0, reported = 0, score = 0, elapsed_ms = 0; std::uint64_t frame_id = 0; };
enum class ExperimentKind { None, AutoExposure, FocusSweep };
struct ExperimentStatus {
    ExperimentKind kind = ExperimentKind::None;
    bool active = false, converged = false, simulated = false, static_scene_confirmed = false;
    int iterations = 0;
    double target = 128, elapsed_ms = 0;
    std::string message;
    std::vector<FocusSample> focus_samples; // At most nine sweep positions.
    std::optional<double> best_focus, best_score;
    std::optional<bool> restore_accepted, restore_readback_matches;
    std::optional<ControlFeedback> last_feedback;
    std::optional<std::uint64_t> feedback_frame_id;
};
struct ControlHistory {
    double elapsed_ms = 0;
    std::uint64_t frame_id = 0;
    ControlRequest request;
    ControlReply reply;
    std::optional<ControlFeedback> feedback;
};
struct ControlState {
    ControlList values = unavailable_controls("Start capture to discover source controls.");
    std::uint64_t revision = 0, dropped_history = 0;
    bool initialized = false;
    bool physical_behavior_verified = false; // Never inferred from Get/Set success.
    std::string backend, device_identity, error;
    ExperimentStatus experiment;
    std::deque<ControlHistory> history; // Capacity 120; oldest history evicted.
};
enum class ControlCommandKind { Set, StartAutoExposure, StartFocusSweep, Cancel };
struct ControlCommand {
    ControlCommandKind kind = ControlCommandKind::Set;
    ControlRequest request;
    double target = 128;
    bool static_scene_confirmed = false;
};
// Windows implementation probes GetRange/Get and writes via the selected DirectShow filter.
// All methods and destruction stay on the capture worker/COM apartment.
class NativeControls {
public:
    virtual ~NativeControls() = default;
    virtual ControlList read() = 0;
    virtual ControlReply set(ControlRequest request) = 0;
    virtual std::string identity() const = 0;
};
std::string dshow_device_identity(int index);
std::unique_ptr<NativeControls> make_dshow_controls(int index, const std::string& expected_identity);
std::string v4l2_device_identity(const std::string& path);
std::unique_ptr<NativeControls> make_v4l2_controls(const std::string& path, const std::string& expected_identity);
}
