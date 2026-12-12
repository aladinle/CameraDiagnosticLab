#include "workbench/capture.hpp"
#include "workbench/snapshot.hpp"
#include "workbench/analysis.hpp"
#include "workbench/report.hpp"
#include "workbench/controls_ui.hpp"
#include "workbench/camera_devices.hpp"
#include "workbench/capture_group.hpp"
#include "workbench/camera_workspace.hpp"
#include "workbench/diagnostics.hpp"
#include <array>
#include <cmath>
#include <cfloat>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <GLFW/glfw3.h>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
struct Desktop {
    GLFWwindow* window = nullptr;
    bool glfw = false, imgui = false, platform = false, renderer = false;
    Desktop() = default;
    Desktop(const Desktop&) = delete;
    Desktop& operator=(const Desktop&) = delete;
    void initialize() {
        glfwSetErrorCallback([](int code, const char* message) { std::cerr << "GLFW " << code << ": " << message << '\n'; });
        if (!glfwInit()) throw std::runtime_error("GLFW initialization failed. Check desktop/graphics driver.");
        glfw = true;
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
        const float dpi = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor());
        window = glfwCreateWindow(static_cast<int>(1180 * dpi), static_cast<int>(800 * dpi), "Camera Diagnostics and Image Tuning Workbench", nullptr, nullptr);
        if (!window) throw std::runtime_error("Cannot create OpenGL 3.3 window.");
        glfwMakeContextCurrent(window);
        glfwSwapInterval(1);
        IMGUI_CHECKVERSION();
        ImGui::CreateContext(); imgui = true;
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::StyleColorsDark();
        auto& style = ImGui::GetStyle();
        style.WindowPadding = ImVec2(22,18);
        style.FramePadding = ImVec2(10,7);
        style.ItemSpacing = ImVec2(12,10);
        style.FrameRounding = 4;
        style.FontSizeBase = 17;
        style.ScaleAllSizes(dpi);
        style.FontScaleDpi = dpi;
        style.Colors[ImGuiCol_WindowBg] = ImVec4(.055f,.07f,.095f,1);
        style.Colors[ImGuiCol_Button] = ImVec4(.10f,.30f,.40f,1);
        style.Colors[ImGuiCol_Header] = ImVec4(.10f,.30f,.40f,1);
        platform = ImGui_ImplGlfw_InitForOpenGL(window, true);
        if (!platform) throw std::runtime_error("ImGui GLFW initialization failed.");
        renderer = ImGui_ImplOpenGL3_Init("#version 330");
        if (!renderer) throw std::runtime_error("ImGui OpenGL initialization failed.");
    }
    ~Desktop() {
        if (renderer) ImGui_ImplOpenGL3_Shutdown();
        if (platform) ImGui_ImplGlfw_Shutdown();
        if (imgui) ImGui::DestroyContext();
        if (window) glfwDestroyWindow(window);
        if (glfw) glfwTerminate();
    }
};
class Texture {
    GLuint id_ = 0;
    int width_ = 0, height_ = 0;
public:
    Texture() = default;
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    ~Texture() { if (id_) glDeleteTextures(1, &id_); }
    void upload(const cv::Mat& rgb) {
        if (!id_) {
            glGenTextures(1, &id_);
            glBindTexture(GL_TEXTURE_2D, id_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F /* GL_CLAMP_TO_EDGE (Windows GL 1.1 headers omit it) */);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F /* GL_CLAMP_TO_EDGE (Windows GL 1.1 headers omit it) */);
        }
        GLint alignment = 0;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1); // RGB rows need not be a multiple of four bytes.
        glBindTexture(GL_TEXTURE_2D, id_);
        if (width_ != rgb.cols || height_ != rgb.rows) {
            width_ = rgb.cols; height_ = rgb.rows;
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width_, height_, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data);
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGB, GL_UNSIGNED_BYTE, rgb.data);
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    ImTextureID id() const { return static_cast<ImTextureID>(id_); }
};
}
int main(int argc, char** argv) {
    try {
        cv::setNumThreads(1); // Configure process-wide OpenCV operations before workers.
        const bool controls_smoke=argc==2 && std::string(argv[1])=="--controls-smoke-test";
        const bool smoke = argc == 2 && std::string(argv[1]) == "--smoke-test";
        const bool grid_smoke=argc==2 && (std::string(argv[1])=="--grid-smoke-test" || std::string(argv[1])=="--grid-webcam-smoke-test" || std::string(argv[1])=="--grid-error-smoke-test" || std::string(argv[1])=="--grid-narrow-smoke-test");
        const bool per_camera_smoke=argc==2 && (std::string(argv[1])=="--per-camera-smoke-test" || std::string(argv[1])=="--per-camera-webcam-smoke-test");
        const bool per_camera_webcam=per_camera_smoke && std::string(argv[1])=="--per-camera-webcam-smoke-test";
        int workspace_phase=0;bool workspace_smoke_saved=false;
        std::array<std::uint64_t,2> workspace_settle{};
        std::array<std::shared_ptr<const workbench::Frame>,2> workspace_references{};
        const bool grid_error=grid_smoke && std::string(argv[1])=="--grid-error-smoke-test";
        const bool grid_webcam=grid_smoke && std::string(argv[1])=="--grid-webcam-smoke-test";
        const bool grid_narrow=grid_smoke && std::string(argv[1])=="--grid-narrow-smoke-test";
        Desktop desktop; desktop.initialize();
        if(grid_narrow)glfwSetWindowSize(desktop.window,820,1000);
        Texture texture, reference_texture, wb_texture;
        std::array<Texture,workbench::CaptureGroup::capacity> grid_textures;
        std::array<std::shared_ptr<const workbench::Frame>,workbench::CaptureGroup::capacity> grid_frames{},grid_uploaded{};
        bool grid_view=!smoke && !controls_smoke;
        int grid_phase=0;
        bool grid_smoke_saved=false, narrow_layout_seen=false;
        std::uint64_t grid_peer_count=0;
        std::array<std::uint64_t,2> grid_presented{};
        std::array<workbench::ControlPanel,workbench::CaptureGroup::capacity> control_panels;
        std::array<workbench::CameraWorkspace,workbench::CaptureGroup::capacity> workspaces;
        workbench::CaptureGroup captures;
        std::size_t focus=0, requested_focus=0;
        std::uint64_t configured_generation=0;
        bool two_synthetic=false;
        std::uint64_t grid_generation=0;
        int selection = 0, camera_index = 0, scene = 0;
#ifdef _WIN32
        workbench::CameraSelection cameras;
        workbench::CameraDiscovery discovery;
        std::string camera_message;
        bool discovery_requested=false;
#endif
#ifdef __linux__
        char device_path[512]{};
#endif
        float sigma = 8;
        std::shared_ptr<const workbench::AnalysisResult> wb_uploaded;
        int control_smoke_phase=0;double smoke_target=128;bool control_smoke_saved=false;
        char output[1024] = "captures";
        std::future<std::filesystem::path> saving;
        std::string save_message, save_origin;
        std::shared_ptr<const workbench::Frame> uploaded, reference_uploaded;
        bool closing = false, smoke_saved = false, dragging=false;
        ImVec2 drag_start;
        int rendered_frames = 0, distinct_frames = 0;
        std::shared_ptr<const workbench::Frame> previous_smoke;
        const auto launched = workbench::Clock::now();
        if (smoke) {
            workbench::SourceConfig config;
            config.scene = workbench::SyntheticScene::StaticNoise;
            captures.configure({config}); configured_generation=captures.generation();captures.start(0); scene = 1;
        }
        if(controls_smoke) {
            workbench::SourceConfig config;config.scene=workbench::SyntheticScene::FocusChart;
            captures.configure({config});configured_generation=captures.generation();captures.start(0);scene=2;
        }
        if(grid_smoke) {
            workbench::SourceConfig a,b;b.scene=workbench::SyntheticScene::FocusChart;
            if(grid_webcam) {
                const auto catalog=workbench::enumerate_cameras();
                if(!catalog.complete || catalog.devices.empty() || !workbench::selectable_camera(catalog,catalog.devices.front()))
                    throw std::runtime_error("Grid webcam smoke requires a selectable Windows camera.");
                a.kind=workbench::SourceKind::Webcam;a.camera_index=catalog.devices.front().index;
                a.expected_device_identity=catalog.devices.front().identity;
            }
            if(!captures.configure({a,b}))throw std::runtime_error("Grid smoke setup failed.");
            if(grid_error) {
                workbench::DiagnosticConfig fault;fault.source=a;fault.faults.error_at=10;
                if(!captures.start(0,workbench::make_diagnostic_source(fault,true)) || !captures.start(1))throw std::runtime_error("Grid fault smoke setup failed.");
            }else if(captures.start_all()!=2)throw std::runtime_error("Grid smoke start failed.");
            configured_generation=captures.generation();two_synthetic=!grid_webcam;
        }
        if(per_camera_smoke) {
            workbench::SourceConfig a,b;a.scene=b.scene=workbench::SyntheticScene::StaticNoise;
            a.seed=111;b.seed=222;b.noise_sigma=4;
            if(per_camera_webcam) {
                const auto catalog=workbench::enumerate_cameras();
                if(!catalog.complete || catalog.devices.empty() || !workbench::selectable_camera(catalog,catalog.devices.front()))throw std::runtime_error("Per-camera hardware smoke requires a selectable Windows webcam.");
                a.kind=workbench::SourceKind::Webcam;a.camera_index=catalog.devices.front().index;a.expected_device_identity=catalog.devices.front().identity;
            }
            if(!captures.configure({a,b}) || captures.start_all()!=2)throw std::runtime_error("Per-camera smoke setup failed.");
            configured_generation=captures.generation();two_synthetic=!per_camera_webcam;
        }
        while (true) {
            glfwPollEvents();
#ifdef _WIN32
            workbench::CameraCatalog updated_cameras;
            if(discovery.poll(updated_cameras)) {
                const auto removed=cameras.refresh(std::move(updated_cameras));
                camera_message=removed ? "Some selections were removed: device missing, identity ambiguous, or refresh failed." : "Camera list refreshed.";
            }
#endif
            if(requested_focus>=captures.size())requested_focus=0;
            if(focus!=requested_focus || configured_generation!=captures.generation()) {
                focus=requested_focus;configured_generation=captures.generation();
                uploaded.reset();reference_uploaded.reset();wb_uploaded.reset();dragging=false;
            }
            for(std::size_t slot=0;slot<workspaces.size();++slot) {
                if(slot<captures.size()) {
                    if(workspaces[slot].bind(captures.source(slot),captures.session(slot).session_id(),captures.generation()))control_panels[slot]={};
                }else if(workspaces[slot].generation()) {workspaces[slot].clear();control_panels[slot]={};}
            }
            auto& workspace=workspaces[focus];
            auto& control_panel=control_panels[focus];
            auto& roi_enabled=workspace.settings.roi_enabled;
            auto& roi_values=workspace.settings.roi;
            auto& static_confirmed=workspace.settings.static_scene_confirmed;
            auto& software_wb=workspace.settings.software_white_balance;
            auto& capture=captures.session(focus);
            auto status = capture.status();
            const bool active = status.state == workbench::CaptureState::Starting ||
                status.state == workbench::CaptureState::Running || status.state == workbench::CaptureState::Stopping;
            const bool any_active=captures.any_active();
            if (glfwWindowShouldClose(desktop.window) && !closing) { closing=true; captures.request_stop_all(); }
            if (saving.valid() && saving.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try { save_message = "Saved " + save_origin + ": " + saving.get().u8string(); }
                catch (const std::exception& e) { save_message = std::string("Save failed: ") + e.what(); }
            }
            if (closing && !any_active && !saving.valid()
#ifdef _WIN32
                && !discovery.busy()
#endif
                ) break;
            if(grid_generation!=captures.generation()) {
                grid_generation=captures.generation();
                for(auto& frame:grid_frames)frame.reset();
                for(auto& frame:grid_uploaded)frame.reset();
            }
            const bool window_visible=!glfwGetWindowAttrib(desktop.window, GLFW_ICONIFIED) && !closing;
            bool grid_acquired=false;
            if (window_visible) {
                grid_acquired=grid_view;
                for(std::size_t slot=0;slot<grid_frames.size();++slot) {
                    grid_frames[slot]=slot<captures.size()?captures.session(slot).acquire_display_frame():nullptr;
                    if(slot<captures.size()) {
                        auto observed=captures.session(slot).status();observed.latest=grid_frames[slot];
                        workspaces[slot].observe(observed);
                    }
                    if(!grid_frames[slot])grid_uploaded[slot].reset();
                    else if(grid_view && grid_frames[slot]!=grid_uploaded[slot]) {
                        grid_textures[slot].upload(grid_frames[slot]->rgb);grid_uploaded[slot]=grid_frames[slot];
                    }
                }
            }
            const auto displayed=workspace.frame();
            const auto reference=workspace.reference();
            const auto detail_context=workspace.context_id();
            if(smoke && displayed) {
                static_confirmed=true;roi_enabled=true;roi_values={32,32,128,128};
                if(!workspace.noise_request())workspace.begin_noise();
            }
            if(controls_smoke) {static_confirmed=true;software_wb=true;}
            auto analysis_status = workspace.status();
            auto analysis = analysis_status.latest;
            if (analysis && (!displayed || analysis->request.frame->run_id != displayed->run_id || analysis->request.context_id!=detail_context)) analysis.reset();
            auto shown = analysis ? analysis->request.frame : nullptr;
            if (shown && shown!=uploaded) { texture.upload(shown->rgb); uploaded=shown; }
            if(analysis && analysis->white_balance && analysis!=wb_uploaded) {wb_texture.upload(analysis->white_balance_rgb);wb_uploaded=analysis;}
            if(!analysis || !analysis->white_balance) wb_uploaded.reset();
            auto shown_reference = analysis ? analysis->request.reference : nullptr;
            if (!shown_reference) reference_uploaded.reset();
            if (shown_reference && shown_reference!=reference_uploaded) {
                reference_texture.upload(shown_reference->rgb); reference_uploaded=shown_reference;
            }
            ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplGlfw_NewFrame(); ImGui::NewFrame();
            const auto* viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos); ImGui::SetNextWindowSize(viewport->WorkSize);
            ImGui::Begin("Workbench",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
            ImGui::TextColored(ImVec4(.3f,.8f,.9f,1),"CAMERA LAB / CONCURRENT CAPTURE");
            ImGui::TextDisabled("Grid preview and per-source diagnostics; select Details for image analysis");
            if(grid_error)ImGui::TextWrapped("TEST MODE: INJECTED synthetic read fault in slot 1, first run only. No physical fault.");
            std::array<std::shared_ptr<const workbench::Frame>,workbench::CaptureGroup::capacity> submitted_frames{};
            if(any_active)ImGui::TextDisabled("Sources locked while capturing. Stop All to change selection.");
            ImGui::BeginDisabled(closing);
            if(!any_active && !grid_smoke && !per_camera_smoke) {
            ImGui::SetNextItemWidth(ImGui::GetFontSize()*18);
#ifdef __linux__
            const char* sources[]={"Synthetic","Webcam / V4L2"};
#else
            const char* sources[]={"Synthetic","Webcam / DirectShow"};
#endif
            ImGui::Combo("Source",&selection,sources,2); ImGui::SameLine();
            if (selection==1) {
#ifdef _WIN32
                ImGui::TextUnformatted("DirectShow device list");
#else
                ImGui::SetNextItemWidth(ImGui::GetFontSize()*5); ImGui::InputInt("Index",&camera_index);
#endif
            }
            else {
                ImGui::SetNextItemWidth(ImGui::GetFontSize()*21);
                const char* scenes[]={"Moving color bars","Static gray + simulated noise","Static focus chart"};
                ImGui::Combo("Scene",&scene,scenes,3);
                ImGui::Checkbox("Two synthetic streams (simulation)",&two_synthetic);
                if (scene==1) { ImGui::SetNextItemWidth(ImGui::GetFontSize()*12); ImGui::SliderFloat("Sigma DN (seed 12345)",&sigma,0,32,"%.1f"); }
            }
#ifdef __linux__
            if(selection==1) {ImGui::TextUnformatted("Device path (empty uses index)");ImGui::SetNextItemWidth(-1);ImGui::InputText("##device_path",device_path,sizeof(device_path));}
#endif
#ifdef _WIN32
            if(selection==1) {
                if(!discovery_requested && !closing && !any_active) {
                    discovery_requested=true;
                    try {discovery.refresh();}catch(const std::exception& e){camera_message=e.what();}
                }
                ImGui::BeginDisabled(discovery.busy());
                if(ImGui::Button("Refresh cameras")) {
                    try {discovery.refresh();camera_message.clear();}
                    catch(const std::exception& e){camera_message=e.what();}
                }
                ImGui::EndDisabled();
                if(discovery.busy())ImGui::TextUnformatted("Reading camera list...");
                if(!camera_message.empty())ImGui::TextWrapped("%s",camera_message.c_str());
                if(!cameras.catalog().error.empty())ImGui::TextWrapped("Camera list: %s",cameras.catalog().error.c_str());
                if(cameras.catalog().complete && cameras.catalog().devices.empty())ImGui::TextUnformatted("No video capture devices found. Connect a camera and Refresh.");
                ImGui::Text("Selected %zu/%zu. Inspect one stream while both may capture.",cameras.selected().size(),workbench::CameraSelection::capacity);
                ImGui::BeginChild("Camera choices",ImVec2(0,ImGui::GetFontSize()*6),ImGuiChildFlags_Borders);
                for(std::size_t i=0;i<cameras.catalog().devices.size();++i) {
                    const auto& device=cameras.catalog().devices[i];
                    const bool valid=workbench::selectable_camera(cameras.catalog(),device);
                    bool chosen=std::find(cameras.selected().begin(),cameras.selected().end(),device.identity)!=cameras.selected().end();
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::BeginDisabled(discovery.busy() || !valid || (!chosen && cameras.selected().size()==workbench::CameraSelection::capacity));
                    if(ImGui::Checkbox("##select",&chosen))cameras.select(device.identity,chosen);
                    ImGui::EndDisabled();ImGui::SameLine();
                    ImGui::Text("%s (index %d)",device.name.c_str(),device.index);
                    if(valid && chosen) {
                        ImGui::SameLine();
                        if(ImGui::RadioButton("Preview",cameras.preview()==device.identity)) {
                            cameras.set_preview(device.identity);
                            requested_focus=static_cast<std::size_t>(std::find(cameras.selected().begin(),cameras.selected().end(),device.identity)-cameras.selected().begin());
                        }
                    }
                    if(!valid)ImGui::TextWrapped("Unavailable: missing/duplicate identity, ambiguous index, or incomplete listing.");
                    if(!device.identity.empty() && ImGui::TreeNode("Device identifier")) {
                        ImGui::TextWrapped("%s",device.identity.c_str());ImGui::TreePop();
                    }
                    ImGui::PopID();
                }
                ImGui::EndChild();
            }
#endif
            if(!any_active && !closing
#ifdef _WIN32
                && !discovery.busy()
#endif
                ) {
                std::vector<workbench::SourceConfig> sources_to_prepare;
                if(selection==0) {
                    workbench::SourceConfig config;
                    config.scene=scene==1 ? workbench::SyntheticScene::StaticNoise : scene==2 ? workbench::SyntheticScene::FocusChart : workbench::SyntheticScene::MovingBars;
                    config.noise_sigma=sigma;sources_to_prepare.push_back(config);
                    if(two_synthetic) {++config.seed;sources_to_prepare.push_back(config);}
                }else {
#ifdef _WIN32
                    for(const auto& identity:cameras.selected())if(const auto* c=cameras.find(identity)) {
                        workbench::SourceConfig config;config.kind=workbench::SourceKind::Webcam;
                        config.camera_index=c->index;config.expected_device_identity=c->identity;sources_to_prepare.push_back(config);
                    }
#else
                    workbench::SourceConfig config;config.kind=workbench::SourceKind::Webcam;config.camera_index=camera_index;
#ifdef __linux__
                    config.device_path=device_path;
#endif
                    sources_to_prepare.push_back(config);
#endif
                }
                captures.configure(std::move(sources_to_prepare));
            }
            }
            ImGui::EndDisabled();
            if(!captures.error().empty())ImGui::TextWrapped("Capture setup: %s",captures.error().c_str());
            const bool preparing=
#ifdef _WIN32
                discovery.busy();
#else
                false;
#endif
            ImGui::BeginDisabled(closing || captures.size()==0 || preparing || !captures.error().empty());
            if(ImGui::Button("Start All"))captures.start_all();
            ImGui::EndDisabled();ImGui::SameLine();
            ImGui::BeginDisabled(closing || !any_active);
            if(ImGui::Button("Stop All"))captures.request_stop_all();
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(ImGui::RadioButton("Grid",grid_view))grid_view=true;
            ImGui::SameLine();
            if(ImGui::RadioButton("Details",!grid_view))grid_view=false;
            if(!grid_view)for(std::size_t slot=0;slot<captures.size();++slot) {
                ImGui::PushID(static_cast<int>(slot));
                const auto slot_status=captures.session(slot).status();const auto& source=captures.source(slot);
                ImGui::BeginDisabled(closing);
                if(ImGui::RadioButton("Inspect",requested_focus==slot))requested_focus=slot;
                ImGui::EndDisabled();ImGui::SameLine();
                ImGui::Text("Slot %zu / %s%s | %s | %.1f fps | captured %llu",slot+1,
                    source.kind==workbench::SourceKind::Synthetic ? "SYNTHETIC" : "WEBCAM",
                    source.kind==workbench::SourceKind::Synthetic ? " (simulation)" : "",
                    workbench::state_name(slot_status.state),slot_status.fps,static_cast<unsigned long long>(slot_status.stats.captured));
                ImGui::SameLine();ImGui::BeginDisabled(closing || preparing || !captures.error().empty() || workbench::capture_active(slot_status.state));
                if(ImGui::Button("Start"))captures.start(slot);
                ImGui::EndDisabled();ImGui::SameLine();
                ImGui::BeginDisabled(closing || !workbench::capture_active(slot_status.state));
                if(ImGui::Button("Stop"))captures.session(slot).request_stop();
                ImGui::EndDisabled();
                if(source.kind==workbench::SourceKind::Webcam)ImGui::Text("Camera index %d",source.camera_index);
                if(!slot_status.error.empty())ImGui::TextWrapped("Slot %zu error: %s",slot+1,slot_status.error.c_str());
                ImGui::PopID();
            }
            if(!grid_view)ImGui::Text("Details: slot %zu. Analysis, reference and controls belong to this camera; background analysis continues.",focus+1);
            if (closing) ImGui::TextUnformatted("Closing: waiting for all capture workers, discovery and pending save...");
            bool image_submitted=false;
            if(!grid_view) {
            if (ImGui::CollapsingHeader("Pipeline diagnostics")) {
                const auto& s=status.stats;
                ImGui::Text("Queue %zu/%zu (peak %zu) | captured %llu / processed %llu",s.queue_depth,workbench::CaptureSession::queue_capacity,s.queue_high_water,
                    static_cast<unsigned long long>(s.captured),static_cast<unsigned long long>(s.processed));
                ImGui::Text("Application drops: processing %llu | display %llu | stop/error %llu | analysis requests %llu",
                    static_cast<unsigned long long>(s.processing_drops),static_cast<unsigned long long>(s.display_drops),
                    static_cast<unsigned long long>(s.shutdown_discards),static_cast<unsigned long long>(analysis_status.replaced_requests));
                ImGui::Text("Latest ms: queue %.2f | RGB/feedback %.2f | read-to-processed %.2f | read-to-display %.2f",
                    s.queue_wait_ms,s.processing_ms,s.capture_to_processed_ms,s.display_latency_ms);
                ImGui::TextWrapped("RGB/feedback timing excludes analysis. Display submission includes analysis lag when an analyzed frame is shown. Camera/transport losses and exposure timing: unknown.");
            }
            ImGui::TextUnformatted("Output directory"); ImGui::SameLine();
            ImGui::SetNextItemWidth(-1); ImGui::InputText("##output",output,sizeof(output));
            ImGui::BeginDisabled(!analysis || !analysis->metrics || saving.valid() || closing || requested_focus!=focus || configured_generation!=captures.generation());
            if (ImGui::Button("Export PNG + metrics JSON")) {
                auto result=analysis; auto directory=std::filesystem::u8path(output);
                saving=std::async(std::launch::async,[result,directory]{ return workbench::save_analysis(*result,directory); });
                save_origin="slot " + std::to_string(focus+1) + " run " + std::to_string(result->request.frame->run_id);
                save_message="Saving " + save_origin + " analyzed frame, reference and metrics...";
            }
            ImGui::EndDisabled();
            if (!save_message.empty()) ImGui::TextWrapped("%s",save_message.c_str());
            ImGui::Separator();
            const float left_width=std::min(ImGui::GetFontSize()*30,ImGui::GetContentRegionAvail().x*.43f);
            ImGui::BeginChild("Measurements",ImVec2(left_width,0),ImGuiChildFlags_Borders);
            ImGui::BeginDisabled(requested_focus!=focus || configured_generation!=captures.generation());
            control_panel.draw(capture,status,static_confirmed,closing,[&](workbench::ControlCommand command){return workspace.submit_control(capture,command);});
            ImGui::EndDisabled();
            ImGui::Separator();
            ImGui::Checkbox("Software WB / gray-world (post-capture)",&software_wb);
            ImGui::TextWrapped("Software channel scaling changes a derived image; it is not physical white balance control or ISP tuning.");
            if(analysis && analysis->white_balance) {
                const auto& gains=analysis->white_balance->gains_bgr;
                ImGui::Text("Software gains B/G/R %.3f / %.3f / %.3f",gains[0],gains[1],gains[2]);
                ImGui::Text("Corrected mean %.2f / sharpness %.2f",analysis->white_balance_metrics->mean,analysis->white_balance_metrics->laplacian_variance);
            }
            ImGui::Separator();
            ImGui::TextUnformatted("Region of interest");
            ImGui::BeginDisabled(!displayed || closing);
            ImGui::Checkbox("Use ROI",&roi_enabled);
            if (roi_enabled) {
                ImGui::SetNextItemWidth(-1); ImGui::InputInt4("##roi",roi_values.data());
                ImGui::TextDisabled("x / y / width / height (pixels)");
            }
            if (displayed) {
                roi_values[0]=std::clamp(roi_values[0],0,displayed->bgr.cols-1);
                roi_values[1]=std::clamp(roi_values[1],0,displayed->bgr.rows-1);
                roi_values[2]=std::clamp(roi_values[2],1,displayed->bgr.cols-roi_values[0]);
                roi_values[3]=std::clamp(roi_values[3],1,displayed->bgr.rows-roi_values[1]);
            }
            ImGui::BeginDisabled(!shown);
            if (ImGui::Button("Keep as before")) workspace.keep_reference(shown);
            ImGui::EndDisabled();
            ImGui::SameLine(); if (ImGui::Button("Clear before")) workspace.clear_reference();
            ImGui::EndDisabled();
            ImGui::TextWrapped("Drag on Current preview to select ROI. Changes also work on the last stopped frame.");
            const std::optional<cv::Rect> desired_roi=roi_enabled ? std::optional<cv::Rect>(cv::Rect(roi_values[0],roi_values[1],roi_values[2],roi_values[3])) : std::nullopt;
            if (analysis && (analysis->request.roi!=desired_roi || analysis->request.reference!=reference))
                ImGui::TextColored(ImVec4(1,.7f,.2f,1),"Updating ROI/reference metrics...");
            ImGui::TextWrapped("Cyan: computed ROI. Orange: pending ROI selection.");
            if (analysis && !analysis->error.empty()) ImGui::TextWrapped("Analysis error: %s",analysis->error.c_str());
            if (analysis && analysis->metrics) {
                const auto& m=*analysis->metrics;
                ImGui::Separator();
                ImGui::Text("Metrics: run %llu / frame %llu",static_cast<unsigned long long>(analysis->request.frame->run_id),static_cast<unsigned long long>(analysis->request.frame->id));
                ImGui::Text("ROI [%d,%d,%d,%d] | %llu pixels",m.roi.x,m.roi.y,m.roi.width,m.roi.height,static_cast<unsigned long long>(m.pixels));
                ImGui::Text("Mean %.2f DN | spatial stddev %.2f",m.mean,m.spatial_stddev);
                ImGui::Text("Min %.0f | max %.0f",m.minimum,m.maximum);
                ImGui::Text("Shadows <=5: %.2f%% | highlights >=250: %.2f%%",m.shadow_percent,m.highlight_percent);
                ImGui::Text("Laplacian variance: %.2f DN^2",m.laplacian_variance);
                std::array<float,256> bins{};
                for (std::size_t i=0;i<bins.size();++i) bins[i]=static_cast<float>(m.histogram[i]);
                ImGui::PlotHistogram("##histogram",bins.data(),256,0,"Gray histogram / 0..255",0,FLT_MAX,ImVec2(-1,ImGui::GetFontSize()*6));
                if (analysis->reference_metrics) {
                    const auto& b=*analysis->reference_metrics;
                    if (b.roi==m.roi && shown_reference->bgr.size()==shown->bgr.size()) {
                        ImGui::Text("After - before: mean %+.2f DN",m.mean-b.mean);
                        ImGui::Text("Sharpness delta %+.2f DN^2",m.laplacian_variance-b.laplacian_variance);
                        ImGui::TextWrapped("Comparison assumes the same controlled scene, camera settings and ROI.");
                    } else ImGui::TextWrapped("Comparison geometry differs; numeric deltas disabled.");
                }
                if (!analysis->reference_error.empty()) ImGui::TextWrapped("Before analysis: %s",analysis->reference_error.c_str());
            }
            ImGui::Separator(); ImGui::TextUnformatted("Controlled temporal variation");
            if(!workspace.notice().empty())ImGui::TextWrapped("%s",workspace.notice().c_str());
            ImGui::Checkbox("Scene and camera settings held fixed",&static_confirmed);
            const bool moving=shown && shown->source.kind==workbench::SourceKind::Synthetic && shown->source.scene==workbench::SyntheticScene::MovingBars;
            ImGui::BeginDisabled(!active || !shown || !static_confirmed || moving || closing || (status.controls && status.controls->experiment.active));
            if (ImGui::Button("Measure 32 observed frames")) workspace.begin_noise();
            ImGui::EndDisabled();
            if (moving) ImGui::TextWrapped("Use the static synthetic scene for a controlled noise experiment.");
            if (analysis) {
                const auto& n=analysis->noise;
                ImGui::Text("Samples %d / %d%s",n.samples,n.target,n.complete ? " / complete" : "");
                if (n.samples>1) ImGui::Text("Temporal RMS %.3f DN%s",n.rms_dn,n.complete ? "" : " (partial)");
                if (!n.error.empty()) ImGui::TextWrapped("%s",n.error.c_str());
            }
            ImGui::TextWrapped("Spatial stddev includes scene texture. Temporal RMS also includes motion, flicker and processing changes; it does not isolate sensor noise.");
            ImGui::TextWrapped("Gray code values are not linear luminance. Laplacian variance is affected by scene detail and noise; it is not a complete quality score.");
            ImGui::EndChild(); ImGui::SameLine();
            ImGui::BeginChild("Preview",ImVec2(0,0),ImGuiChildFlags_Borders);
            auto draw_image=[&](const std::shared_ptr<const workbench::Frame>& frame, Texture& tex, ImVec2 space, bool selectable, const std::optional<workbench::ImageMetrics>& measured) {
                if (!frame) { ImGui::TextDisabled("No frame"); return; }
                const float scale=std::min(space.x/frame->bgr.cols,space.y/frame->bgr.rows);
                if (scale<=0) return;
                const auto origin=ImGui::GetCursorScreenPos();
                ImGui::Image(tex.id(),ImVec2(frame->bgr.cols*scale,frame->bgr.rows*scale));
                if (selectable) {
                    image_submitted=true;
                    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { dragging=true; drag_start=ImGui::GetMousePos(); }
                    if (dragging) {
                        const auto mouse=ImGui::GetMousePos();
                        auto pixel=[&](float coordinate,float start,int extent){return std::clamp(static_cast<int>(std::floor((coordinate-start)/scale)),0,extent-1);};
                        int x0=pixel(drag_start.x,origin.x,frame->bgr.cols), y0=pixel(drag_start.y,origin.y,frame->bgr.rows);
                        int x1=pixel(mouse.x,origin.x,frame->bgr.cols), y1=pixel(mouse.y,origin.y,frame->bgr.rows);
                        roi_enabled=true; roi_values[0]=std::min(x0,x1); roi_values[1]=std::min(y0,y1);
                        roi_values[2]=std::abs(x1-x0)+1; roi_values[3]=std::abs(y1-y0)+1;
                        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) dragging=false;
                    }
                }
                auto outline=[&](cv::Rect rect,ImU32 color) {
                    if (rect.x>=0 && rect.y>=0 && rect.width>0 && rect.height>0 &&
                        rect.width<=frame->bgr.cols && rect.height<=frame->bgr.rows &&
                        rect.x<=frame->bgr.cols-rect.width && rect.y<=frame->bgr.rows-rect.height)
                        ImGui::GetWindowDrawList()->AddRect(ImVec2(origin.x+rect.x*scale,origin.y+rect.y*scale),
                            ImVec2(origin.x+(rect.x+rect.width)*scale,origin.y+(rect.y+rect.height)*scale),color,0,0,2);
                };
                if (measured) outline(measured->roi,IM_COL32(70,220,240,255));
                if (roi_enabled) {
                    const cv::Rect selected(roi_values[0],roi_values[1],roi_values[2],roi_values[3]);
                    if (!measured || selected!=measured->roi) outline(selected,IM_COL32(255,180,30,255));
                }
            };
            if (shown) {
                ImGui::Text("%s | %d x %d | frame %llu%s",shown->source.kind==workbench::SourceKind::Synthetic ? "SYNTHETIC" : "WEBCAM",shown->bgr.cols,shown->bgr.rows,
                    static_cast<unsigned long long>(shown->id),active ? "" : " / last frame");
                if (shown->source.kind==workbench::SourceKind::Synthetic) {
                    const char* faults=grid_error && focus==0 && shown->run_id==1 ? "INJECTED synthetic read error at attempt 10" : "none";
                    if (shown->source.scene==workbench::SyntheticScene::StaticNoise)
                        ImGui::TextWrapped("Static gray, simulated sigma %.1f DN / seed %llu. Injected faults: %s.",shown->source.noise_sigma,static_cast<unsigned long long>(shown->source.seed),faults);
                    else ImGui::TextWrapped("%s. Injected faults: %s.",workbench::synthetic_scene_name(shown->source.scene),faults);
                }
                if (ImGui::BeginTabBar("Preview mode")) {
                    if (ImGui::BeginTabItem("Current")) { draw_image(shown,texture,ImGui::GetContentRegionAvail(),true,analysis->metrics); ImGui::EndTabItem(); }
                    if(ImGui::BeginTabItem("Software WB")) {
                        if(analysis && analysis->white_balance && ImGui::BeginTable("Software comparison",2)) {
                            ImGui::TableNextColumn();ImGui::TextUnformatted("Raw decoded capture\nBefore software correction");draw_image(shown,texture,ImGui::GetContentRegionAvail(),false,analysis->metrics);
                            ImGui::TableNextColumn();ImGui::TextUnformatted("Software gray-world\nPost-capture WB");draw_image(shown,wb_texture,ImGui::GetContentRegionAvail(),true,analysis->white_balance_metrics);ImGui::EndTable();
                        } else ImGui::TextWrapped("Enable Software WB to derive a corrected image. Raw capture remains unchanged.");
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Before / after")) {
                        if (shown_reference) {
                            if (ImGui::BeginTable("Comparison",2)) {
                                ImGui::TableNextColumn(); ImGui::TextUnformatted("Before / frozen reference");
                                draw_image(shown_reference,reference_texture,ImGui::GetContentRegionAvail(),false,analysis->reference_metrics);
                                ImGui::TableNextColumn(); ImGui::TextUnformatted("After / current analyzed frame");
                                draw_image(shown,texture,ImGui::GetContentRegionAvail(),true,analysis->metrics); ImGui::EndTable();
                            }
                        } else ImGui::TextWrapped("Choose Keep as before to freeze a reference frame.");
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            } else ImGui::TextWrapped(displayed ? "Analyzing the first frame..." : "Choose a source and Start capture. Synthetic input needs no hardware.");
            ImGui::EndChild();
            }else {
                ImGui::TextDisabled("Read-completion timestamps are not exposure sync. Application skips are not USB losses.");
                ImGui::BeginChild("Camera grid",ImVec2(0,0),ImGuiChildFlags_None);
                const float available=ImGui::GetContentRegionAvail().x;
                const int columns=captures.size()>1 && available>=ImGui::GetFontSize()*56?2:1;
                if(grid_narrow && columns==1 && captures.size()==2)narrow_layout_seen=true;
                const int rows=std::max(1,(static_cast<int>(captures.size())+columns-1)/columns);
                const float card_height=std::max(ImGui::GetFontSize()*26,(ImGui::GetContentRegionAvail().y-ImGui::GetStyle().ItemSpacing.y*(rows-1))/rows);
                if(captures.size()==0)ImGui::TextWrapped("Select at least one identified camera, or use Synthetic for a camera-free preview.");
                else if(ImGui::BeginTable("Streams",columns,ImGuiTableFlags_SizingStretchSame)) {
                    for(std::size_t slot=0;slot<captures.size();++slot) {
                        ImGui::TableNextColumn();ImGui::PushID(static_cast<int>(slot));
                        ImGui::BeginChild("Camera card",ImVec2(0,card_height),ImGuiChildFlags_Borders);
                        const auto current=captures.session(slot).status();const auto& source=captures.source(slot);
                        ImGui::Text("Slot %zu / %s",slot+1,source.kind==workbench::SourceKind::Synthetic?"SYNTHETIC (simulation)":"WEBCAM");
#ifdef _WIN32
                        if(source.kind==workbench::SourceKind::Webcam)if(const auto* device=cameras.find(source.expected_device_identity))ImGui::TextWrapped("%s",device->name.c_str());
#endif
                        if(source.kind==workbench::SourceKind::Webcam)ImGui::Text("Camera index %d",source.camera_index);
                        ImGui::TextWrapped("%s | %.1f fps | captured %llu / RGB %llu",workbench::state_name(current.state),current.fps,
                            static_cast<unsigned long long>(current.stats.captured),static_cast<unsigned long long>(current.stats.processed));
                        ImGui::TextWrapped("Queue %zu/%zu | processing drops %llu | consumer skips %llu",current.stats.queue_depth,workbench::CaptureSession::queue_capacity,
                            static_cast<unsigned long long>(current.stats.processing_drops),static_cast<unsigned long long>(current.stats.display_drops));
                        if(current.stats.processed)ImGui::TextWrapped("CPU ms: RGB %.2f | read-to-RGB %.2f",current.stats.processing_ms,current.stats.capture_to_processed_ms);
                        else ImGui::TextDisabled("CPU timing: no processed frame");
                        if(current.stats.display_submitted)ImGui::TextWrapped("Last CPU display submission %.2f ms",current.stats.display_latency_ms);
                        else ImGui::TextDisabled("CPU display timing: no submitted frame");
                        if(!current.error.empty())ImGui::TextWrapped("Error: %s",current.error.c_str());
                        const auto measured=workspaces[slot].status().latest;
                        if(measured && measured->metrics) {
                            ImGui::TextWrapped("Analysis frame %llu: mean %.1f DN | sharpness %.1f | noise %d/32%s",static_cast<unsigned long long>(measured->request.frame->id),measured->metrics->mean,measured->metrics->laplacian_variance,
                                measured->noise.samples,measured->noise.complete?" complete":"");
                            if(!measured->error.empty())ImGui::TextWrapped("Analysis error: %s",measured->error.c_str());
                        }else ImGui::TextDisabled("Analysis: waiting for this camera");
                        ImGui::BeginDisabled(closing || preparing || !captures.error().empty() || workbench::capture_active(current.state));
                        if(ImGui::Button("Start"))captures.start(slot);
                        ImGui::EndDisabled();ImGui::SameLine();
                        ImGui::BeginDisabled(closing || !workbench::capture_active(current.state));
                        if(ImGui::Button("Stop"))captures.session(slot).request_stop();
                        ImGui::EndDisabled();ImGui::SameLine();
                        ImGui::BeginDisabled(closing);
                        if(ImGui::Button("Inspect details")) {requested_focus=slot;grid_view=false;}
                        ImGui::EndDisabled();
                        const auto frame=grid_frames[slot];
                        const auto latest=captures.session(slot).status();
                        if(grid_acquired && grid_generation==captures.generation() && frame && frame->run_id==latest.run_id) {
                            ImGui::Text("%d x %d | frame %llu%s",frame->bgr.cols,frame->bgr.rows,static_cast<unsigned long long>(frame->id),
                                workbench::capture_active(latest.state)?"":" / retained last frame");
                            if(frame->source.kind==workbench::SourceKind::Synthetic)ImGui::TextDisabled("%s",workbench::synthetic_scene_name(frame->source.scene));
                            const auto space=ImGui::GetContentRegionAvail();
                            const float scale=std::min(space.x/frame->rgb.cols,space.y/frame->rgb.rows);
                            if(scale>0) {
                                ImGui::Image(grid_textures[slot].id(),ImVec2(frame->rgb.cols*scale,frame->rgb.rows*scale));
                                if(ImGui::IsItemVisible())submitted_frames[slot]=frame;
                            }
                        }else ImGui::TextDisabled(workbench::capture_active(latest.state)?"Waiting for a new frame...":"No retained frame");
                        ImGui::EndChild();ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                if(grid_narrow) {
                    // A stacked grid may scroll: exercise both visible consumers, rather than
                    // incorrectly requiring an offscreen card to count as displayed.
                    if(grid_phase==0 && captures.session(0).status().stats.display_submitted>=8)ImGui::SetScrollY(ImGui::GetScrollMaxY());
                    else if(grid_phase==2)ImGui::SetScrollY(0);
                }
                ImGui::EndChild();
            }
            if(window_visible && configured_generation==captures.generation())
                for(std::size_t slot=0;slot<captures.size();++slot)workspaces[slot].submit();
            ImGui::End(); ImGui::Render();
            int width=0,height=0; glfwGetFramebufferSize(desktop.window,&width,&height);
            glViewport(0,0,width,height); glClearColor(.04f,.05f,.07f,1); glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (window_visible && image_submitted && width>0 && height>0) capture.record_display_submission(shown);
            if(window_visible && width>0 && height>0)for(std::size_t slot=0;slot<captures.size();++slot)
                if(submitted_frames[slot])captures.session(slot).record_display_submission(submitted_frames[slot]);
            glfwSwapBuffers(desktop.window);
            if(per_camera_smoke) {
                const auto a=captures.session(0).status(),b=captures.session(1).status();
                const auto x=workspaces[0].status().latest,y=workspaces[1].status().latest;
                if(!a.error.empty() || !b.error.empty())throw std::runtime_error("Per-camera smoke capture error.");
                if(workspace_phase==0 && x && y && a.state==workbench::CaptureState::Running && b.state==workbench::CaptureState::Running) {
                    workbench::ControlCommand command;command.request={workbench::ControlId::Exposure,-5,false};
                    if(workspaces[0].submit_control(captures.session(1),command))throw std::runtime_error("Cross-camera control was accepted.");
                    if(!per_camera_webcam && !workspaces[0].submit_control(captures.session(0),command))throw std::runtime_error("First simulated control failed.");
                    command.request.value=-4.5;
                    if(!workspaces[1].submit_control(captures.session(1),command))throw std::runtime_error("Second simulated control failed.");
                    workspace_phase=1;
                }else if(workspace_phase==1 && x && y && a.controls && b.controls &&
                    (per_camera_webcam || a.controls->values[0].reported==-5) && b.controls->values[0].reported==-4.5) {
                    workspace_settle={a.stats.captured,b.stats.captured};workspace_phase=2;
                }else if(workspace_phase==2 && x && y && a.stats.captured>workspace_settle[0]+12 && b.stats.captured>workspace_settle[1]+12) {
                    workspaces[0].settings.roi_enabled=workspaces[1].settings.roi_enabled=true;
                    workspaces[0].settings.roi={16,16,96,64};workspaces[1].settings.roi={32,24,120,80};
                    workspaces[0].settings.software_white_balance=true;workspaces[1].settings.software_white_balance=false;
                    workspace_references={x->request.frame,y->request.frame};
                    if(!workspaces[0].keep_reference(workspace_references[0]) || !workspaces[1].keep_reference(workspace_references[1]) ||
                        workspaces[0].keep_reference(workspace_references[1]))throw std::runtime_error("Reference isolation failed.");
                    workspaces[0].settings.static_scene_confirmed=!per_camera_webcam;workspaces[1].settings.static_scene_confirmed=true;
                    if((!per_camera_webcam && !workspaces[0].begin_noise()) || !workspaces[1].begin_noise())throw std::runtime_error("Per-camera noise start failed.");
                    requested_focus=1;grid_view=false;workspace_phase=3;
                }else if(workspace_phase==3 && x && y && y->noise.complete && (per_camera_webcam || x->noise.complete)) {
                    if(x->metrics->roi!=cv::Rect(16,16,96,64) || y->metrics->roi!=cv::Rect(32,24,120,80) ||
                        !x->white_balance || y->white_balance || !x->reference_metrics || !y->reference_metrics ||
                        x->request.frame->session_id!=captures.session(0).session_id() || y->request.frame->session_id!=captures.session(1).session_id())
                        throw std::runtime_error("Per-camera ROI/WB/noise ownership failed.");
                    const auto directory=per_camera_webcam?"captures/per-camera-webcam-smoke":"captures/per-camera-smoke";
                    workbench::save_analysis(*x,std::filesystem::path(directory)/"slot-1");workbench::save_analysis(*y,std::filesystem::path(directory)/"slot-2");
                    requested_focus=0;workspace_phase=4;
                }else if(workspace_phase==4 && focus==0 && x && y) {
                    if(!workspaces[0].settings.roi_enabled || !workspaces[0].settings.software_white_balance || workspaces[0].reference()!=workspace_references[0] ||
                        workspaces[1].reference()!=workspace_references[1])throw std::runtime_error("Inspect switch lost camera settings.");
                    captures.session(0).request_stop();workspace_phase=5;
                }else if(workspace_phase==5 && !workbench::capture_active(a.state)) {
                    if(!captures.start(0))throw std::runtime_error("Per-camera restart failed.");workspace_phase=6;
                }else if(workspace_phase==6 && x && y && x->request.frame->run_id==2) {
                    if(workspaces[0].settings.static_scene_confirmed || x->noise.complete || !y->noise.complete ||
                        workspaces[0].reference()!=workspace_references[0] || b.run_id!=1)throw std::runtime_error("Restart leaked or reset peer state.");
                    workspace_smoke_saved=true;captures.request_stop_all();workspace_phase=7;
                }else if(workspace_phase==7 && !captures.any_active())glfwSetWindowShouldClose(desktop.window,GLFW_TRUE);
                if(workbench::Clock::now()-launched>std::chrono::seconds(25))throw std::runtime_error("Per-camera GUI smoke timeout.");
            }
            if(grid_smoke) {
                const auto a=captures.session(0).status(),b=captures.session(1).status();
                if((!a.error.empty() && !(grid_error && grid_phase<2)) || !b.error.empty())throw std::runtime_error("Grid smoke capture error.");
                if(grid_error && grid_phase==0 && a.state==workbench::CaptureState::Error && b.stats.display_submitted>=8) {
                    if(a.error.find("INJECTED")==std::string::npos || !a.latest)throw std::runtime_error("Missing injected fault evidence.");
                    grid_presented={a.stats.display_submitted,b.stats.display_submitted};grid_peer_count=b.stats.captured;grid_phase=1;
                }else if(!grid_error && grid_phase==0 && a.stats.display_submitted>=8 && b.stats.display_submitted>=8) {
                    grid_presented={a.stats.display_submitted,b.stats.display_submitted};grid_peer_count=b.stats.captured;
                    captures.session(0).request_stop();grid_phase=1;
                }else if(grid_phase==1 && !workbench::capture_active(a.state) && b.stats.captured>=grid_peer_count+5) {
                    if(!captures.start(0))throw std::runtime_error("Grid smoke restart failed.");grid_phase=2;
                }else if(grid_phase==2 && a.run_id==2 && a.stats.display_submitted>=8 && b.run_id==1) {
                    requested_focus=1;grid_view=false;grid_phase=3;
                }else if(grid_phase==3 && focus==1 && analysis && analysis->request.context_id==detail_context &&
                    analysis->request.frame->source.scene==workbench::SyntheticScene::FocusChart) {
                    workbench::save_analysis(*analysis,"captures/grid-smoke-detail");grid_smoke_saved=true;
                    captures.request_stop_all();grid_phase=4;
                }else if(grid_phase==4 && !captures.any_active())glfwSetWindowShouldClose(desktop.window,GLFW_TRUE);
                if(workbench::Clock::now()-launched>std::chrono::seconds(20)) {
                    std::cerr<<"Grid smoke phase "<<grid_phase<<" submissions "<<a.stats.display_submitted<<"/"<<b.stats.display_submitted<<'\n';
                    throw std::runtime_error("Grid smoke timeout.");
                }
            }
            if(controls_smoke && analysis && status.controls && status.state==workbench::CaptureState::Running) {
                const auto& cs=*status.controls;
                if(control_smoke_phase==0) {
                    smoke_target=analysis->metrics->mean;
                    if(capture.submit_control({workbench::ControlCommandKind::Set,{workbench::ControlId::Exposure,-6,false}}))control_smoke_phase=1;
                } else if(control_smoke_phase==1 && cs.values[0].reported==-6) {
                    if(capture.submit_control({workbench::ControlCommandKind::StartAutoExposure,{},smoke_target,true}))control_smoke_phase=2;
                } else if(control_smoke_phase==2 && cs.experiment.kind==workbench::ExperimentKind::AutoExposure && !cs.experiment.active) {
                    if(!cs.experiment.converged)throw std::runtime_error("Controls smoke: simulated AE did not converge.");
                    if(analysis->request.session_controls && analysis->request.session_controls->experiment.kind==workbench::ExperimentKind::AutoExposure && !analysis->request.session_controls->experiment.active && analysis->request.session_controls->experiment.converged) {
                        workbench::save_analysis(*analysis,"captures/controls-smoke-ae");
                        if(capture.submit_control({workbench::ControlCommandKind::StartFocusSweep,{},128,true}))control_smoke_phase=3;
                    }
                } else if(control_smoke_phase==3 && cs.experiment.kind==workbench::ExperimentKind::FocusSweep && !cs.experiment.active &&
                    analysis->request.session_controls && analysis->request.session_controls->experiment.kind==workbench::ExperimentKind::FocusSweep &&
                    !analysis->request.session_controls->experiment.active && analysis->request.session_controls->experiment.restore_readback_matches==true &&
                    analysis->request.frame->controls && analysis->request.frame->controls->revision==cs.revision && analysis->white_balance) {
                    if(cs.experiment.focus_samples.size()!=9 || cs.experiment.best_focus!=5 || cs.experiment.restore_accepted!=true || cs.experiment.restore_readback_matches!=true)
                        throw std::runtime_error("Controls smoke: focus sweep/restore result invalid.");
                    workbench::save_analysis(*analysis,"captures/controls-smoke-focus");control_smoke_saved=true;
                    glfwSetWindowShouldClose(desktop.window,GLFW_TRUE);
                }
            }
            if(controls_smoke && workbench::Clock::now()-launched>std::chrono::seconds(25))throw std::runtime_error("Controls GUI smoke timeout.");
            if (smoke) {
                if (shown) ++rendered_frames;
                if (shown && (!previous_smoke || shown->id!=previous_smoke->id)) {
                    if (previous_smoke && shown->captured_at<=previous_smoke->captured_at) throw std::runtime_error("GUI smoke timestamp failure.");
                    previous_smoke=shown; ++distinct_frames;
                }
                if (analysis && analysis->metrics && !reference) workspace.keep_reference(analysis->request.frame);
                if (analysis && analysis->noise.complete && analysis->reference_metrics && !smoke_saved) {
                    if (analysis->metrics->roi!=cv::Rect(32,32,128,128) || std::abs(analysis->noise.rms_dn-8)>1)
                        throw std::runtime_error("GUI smoke ROI/noise metric failure.");
                    workbench::save_analysis(*analysis,"captures/analyzer-smoke"); smoke_saved=true;
                }
                if (smoke_saved && distinct_frames>=32) glfwSetWindowShouldClose(desktop.window,GLFW_TRUE);
                if (workbench::Clock::now()-launched>std::chrono::seconds(15)) throw std::runtime_error("Analyzer GUI smoke timeout.");
            }
        }
        captures.stop_all();
        if(per_camera_smoke) {
            if(!workspace_smoke_saved || workspace_phase!=7)throw std::runtime_error("Per-camera smoke incomplete.");
            std::cout<<"Per-camera GUI smoke passed: "<<(per_camera_webcam?"one real webcam + synthetic peer; real controls/noise skipped":"two synthetic cameras; 32/32 noise each")
                <<", independent ROI/reference/WB, owned controls, Inspect persistence, isolated restart, exports and clean shutdown. Two real cameras unverified.\n";
        }
        if(grid_smoke) {
            if(!grid_smoke_saved || grid_phase!=4 || (grid_narrow && !narrow_layout_seen))throw std::runtime_error("Grid smoke incomplete.");
            std::cout<<"Grid GUI smoke passed: "<<(grid_webcam?"one real webcam + synthetic peer":"two synthetic sources")
                <<", initial per-slot display submissions "<<grid_presented[0]<<"/"<<grid_presented[1]
                <<(grid_error?", injected synthetic read error/recovery":", independent stop/restart")
                <<(grid_narrow?", verified single-column layout":"")
                <<", inspect context, export and clean shutdown. Two real cameras unverified.\n";
        }
        if(controls_smoke && !control_smoke_saved)throw std::runtime_error("Controls smoke missing export.");
        if(controls_smoke)std::cout<<"Controls GUI smoke passed: simulated AE convergence, nine-position focus sweep/readback restore, software WB, JSON/PNG, clean shutdown.\n";
        if (smoke && (!smoke_saved || !captures.session(0).status().stats.display_submitted)) throw std::runtime_error("GUI smoke missing export or display submission.");
        if (smoke) std::cout<<"Analyzer GUI smoke passed: "<<rendered_frames<<" renders, "<<distinct_frames<<" distinct frames, ROI/reference/32-frame noise/PNG/JSON, clean shutdown.\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<"Workbench error: "<<e.what()<<'\n'; return 1; }
}
