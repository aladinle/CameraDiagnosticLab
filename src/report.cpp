#include "workbench/report.hpp"
#include "workbench/control_report.hpp"
#include "workbench/json.hpp"
#include "workbench/snapshot.hpp"
#include <opencv2/imgcodecs.hpp>
#include <fstream>
#include <iomanip>
#include <locale>
#include <stdexcept>
#include <vector>
#include <cmath>
namespace workbench {
namespace {
void rect_json(std::ostream& out, cv::Rect roi) {
    out << '[' << roi.x << ',' << roi.y << ',' << roi.width << ',' << roi.height << ']';
}
void metrics_json(std::ostream& out, const std::optional<ImageMetrics>& metrics) {
    if (!metrics) { out << "null"; return; }
    const auto& m = *metrics;
    out << "{\"roi_xywh\":"; rect_json(out,m.roi);
    out << ",\"pixels\":" << m.pixels << ",\"mean_dn\":" << m.mean
        << ",\"spatial_stddev_dn\":" << m.spatial_stddev << ",\"min_dn\":" << m.minimum
        << ",\"max_dn\":" << m.maximum << ",\"shadow_percent_le5\":" << m.shadow_percent
        << ",\"highlight_percent_ge250\":" << m.highlight_percent
        << ",\"laplacian_variance_dn2\":" << m.laplacian_variance << ",\"histogram\":[";
    for (std::size_t i=0; i<m.histogram.size(); ++i) { if(i) out << ','; out << m.histogram[i]; }
    out << "]}";
}
void identity_json(std::ostream& out, const Frame& frame) {
    const bool synthetic=frame.source.kind==SourceKind::Synthetic;
    out << "{\"capture_session_id\":" << frame.session_id << ",\"run_id\":" << frame.run_id << ",\"frame_id\":" << frame.id
        << ",\"source\":\"" << (synthetic ? "synthetic" : "webcam")
        << "\",\"camera_index\":" << frame.source.camera_index << ",\"device_path\":";
    if(!synthetic && !frame.source.device_path.empty())json_string(out,frame.source.device_path);else out<<"null";
    out<<",\"selected_device_identity\":";
    if(!synthetic && !frame.source.expected_device_identity.empty())json_string(out,frame.source.expected_device_identity);else out<<"null";
    out<<",\"selected_capture_backend\":";json_string(out,selected_capture_backend(frame.source.kind));out<<",\"synthetic_settings\":";
    if (synthetic) {
        out << "{\"scene\":\"" << synthetic_scene_name(frame.source.scene)
            << "\",\"configured_sigma_dn\":";
        if (frame.source.scene==SyntheticScene::StaticNoise) {
            if (!std::isfinite(frame.source.noise_sigma) || frame.source.noise_sigma<0 || frame.source.noise_sigma>32)
                throw std::invalid_argument("Invalid static synthetic noise sigma in report.");
            out << frame.source.noise_sigma << ",\"seed\":" << frame.source.seed;
        } else out << "null,\"seed\":null";
        out << '}';
    } else out << "null";
    out << ",\"width\":" << frame.bgr.cols << ",\"height\":" << frame.bgr.rows
        << ",\"read_monotonic_ns\":" << std::chrono::duration_cast<std::chrono::nanoseconds>(frame.captured_at.time_since_epoch()).count()
        << ",\"injected_faults\":[]}";
}
}
std::filesystem::path save_analysis(const AnalysisResult& result, const std::filesystem::path& directory) {
    if (!result.request.frame) throw std::invalid_argument("No analyzed frame to export.");
    const auto image = save_snapshot(*result.request.frame, directory);
    const auto bundle = image.parent_path();
    try {
        if (result.request.reference) {
            std::vector<unsigned char> bytes;
            if (!cv::imencode(".png", result.request.reference->bgr, bytes)) throw std::runtime_error("Reference PNG encoding failed.");
            std::ofstream png(bundle / "reference.png", std::ios::binary);
            png.exceptions(std::ios::badbit | std::ios::failbit);
            png.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); png.close();
        }
        if(result.white_balance) {
            std::vector<unsigned char> bytes;
            if(!cv::imencode(".png",result.white_balance->bgr,bytes))throw std::runtime_error("Software WB PNG encoding failed.");
            std::ofstream png(bundle/"software_wb.png",std::ios::binary);png.exceptions(std::ios::badbit|std::ios::failbit);
            png.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));png.close();
        }
        std::ofstream out(bundle / "analysis.json");
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.imbue(std::locale::classic()); out << std::setprecision(12);
        out << "{\n\"schema_version\":1,\n\"current\":"; identity_json(out,*result.request.frame);
        out << ",\n\"metrics\":"; metrics_json(out,result.metrics);
        out << ",\n\"reference\":";
        if (result.request.reference) identity_json(out,*result.request.reference); else out << "null";
        out << ",\n\"reference_metrics\":"; metrics_json(out,result.reference_metrics);
        out << ",\n\"frame_controls\":";write_controls_json(out,result.request.frame->controls);
        out << ",\n\"reference_frame_controls\":";write_controls_json(out,result.request.reference ? result.request.reference->controls : nullptr);
        out << ",\n\"control_session_at_analysis_request\":";write_controls_json(out,result.request.session_controls);
        out << ",\n\"software_white_balance\":";
        if(result.white_balance) {
            out<<"{\"algorithm\":\"gray_world_roi_channel_means\",\"stage\":\"post_capture_not_ISP_tuning\",\"gains_bgr\":[";
            for(std::size_t i=0;i<3;++i){if(i)out<<',';json_number(out,result.white_balance->gains_bgr[i]);}
            out<<"],\"metrics\":";metrics_json(out,result.white_balance_metrics);out<<'}';
        } else out<<"null";
        const bool geometry_matches=result.metrics && result.reference_metrics && result.request.reference &&
            result.metrics->roi==result.reference_metrics->roi && result.request.frame->bgr.size()==result.request.reference->bgr.size();
        out << ",\n\"comparison_geometry_matches\":" << (geometry_matches ? "true" : "false");
        out << ",\n\"after_minus_before\":";
        if (geometry_matches) {
            out << "{\"mean_dn\":" << result.metrics->mean-result.reference_metrics->mean
                << ",\"laplacian_variance_dn2\":" << result.metrics->laplacian_variance-result.reference_metrics->laplacian_variance << '}';
        } else out << "null";
        out << ",\n\"static_scene_confirmed_by_user\":" << (result.request.static_scene_confirmed ? "true" : "false");
        out << ",\n\"analysis_error\":"; json_string(out,result.error);
        out << ",\n\"reference_error\":"; json_string(out,result.reference_error);
        const auto& n = result.noise;
        out << ",\n\"temporal_variation\":{\"samples\":" << n.samples << ",\"target\":" << n.target
            << ",\"complete\":" << (n.complete ? "true" : "false") << ",\"rms_dn\":" << n.rms_dn
            << ",\"run_id\":" << n.run_id << ",\"first_frame\":" << n.first_frame << ",\"last_frame\":" << n.last_frame
            << ",\"roi_xywh\":"; rect_json(out,n.roi);
        out << ",\"error\":"; json_string(out,n.error);out<<",\"controls_at_measurement_start\":";write_controls_json(out,result.noise_controls);out << "},\n";
        out << "\"definitions\":\"OpenCV BGR2GRAY 8-bit code values; inclusive shadow<=5/highlight>=250; population spatial stddev; variance of ksize=1 Laplacian with ROI-isolated reflect101 border. Temporal RMS uses per-pixel sample variance over 32 distinct observed frames.\",\n"
            << "\"limitations\":\"Code values are not linear luminance. Sharpness is scene/noise dependent, not complete image quality. Temporal variation includes motion, lighting and camera processing changes; not isolated sensor noise. Comparison requires controlled scene/settings/ROI.\"\n}\n";
        out.close();
        return bundle / "analysis.json";
    } catch (...) {
        std::error_code ignored; std::filesystem::remove_all(bundle, ignored); // Only this call's reserved bundle.
        throw;
    }
}
}
