#include "workbench/snapshot.hpp"
#include "workbench/control_report.hpp"
#include "workbench/json.hpp"
#include <opencv2/imgcodecs.hpp>
#include <atomic>
#include <fstream>
#include <locale>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace workbench {
std::filesystem::path save_snapshot(const Frame& frame, const std::filesystem::path& directory) {
    if (directory.empty()) throw std::runtime_error("Choose an output directory first.");
    if (frame.bgr.empty() || frame.bgr.type() != CV_8UC3)
        throw std::runtime_error("No valid BGR frame available to save.");
    if (frame.source.kind==SourceKind::Synthetic && frame.source.scene==SyntheticScene::StaticNoise &&
        (!std::isfinite(frame.source.noise_sigma) || frame.source.noise_sigma<0 || frame.source.noise_sigma>32))
        throw std::invalid_argument("Invalid static synthetic noise sigma in snapshot.");
    std::filesystem::create_directories(directory);
    static std::atomic<unsigned long long> sequence{0};
    const auto ticks = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::filesystem::path bundle;
    for (int attempt = 0; attempt < 100; ++attempt) {
        bundle = directory / ("capture-" + std::to_string(ticks) + "-" + std::to_string(sequence++));
        if (std::filesystem::create_directory(bundle)) break;
        bundle.clear();
    }
    if (bundle.empty()) throw std::runtime_error("Could not reserve a unique capture directory.");
    try {
        std::vector<unsigned char> bytes;
        if (!cv::imencode(".png", frame.bgr, bytes)) throw std::runtime_error("PNG encoding failed.");
        const auto image = bundle / "frame.png";
        std::ofstream png(image, std::ios::binary);
        png.exceptions(std::ios::badbit | std::ios::failbit);
        png.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        png.close();
        std::ofstream metadata(bundle / "metadata.json");
        metadata.exceptions(std::ios::badbit | std::ios::failbit);
        metadata.imbue(std::locale::classic());
        metadata << "{\n  \"source\": \""
                 << (frame.source.kind == SourceKind::Synthetic ? "synthetic" : "webcam")
                 << "\",\n  \"synthetic\": " << (frame.source.kind == SourceKind::Synthetic ? "true" : "false")
                 << ",\n  \"injected_faults\": [],\n  \"camera_index\": " << frame.source.camera_index
                 << ",\n  \"device_path\": ";
        if(frame.source.kind==SourceKind::Webcam && !frame.source.device_path.empty())json_string(metadata,frame.source.device_path);else metadata<<"null";
        metadata<<",\n  \"selected_device_identity\": ";
        if(frame.source.kind==SourceKind::Webcam && !frame.source.expected_device_identity.empty())json_string(metadata,frame.source.expected_device_identity);else metadata<<"null";
        metadata << ",\n  \"selected_capture_backend\": ";json_string(metadata,selected_capture_backend(frame.source.kind));
        metadata<<",\n  \"capture_session_id\": "<<frame.session_id;
        metadata << ",\n  \"synthetic_settings\": ";
        if (frame.source.kind==SourceKind::Synthetic) {
            metadata << "{\"scene\":\"" << synthetic_scene_name(frame.source.scene)
                << "\",\"configured_sigma_dn\":";
            if (frame.source.scene==SyntheticScene::StaticNoise)
                metadata << frame.source.noise_sigma << ",\"seed\":" << frame.source.seed;
            else metadata << "null,\"seed\":null";
            metadata << '}';
        } else metadata << "null";
        metadata                 << ",\n  \"frame_id\": " << frame.id
                 << ",\n  \"width\": " << frame.bgr.cols << ",\n  \"height\": " << frame.bgr.rows
                 << ",\n  \"capture_monotonic_ns\": "
                 << std::chrono::duration_cast<std::chrono::nanoseconds>(frame.captured_at.time_since_epoch()).count()
                 << ",\n  \"run_id\": " << frame.run_id
                 << ",\n  \"enqueued_monotonic_ns\": "
                 << std::chrono::duration_cast<std::chrono::nanoseconds>(frame.enqueued_at.time_since_epoch()).count()
                 << ",\n  \"processing_started_monotonic_ns\": "
                 << std::chrono::duration_cast<std::chrono::nanoseconds>(frame.processing_started_at.time_since_epoch()).count()
                 << ",\n  \"processed_monotonic_ns\": "
                 << std::chrono::duration_cast<std::chrono::nanoseconds>(frame.processed_at.time_since_epoch()).count()
                 << ",\n  \"timestamp_origin\": \"application_read_completion_not_sensor_exposure\""
                 << ",\n  \"saved_unix_us\": " << ticks << ",\n  \"frame_controls\": ";
        write_controls_json(metadata,frame.controls);metadata<<"\n}\n";
        metadata.close();
        return image;
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(bundle, ignored); // Only the newly reserved bundle owned by this call.
        throw;
    }
}
}
