// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace dxfeed::ui {

/**
 * A GLFW window with an OpenGL context and a Dear ImGui context, created and destroyed together.
 *
 * Every step of the setup is owned by a member, so the teardown runs in the reverse order on every path: when the
 * constructor throws half way, when the render loop throws and on a normal exit. The object must be created and
 * destroyed on the thread that runs the render loop. At most one UiWindow lives at a time.
 *
 * A typical loop:
 * @code
 * dxfeed::ui::UiWindow window{"Title", 1100, 620};
 *
 * while (!window.shouldClose()) {
 *     window.beginFrame();
 *     window.beginFullWindow("Title");
 *     // ImGui calls
 *     ImGui::End();
 *     window.endFrame();
 * }
 * @endcode
 */
class UiWindow final {
    static void errorCallback(int error, const char *description) {
        std::cerr << "GLFW error " << error << ": " << description << '\n';
    }

    // GLFW selects the backend of XDG_SESSION_TYPE and otherwise the first one that connects, which is Wayland. Without
    // XDG_SESSION_TYPE (for example, under WSLg) X11 is preferred when it is available: a Wayland compositor that does
    // not decorate the windows itself leaves them without a title bar and buttons unless libdecor is installed.
    struct GlfwLibrary final {
        GlfwLibrary() {
            glfwSetErrorCallback(errorCallback);

            const bool preferX11 = std::getenv("XDG_SESSION_TYPE") == nullptr && std::getenv("DISPLAY") != nullptr &&
                                   glfwPlatformSupported(GLFW_PLATFORM_X11) == GLFW_TRUE;

            if (preferX11) {
                glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
            }

            if (glfwInit() == GLFW_FALSE) {
                if (!preferX11) {
                    throw std::runtime_error{"Unable to initialize GLFW"};
                }

                glfwInitHint(GLFW_PLATFORM, GLFW_ANY_PLATFORM);

                if (glfwInit() == GLFW_FALSE) {
                    throw std::runtime_error{"Unable to initialize GLFW"};
                }
            }

            switch (glfwGetPlatform()) {
            case GLFW_PLATFORM_WAYLAND:
                std::cerr << "GLFW platform: Wayland\n";
                break;
            case GLFW_PLATFORM_X11:
                std::cerr << "GLFW platform: X11\n";
                break;
            default:
                break;
            }
        }

        ~GlfwLibrary() {
            glfwTerminate();
        }

        GlfwLibrary(const GlfwLibrary &) = delete;
        GlfwLibrary &operator=(const GlfwLibrary &) = delete;
    };

    struct WindowHandle final {
        GLFWwindow *window{};

        WindowHandle(int width, int height, const char *title) {
#if defined(__APPLE__)
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
            glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#else
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif

            window = glfwCreateWindow(width, height, title, nullptr, nullptr);

            if (!window) {
                throw std::runtime_error{"Unable to create a GLFW window"};
            }

            glfwMakeContextCurrent(window);
            glfwSwapInterval(1);
        }

        ~WindowHandle() {
            glfwDestroyWindow(window);
        }

        WindowHandle(const WindowHandle &) = delete;
        WindowHandle &operator=(const WindowHandle &) = delete;
    };

    struct ImGuiContextHandle final {
        ImGuiContextHandle() {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGui::StyleColorsLight();
        }

        ~ImGuiContextHandle() {
            ImGui::DestroyContext();
        }

        ImGuiContextHandle(const ImGuiContextHandle &) = delete;
        ImGuiContextHandle &operator=(const ImGuiContextHandle &) = delete;
    };

    struct Backends final {
        explicit Backends(GLFWwindow *window) {
#if defined(__APPLE__)
            constexpr auto glslVersion = "#version 150";
#else
            constexpr auto glslVersion = "#version 130";
#endif

            ImGui_ImplGlfw_InitForOpenGL(window, true);

            if (!ImGui_ImplOpenGL3_Init(glslVersion)) {
                ImGui_ImplGlfw_Shutdown();

                throw std::runtime_error{"Unable to initialize the OpenGL backend of Dear ImGui"};
            }
        }

        ~Backends() {
            ImGui_ImplOpenGL3_Shutdown();
            ImGui_ImplGlfw_Shutdown();
        }

        Backends(const Backends &) = delete;
        Backends &operator=(const Backends &) = delete;
    };

    GlfwLibrary glfw_{};
    WindowHandle window_;
    ImGuiContextHandle context_{};
    Backends backends_;

    public:
    /**
     * Opens the window and sets up ImGui for it: the default font at 15 px and the scale of the display.
     *
     * @param title Title of the window.
     * @param width Initial width in screen coordinates.
     * @param height Initial height in screen coordinates.
     * @throws std::runtime_error when GLFW or the window cannot be created; nothing stays allocated then.
     */
    UiWindow(const char *title, int width, int height) : window_(width, height, title), backends_(window_.window) {
        ImFontConfig fontConfig{};
        fontConfig.SizePixels = 15.0F;
        ImGui::GetIO().FontDefault = ImGui::GetIO().Fonts->AddFontDefaultVector(&fontConfig);

        const auto contentScale = std::max(1.0F, ImGui_ImplGlfw_GetContentScaleForWindow(window_.window));

        ImGui::GetStyle().ScaleAllSizes(contentScale);
        ImGui::GetStyle().FontScaleDpi = contentScale;
    }

    UiWindow(const UiWindow &) = delete;
    UiWindow &operator=(const UiWindow &) = delete;

    /// Whether the user asked to close the window.
    [[nodiscard]] bool shouldClose() const {
        return glfwWindowShouldClose(window_.window) != 0;
    }

    /// Handles the window events and starts a new ImGui frame.
    void beginFrame() {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
    }

    /// Starts an ImGui window without decorations that fills the work area; the caller ends it with ImGui::End().
    static bool beginFullWindow(const char *title) {
        const auto viewport = ImGui::GetMainViewport();

        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);

        constexpr auto windowFlags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

        return ImGui::Begin(title, nullptr, windowFlags);
    }

    /// Renders the frame and swaps the buffers.
    void endFrame() {
        ImGui::Render();

        int displayWidth{};
        int displayHeight{};

        glfwGetFramebufferSize(window_.window, &displayWidth, &displayHeight);
        glViewport(0, 0, displayWidth, displayHeight);
        glClearColor(0.94F, 0.94F, 0.94F, 1.0F);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window_.window);
    }
};

} // namespace dxfeed::ui
