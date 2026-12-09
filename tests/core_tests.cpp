#include "workbench/capture.hpp"
#include "workbench/snapshot.hpp"
#include "workbench/processing.hpp"
#include <opencv2/imgcodecs.hpp>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace workbench;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
CaptureStatus wait_for(CaptureSession& session, const std::function<bool(const CaptureStatus&)>& predicate) {
    const auto end = Clock::now() + std::chrono::seconds(3);
    while (Clock::now() < end) {
        auto status = session.status();
        if (predicate(status)) return status;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    throw std::runtime_error("Timed out waiting for capture state");
}
class FaultSource final : public CaptureSource {
    bool fail_open_;
public:
    explicit FaultSource(bool fail_open) : fail_open_(fail_open) {}
    void open() override { if (fail_open_) throw std::runtime_error("Injected open failure"); }
    cv::Mat read() override { return {}; }
};
class ReusedBuffer final : public CaptureSource {
    cv::Mat buffer_ = cv::Mat(5,7,CV_8UC3, cv::Scalar(0,0,0));
    int index_ = 0;
public:
    void open() override {}
    cv::Mat read() override { buffer_.setTo(cv::Scalar(index_++, 2, 3)); return buffer_; }
};
int main() {
    try {
        cv::setNumThreads(1); // Match application startup policy, before any worker exists.
        auto a = synthetic_frame(0), b = synthetic_frame(0), c = synthetic_frame(1);
        require(a.size() == cv::Size(640,480) && a.type() == CV_8UC3, "Synthetic format");
        require(cv::norm(a,b,cv::NORM_INF) == 0, "Synthetic reproducibility");
        require(cv::norm(a,c,cv::NORM_INF) > 0, "Synthetic motion");
        cv::Mat padded(8, 11, CV_8UC3, cv::Scalar(5,25,200));
        auto rgb = display_rgb(padded(cv::Rect(1,1,7,5)));
        require(rgb.isContinuous() && rgb.size() == cv::Size(7,5), "Strided RGB packed");
        require(rgb.at<cv::Vec3b>(0,0) == cv::Vec3b(200,25,5), "BGR to RGB channel order");
        auto source = make_source({});
        source->open(); auto zero = source->read(); source->read();
        source->open();
        require(cv::norm(zero, source->read(), cv::NORM_INF) == 0, "Source reopen resets sequence");
        CaptureSession session;
        require(session.status().state == CaptureState::Stopped, "Initial state");
        for (int i = 0; i < 20; ++i) {
            require(session.start({}), "Start succeeds");
            require(!session.start({}), "Double start rejected");
            auto first = wait_for(session, [](auto& s) { return s.latest != nullptr; });
            require(cv::norm(first.latest->bgr, synthetic_frame(first.latest->id), cv::NORM_INF) == 0, "Frame matches source ID");
            auto original = first.latest->bgr.clone();
            auto later = wait_for(session, [first](auto& s) { return s.latest && s.latest->id >= first.latest->id + 2; });
            require(later.fps > 0 && later.latest->captured_at > first.latest->captured_at, "Measured FPS and monotonic time");
            require(cv::norm(first.latest->bgr, original, cv::NORM_INF) == 0, "Published frame immutable");
            session.request_stop(); session.stop(); session.stop();
            require(session.status().state == CaptureState::Stopped, "Repeated stop");
        }
        session.start({}, std::make_unique<ReusedBuffer>());
        auto held = wait_for(session, [](auto& s) { return s.latest != nullptr; }).latest;
        auto copy = held->bgr.clone();
        wait_for(session, [held](auto& s) { return s.latest && s.latest->id >= held->id + 3; });
        require(cv::norm(held->bgr, copy, cv::NORM_INF) == 0, "Backend buffer cloned");
        session.stop();
        for (bool fail_open : {true, false}) {
            session.start({}, std::make_unique<FaultSource>(fail_open));
            auto failed = wait_for(session, [](auto& s) { return s.state == CaptureState::Error; });
            require(!failed.error.empty(), "Failure has explanation");
            session.stop();
        }
        session.start({SourceKind::Webcam, -1}); // Production backend validation without hardware.
        wait_for(session, [](auto& s) { return s.state == CaptureState::Error; });
        session.stop();
        for (int i = 0; i < 20; ++i) { CaptureSession closing; closing.start({}); } // Immediate close during startup.
        const auto directory = std::filesystem::temp_directory_path() /
            ("workbench-test-" + std::to_string(Clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(directory);
        Frame frame{a, 0, Clock::now(), {}};
        auto image_path = save_snapshot(frame, directory);
        auto reopened = cv::imread(image_path.string());
        require(reopened.size() == a.size() && cv::norm(a,reopened,cv::NORM_INF) == 0, "PNG round trip pixels/dimensions");
        std::ifstream metadata(image_path.parent_path() / "metadata.json");
        std::string json((std::istreambuf_iterator<char>(metadata)), {});
        metadata.close();
        require(json.find("\"synthetic\": true") != std::string::npos, "Metadata source label");
        auto second = save_snapshot(frame, directory);
        require(second != image_path, "Snapshot does not overwrite");
        bool save_failed = false;
        try { save_snapshot(frame, image_path); } catch (const std::exception&) { save_failed = true; }
        require(save_failed, "Unwritable output reported");
        bool empty_failed = false;
        try { save_snapshot(Frame{}, directory); } catch (const std::exception&) { empty_failed = true; }
        require(empty_failed, "Empty frame rejected");
        std::filesystem::remove_all(directory);
        std::cout << "PASS: deterministic frames, 20 cycles, ownership, errors/restart, close, PNG/metadata, save failures\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
