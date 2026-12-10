#pragma once
#include "workbench/controls.hpp"
namespace workbench {
// Decision state only: no camera calls, pixels, graphics, or thread ownership.
class Experiment {
public:
    using Time = std::chrono::steady_clock::time_point;
    std::optional<ControlRequest> start(const ControlCommand& command, const ControlList& controls, Time now);
    std::optional<ControlRequest> observe(const ControlFeedback& feedback, std::uint64_t frame_id,
        const ControlList& controls, Time now);
    void applied(const ControlRequest& request, const ControlReply& reply, Time now);
    std::optional<ControlRequest> cancel(const std::string& reason, Time now);
    std::optional<ControlRequest> timeout(Time now);
    const ExperimentStatus& status() const { return status_; }
private:
    ExperimentStatus status_;
    Time started_;
    std::optional<ControlRequest> restore_;
    std::vector<double> positions_;
    std::size_t position_ = 0;
    int settling_ = 0, samples_ = 0;
    double score_sum_ = 0;
    std::optional<std::uint64_t> last_frame_;
    bool restoring_ = false;
    void elapsed(Time now);
    std::optional<ControlRequest> finish(const std::string& reason, Time now);
};
}
