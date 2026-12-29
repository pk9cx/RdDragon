#include "rddragon.hpp"
#include "panel.hpp"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <atomic>
#include <ctime>
#include <dlfcn.h>
#include <mutex>
#include <cmath>
#include <algorithm>
#include <cstring>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
namespace rddragon {
Panel panel;
namespace {
using Win = void *;
using Mouse = bool (*)(void *, double, double, int, int);
using Motion = bool (*)(void *, double, double, bool);
using Wheel = bool (*)(void *, double, double, double, double);
using Key = bool (*)(void *, int, int);
Win (*primary)();
void (*addMouse)(Win, void *, Mouse);
void (*addMotion)(Win, void *, Motion);
void (*addWheel)(Win, void *, Wheel);
void (*addKey)(Win, void *, Key);
struct Event {
    double x, y, value;
    int kind;
};
std::mutex input;
std::atomic<bool> capture{false}, ready{false};
std::vector<Event> events;
ImGuiContext *context = nullptr;
double last = 0;
struct WindowSettings {
    float scale = 1.f;
    bool fullscreen = false;
    bool menubar = true;
};
WindowSettings settings;
struct SurfaceSize {
    decltype(&eglGetCurrentDisplay) currentDisplay{};
    decltype(&eglGetCurrentSurface) currentSurface{};
    decltype(&eglQuerySurface) query{};
    EGLint w = 0, h = 0, full = 0;
    void resolve() {
        // The launcher virtualizes eglQuerySurface for Minecraft. When available,
        // driver entry points report the real ImGui render target dimensions.
        currentDisplay =
            reinterpret_cast<decltype(currentDisplay)>(eglGetProcAddress("eglGetCurrentDisplay"));
        currentSurface =
            reinterpret_cast<decltype(currentSurface)>(eglGetProcAddress("eglGetCurrentSurface"));
        query = reinterpret_cast<decltype(query)>(eglGetProcAddress("eglQuerySurface"));
        if (query == &eglQuerySurface)
            query = nullptr;
    }
    int drawableHeight(int width, int height) const {
        if (!currentDisplay || !currentSurface || !query)
            return 0;
        auto d = currentDisplay();
        auto s = currentSurface(EGL_DRAW);
        EGLint actualWidth = 0, actualHeight = 0;
        if (!d || !s || !query(d, s, EGL_WIDTH, &actualWidth) || !query(d, s, EGL_HEIGHT, &actualHeight) ||
            actualWidth != width || actualHeight < height || actualHeight - height > 128)
            return 0;
        return actualHeight;
    }
} geometry;
bool push(Event e) {
    if (!capture.load(std::memory_order_relaxed))
        return false;
    std::lock_guard lock(input);
    if (!capture)
        return false;
    if (e.kind == 0 && !events.empty() && events.back().kind == 0)
        events.back() = e;
    else if (events.size() < 1024)
        events.push_back(e);
    return true;
}
void created(void *) {
    Win w = primary();
    if (!w)
        return;
    addMouse(w, nullptr, [](void *, double x, double y, int b, int action) {
        return push({x, y, double(action == 0), b == 1 ? 1 : 4});
    });
    addMotion(w, nullptr,
              [](void *, double x, double y, bool relative) { return !relative && push({x, y, 0, 0}); });
    addWheel(w, nullptr, [](void *, double x, double y, double, double dy) { return push({x, y, dy, 2}); });
    if (addKey)
        addKey(w, nullptr, [](void *, int key, int action) {
            return key == 27 && push({0, 0, double(action == 0), 3});
        });
    ready = true;
}
WindowSettings readSettings() {
    File f(fopen((string(root) + "/mcpelauncher-client-settings.txt").c_str(), "r"), fclose);
    WindowSettings result;
    char line[160], value[16];
    float scale;
    while (f && fgets(line, sizeof line, f.get())) {
        if (sscanf(line, "scale=%f", &scale) == 1 && scale >= .75f && scale <= 3.f)
            result.scale = scale;
        if (sscanf(line, "fullscreen=%15s", value) == 1)
            result.fullscreen = !strcmp(value, "true") || !strcmp(value, "1");
        if (sscanf(line, "enable_menubar=%15s", value) == 1)
            result.menubar = strcmp(value, "false") && strcmp(value, "0");
    }
    return result;
}
int windowHeight(int width, int height) {
    auto &g = geometry;
    if (g.w == width && g.h == height && g.full > 0)
        return g.full;
    int actual = g.drawableHeight(width, height);
    const bool measured = actual > 0;
    if (!actual) {
        // Without native EGL, account for launcher 1.8.9 hiding the bar in fullscreen.
        // Read settings only when opening the panel or when geometry changes.
        settings = readSettings();
        int bar = int(std::ceil(15 * settings.scale)) + 6;
        actual = height + (!settings.fullscreen && settings.menubar ? bar : 0);
    }
    INFO("Panel size %dx%d | game %dx%d | %s", width, actual, width, height, measured ? "EGL" : "settings");
    g.w = width;
    g.h = height;
    g.full = actual;
    return actual;
}
bool initialize() {
    if (!ready || !bindGL())
        return false;
    auto get = reinterpret_cast<decltype(&glGetString)>(eglGetProcAddress("glGetString"));
    const char *version = get ? reinterpret_cast<const char *>(get(GL_VERSION)) : nullptr;
    if (!version || !strstr(version, "OpenGL ES 3."))
        return false;
    context = ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    io.FontDefault = io.Fonts->AddFontDefault();
    settings = readSettings();
    geometry.resolve();
    setupView(settings.scale);
    if (!ImGui_ImplOpenGL3_Init("#version 300 es") || !ImGui_ImplOpenGL3_CreateDeviceObjects()) {
        ImGui::DestroyContext(context);
        context = nullptr;
        return false;
    }
    INFO("Native RdDragon panel ready | %s", version);
    return true;
}
} // namespace
bool connectPanel(void *win) {
    void (*onCreated)(void *, void (*)(void *));
#define GET(var, name) var = reinterpret_cast<decltype(var)>(dlsym(win, "game_window_" name))
    GET(primary, "get_primary_window");
    GET(addMouse, "add_mouse_button_callback");
    GET(addMotion, "add_mouse_position_callback");
    GET(addWheel, "add_mouse_scroll_callback");
    GET(addKey, "add_keyboard_callback");
    GET(onCreated, "add_window_creation_callback");
#undef GET
    if (!primary || !addMouse || !addMotion || !addWheel || !onCreated)
        return false;
    onCreated(nullptr, created);
    return true;
}
void closePanel() {
    panel.open = false;
    geometry.full = 0;
    std::lock_guard lock(input);
    capture = false;
    events.clear();
    if (context) {
        ImGui::GetIO().ClearEventsQueue();
        ImGui::GetIO().ClearInputMouse();
    }
}
bool renderPanel(void *display, void *surface) {
    if (!panel.open)
        return true;
    if (!surface || (!context && !initialize()))
        return false;
    EGLint width = 0, height = 0;
    if (!eglQuerySurface(display, surface, EGL_WIDTH, &width) ||
        !eglQuerySurface(display, surface, EGL_HEIGHT, &height))
        return false;
    if (width <= 0 || height <= 0)
        return true;
    auto &io = ImGui::GetIO();
    // Clicks, pointer motion and scrolling already use full window coordinates.
    io.DisplaySize = {float(width), float(windowHeight(width, height))};
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    double now = t.tv_sec + t.tv_nsec * 1e-9;
    io.DeltaTime = float(std::clamp(now - last, 0.001, 0.1));
    last = now;
    {
        std::lock_guard lock(input);
        capture = true;
        for (auto e : events) {
            if (e.kind == 3) {
                if (e.value)
                    panel.open = false;
                continue;
            }
            io.AddMousePosEvent(float(e.x), float(e.y));
            if (e.kind == 1)
                io.AddMouseButtonEvent(0, e.value != 0);
            if (e.kind == 2)
                io.AddMouseWheelEvent(0, float(e.value));
        }
        events.clear();
    }
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    drawView(panel, io.DisplaySize.y - height);
    ImGui::Render();
    renderDrawData();
    return true;
}
} // namespace rddragon
