#include "workbench/capture.hpp"
#include "workbench/snapshot.hpp"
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
        // Application workers own concurrency; avoid a nested OpenCV runtime pool.
        cv::setNumThreads(1);
        // Optional bounded GUI smoke run, still uses a real window/context and synthetic source.
        const bool smoke = argc == 2 && std::string(argv[1]) == "--smoke-test";
        Desktop desktop;
        desktop.initialize();
        Texture texture; // Destroyed before desktop/context.
        workbench::CaptureSession capture;
        int selection = 0, camera_index = 0;
        char output[1024] = "captures";
        std::future<std::filesystem::path> saving;
        std::string save_message;
        std::shared_ptr<const workbench::Frame> displayed;
        bool closing = false;
        bool smoke_saved = false;
        int rendered_frames = 0;
        int distinct_frames = 0;
        std::shared_ptr<const workbench::Frame> previous_smoke;
        const auto launched = workbench::Clock::now();
        if (smoke) capture.start({});
        while (true) {
            glfwPollEvents();
            auto status = capture.status();
            const bool active = status.state == workbench::CaptureState::Starting ||
                status.state == workbench::CaptureState::Running || status.state == workbench::CaptureState::Stopping;
            if (glfwWindowShouldClose(desktop.window) && !closing) {
                closing = true;
                capture.request_stop();
            }
            if (saving.valid() && saving.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try { save_message = "Saved: " + saving.get().u8string(); }
                catch (const std::exception& e) { save_message = std::string("Save failed: ") + e.what(); }
            }
            if (closing && !active && !saving.valid()) break;
            if (!glfwGetWindowAttrib(desktop.window, GLFW_ICONIFIED) && !closing) {
                auto newest = capture.acquire_display_frame();
                if (newest != displayed) {
                    displayed = std::move(newest);
                if (displayed) texture.upload(displayed->rgb);
                }
            }
            status = capture.status();
            bool image_submitted = false;
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            const auto* viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->WorkPos);
            ImGui::SetNextWindowSize(viewport->WorkSize);
            ImGui::Begin("Workbench", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            ImGui::TextColored(ImVec4(.3f,.8f,.9f,1), "CAMERA LAB / MILESTONE 02");
            ImGui::Text("Camera Diagnostics and Image Tuning Workbench");
            ImGui::TextDisabled("Reliable pipeline  |  Capture, process, and inspect timing");
            ImGui::Separator();
            ImGui::BeginDisabled(active || closing);
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 26);
            const char* sources[] = {"Synthetic (deterministic)", "Webcam (Windows: DirectShow)"};
            ImGui::Combo("Source", &selection, sources, 2);
            if (selection == 1) { ImGui::SetNextItemWidth(100); ImGui::InputInt("Camera index", &camera_index); }
            if (ImGui::Button("Start capture")) {
                capture.start({selection == 0 ? workbench::SourceKind::Synthetic : workbench::SourceKind::Webcam, camera_index});
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!active || closing);
            if (ImGui::Button("Stop")) capture.request_stop();
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Text("State: %s  |  Measured: %.1f fps", workbench::state_name(status.state), status.fps);
            if (!status.error.empty()) {
                ImGui::TextWrapped("Pipeline error: %s", status.error.c_str());
                ImGui::TextWrapped("Recovery: check/reconnect the source, then press Start capture. Device indices may change.");
            }
            const auto& stats = status.stats;
            ImGui::Text("Queue: %zu/%zu (peak %zu) | Captured: %llu | Processed: %llu",
                stats.queue_depth, workbench::CaptureSession::queue_capacity, stats.queue_high_water,
                static_cast<unsigned long long>(stats.captured), static_cast<unsigned long long>(stats.processed));
            ImGui::Text("Application drops: processing %llu | display %llu | stop/error discards %llu",
                static_cast<unsigned long long>(stats.processing_drops), static_cast<unsigned long long>(stats.display_drops),
                static_cast<unsigned long long>(stats.shutdown_discards));
            ImGui::Text("Latest timing (ms): queue %.2f | processing %.2f | read-to-processed %.2f",
                stats.queue_wait_ms, stats.processing_ms, stats.capture_to_processed_ms);
            if (stats.display_submitted)
                ImGui::Text("Read-to-display submission: %.2f ms | Unique submissions: %llu", stats.display_latency_ms,
                    static_cast<unsigned long long>(stats.display_submitted));
            else ImGui::TextDisabled("Read-to-display submission: waiting for first image");
            ImGui::TextDisabled("Application timing only. Camera/transport losses and sensor exposure timing: unknown.");
            if (closing) ImGui::TextWrapped("Closing: waiting for capture driver and pending image save...");
            ImGui::TextUnformatted("Output directory");
            ImGui::SetNextItemWidth(-1);
            ImGui::InputText("##output", output, sizeof(output));
            ImGui::BeginDisabled(!displayed || saving.valid() || closing);
            if (ImGui::Button("Save still PNG")) {
                auto frame = displayed;
                auto directory = std::filesystem::u8path(output);
                saving = std::async(std::launch::async, [frame, directory] { return workbench::save_snapshot(*frame, directory); });
                save_message = "Saving original-resolution PNG and source metadata...";
            }
            ImGui::EndDisabled();
            if (!save_message.empty()) ImGui::TextWrapped("%s", save_message.c_str());
            ImGui::Separator();
            if (displayed) {
                const bool synthetic = displayed->source.kind == workbench::SourceKind::Synthetic;
                ImGui::Text("%s | %d x %d | Run %llu / Frame %llu | Injected faults: none%s",
                    synthetic ? "SYNTHETIC INPUT" : "WEBCAM INPUT", displayed->bgr.cols, displayed->bgr.rows,
                    static_cast<unsigned long long>(displayed->run_id), static_cast<unsigned long long>(displayed->id), active ? "" : " | Last captured frame");
                const auto space = ImGui::GetContentRegionAvail();
                const float scale = std::min(space.x / displayed->bgr.cols, space.y / displayed->bgr.rows);
                if (scale > 0) {
                    ImGui::Image(texture.id(), ImVec2(displayed->bgr.cols * scale, displayed->bgr.rows * scale));
                    image_submitted = true;
                }
            } else {
                ImGui::TextDisabled("Choose a source and start capture. No camera is needed for synthetic input.");
                ImGui::TextWrapped("Synthetic color bars and a moving target repeat deterministically from frame zero.");
            }
            ImGui::End();
            ImGui::Render();
            int width = 0, height = 0;
            glfwGetFramebufferSize(desktop.window, &width, &height);
            glViewport(0, 0, width, height);
            glClearColor(.04f,.05f,.07f,1); glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (image_submitted && width > 0 && height > 0) capture.record_display_submission(displayed);
            glfwSwapBuffers(desktop.window);
            if (smoke) {
                if (displayed) ++rendered_frames;
                if (displayed && (!previous_smoke || displayed->id != previous_smoke->id)) {
                    if (previous_smoke && displayed->captured_at <= previous_smoke->captured_at)
                        throw std::runtime_error("GUI smoke: timestamps did not advance.");
                    ++distinct_frames;
                    previous_smoke = displayed;
                }
                if (displayed && !smoke_saved) {
                    workbench::save_snapshot(*displayed, "captures/gui-smoke");
                    smoke_saved = true;
                }
                if (rendered_frames >= 30 && distinct_frames >= 5) glfwSetWindowShouldClose(desktop.window, GLFW_TRUE);
                if (workbench::Clock::now() - launched > std::chrono::seconds(10))
                    throw std::runtime_error("GUI smoke timeout: no synthetic preview.");
            }
        }
        capture.stop();
        if (smoke && (!capture.status().stats.display_submitted || capture.status().stats.queue_high_water > workbench::CaptureSession::queue_capacity))
            throw std::runtime_error("GUI smoke: missing display diagnostics or queue bound violated.");
        if (smoke) std::cout << "GUI smoke passed: " << rendered_frames << " rendered frames, " << distinct_frames << " distinct frames, PNG saved, clean shutdown.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Workbench error: " << e.what() << '\n';
        return 1;
    }
}
