#pragma once
#include "workbench/capture.hpp"
#include <array>
#include <vector>
namespace workbench {
bool capture_active(CaptureState state);
bool same_source(const SourceConfig& a,const SourceConfig& b);
// Single owner/UI thread; each fixed slot owns its own capture/processing workers.
class CaptureGroup {
public:
    static constexpr std::size_t capacity=2;
    ~CaptureGroup();
    bool configure(std::vector<SourceConfig> sources); // Only while ALL slots are terminal. Empty clears selection.
    bool start(std::size_t slot,std::unique_ptr<CaptureSource> source={},CaptureSession::Processor processor={});
    std::size_t start_all(); // Starts idle/error slots, leaves active slots alone; async health is per-slot.
    void request_stop_all(); // Requests every slot before any joining.
    void stop_all(); // Backend calls may block; normal GUI close polls terminal states before this.
    bool any_active() const;
    std::size_t size() const {return sources_.size();}
    std::uint64_t generation() const {return generation_;}
    const std::string& error() const {return error_;}
    const SourceConfig& source(std::size_t slot) const {return sources_.at(slot);}
    CaptureSession& session(std::size_t slot) {return sessions_.at(slot);}
    const CaptureSession& session(std::size_t slot) const {return sessions_.at(slot);}
private:
    std::array<CaptureSession,capacity> sessions_;
    std::vector<SourceConfig> sources_;
    std::uint64_t generation_=0;
    std::string error_;
};
}
