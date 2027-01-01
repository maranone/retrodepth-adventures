// SPDX-License-Identifier: GPL-3.0-or-later
// The game in VR (OpenXR, OpenGL). You sit at each room's home eye point.
//   rds_vr <gameDir> [--slot N] [--room N] [--selftest <file prefix>]
//   RDS_XR_RUNTIME=<manifest.json> picks a runtime (the simulated headset); otherwise the active one is used.
#ifdef __ANDROID__
#include "quest/quest.h"
#include <SDL.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <android_native_app_glue.h>
#include <dlfcn.h>
#include <jni.h>
#include <glad/glad.h>
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#else
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <unknwn.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include "gamepad.h"
#include <glad/glad.h>
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#endif
#include <chrono>
#define XR_NO_PROTOTYPES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>
#include "bridge/host.h"
#include "bridge/keyboard.h"
#include "bridge/capture_ags.h"
#include "bridge/name.h"
#include "render/renderer.h"
#include "bridge/shelf.h"
#include "scene/room_scene.h"
#include "scene/adjust.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
using namespace rds;

struct V3 { float x = 0, y = 0, z = 0; };
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V3 unit(V3 a) { return a * (1 / std::max(1e-6f, std::sqrt(dot(a, a)))); }
static V3 rot(const XrQuaternionf &q, V3 v) { const V3 u{q.x, q.y, q.z}; const V3 t = cross(u, v) * 2; return v + t * q.w + cross(u, t); }
static V3 turn(float yaw, V3 v) { const float c = std::cos(yaw), s = std::sin(yaw); return {c * v.x + s * v.z, v.y, -s * v.x + c * v.z}; }
static V3 pos(const XrPosef &p) { return {p.position.x, p.position.y, p.position.z}; }
#include "hands.h"
#include "mouse.h"

// ---- builds scenes away from the render loop, so that a busy game frame never makes the headset stutter
struct Built { RoomScene scene; std::shared_ptr<const RoomSnapshot> snap; std::shared_ptr<const std::vector<Mesh>> board[3]; };   // board: solid pictures over the room (Sam & Max): the game's, the buttons, the pointer
static bool samePieces(const std::vector<UiPiece> &a, const std::vector<UiPiece> &b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const UiPiece &p, const UiPiece &q) { return p.same(q); });
}
static std::vector<UiPiece> pointerPiece(const UiPiece &c, int w, int h) { std::vector<UiPiece> l; if (c.w) { l.push_back(c); l[0].x = w / 2 - c.x; l[0].y = h / 2 - c.y; } return l; }   // its hot spot at 0,0
class Builder {
    ScummHost &host; std::thread th; std::atomic<bool> stop{false}, bend{true}, played{false}; std::shared_ptr<const RoomSnapshot> tape; std::mutex m; std::shared_ptr<const Built> out;
    void run() {
        RoomScene scene; std::shared_ptr<const RoomSnapshot> cur; std::vector<UiPiece> had[3]; std::shared_ptr<const std::vector<Mesh>> board[3];
        while (!stop) {
            auto n = host.room(); if (played) { std::lock_guard<std::mutex> l(m); n = tape; }
            const bool look = smoothEdges != smoothLook || flatCards != flatThings || movieCards != movieLook; smoothEdges = smoothLook.load(); flatCards = flatThings.load(); movieCards = movieLook.load();
            if (n == cur && !look && (!n || scene.moved == depthRevision())) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
            std::shared_ptr<Built> b;
            if (n) { scene.surround = bend && !movieCards; updateScene(scene, *n, cur.get(), "rooms/" + n->game); if (!scene.deep) scene.window = movieCards ? .85f : 0; b = std::make_shared<Built>(Built{scene, n, {}});
                auto put = [&](int i, std::vector<UiPiece> l, bool centred) { if (!board[i] || !samePieces(l, had[i])) { board[i] = std::make_shared<std::vector<Mesh>>(pieces(l, centred, n->viewW, n->viewH)); had[i] = std::move(l); } b->board[i] = board[i]; };
                if (n->pointer) { put(0, n->page || n->windows ? n->ui : std::vector<UiPiece>{}, false); put(1, n->bar, true); put(2, pointerPiece(n->cursor, n->viewW, n->viewH), false); }
            }
            cur = std::move(n); std::lock_guard<std::mutex> l(m); out = std::move(b);
        }
    }
public:
    explicit Builder(ScummHost &h) : host(h) { th = std::thread([this] { run(); }); }
    ~Builder() { stop = true; th.join(); }
    void surround(bool on) { bend = on; }
    void play(std::shared_ptr<const RoomSnapshot> n) { std::lock_guard<std::mutex> l(m); tape = std::move(n); played = tape != nullptr; }      // tools: a recording instead of the running game
    bool surround() const { return bend; }
    std::shared_ptr<const Built> latest() { std::lock_guard<std::mutex> l(m); return out; }
};

// ---- OpenXR without the loader library: talk to the runtime directly
#define XR_FUNCS(X) X(CreateInstance) X(DestroyInstance) X(GetSystem) X(CreateSession) X(DestroySession) X(BeginSession) X(EndSession) X(RequestExitSession) X(PollEvent) \
    X(CreateReferenceSpace) X(StringToPath) X(CreateActionSet) X(CreateAction) X(SuggestInteractionProfileBindings) X(AttachSessionActionSets) X(SyncActions) \
    X(GetActionStateBoolean) X(GetActionStateFloat) X(GetActionStateVector2f) X(CreateActionSpace) X(LocateSpace) X(ApplyHapticFeedback) X(LocateViews) \
    X(EnumerateViewConfigurationViews) X(EnumerateSwapchainFormats) X(CreateSwapchain) X(EnumerateSwapchainImages) X(AcquireSwapchainImage) X(WaitSwapchainImage) X(ReleaseSwapchainImage) \
    X(WaitFrame) X(BeginFrame) X(EndFrame) XR_GL_REQUIREMENTS(X)
#ifdef __ANDROID__
#define XR_GL_REQUIREMENTS(X) X(GetOpenGLESGraphicsRequirementsKHR)
using GlImage = XrSwapchainImageOpenGLESKHR; constexpr auto kGlImage = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
#else
#define XR_GL_REQUIREMENTS(X) X(GetOpenGLGraphicsRequirementsKHR)
using GlImage = XrSwapchainImageOpenGLKHR; constexpr auto kGlImage = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
#endif
struct Xr {
#define X(n) PFN_xr##n n = nullptr;
    XR_FUNCS(X)
#undef X
    XrInstance inst{}; XrSystemId sys{}; XrSession ses{}; XrSpace space{}; bool running = false, exit = false;
    bool recentred = false, asleep = false, putOn = false;      // the headset: its own recentre button; taken off; on again
    XrActionSet set{}; XrAction aim{}, trigger{}, grip{}, a{}, b{}, menu{}, fwd{}, back{}, stick{}, stickClick{}, haptic{}; XrPath hand[2]{}; XrSpace aimSpace[2]{};
    struct Eye { XrSwapchain sc{}; int w = 0, h = 0; std::vector<unsigned> fbo; unsigned depth = 0, fine = 0; } eye[2];      // fine: four samples for every dot, made into one at the end
    int samples = 0;

    // What only some headsets can do: see bare hands, show the real room behind the picture (by transparent dots, or by Meta's own layer).
    bool hasHands = false, hasAim = false, hasMeta = false, hasAlpha = false; XrHandTrackerEXT tracker[2]{}; XrPassthroughFB meta{}; XrPassthroughLayerFB metaLayer{}; bool metaOn = false;
    PFN_xrGetActionStatePose GetActionStatePose = nullptr; PFN_xrCreateHandTrackerEXT CreateHandTracker = nullptr; PFN_xrLocateHandJointsEXT LocateHandJoints = nullptr;
    PFN_xrCreatePassthroughFB CreatePassthrough = nullptr; PFN_xrPassthroughStartFB PassthroughStart = nullptr; PFN_xrPassthroughPauseFB PassthroughPause = nullptr;
    PFN_xrCreatePassthroughLayerFB CreatePassthroughLayer = nullptr; PFN_xrPassthroughLayerResumeFB LayerResume = nullptr; PFN_xrPassthroughLayerPauseFB LayerPause = nullptr;
    void offers(PFN_xrGetInstanceProcAddr get, std::vector<const char *> &ext) {      // before the instance: which extensions there are; those we can use are added
        PFN_xrEnumerateInstanceExtensionProperties en = nullptr; std::uint32_t n = 0; if (XR_FAILED(get(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction *)&en)) || !en || XR_FAILED(en(nullptr, 0, &n, nullptr))) return;
        std::vector<XrExtensionProperties> p(n, {XR_TYPE_EXTENSION_PROPERTIES}); if (XR_FAILED(en(nullptr, n, &n, p.data()))) return;
        auto take = [&](const char *w) { for (auto &q : p) if (!std::strcmp(q.extensionName, w)) { ext.push_back(w); return true; } return false; };
        hasHands = take(XR_EXT_HAND_TRACKING_EXTENSION_NAME); hasAim = hasHands && take(XR_FB_HAND_TRACKING_AIM_EXTENSION_NAME); hasMeta = take(XR_FB_PASSTHROUGH_EXTENSION_NAME);
    }
    void extras(PFN_xrGetInstanceProcAddr get) {          // with the instance: their functions
        auto fn = [&](const char *w, auto &f) { return XR_SUCCEEDED(get(inst, w, (PFN_xrVoidFunction *)&f)) && f; }; fn("xrGetActionStatePose", GetActionStatePose);
        hasHands = hasHands && GetActionStatePose && fn("xrCreateHandTrackerEXT", CreateHandTracker) && fn("xrLocateHandJointsEXT", LocateHandJoints);
        hasMeta = hasMeta && fn("xrCreatePassthroughFB", CreatePassthrough) && fn("xrPassthroughStartFB", PassthroughStart) && fn("xrPassthroughPauseFB", PassthroughPause) && fn("xrCreatePassthroughLayerFB", CreatePassthroughLayer) && fn("xrPassthroughLayerResumeFB", LayerResume) && fn("xrPassthroughLayerPauseFB", LayerPause);
        properties = nullptr; fn("xrGetSystemProperties", properties); blends = nullptr; fn("xrEnumerateEnvironmentBlendModes", blends);
    }
    PFN_xrGetSystemProperties properties = nullptr; PFN_xrEnumerateEnvironmentBlendModes blends = nullptr;
    void ready() {                                       // with the session: does this very headset have them?
        XrSystemHandTrackingPropertiesEXT hp{XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT}; hp.supportsHandTracking = XR_TRUE; XrSystemPassthroughPropertiesFB pp{XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES_FB}; pp.supportsPassthrough = XR_TRUE;
        XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES}; if (hasHands) { hp.next = sp.next; sp.next = &hp; } if (hasMeta) { pp.next = sp.next; sp.next = &pp; } if (properties) properties(inst, sys, &sp);
        hasHands = hasHands && hp.supportsHandTracking; hasMeta = hasMeta && pp.supportsPassthrough;
        for (int h = 0; h < 2 && hasHands; ++h) { XrHandTrackerCreateInfoEXT i{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT}; i.hand = h ? XR_HAND_RIGHT_EXT : XR_HAND_LEFT_EXT; i.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT; if (XR_FAILED(CreateHandTracker(ses, &i, &tracker[h]))) hasHands = false; }
        XrEnvironmentBlendMode m[8]; std::uint32_t n = 0; if (blends && XR_SUCCEEDED(blends(inst, sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 8, &n, m))) for (std::uint32_t i = 0; i < n; ++i) hasAlpha |= m[i] == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
        std::printf("headset: bare hands %s; the real room %s\n", hasHands ? hasAim ? "yes, with aim" : "yes" : "no", hasMeta ? "yes (Meta's layer)" : hasAlpha ? "yes (transparent picture)" : "no");
    }
    bool canSee() const { return hasMeta || hasAlpha; }
    bool see(bool on) {                                  // the real room behind the picture; false: it does not work
        if (!hasMeta) return hasAlpha || !on; if (on == metaOn) return true;
        if (on && !meta) {
            XrPassthroughCreateInfoFB i{XR_TYPE_PASSTHROUGH_CREATE_INFO_FB}; i.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB; XrPassthroughLayerCreateInfoFB l{XR_TYPE_PASSTHROUGH_LAYER_CREATE_INFO_FB}; l.flags = XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB; l.purpose = XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
            if (XR_SUCCEEDED(CreatePassthrough(ses, &i, &meta))) { l.passthrough = meta; if (XR_FAILED(CreatePassthroughLayer(ses, &l, &metaLayer))) metaLayer = {}; } if (!metaLayer) { hasMeta = false; meta = {}; std::puts("headset: the real room cannot be shown"); return hasAlpha; }
        } else if (on) { PassthroughStart(meta); LayerResume(metaLayer); } else { LayerPause(metaLayer); PassthroughPause(meta); }
        metaOn = on; return true;
    }
    bool held(int h) { XrActionStateGetInfo i{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, aim, hand[h]}; XrActionStatePose s{XR_TYPE_ACTION_STATE_POSE}; return !GetActionStatePose || (XR_SUCCEEDED(GetActionStatePose(ses, &i, &s)) && s.isActive); }      // a controller in this hand

    static void check(XrResult r, const char *what) { if (XR_FAILED(r)) throw std::runtime_error(std::string(what) + " failed (OpenXR error " + std::to_string((int)r) + ")"); }
#ifdef __ANDROID__
    // The headset's own runtime through Khronos' loader. A test package carries the simulated headset instead.
    PFN_xrGetInstanceProcAddr runtime(const void *&next) {
        static XrInstanceCreateInfoAndroidKHR ai{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR}; ANativeActivity *me = quest::app->activity; ai.applicationVM = me->vm; ai.applicationActivity = me->clazz;
        if (void *mock = dlopen("librds_xrmock.so", RTLD_NOW)) {
            XrNegotiateLoaderInfo li{XR_LOADER_INTERFACE_STRUCT_LOADER_INFO, XR_LOADER_INFO_STRUCT_VERSION, sizeof(XrNegotiateLoaderInfo), 1, XR_CURRENT_LOADER_RUNTIME_VERSION, XR_MAKE_VERSION(1, 0, 0), XR_MAKE_VERSION(1, 0x3ff, 0xfff)};
            XrNegotiateRuntimeRequest rq{XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST, XR_RUNTIME_INFO_STRUCT_VERSION, sizeof(XrNegotiateRuntimeRequest), 0, 0, nullptr};
            check(((PFN_xrNegotiateLoaderRuntimeInterface)dlsym(mock, "xrNegotiateLoaderRuntimeInterface"))(&li, &rq), "simulated headset"); simulated = true; return rq.getInstanceProcAddr;
        }
        void *l = dlopen("libopenxr_loader.so", RTLD_NOW); auto get = l ? (PFN_xrGetInstanceProcAddr)dlsym(l, "xrGetInstanceProcAddr") : nullptr; if (!get) throw std::runtime_error("The OpenXR loader is missing.");
        PFN_xrInitializeLoaderKHR init = nullptr; XrLoaderInitInfoAndroidKHR ii{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR, nullptr, me->vm, me->clazz};
        if (XR_SUCCEEDED(get(XR_NULL_HANDLE, "xrInitializeLoaderKHR", (PFN_xrVoidFunction *)&init)) && init) check(init((XrLoaderInitInfoBaseHeaderKHR *)&ii), "OpenXR loader");
        next = &ai; return get;
    }
    bool simulated = false; PFN_xrPerfSettingsSetPerformanceLevelEXT level = nullptr;
    void load() {
        const void *next = nullptr; const PFN_xrGetInstanceProcAddr get = runtime(next); check(get(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction *)&CreateInstance), "xrCreateInstance");
        std::vector<const char *> ext{XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME}; bool perf = false;
        if (!simulated) {
            ext.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME); PFN_xrEnumerateInstanceExtensionProperties en = nullptr; std::uint32_t n = 0;
            if (XR_SUCCEEDED(get(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction *)&en)) && XR_SUCCEEDED(en(nullptr, 0, &n, nullptr))) { std::vector<XrExtensionProperties> p(n, {XR_TYPE_EXTENSION_PROPERTIES}); if (XR_SUCCEEDED(en(nullptr, n, &n, p.data()))) for (auto &q : p) perf |= !std::strcmp(q.extensionName, XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME); }
            if (perf) ext.push_back(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
        }
        offers(get, ext);
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO, next}; std::strcpy(ci.applicationInfo.applicationName, "RetroDepth Adventures"); std::strcpy(ci.applicationInfo.engineName, "rdscumm");
        ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0); ci.enabledExtensionCount = (std::uint32_t)ext.size(); ci.enabledExtensionNames = ext.data(); check(CreateInstance(&ci, &inst), "The headset's OpenXR");
#define X(n) if (std::strcmp(#n, "CreateInstance") && XR_FAILED(get(inst, "xr" #n, (PFN_xrVoidFunction *)&n))) throw std::runtime_error("The VR runtime lacks xr" #n);
        XR_FUNCS(X)
#undef X
        if (perf) get(inst, "xrPerfSettingsSetPerformanceLevelEXT", (PFN_xrVoidFunction *)&level);
        extras(get);
    }
#else
    static std::string manifest() {
        if (const char *e = std::getenv("RDS_XR_RUNTIME"); e && *e) return e;
        if (const char *e = std::getenv("XR_RUNTIME_JSON"); e && *e) return e;
        char b[1024]; DWORD n = sizeof b;
        if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Khronos\\OpenXR\\1", "ActiveRuntime", RRF_RT_REG_SZ, nullptr, b, &n)) throw std::runtime_error("No OpenXR runtime is installed (SteamVR, Virtual Desktop or Meta Link).");
        return b;
    }
    void load() {
        const std::string mf = manifest(); std::ifstream f(mf); std::string j((std::istreambuf_iterator<char>(f)), {});
        std::string lib; auto k = j.find("\"library_path\"");
        if (k != std::string::npos) { k = j.find('"', j.find(':', k)); for (++k; k < j.size() && j[k] != '"'; ++k) { if (j[k] == '\\') ++k; lib += j[k]; } }
        if (lib.empty()) throw std::runtime_error("Cannot read the OpenXR runtime file " + mf);
        std::filesystem::path p(lib); if (p.is_relative()) p = std::filesystem::path(mf).parent_path() / p;
        std::printf("VR runtime: %s\n", mf.c_str());
        HMODULE dll = LoadLibraryExW(p.wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        auto neg = dll ? (PFN_xrNegotiateLoaderRuntimeInterface)(void *)GetProcAddress(dll, "xrNegotiateLoaderRuntimeInterface") : nullptr;
        if (!neg) throw std::runtime_error("Cannot load the OpenXR runtime " + p.string());
        XrNegotiateLoaderInfo li{XR_LOADER_INTERFACE_STRUCT_LOADER_INFO, XR_LOADER_INFO_STRUCT_VERSION, sizeof(XrNegotiateLoaderInfo), 1, XR_CURRENT_LOADER_RUNTIME_VERSION, XR_MAKE_VERSION(1, 0, 0), XR_MAKE_VERSION(1, 0x3ff, 0xfff)};
        XrNegotiateRuntimeRequest rq{XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST, XR_RUNTIME_INFO_STRUCT_VERSION, sizeof(XrNegotiateRuntimeRequest), 0, 0, nullptr};
        check(neg(&li, &rq), "OpenXR runtime negotiation");
        rq.getInstanceProcAddr(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction *)&CreateInstance);
        std::vector<const char *> ext{XR_KHR_OPENGL_ENABLE_EXTENSION_NAME}; offers(rq.getInstanceProcAddr, ext);
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO}; std::strcpy(ci.applicationInfo.applicationName, "RetroDepth Adventures"); std::strcpy(ci.applicationInfo.engineName, "rdscumm");
        ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0); ci.enabledExtensionCount = (std::uint32_t)ext.size(); ci.enabledExtensionNames = ext.data();
        XrResult r = CreateInstance(&ci, &inst); if (XR_FAILED(r) && ext.size() > 1) { hasHands = hasAim = hasMeta = false; ci.enabledExtensionCount = 1; r = CreateInstance(&ci, &inst); }      // rather without the extras than not at all
        if (XR_FAILED(r)) throw std::runtime_error("The headset did not answer (OpenXR error " + std::to_string((int)r) + ").\nConnect it first (Virtual Desktop, Meta Link or SteamVR), then start again.");
#define X(n) if (std::strcmp(#n, "CreateInstance") && XR_FAILED(rq.getInstanceProcAddr(inst, "xr" #n, (PFN_xrVoidFunction *)&n))) throw std::runtime_error("The VR runtime lacks xr" #n);
        XR_FUNCS(X)
#undef X
        extras(rq.getInstanceProcAddr);
    }
#endif
    XrPath path(const char *s) { XrPath p{}; check(StringToPath(inst, s, &p), s); return p; }
#ifdef __ANDROID__
    PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC inTile = nullptr; PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC inTileDepth = nullptr;      // the headset's chip smooths edges while it draws, at next to no cost
    void open(EGLDisplay display, EGLConfig config, EGLContext context) {
#else
    void open(HDC dc, HGLRC gl) {
#endif
        load();
        XrSystemGetInfo si{XR_TYPE_SYSTEM_GET_INFO}; si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        const XrResult r = GetSystem(inst, &si, &sys); if (XR_FAILED(r)) throw std::runtime_error("No headset is connected (OpenXR error " + std::to_string((int)r) + ").\nConnect it first (Virtual Desktop, Meta Link or SteamVR), then start again.");
#ifdef __ANDROID__
        XrGraphicsRequirementsOpenGLESKHR rq{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR}; check(GetOpenGLESGraphicsRequirementsKHR(inst, sys, &rq), "graphics requirements");
        XrGraphicsBindingOpenGLESAndroidKHR gb{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR, nullptr, display, config, context};
        const std::string has = (const char *)glGetString(GL_EXTENSIONS); std::printf("graphics: %s, %s\n", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
        std::printf("graphics: extensions %s\n", has.c_str());
        if (!simulated && has.find("GL_EXT_multisampled_render_to_texture") != std::string::npos) { inTile = (PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC)eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"); inTileDepth = (PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC)eglGetProcAddress("glRenderbufferStorageMultisampleEXT"); }
        if (has.find("GL_EXT_sRGB_write_control") != std::string::npos) glDisable(GL_FRAMEBUFFER_SRGB_EXT);      // our colours are ready for the screen, as on the PC; without this: see shader() in renderer.cpp
#else
        XrGraphicsRequirementsOpenGLKHR rq{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR}; check(GetOpenGLGraphicsRequirementsKHR(inst, sys, &rq), "graphics requirements");
        XrGraphicsBindingOpenGLWin32KHR gb{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR, nullptr, dc, gl};
#endif
        XrSessionCreateInfo sc{XR_TYPE_SESSION_CREATE_INFO, &gb, 0, sys}; check(CreateSession(inst, &sc, &ses), "session");
#ifdef __ANDROID__
        if (level) for (auto d : {XR_PERF_SETTINGS_DOMAIN_CPU_EXT, XR_PERF_SETTINGS_DOMAIN_GPU_EXT}) level(ses, d, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
#endif
       
        XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO}; rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL; rs.poseInReferenceSpace.orientation.w = 1; check(CreateReferenceSpace(ses, &rs, &space), "space");
        actions(); ready();
        std::uint32_t n = 0; EnumerateSwapchainFormats(ses, 0, &n, nullptr); std::vector<std::int64_t> fm(n); EnumerateSwapchainFormats(ses, n, &n, fm.data());
        std::int64_t fmt = 0; for (std::int64_t want : {GL_SRGB8_ALPHA8, GL_RGBA8}) if (!fmt && std::find(fm.begin(), fm.end(), want) != fm.end()) fmt = want;
        if (!fmt) throw std::runtime_error("The VR runtime offers no usable picture format");
        XrViewConfigurationView vc[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}}; check(EnumerateViewConfigurationViews(inst, sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, vc), "views");
        for (int e = 0; e < 2; ++e) {
            Eye &y = eye[e]; y.w = vc[e].recommendedImageRectWidth; y.h = vc[e].recommendedImageRectHeight;
            XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO}; ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT; ci.format = fmt; ci.sampleCount = 1; ci.width = y.w; ci.height = y.h; ci.faceCount = ci.arraySize = ci.mipCount = 1;
            check(CreateSwapchain(ses, &ci, &y.sc), "eye image"); EnumerateSwapchainImages(y.sc, 0, &n, nullptr);
            std::vector<GlImage> im(n, {kGlImage}); check(EnumerateSwapchainImages(y.sc, n, &n, (XrSwapchainImageBaseHeader *)im.data()), "eye images");
            glGenRenderbuffers(1, &y.depth); glBindRenderbuffer(GL_RENDERBUFFER, y.depth); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, y.w, y.h);
            y.fbo.resize(n); glGenFramebuffers(n, y.fbo.data());
#ifdef __ANDROID__
            if (inTile && inTileDepth) {
                glBindRenderbuffer(GL_RENDERBUFFER, y.depth); inTileDepth(GL_RENDERBUFFER, samples = 4, GL_DEPTH_COMPONENT24, y.w, y.h); bool good = true;
                for (std::uint32_t i = 0; i < n; ++i) { glBindFramebuffer(GL_FRAMEBUFFER, y.fbo[i]); inTile(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, im[i].image, 0, 4); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, y.depth); good &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE; }
                if (!e) std::printf("graphics: %d x %d for each eye, format %lld, edges smoothed %s\n", y.w, y.h, (long long)fmt, good ? "while drawing" : "not at all"); if (good) continue;
                glBindRenderbuffer(GL_RENDERBUFFER, y.depth); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, y.w, y.h);
            }
#endif
            for (std::uint32_t i = 0; i < n; ++i) { glBindFramebuffer(GL_FRAMEBUFFER, y.fbo[i]); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, im[i].image, 0); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, y.depth); }
            int most = 0; glGetIntegerv(GL_MAX_SAMPLES, &most); if ((samples = std::min(most, 4)) > 1) {
                unsigned rb[2]; glGenFramebuffers(1, &y.fine); glBindFramebuffer(GL_FRAMEBUFFER, y.fine); glGenRenderbuffers(2, rb);
                for (int k = 0; k < 2; ++k) { glBindRenderbuffer(GL_RENDERBUFFER, rb[k]); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, k ? GL_DEPTH_COMPONENT24 : (unsigned)fmt, y.w, y.h); glFramebufferRenderbuffer(GL_FRAMEBUFFER, k ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[k]); }
                if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { glDeleteFramebuffers(1, &y.fine); y.fine = 0; }
            }
        }
    }
    void actions() {
        XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO}; std::strcpy(si.actionSetName, "play"); std::strcpy(si.localizedActionSetName, "Play"); check(CreateActionSet(inst, &si, &set), "actions");
        hand[0] = path("/user/hand/left"); hand[1] = path("/user/hand/right");
        auto mk = [&](XrAction &o, XrActionType t, const char *n, const char *l) { XrActionCreateInfo i{XR_TYPE_ACTION_CREATE_INFO}; std::strcpy(i.actionName, n); std::strcpy(i.localizedActionName, l); i.actionType = t; i.countSubactionPaths = 2; i.subactionPaths = hand; check(CreateAction(set, &i, &o), n); };
        mk(aim, XR_ACTION_TYPE_POSE_INPUT, "aim", "Point"); mk(trigger, XR_ACTION_TYPE_FLOAT_INPUT, "click", "Click"); mk(grip, XR_ACTION_TYPE_FLOAT_INPUT, "second_click", "Default action (right click)");
        mk(a, XR_ACTION_TYPE_BOOLEAN_INPUT, "skip_line", "Smaller world, tap: skip a line of speech"); mk(b, XR_ACTION_TYPE_BOOLEAN_INPUT, "skip_scene", "Bigger world, tap: skip a scene"); mk(menu, XR_ACTION_TYPE_BOOLEAN_INPUT, "menu", "Save and load");
        mk(fwd, XR_ACTION_TYPE_BOOLEAN_INPUT, "forward", "Move along the laser"); mk(back, XR_ACTION_TYPE_BOOLEAN_INPUT, "backward", "Move back from the laser"); mk(stick, XR_ACTION_TYPE_VECTOR2F_INPUT, "move_turn", "Move (left) and turn (right)"); mk(stickClick, XR_ACTION_TYPE_BOOLEAN_INPUT, "recentre", "Recentre"); mk(haptic, XR_ACTION_TYPE_VIBRATION_OUTPUT, "buzz", "Vibration");
        struct B { XrAction a; const char *p; };
        auto suggest = [&](const char *prof, std::vector<B> v) { std::vector<XrActionSuggestedBinding> s; for (auto &q : v) s.push_back({q.a, path(q.p)}); XrInteractionProfileSuggestedBinding i{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING}; i.interactionProfile = path(prof); i.countSuggestedBindings = (std::uint32_t)s.size(); i.suggestedBindings = s.data(); if (XR_FAILED(SuggestInteractionProfileBindings(inst, &i))) std::printf("controller type not supported by this runtime: %s\n", prof); };
#define L "/user/hand/left/input/"
#define R "/user/hand/right/input/"
        suggest("/interaction_profiles/oculus/touch_controller", {{aim, L "aim/pose"}, {aim, R "aim/pose"}, {trigger, L "trigger/value"}, {trigger, R "trigger/value"}, {grip, L "squeeze/value"}, {grip, R "squeeze/value"},
            {back, R "a/click"}, {a, L "x/click"}, {fwd, R "b/click"}, {b, L "y/click"}, {menu, L "menu/click"}, {stick, L "thumbstick"}, {stick, R "thumbstick"}, {stickClick, L "thumbstick/click"}, {stickClick, R "thumbstick/click"},
            {haptic, "/user/hand/left/output/haptic"}, {haptic, "/user/hand/right/output/haptic"}});
        suggest("/interaction_profiles/valve/index_controller", {{aim, L "aim/pose"}, {aim, R "aim/pose"}, {trigger, L "trigger/value"}, {trigger, R "trigger/value"}, {grip, L "squeeze/value"}, {grip, R "squeeze/value"},
            {back, R "a/click"}, {a, L "a/click"}, {fwd, R "b/click"}, {b, L "b/click"}, {menu, L "trackpad/force"}, {stick, L "thumbstick"}, {stick, R "thumbstick"}, {stickClick, L "thumbstick/click"}, {stickClick, R "thumbstick/click"}});
#undef L
#undef R
        XrSessionActionSetsAttachInfo at{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, nullptr, 1, &set}; check(AttachSessionActionSets(ses, &at), "attach actions");
        for (int h = 0; h < 2; ++h) { XrActionSpaceCreateInfo i{XR_TYPE_ACTION_SPACE_CREATE_INFO}; i.action = aim; i.subactionPath = hand[h]; i.poseInActionSpace.orientation.w = 1; check(CreateActionSpace(ses, &i, &aimSpace[h]), "hand"); }
    }
    void events() {
        for (;;) {
            XrEventDataBuffer e{XR_TYPE_EVENT_DATA_BUFFER}; if (PollEvent(inst, &e) != XR_SUCCESS) return;
            if (e.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) exit = true;
            if (e.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) { recentred = true; continue; }
            if (e.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
            switch (((XrEventDataSessionStateChanged *)&e)->state) {
                case XR_SESSION_STATE_SYNCHRONIZED: asleep = true; break;      // running, but nobody looks: the headset is off
                case XR_SESSION_STATE_FOCUSED: if (asleep) putOn = true; asleep = false; break;
                case XR_SESSION_STATE_READY: { XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO}; check(BeginSession(ses, &bi), "begin"); running = true; break; }
                case XR_SESSION_STATE_STOPPING: EndSession(ses); running = false; break;
                case XR_SESSION_STATE_EXITING: case XR_SESSION_STATE_LOSS_PENDING: exit = true; break;
                default: break;
            }
        }
    }
    bool button(XrAction x, int h) { XrActionStateGetInfo i{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, x, hand[h]}; XrActionStateBoolean s{XR_TYPE_ACTION_STATE_BOOLEAN}; GetActionStateBoolean(ses, &i, &s); return s.isActive && s.currentState; }
    float value(XrAction x, int h) { XrActionStateGetInfo i{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, x, hand[h]}; XrActionStateFloat s{XR_TYPE_ACTION_STATE_FLOAT}; GetActionStateFloat(ses, &i, &s); return s.isActive ? s.currentState : 0; }
    XrVector2f axis(int h) { XrActionStateGetInfo i{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, stick, hand[h]}; XrActionStateVector2f s{XR_TYPE_ACTION_STATE_VECTOR2F}; GetActionStateVector2f(ses, &i, &s); return s.isActive ? s.currentState : XrVector2f{}; }
    bool quiet = false;                                  // the mouse is used: a controller on the desk must not rattle
    void buzz(int h) { if (quiet) return; XrHapticActionInfo i{XR_TYPE_HAPTIC_ACTION_INFO, nullptr, haptic, hand[h]}; XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION, nullptr, 20000000, 0, .3f}; ApplyHapticFeedback(ses, &i, (XrHapticBaseHeader *)&v); }
};

// ---- the player's place in front of the room
struct Vr {
    ScummHost &host; Builder build; Renderer r; Xr xr; SDL_Window *win;
    std::shared_ptr<const Built> cur; std::shared_ptr<const ScreenFrame> scr; int upRoom = -1; unsigned upGeo = 0, upTex = 0;
    V3 home, anchor; XrTime walkTime = 0; float yaw = 0, front = 0, pyaw = 0, metres = 2.0f; int lastRoom = -1, aroundAge = 0; bool placed = false, wasLeft = false, turning = false; // metres: from the eye to the picture plane
    int hand = 1; bool wasTrig[2]{}, wasGrip[2]{}, wasMenu = false, wasStick = false;
    struct Hit { bool on = false; V3 at; int gx = 0, gy = 0; bool over = false; int button = -1; } hit;   // over: on something that lies over the room; button: which of the row
     V3 aimPos, aimDir, head; bool aiming = false;
    int lastX = -9999, lastY = -9999;

    // The verb wheel: hold the trigger on something, move towards a verb, let go.
    struct Wheel { bool pressed = false, open = false; Uint32 since = 0; Hit target; V3 c, right, up; int pick = -1; std::vector<VerbButton> v; } wheel;
    float wheelS = 1;                                  // 1: at arm's length and a little more; less: close to the hand
    float wheelR() const { return .19f * wheelS * std::max(1.f, wheel.v.size() / 9.f); }      // many verbs need a bigger wheel
    static constexpr Uint32 kHold = 230;
    struct Step { enum { Move, Click, Choose, Right, Again } kind; int x, y; }; std::vector<Step> steps; std::uint64_t stepFrame = 0; static constexpr int gap = 2;   // clicks the game still has to receive
    bool inRoom(const Hit &h) const { return room() && h.on && !h.over && h.gy < cur->snap->viewTop + cur->snap->h; }
    // The action verbs: text buttons in the left part. Lines of dialogue are longer and fewer; those are clicked directly.
    std::vector<VerbButton> actions() const {
        std::vector<VerbButton> r; if (!room() || !cur->snap->inputOn) return r;
        if (pointerGame()) { if (cur->snap->bar.size() > 1) for (auto &b : cur->snap->bar) r.push_back({b.id, 0, 0, b.w, b.h, false}); return r; }     // The Dig: one click does it all, only the box has a button
        if (cur->snap->game == "maniac") { for (auto &b : cur->snap->verbs) if (b.text && !cur->snap->asking && b.id >= 1 && b.id <= 14) r.push_back(b); if (r.size() < 6) r.clear(); return r; }
        if (cur->snap->game == "ihnm") { for (auto &b : cur->snap->verbs) if (b.text && !cur->snap->asking && b.id < 20) r.push_back(b); return r; }
        if (cur->snap->game == "indy3") { for (auto &b : cur->snap->verbs) if (b.text && !cur->snap->asking && ((b.id >= 1 && b.id <= 13 && b.id != 12) || (b.id >= 32 && b.id <= 34))) r.push_back(b); if (r.size() < 6) r.clear(); return r; }     // The Last Crusade: all but "What is", which our border answers
        for (auto &b : cur->snap->verbs) if (b.text && b.w < 80 && b.x < 160 && b.y > cur->snap->viewTop + cur->snap->h + 4) r.push_back(b);
        if (r.size() < 6) r.clear();
        return r;
    }
    V3 spot(int i) const { const float a = 6.2831853f * i / (float)wheel.v.size(); return wheel.c + wheel.right * (std::sin(a) * wheelR() * 1.75f) + wheel.up * (std::cos(a) * wheelR()); }
    void openWheel() {
        wheel.v = actions(); if (wheel.v.empty()) return;
        wheelS = table ? .42f : 1; wheel.c = aimPos + unit(aimDir) * (1.05f * wheelS); const V3 f = unit(wheel.c - head); // facing the player
        wheel.right = unit(cross(f, {0, 1, 0})); wheel.up = cross(wheel.right, f); wheel.open = true; wheel.pick = -1; xr.buzz(hand);
    }
    void moveWheel() {
        const V3 n = cross(wheel.right, wheel.up); const float k = dot(n, aimDir); if (std::fabs(k) < 1e-4f) return;
        const V3 q = aimPos + aimDir * (dot(n, wheel.c - aimPos) / k) - wheel.c; const float x = dot(q, wheel.right) / 1.75f, y = dot(q, wheel.up);
        int p = -1; if (std::hypot(x, y) > wheelR() * .4f) { const int N = (int)wheel.v.size(); p = ((int)std::lround(std::atan2(x, y) / 6.2831853f * N) + N) % N; }
        if (p != wheel.pick) { wheel.pick = p; if (p >= 0) xr.buzz(hand); }
    }
    // Sam & Max. The box in the lower left corner of the original picture opens the inventory; the fifth picture in it closes it.
    V3 bAt, bRight, bUp; bool badge = false; int bOver = 0; Uint32 bSince = 0; static constexpr float kBadge = .0036f;   // Full Throttle's badge: its middle and directions in the world; metres per pixel
    float kb() const { return (pointerGame() && cur->snap->game == "comi" ? .0033f : kBadge) * (table ? .42f : 1); }     // the coin of The Curse of Monkey Island has twice the dots
    bool holding() const { return pointerGame() && (cur->snap->shutRight || cur->snap->shutEdge) && cur->snap->cursor.w > 0 && !cur->snap->label; }      // Full Throttle, The Dig: with a thing in the hand the skull closes as soon as the pointer leaves it
    bool onBadge() const { return badge && room() && cur->snap->page == RoomSnapshot::Badge; }
    bool fighting() const { return room() && cur->snap->fight; } char flown = 0, lastKey = 0; int blows = 0;
    bool loom() const { return room() && cur->snap->game == "loom"; }                          // no verbs: one pull takes a look at a thing, two (or the grip) use it; the distaff lies on the panel
    Uint32 boxAt = 0;      // a strip has been asked for: until it is there the laser must not take the pointer away from it
    void openBox() { if (cur->snap->windows) return callTop(); if (cur->snap->where || cur->snap->deep || cur->snap->strip) { host.act(ActBox); if (cur->snap->strip) boxAt = std::max<Uint32>(SDL_GetTicks(), 1); return; } steps = {{Step::Move, 20, 188}, {Step::Click, 0, 0}}; }
    void closeWheel() {
        if (wheel.pick >= 0 && pointerGame()) {
            const int want = wheel.v[wheel.pick].id, was = cur->snap->act; if (want == ActBox) openBox(); else if (opens(want)) host.act(want);
            else steps = {{Step::Choose, want, 0}, {Step::Move, wheel.target.gx, wheel.target.gy}, {Step::Click, 0, 0}, {Step::Choose, was ? was : ActWalk, 0}};      // afterwards the pointer is what it was
            wheel = {}; return;
        }
        if (wheel.pick >= 0) { const auto &b = wheel.v[wheel.pick]; const int x = b.x + b.w / 2, y = b.y + b.h / 2; steps = {{Step::Move, x, y}, {Step::Click, 0, 0}, {Step::Move, wheel.target.gx, wheel.target.gy}, {Step::Click, 0, 0}}; if (cur->snap->twice) { if (cur->snap->game == "maniac" ? b.id == 7 : b.id >= 30) steps.resize(2); else steps.push_back({Step::Again, 0, 0}); } }
        wheel = {};
    }
    void runSteps() { // one per two game frames: the game looks at the mouse once per frame
        if (!cur) { steps.clear(); wheel = {}; stepFrame = 0; return; }        // no room (any more): the menu, a page
        if (steps.empty() || cur->snap->frame < stepFrame + gap) return;
        const Step s = steps.front(); steps.erase(steps.begin()); stepFrame = cur->snap->frame;
        if (s.kind == Step::Again && !cur->snap->ready) return;                // a second click, only where the sentence is complete
        if (s.kind == Step::Choose) host.act(s.x);
        else if (s.kind == Step::Move) { host.mouseMove(s.x, s.y); lastX = s.x; lastY = s.y; } else { const bool r_ = s.kind == Step::Right; host.mouseButton(r_, true); host.mouseButton(r_, false); }
    }

    Vr(ScummHost &h, SDL_Window *w) : host(h), build(h), win(w) {}
    bool room() const { return cur && scr && !scr->overlay; }
    float px() const { return metres / cur->scene.p.dist; }     float vw() const { return cur ? (float)cur->snap->viewW : 320; } float vh() const { return cur ? (float)cur->snap->viewH : 200; } float vs() const { return vw() / 320; }     // the original screen
    float split() const {                                             // from this row on (0..1) the screen belongs on the panel
        if (pointerGame() && cur->snap->page == RoomSnapshot::Answers && cur->snap->bar.empty() && !cur->snap->verbs.empty()) { int y = 999; for (auto &b : cur->snap->verbs) y = std::min(y, b.y); return std::clamp((y - 4) / vh(), .4f, .9f); }   // Full Throttle: as many lines as there are
        if (pointerGame()) return cur->snap->page == RoomSnapshot::Answers ? .76f : cur->snap->page == RoomSnapshot::NoPage && !cur->snap->bar.empty() ? .86f : 1;
        return (cur->snap->viewTop + cur->snap->h) / vh();
    }
    // ---- a game whose actions are pictures and whose inventory and answers lie over the room (Sam & Max)
    bool pointerGame() const { return room() && cur->snap->pointer; }
    static constexpr float kPitch = 40;                               // columns from one button of the row to the next
    float buttonAt(int i) const { return vw() / 2 + (i - ((int)cur->snap->bar.size() - 1) * .5f) * std::min(kPitch * vs(), vw() / std::max<std::size_t>(1, cur->snap->bar.size())); }
    void boxSheet(V3 c[4]) const { if (table) { const float w = .27f, h = w * vh() / vw(); c[0] = {-w, h - .14f, -.5f}; c[1] = {w, h - .14f, -.5f}; c[2] = {-w, -h - .14f, -.44f}; c[3] = {w, -h - .14f, -.44f}; return; } const float w = .56f, h = w * vh() / vw(), y = cur->snap->strip ? -.12f - h + h * cur->snap->strip / vh() : -.12f, z = -1.15f; c[0] = {-w, y + h, z}; c[1] = {w, y + h, z}; c[2] = {-w, y - h, z + .1f}; c[3] = {w, y - h, z + .1f}; }     // the open box, right in front
    // Adventure Game Studio: the game's windows, where they lie over the room when seen from home.
    bool windows() const { return room() && cur->snap->windows && !cur->snap->ui.empty(); }
    void windowSheet(V3 c[4]) const { if (table) return boxSheet(c); const Perspective &p = cur->scene.p; const float z = 1.1f, k = z / p.dist, x = vw() * .5f * k, y0 = (p.horizon + cur->snap->viewTop) * k, y1 = y0 - vh() * k; c[0] = {-x, y0, -z}; c[1] = {x, y0, -z}; c[2] = {-x, y1, -z}; c[3] = {x, y1, -z}; }
    // The window at the upper edge has been called by its button: the pointer waits there until the laser has reached it.
    int called = 0; Uint32 calledAt = 0; int callsMade = 0;
    void callTop() { const Pt t = cur->snap->top; if (t.x < 0) return; host.mouseMove(t.x, t.y); lastX = t.x; lastY = t.y; called = 1; calledAt = SDL_GetTicks(); ++callsMade; }
    // Columns and rows of a flat sheet with these corners (rows y0..200), its front towards the player: to the world.
    Mat4 sheet(const V3 c[4], float y0, float col, float row, float size = 1) const {
        const V3 a = pworld(c[0]), ex = (pworld(c[1]) - a) * (1 / vw()), ey = (pworld(c[2]) - a) * (1 / (vh() - y0)), o = a + ex * col + ey * (row - y0), n = unit(cross(ex, ey * -1)) * std::sqrt(dot(ex, ex));
        return {ex.x * size, ex.y * size, ex.z * size, 0, -ey.x * size, -ey.y * size, -ey.z * size, 0, n.x * size, n.y * size, n.z * size, 0, o.x, o.y, o.z, 1};
    }
    V3 onSheet(const V3 c[4], float y0, float col, float row) const { return pworld(c[0] + (c[1] - c[0]) * (col / vw()) + (c[2] - c[0]) * ((row - y0) / (vh() - y0))); }
    V3 pieceAt(const UiPiece &p) const { V3 c[4]; const bool box = cur->snap->page == RoomSnapshot::Box; if (box) boxSheet(c); else panel(c); return onSheet(c, box ? 0 : split() * vh(), p.x + p.w * .5f, p.y + p.h * .5f); }
    V3 buttonAtWorld(int i) const { V3 c[4]; panel(c); return onSheet(c, split() * vh(), buttonAt(i), vh() * .93f); }
    const UiPiece *pieceUnder(const Hit &h) const { const UiPiece *r = nullptr; for (auto &p : cur->snap->ui) if ((p.w <= 100 * vs() || ((cur->snap->strip || cur->snap->game == "grim") && cur->snap->page == RoomSnapshot::Answers)) && !(p.id >= 1064 && p.id <= 1067) && h.gx >= p.x && h.gx < p.x + p.w && h.gy >= p.y && h.gy < p.y + p.h) r = &p; return r; }
    // Movie: a screen that stands still, with depth. Whatever the head does, both eyes see the room as from its own place, so nothing opens up
    // behind things and nothing sticks out. For that the room is slanted against the movement of the head: what lies on the screen stays,
    // what is behind it follows. It is still a room, and pointing, speech and voices need nothing of their own.
    float pan = 0; int panRoom = -1;                     // which column of a wide room is in the middle of the screen, seen from its own middle
    bool movie() const { return movieLook && !table && cur && cur->scene.window > 0 && cur->scene.p.bend <= 0; }
    V3 slant() const { if (!movie()) return {}; const float w = cur->scene.window * px(); V3 c = (turn(-yaw, head - anchor) + V3{pan * w, 0, 0}) * (1 / (w * cur->scene.p.dist)); c.z = std::max(c.z, -.85f); return c; }
    V3 slanted(V3 l, V3 c) const { return l + c * l.z; }
    V3 upright(V3 l, V3 c) const { const float z = l.z / (1 + c.z); return {l.x - c.x * z, l.y - c.y * z, z}; }
    V3 follows(V3 c) const { return movie() ? c * (cur->scene.window * cur->scene.p.dist * px()) - V3{pan * cur->scene.window * px(), 0, 0} : V3{}; }      // of the point it is slanted around: the head
    V3 world(V3 local) const { const V3 c = slant(); return anchor + turn(yaw, slanted(local, c) + follows(c)); }
    V3 onward(V3 d) const { return upright(turn(-yaw, d), slant()); }      // a direction, as the room knows it
    void pans() { if (!movie()) { panRoom = -1; return; } const float to = centre(); if (panRoom != cur->snap->room || std::fabs(to - pan) > cur->snap->viewW * .6f) pan = to; else pan += (to - pan) * .3f; panRoom = cur->snap->room; }
    void setMovie(bool on) { if (on == movieLook) return; if (on && table) setTable(false); movieLook = on; placed = false; saveView(); }
    V3 pworld(V3 l) const { return tilted(home + turn(pyaw, l)); }     // the panel turns and moves with the player, the room does not
    // Tilting with the right stick. From the tracked space to the world: a turn by `pitch` around `hinge`, then `shift`. Only the stick
    // changes these three: whatever follows the head here swings the whole room around when the player looks about, and makes them sick.
    float pitch = 0; V3 hinge{1, 0, 0}, shift{}, pivot, axis{1, 0, 0}; bool levelled = false;   // pivot: the head in the world; axis: its left-right direction, level, in tracked space
    V3 tilt(V3 d, float a) const { return a == 0 ? d : d * std::cos(a) + cross(hinge, d) * std::sin(a) + hinge * (dot(hinge, d) * (1 - std::cos(a))); }
    V3 tilted(V3 p) const { return shift + tilt(p, pitch); }
    // Blade Runner's cameras look down: its floors are made level, up to an angle that is still comfortable to look at.
    static constexpr float kLean = .22f;
    void level() { pitch = 0; shift = {}; if (cur && cur->scene.deep && (!movieLook || table)) { hinge = turn(front, V3{1, 0, 0}); pitch = std::clamp(cur->scene.tilt, -kLean, kLean); shift = home - tilt(home, pitch); } }
    void tiltBy(float a) {                                // around the head, which stays where it is
        if (levelled) return;                              // it stops when level, until the stick is let go
        const V3 h = tilt(pivot - shift, -pitch); const float was = pitch;
        if (was != 0 && dot(hinge, axis) < .85f) pitch = 0;    // facing another way now: first level again, never crooked
        else pitch = std::clamp(was + a, -1.05f, 1.05f);
        if (was * pitch < 0 || (was != 0 && pitch == 0)) { pitch = 0; levelled = true; } else if (was == 0) hinge = axis;
        shift = pivot - tilt(h, pitch); if (pitch == 0) { anchor = anchor - shift; pivot = pivot - shift; head = pivot; shift = {}; }
    }
    V3 local(V3 w) const { const V3 c = slant(); return upright(turn(-yaw, w - anchor) - follows(c), c); }
    // The panel (verbs) and the plain screen (ScummVM's menus): corners relative to the player.
    void panel(V3 c[4]) const {
        // Just below the room's lower edge, so that it never covers the floor.
        if (table) { const float hw = .25f, h = 2 * hw * (1 - split()) * vh() / vw(); const V3 top{0, -.40f, -.50f}, dn{0, -.75f * h, .66f * h}, s{hw, 0, 0}; c[0] = top - s; c[1] = top + s; c[2] = top + dn - s; c[3] = top + dn + s; return; }      // in front of the little room
        const Perspective &p = cur->scene.p; const float edge = std::atan((cur->snap->h - p.horizon) / p.dist) + .10f + (cur->scene.deep ? std::clamp(pitch, -kLean, kLean) : 0);
        const float hw = .46f, h = 2 * hw * (1 - split()) * vh() / vw(), a = std::clamp(edge + .15f, .3f, 1.f), z = -.85f;
        const V3 top{0, z * std::tan(edge), z}, dn{0, -std::cos(a) * h, std::sin(a) * h}, s{hw, 0, 0};
        c[0] = top - s; c[1] = top + s; c[2] = top + dn - s; c[3] = top + dn + s;
    }
    std::shared_ptr<const std::vector<Mesh>> upBoard[3];
    unsigned aroundRoom = 0; bool bent = false;
    // Entering a room: turn it so that what the game shows is in front of the player. The panel follows when the player turns away.
    void face(const XrPosef &p) {
        if (movie() && lastRoom >= 0 && !bent) { if (lastRoom != cur->snap->room) { lastRoom = cur->snap->room; camSeen = cur->snap->camLeft; } aim(); }      // the screen stays where it is
        const V3 f = rot(p.orientation, {0, 0, -1}); const float look = std::atan2(-f.x, -f.z); auto diff = [](float a, float b) { return std::remainder(a - b, 6.2831853f); };
        if (cur && (cur->snap->room != lastRoom || (cur->scene.p.bend > 0) != bent)) { bent = cur->scene.p.bend > 0; const bool first = lastRoom < 0; lastRoom = cur->snap->room; if (!first && !table) front = look; pyaw = front; turning = false; anchor = home; level(); camSeen = cur->snap->camLeft; camLook = look; aim(); if (table) { slide = centre(); set(); } }
        // A scene is playing and the game has moved its camera out of sight: turn the room, or the player would miss it.
        // Only right after the game's camera has moved: a player who looks away on their own must not drag the room along.
        if (cur && cur->snap->camLeft != camSeen) { const Uint32 t = SDL_GetTicks(); if (t - camAt > 500) camLook = look; camAt = t; camSeen = cur->snap->camLeft; }
        const bool lost = SDL_GetTicks() - camAt < 700 && std::fabs(diff(look, camLook)) < .3f && cur && cur->scene.p.bend > 0 && !cur->snap->inputOn && std::abs(cur->snap->camLeft - aimCam) > 40 && std::fabs(diff(yaw - centre() * cur->scene.p.bend, look)) > .6f;
        if (!lost) lostSince = 0; else if (!lostSince) lostSince = std::max<Uint32>(SDL_GetTicks(), 1);
        else if (SDL_GetTicks() - lostSince > 250) { front = pyaw = look; turning = false; anchor = home; level(); lostSince = 0; aim(); }
        const float d = diff(look, pyaw); if (std::fabs(d) > .75f) turning = true; if (std::fabs(d) < .05f) turning = false;
        if (turning && !wheel.pressed) pyaw += d * .08f;
    }
    Uint32 lostSince = 0, camAt = 0; int aimCam = 0, camSeen = 0; float camLook = 0;
    float centre() const { return std::clamp(cur->snap->camLeft + cur->snap->viewW * .5f, 0.f, (float)cur->snap->w) - cur->scene.p.eyeX; }   // of what the game shows, in columns
    void aim() { aimCam = cur->snap->camLeft; yaw = front + (cur->scene.p.bend > 0 ? centre() * cur->scene.p.bend : 0); }
    static void plain(V3 c[4]) { c[0] = {-1.2f, .9f, -2.2f}; c[1] = {1.2f, .9f, -2.2f}; c[2] = {-1.2f, -.9f, -2.2f}; c[3] = {1.2f, -.9f, -2.2f}; }

    // Films (Full Throttle has many) on a bigger screen, a little farther away.
    void flatScreen(V3 c[4]) const { plain(c); if (table && host.video() != ScummHost::Movie) { for (int i = 0; i < 4; ++i) c[i] = {c[i].x * .3f, c[i].y * .3f - .1f, -.55f}; return; } if (host.video() && host.video() != ScummHost::Page) for (int i = 0; i < 4; ++i) c[i] = {c[i].x * 1.8f, c[i].y * 1.8f, -2.7f}; }

    // Nothing on the panel (a scene, a page of its own): it is not there, and does not stand in the way of the pointer.
    std::vector<float> gpu; bool blank = false; Uint32 leftSince = 0;
    void looked() {
        blank = false; if (!room() || pointerGame() || !cur->snap->verbs.empty()) return;
        for (std::size_t i = (std::size_t)std::ceil(split() * scr->h) * scr->w; i < scr->rgba.size(); ++i) if (scr->rgba[i] & 0xFFFFFF) return;
        blank = true;
    }
    void update() {
        if (auto f = host.screen(); f && f != scr) { scr = f; r.setScreen(*f); looked(); }
        auto b = build.latest(); if (b == cur) return;
        cur = b; seenMesh = nullptr; if (!cur) return;
        const RoomScene &s = cur->scene;
        if (upRoom != s.room || upGeo != s.geometry) r.setRoom(s, true); else if (upTex != s.texture) r.setRoom(s, false);
        upRoom = s.room; upGeo = s.geometry; upTex = s.texture;
        if ((s.p.bend > 0 || s.deep || s.window > 0) && (aroundAge++ % 20 == 0 || aroundRoom != s.geometry)) { r.setAround(s, cur->snap->picture, cur->snap->palette, cur->snap->camLeft, movie() ? cur->snap->viewW : 0); aroundRoom = s.geometry; }
        for (int i = 0; i < 3; ++i) if (cur->board[i] && cur->board[i] != upBoard[i]) { upBoard[i] = cur->board[i]; r.setBoard(i, *upBoard[i]); }
        r.setActors(s.actors); r.setVeils(s.veils); r.setText(s.text); r.setPalette(cur->snap->palette, cur->snap->fade);
        if (adjusting) r.setGlow(drawing ? line.glow(s) : depthGlow(s, holds ? grabbed : thing)); else if (const Glow g = outline(s, *cur->snap, cur->snap->onObject, cur->snap->onActor); !g.px.empty() || big < .1f) { r.setGlow(g); edged = std::count_if(g.px.begin(), g.px.end(), [](auto p) { return p != 0; }); }
    }
    static bool onQuad(const V3 c[4], V3 o, V3 d, float &u, float &v, float &t) {
        const V3 ex = c[1] - c[0], ey = c[2] - c[0], n = cross(ex, ey); const float k = dot(n, d); if (std::fabs(k) < 1e-6f) return false;
        t = dot(n, c[0] - o) / k; if (t <= 0) return false; const V3 q = o + d * t - c[0]; u = dot(q, ex) / dot(ex, ex); v = dot(q, ey) / dot(ey, ey); return u >= 0 && u < 1 && v >= 0 && v < 1;
    }
    void point(V3 o, V3 d) {
        aimPos = o; aimDir = d; hit = {}; seenMesh = nullptr; aiming = true; if (!scr) return;
        const V3 lo = local(o), ld = onward(d), po = turn(-pyaw, tilt(o - shift, -pitch) - home), pd = turn(-pyaw, tilt(d, -pitch)); V3 c[4]; float u, v, t;
        if (!room()) { flatScreen(c); if (onQuad(c, po, pd, u, v, t)) hit = {true, o + d * t, (int)(u * scr->w), (int)(v * scr->h)}; return; }
        if (pointerGame() && cur->snap->page == RoomSnapshot::Badge) {
            if (!badge) { badge = true; bAt = o + unit(d) * (table ? .44f : 1.05f); const V3 f = unit(bAt - head); bRight = unit(cross(f, {0, 1, 0})); bUp = cross(bRight, f); bOver = 0; xr.buzz(hand); }    // it appears where the hand points
            const V3 n = cross(bRight, bUp); const float k = dot(n, d); if (std::fabs(k) < 1e-4f) return; const float t_ = dot(n, bAt - o) / k; if (t_ <= 0) return; const V3 q = o + d * t_ - bAt;
            hit = {true, o + d * t_, std::clamp(cur->snap->badge.x + (int)std::lround(dot(q, bRight) / kb()), 0, (int)vw() - 1), std::clamp(cur->snap->badge.y - (int)std::lround(dot(q, bUp) / kb()), 0, (int)vh() - 1), true, -1};
            if (cur->snap->act != bOver) { bOver = cur->snap->act; if (bOver) xr.buzz(hand); } return;
        }
        badge = false;
        if (pointerGame() && cur->snap->page == RoomSnapshot::Box) {      // the box lies over everything; beside it: the picture that closes it
            boxSheet(c); const bool in = onQuad(c, po, pd, u, v, t) && (!cur->snap->strip || v * vh() < cur->snap->strip); if (!in) { u = (cur->snap->shut.x + .5f) / vw(); v = (cur->snap->shut.y + .5f) / vh(); if (t <= 0 || !std::isfinite(t)) t = 1.2f; }
            hit = {true, o + d * t, (int)(u * vw()), (int)(v * vh()), true, in ? -1 : -2}; return;
        }
        if (windows()) {
            windowSheet(c); if (onQuad(c, po, pd, u, v, t)) { const int x = (int)(u * vw()), y = (int)(v * vh()); for (auto &p : cur->snap->ui) if (!p.idle && (p.on(x, y) || (p.w * p.h < vw() * vh() / 2 && x >= p.x && y >= p.y && x < p.x + p.w && y < p.y + p.h))) { hit = {true, o + d * t, x, y, true, -1}; return; } }
        }
        if (pointerGame() && split() < .99f) {
            panel(c); if (onQuad(c, po, pd, u, v, t)) {
                hit = {true, o + d * t, (int)(u * vw()), (int)((split() + v * (1 - split())) * vh()), true, -1};
                if (cur->snap->page == RoomSnapshot::NoPage) { hit.gx = lastX; hit.gy = lastY; for (int i = 0; i < (int)cur->snap->bar.size(); ++i) if (std::fabs(u * vw() - buttonAt(i)) < 19 * vs()) hit.button = i; }
                return;
            }
        } else if (split() < .99f && !blank) { panel(c); if (onQuad(c, po, pd, u, v, t)) { hit = {true, o + d * t, (int)(u * vw()), (int)((split() + v * (1 - split())) * vh())}; return; } }
        const RoomScene &s = cur->scene; const float k = 1 / px();
        const float ro[3] = {lo.x * k + s.p.eyeX, lo.y * k - s.p.horizon, lo.z * k + s.p.dist}, rd[3] = {ld.x, ld.y, ld.z}; float col, row, reach = 0;
        if (movie()) { const float t_ = (s.p.dist * (1 - s.window) - ro[2]) / std::min(rd[2], -1e-6f), x = (ro[0] + rd[0] * t_ - s.p.eyeX) / s.window - pan; if (rd[2] >= 0 || std::fabs(x) > cur->snap->viewW * .5f) return; }      // beside the screen
        if (!pick(s, ro, rd, col, row, &reach, &seenMesh)) return; seenX = col; seenY = row;
        hit = {true, o + d * (reach * px()), std::clamp((int)std::floor(col), 0, s.w - 1) - cur->snap->camLeft, std::clamp((int)std::floor(row), 0, s.h - 1) + cur->snap->viewTop};
    }
    // Moving = shifting the room the other way. `anchor` is the point the room was drawn from, `home` the player's own place.
    // World size: hold Y (bigger) or X (smaller). It stops at life-size, where the hero is as tall as a person, and at the size it had
    // at first; press again to go on. A short tap of X skips a line of speech, but not in a scene; a short tap of Y skips the scene. What you see from where you are stays in place; how near it feels changes.
    static constexpr float kNormal = 2.0f; static constexpr float kTap = .3f; bool lifeSize = false, stopped = false; int sizing = 0; float held = 0; Uint32 sizedAt = 0; V3 leftHand; std::string sizeFile; int tallRoom = -1; float tall = 0, lastTall = 0;
    float lifeMetres() const { const float t = tall > 0 ? tall : lastTall; return t > 0 && cur ? std::clamp(1.75f / t * cur->scene.p.dist, 1.f, 20.f) : 0; }
    void resize(float m) { m = std::clamp(m, .6f, 20.f); anchor = home - (home - anchor) * (m / metres); metres = m; }
    void measure() {                                     // the hero's height in the room's own units, the tallest seen in this room
        if (!cur) return; if (tallRoom != cur->snap->room) { tallRoom = cur->snap->room; if (tall > 0) lastTall = tall; tall = 0; }
        const auto &a = cur->snap->actors; for (std::size_t i = 0; i < a.size() && i < cur->scene.actors.size(); ++i) if (a[i].id == cur->snap->ego && cur->scene.actors[i].id == a[i].id && !cur->scene.flat && a[i].by > 0) tall = std::max(tall, a[i].bh * cur->scene.actors[i].t);
        if (lifeSize && !sizing && !table) if (const float m = lifeMetres(); m > 0 && std::fabs(m / metres - 1) > .01f) resize(metres * std::pow(m / metres, .06f));    // rooms are drawn at different scales: glide
    }
    void sizeButtons(bool x, bool y, float dt) {
        const int way = (int)y - (int)x;
        if (sizing && way != sizing) {                   // let go
            if (held < kTap && sizing > 0) { if (scene) { host.key(Key::Escape); ++skips; sceneSince = videoSince = 0; scene = false; xr.buzz(0); } }
            else if (held < kTap) { if (sizing < 0 && cur && !cur->snap->skippable && (!cur->scene.text.empty() || (cur->snap->deep && cur->snap->talker))) { host.key(Key::Period); ++taps; } }
            else if (!table) saveSize();
            sizing = 0; stopped = false; return;
        }
        if (!way) return;
        if (!sizing) { sizing = way; held = 0; }
        held += dt; if (held < kTap || stopped || !room()) return;
        if (table) { grown = std::clamp(grown * std::exp(way * .8f * dt), .3f, 8.f); const V3 p0 = world({0, 0, -metres}); metres = tableMetres(); anchor = p0 - turn(yaw, V3{0, 0, -metres}); keep(); return; }      // around its middle
        sizedAt = SDL_GetTicks(); const float l = lifeMetres(), a = metres, b = std::clamp(a * std::exp(way * .8f * dt), .6f, 20.f);
        auto passes = [&](float m) { return m > 0 && (way > 0 ? a < m * .999f && b >= m * .999f : a > m * 1.001f && b <= m * 1.001f); };      // a step that ends just short of it counts, or the next one would begin there and run on
        if (passes(kNormal)) { lifeSize = false; resize(kNormal); stopped = true; } else if (passes(l)) { lifeSize = true; resize(l); stopped = true; } else { lifeSize = false; resize(b); }
        if (stopped) xr.buzz(0);
    }
    // The room as a little model right in front of the player, within reach of the hands. `put` is where the player has moved it to.
    bool table = false; V3 put; float grown = 1, slide = 0, normal = kNormal; bool roundWas = true;
    float tableMetres() const { return (cur->scene.deep ? .85f : .75f) * grown * cur->scene.p.dist / vw(); }
    V3 tablePlace() const { const Perspective &p = cur->scene.p; const float far_ = cur->scene.deep ? .82f : .58f; return V3{-slide * px(), -.38f + (cur->snap->h - p.horizon) * px() / grown, metres - far_} + put; }      // its lower edge above the panel; what the game shows in the middle
    void set() { if (!table || !cur) return; metres = tableMetres(); anchor = home + turn(front, tablePlace()); }
    void keep() { if (!table || !cur) return; put = {}; put = turn(-front, anchor - home) - tablePlace(); }      // the player has moved it: remember where
    void setTable(bool on) {
        if (on == table) return; if (on) { normal = lifeSize ? kNormal : metres; roundWas = build.surround(); build.surround(false); lifeSize = false; } else { metres = normal; build.surround(roundWas); }
        table = on; put = {}; grown = 1; stopped = false; sizing = 0; if (cur) { anchor = home; level(); aim(); if (table) { slide = centre(); set(); } } saveView();
    }
    void glide() {                                       // the game's camera moves along a wide room: so does the model, slowly
        if (!table || !cur || !room() || grabbing) return; const float want = centre(); if (std::fabs(want - slide) < .5f) { slide = want; } else slide += (want - slide) * .06f; set();
    }
    // The real room around the game.
    bool around = false; std::string viewFile;
    void setReal(bool on) { around = on && xr.see(true); if (!around) xr.see(false); saveView(); }
    void saveView() const { if (viewFile.empty()) return; std::ofstream f(viewFile); if (movieLook) f << "movie\n"; if (table) f << "table\n"; if (around) f << "real\n"; }
    void loadView() { std::ifstream f(viewFile); bool t = false, q = false; for (std::string w; f >> w;) { if (w == "movie") movieLook = true; t |= w == "table"; q |= w == "real"; } if (t) setTable(true); if (q) setReal(true); }

    // Hands: what they do this moment. The hand that does not point grabs the room with its grip; bare hands with two pinches, or one beside the room.
    HandIn in[2]; BareHand bare[2]; bool touch = false, poking = false, armed = false, wasThing = false, wasGrab[2]{}, grabbing = false, both = false; V3 grab[2];
    V3 wtip(int h) const { return tilted(in[h].bare ? (in[h].joint[XR_HAND_JOINT_INDEX_TIP_EXT] + in[h].joint[XR_HAND_JOINT_THUMB_TIP_EXT]) * .5f : in[h].tip); }
    void hands(XrTime time) {
        const V3 h0 = tilt(head - shift, -pitch);         // the head in tracked space
        for (int h = 0; h < 2; ++h) {
            HandIn &i = in[h]; i = {}; XrSpaceLocation l{XR_TYPE_SPACE_LOCATION}; const bool held = xr.held(h); xr.LocateSpace(xr.aimSpace[h], xr.space, time, &l);
            if (held && l.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT && l.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) { i.on = true; i.o = pos(l.pose); i.d = i.poke = rot(l.pose.orientation, {0, 0, -1}); i.tip = i.o + i.d * .04f; }
            i.trig = xr.value(xr.trigger, h); i.grip = xr.value(xr.grip, h); if (held || !xr.hasHands) { bare[h].lost(); continue; }
            XrHandJointLocationEXT j[XR_HAND_JOINT_COUNT_EXT]; XrHandJointLocationsEXT q{XR_TYPE_HAND_JOINT_LOCATIONS_EXT}; q.jointCount = XR_HAND_JOINT_COUNT_EXT; q.jointLocations = j; XrHandTrackingAimStateFB fb{XR_TYPE_HAND_TRACKING_AIM_STATE_FB}; if (xr.hasAim) q.next = &fb;
            XrHandJointsLocateInfoEXT li{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT, nullptr, xr.space, time}; const bool ok = XR_SUCCEEDED(xr.LocateHandJoints(xr.tracker[h], &li, &q)) && q.isActive && j[XR_HAND_JOINT_INDEX_TIP_EXT].locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT && j[XR_HAND_JOINT_PALM_EXT].locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
            if (ok) bare[h].read(i, j, xr.hasAim ? &fb : nullptr, h0, axis, !h, SDL_GetTicks()); else bare[h].lost();
        }
    }
    // Mouse and keyboard (Windows). Whoever moves the mouse points with it; pulling a trigger gives the laser back. A broken controller may
    // report anything, and hands on a mouse look like pinches: they do not count while the mouse is in use.
    Mouse mouse; bool padWas[2]{}, padUsed = false;       // padUsed: somebody plays with controllers, the mouse is only taken by a click
    V3 headIn() const { return tilt(head - shift, -pitch); }
    V3 gaze() const { return rot(gazeQ, {0, 0, -1}); }
    void mouseHand() {
        for (int h = 0; h < 2; ++h) {
            const bool p = in[h].on && (in[h].trig > .55f || in[h].grip > .6f), began = p && !padWas[h]; padWas[h] = p; padUsed |= began && !mouse.on && !in[h].bare; const Uint32 idle = SDL_GetTicks() - mouse.at;
            if (began && mouse.on && (in[h].bare ? idle > 5000 && in[h].tip.y > headIn().y - .35f : idle > 2000)) { mouse.on = false; mouse.dropClicks(); }
        }
        xr.quiet = mouse.on; if (!mouse.on) { mouse.dx = mouse.dy = 0; return; }
        if (!in[1].mouse && !mouseWas) for (int h = 0; h < 2; ++h) if (wasTrig[h] || wasGrip[h]) { if (wasTrig[h] && !wheel.pressed) host.mouseButton(false, false); if (wasGrip[h]) host.mouseButton(true, false); wasTrig[h] = wasGrip[h] = false; wheel = {}; }
        mouse.next(); mouse.move(yawOf(gaze()), pitchOf(gaze())); for (auto &b : bare) b.lost(); in[0] = {}; HandIn &i = in[1] = {}; hand = 1; i.on = i.mouse = true; i.o = i.tip = headIn();
        i.d = i.poke = {-std::sin(mouse.yaw) * std::cos(mouse.pitch), std::sin(mouse.pitch), -std::cos(mouse.yaw) * std::cos(mouse.pitch)}; i.trig = mouse.left; i.grip = mouse.right;
    }
    bool mouseWas = false;
    void mouseUsed() { mouse.used(yawOf(gaze()), pitchOf(gaze())); }
#ifndef __ANDROID__
    // The desktop's number keys: walk, look, pick up, talk, use, what the pointer holds, Max, the box.
    void choose(int n) {
        if (!room()) return; const auto &s = *cur->snap;
        if (loom()) { if (s.inputOn) host.key(Key::Letter, "qwertyui"[n]); return; }
        if (!pointerGame()) return;
        if (s.game == "ft") { if (n < 5 && s.inputOn && s.page != RoomSnapshot::Answers) host.key(Key::Letter, "pketi"[n]); return; }
        if (s.game == "comi") { if ((n < 4 || n == 7) && s.inputOn && s.page != RoomSnapshot::Answers) host.key(Key::Letter, n == 7 ? 'i' : "euti"[n]); return; }
        if (s.page == RoomSnapshot::Box) { if (n == 7 && steps.empty()) { steps = {{Step::Move, s.shut.x, s.shut.y}, {s.shutRight ? Step::Right : Step::Click, 0, 0}}; if (s.shutEdge) steps.pop_back(); } return; }
        if (s.page != RoomSnapshot::NoPage) return;
        int id = n == 5 ? ActItem : n == 6 ? ActMax : n == 7 ? ActBox : n + ActWalk; if (s.where && (n == 2 || n == 6)) { const bool qfg = s.game == "qfg1vga"; id = n == 2 ? qfg ? ActDeeds : ActSmell : qfg ? ActMagic : ActTaste; }
        for (auto &b : s.bar) if (b.id == id) { if (id == ActBox) openBox(); else host.act(id); return; }
    }
#endif
    void tell(const std::string &s) { note = s; saidAt = SDL_GetTicks(); }
    void undo() { locked = false; std::string g; int n; tell(depthUndo(g, n) ? cur && g == cur->snap->game && n == cur->scene.room ? "Undone" : "Undone, in another scene" : "Nothing to undo"); }
#ifndef __ANDROID__
    void typed(int k) {
        if (k == SDLK_F7 || (keyboard.open && (k == SDLK_ESCAPE || k == SDLK_TAB))) { toggleKeyboard(); return; }
        if (keyboard.open) {
            if (k == SDLK_BACKSPACE) host.textKey('\b');
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { host.textKey('\r'); toggleKeyboard(); }
            return;
        }
        if (k == SDLK_TAB) { openQuick(headIn() + gaze()); return; }
        if (quick.open && k == SDLK_ESCAPE) { quick.open = false; return; }
        if (k == SDLK_F3) { if (!host.inMenu()) doQuick(kAdjust); return; }
        if (adjusting && room()) switch (k) {
            case SDLK_ESCAPE: if (drawing) { drawing = false; r.setGlow(depthGlow(cur->scene, thing)); wasPull = true; } else adjust(false); return;
            case SDLK_F4: doQuick(kShare); tell(shared.empty() ? "" : shared.substr(shared[0] == '*' || shared[0] == '-')); std::replace(note.begin(), note.end(), '|', ' '); return;
            case SDLK_BACKSPACE: if (!holds && !drawing) undo(); return;
            case SDLK_DELETE: if (thing.ok && !holds && !drawing) { depthReset(thing); locked = false; tell(thing.move.kind == DepthMove::Cut ? "Cut-out taken away" : "As it was"); } return;
            case SDLK_PLUS: case SDLK_KP_PLUS: mouse.notches += 1; return;
            case SDLK_MINUS: case SDLK_KP_MINUS: mouse.notches -= 1; return;
            case SDLK_HOME: case SDLK_F2: case SDLK_F5: break;
            default: return;
        }
        if (fighting() && ((k >= SDLK_1 && k <= SDLK_9) || (k >= SDLK_KP_1 && k <= SDLK_KP_9))) { host.key(Key::Letter, (char)(k >= SDLK_KP_1 ? '1' + (k - SDLK_KP_1) : k)); return; }
        if (k >= SDLK_1 && k <= SDLK_8) { choose(k - SDLK_1); return; }
        switch (k) {
            case SDLK_HOME: doQuick(kRecentre); break;
            case SDLK_ESCAPE: host.key(Key::Escape); break;
            case SDLK_PERIOD: host.key(Key::Period); break;
            case SDLK_SPACE: host.key(Key::Space); break;
            case SDLK_RETURN: host.key(Key::Return); break;
            case SDLK_F5: host.key(Key::F5); break;
            case SDLK_F9: host.key(Key::F9); break;
            case SDLK_F2: toggleLook(); break;
            case SDLK_F6: toggleThings(); break;
            default: break;
        }
    }
    // `mine`: the mouse belongs to the game now, not to Windows.
    void event(const SDL_Event &e, bool mine) {
        switch (e.type) {
            case SDL_MOUSEMOTION: if (mine) { mouse.dx += e.motion.xrel; mouse.dy += e.motion.yrel; mouseUsed(); } break;
            case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: if (!mine) break; mouseUsed(); if (e.button.button == SDL_BUTTON_MIDDLE) { if (e.type == SDL_MOUSEBUTTONDOWN) typed(SDLK_TAB); } else if (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT) mouse.press(e.button.button == SDL_BUTTON_RIGHT, e.type == SDL_MOUSEBUTTONDOWN); break;
            case SDL_MOUSEWHEEL: if (!mine || keyboard.open) break; mouseUsed(); if (adjusting && room()) mouse.notches += e.wheel.y; else mouse.roll = std::clamp(mouse.roll + e.wheel.y * .1f, -.4f, .4f); break;
            case SDL_TEXTINPUT: if (keyboard.open) for (const char *p = e.text.text; *p; ++p) host.textKey(*p); break;
            case SDL_KEYDOWN: if (e.key.keysym.scancode < SDL_NUM_SCANCODES) mouse.key[e.key.keysym.scancode] = !keyboard.open && !(e.key.keysym.mod & (KMOD_ALT | KMOD_CTRL)); if ((!e.key.repeat || (keyboard.open && e.key.keysym.sym == SDLK_BACKSPACE)) && !(e.key.keysym.mod & KMOD_ALT)) typed(e.key.keysym.sym); break;
            case SDL_KEYUP: if (e.key.keysym.scancode < SDL_NUM_SCANCODES) mouse.key[e.key.keysym.scancode] = false; break;
            default: break;
        }
    }
    void gamepad(const Gamepad &pad, float dt) {
        mouse.padAlong = (pad.travel > .1f) - (pad.travel < -.1f);
        mouse.padSide = pad.panX();
        mouse.padUp = pad.panY();
        mouse.padTurn = pad.rightX;
        mouse.padTilt = -pad.rightY;
        if (pad.leftX || pad.leftY || pad.rightX || pad.rightY || mouse.padAlong || mouse.padSide || mouse.padUp ||
            pad.down(SDL_CONTROLLER_BUTTON_A) || pad.down(SDL_CONTROLLER_BUTTON_B) || pad.pressed(SDL_CONTROLLER_BUTTON_START))
            mouseUsed();
        const float speed = 1.5f * dt / Mouse::kSpeed;
        mouse.dx += pad.leftX * speed;
        mouse.dy += pad.leftY * speed;
        if (pad.changed(SDL_CONTROLLER_BUTTON_A)) mouse.press(false, pad.down(SDL_CONTROLLER_BUTTON_A), true);
        if (pad.changed(SDL_CONTROLLER_BUTTON_B)) mouse.press(true, pad.down(SDL_CONTROLLER_BUTTON_B), true);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_LEFTSTICK)) typed(SDLK_F7);
        if (keyboard.open) {
            if (pad.pressed(SDL_CONTROLLER_BUTTON_Y) || pad.pressed(SDL_CONTROLLER_BUTTON_START)) toggleKeyboard();
            return;
        }
        if (pad.pressed(SDL_CONTROLLER_BUTTON_X)) typed(SDLK_PERIOD);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_Y)) typed(SDLK_ESCAPE);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_START)) typed(SDLK_TAB);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_BACK)) typed(SDLK_F5);
        if (pad.pressed(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) typed(SDLK_HOME);
    }
#endif
    // Moves, turns and scales the room with the hands. True: they are busy with it.
    bool grabRoom() {
        bool g[2]; for (int h = 0; h < 2; ++h) g[h] = in[h].on && (in[h].bare ? bare[h].index && !in[h].palm : wasGrab[h] ? in[h].grip > .35f : in[h].grip > .6f);
        const bool bareBoth = in[0].bare && in[1].bare; const int other = 1 - hand; bool now[2]{};
        if (bareBoth) { if (g[0] && g[1] && !wheel.open && (both || !poking)) now[0] = now[1] = true; else if (wasGrab[0] != wasGrab[1]) { const int h = wasGrab[1]; now[h] = g[h]; } else if (!grabbing) for (int h = 0; h < 2; ++h) if (g[h] && h == hand && !hit.on && !quick.over && !wheel.pressed && fresh[h] && room()) now[h] = true; }
        else { now[other] = g[other]; now[hand] = g[hand] && !in[hand].bare && wasGrab[other]; }
        for (int h = 0; h < 2; ++h) fresh[h] = in[h].bare && !g[h] ? true : in[h].trig < .5f && fresh[h];      // a pinch that began on something does not become a grab when it slips off
        if (!room() || quick.open) now[0] = now[1] = false;
        const bool any = now[0] || now[1], two = now[0] && now[1]; const bool same = now[0] == wasGrab[0] && now[1] == wasGrab[1]; V3 p[2]{wtip(0), wtip(1)};
        if (any && !grabbing) { wheel = {}; steps.clear(); xr.buzz(now[0] ? 0 : 1); } if (two) for (auto &b : bare) b.muted = true; if (any && !two && in[now[1]].bare) bare[now[1]].muted = true;
        if (any && same) {
            const V3 mid = two ? (p[0] + p[1]) * .5f : p[now[1]], was = two ? (grab[0] + grab[1]) * .5f : grab[now[1]]; const float gain = table ? 1.f : std::clamp(metres, 1.f, 4.f);
            if (table) anchor = anchor + (mid - was); else walk((mid - was) * -gain);
            if (two) {
                auto len = [](V3 v) { return std::sqrt(dot(v, v)); }; const V3 a = grab[1] - grab[0], b = p[1] - p[0]; const float k = std::clamp(len(b) / std::max(.02f, len(a)), .8f, 1.25f);
                if (table) { const float to = std::clamp(grown * k, .3f, 8.f), q = to / grown; grown = to; metres = tableMetres(); anchor = mid + (anchor - mid) * q; } else { lifeSize = false; resize(metres * k); } sizedAt = SDL_GetTicks();
                if (std::hypot(a.x, a.z) > .08f && std::hypot(b.x, b.z) > .08f) { const float t = std::remainder(std::atan2(-b.z, b.x) - std::atan2(-a.z, a.x), 6.2831853f); yaw += t; front += t; anchor = mid + turn(t, anchor - mid); }
            }
            keep();
        }
        if (!any && grabbing && both && !table) saveSize(); both = any && (two || both);
        for (int h = 0; h < 2; ++h) { wasGrab[h] = now[h]; grab[h] = p[h]; } return grabbing = any;
    }
    bool fresh[2]{};

    // The quick menu: hold the right stick pressed, or turn the left palm to the face and pinch.
    struct Quick { bool open = false, over = false, was = false; V3 c[4], at; int hot = -1; std::vector<std::string> said; Uint32 stick = 0; float u = 0; bool slides = false; } quick;
    VirtualKeyboard keyboard;
    V3 keyboardQuad[4];
    bool keyboardBlocked = false, keyboardDown = false;
    int keyboardDrawn = -2;
    bool keyboardShiftDrawn = false;
    enum { kSkip, kSave, kTable, kNormalSize, kLife, kReal, kLook, kThings, kRecentre, kAdjust, kShare, kDraw, kMovie, kDim, kKeyboard, kButtons }; static_assert(kDim == QuickMenu::kSlider);
    std::vector<std::string> labels() const {
        const bool talk = cur && !scene && (!cur->scene.text.empty() || (cur->snap->deep && cur->snap->talker));
        return {scene ? "Skip|this scene" : talk ? "Skip|this line" : "-Skip|scenes and speech", host.inMenu() ? "-Save, load|leave the game" : "Save, load|leave the game",
            table ? "*Tabletop|a small room to touch" : "Tabletop|a small room to touch", !table && !lifeSize ? "*Normal size" : "Normal size", table || !lifeSize ? "Life-size|as big as you" : "*Life-size|as big as you",
            !xr.canSee() ? "-Your own room|this headset cannot show it" : around ? "*Your own room|is around the game" : "Your own room|around the game", smoothLook ? "Pictures: smooth" : "Pictures: original",
            cur && cur->scene.deep && !host.inMenu() ? (movie() ? "-Edges: framed|always so in Movie" : flatThings ? "Edges: framed|as through a window" : "Edges: open|the room ends where it ends") : flatThings ? "Things: flat|cut-outs without sides" : "Things: solid|with sides, like models", "Recentre|start again from here",
            adjusting ? "*Adjust depth|is on: press to finish" : host.inMenu() || (cur && cur->scene.deep) ? "-Adjust depth|not here" : "Adjust depth|move things nearer or further", shared.empty() ? "Share my changes|write them into a file" : shared,
            host.inMenu() || (cur && cur->scene.deep) ? "-Draw cut-outs|not here" : !adjusting || !tool ? "Draw cut-outs|new ones, and repairs" : tool == 1 ? "*Draw: a new one|press: add to one" : tool == 2 ? "*Draw: add to one|press: rub out" : "*Draw: rub out|press: no more drawing",
            movieLook && !table ? "*Movie: on|a screen with depth: leaning does not change the picture" : "Movie: off|a screen with depth, without gaps behind things when you lean",
            around || table ? std::string("-Blurred edges|") + (around ? "not in your own room" : "not on the tabletop") : "Blurred edges: " + (edgeLight ? std::to_string(edgeLight) + " %" : std::string("black")) + (!build.surround() && !movieLook && !(cur && cur->scene.deep) ? "|off: click the left stick" : "|how bright they are"),
            host.inMenu() ? "-Keyboard|type in a game" : "Keyboard|type names and codes"};
    }
    void openQuick(V3 from) {                             // tracked space: near the hand that asked, facing the player
        if (quick.open) { quick.open = false; return; } const V3 h0 = tilt(head - shift, -pitch); V3 f = from - h0; if (dot(f, f) < .01f) f = {0, 0, -1}; f.y = std::clamp(f.y, -.35f * std::hypot(f.x, f.z), .1f); f = unit(f);
        const V3 mid = h0 + f * .52f, r_ = unit(cross(f, {0, 1, 0})), u = cross(r_, f); const float w = .2f, h = w * QuickMenu::kH / QuickMenu::kW;
        quick.c[0] = mid - r_ * w + u * h; quick.c[1] = mid + r_ * w + u * h; quick.c[2] = mid - r_ * w - u * h; quick.c[3] = mid + r_ * w - u * h; quick.open = true; quick.hot = -1; quick.said.clear(); hintSaid.clear(); shared.clear(); wheel = {}; xr.buzz(hand);
    }
    void toggleKeyboard() {
        if (!keyboard.open && host.inMenu()) return;
        keyboard.toggle();
        keyboardBlocked = true;
        keyboardDown = false;
        if (quick.slides) setEdgeLight(edgeLight, true);
        quick.open = quick.over = quick.slides = quickTrig = hold = false;
        hintSaid.clear();
        if (!keyboard.open) return;

        if (holds) letGo();
        drawing = armed = poking = false;
        for (int h = 0; h < 2; ++h) {
            if (wasTrig[h] && !wheel.pressed) host.mouseButton(false, false);
            if (wasGrip[h]) host.mouseButton(true, false);
            wasTrig[h] = wasGrip[h] = false;
        }
        wheel = {};
        steps.clear();
        keyboardDrawn = -2;
        V3 f = gaze();
        f.y = std::clamp(f.y, -.4f, .25f) - .30f;
        f = unit(f);
        const V3 middle = headIn() + f * .72f, side = unit(cross(f, {0, 1, 0})), up = cross(side, f);
        const V3 wide = side * .34f, high = up * (.34f * VirtualKeyboard::height / VirtualKeyboard::width);
        keyboardQuad[0] = middle - wide + high;
        keyboardQuad[1] = middle + wide + high;
        keyboardQuad[2] = middle - wide - high;
        keyboardQuad[3] = middle + wide - high;
    }
    void showKeyboard() {
        if (!keyboard.open || (keyboard.hot == keyboardDrawn && keyboard.shift == keyboardShiftDrawn)) return;
        ScreenFrame frame;
        keyboard.draw(frame);
        r.setPlate(frame);
        keyboardDrawn = keyboard.hot;
        keyboardShiftDrawn = keyboard.shift;
    }
    void showQuick() { if (!quick.open) return; auto l = labels(); l.push_back(std::to_string(quick.hot)); if (l == quick.said) return; quick.said = l; l.pop_back(); ScreenFrame f; QuickMenu::draw(f, l, quick.hot, edgeLight); r.setPlate(f); }
    void doQuick(int i) {
        const auto l = labels(); if (i < 0 || i >= (int)l.size() || l[i][0] == '-') return; xr.buzz(hand);
        switch (i) {
            case kKeyboard: toggleKeyboard(); return;
            case kSkip: if (scene) { host.key(Key::Escape); ++skips; sceneSince = videoSince = 0; scene = false; } else { host.key(Key::Period); ++taps; } return;
            case kSave: quick.open = false; host.key(Key::F5); return;
            case kTable: setTable(!table); return;
            case kMovie: if (table) { setTable(false); movieLook = false; } quick.open = false; setMovie(!movieLook); return;
            case kNormalSize: setTable(false); lifeSize = false; metres = kNormal; if (cur) { anchor = home; aim(); } saveSize(); return;
            case kLife: setTable(false); if (const float m = lifeMetres(); m > 0) { resize(m); anchor = home; aim(); } lifeSize = true; saveSize(); return;
            case kReal: setReal(!around); return;
            case kLook: toggleLook(); return;
            case kThings: toggleThings(); return;
            case kRecentre: quick.open = false; put = {}; grown = 1; placed = false; return;
            case kAdjust: adjust(!adjusting); quick.open = false; return;
            case kShare: { const DepthPack p = depthShare(); shared = p.rooms ? "*" + std::to_string(p.rooms) + (p.rooms == 1 ? " scene" : " scenes") + " written|my-rooms/share: see README" : "-Nothing to share|nothing changed yet"; return; }
            case kDraw: if (!adjusting) { adjust(true); tool = 1; } else tool = (tool + 1) % 4; hintSaid.clear(); return;
        }
    }
    // Adjusting depths. Hold the trigger on a thing and move the hand along the laser, or use B / A meanwhile; the grip takes a step back. The game gets nothing.
    bool adjusting = false, holds = false, wasPull = false, wasUndo = false; DepthThing thing, grabbed; const Mesh *seenMesh = nullptr; float seenX = 0, seenY = 0, wantT = 1, setT = 1; V3 handWas; Uint32 setAt = 0, saidAt = 0; std::string note, hintSaid, shared; V3 hintC[4];
    void adjust(bool on) {
        if (holds) letGo(); adjusting = on; thing = {}; tool = 0; drawing = locked = false; note.clear(); hintSaid.clear(); wasPull = wasUndo = true; if (cur) r.setGlow({}); if (!on) return;
        const V3 h0 = tilt(head - shift, -pitch); V3 f = rot(gazeQ, {0, 0, -1}); f.y = 0; f = dot(f, f) < .01f ? V3{0, 0, -1} : unit(f); const V3 mid = h0 + f * .8f + V3{0, -.36f, 0}, X = unit(cross(f, {0, 1, 0})), Y = unit(cross(X, unit(mid - h0))); const float w = .36f, h = w * 170 / 1280;
        hintC[0] = mid - X * w + Y * h; hintC[1] = mid + X * w + Y * h; hintC[2] = mid - X * w - Y * h; hintC[3] = mid + X * w - Y * h;
    }
    void letGo() { if (holds) { if (std::fabs(wantT - setT) > .0005f) depthSet(grabbed, wantT); depthSave(); } holds = false; }
    // Drawing cut-outs: hold the trigger and draw around something with the laser.
    int tool = 0; bool drawing = false, locked = false; Line line; DepthThing from, chosen; DepthMove lock; float lockX = 0, lockY = 0; unsigned lockRev = 0;
    bool spot(float &c, float &w) const {                 // the pixel under the laser, also where it has left the picture
        if (inRoom(hit) && seenMesh) { c = seenX; w = seenY; return true; } if (!aiming || hit.on) return false; const V3 lo = local(aimPos), ld = onward(aimDir); const RoomScene &s = cur->scene; const float k = 1 / px(), o[3] = {s.p.eyeX + lo.x * k, -s.p.horizon + lo.y * k, s.p.dist + lo.z * k}, d[3] = {ld.x, ld.y, ld.z}; return besidePixel(s.p, o, d, c, w);
    }
    bool draws(bool pull, bool start) {                   // true: this hand is busy drawing
        const RoomScene &s = cur->scene; float c, w;
        if (drawing && (s.room != from.room || cur->snap->game != from.game)) drawing = false;
        if (!drawing && start && tool && spot(c, w)) {
            if (s.deep) { note = "This game brings its own depth"; saidAt = SDL_GetTicks(); return true; }
            if (tool > 1 && (!thing.ok || thing.wall)) thing = depthUnder(s, cur->snap->game, c, w, chosen.ok ? &chosen.move : nullptr);
            if (tool > 1 && (!thing.ok || thing.wall)) { note = "Start the line on the cut-out you want to change"; saidAt = SDL_GetTicks(); return true; }
            from = thing; from.game = cur->snap->game; from.room = s.room; line = {}; drawing = true; locked = false; note.clear(); xr.buzz(hand);
        }
        if (!drawing) return false;
        if (pull) { if (spot(c, w) && line.add(c, w, s)) r.setGlow(line.glow(s)); return true; }
        drawing = false; std::string why; const Draw how = tool == 2 ? Draw::Add : tool == 3 ? Draw::Rub : Draw::New;
        if (depthDraw(s, cur->snap->game, line, how, from, lock, why)) { locked = true; chosen = {}; chosen.ok = true; chosen.move = lock; lockX = (float)line.q.back().x; lockY = (float)line.q.back().y; lockRev = 0; thing = {}; note = tool == 1 ? mouse.on ? "Cut out. Turn the wheel to move it" : "Cut out. Now hold the trigger to move it" : tool == 2 ? "Added" : "Rubbed out"; if (tool == 1) tool = 0; } else { note = why; r.setGlow(depthGlow(s, thing)); }
        saidAt = SDL_GetTicks(); xr.buzz(hand); return true;
    }
    void adjusts(float trig, float grip, int way, float dt) {
        if (!room() || cur->scene.deep || cur->scene.room != grabbed.room || cur->snap->game != grabbed.game) { if (holds) letGo(); }
        if (!room()) { thing = {}; drawing = locked = false; return; }
        const bool pull = wasPull ? trig > .35f : trig > .55f, back = wasUndo ? grip > .35f : grip > .6f; const V3 at = in[hand].tip;
        if (locked && !holds && !drawing) {               // the new one stays chosen while the laser is near the end of its line
            float c, w; if (!spot(c, w) || std::hypot(c - lockX, w - lockY) > cur->scene.h / 10.f) locked = false; else if (lockRev != cur->scene.moved || !thing.ok) { lockRev = cur->scene.moved; DepthThing k = depthFind(cur->scene, cur->snap->game, lock); if (k.ok) { thing = std::move(k); r.setGlow(depthGlow(cur->scene, thing)); } else if (cur->scene.moved == depthRevision()) locked = false; }
        }
        if (!holds && draws(pull, pull && !wasPull)) { wasPull = pull; wasUndo = back; if (!note.empty() && SDL_GetTicks() - saidAt > 3000) note.clear(); return; }
        if (!holds && !locked) { DepthThing k = inRoom(hit) ? depthThing(cur->scene, cur->snap->game, seenMesh, seenX, seenY) : DepthThing{}; if (!k.same(thing)) { if (k.ok && !in[hand].bare) xr.buzz(hand); r.setGlow(depthGlow(cur->scene, k)); } thing = std::move(k); }
        if (pull && !wasPull && !holds && !tool) { if (thing.ok) { holds = true; grabbed = chosen = thing; depthBegin(grabbed); wantT = setT = grabbed.t; handWas = at; note.clear(); xr.buzz(hand); } else if (inRoom(hit)) { note = cur->scene.deep ? "This game brings its own depth" : "This is part of the background: it cannot move"; saidAt = SDL_GetTicks(); } }
        else if (holds && !pull) letGo();
        if (holds) {
            const float go = in[hand].mouse ? std::log(1.04f) * mouse.notches / 3 : dot(at - handWas, unit(in[hand].d)); mouse.notches = 0; handWas = at; float to = wantT * std::exp(go * 3 + way * .7f * dt); if (grabbed.stuck) to = std::min(to, grabbed.t); to = std::clamp(to, grabbed.wall ? 1.f : .35f, 6.f);
            wantT = to; if (std::fabs(wantT - setT) > .004f * setT && SDL_GetTicks() - setAt > 60) { depthSet(grabbed, wantT); setT = wantT; setAt = SDL_GetTicks(); }
        } else if (back && !wasUndo) { undo(); xr.buzz(hand); }
        else if (mouse.notches && thing.ok && !drawing) { depthBegin(thing); if (!depthSet(thing, thing.t * std::pow(1.04f, mouse.notches))) tell(mouse.notches > 0 ? "No further: it touches what is behind it" : "No nearer"); depthSave(); }
        mouse.notches = 0;
        wasPull = pull; wasUndo = back; if (!note.empty() && SDL_GetTicks() - saidAt > 3000) note.clear();
    }
    void showHint() {
        if (!adjusting || quick.open || keyboard.open || host.inMenu()) return; char b[160]; const DepthThing &k = holds ? grabbed : thing; std::snprintf(b, sizeof b, "%s: depth %.2f", k.name().c_str(), holds ? wantT : k.t);
        const std::string big = drawing ? tool == 1 ? "Draw all around it" : tool == 2 ? "Add to it: draw around the missing piece" : "Rub out: draw around what does not belong" : !note.empty() ? note : !room() ? "Adjusting depth: not on this screen" : holds || thing.ok ? b : tool ? mouse.on ? "Hold the left button and draw around something" : "Hold the trigger and draw around something" : "Adjusting depth: point at a thing", small = mouse.on ? drawing ? "Let go to finish: the line closes by itself" : tool ? "Left button: draw    Right: undo    Tab: other tools" : "Wheel: move    Right button: undo    Esc: finish" : drawing ? "Let go to finish: the line closes by itself" : tool ? "Trigger: draw    Grip: undo    Quick menu: other tools" : holds ? "Move your hand, or B / A. Let go: saved" : "Hold trigger: move    Grip: undo    Quick menu: finish";
        if (big + small == hintSaid) return; hintSaid = big + small; ScreenFrame f; QuickMenu::hint(f, big, small); r.setPlate(f);
    }
    // One flat thing in tracked space: how far along it, and where.
    static constexpr float kBack = .12f;
    // The hand that points: first what its tip touches, then where its beam goes.
    void look(HandIn &i) {
        quick.over = false; touch = false; aiming = false;
        if (quick.open) {
            const V3 from = i.tip - i.poke * kBack; float u, v, t; bool on = onQuad(quick.c, from, i.poke, u, v, t) && t < kBack + .03f; const float gap = t - kBack; touch = on; if (!on) on = onQuad(quick.c, i.o, i.d, u, v, t);
            if (on) { quick.over = true; quick.at = touch ? from + i.poke * t : i.o + i.d * t; quick.u = u; const int was = quick.hot; quick.hot = quick.slides ? (int)kDim : QuickMenu::hit(u * QuickMenu::kW, v * QuickMenu::kH, kButtons); if (quick.hot != was && quick.hot >= 0) xr.buzz(hand); } else quick.hot = -1;
            poked(i, touch, gap, true); if (on) { aimPos = tilted(i.o); aimDir = tilt(i.d, pitch); hit = {}; return; }
        }
        if (!i.mouse && !wheel.open && !(room() && cur->snap->page == RoomSnapshot::Badge)) {
            const V3 d = tilt(i.poke, pitch), o = tilted(i.tip) - d * kBack; point(o, d); const V3 way = hit.at - o; const float gap = std::sqrt(dot(way, way)) - kBack;
            if (hit.on && hit.button != -2 && gap < (touchWas ? .045f : .028f)) { touch = true; const bool flat = !inRoom(hit); if (!quick.open) poked(i, flat && (i.bare || table), gap, flat); }
        }
        if (!touch) { point(tilted(i.o), tilt(i.d, pitch)); if (!quick.open) poked(i, false, 1, false); }
        touchWas = touch;
    }
    bool touchWas = false;
    // Pushing a flat button with the tip, like a real one: it goes down as the tip passes through.
    void poked(HandIn &i, bool on, float gap, bool flat) {
        if (!on || !flat) { armed = poking = false; return; } if (gap > .008f) armed = true; if (armed && gap < 0) { poking = true; armed = false; } else if (gap > .012f) poking = false; if (poking) i.trig = 1;
    }
    int taps = 0; XrQuaternionf gazeQ{0, 0, 0, 1};
    void saveSize() const { if (!sizeFile.empty()) { std::ofstream f(sizeFile); if (lifeSize) f << "life\n"; else f << metres << "\n"; } }
    void loadSize() { std::ifstream f(sizeFile); std::string w; if (!(f >> w)) return; if (w == "life") lifeSize = true; else if (const float m = (float)std::atof(w.c_str()); m >= .6f && m <= 20) metres = m; }
    float pace() const { return kWalk * std::clamp(metres / kNormal, .5f, 4.f); }                            // a bigger world is crossed at the same pace
    // Speech comes from the speaker's mouth.
    int listenTo = 0;                                     // tests
    void voice(const XrQuaternionf &q) {
        float m[3]; if (!room()) return host.voicePlain(); const RoomScene &s = cur->scene; if (!mouth(s, *cur->snap, listenTo ? listenTo : cur->snap->talker, m)) return;   // not to be seen: stays where it was
        const V3 l = local(head) * (1 / px()), w = world(V3{m[0] - s.p.eyeX, m[1] + s.p.horizon, m[2] - s.p.dist} * px()) - head; const float e[3] = {l.x + s.p.eyeX, l.y - s.p.horizon, l.z + s.p.dist};
        auto ax = [&](V3 v) { return dot(w, tilt(rot(q, v), pitch)); }; host.voiceFrom(ax({1, 0, 0}), ax({0, 1, 0}), ax({0, 0, 1}), loudness(s.p, m, e));
    }
    // Speech must be readable from everywhere. It stays where the game wrote it as long as the player can see it from near the home
    // position; else it comes to the player: towards the speaker, but never far from where the player looks, always equally large.
    bool brought = false; std::uint64_t textOf = ~0ull; float textCol = 0, textRow = 0, bYaw = 0, bPitch = 0; Uint32 textLost = 0, textSeen = 0; static constexpr float kText = 1.5f;
    V3 textAt() const { float d[3]; cur->scene.p.ray(textCol, textRow, d); return world(V3{d[0], d[1], d[2]} * (deep(cur->scene.text[0].t) * px())); }       // where the game wrote it
    static float yawOf(V3 d) { return std::atan2(-d.x, -d.z); }
    static float pitchOf(V3 d) { return std::atan2(d.y, std::hypot(d.x, d.z)); }
    float textAngle(const XrQuaternionf &q, V3 w) const { return std::acos(std::clamp(dot(unit(w - head), tilt(rot(q, {0, 0, -1}), pitch)), -1.f, 1.f)); }
    V3 broughtTo() const { return head + V3{-std::sin(bYaw) * std::cos(bPitch), std::sin(bPitch), -std::cos(bYaw) * std::cos(bPitch)} * kText; }
    void placeText(const XrQuaternionf &q) {
        if (!room() || cur->scene.text.empty() || cur->scene.text[0].v.empty()) { if (SDL_GetTicks() - textSeen > 400) brought = false; textLost = 0; return; }
        textSeen = SDL_GetTicks(); const RoomScene &s = cur->scene;
        if (textOf != cur->snap->frame) {
            textOf = cur->snap->frame; float l = 1e9f, r_ = -1e9f, t = 1e9f, b = -1e9f; for (auto &v : s.text[0].v) { const float p[3] = {v.x, v.y, v.z}; float c, w; roomPixel(s.p, p, c, w); l = std::min(l, c); r_ = std::max(r_, c); t = std::min(t, w); b = std::max(b, w); }
            textCol = (l + r_) / 2; textRow = (t + b) / 2;
        }
        const V3 off = head - anchor, gaze = tilt(rot(q, {0, 0, -1}), pitch); const float gy = yawOf(gaze), gp = pitchOf(gaze); auto turnTo = [](float a, float b) { return std::remainder(a - b, 6.2831853f); };
        const bool fine = movie() || (table || std::sqrt(dot(off, off)) < .15f * metres) && textAngle(q, textAt()) < .7f;
        if (fine) textLost = 0; else if (!textLost) textLost = std::max<Uint32>(SDL_GetTicks(), 1);
        if (movie()) brought = false; if (brought ? false : fine || SDL_GetTicks() - textLost < 150) return;
        // Towards the speaker, a little above the head, within reach of the eyes.
        float m[3], wy = gy, wp = gp + .12f;
        if (mouth(s, *cur->snap, listenTo ? listenTo : cur->snap->talker, m)) { const V3 d = world(V3{m[0] - s.p.eyeX, m[1] + s.p.horizon, m[2] - s.p.dist} * px()) - head; wy = yawOf(d); wp = pitchOf(d) + .2f; }
        wy = gy + std::clamp(turnTo(wy, gy), -.25f, .25f); wp = std::clamp(gp + std::clamp(wp - gp, -.1f, .28f), -1.f, 1.f);
        if (!brought) { brought = true; bYaw = wy; bPitch = wp; return; }
        const float dy = turnTo(wy, bYaw), dp = wp - bPitch; if (std::fabs(dy) > .1f || std::fabs(turnTo(bYaw, gy)) > .35f) bYaw += dy * .07f; if (std::fabs(dp) > .1f) bPitch += dp * .07f;    // calm: small head movements do not move it
    }
    Mat4 textMatrix(const Mat4 &vp) const {
        const Perspective &p = cur->scene.p; const float t = deep(cur->scene.text[0].t), k = .8f * kText / (t * p.dist); float d[3]; p.ray(textCol, textRow, d);
        const float a = bYaw + (p.bend > 0 ? (textCol - p.eyeX) * p.bend : 0), cy = std::cos(a), sy = std::sin(a);
        const V3 o = broughtTo() - turn(a, V3{d[0] * t + p.eyeX, d[1] * t - p.horizon, d[2] * t + p.dist} * k); return mul(vp, {cy * k, 0, -sy * k, 0, 0, k, 0, 0, sy * k, 0, cy * k, 0, o.x, o.y, o.z, 1});
    }
    void walk(V3 step) {
        if (table) { anchor = anchor - step; keep(); return; }
        V3 m = home - anchor + step;
        const bool walls = cur->scene.floor && (cur->scene.sky.empty() || cur->scene.file.indoors); const float reach = walls ? std::min(4.f, std::max(.8f, cur->scene.wallT * .9f)) * metres : 4 * metres, n = std::sqrt(dot(m, m)); if (n > reach) m = m * (reach / n);             // stay inside the sphere
        m.y = std::max(m.y, -(cur->snap->h - cur->scene.p.horizon) * px() * .8f);                                // and above the floor
        if (movie()) { const V3 f = turn(yaw, V3{0, 0, -1}); const float to = dot(m, f), most = .7f * cur->scene.window * metres; if (to > most) m = m - f * (to - most); }      // not through the screen
        anchor = home - m;
    }
    Uint32 sceneSince = 0, videoSince = 0; bool scene = false; int skips = 0, rights = 0; static constexpr Uint32 kScene = 700;   // a press this soon after a scene began was meant for the game
    // Worn sticks drift: only a stick pushed all the way counts (99 % does nothing), only its stronger direction, and one that is
    // already at the end is not believed until it has been seen near its middle.
    static constexpr float kPush = .995f, kTurn = 1.05f; bool believed[2]{};
    XrVector2f pushed(int h) {
        const XrVector2f v = xr.axis(h); const float n = std::hypot(v.x, v.y);
        if (n < .5f) believed[h] = true;
        if (!believed[h] || n < kPush) return {};
        return std::fabs(v.x) >= std::fabs(v.y) ? XrVector2f{std::copysign(1.f, v.x), 0} : XrVector2f{0, std::copysign(1.f, v.y)};
    }
    // Is the pointer on something a click would do something with?
    long long edged = 0; float big = 0; bool onThing() const {
        if (adjusting && room()) return holds || drawing || (hit.on && thing.ok); if (!hit.on || !scr) return false; if (host.inMenu()) return host.menuThing(); if (!room()) return false;
        if (onBadge()) return cur->snap->act != 0;
        if (pointerGame() && hit.over) return hit.button >= 0 || (cur->snap->inputOn && cur->snap->page && pieceUnder(hit));
        if (inRoom(hit)) return cur->snap->inputOn && (cur->snap->onObject || cur->snap->onActor);
        for (auto &b : cur->snap->verbs) if (hit.gx >= b.x && hit.gx < b.x + b.w && hit.gy >= b.y && hit.gy < b.y + b.h) return true;
        return false;
    }
    static constexpr float kWalk = 1.2f;                 // metres per second
    bool quickTrig = false, hold = false;                // the pull that closed the quick menu is not one for the game
    void keyboardInput(XrTime time) {
        hit = {};
        touch = poking = false;
        walkTime = time;
        const bool menu = in[0].menu, stick = xr.button(xr.stickClick, 1);
        const Uint32 now = SDL_GetTicks();
        if (stick && !wasStick) quick.stick = std::max<Uint32>(now, 1);
        const bool close = (menu && !quick.was) || (stick && quick.stick && now - quick.stick > 500) || host.inMenu();
        if (!stick || close) quick.stick = 0;
        quick.was = menu;
        wasStick = stick;
        wasLeft = xr.button(xr.stickClick, 0);
        leftSince = 0;
        wasMenu = xr.button(xr.menu, 0);
        const bool down = in[0].trig > (keyboardDown ? .35f : .55f) || in[1].trig > (keyboardDown ? .35f : .55f);
        const bool grip = in[0].grip > .35f || in[1].grip > .35f;
        if (keyboard.open && close) toggleKeyboard();
        if (!keyboard.open) {
            keyboardBlocked = down || grip || menu;
            keyboardDown = false;
            return;
        }
        const auto &i = in[hand];
        aimPos = tilted(i.o);
        aimDir = tilt(i.d, pitch);
        keyboard.hot = -1;
        float u, v, t;
        if (i.on && onQuad(keyboardQuad, i.o, i.d, u, v, t)) {
            hit.on = true;
            hit.at = tilted(i.o + i.d * t);
            keyboard.hot = keyboard.hit(u * VirtualKeyboard::width, v * VirtualKeyboard::height);
        }
        if (!keyboardBlocked && down && !keyboardDown && keyboard.hot >= 0) {
            keyboard.press(host);
            xr.buzz(hand);
            if (!keyboard.open) keyboardBlocked = true;
        }
        if (!down && !grip) keyboardBlocked = false;
        keyboardDown = down;
    }
    void input(XrTime time) {
        XrActiveActionSet as{xr.set, XR_NULL_PATH}; XrActionsSyncInfo si{XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &as}; if (xr.SyncActions(xr.ses, &si) != XR_SUCCESS) return;
        hands(time); mouseHand(); mouseWas = mouse.on;
        if (keyboard.open || keyboardBlocked) {
            if (!keyboardDown && !keyboardBlocked && in[1 - hand].trig > .55f) hand = 1 - hand;
            if (!in[hand].on && in[1 - hand].on) hand = 1 - hand;
            keyboardInput(time);
            return;
        }
        glide(); for (int h = 0; h < 2; ++h) if (in[h].trig > .5f && !wasTrig[h] && h != hand && !grabbing) hand = h;
        if (!in[hand].on && in[1 - hand].on && !wasTrig[hand]) hand = 1 - hand;
        const bool tracked = in[hand].on; if (tracked) look(in[hand]); else { hit = {}; touch = poking = quick.over = false; }
        if ((table || in[hand].bare) && tracked && !touch && !wheel.pressed && !wasTrig[hand] && !grabbing && in[1 - hand].on && !quick.open) { hand = 1 - hand; look(in[hand]); if (!touch) { hand = 1 - hand; look(in[hand]); } }      // the other one touches something
        {   // the quick menu
            const bool ask = in[0].menu; if (ask && !quick.was) openQuick(in[0].joint[XR_HAND_JOINT_PALM_EXT]); quick.was = ask;
            if (quick.open) { const bool t = in[hand].trig > .55f; if (t && !quickTrig) { if (quick.over && quick.hot == kDim) quick.slides = labels()[kDim][0] != '-' && quick.u * QuickMenu::kW > 605; else if (quick.over) doQuick(quick.hot); else quick.open = false; } quickTrig = t;
                if (quick.slides && t && quick.over) setEdgeLight(QuickMenu::slide(quick.u * QuickMenu::kW), false); if (quick.slides && !t) { quick.slides = false; setEdgeLight(edgeLight, true); } if (quick.open || t) { in[0].trig = in[1].trig = in[0].grip = in[1].grip = 0; hold = t; } }
            else if (quick.slides) { quick.slides = false; setEdgeLight(edgeLight, true); } else if (hold) { if (in[hand].trig < .35f) hold = quickTrig = false; else in[hand].trig = 0; } else quickTrig = false;
        }
        if (keyboard.open) { hit = {}; walkTime = time; return; }
        const int way = std::clamp((int)xr.button(xr.fwd, 1) - (int)xr.button(xr.back, 1) + mouse.along() + mouse.glide(std::clamp((float)((time - walkTime) * 1e-9), 0.f, .05f)), -1, 1); const bool fixing = adjusting && !host.inMenu() && !quick.open && (room() || holds); if (!fixing) drawing = false;
        if (host.inMenu() && adjusting) adjust(false);
        if (fixing) { adjusts(tracked ? in[hand].trig : 0, tracked ? in[hand].grip : 0, way, std::clamp((float)((time - walkTime) * 1e-9), 0.f, .05f)); in[hand].trig = in[hand].grip = 0; if (holds) in[1 - hand].grip = 0; in[1 - hand].trig = 0; }
        const bool grabs = grabRoom(); if (grabs) in[0].trig = in[1].trig = in[0].grip = in[1].grip = 0; float trig[2]{in[0].trig, in[1].trig}, gr[2]{in[0].grip, in[1].grip};
        if (touch && onThing() && !wasThing && !in[hand].bare) xr.buzz(hand); wasThing = touch && onThing();
        // The pointer stays put until the game has taken the click: it clicks where the mouse is when it looks.
        if (called) { const bool on = windows() && hit.on && hit.over && hit.button == -1; if (on) called = 2; else if (called == 2 || !room() || SDL_GetTicks() - calledAt > 6000) called = 0; }
        if (boxAt && (!room() || cur->snap->page != RoomSnapshot::NoPage || SDL_GetTicks() - boxAt > 1200)) boxAt = 0;
        const bool busy = called == 1 || boxAt || fixing || grabs || wheel.pressed || !steps.empty() || (cur && stepFrame && cur->snap->frame >= stepFrame && cur->snap->frame < stepFrame + gap);
        if (hit.on && hit.button == -2 && holding() && cur->snap->shutEdge) { hit.gx = cur->snap->shut.x; hit.gy = cur->snap->shut.y; }
        if (hit.on && cur && cur->snap->strip && cur->snap->page == RoomSnapshot::NoPage) hit.gy = std::max(hit.gy, holding() || cur->snap->game == "sword1" ? cur->snap->strip : 2);      // the bag has its button, the ceiling must not open it
        if (!busy && hit.on && (hit.button != -2 || holding()) && (hit.gx != lastX || hit.gy != lastY)) { host.mouseMove(hit.gx, hit.gy); lastX = hit.gx; lastY = hit.gy; }
        if (in[0].on) leftHand = tilted(in[0].o); else if (mouse.on) leftHand = tilted(headIn() + rot(gazeQ, {0, -.3f, -.7f}));
        measure();
        // Scenes that can be skipped: only a short tap of Y skips them; a pull of the trigger does nothing there.
        if (!cur || !scr || scr->overlay || !cur->snap->skippable) sceneSince = 0; else if (!sceneSince) sceneSince = std::max<Uint32>(SDL_GetTicks(), 1);
        if (host.video() == ScummHost::Movie || host.video() == ScummHost::Page) { if (!videoSince) videoSince = std::max<Uint32>(SDL_GetTicks(), 1); } else videoSince = 0;
        scene = (sceneSince && SDL_GetTicks() - sceneSince > kScene) || (videoSince && SDL_GetTicks() - videoSince > kScene);
        for (int h = 0; h < 2; ++h) {
            const bool t = wasTrig[h] ? trig[h] > .35f : trig[h] > .55f, g = wasGrip[h] ? gr[h] > .35f : gr[h] > .6f;
            if (scene && host.video() != ScummHost::Page && ((t && !wasTrig[h]) || (g && !wasGrip[h]))) { wasTrig[h] = t; wasGrip[h] = g; continue; }
            if (h == hand && fighting()) {                                 // The Last Crusade: digits instead of clicks
                if (cur->snap->fight == RoomSnapshot::Fists) { if (hit.on && ((t && !wasTrig[h]) || (g && !wasGrip[h]))) if (const char k = fightKey(*cur->snap, hit.gx, hit.gy, !(t && !wasTrig[h]))) { host.key(Key::Letter, k); lastKey = k; ++blows; xr.buzz(h); } }
                else { const char k = t ? hit.on ? fightKey(*cur->snap, hit.gx, hit.gy, false) : flown : flown ? '5' : 0; if (k && k != flown) { host.key(Key::Letter, k); lastKey = k; ++blows; } flown = t ? k : 0; }
                wasTrig[h] = t; wasGrip[h] = g; continue;
            }
            if (h == hand && t && !wasTrig[h] && called == 1 && hit.button < 0) { called = 0; wasTrig[h] = t; wasGrip[h] = g; continue; }      // beside the window: puts it away
            if (h == hand && t != wasTrig[h]) {
                if (t && hit.on && steps.empty()) {
                    if (hit.button == -2 && holding()) {} else if (hit.button == -2) { steps = {{Step::Move, cur->snap->shut.x, cur->snap->shut.y}, {cur->snap->shutRight ? Step::Right : Step::Click, 0, 0}}; if (cur->snap->shutEdge) steps.pop_back(); xr.buzz(h); } else
                    if (inRoom(hit) && !actions().empty()) { wheel = {}; wheel.pressed = true; wheel.since = SDL_GetTicks(); wheel.target = hit; }
                    else if (hit.button >= 0) { const int a_ = cur->snap->bar[hit.button].id; if (a_ == ActBox) openBox(); else host.act(a_); xr.buzz(h); }      // a button of the row
                    else { host.mouseButton(false, true); xr.buzz(h); }
                } else if (!t && wheel.open) closeWheel();
                else if (!t && wheel.pressed) { steps = {{Step::Move, wheel.target.gx, wheel.target.gy}, {Step::Click, 0, 0}}; if (cur->snap->twice) steps.push_back({Step::Again, 0, 0}); wheel = {}; xr.buzz(h); }
                else if (!t) { host.mouseButton(false, false); if (room() && cur->snap->twice && steps.empty() && hit.on && hit.gy >= cur->snap->viewTop + cur->snap->h) for (auto &b : cur->snap->verbs) if (b.id >= 101 && b.id <= 106 && hit.gx >= b.x && hit.gx < b.x + b.w && hit.gy >= b.y && hit.gy < b.y + b.h) { steps = {{Step::Again, 0, 0}}; stepFrame = cur->snap->frame + 2; } }      // a thing being carried
            }
            if (h == hand && g && !wasGrip[h] && steps.empty() && hit.on && hit.button == -2 && cur && cur->snap->shutRight) { steps = {{Step::Move, cur->snap->shut.x, cur->snap->shut.y}, {Step::Right, 0, 0}}; ++rights; xr.buzz(h); }     // beside the skull: the grip that opened it closes it
            else if (h == hand && room() && cur->snap->twice) {      // The Last Crusade, Maniac Mansion: the right button skips there; the grip takes a look, or does the usual
                if (g && !wasGrip[h] && !busy && inRoom(hit) && cur->snap->inputOn) for (auto &b : actions()) if (b.id == (cur->snap->game == "maniac" ? cur->snap->usual : 9)) { steps = {{Step::Move, b.x + b.w / 2, b.y + b.h / 2}, {Step::Click, 0, 0}, {Step::Move, hit.gx, hit.gy}, {Step::Click, 0, 0}, {Step::Again, 0, 0}}; ++rights; xr.buzz(h); }
            }
            else if (h == hand && loom()) { if (g && !wasGrip[h] && !busy && inRoom(hit) && !cur->snap->skippable) { steps = {{Step::Move, hit.gx, hit.gy}, {Step::Click, 0, 0}, {Step::Click, 0, 0}}; ++rights; xr.buzz(h); } }
            else if (h == hand && g != wasGrip[h] && !busy && (hit.on || !g) && !(g && cur && cur->snap->skippable)) { host.mouseButton(true, g); rights += g; }
            wasTrig[h] = t; wasGrip[h] = g;
        }
        if (wheel.pressed && !wheel.open && SDL_GetTicks() - wheel.since > kHold) { openWheel(); if (!wheel.open) wheel = {}; }
        if (wheel.open) moveWheel();
        runSteps();
        auto edge = [](bool now, bool &was) { const bool e = now && !was; was = now; return e; };
        if (edge(xr.button(xr.menu, 0), wasMenu)) host.key(Key::F5);
        {   // right stick: a click = start again from here, held = the quick menu
            const bool now = xr.button(xr.stickClick, 1); if (now && !wasStick) quick.stick = std::max<Uint32>(SDL_GetTicks(), 1);
            if (now && quick.stick && SDL_GetTicks() - quick.stick > 500) { openQuick(tilt(head - shift, -pitch) + rot(gazeQ, {0, 0, -1})); quick.stick = 0; } else if (!now && wasStick && quick.stick) { put = {}; grown = 1; placed = false; } wasStick = now;
        }
        {   // left stick: a click = curved or flat room, held = smooth pictures or the original pixels
            const bool now = xr.button(xr.stickClick, 0); if (now && !wasLeft) leftSince = SDL_GetTicks();
            if (now && leftSince && SDL_GetTicks() - leftSince > 600) { toggleLook(); leftSince = 0; } else if (!now && wasLeft && leftSince && !table) build.surround(!build.surround()); wasLeft = now;
        }
        const float dt = std::clamp((float)((time - walkTime) * 1e-9), 0.f, .05f); walkTime = time; { const int k = adjusting ? 0 : mouse.bigger(); sizeButtons(xr.button(xr.a, 0) || k < 0, xr.button(xr.b, 0) || k > 0, dt); if (k && sizing) held = std::max(held, kTap); } const bool may = room() && !wheel.pressed;
        // B / A: along the laser, forwards and backwards. Left stick: sideways, up, down. Right stick: turn and tilt.
        if (way && may && !holds) walk(unit(tracked ? aimDir : tilt(gaze(), pitch)) * (way * pace() * dt));
        XrVector2f L = pushed(0), R = pushed(1); if (!quick.open) { L.x += mouse.side(); L.y += mouse.up(); R.x += mouse.turn(); R.y += mouse.tilt(); }
        if (may && (L.x || L.y)) walk(tilt(axis * L.x + V3{0, L.y, 0}, pitch) * (pace() * dt));
        if (may && R.x) { const float a = R.x * kTurn * dt; const V3 about = table ? world({slide * px(), 0, -metres}) : pivot; yaw += a; front += a; anchor = about + turn(a, anchor - about); keep(); }   // to the right: the room goes left around the player
        if (!R.y) levelled = false; else if (may) tiltBy(R.y * kTurn * dt);
    }
    void eyeView(const XrView &v, int w, int h) {
        glViewport(0, 0, w, h); if (around) glClearColor(0, 0, 0, 0); else if (host.inMenu()) glClearColor(.035f, .035f, .08f, 1); else if (table) glClearColor(.02f, .02f, .035f, 1); else glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (!scr) return; r.light = edgeLight / 100.f;
        const float n = .05f, f = std::max(100.f, 60 * metres); const Mat4 P = frustum(std::tan(v.fov.angleLeft) * n, std::tan(v.fov.angleRight) * n, std::tan(v.fov.angleDown) * n, std::tan(v.fov.angleUp) * n, n, f);
        const V3 e = tilted(pos(v.pose)), X = tilt(rot(v.pose.orientation, {1, 0, 0}), pitch), Y = tilt(rot(v.pose.orientation, {0, 1, 0}), pitch), Z = tilt(rot(v.pose.orientation, {0, 0, 1}), pitch);
        const Mat4 vp = mul(P, {X.x, Y.x, Z.x, 0, X.y, Y.y, Z.y, 0, X.z, Y.z, Z.z, 0, -dot(X, e), -dot(Y, e), -dot(Z, e), 1});
        auto quad = [&](const V3 c[4], float y0, float y1) { float q[4][3]; for (int i = 0; i < 4; ++i) { const V3 k = pworld(c[i]); q[i][0] = k.x; q[i][1] = k.y; q[i][2] = k.z; } r.drawQuad(vp, q, y0, y1); };
        V3 c[4];
        if (!room()) { flatScreen(c); if (!host.inMenu() && !around) { float q[4][3]; for (int i = 0; i < 4; ++i) { const V3 k = pworld(c[i]); q[i][0] = k.x; q[i][1] = k.y; q[i][2] = k.z; } r.drawGlow(vp, q); } quad(c, 0, 1); if (host.inMenu() && !table) nameplate(vp); }
        else {
            const Perspective &p = cur->scene.p; const float k = px(), cy = std::cos(yaw), sy = std::sin(yaw); const V3 o = world(V3{-p.eyeX, p.horizon, -p.dist} * k), back = turn(yaw, slanted({0, 0, 1}, slant())) * k;
            const Mat4 m = mul(vp, {cy * k, 0, -sy * k, 0, 0, k, 0, 0, back.x, back.y, back.z, 0, o.x, o.y, o.z, 1}); const float half = cur->snap->viewW * .5f * .984f, mid = movie() ? p.eyeX + pan : 0;
            { const V3 l = local(e) * (1 / k); const float cam[3] = {l.x + p.eyeX, l.y - p.horizon, l.z + p.dist}; noFrame = table; if (table) r.noFrame(); else movie() ? r.setFrame(cur->scene, cam, !around, mid - half, mid + half) : r.setFrame(cur->scene, cam, !around); }
            if ((p.bend > 0 || cur->scene.deep || cur->scene.window > 0) && !around && !table) { const V3 l = local(e) * (1 / k); const float cam[3] = {l.x + p.eyeX, l.y - p.horizon, l.z + p.dist}; r.drawAround(m, cam); }
            r.low = table && cur->scene.deep ? (p.horizon - cur->snap->h) * 1.1f - p.horizon : -1e9f;      // seen from all sides: what fills holes must not hang below the floor
            if (brought && !cur->scene.text.empty()) { const Mat4 tm = textMatrix(vp); r.draw(m, &tm); } else r.draw(m);
            if (pointerGame()) boards(vp); else if (split() < .99f && !blank) { panel(c); quad(c, split(), 1); }
        }
        if (wheel.open) {
            const float m = .255f / 80 * wheelS;              // metres per screen pixel of a label
            auto box = [&](V3 o, float hw, float hh, float cr, float cg, float cb) { const V3 q[4] = {o - wheel.right * hw + wheel.up * hh, o + wheel.right * hw + wheel.up * hh, o - wheel.right * hw - wheel.up * hh, o + wheel.right * hw - wheel.up * hh}; std::vector<float> t; for (int i : {0, 1, 2, 2, 1, 3}) t.insert(t.end(), {q[i].x, q[i].y, q[i].z}); r.drawSolid(vp, t, cr, cg, cb, 1); };
            for (int i = 0; i < (int)wheel.v.size(); ++i) {
                const auto &b = wheel.v[i]; const V3 o = spot(i); const bool on = i == wheel.pick; const float z = on ? 1.25f : 1, hw = b.w * m * .5f * z, hh = b.h * m * .5f * z, e2 = .006f * wheelS;
                if (pointerGame()) {                     // pictures: solid, on a dark plate
                    const float s_ = m * 1.5f * z, a_ = .036f * 1.5f * z * wheelS; if (on) box(o, a_ + 2 * e2, a_ + 2 * e2, 1, .75f, .2f); box(o, a_ + e2, a_ + e2, .10f, .09f, .16f);
                    const V3 X_ = wheel.right * (s_ * .62f), Y_ = wheel.up * (s_ * .62f), Z_ = unit(cross(wheel.right, wheel.up)) * (s_ * .62f); int k = -1; for (int j = 0; j < (int)cur->snap->bar.size(); ++j) if (cur->snap->bar[j].id == b.id) k = j;
                    if (k >= 0) r.drawBoard(1, mul(vp, {X_.x, X_.y, X_.z, 0, Y_.x, Y_.y, Y_.z, 0, Z_.x, Z_.y, Z_.z, 0, o.x, o.y, o.z, 1}), k); continue;
                }
                if (on) box(o, hw + 2 * e2, hh + 2 * e2, 1, .75f, .2f);
                box(o, hw + e2, hh + e2, .03f, .02f, .05f);
                const V3 q[4] = {o - wheel.right * hw + wheel.up * hh, o + wheel.right * hw + wheel.up * hh, o - wheel.right * hw - wheel.up * hh, o + wheel.right * hw - wheel.up * hh}; float k[4][3]; for (int j = 0; j < 4; ++j) { k[j][0] = q[j].x; k[j][1] = q[j].y; k[j][2] = q[j].z; }
                r.drawQuad(vp, k, b.y / vh(), (b.y + b.h) / vh(), b.x / vw(), (b.x + b.w) / vw(), 1.9f);
            }
        }
        if (quick.open || keyboard.open) { const V3 *plate = keyboard.open ? keyboardQuad : quick.c; float q[4][3]; for (int i = 0; i < 4; ++i) { const V3 k = tilted(plate[i]); q[i][0] = k.x; q[i][1] = k.y; q[i][2] = k.z; } r.drawPlate(vp, q); }
        else if (adjusting && !host.inMenu()) { float q[4][3]; for (int i = 0; i < 4; ++i) { const V3 k = tilted(hintC[i]); q[i][0] = k.x; q[i][1] = k.y; q[i][2] = k.z; } r.drawPlate(vp, q); }
        if (filmed) return;
        // Pointer: a thin beam and a dot where it lands.
        const V3 end = quick.over ? tilted(quick.at) : hit.on ? hit.at : aimPos + aimDir * (table ? .6f : 3); auto ribbon = [&](V3 a, V3 b, float wa, float wb) { const V3 s = unit(cross(b - a, e - a)); const V3 q[4] = {a - s * wa, a + s * wa, b - s * wb, b + s * wb}; std::vector<float> t; for (int i : {0, 1, 2, 2, 1, 3}) t.insert(t.end(), {q[i].x, q[i].y, q[i].z}); return t; };
        if (sizedAt && SDL_GetTicks() - sizedAt < 1200 && cur && !table) {   // over the left hand: a scale with marks at the normal size (blue) and life-size (green)
            const V3 c0 = leftHand + V3{0, .09f, 0}, side = unit(cross(c0 - e, {0, 1, 0})); auto on = [&](float m) { return c0 + side * (.12f * (std::log(m / .6f) / std::log(20 / .6f) * 2 - 1)); };
            const float l = lifeMetres(); const V3 up{0, 1, 0}; r.drawSolid(vp, ribbon(on(.6f), on(20), .0012f, .0012f), .6f, .6f, .7f, 1);
            auto mark = [&](float m, float h, float w, float cr, float cg, float cb) { r.drawSolid(vp, ribbon(on(m) - up * h, on(m) + up * h, w, w), cr, cg, cb, 1); };
            mark(kNormal, .012f, .0018f, .4f, .7f, 1); if (l > 0) mark(l, .012f, .0018f, .3f, 1, .4f); mark(metres, .008f, .004f, lifeSize ? .3f : 1.f, metres == kNormal ? .7f : 1.f, lifeSize ? .4f : 1.f);
        }
        for (auto &h : in) if (h.on && h.bare) {              // a bare hand: thin lines from joint to joint
            std::vector<float> t; for (int f = 0; f < 5; ++f) { const int a = f ? 6 + (f - 1) * 5 : 2, n = f ? 5 : 4; V3 was = tilted(h.joint[XR_HAND_JOINT_WRIST_EXT]); for (int k = 0; k < n; ++k) { const V3 now = tilted(h.joint[a + k]); const auto l = ribbon(was, now, .0035f, k == n - 1 ? .0022f : .0032f); t.insert(t.end(), l.begin(), l.end()); was = now; } } r.drawSolid(vp, t, .55f, .75f, 1, 1);
        }
        if (in[hand].on && dot(aimDir, aimDir) > .5f && (!in[hand].bare || hit.on || quick.over || wheel.open)) {
            if (in[hand].mouse) {} else if (!touch) r.drawSolid(vp, ribbon(tilted(in[hand].o), end, .0015f, .0015f), .9f, .9f, 1, 1); else r.drawSolid(vp, ribbon(tilted(in[hand].tip), end, .002f, .002f), .9f, .9f, 1, 1);
            if (table && !in[hand].bare && !in[hand].mouse) { const V3 p0 = tilted(in[hand].tip); r.drawSolid(vp, ribbon(p0 - Y * .004f, p0 + Y * .004f, .004f, .004f), 1, .8f, .3f, 1); }      // the tip that touches
            const bool shape = !keyboard.open && !quick.over && pointerGame() && cur->snap->cursor.w && !wheel.open && hit.button == -1 && cur->snap->page != RoomSnapshot::Answers;     // the game's own pointer, as a small solid thing
            if (shape) {
                const V3 z_ = unit(e - end); const V3 x_ = unit(cross(Y, z_)), y_ = cross(z_, x_); const float s_ = std::sqrt(dot(end - e, end - e)) * .0050f / vs() * (1 + .25f * big) * (cur->snap->page ? .55f : 1);
                r.drawBoard(2, mul(vp, {x_.x * s_, x_.y * s_, x_.z * s_, 0, y_.x * s_, y_.y * s_, y_.z * s_, 0, z_.x * s_, z_.y * s_, z_.z * s_, 0, end.x, end.y, end.z, 1}));
            } else if (hit.on || quick.over || in[hand].mouse) {          // bigger, green and with a dark edge on things that can be used
                const float far_ = std::sqrt(dot(end - e, end - e)), d = (.006f + .006f * big) * far_, rim = d + .0025f * far_ * big; const bool down = wasTrig[hand];
                if (big > .1f) r.drawSolid(vp, ribbon(end - Y * rim, end + Y * rim, rim, rim), .02f, .05f, .03f, 1);
                r.drawSolid(vp, ribbon(end - Y * d, end + Y * d, d, d), down ? 1.f : .9f - .7f * big, down ? .6f : 1.f, .3f, 1);
            }
        }
    }
    // What the game lays over the room, and the row of buttons.
    void boards(const Mat4 &vp) {
        V3 c[4]; const auto &s = *cur->snap; auto plate = [&](float x0, float x1, float y0, float y1, float top, float back, float cr, float cg, float cb) {
            const V3 n = unit(cross(c[1] - c[0], c[0] - c[2])) * -back; auto P = [&](float x, float y) { return pworld(c[0] + (c[1] - c[0]) * (x / vw()) + (c[2] - c[0]) * ((y - top) / (vh() - top)) + n); };
            const V3 q[4] = {P(x0, y0), P(x1, y0), P(x0, y1), P(x1, y1)}; std::vector<float> t; for (int i : {0, 1, 2, 2, 1, 3}) t.insert(t.end(), {q[i].x, q[i].y, q[i].z}); r.drawSolid(vp, t, cr, cg, cb, 1); };
        if (s.page == RoomSnapshot::Box) { boxSheet(c); r.drawBoard(0, mul(vp, sheet(c, 0, vw() / 2, vh() / 2))); return; }
        if (windows()) { windowSheet(c); r.drawBoard(0, mul(vp, sheet(c, 0, vw() / 2, vh() / 2))); }
        if (s.page == RoomSnapshot::Badge) {
            const float k = kb(); const V3 X = bRight * k, Y = bUp * k, Z = unit(cross(bRight, bUp)) * k, o = bAt + X * (vw() / 2 - s.badge.x) + Y * (s.badge.y - vh() / 2);
            if (badge) r.drawBoard(0, mul(vp, {X.x, X.y, X.z, 0, Y.x, Y.y, Y.z, 0, Z.x, Z.y, Z.z, 0, o.x, o.y, o.z, 1})); return;
        }
        if (split() > .99f) return;
        panel(c); const float top = split() * vh(), z = vs();
        if (s.page == RoomSnapshot::Answers) { r.drawBoard(0, mul(vp, sheet(c, top, vw() / 2, vh() / 2))); return; }
        const int n = (int)s.bar.size(); plate(buttonAt(0) - 24 * z, buttonAt(n - 1) + 24 * z, top - 1, vh() + 1, top, .012f, .07f, .06f, .12f);
        for (int i = 0; i < n; ++i) {
            const bool on = i == hit.button, now = s.bar[i].id == s.act; const float x = buttonAt(i); if (now || on) plate(x - 19 * z, x + 19 * z, top + 1, vh() - 1, top, .008f, now ? .95f : .3f, now ? .62f : .5f, now ? .12f : .75f);
            r.drawBoard(1, mul(vp, sheet(c, top, x, vh() * .93f, on ? 1.12f : .95f)), i);
        }
    }
    // The name in solid letters in front of the menu; the sides are as dark as those of the things in the games.
    void nameplate(const Mat4 &vp) {
        constexpr float b = .0175f, top = .87f, front = -2.0f, back = -2.12f; const float x0 = -(Name::kLetters * 6 - 1) * b / 2; const int n = host.nameLetters();
        struct Face { float shade; int dx, dy; }; const Face faces[] = {{.28f, -1, 0}, {.5f, 1, 0}, {.44f, 0, -1}, {.32f, 0, 1}, {1, 0, 0}};
        for (int part = 0; part < 3; ++part) for (auto &f : faces) {
            std::vector<float> t; auto put = [&](V3 p, V3 q, V3 r_, V3 s) { for (V3 k : {p, q, r_, r_, q, s}) { k = pworld(k); t.insert(t.end(), {k.x, k.y, k.z}); } };
            for (int l = 0; l < std::min(n, Name::kLetters); ++l) if (Name::part(l) == part) for (int y = 0; y < 7; ++y) for (int x = 0; x < 5; ++x) if (Name::on(l, x, y)) {
                const float X = x0 + (l * 6 + x) * b, Y = top - y * b, X1 = X + b, Y1 = Y - b;
                if (!f.dx && !f.dy) put({X, Y, front}, {X1, Y, front}, {X, Y1, front}, {X1, Y1, front});
                else if (Name::on(l, x + f.dx, y + f.dy)) continue;
                else if (f.dx) { const float e = f.dx < 0 ? X : X1; put({e, Y, front}, {e, Y, back}, {e, Y1, front}, {e, Y1, back}); }
                else { const float e = f.dy < 0 ? Y : Y1; put({X, e, front}, {X1, e, front}, {X, e, back}, {X1, e, back}); }
            }
            const auto k = Name::colour(part); if (!t.empty()) r.drawSolid(vp, t, k[0] / 255.f * f.shade, k[1] / 255.f * f.shade, k[2] / 255.f * f.shade, 1, true);
        }
        glDisable(GL_DEPTH_TEST);
    }
    V3 real(const XrPosef &p, V3 w) const {              // tests: a point of the world as this eye sees it, in tracked space. The head alone must never change it
        const V3 d = w - tilted(pos(p)); auto ax = [&](V3 v) { return dot(d, tilt(rot(p.orientation, v), pitch)); }; return pos(p) + rot(p.orientation, {ax({1, 0, 0}), ax({0, 1, 0}), ax({0, 0, 1})});
    }
    // Where the player is. Not before the headset knows its own place; and while the menu is up (or in the first seconds) the player may
    // still be putting it on or sitting down: once the head rests somewhere else, that is the place. In a room the head alone never moves anything.
    V3 rest{}; Uint32 restSince = 0, firstAt = 0; bool wasShelf = false;
    void settle(V3 now, bool tracked) {
        const Uint32 t = SDL_GetTicks(); auto len = [](V3 v) { return std::sqrt(dot(v, v)); }; if (!tracked) { restSince = 0; return; } if (!firstAt) firstAt = std::max<Uint32>(t, 1);
        const bool menu = host.inMenu(), reach = table || in[0].bare || in[1].bare; if (wasShelf && !menu) placed = false; wasShelf = menu;      // a game begins: from where the player is now
        if (xr.recentred) { xr.recentred = false; placed = false; } if (xr.putOn) { xr.putOn = false; if (len(now - home) > .15f) placed = false; }
        if (!restSince || len(now - rest) > .04f) { rest = now; restSince = std::max<Uint32>(t, 1); }
        if (placed && (menu || t - firstAt < 5000) && t - restSince > 400 && len(now - home) > (reach ? .22f : menu ? .12f : .2f)) placed = false;
    }
    XrPosef seen{}; std::vector<float> work;            // milliseconds of every frame
    float clearDots = 0, fullDots = 0;                  // tests: how much of that picture is see-through, and solid
    std::function<void(int, int)> filmed;                // tools: takes the left eye of every frame
    std::string shot;                                    // tests: write the next frame's eyes to <shot>L.png / R.png
    void frame() {
        XrFrameState fs{XR_TYPE_FRAME_STATE}; XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO}; Xr::check(xr.WaitFrame(xr.ses, &wi, &fs), "wait"); XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO}; Xr::check(xr.BeginFrame(xr.ses, &bi), "begin frame"); const auto began = std::chrono::steady_clock::now();
        XrCompositionLayerProjectionView pv[2]; XrCompositionLayerProjection lay{XR_TYPE_COMPOSITION_LAYER_PROJECTION}; bool ok = false;
        update(); r.smooth = smoothLook; r.film = host.video() == ScummHost::Movie;
        if (fs.shouldRender) {
            XrView v[2]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}; XrViewState vs{XR_TYPE_VIEW_STATE}; std::uint32_t n = 0; XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, fs.predictedDisplayTime, xr.space};
            ok = XR_SUCCEEDED(xr.LocateViews(xr.ses, &li, &vs, 2, &n, v)) && (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT || vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_TRACKED_BIT);
            if (ok) {
                settle((pos(v[0].pose) + pos(v[1].pose)) * .5f, vs.viewStateFlags & (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT));
                if (!placed) { level(); home = anchor = (pos(v[0].pose) + pos(v[1].pose)) * .5f; const V3 f = rot(v[0].pose.orientation, {0, 0, -1}); front = std::atan2(-f.x, -f.z); placed = true; lastRoom = -1; }
                face(v[0].pose);
                head = pivot = tilted((pos(v[0].pose) + pos(v[1].pose)) * .5f); { const V3 f = rot(v[0].pose.orientation, {0, 0, -1}); axis = turn(std::atan2(-f.x, -f.z), V3{1, 0, 0}); }
                pans(); input(fs.predictedDisplayTime); showQuick(); showHint(); showKeyboard(); seen = v[0].pose; voice(v[0].pose.orientation); placeText(v[0].pose.orientation); gazeQ = v[0].pose.orientation; big += ((!keyboard.open && onThing() ? 1.f : 0.f) - big) * .3f; r.glow = room() && !keyboard.open && (inRoom(hit) || holds) ? big : 0;
                for (int e = 0; e < 2; ++e) {
                    auto &y = xr.eye[e]; std::uint32_t i = 0; XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO}; Xr::check(xr.AcquireSwapchainImage(y.sc, &ai, &i), "acquire");
                    XrSwapchainImageWaitInfo iw{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, nullptr, XR_INFINITE_DURATION}; Xr::check(xr.WaitSwapchainImage(y.sc, &iw), "wait image");
#ifndef __ANDROID__
                    static unsigned clock_ = 0; const bool timed = std::getenv("RDS_GPU") && !e; if (timed) { if (!clock_) glGenQueries(1, &clock_); glBeginQuery(GL_TIME_ELAPSED, clock_); }
#endif
                    const int ew = int(y.w * detail), eh = int(y.h * detail);
                    glBindFramebuffer(GL_FRAMEBUFFER, y.fine ? y.fine : y.fbo[i]); eyeView(v[e], ew, eh);
                    if (y.fine) { glBindFramebuffer(GL_READ_FRAMEBUFFER, y.fine); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, y.fbo[i]); glBlitFramebuffer(0, 0, ew, eh, 0, 0, ew, eh, GL_COLOR_BUFFER_BIT, GL_NEAREST); glBindFramebuffer(GL_FRAMEBUFFER, y.fbo[i]); }
#ifndef __ANDROID__
                    if (timed) { glEndQuery(GL_TIME_ELAPSED); GLuint64 ns = 0; glGetQueryObjectui64v(clock_, GL_QUERY_RESULT, &ns); gpu.push_back(ns * 1e-6f); }
#endif
                    if (filmed && !e) filmed(ew, eh);
                    if (!shot.empty()) { std::vector<std::uint32_t> p((std::size_t)y.w * y.h), q(p.size()); glReadPixels(0, 0, y.w, y.h, GL_RGBA, GL_UNSIGNED_BYTE, p.data()); { std::size_t c0 = 0, c1 = 0; for (auto k : p) { c0 += k >> 24 == 0; c1 += k >> 24 == 255; } clearDots = (float)c0 / p.size(); fullDots = (float)c1 / p.size(); } for (int k = 0; k < y.h; ++k) std::copy_n(&p[(std::size_t)(y.h - 1 - k) * y.w], y.w, &q[(std::size_t)k * y.w]); stbi_write_png((shot + (e ? "R.png" : "L.png")).c_str(), y.w, y.h, 4, q.data(), y.w * 4); }
#ifdef __ANDROID__
                    const GLenum gone = GL_DEPTH_ATTACHMENT; glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &gone);
#else
                    if (!e) { int ww, wh; SDL_GetWindowSize(win, &ww, &wh); glBindFramebuffer(GL_READ_FRAMEBUFFER, y.fbo[i]); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0); glBlitFramebuffer(0, 0, y.w, y.h, 0, 0, ww, wh, GL_COLOR_BUFFER_BIT, GL_LINEAR); }
#endif
                    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO}; Xr::check(xr.ReleaseSwapchainImage(y.sc, &ri), "release");
                    pv[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW, nullptr, v[e].pose, v[e].fov, {y.sc, {{0, 0}, {ew, eh}}, 0}};
                }
                shot.clear(); lay.space = xr.space; lay.viewCount = 2; lay.views = pv;
            }
        }
        if (work.size() < 20000) work.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
        // The real room: Meta's layer lies behind ours, or the headset puts it wherever our picture is transparent.
        XrCompositionLayerPassthroughFB behind{XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB}; behind.flags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT; behind.layerHandle = xr.metaLayer; const bool meta = around && xr.hasMeta && xr.metaOn; if (around) lay.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        const XrCompositionLayerBaseHeader *ls[2]; std::uint32_t nl = 0; if (meta) ls[nl++] = (XrCompositionLayerBaseHeader *)&behind; ls[nl++] = (XrCompositionLayerBaseHeader *)&lay;
        XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO, nullptr, fs.predictedDisplayTime, around && !meta ? XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND : XR_ENVIRONMENT_BLEND_MODE_OPAQUE, ok ? nl : 0u, ok ? ls : nullptr}; Xr::check(xr.EndFrame(xr.ses, &ei), "end frame");
#ifdef __ANDROID__
        steady(fs);
#else
        SDL_GL_SwapWindow(win);
#endif
    }
    // Pictures that come late make people sick: a headset that is too slow draws fewer dots, not fewer pictures. Never more again: that would show.
    float detail = 1; XrTime lastShown = 0; int shown = 0, late = 0, badTimes = 0; bool wasSmooth = true;
    void steady(const XrFrameState &f) {
        if (wasSmooth != smoothLook) { wasSmooth = smoothLook; detail = 1; badTimes = 0; }
        const XrTime d = f.predictedDisplayTime - lastShown; lastShown = f.predictedDisplayTime; if (f.predictedDisplayPeriod <= 0 || d > 10 * f.predictedDisplayPeriod || !f.shouldRender) return;      // a new room or a pause, not a slow chip
        ++shown; late += d > f.predictedDisplayPeriod * 3 / 2; if (shown < 72) return;
        if (++minute_ % 30 == 0) std::printf("speed: %d of %d pictures late, %.0f per second possible, detail %d %%\n", late, shown, 1e9f / f.predictedDisplayPeriod, int(detail * 100));
        badTimes = late > shown / 8 ? badTimes + 1 : 0; shown = late = 0;
        if (badTimes >= 3 && detail > .6f) { detail = std::max(.6f, detail - .1f); badTimes = 0; std::printf("speed: too slow, detail now %d %%\n", int(detail * 100)); }
    }
    int minute_ = 0;
};

#ifdef __ANDROID__
static void _putenv_s(const char *n, const char *v) { setenv(n, v, 1); }
#endif
static void env(const char *n, float v) { char b[32]; std::snprintf(b, sizeof b, "%f", v); _putenv_s(n, b); }
#ifndef __ANDROID__
#include "keyboard_selftest.h"
#endif

// Simulated headset only: skips the intro, looks around, points at places and pulls the trigger.
static int selftest(Vr &a, const std::string &out, int room) {
    auto run = [&](int n) { for (int i = 0; i < n && a.host.running(); ++i) { a.xr.events(); if (a.xr.running) a.frame(); } };
    auto snap = [&](const char *n) { a.shot = out + n; run(1); };
    auto aimAt = [&](V3 w) { const V3 o{.2f, -.3f, -.3f}, d = unit(w - o); env("XRMOCK_AIM_YAW", std::atan2(-d.x, -d.z) * 57.29578f); env("XRMOCK_AIM_PITCH", std::asin(d.y) * 57.29578f); };
    auto at = [&](float col, float row) { const auto &s = a.cur->scene; float d[3]; s.p.ray(col, row, d); return a.world(V3{d[0], d[1], d[2]} * a.px()); }; // on the line of sight from home
    aimAt({0, -.2f, -2}); a.metres = Vr::kNormal; a.lifeSize = false;     // not what an earlier test left behind
    std::setvbuf(stdout, nullptr, _IONBF, 0);              // a test cut short still shows how far it came
    const Uint32 t0 = SDL_GetTicks(); int ready = 0; bool jumped = !room;
#ifndef __ANDROID__
    if (std::getenv("RDS_KEYBOARD")) return keyboardTest(a, out, run, snap, aimAt);
    if (const char *to = std::getenv("RDS_SHOW")) {        // a film for each way to look at the same scene: the same recording, the same movements of the head
        auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->page && !a.cur->snap->skippable; }; const float secs = std::getenv("RDS_SECS") ? (float)std::atof(std::getenv("RDS_SECS")) : 30;
        for (Uint32 t = SDL_GetTicks(), e = 0; !calm() && SDL_GetTicks() - t < 45000;) { run(5); if ((a.scene || !a.room()) && SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } }
        if (room) { a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 15000); } if (!a.room()) return 3; aimAt({-6, 6, -2}); run(300);
        std::vector<std::pair<Uint32, std::shared_ptr<const RoomSnapshot>>> tape; std::vector<std::shared_ptr<const ScreenFrame>> shown; const int rm = a.cur->snap->room; const Uint32 t0 = SDL_GetTicks();
        while (SDL_GetTicks() - t0 < secs * 1000) { run(1); if (auto n = a.host.room(); n && n->room == rm && (tape.empty() || tape.back().second != n)) { tape.push_back({SDL_GetTicks() - t0, n}); shown.push_back(a.scr); } }
        std::printf("VR show: room %d, %d pictures of the game\n", rm, (int)tape.size()); if (tape.empty()) return 3;
        if (const auto &n0 = *tape[0].second; std::max(n0.native.size(), n0.nativeTrue.size()) >= (std::size_t)n0.viewW * n0.h) {      // and the game as it was
            FILE *p = _popen((std::string("ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s ") + std::to_string(n0.viewW) + "x" + std::to_string(n0.h) + " -r 30 -i - -vf scale=960:720:flags=neighbor:force_original_aspect_ratio=decrease,pad=960:720:-1:-1 -c:v libx264 -preset veryfast -crf 12 -pix_fmt yuv420p \"" + to + "/2d.mp4\"").c_str(), "wb"); if (!p) return 1;
            std::size_t i = 0; for (int f = 0; f < (int)(secs * 30); ++f) { while (i + 1 < tape.size() && tape[i + 1].first <= f * 1000u / 30) ++i; const auto &n = *tape[i].second; std::vector<unsigned char> q; q.reserve((std::size_t)n.viewW * n.h * 3); for (std::size_t j = 0; j < (std::size_t)n.viewW * n.h; ++j) for (int c = 0; c < 3; ++c) q.push_back(n.nativeTrue.empty() ? n.palette[n.native[j] * 3 + c] : (unsigned char)(n.nativeTrue[j] >> 8 * c)); std::fwrite(q.data(), 1, q.size(), p); }
            std::printf("VR show: 2d done, %d\n", _pclose(p));
        }
        else if (shown[0]) {
            const int W = shown[0]->w, H = shown[0]->h; FILE *p = _popen((std::string("ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgba -s ") + std::to_string(W) + "x" + std::to_string(H) + " -r 30 -i - -vf scale=960:720:flags=neighbor:force_original_aspect_ratio=decrease,pad=960:720:-1:-1 -c:v libx264 -preset veryfast -crf 12 -pix_fmt yuv420p \"" + to + "/2d.mp4\"").c_str(), "wb"); if (!p) return 1;
            std::size_t i = 0; for (int f = 0; f < (int)(secs * 30); ++f) { while (i + 1 < tape.size() && tape[i + 1].first <= f * 1000u / 30) ++i; if (shown[i]->w == W && shown[i]->h == H) std::fwrite(shown[i]->rgba.data(), 4, (std::size_t)W * H, p); } std::printf("VR show: 2d from the screen, %d\n", _pclose(p));
        }
        const char *names[] = {"normal", "flat", "movie", "table", "life", "pixels", "straight", "dark"}; const char *only = std::getenv("RDS_ONLY");
        for (int k = 0; k < 8; ++k) {
            if (only && !std::strstr(only, names[k])) continue;
            for (const char *h : {"XRMOCK_HEADX", "XRMOCK_HEADY", "XRMOCK_HEADZ", "XRMOCK_HEADYAW", "XRMOCK_HEADPITCH"}) env(h, 0); a.setTable(false); a.setMovie(false); a.build.surround(k != 6); flatThings = k == 1 || k == 7; edgeLight = k == 7 ? 0 : 100; smoothLook = k != 5; a.lifeSize = false; a.metres = Vr::kNormal; a.placed = false; a.build.play(tape[0].second); run(60);
            if (k == 2) a.setMovie(true); if (k == 3) a.setTable(true); if (k == 4) { a.measure(); a.doQuick(Vr::kLife); } run(120);
            FILE *p = _popen((std::string("ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgba -s ") + std::to_string(int(a.xr.eye[0].w * a.detail)) + "x" + std::to_string(int(a.xr.eye[0].h * a.detail)) + " -r 30 -i - -vf vflip,scale=960:720:flags=area -c:v libx264 -preset veryfast -crf 12 -pix_fmt yuv420p \"" + to + "/" + names[k] + ".mp4\"").c_str(), "wb"); if (!p) return 1;
            std::vector<std::uint32_t> px; bool take = false; a.filmed = [&](int w, int h) { if (!take) return; px.resize((std::size_t)w * h); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); std::fwrite(px.data(), 4, px.size(), p); };
            const float P2 = 6.2831853f; const int N = (int)(secs * 30); std::size_t at_ = 0;
            for (int f = 0; f < N; ++f) {
                while (at_ + 1 < tape.size() && tape[at_ + 1].first <= f * 1000u / 30) ++at_; a.build.play(tape[at_].second); for (int w = 0; w < 400 && !(a.build.latest() && a.build.latest()->snap == tape[at_].second); ++w) SDL_Delay(1);
                const float u = f / (float)N * 30; float x = 0, y = 0, z = 0; auto part = [&](float b, float e) { return u > b && u < e ? (u - b) / (e - b) : 0.f; };      // thirty seconds: sideways, up and down, closer, around
                if (const float q = part(1.5f, 11.5f)) x = .42f * std::sin(P2 * q) * std::min(1.f, 6 * std::min(q, 1 - q)); if (const float q = part(12, 18)) y = .28f * std::sin(P2 * q); if (const float q = part(18.5f, 24)) z = -.6f * std::pow(std::sin(P2 / 2 * q), 2.f); if (const float q = part(24.2f, 29.6f)) { const float s = std::sin(P2 / 2 * q); x = .38f * s * std::sin(P2 * q); y = .2f * s * std::sin(2 * P2 * q); }
                if (k == 3) { x *= .8f; y *= .6f; z *= .3f; } env("XRMOCK_HEADX", x); env("XRMOCK_HEADY", y); env("XRMOCK_HEADZ", z); const float d = (k == 3 ? .75f : 2.f) + z; env("XRMOCK_HEADYAW", std::atan2(x, d) * 57.3f); env("XRMOCK_HEADPITCH", (k == 3 ? -std::atan2(.12f + y, d) : -std::atan2(y, d)) * 57.3f); take = true; run(1); take = false;
            }
            a.filmed = nullptr; const int rc = _pclose(p); std::printf("VR show: %s done, %d\n", names[k], rc);
        }
        return 0;
    }
#endif
    if (const char *other = std::getenv("RDS_MOVIE")) {    // the screen that stands still; the value: another room to go to
        int bad = 0; auto say = [&](const std::string &w, bool ok) { bad += !ok; std::printf("VR movie, %s: %s\n", w.c_str(), ok ? "ok" : "WRONG"); }; auto len = [](V3 v) { return std::sqrt(dot(v, v)); };
        auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->page && !a.cur->snap->skippable; };
        auto quick = [&](int i) { _putenv_s("XRMOCK_BUTTONS", "32"); until([&] { return a.quick.open; }, 1500); _putenv_s("XRMOCK_BUTTONS", "0"); run(6); if (!a.quick.open) return false; int x, y; QuickMenu::middle(i, x, y); aimAt(a.quick.c[0] + (a.quick.c[1] - a.quick.c[0]) * (x / 1280.f) + (a.quick.c[2] - a.quick.c[0]) * (y / 960.f)); run(6); snap("_quick"); env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(30); return true; };
        auto stand = [&](float x, float y, float z, float yaw) { env("XRMOCK_HEADX", x); env("XRMOCK_HEADY", y); env("XRMOCK_HEADZ", z); env("XRMOCK_HEADYAW", yaw); run(8); };
        for (Uint32 t = SDL_GetTicks(), e = 0; !calm() && SDL_GetTicks() - t < 45000;) { run(5); if ((a.scene || !a.room()) && SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } }
        if (room) { a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 15000); } if (!a.room()) { std::puts("VR movie: no room"); return 3; } if (movieLook) a.setMovie(false); run(300);
        snap("_0home"); stand(.35f, .1f, 0, 0); snap("_0lean"); stand(0, 0, 0, 0);
        quick(Vr::kMovie); for (Uint32 t = SDL_GetTicks(), e = t; !a.movie() && SDL_GetTicks() - t < 30000;) { run(5); if (!a.room() && SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } }      // a film may have begun
        say("switched on in the quick menu", a.movie()); if (!a.movie()) return 3; run(120); snap("_1home");
        struct Dot { float c, r; V3 at; int x, y; }; std::vector<Dot> dots; const auto kept = a.cur; const auto &sn = *kept->snap; const int L = sn.camLeft, S = sn.scale(), rm = sn.room;
        auto onScreen = [&](float c, float r) { const RoomScene &s = a.cur->scene; return a.world(V3{c - s.p.eyeX, s.p.horizon - r, -s.p.dist} * (s.window * a.px())); };
        auto sees = [&](V3 from, V3 to) { a.point(from, unit(to - from)); return a.hit; };
        for (int y = 5; y < sn.h - 4; y += 9 * S) for (int x = 6 * S; x < sn.viewW - 6 * S; x += 13 * S) { Dot d{L + x + .5f, y + .5f, onScreen(L + x + .5f, y + .5f), -1, -1}; if (const auto h = sees(a.head, d.at); h.on && a.inRoom(h)) { d.x = h.gx; d.y = h.gy; dots.push_back(d); } }
        int n = 0, off = 0, far1 = 0, over = 0; float moved = 0, left = 0, right = 0; const V3 h0 = a.head;
        for (auto &d : dots) { far1 += std::abs(d.x + L - (int)d.c) > S || std::abs(d.y - sn.viewTop - (int)d.r) > S; left = std::min(left, d.at.x - h0.x); right = std::max(right, d.at.x - h0.x); }
        std::printf("VR movie: the screen is %.2f m wide, %.2f to the left, %.2f to the right, %d dots, %d not the picture's own\n", right - left, -left, right, (int)dots.size(), far1);
        const float at_[][4] = {{.35f, 0, 0, 0}, {-.4f, .1f, 0, 20}, {0, .3f, .2f, -30}, {.2f, -.3f, -.5f, 0}, {0, 0, -.9f, 0}, {.6f, 0, .5f, 40}, {0, 0, 0, 60}};
        int i = 0; for (auto &q : at_) { stand(q[0], q[1], q[2], q[3]); if (a.cur->snap->room != rm || a.cur->snap->camLeft != L) { std::puts("VR movie: the game went on"); break; }
            for (auto &d : dots) { moved = std::max(moved, len(onScreen(d.c, d.r) - d.at)); const auto h = sees(a.head, d.at); if (h.on && !a.inRoom(h)) { ++over; continue; } ++n; const bool no = !h.on || std::abs(h.gx - d.x) > S || std::abs(h.gy - d.y) > S; off += no; if (no && std::getenv("RDS_BAD") && off % 40 == 1) std::printf("VR movie: place %d: %d,%d is %d %d,%d\n", i, d.x, d.y, h.on, h.gx, h.gy); } if (i++ < 5) snap(("_1at" + std::to_string(i)).c_str()); }
        say("the head moves, the screen stays (" + std::to_string(moved * 1000) + " mm)", moved < .002f); say("the same picture from everywhere: " + std::to_string(off) + " of " + std::to_string(n) + " dots differ, " + std::to_string(over) + " behind a panel", n && off * 200 < n);
        stand(.3f, .1f, .1f, 0); { int on = 0, k = 0; for (std::size_t j = 0; j < dots.size(); j += dots.size() / 12 + 1) { const auto h = sees(a.head, dots[j].at); if (!h.on || !a.inRoom(h)) continue; aimAt(a.tilt(h.at - a.shift, -a.pitch)); run(4); ++k; on += a.hit.on && ((std::abs(a.hit.gx - h.gx) <= 2 * S && std::abs(a.hit.gy - h.gy) <= 2 * S) || len(h.at - a.aimPos) - len(a.hit.at - a.aimPos) > .02f);      // or something nearer to the hand is in the way
                 if (j == 0) snap("_1laser"); if (std::getenv("RDS_BAD")) std::printf("VR movie: %d,%d hit %d %d,%d, %.2f m behind it, over %d\n", h.gx, h.gy, a.hit.on, a.hit.gx, a.hit.gy, len(h.at - a.aimPos) - len(a.hit.at - a.aimPos), a.hit.over); } say("the laser reaches what is seen: " + std::to_string(on) + " of " + std::to_string(k), k > 5 && on >= k - 2); }
        { const auto h = sees(a.head, onScreen(L - 12.f * S, sn.h * .5f)); const auto g = sees(a.head, onScreen(L + sn.viewW + 12.f * S, sn.h * .5f)); say("beside the screen there is nothing", !(h.on && a.inRoom(h)) && !(g.on && a.inRoom(g))); } stand(0, 0, 0, 0);
        { const V3 k = a.anchor; aimAt({0, 0, -4}); _putenv_s("XRMOCK_BUTTONS", "2"); run(400); _putenv_s("XRMOCK_BUTTONS", "0"); run(3); const float near_ = -a.head.z * 0 + len(onScreen(L + sn.viewW * .5f, a.cur->scene.p.horizon) - a.head); snap("_1near"); say("moved nearer, it stops at " + std::to_string(near_) + " m", near_ > .15f && len(a.anchor - k) > .2f); a.anchor = a.home; }
        if (const int to = std::atoi(other)) { stand(0, 0, 0, 40); const float y0 = a.yaw; const V3 k = a.anchor; a.host.jumpToRoom(to); const bool there = until([&] { return a.movie() && a.cur->snap->in(to); }, 15000); run(60); say("another room: the screen stays where it is", there && a.yaw == y0 && len(a.anchor - k) < 1e-4f); stand(0, 0, 0, 0); snap("_1next"); }
        quick(Vr::kMovie); say("switched off again", until([&] { return a.room() && !a.movie() && a.cur->scene.window == 0; }, 4000)); run(60); snap("_2home"); return bad ? 3 : 0;
    }
#ifndef __ANDROID__
    if (std::getenv("RDS_MOUSE")) {                        // no controllers: mouse and keyboard only
        int bad = 0; auto say = [&](const std::string &w, bool ok) { bad += !ok; std::printf("VR mouse, %s: %s\n", w.c_str(), ok ? "ok" : "WRONG"); }; auto len = [](V3 v) { return std::sqrt(dot(v, v)); };
        auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->page && !a.cur->snap->skippable; };
        auto btn = [&](int b, bool down) { SDL_Event e{}; e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP; e.button.button = (Uint8)b; a.event(e, true); };
        auto roll = [&](int n) { SDL_Event e{}; e.type = SDL_MOUSEWHEEL; e.wheel.y = n; a.event(e, true); };
        auto key = [&](SDL_Scancode sc, int k, bool down) { SDL_Event e{}; e.type = down ? SDL_KEYDOWN : SDL_KEYUP; e.key.keysym.scancode = sc; e.key.keysym.sym = k; a.event(e, false); }; auto tap = [&](SDL_Scancode sc, int k) { key(sc, k, true); run(3); key(sc, k, false); run(6); };
        auto push = [&](int x, int y) { SDL_Event e{}; e.type = SDL_MOUSEMOTION; e.motion.xrel = x; e.motion.yrel = y; a.event(e, true); run(3); };
        auto to = [&](V3 w) { for (int i = 0; i < 2; ++i) { const V3 d = a.tilt(w - a.head, -a.pitch); push((int)std::lround(-std::remainder(Vr::yawOf(d) - a.mouse.yaw, 6.2831853f) / Mouse::kSpeed), (int)std::lround(-(Vr::pitchOf(d) - a.mouse.pitch) / Mouse::kSpeed)); } };
        for (Uint32 t = SDL_GetTicks(), e = 0; !calm() && SDL_GetTicks() - t < 40000;) { run(5); if ((a.scene || !a.room()) && SDL_GetTicks() - e > 1500) { tap(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE); e = SDL_GetTicks(); } }
        if (room) { a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 15000); } if (!a.room()) { std::puts("VR mouse: no room"); return 3; } run(60);
        say("without controllers nothing points", !a.in[0].on && !a.in[1].on && !a.hit.on); push(5, 5); say("moving the mouse points", a.mouse.on && a.in[1].mouse);
        { const auto keep_ = a.cur; const auto &n = *keep_->snap; const int S = n.scale(); int k = 0, on = 0, seen = 0; for (int y = 1; y < 6; ++y) for (int x = 1; x < 8; ++x) { const float c = n.camLeft + n.viewW * x / 8.f + .5f, w = n.h * y / 6.f + .5f; const V3 q = at(c, w); const float ty = Vr::yawOf(a.tilt(q - a.head, -a.pitch)); if (std::fabs(std::remainder(ty - Vr::yawOf(a.gaze()), 6.2831853f)) > Mouse::kWide - .02f) continue; to(q); ++k; if (!a.hit.on || a.hit.over || !a.inRoom(a.hit)) continue; ++seen; const auto &m = *a.cur->snap; const bool ok = std::abs(a.hit.gx + m.camLeft - (int)c) <= 2 * S && std::abs(a.hit.gy - m.viewTop - (int)w) <= 2 * S; on += ok; if (!ok) std::printf("VR mouse: wanted %d,%d got %d,%d; camera %d then %d, room %d then %d, aim %.3f %.3f of %.3f %.3f\n", (int)c, (int)w, a.hit.gx + m.camLeft, a.hit.gy - m.viewTop, n.camLeft, m.camLeft, n.room, m.room, a.mouse.yaw, a.mouse.pitch, ty, Vr::pitchOf(a.tilt(q - a.head, -a.pitch))); }
          say("it points at what is seen there: " + std::to_string(on) + " of " + std::to_string(seen) + ", " + std::to_string(k) + " tried", seen > 12 && on >= seen - 2); snap("_1dot"); }
        if (a.split() < .99f && !a.blank) { V3 c[4]; a.panel(c); to(a.pworld(c[0] + (c[1] - c[0]) * .5f + (c[2] - c[0]) * .7f)); say("it reaches the panel below with a level head", a.hit.on && !a.inRoom(a.hit)); }
        { env("XRMOCK_HEADYAW", 90); run(30); const float off = std::fabs(std::remainder(a.mouse.yaw - Vr::yawOf(a.gaze()), 6.2831853f)); say("it stays in sight when the head turns", off < Mouse::kWide + .01f); env("XRMOCK_HEADYAW", 0); run(60); }
        const bool verbs = !a.actions().empty(); int fx = 0, fy = 0; bool found = false; { const auto kept = a.cur; const auto &n = *kept->snap; for (int y = 1; y < 12 && !found; ++y) for (int x = 1; x < 16 && !found; ++x) { to(at(n.camLeft + n.viewW * x / 16.f, n.h * y / 12.f)); run(8); if (a.onThing() && a.inRoom(a.hit)) { found = true; fx = a.hit.gx; fy = a.hit.gy; } } } std::printf("VR mouse: a thing at %d,%d, found %d\n", fx, fy, found);
        if (verbs) { btn(SDL_BUTTON_LEFT, true); const bool open = until([&] { return a.wheel.open; }, 1500); if (open) { push(230, 0); snap("_2wheel"); } if (!open || a.wheel.pick < 0) std::printf("VR mouse: open %d, pressed %d, pick %d of %d, hit %d %d,%d, input %d, scene %d, room %d, fps %d\n", open, a.wheel.pressed, a.wheel.pick, (int)a.wheel.v.size(), a.hit.on, a.hit.gx, a.hit.gy, a.cur ? a.cur->snap->inputOn : -1, a.scene, a.cur ? a.cur->snap->room : -1, 0); say("holding the left button opens the wheel, and moving picks from it", open && a.wheel.pick >= 0); a.wheel.pick = -1; push(-230, 0); a.wheel.pick = -1; btn(SDL_BUTTON_LEFT, false); run(20); say("letting go closes it", !a.wheel.open && !a.wasTrig[1]); until(calm, 8000); }
        { const int r0 = a.rights; btn(SDL_BUTTON_RIGHT, true); btn(SDL_BUTTON_RIGHT, false); run(10); std::printf("VR mouse: right clicks taken: %d\n", a.rights - r0); until(calm, 8000); }
        if (a.room() && calm()) { auto hero = [&] { for (auto &q : a.cur->snap->actors) if (q.id == a.cur->snap->ego) return std::pair<int, int>(q.x, q.y); return std::pair<int, int>(-1, -1); }; const auto h0 = hero(); bool went = false; const int rm = a.cur->snap->room;
            for (float f : {.2f, .8f, .5f}) { const auto kept = a.cur; const auto &n = *kept->snap; to(at(n.camLeft + n.viewW * f, n.h * .9f)); btn(SDL_BUTTON_LEFT, true); btn(SDL_BUTTON_LEFT, false); if (until([&] { return !a.room() || a.cur->snap->room != rm || hero() != h0; }, 4000)) { went = true; break; } } say("a very short click makes the hero walk", went); until(calm, 9000); }
        if (a.room()) {
            const float m0 = a.metres; V3 k = a.anchor; roll(3); run(60); say("the mouse wheel moves nearer", len(a.anchor - k) > .1f); k = a.anchor; key(SDL_SCANCODE_A, SDLK_a, true); run(30); key(SDL_SCANCODE_A, SDLK_a, false); run(3); say("A moves sideways", len(a.anchor - k) > .1f); const V3 s = a.anchor; run(30); say("and stops", len(a.anchor - s) < 1e-4f);
            const float y0 = a.yaw; key(SDL_SCANCODE_RIGHT, SDLK_RIGHT, true); run(20); key(SDL_SCANCODE_RIGHT, SDLK_RIGHT, false); run(3); say("an arrow key turns", std::fabs(a.yaw - y0) > .1f); key(SDL_SCANCODE_KP_PLUS, SDLK_KP_PLUS, true); run(12); key(SDL_SCANCODE_KP_PLUS, SDLK_KP_PLUS, false); run(5); say("plus makes it bigger", a.metres > m0 * 1.02f); tap(SDL_SCANCODE_HOME, SDLK_HOME); run(20); std::printf("VR mouse: after Home %.3f m off, turned %.3f, aimed %.3f; camera now %d\n", len(a.anchor - a.home), a.yaw - y0, a.yaw - a.front - (a.cur->scene.p.bend > 0 ? a.centre() * a.cur->scene.p.bend : 0), a.cur->snap->camLeft); say("Home puts it back", len(a.anchor - a.home) < .02f && std::fabs(a.yaw - a.front - (a.cur->scene.p.bend > 0 ? a.centre() * a.cur->scene.p.bend : 0)) < .02f); a.metres = m0; a.placed = false; run(20);
            const bool f0 = flatThings; tap(SDL_SCANCODE_TAB, SDLK_TAB); say("Tab opens the quick menu", a.quick.open); if (a.quick.open) { int x, y; QuickMenu::middle(Vr::kThings, x, y); to(a.tilted(a.quick.c[0] + (a.quick.c[1] - a.quick.c[0]) * (x / 1280.f) + (a.quick.c[2] - a.quick.c[0]) * (y / 960.f))); run(6); snap("_3quick"); btn(SDL_BUTTON_LEFT, true); btn(SDL_BUTTON_LEFT, false); run(20); say("a click presses its button", flatThings != f0); if (flatThings != f0) toggleThings(); tap(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE); say("Esc closes it", !a.quick.open); }
            tap(SDL_SCANCODE_F3, SDLK_F3); if (a.cur->scene.deep) say("no adjusting in a game with its own depth", !a.adjusting); else { say("F3 adjusts depths", a.adjusting); const auto kept = a.cur; const auto &n = *kept->snap; bool has = false; for (int y = 1; y < 12 && !has; ++y) for (int x = 1; x < 16 && !has; ++x) { to(at(n.camLeft + n.viewW * x / 16.f, n.h * y / 12.f)); has = a.thing.ok && !a.thing.wall && !a.thing.stuck; }
                if (has) { const float t0 = a.thing.t; roll(-3); run(40); const float t1 = a.thing.t; tap(SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE); run(40); std::printf("VR mouse: depth %.3f, wheel %.3f, undone %.3f\n", t0, t1, a.thing.t); say("the wheel moves the thing, Backspace undoes it", t1 < t0 * .95f && std::fabs(a.thing.t - t0) < .01f * t0); snap("_4adjust"); } else std::puts("VR mouse: nothing to move here"); tap(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE); say("Esc finishes", !a.adjusting); }
        }
        tap(SDL_SCANCODE_F5, SDLK_F5); say("F5 opens the menu", until([&] { return a.scr && a.scr->overlay; }, 6000)); run(60); { V3 c[4]; a.flatScreen(c); to(a.pworld(c[0] + (c[1] - c[0]) * .5f + (c[2] - c[0]) * .4f)); run(10); say("and the mouse points in it", a.hit.on && std::abs(a.hit.gx - a.scr->w / 2) < a.scr->w / 50); } snap("_5menu"); tap(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        _putenv_s("XRMOCK_GONE", "0"); run(20); say("a controller that is only there changes nothing", a.mouse.on); const Uint32 idle = SDL_GetTicks(); while (SDL_GetTicks() - idle < 2300) run(5); env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(10); say("its trigger gives the laser back", !a.mouse.on && a.in[1].on && !a.in[1].mouse); push(3, 0); say("and the mouse takes over again", a.mouse.on);
        return bad ? 3 : 0;
    }
#endif
    if (std::getenv("RDS_ADJUST")) {                       // changing depths by hand
        int bad = 0; auto say = [&](const std::string &w, bool ok) { bad += !ok; std::printf("VR depth, %s: %s\n", w.c_str(), ok ? "ok" : "WRONG"); };
        auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->page && !a.cur->snap->skippable; }; auto pull = [&](const char *w) { env(w, 1); run(12); env(w, 0); run(12); };
        auto quick = [&](int i) { _putenv_s("XRMOCK_BUTTONS", "32"); until([&] { return a.quick.open; }, 1500); _putenv_s("XRMOCK_BUTTONS", "0"); run(6); if (!a.quick.open) return false; int x, y; QuickMenu::middle(i, x, y); const V3 w = a.quick.c[0] + (a.quick.c[1] - a.quick.c[0]) * (x / 1280.f) + (a.quick.c[2] - a.quick.c[0]) * (y / 960.f); const V3 o{.2f, -.3f, -.3f}, d = unit(w - o); env("XRMOCK_AIM_YAW", std::atan2(-d.x, -d.z) * 57.29578f); env("XRMOCK_AIM_PITCH", std::asin(d.y) * 57.29578f); run(10); snap("_menu"); pull("XRMOCK_RIGHT_TRIGGER"); run(10); return true; };
        for (Uint32 t = SDL_GetTicks(), e = 0; !calm() && SDL_GetTicks() - t < 40000;) { run(5); if (a.scene && SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } }
        if (room) { a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 15000); } if (!a.room()) { std::puts("VR depth: no room"); return 3; } run(60);
        if (a.cur->scene.deep) { quick(Vr::kAdjust); say("a game with its own depth is left alone", !a.adjusting); return bad ? 3 : 0; }
        say("switched on in the quick menu", quick(Vr::kAdjust) && a.adjusting && !a.quick.open); if (!a.adjusting) return 3;
        int tried = 0, moved = 0;
        const auto sc = a.cur; for (auto &m : sc->scene.fixed) {
            if (m.kind != Mesh::Prop || m.mask.empty() || tried == 4) continue; long X = 0, Y = 0, n = 0; for (std::size_t i = 0; i < m.mask.size(); ++i) if (m.mask[i]) { X += i % sc->scene.w; Y += i / sc->scene.w; ++n; } if (n < 150) continue;
            const float x = X / (float)n, y = Y / (float)n; if (!m.mask[(std::size_t)y * sc->scene.w + (std::size_t)x] || x < sc->snap->camLeft || x > sc->snap->camLeft + sc->snap->viewW) continue;
            aimAt(at(x + .5f, y + .5f)); run(16); if (!a.thing.ok || a.thing.mask.size() != m.mask.size() || !a.thing.mask[(std::size_t)y * sc->scene.w + (std::size_t)x]) continue; ++tried; const DepthThing k = a.thing; const float t0 = k.t; snap(("_a" + std::to_string(tried)).c_str());
            env("XRMOCK_RIGHT_TRIGGER", 1); run(10); const bool held = a.holds; _putenv_s("XRMOCK_BUTTONS", "1"); run(40); _putenv_s("XRMOCK_BUTTONS", "0"); const float t1 = a.wantT; env("XRMOCK_RIGHT_TRIGGER", 0); run(6); _putenv_s("XRMOCK_BUTTONS", "2"); run(1); _putenv_s("XRMOCK_BUTTONS", "0"); run(40); snap(("_b" + std::to_string(tried)).c_str());
            auto now = [&] { for (auto &q : a.cur->scene.fixed) if (q.kind == Mesh::Prop && q.layer == m.layer && q.id == m.id && !q.mask.empty() && q.mask[(std::size_t)y * sc->scene.w + (std::size_t)x]) return q.t; return -1.f; };
            const float t2 = now(); env("XRMOCK_RIGHT_GRIP", 1); run(12); env("XRMOCK_RIGHT_GRIP", 0); run(40); const float t3 = now(); const bool good = held && std::fabs(t1 - t0) > .02f && std::fabs(t2 - t1) < .02f && std::fabs(t3 - t0) < .01f; moved += good;
            std::printf("VR depth: %s, %.3f, held %d, moved to %.3f, stands at %.3f, taken back %.3f: %s\n", k.name().c_str(), t0, held, t1, t2, t3, good ? "ok" : "WRONG");
        }
        say("things moved and taken back: " + std::to_string(moved) + " of " + std::to_string(tried), tried && moved == tried);
        {   // drawing: a new cut-out, moved, made bigger and smaller, and all of it taken back one by one
            const auto hot = a.cur; const float H = (float)hot->scene.h, R = H * .1f, cx = hot->snap->camLeft + hot->snap->viewW * .5f, cy = H * .42f; auto size = [](const std::vector<std::uint8_t> &m) { return (long)std::count(m.begin(), m.end(), 1); };
            auto shapes = [&] { std::vector<std::vector<std::uint8_t>> r; for (auto &m : a.cur->scene.fixed) if (m.kind == Mesh::Prop) r.push_back(m.mask); return r; }; const auto was = shapes();
            auto on = [&](float x, float y) { const auto &s = a.cur->scene; float d[3], c, w, far_ = 1; s.p.ray(x, y, d); const float o[3] = {s.p.eyeX, -s.p.horizon, s.p.dist}; if (!pick(s, o, d, c, w, &far_)) far_ = 1; return a.world(V3{d[0], d[1], d[2]} * (far_ * a.px())); };      // on what is seen there from home
            auto ring = [&](float x, float y, float q, float sx, float sy, const char *pic) { aimAt(on(sx, sy)); run(16); env("XRMOCK_RIGHT_TRIGGER", 1); run(8); const bool pen = a.drawing; for (int i = 0; i <= 36; ++i) { const float f = i * 6.2831853f / 36; aimAt(on(x + q * std::cos(f), y + q * std::sin(f))); run(2); if (i == 27 && *pic) snap(pic); } env("XRMOCK_RIGHT_TRIGGER", 0); run(40); return pen; };
            auto tool = [&](int want) { for (int i = 0; i < 4 && a.tool != want; ++i) { quick(Vr::kDraw); if (a.quick.open) { aimAt({3, 3, -3}); run(6); pull("XRMOCK_RIGHT_TRIGGER"); } } return a.tool == want && !a.quick.open; };
            say("the quick menu gives the pen", tool(1)); const bool drew = ring(cx, cy, R, cx + R, cy, "_d1"); DepthThing k = a.thing; const long round = size(k.mask), want = long(3.14159f * R * R); std::printf("VR draw: %d, %s, %ld pixels of %ld at %.3f, says '%s'\n", drew, k.name().c_str(), round, want, k.t, a.note.c_str()); say("a new cut-out", drew && k.move.kind == DepthMove::Cut && std::labs(round - want) < want / 7);
            env("XRMOCK_RIGHT_TRIGGER", 1); run(10); const bool held = a.holds; _putenv_s("XRMOCK_BUTTONS", "1"); run(50); _putenv_s("XRMOCK_BUTTONS", "0"); const float t1 = a.wantT; env("XRMOCK_RIGHT_TRIGGER", 0); run(40); snap("_d2"); auto now = [&] { return depthFind(a.cur->scene, a.cur->snap->game, k.move); }; std::printf("VR draw: held %d, asked %.3f, stands at %.3f\n", held, t1, now().t); say("the new one moved at once", held && std::fabs(t1 - k.t) > .02f && std::fabs(now().t - t1) < .02f);
            say("the pen that adds", tool(2)); ring(cx + R, cy, R * .5f, cx + R * .7f, cy, ""); const long more = size(now().mask); say("a piece added", more > round); say("the pen that rubs", tool(3)); ring(cx - R * .6f, cy, R * .4f, cx - R * .5f, cy, ""); const long less = size(now().mask); say("a piece rubbed out", less > 0 && less < more); snap("_d3");
            for (int i = 0; i < 4; ++i) { env("XRMOCK_RIGHT_GRIP", 1); run(12); env("XRMOCK_RIGHT_GRIP", 0); run(40); } say("all four taken back", shapes() == was); say("the pen put away", tool(0) && a.adjusting);
        }
        say("the game got no clicks", a.cur->snap->room == sc->snap->room); say("finished in the quick menu", quick(Vr::kAdjust) && !a.adjusting); { a.shared.clear(); const bool got = quick(Vr::kShare); say("the last button answers", got && !a.shared.empty()); } return bad ? 3 : 0;
    }
    if (std::getenv("RDS_WINDOWS")) {                      // Adventure Game Studio: rooms larger than the view, windows, the button for the upper edge
        int bad = 0; auto say = [&](const std::string &w, bool ok) { bad += !ok; std::printf("VR ags, %s: %s\n", w.c_str(), ok ? "ok" : "WRONG"); }; auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->skippable; }; auto pull = [&] { env("XRMOCK_RIGHT_TRIGGER", 1); run(8); env("XRMOCK_RIGHT_TRIGGER", 0); run(8); }; auto hero = [&] { for (auto &k : a.cur->snap->actors) if (k.id == a.cur->snap->ego) return Pt{k.x, k.y}; return Pt{-1, -1}; };
        if (const char *k_ = std::getenv("RDS_AGSTEST"); k_ && !std::strncmp(k_, "talk", 4)) {      // the answers of a conversation: seen, under the laser, chosen
            auto answers = [&]() -> const UiPiece * { if (a.room()) for (auto &q : a.cur->snap->ui) if (q.id == 3150) return &q; return nullptr; };
            for (Uint32 t = SDL_GetTicks(), e = t; !answers() && SDL_GetTicks() - t < 45000;) { run(5); if (SDL_GetTicks() - e > 1500 && (!a.room() || a.cur->snap->skippable || a.cur->snap->talker)) { a.host.key(Key::Escape); e = SDL_GetTicks(); } }
            const UiPiece *p = answers(); const bool seen = p != nullptr; const UiPiece was = seen ? *p : UiPiece{}; snap("_talk"); say("the answers are there", seen); if (!seen) return 3; long solid = 0; for (auto v : was.alpha) solid += v != 0; std::printf("VR ags: answers at %d,%d %dx%d, %ld dots drawn\n", was.x, was.y, was.w, was.h, solid); say("something is written", solid > 100);
            int rows = 0, other = 0; Pt best{-1, -1}; for (int y = was.y + 2; y < was.y + was.h; y += std::max(2, was.h / 24)) { V3 c[4]; a.windowSheet(c); int x = -1; for (int i = 0; i < was.w && x < 0; ++i) if (was.alpha[(std::size_t)(y - was.y) * was.w + i]) x = was.x + i; if (x < 0) continue; aimAt(a.onSheet(c, 0, x + 1.5f, y + .5f)); run(10); const UiPiece *n = answers(); if (!n) break; ++rows; if (a.hit.over && std::abs(a.hit.gx - x) < 4 && std::abs(a.hit.gy - y) < 4) { best = {x, y}; if (!n->same(was)) ++other; } }
            std::printf("VR ags: %d rows tried, %d change the picture\n", rows, other); say("the laser reaches them", best.x >= 0); snap("_talkon"); const bool gone = [&] { for (int i = 0; i < 6; ++i) { V3 c[4]; a.windowSheet(c); const UiPiece *n = answers(); if (!n) return true; const int y = n->y + n->h * (2 * i + 1) / 12; int x = -1; for (int k = 0; k < n->w && x < 0; ++k) if (n->alpha[(std::size_t)(y - n->y) * n->w + k]) x = n->x + k; if (x < 0) continue; aimAt(a.onSheet(c, 0, x + 1.5f, y + .5f)); run(10); pull(); if (until([&] { return !answers(); }, 1200)) return true; } return false; }();
            say("a pull chooses one", gone); run(40); snap("_talkend"); std::printf("VR ags: %d wrong\n", bad); return bad ? 3 : 0;
        }
        const bool now = std::getenv("RDS_NOINTRO") && room; if (now) { run(200); a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 20000); }
        for (Uint32 t = SDL_GetTicks(), e = 0; !calm() && SDL_GetTicks() - t < 30000;) { run(5); if (a.scene && (!a.room() || a.cur->snap->skippable) && SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } } if (!calm()) { snap("_nostart"); std::printf("VR ags: no control (in a room %d, room %d, control %d, scene %d)\n", a.room(), a.cur ? a.cur->snap->room : 0, a.cur && a.cur->snap->inputOn, a.cur && a.cur->snap->skippable); a.host.debugVars(); run(30); return 3; } if (room) { a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 12000); } for (Uint32 t = SDL_GetTicks(), since = t; SDL_GetTicks() - t < 25000 && SDL_GetTicks() - since < 2500;) { run(10); if (!calm() || !a.cur->scene.text.empty() || a.cur->snap->talker) { since = SDL_GetTicks(); if (a.cur && a.cur->snap->game.rfind("wme-", 0)) { a.host.key(Key::Period); a.host.key(Key::Escape); } run(40); aimAt(at(a.cur ? a.cur->snap->camLeft + a.cur->snap->viewW * .5f : 5.f, a.cur ? a.cur->scene.h * .5f : 5.f)); pull(); } }      // messages put away
        if (!a.room()) { snap("_nostart"); std::puts("VR ags: no room"); return 3; } snap("_ags"); const auto s = [&] { auto c = std::make_shared<RoomSnapshot>(*a.cur->snap); for (auto &k : c->objects) if (k.area.empty()) k.area.assign((std::size_t)k.w * k.h, 1); return c; }();
        std::printf("VR ags: room %dx%d, view %dx%d from %d,%d, %d windows, %d buttons, control %d, talking %d, text %d, scene %d\n", s->w, s->h, s->viewW, s->viewH, s->camLeft, -s->viewTop, (int)s->ui.size(), (int)s->bar.size(), s->inputOn, s->talker, (int)a.cur->scene.text.size(), s->skippable);
        if (!s->bar.empty() && s->windows) {
            const V3 b = a.buttonAtWorld(0); aimAt(b); run(14); snap("_agsbutton"); say("the button is under the laser", a.hit.button == 0); auto there = [&] { if (a.room()) for (auto &q : a.cur->snap->ui) if (!q.idle && q.y <= 2 && q.h < s->viewH / 2) return true; return false; }; const bool was = there(); pull(); const bool open = until(there, 2500) && !was; say("it opens the window", open); run(20); snap("_agsopen"); run(60); say("which stays while the laser is on its way", there());
            const UiPiece *p = nullptr; for (auto &q : a.cur->snap->ui) if (!q.idle && q.y <= 2) p = &q; if (p) { V3 c[4]; a.windowSheet(c); aimAt(a.onSheet(c, 0, p->x + p->w * .5f, p->y + p->h * .5f)); run(20); say("the laser reaches it", a.hit.over && a.called == 2 && there()); snap("_agson"); aimAt(at(s->camLeft + s->viewW * .5f, s->h * .9f)); say("and leaving it closes it", until([&] { return a.room() && !there(); }, 2500)); } else say("the window is there", false);
        }
        run(60); int n = 0, right = 0, far_ = 0; for (auto &k : s->objects) { long X = 0, Y = 0, m = 0; for (std::size_t i = 0; i < k.area.size(); ++i) if (k.area[i]) { X += i % k.w; Y += i / k.w; ++m; } if (m < 60 || !k.area[(Y / m) * k.w + X / m]) continue; const int x = k.x + (int)(X / m), y = k.y + (int)(Y / m); const bool out = x < s->camLeft || x >= s->camLeft + s->viewW || y + s->viewTop < 0 || y + s->viewTop >= s->viewH;
            float ax = x + .5f, ay = y + .5f; for (int i = 0; i < 5; ++i) { aimAt(at(ax, ay)); run(i ? 6 : 12); if (!a.inRoom(a.hit)) break; const float ex = x - (float)(a.hit.gx + a.cur->snap->camLeft), ey = y - (float)(a.hit.gy - a.cur->snap->viewTop); if (std::fabs(ex) < 2 && std::fabs(ey) < 2) break; ax += ex; ay += ey; } run(8);      // the wall is farther away than the picture
            if (!a.inRoom(a.hit) || std::abs(a.hit.gx + a.cur->snap->camLeft - x) > 3 || std::abs(a.hit.gy - a.cur->snap->viewTop - y) > 3) { if (std::getenv("RDS_BAD")) std::printf("VR ags: place %d at %d,%d not reached: in the room %d, at %d,%d\n", k.id, x, y, a.inRoom(a.hit), (int)a.hit.gx, (int)a.hit.gy); continue; } const auto &q = *a.cur->snap; ++n; far_ += out; const bool ok = q.onObject == k.id || q.onActor; right += ok; if (!ok) std::printf("VR ags: place %d at %d,%d%s: the game says %d\n", k.id, x, y, out ? " (outside the view)" : "", q.onObject); }
        std::printf("VR ags: %d of %d places answer, %d of them outside the view\n", right, n, far_); say("places", right == n);
        auto free_ = [&](const WalkBox &k) { const int x = (k.ul.x + k.ur.x) / 2, y = (k.ul.y + k.ll.y) / 2; for (auto &m : s->masks) if (m[(std::size_t)y * s->w + x]) return false; for (auto &q : s->actors) if (q.id != s->ego && x >= q.bx && y >= q.by && x < q.bx + q.bw && y < q.by + q.bh && q.alpha[(std::size_t)(y - q.by) * q.bw + x - q.bx]) return false; for (auto &q : s->objects) if (x >= q.x && y >= q.y && x < q.x + q.w && y < q.y + q.h && q.area[(std::size_t)(y - q.y) * q.w + x - q.x]) return false; return true; };
        if (!s->boxes.empty()) for (int side : {0, 1}) { const WalkBox *b = nullptr; for (auto &k : s->boxes) if (free_(k) && k.lr.y - k.ur.y > 6 && k.ul.x > 20 && k.ur.x < s->w - 20 && (!b || (side ? k.ul.x > b->ul.x : k.ul.x < b->ul.x))) b = &k; if (!b) break; const Pt to{(b->ul.x + b->ur.x) / 2, (b->ul.y + b->ll.y) / 2}, from = hero(); if (!until(calm, 8000)) break; const bool out = to.x < a.cur->snap->camLeft || to.x >= a.cur->snap->camLeft + a.cur->snap->viewW;
            aimAt(at(to.x + .5f, to.y + .5f)); run(12); if (!a.inRoom(a.hit)) continue; pull(); until([&] { return a.room() && std::abs(hero().x - to.x) < s->viewW / 20; }, 9000); const Pt e = hero(); std::printf("VR ags: a click at %d,%d%s: hero %d,%d -> %d,%d, view now from %d,%d\n", to.x, to.y, out ? " (outside the view)" : "", from.x, from.y, e.x, e.y, a.cur ? a.cur->snap->camLeft : 0, a.cur ? -a.cur->snap->viewTop : 0); if (a.cur && a.cur->snap->in(s->room)) say("the hero goes there", std::abs(e.x - to.x) < s->viewW / 12); else break; }
        if (const char *g_ = std::getenv("RDS_GO")) for (const char *q = g_; q && *q; q = std::strchr(q, ';'), q = q ? q + 1 : q) { int x, y; if (std::sscanf(q, "%d,%d", &x, &y) != 2) break; until(calm, 15000); aimAt(at(x + .5f, y + .5f)); run(14); const Pt from = hero(); const int on = a.cur->snap->onObject, gx = a.hit.gx + a.cur->snap->camLeft, gy = a.hit.gy - a.cur->snap->viewTop; pull(); Pt e = from; Uint32 still = SDL_GetTicks(); until([&] { if (!a.room()) return true; const Pt n = hero(); if (n.x != e.x || n.y != e.y) { e = n; still = SDL_GetTicks(); } return SDL_GetTicks() - still > 1800; }, 25000); std::printf("VR go %d,%d (laser %d,%d on %d): %d,%d -> %d,%d in room %d\n", x, y, gx, gy, on, from.x, from.y, e.x, e.y, a.cur ? a.cur->snap->room : 0); }
        snap("_agsend"); std::printf("VR ags: %d wrong\n", bad); return bad ? 3 : 0;
    }
    if (std::getenv("RDS_TOUCH")) {                        // the little room within reach, touching, grabbing, the quick menu, the real room, bare hands
        int bad = 0; auto say = [&](const char *w, bool ok) { bad += !ok; std::printf("VR touch, %s: %s\n", w, ok ? "ok" : "WRONG"); }; auto len = [](V3 v) { return std::sqrt(dot(v, v)); };
        auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->page && !a.cur->snap->skippable; }; bool bare = false;
        auto back = [&](V3 w) { return a.tilt(w - a.shift, -a.pitch); };                      // world to tracked space
        auto tipTo = [&](V3 tip, V3 d) { d = unit(d); const V3 o = tip - d * (bare ? .1f : .04f); env("XRMOCK_AIM_X", o.x); env("XRMOCK_AIM_Y", o.y); env("XRMOCK_AIM_Z", o.z); env("XRMOCK_AIM_YAW", std::atan2(-d.x, -d.z) * 57.29578f); env("XRMOCK_AIM_PITCH", std::asin(d.y) * 57.29578f); };
        auto beam = [&](V3 to) { V3 o{.2f, -.25f, -.1f}; if (bare && !a.xr.hasAim) { const V3 s_{.15f, -.2f, 0}; o = s_ + unit(to - s_) * .3f; } const V3 d = unit(to - o); tipTo(o + d * (bare ? .1f : .04f), d); }; auto left = [&](V3 p) { env("XRMOCK_LEFT_X", p.x); env("XRMOCK_LEFT_Y", p.y); env("XRMOCK_LEFT_Z", p.z); };
        auto pull = [&](const char *w, int n = 12) { env(w, 1); run(n); env(w, 0); run(12); }; const char *T = "XRMOCK_RIGHT_TRIGGER", *G = "XRMOCK_RIGHT_GRIP", *LG = "XRMOCK_LEFT_GRIP", *LT = "XRMOCK_LEFT_TRIGGER";
        auto spot = [&](float col, float row, V3 &w) { const auto &s = a.cur->scene; float d[3], c, r_, dist = 0; s.p.ray(col, row, d); const float o[3] = {s.p.eyeX, -s.p.horizon, s.p.dist}; const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); for (float &v : d) v /= n; if (!pick(s, o, d, c, r_, &dist)) return false; w = back(a.world(V3{d[0], d[1], d[2]} * (dist * a.px()))); return true; };
        auto button = [&](int i) { int x, y; QuickMenu::middle(i, x, y); return a.quick.c[0] + (a.quick.c[1] - a.quick.c[0]) * (x / 1280.f) + (a.quick.c[2] - a.quick.c[0]) * (y / 960.f); };
        auto menu = [&] { if (bare) { left({-.12f, -.12f, -.42f}); env("XRMOCK_LEFT_PALM", 1); run(8); env(LT, 1); run(10); env(LT, 0); run(4); env("XRMOCK_LEFT_PALM", 0); run(12); } else { _putenv_s("XRMOCK_BUTTONS", "32"); const V3 p0 = a.put, n0 = a.anchor; until([&] { return a.quick.open; }, 1500); _putenv_s("XRMOCK_BUTTONS", "0"); run(4); a.put = p0; a.anchor = n0; /* that button is the left stick as well */ } return a.quick.open; };
        auto poke = [&](V3 at_, V3 n) { for (float k : {.05f, .03f, .015f, .009f, .004f, -.004f, -.010f}) { tipTo(at_ - n * k, n); run(3); } run(4); for (float k : {.004f, .016f, .06f}) { tipTo(at_ - n * k, n); run(4); } };
        auto choose = [&](int i, bool push) { const V3 n = unit(cross(a.quick.c[2] - a.quick.c[0], a.quick.c[1] - a.quick.c[0])) * -1.f, m = dot(n, button(i)) > 0 ? n : n * -1.f; if (push) poke(button(i), m); else { beam(button(i)); run(10); snap(bare ? "_quickhand" : "_quick"); pull(T); } run(10); };
        auto hero = [&] { for (auto &k : a.cur->snap->actors) if (k.id == a.cur->snap->ego) return Pt{k.x, k.y}; return Pt{-1, -1}; };
        for (Uint32 t = SDL_GetTicks(), e = 0; !calm() && SDL_GetTicks() - t < 30000;) { run(5); if (a.scene && SDL_GetTicks() - e > 1500) { a.host.key(Key::Escape); e = SDL_GetTicks(); } }      // the intro
        if (!until(calm, 10000)) { snap("_nostart"); std::puts("VR touch: the player never got control"); return 3; } if (room) { a.host.jumpToRoom(room); until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 15000); } run(40);
        const float before = a.metres;
        for (int pass = 0; pass < 2; ++pass) {
            if (pass) { if (!a.xr.hasHands) break; bare = true; _putenv_s("XRMOCK_BARE", "1"); left({-.3f, -.35f, -.2f}); beam({0, -.2f, -2}); run(20); std::puts("VR touch: the controllers are put down"); say("a bare hand points", a.in[1].bare && a.in[1].on && a.hit.on); }
            say(pass ? "quick menu by the palm and a pinch" : "quick menu by holding the stick", menu()); if (!a.quick.open) { snap("_noquick"); return 3; }
            if (!pass && a.build.surround()) {              // the slider of the surroundings
                auto to = [&](int percent) { const V3 m = button(Vr::kDim), x = a.quick.c[1] - a.quick.c[0]; return m + x * ((640 + 5.5f * percent - 640) / 1280.f); }; const int was = edgeLight;
                beam(to(100)); run(8); env(T, 1); run(6); const int full = edgeLight; snap("_dim100"); beam(to(20)); run(8); const int low = edgeLight; snap("_dim20"); beam(to(0) - (a.quick.c[1] - a.quick.c[0]) * .1f); run(8); const int none = edgeLight; snap("_dim0"); env(T, 0); run(10); beam(to(60)); run(8);
                    std::printf("VR touch: brightness around the picture %d, %d, %d, and %d after letting go\n", full, low, none, edgeLight.load()); say("the slider follows the laser", full == 100 && low == 20 && none == 0 && edgeLight == 0 && a.quick.open); loadLook(a.sizeFile.substr(0, a.sizeFile.size() - 12)); say("its place is remembered", edgeLight == 0); setEdgeLight(100, false); beam(to(-60)); run(8); pull(T); say("a pull on the words beside it does nothing", edgeLight == 100 && a.quick.open); setEdgeLight(was, true);
            }
            if (!pass) { choose(Vr::kTable, false); say("tabletop", a.table); until([&] { return a.cur && a.cur->scene.p.bend == 0; }, 3000); } else { const bool was = smoothLook; choose(Vr::kLook, true); say("a button pushed with the finger", smoothLook != was); choose(Vr::kLook, true); }
            tipTo({.3f, -.4f, -.1f}, {0, 0, -1}); if (a.quick.open) { beam({3, 3, -3}); run(5); pull(T); } say("a pull beside the quick menu closes it", !a.quick.open); run(30);
            snap(pass ? "_tablehand" : "_table");
            // The tip on many places of the room.
            int n = 0, on = 0, near_ = 0, off = 0; const auto &p = a.cur->scene.p; const int vw = a.cur->snap->viewW, h = a.cur->snap->h; std::vector<V3> spots;
            for (int y = 1; y < 6; ++y) for (int x = 1; x < 7; ++x) { V3 w; const float col = a.cur->snap->camLeft + vw * x / 7.f, row = h * y / 6.f; if (!spot(col, row, w)) continue; const V3 d = unit(w - back(a.anchor)); if (len(w) > 1.6f) continue; ++n; spots.push_back(w);
                tipTo(w - d * .12f, d); run(3); off += !a.touch; tipTo(w - d * .005f, d); run(3); on += a.touch; near_ += a.touch && std::abs(a.hit.gx + a.cur->snap->camLeft - col) < 5 * vw / 320 && std::abs(a.hit.gy - a.cur->snap->viewTop - row) < 5 * vw / 320; if (x == 3 && y == 4) snap(pass ? "_touchhand" : "_touch"); }
            std::printf("VR touch: %d of %d places feel the tip, %d at the right dot, %d let go when it draws back; the room is %.2f m wide, its middle %.2f m away\n", on, n, near_, off, vw * a.px(), spots.empty() ? 0.f : len(spots[spots.size() / 2])); say("places", n > 8 && on >= n - 1 && near_ >= n * 3 / 4 && off >= n * 3 / 4);
            // Touch and press: the hero walks.
            { bool went = false; for (float x : {.3f, .7f, .5f, .15f}) { V3 w; if (went || !until(calm, 6000) || !spot(a.cur->snap->camLeft + vw * x, h * .93f, w)) continue; const Pt e = hero(); const V3 d = unit(w - back(a.anchor)); tipTo(w - d * .004f, d); run(12); if (!a.touch) continue; pull(T); went = until([&] { return a.cur && (hero().x != e.x || hero().y != e.y || !a.cur->snap->inputOn || !a.cur->scene.text.empty()); }, 2500); } say("a press on the touched floor", went); until(calm, 6000); }
            { tipTo({.25f, -.35f, -.1f}, unit(V3{-.2f, -.05f, -1})); run(8); const int r0 = a.rights; beam({0, -.25f, -.8f}); run(8); pull(G); say("second button", a.rights > r0 || !a.actions().empty()); until(calm, 5000); a.host.key(Key::Period); run(30); until(calm, 5000); }
            // Grab: one hand moves it, two scale and turn it.
            if (!pass) {
                beam({0, -.2f, -2}); left({-.2f, -.3f, -.3f}); run(5); V3 a0 = a.anchor; env(LG, 1); run(4); left({-.1f, -.25f, -.35f}); run(4); const V3 m = a.tilt(a.anchor - a0, -a.pitch); say("the other hand's grip moves the room", len(m - V3{.1f, .05f, -.05f}) < .01f);
                tipTo({.2f, -.25f, -.35f}, {0, 0, -1}); run(3); env(G, 1); run(4); const float w0 = a.metres; tipTo({.32f, -.25f, -.35f}, {0, 0, -1}); run(4); env(G, 0); env(LG, 0); run(5); say("both hands make it bigger", a.metres > w0 * 1.2f && a.metres < w0 * 1.6f);
                const V3 put = a.put; const float big_ = a.grown; const int r0 = a.cur->snap->room; a.lastRoom = -1; run(20); say("it stays there in the next room", len(a.put - put) < .001f && a.grown == big_ && a.cur->snap->room == r0);
            } else {
                tipTo({.1f, -.2f, -.4f}, {0, 0, -1}); left({-.1f, -.2f, -.4f}); run(6); const float w0 = a.metres; env(LT, 1); env(T, 1); run(3); tipTo({.2f, -.2f, -.4f}, {0, 0, -1}); run(6); tipTo({.25f, -.2f, -.4f}, {0, 0, -1}); run(6); env(T, 0); env(LT, 0); run(15); say("two pinches make it bigger", a.metres > w0 * 1.15f && !a.grabbing);
                a.put = {}; a.grown = 1; a.set(); left({-.3f, -.35f, -.2f}); tipTo({.3f, 0, -.3f}, {.8f, .5f, -.4f}); run(8); const V3 a0 = a.anchor; const bool free_ = !a.hit.on; env(T, 1); run(4); tipTo({.3f, .1f, -.3f}, {.8f, .5f, -.4f}); run(8); const V3 m = a.anchor - a0; env(T, 0); run(15); say("a pinch beside the room moves it", free_ && m.y > .05f && !a.grabbing);
            }
            snap(pass ? "_turnedhand" : "_turned"); a.placed = false; run(5); a.put = {}; a.grown = 1; a.set(); run(5);
        }
        if (a.xr.canSee()) {      // the real room: our picture is transparent around the game
            bare = false; _putenv_s("XRMOCK_BARE", "0"); beam({0, -.2f, -2}); run(10); if (menu()) choose(Vr::kReal, false); say("the real room", a.around); if (a.quick.open) { beam({3, 3, -3}); run(5); pull(T); } run(10); snap("_real");
            std::printf("VR touch: %.0f %% of the picture is the real room, %.0f %% the game\n", a.clearDots * 100, a.fullDots * 100); say("transparent around the game", a.clearDots > .25f && a.fullDots > .03f);
            if (menu()) choose(Vr::kReal, false); say("the real room off again", !a.around); if (a.quick.open) { beam({3, 3, -3}); run(5); pull(T); }
        }
        if (menu()) choose(Vr::kNormalSize, false); if (a.quick.open) { beam({3, 3, -3}); run(5); pull(T); } run(60); say("normal size again", !a.table && std::fabs(a.metres - Vr::kNormal) < .01f && (before > 0)); snap("_back");
        if (a.xr.hasHands) { bare = true; _putenv_s("XRMOCK_BARE", "1"); left({-.3f, -.35f, -.2f}); beam({0, -.2f, -2}); run(20); const int was = edgeLight; setEdgeLight(100, false); if (menu()) choose(Vr::kDim, true); std::printf("VR touch: the finger puts the slider at %d\n", edgeLight.load()); say("the slider pushed with the finger", edgeLight < 100 && a.quick.open && !a.quick.slides); setEdgeLight(was, true); }
        std::printf("VR touch: %d wrong\n", bad); return bad ? 3 : 0;
    }
    if (std::getenv("RDS_BLADE")) {                        // Blade Runner
        auto aim = [&](V3 w) { aimAt(a.tilt(w - a.shift, -a.pitch)); };      // the floor is made level: from the world to the real hand
        auto until = [&](auto f, int ms) { const Uint32 t = SDL_GetTicks(); while (a.host.running() && SDL_GetTicks() - t < (Uint32)ms) { run(2); if (f()) return true; } return false; }; auto pull = [&](const char *w) { env(w, 1); run(6); env(w, 0); run(6); };
        auto tapped = [&](const char *b) { _putenv_s("XRMOCK_BUTTONS", b); run(5); _putenv_s("XRMOCK_BUTTONS", "0"); run(5); };
        auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->page; }; int skipped = 0, bad = 0; auto say = [&](const char *w, bool ok) { bad += !ok; std::printf("VR blade %s: %s\n", w, ok ? "ok" : "WRONG"); };
        auto spotOf = [&](float col, float row, V3 &w) { const auto &s = a.cur->scene; float d[3], c, r_, dist = 0; s.p.ray(col, row, d); const float o[3] = {s.p.eyeX, -s.p.horizon, s.p.dist}; if (!pick(s, o, d, c, r_, &dist)) return false; w = a.world(V3{d[0], d[1], d[2]} * (dist * a.px())); return true; };
        until([&] { static Uint32 t = 0; if (a.host.video() == ScummHost::Movie && SDL_GetTicks() - t > 1500) { t = SDL_GetTicks(); const int k = a.skips; tapped("8"); skipped += a.skips - k; } else if (a.room() && a.cur->snap->talker && SDL_GetTicks() - t > 900) { t = SDL_GetTicks(); tapped("4"); } return calm(); }, 45000);
        std::printf("VR blade: in control after %.0f s, %d films skipped, %d lines of speech\n", (SDL_GetTicks() - t0) / 1000.f, skipped, a.taps); say("start", calm()); if (!calm()) { snap("_nostart"); return 3; }
        if (room) { a.host.jumpToRoom(room); say("jump", until([&] { return a.room() && a.cur->snap->in(room) && calm(); }, 25000)); run(60); if (!calm()) { snap("_nojump"); return 3; } }
        if (std::getenv("RDS_EDGES")) {                  // the rims of the room, as somebody sees them who leans and looks around
            run(40); const struct { const char *n; float x, y, z, yaw, pitch; } v[] = {{"_e0home", 0, 0, 0, 0, 0}, {"_e1down", 0, .05f, .1f, 0, -38}, {"_e2left", -.3f, .05f, 0, 30, -12}, {"_e3right", .3f, .05f, 0, -30, -12}, {"_e4back", 0, .15f, .45f, 0, -15}};
            for (auto &k : v) { env("XRMOCK_HEADX", k.x); env("XRMOCK_HEADY", k.y); env("XRMOCK_HEADZ", k.z); env("XRMOCK_HEADYAW", k.yaw); env("XRMOCK_HEADPITCH", k.pitch); run(14); snap(k.n); } return 0;
        }
        {   // the frame around the room: there after one press, gone after the next
            const bool was = flatThings; auto sees = [&] { return a.room() && a.cur->scene.window > 0; }; a.doQuick(Vr::kThings); const bool one = until([&] { return a.room() && sees() == !was; }, 4000); run(20); snap("_switched"); a.doQuick(Vr::kThings); const bool two = until([&] { return a.room() && sees() == was; }, 4000);
            say("frame switches", one && two && flatThings == was); }
        run(40); snap("_home"); { int n = 0, near_ = 0, behind = 0, on = 0; for (int y = 60; y < 460; y += 80) for (int x = 60; x < 640; x += 104) { V3 w; if (!a.room() || !spotOf((float)x, (float)y, w)) continue; aim(w); run(5); ++n; auto away = [](V3 v) { return std::sqrt(dot(v, v)); }; const V3 hand = a.tilted(V3{.2f, -.3f, -.3f}); const bool right = a.hit.on && std::abs(a.hit.gx - x) < 5 && std::abs(a.hit.gy - y) < 5; near_ += right; behind += !right && a.hit.on && away(a.hit.at - hand) < away(w - hand) * .98f; on += a.onThing(); } std::printf("VR blade: %d of %d places hit where aimed, %d more are behind something for the hand, %d on things\n", near_, n, behind, on); say("pointing", near_ + behind >= n - 1 && near_ > 4); }
        int things = 0, lit = 0; const auto s0 = a.cur->snap; for (const auto &k : s0->objects) if (k.w * k.h < 90000 && things < 8) { V3 w; if (!a.room() || !spotOf(k.x + k.w * .5f, k.y + k.h * .5f, w)) continue; aim(w); run(12); ++things; if (a.onThing()) { ++lit; if (lit == 1) { run(10); snap("_thing"); } } } std::printf("VR blade: %d of %d things light up\n", lit, things);
        { const auto s = a.cur->snap; int n = 0, on = 0; for (std::size_t i = 0; i < s->actors.size(); ++i) { const auto &k = s->actors[i]; if (k.id > 999 || k.bx < 5 || k.bx + k.bw > 635 || k.bh < 30) continue; const auto &sc = a.cur->scene; float d[3]; sc.p.ray(k.bx + k.bw * .5f, k.by + k.bh * .3f, d); aim(a.world(V3{d[0], d[1], d[2]} * (s->solids[i].t * a.px()))); run(14); ++n; if (a.cur->snap->onActor == k.id) { ++on; run(8); if (on == 1) snap("_actor"); } } std::printf("VR blade: %d of %d people light up\n", on, n); }
        auto hero = [&] { V3 r_{}; if (a.room()) for (std::size_t i = 0; i < a.cur->snap->actors.size(); ++i) if (a.cur->snap->actors[i].id == a.cur->snap->ego) r_ = {(float)a.cur->snap->actors[i].x, (float)a.cur->snap->actors[i].y, a.cur->snap->solids[i].t}; return r_; };
        { const V3 h = hero(); bool went = false; for (int x : {320, 200, 440, 120, 520}) { V3 w; if (went || !a.room() || !spotOf((float)x, 400, w)) continue; aim(w); run(8); pull("XRMOCK_RIGHT_TRIGGER"); went = until([&] { const V3 q = hero(); return std::fabs(q.x - h.x) + std::fabs(q.y - h.y) > 12; }, 3500); } run(40); snap("_walked"); say("walking", went); until(calm, 8000); }
        { const auto c0 = a.cur && a.cur->snap ? a.cur->snap->cursor.pixels : std::vector<std::uint8_t>{}; pull("XRMOCK_RIGHT_GRIP"); run(60); snap("_gun"); const bool drew = a.room() && a.cur->snap->cursor.pixels != c0; pull("XRMOCK_RIGHT_GRIP"); run(60); std::printf("VR blade: the grip %s\n", drew ? "draws the gun" : "did nothing here"); }
        if (std::getenv("RDS_TALK")) {                   // talks to everybody until there are answers to choose from
            bool got = false; auto asks = [&] { return a.cur && a.cur->snap->page == RoomSnapshot::Answers && !a.cur->snap->ui.empty(); }; Uint32 t = 0; auto hush = [&] { if (a.room() && a.cur->snap->talker && SDL_GetTicks() - t > 700) { t = SDL_GetTicks(); tapped("4"); } };
            until(calm, 9000); std::vector<int> who; if (a.cur) for (const auto &k : a.cur->snap->actors) if (k.id != a.cur->snap->ego && k.id < 999) who.push_back(k.id);
            for (int go = 0; go < 3 && !got; ++go) for (int id : who) { if (got) break; const auto s = a.cur ? a.cur->snap : nullptr; if (!s) break; for (std::size_t i = 0; i < s->actors.size(); ++i) if (s->actors[i].id == id) { const auto &k = s->actors[i]; float d[3]; a.cur->scene.p.ray(k.bx + k.bw * .5f, k.by + k.bh * .3f, d); aim(a.world(V3{d[0], d[1], d[2]} * (s->solids[i].t * a.px()))); run(14); pull("XRMOCK_RIGHT_TRIGGER"); break; }
                Uint32 busy = SDL_GetTicks(); int said = a.taps; until([&] { hush(); if (!calm()) busy = SDL_GetTicks(); return asks() || SDL_GetTicks() - busy > 4000; }, 35000); got = asks(); said = a.taps - said; std::printf("VR blade: %d lines, ", said); std::printf("VR blade: talks to %d: %s\n", id, got ? "answers to choose from" : "none"); }
            say("answers", got); if (got) { run(60); snap("_answers"); const auto s = a.cur->snap; const int n = (int)s->ui.size(); const auto &u = s->ui[0]; int hits = 0; for (const auto &p : s->ui) { aim(a.pieceAt(p)); run(12); hits += a.onThing(); if (hits == 1) snap("_choice"); } aim(a.pieceAt(u)); run(20); pull("XRMOCK_RIGHT_TRIGGER");
                std::printf("VR blade: %d of %d answers light up\n", hits, n); say("choosing", hits && until([&] { return !asks() || a.cur->snap->talker; }, 4000)); for (int i = 0; i < 40; ++i) { until([&] { hush(); return calm(); }, 500); } }
        }
        if (until(calm, 8000)) { int bi = 0; for (int i = 0; i < (int)a.cur->snap->bar.size(); ++i) if (a.cur->snap->bar[i].id == ActBox) bi = i; const V3 b = a.buttonAtWorld(bi); aim(b); run(14); say("button", a.hit.button == bi); snap("_button"); pull("XRMOCK_RIGHT_TRIGGER"); const bool open = until([&] { return !a.cur; }, 3000); run(50); snap("_kia"); say("KIA opens", open); if (open) { V3 c[4]; a.flatScreen(c); auto sum = [&] { std::uint64_t h = 0; if (a.scr) for (int y = 40; y < 60; ++y) for (int x = 190; x < 460; ++x) h += a.scr->rgba[y * a.scr->w + x] & 0xFFFFFF; return h; }; const auto s1 = sum(); aim(a.pworld(c[0] + (c[1] - c[0]) * (100 / 640.f) + (c[2] - c[0]) * (24 / 480.f))); run(12); pull("XRMOCK_RIGHT_TRIGGER"); run(90); snap("_opt"); const auto s2 = sum(); if (a.cur == nullptr && !std::getenv("RDS_GRIM")) say("click in the KIA", s2 != s1); } tapped("8"); say("KIA closes", until(calm, 5000)); }
        env("XRMOCK_HEADX", .35f); env("XRMOCK_HEADY", .1f); run(20); snap("_right"); env("XRMOCK_HEADX", -.35f); env("XRMOCK_HEADZ", -.4f); run(20); snap("_left"); env("XRMOCK_HEADX", 0); env("XRMOCK_HEADY", 0); env("XRMOCK_HEADZ", 0);
        a.host.save(5); run(120); { std::vector<float> w = a.work; std::sort(w.begin(), w.end()); std::printf("VR blade: a picture takes %.1f ms, 1 in 100 more than %.1f ms\n", w.empty() ? 0 : w[w.size() / 2], w.empty() ? 0 : w[w.size() * 99 / 100]); }
        std::printf("VR blade: %d wrong\n", bad); return bad ? 3 : 0;
    }
    if (const char *w = std::getenv("RDS_WATCH")) {        // only watch, from beside the home position: a picture every few seconds
        env("XRMOCK_HEADX", .3f); env("XRMOCK_HEADY", .1f); const int step = std::atoi(w);
        if (const char *k = std::getenv("RDS_AIM")) { float x = 0, y = 0; std::sscanf(k, "%f,%f", &x, &y); aimAt({x, y, -2}); }     // where the hand points (metres, two metres away)
        for (int i = 0; i < 24; ++i) {
            while (SDL_GetTicks() - t0 < (Uint32)(step * (i + 1))) run(1);
            char n[16]; std::snprintf(n, sizeof n, "_w%02d", i); snap(n); std::printf("VR watch %02d: video %d, scenes skipped %d\n", i, a.host.video(), a.skips);
            if (const char *k = std::getenv("RDS_SCRIPT"); k && i == 1) a.host.jumpToRoom(std::atoi(k));
            if (const char *k = std::getenv("RDS_AIM"); k && *k == 'p' && a.cur) { int x, y, n = 0; for (const char *q = k; q && std::sscanf(q + 1, "%d,%d", &x, &y) == 2; q = std::strchr(q + 1, 'p')) if (n++ == i) { float d[3]; a.cur->scene.p.ray(x + .5f, y + .5f, d); a.point(a.anchor, unit(::turn(a.yaw, V3{d[0], d[1], d[2]}))); aimAt(a.hit.at); run(20); } }     // p83,106p203,106: room pixels, one for each picture
            if (const char *k = std::getenv("RDS_PULL"); k && (*k != '0' || !i)) { env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(6); }      // a pull of the trigger after each picture
            if (!a.cur) continue;
            const auto &q = a.cur->scene; std::printf("VR watch %02d: room %d flat %d actors %d text %d layers %d\n", i, q.room, q.flat, (int)q.actors.size(), (int)q.text.size(), (int)q.fixed.size());
        }
        return 0;
    }
    if (std::getenv("RDS_FIGHT")) {                        // The Last Crusade: a fist fight (a saved game in the middle of it) or the biplane (--room 70)
        for (int i = 0; i < 3000 && !(a.fighting() && jumped); ++i) { run(1); if (a.cur && !jumped && i > 200) { a.host.jumpToRoom(room); jumped = true; run(60); } }
        if (!a.fighting()) { std::puts("VR fight: none"); return 1; } run(90); snap("_fight"); int right = 0, tried = 0, moved = 0; const bool fists = a.cur->snap->fight == RoomSnapshot::Fists;
        auto who = [&](int id) { for (auto &k : a.cur->snap->actors) if (k.id == id) return k; return ActorSprite{}; };
        auto pull = [&](const char *what, char want, float col, float row, const char *b, float hold) { if (!a.fighting()) return; ++tried; aimAt(at(col, row)); run(20); const int n = a.blows; const auto p = who(fists ? a.cur->snap->ego : 10); env(b, 1); run(6); const char got = a.blows > n ? a.lastKey : '-'; const bool ok = got == want; if (tried == 1) snap("_blow"); run((int)hold); const auto q = who(fists ? a.cur->snap->ego : 10); env(b, 0); run(30);
            right += ok; moved += p.bx != q.bx || p.by != q.by || p.pixels != q.pixels; std::printf("VR %s: key %c, wanted %c, at %d,%d: hero %d,%d -> %d,%d\n", what, got, want, a.hit.gx, a.hit.gy, p.bx, p.by, q.bx, q.by); };
        const char *T = "XRMOCK_RIGHT_TRIGGER", *G = "XRMOCK_RIGHT_GRIP";
        if (fists) {
            auto spot = [&](float t, bool foe) { const auto me = who(a.cur->snap->ego), he = who(a.cur->snap->foe); return V3{(float)((foe ? he.bx + he.bw / 2 : me.bx - 14)), me.by + me.bh * t, foe == (he.x > me.x) ? 1.f : 0.f}; };
            const char *part[] = {"head", "belly", "legs"}; const float t[] = {.12f, .45f, .8f};
            for (int i = 0; i < 3; ++i) { const V3 p = spot(t[i], true); pull(part[i], (char)((p.z ? '9' : '7') - 3 * i), p.x, p.y, T, 14); }
            for (int i = 0; i < 3; ++i) { const V3 p = spot(t[i], true); pull("block", (char)('8' - 3 * i), p.x, p.y, G, 14); }
            const auto me = who(a.cur->snap->ego), he = who(a.cur->snap->foe); const bool r = he.x > me.x; pull("back", r ? '4' : '6', me.x + (r ? -30.f : 30.f), me.by + 20.f, T, 14);
        } else for (int i = 0; i < 6; ++i) {                         // hold the trigger: the plane comes to where the hand points
            const Pt to[] = {{60, 60}, {260, 60}, {260, 140}, {60, 140}, {160, 40}, {160, 130}}; auto off = [&] { const auto p = who(10); return std::hypot(p.bx + p.bw / 2.f - to[i].x, p.by + p.bh / 2.f - to[i].y); };
            aimAt(at(to[i].x + .5f, to[i].y + .5f)); run(20); const float was = off(); if (!who(10).bw || !a.fighting()) { std::puts("VR flight: over"); break; } env(T, 1); for (int k = 0; k < 400 && off() > 20; ++k) run(1); const float now = off(); if (!who(10).bw) { env(T, 0); std::puts("VR flight: over"); break; } snap(("_fly" + std::to_string(i)).c_str()); env(T, 0); run(20); ++tried; ++moved; right += now <= 26;
            std::printf("VR flight to %d,%d: %.0f dots away, then %.0f\n", to[i].x, to[i].y, was, now); }
        std::printf("VR fight: %d of %d keys right, the hero moved %d times: %s\n", right, tried, moved, right == tried && moved ? "ok" : "WRONG"); return right != tried;
    }
    // Full Throttle has no row of actions: hold the trigger and its badge appears.
    auto badges = [&] { return a.cur && (a.cur->snap->game == "ft" || a.cur->snap->game == "comi"); }; auto coin = [&] { return a.cur && a.cur->snap->game == "comi"; }; auto digs = [&] { return a.cur && (a.cur->snap->game == "dig" || a.cur->snap->game == "sky" || a.cur->snap->game == "sword1"); };
    auto gob = [&] { return a.cur && (a.cur->snap->game.rfind("gob", 0) == 0 || a.cur->snap->game == "kyra1"); };      // Goblins, Kyrandia: no verbs, a click does it all
    auto quiet = [&] { if (gob()) return a.cur->snap->inputOn; return a.cur && a.cur->snap->inputOn && (coin() ? !a.cur->snap->talker : a.cur->scene.text.empty()) && (badges() || digs() || byItself(a.cur->snap->game) ? a.cur->snap->page == RoomSnapshot::NoPage : a.loom() ? a.cur->snap->verbs.size() > 7 : !a.actions().empty()); };
    auto acts = [&] { std::vector<VerbButton> r = a.actions(); if (a.loom()) for (auto &b : a.cur->snap->verbs) if (b.id >= 1 && b.id <= 8) r.push_back(b); return r; };      // Loom: the threads of the distaff
    auto badge = [&] {
        auto until = [&](auto ok, int n) { for (int i = 0; i < n && !ok(); ++i) run(1); return ok(); };
        until(quiet, 600); if (!a.cur) return false; const auto s = a.cur->snap; std::vector<Pt> try_; for (auto &k : s->actors) if (k.id != s->ego && k.id < 1000 && k.bw < 160 * a.vs()) try_.push_back({k.bx + k.bw / 2, k.by + k.bh / 2}); for (auto &k : s->objects) if (k.usable && k.w >= 8 && k.h >= 8) try_.push_back({k.x + k.w / 2, k.y + k.h / 2});
        bool open = false, tap = false; int right = 0; auto part = [&](int x, int y) { aimAt(a.bAt + a.bRight * (x * a.kb()) - a.bUp * (y * a.kb())); run(30); const int g_ = a.cur && a.cur->snap->page == RoomSnapshot::Badge ? a.cur->snap->act : -1; std::printf("VR badge part %d,%d: action %d, mouse %d,%d from the middle\n", x, y, g_, a.hit.gx - a.cur->snap->badge.x, a.hit.gy - a.cur->snap->badge.y); return g_; };
        for (auto &p : try_) { if (p.x < s->camLeft + 10 || p.x > s->camLeft + a.vw() - 10) continue; aimAt(at(p.x + .5f, p.y + .5f)); run(14); if (!a.onThing()) continue; env("XRMOCK_RIGHT_TRIGGER", 1); if ((open = until([&] { return a.onBadge(); }, 160))) break; env("XRMOCK_RIGHT_TRIGGER", 0); run(20); until(quiet, 400); }
        if (open && coin()) { run(20); snap("_badge"); right += part(-40, -40) == 7; snap("_fist"); right += part(38, -22) == 9; right += part(0, 0) == 0; right += part(0, -30) == 8; env("XRMOCK_RIGHT_TRIGGER", 0); tap = until([&] { return a.cur && (!a.cur->scene.text.empty() || !a.cur->snap->inputOn); }, 600); run(30); snap("_look"); }      // hand, parrot, none, eyes
        else if (open) { run(20); snap("_badge"); right += part(-33, -6) == 9; snap("_fist"); right += part(33, -6) == 5; right += part(0, -21) == 10; right += part(0, -35) == 8; env("XRMOCK_RIGHT_TRIGGER", 0); tap = until([&] { return a.cur && (!a.cur->scene.text.empty() || !a.cur->snap->inputOn); }, 600); snap("_look"); } else snap("_nobadge");
        std::printf("VR badge: opened %d, %d of 4 parts right, looking at the thing did something %d: %s\n", open, right, tap, open && right == 4 && tap ? "ok" : "WRONG");
        for (int i = 0; i < 12 && !until(quiet, 150); ++i) a.host.key(Key::Period); env("XRMOCK_RIGHT_GRIP", 1); run(6); env("XRMOCK_RIGHT_GRIP", 0); const bool box = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::Box; }, 200); run(20);
        if (box) {
            int all = 0, on = 0; const auto ui = a.cur->snap->ui; for (auto &p : ui) if (coin() ? p.id > 1000 && p.w <= 200 : p.id < 27) { aimAt(a.pieceAt(p)); run(14); ++all; on += a.onThing(); } snap("_box"); env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); const bool held = until([&] { return a.cur && a.cur->snap->cursor.w > 0; }, 100);
            env("XRMOCK_AIM_YAW", -60); env("XRMOCK_AIM_PITCH", 20); run(10); const bool shut = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::NoPage; }, 200); aimAt(at(a.centre() + a.cur->scene.p.eyeX, 100)); run(20); snap("_held");
            std::printf("VR skull: opened, %d of %d things react, taken in the hand %d, closed %d: %s\n", on, all, held, shut, all && on == all && held && shut ? "ok" : "WRONG"); return open && right == 4 && tap && all && on == all && held && shut;
        }
        std::puts("VR skull: did not open (nothing in it yet?)"); return open && right == 4 && tap;
    };
    // The Dig: one pull does something with the thing; the grip opens the box, a press beside it closes it; a thing from it can be carried.
    auto digging = [&] {
        auto until = [&](auto ok, int n) { for (int i = 0; i < n && !ok(); ++i) run(1); return ok(); };
        auto pull = [&](const char *k) { env(k, 1); run(6); env(k, 0); run(6); };
        until(quiet, 600); if (!a.cur) return false; const auto s = a.cur->snap; bool did = false; int tried = 0; const bool bs = s->game == "sword1", sky = s->game == "sky" || bs;      // there the grip uses a thing; its bag has a button only
        for (auto &k : s->objects) { const int x = k.x + k.w / 2, y = k.y + k.h / 2; if (did || tried > 5 || !k.usable || k.w < 8 || k.h < 8 || x < s->camLeft + 10 || x > s->camLeft + a.vw() - 10) continue;
            aimAt(at(x + .5f, y + .5f)); run(14); if (!a.onThing()) continue; ++tried; if (tried == 1) snap("_thing"); pull("XRMOCK_RIGHT_TRIGGER"); did = until([&] { return a.cur && (!a.cur->scene.text.empty() || !a.cur->snap->inputOn); }, sky ? 260 : 500); std::printf("VR dig: a pull on object %d at %d,%d (mouse %d,%d): %s\n", k.id, x, y, a.hit.gx + a.cur->snap->camLeft, a.hit.gy, did ? "it answers" : "nothing"); if (did) snap("_said"); until(quiet, 100); }
        for (int i = 0; i < 12 && !until(quiet, 150); ++i) a.host.key(Key::Period);
        aimAt(at(a.centre() + a.cur->scene.p.eyeX, 60)); run(10); if (sky) a.openBox(); else pull("XRMOCK_RIGHT_GRIP"); const bool open = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::Box; }, 200); run(20); if (!open) snap("_nobox");
        int all = 0, on = 0; bool shut = false, held = false, carried = false, again = false, away = false; if (open) {
            const auto ui = a.cur->snap->ui; const UiPiece *thing = nullptr; for (auto &p : ui) if (sky ? p.id < 46 || p.id > 62 : p.id >= 1000 && p.w <= 100) { aimAt(a.pieceAt(p)); run(14); ++all; on += a.onThing(); thing = &p; } snap("_box");
            auto aside = [&] { env("XRMOCK_AIM_YAW", -60); env("XRMOCK_AIM_PITCH", 20); run(10); }; aside(); pull("XRMOCK_RIGHT_TRIGGER"); shut = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::NoPage; }, 200);
            aimAt(at(a.centre() + a.cur->scene.p.eyeX, 60)); run(20); a.openBox(); again = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::Box; }, 200); run(20);
            if (thing) { aimAt(a.pieceAt(*thing)); run(14); pull(sky && !bs ? "XRMOCK_RIGHT_GRIP" : "XRMOCK_RIGHT_TRIGGER"); held = until([&] { return a.cur && a.cur->snap->cursor.w > 0 && !a.cur->snap->label; }, 150); snap("_taken"); }
            aside(); carried = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::NoPage; }, 200) && a.cur->snap->cursor.w > 0 && !a.cur->snap->label;
            aimAt(at(a.centre() + a.cur->scene.p.eyeX, 100)); run(20); snap("_held"); if (!sky) pull("XRMOCK_RIGHT_GRIP"); away = sky || until([&] { return a.cur && (a.cur->snap->cursor.w == 0 || a.cur->snap->page == RoomSnapshot::Box); }, 200); run(20);
            for (int i = 0; i < 3 && a.cur && a.cur->snap->page == RoomSnapshot::Box; ++i) { aside(); pull("XRMOCK_RIGHT_TRIGGER"); run(40); }
        }
        const bool ok = did && open && all && on == all && shut && again && held && carried && away;
        std::printf("VR dig: a pull did something %d; box: opened by the grip %d, %d of %d things react, closed %d, opened by its button %d, taken in the hand %d, carried out %d, grip puts it away %d: %s\n", did, open, on, all, shut, again, held, carried, away, ok ? "ok" : "WRONG"); return ok;
    };
    // The Dig, alone (RDS_TALK=1): a talk with one of the others: the pictures of its subjects react, one is chosen, a press beside them ends it.
    auto talking = [&] {
        if (a.cur && a.cur->snap->game == "ihnm") {      // its verbs are on the panel, and so are the answers
            auto until = [&](auto ok, int ms) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < (Uint32)ms) { run(2); if (ok()) return true; } return false; }; auto asks = [&] { return a.room() && a.cur->snap->asking; }; auto calm = [&] { return a.room() && a.cur->snap->inputOn && !a.cur->snap->asking && a.cur->scene.text.empty(); };
            auto button = [&](int id) { for (const auto b : std::vector<VerbButton>(a.cur->snap->verbs)) if (b.id == id) { V3 c[4]; a.panel(c); const float u = (b.x + b.w * .3f) / a.vw(), v = ((b.y + b.h * .5f) / a.vh() - a.split()) / (1 - a.split()); aimAt(a.pworld(c[0] + (c[1] - c[0]) * u + (c[2] - c[0]) * v)); run(12); const bool on = a.hit.on && std::abs(a.hit.gx - b.x - b.w * .3f) < 3 && std::abs(a.hit.gy - b.y - b.h * .5f) < 3; env("XRMOCK_RIGHT_TRIGGER", 1); run(8); env("XRMOCK_RIGHT_TRIGGER", 0); run(8); return on; } return false; };
            until(calm, 6000); bool begun = false; const auto s = a.cur->snap; for (auto &k : s->actors) { if (begun || k.id == s->ego || k.id >= 16384 || k.bh < 40) continue; for (int i = 0; i < 20 && !until(calm, 700); ++i) a.host.key(Key::Period); if (!button(6)) { std::puts("VR talk: verb not reached"); continue; } aimAt(at(k.bx + k.bw * .5f, k.by + k.bh * .4f)); run(14); std::printf("VR talk: with %d, pointer on %d\n", k.id, a.cur->snap->onActor); env("XRMOCK_RIGHT_TRIGGER", 1); run(8); env("XRMOCK_RIGHT_TRIGGER", 0); for (int i = 0; i < 25 && !begun; ++i) { begun = until(asks, 700); if (!begun) a.host.key(Key::Period); } }
            snap("_answers"); int turns = 0, on = 0, lines = 0; for (; begun && turns < 6 && asks(); ++turns) { std::vector<VerbButton> l; for (auto &b : a.cur->snap->verbs) if (b.id >= 200) l.push_back(b); lines += (int)l.size(); if (l.empty()) break; on += button(l[turns % l.size()].id); until([&] { return !asks(); }, 1500); if (!turns) { run(40); snap("_reply"); } for (int i = 0; i < 25 && !until([&] { return asks() || calm(); }, 700); ++i) a.host.key(Key::Period); }
            const bool ok = begun && turns && on == turns; std::printf("VR talk: began %d, %d turns, %d lines seen, %d reached by the laser, now %s: %s\n", begun, turns, lines, on, asks() ? "still asked" : calm() ? "free again" : "busy", ok ? "ok" : "WRONG"); return ok ? 0 : 3;
        }
        auto until = [&](auto ok, int n) { for (int i = 0; i < n && !ok(); ++i) run(1); return ok(); };
        auto pull = [&] { env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(6); }; const bool bs = a.cur && a.cur->snap->game == "sword1", sky = a.cur && a.cur->snap->game == "sky" || bs; auto answers = [&] { return a.cur && a.cur->snap->page == RoomSnapshot::Answers && (!bs || a.cur->snap->inputOn); };
        auto wait_ = [&](auto ok) { for (int i = 0; i < 40 && !until(ok, 60); ++i) if (a.cur && !a.cur->snap->inputOn) a.host.key(Key::Period); return ok(); };
        until(quiet, 600); bool talk = false; const auto s = a.cur->snap;
        for (auto &k : s->actors) { if (talk || k.id == s->ego || k.id < 3 || k.id > 5) continue; aimAt(at(k.bx + k.bw * .5f, k.by + k.bh * .5f)); run(14); if (!a.onThing()) continue; pull(); talk = wait_(answers); }
        if (sky) for (int i = 0; i < 6 && !talk; ++i) { const RoomObject *who = nullptr; const auto n = a.cur->snap; for (auto &k : n->objects) for (auto &q : n->actors) if (q.id == k.id && q.id != n->ego && q.bh > 45 && q.bw < (bs ? 120 : 50)) who = &k; if (!who) { run(30); continue; } float X = who->x + who->w * .5f, Y = who->y + who->h * .4f; const float x0 = X, y0 = Y; for (int j = 0; j < 8; ++j) { aimAt(at(X, Y)); run(6); if (std::abs(a.hit.gx - x0) < 3 && std::abs(a.hit.gy - y0) < 3) break; X += (x0 - a.hit.gx) * .8f; Y += (y0 - a.hit.gy) * .8f; } run(6); if (bs) pull(); else { env("XRMOCK_RIGHT_GRIP", 1); run(6); env("XRMOCK_RIGHT_GRIP", 0); } talk = until([&] { return a.cur && !a.cur->snap->inputOn; }, 240) && wait_(answers); }      // somebody as tall as the hero
        run(30); int all = 0, on = 0; bool said = false, back = false, over = false;
        if (talk) {
            const auto ui = a.cur->snap->ui; const UiPiece *one = nullptr; for (auto &p : ui) if (sky || (p.id >= 1000 && p.id != 1618)) { aimAt(a.pieceAt(p)); run(12); ++all; on += a.onThing(); if (!one || sky) one = &p; } snap("_answers");
            if (one) { aimAt(a.pieceAt(*one)); run(12); pull(); } said = until([&] { return a.cur && (!a.cur->scene.text.empty() || !a.cur->snap->inputOn); }, 300); snap("_reply"); run(60); back = wait_(answers); run(20);
            if (sky) for (int i = 0; i < 12 && answers(); ++i) { const UiPiece *way = &a.cur->snap->ui.back(); if (bs) for (auto &p : a.cur->snap->ui) if (p.id == 200) way = &p; aimAt(a.pieceAt(*way)); run(12); pull(); run(40); wait_([&] { return answers() || (a.cur && a.cur->snap->inputOn && a.cur->scene.text.empty()); }); }      // no way out but to talk
            else { aimAt(at(a.centre() + a.cur->scene.p.eyeX, 60)); run(12); pull(); } over = until([&] { return a.cur && a.cur->snap->page == RoomSnapshot::NoPage && a.cur->snap->inputOn; }, 400); snap("_after");
        } else snap("_notalk");
        const bool ok = talk && all && on == all && said && (back || sky) && over; std::printf("VR talk: began %d, %d of %d subjects react, answered %d, more to ask %d, ended by a press beside %d: %s\n", talk, on, all, said, back, over, ok ? "ok" : "WRONG"); return ok ? 0 : 3;
    };
    // Loom: a pull takes a look (the thing appears on the panel), the grip uses it, a pull on a thread plays its note.
    auto weaving = [&] {
        auto until = [&](auto ok, int n) { for (int i = 0; i < n && !ok(); ++i) run(1); return ok(); };
        auto pull = [&](const char *k) { env(k, 1); run(6); env(k, 0); };
        auto calm = [&] { for (int i = 0; i < 12 && !until(quiet, 150); ++i) a.host.key(Key::Period); run(60); };
        auto below = [&] { std::uint64_t h = 1469598103934665603ull; if (a.cur && a.scr) for (int y = (int)(a.split() * a.scr->h); y < a.scr->h; ++y) for (int x = 0; x < a.scr->w; ++x) h = (h ^ a.scr->rgba[y * a.scr->w + x]) * 1099511628211ull; return h; };
        bool look = false, used = false, note = false; int tried = 0; calm(); const auto s = a.cur->snap; const int r0 = s->room;
        for (auto &k : s->objects) { const int x = k.x + k.w / 2, y = k.y + k.h / 2; if (!k.usable || tried > 5 || (look && used) || a.cur->snap->room != r0 || x < a.cur->snap->camLeft + 10 || x > a.cur->snap->camLeft + 310) continue;
            aimAt(at(x + .5f, y + .5f)); run(14); if (!a.onThing()) continue; ++tried; auto h = below(); pull("XRMOCK_RIGHT_TRIGGER"); const bool l = until([&] { return below() != h; }, 300); run(10); if (l && !look) snap("_look"); look |= l; calm();
            if (a.cur->snap->room != r0) break; aimAt(at(x + .5f, y + .5f)); run(14); if (!a.onThing()) continue; pull("XRMOCK_RIGHT_GRIP"); const bool u = until([&] { return !a.cur || !a.cur->snap->inputOn || a.cur->snap->talker || !a.cur->scene.text.empty() || a.cur->snap->room != r0; }, 500); if (u && !used) snap("_use"); used |= u; calm(); }
        for (auto &b : acts()) { if (b.id != 2) continue; V3 q[4]; a.panel(q); aimAt(a.pworld(q[0] + (q[1] - q[0]) * ((b.x + b.w * .5f) / a.vw()) + (q[2] - q[0]) * (((b.y + b.h * .5f) / a.vh() - a.split()) / (1 - a.split())))); run(14); const auto h = below(); pull("XRMOCK_RIGHT_TRIGGER"); note = until([&] { return below() != h; }, 200); snap("_note"); break; }
        { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 4500) run(1); }     // a draft with one thread is given up after three seconds
        calm(); const bool ok = look && used && note; std::printf("VR distaff: tried %d things, look %d, use %d, a note %d: %s\n", tried, look, used, note, ok ? "ok" : "WRONG"); return ok;
    };
    // The pointer shows what can be used: over every such object of the room that the hand can see, and over every action.
    auto pointer = [&] {
        a.anchor = a.home; int yes = 0, edges = 0, n_ = 0, verbs = 0, vn = 0, blocked = 0; bool shown = false;
        bool lost = false; auto control = [&] { if (lost) return; int calm = 0; for (int i = 0; i < 900 && calm < 20 && !(a.cur && a.cur->snap->asking && i > 60); ++i) { run(1); calm = quiet() ? calm + 1 : 0; if (i % 60 == 59) a.host.key(a.cur && a.cur->snap->skippable ? Key::Escape : Key::Period); } if (calm < 20 && !(a.cur && a.cur->snap->asking)) { lost = true; snap("_lost"); std::printf("VR pointer: the player never got control back, room %d\n", a.cur ? a.cur->snap->room : -1); } };
        if (!a.cur || a.cur->snap->page != RoomSnapshot::Box) control();
        if (a.cur && a.cur->snap->page == RoomSnapshot::Box) { env("XRMOCK_AIM_YAW", -60); run(10); env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(20); lost = false; control(); }
        const auto obj = a.cur->snap->objects;
        for (auto &k : obj) { int cx = k.x + k.w / 2, cy = k.y + k.h / 2; const int L = a.cur->snap->camLeft;
            if (!k.area.empty()) { int best = 1 << 30; const int mx = k.w / 2, my = k.h / 2; for (int y = 1; y + 1 < k.h; ++y) for (int x = 1; x + 1 < k.w; ++x) { const std::size_t i = (std::size_t)y * k.w + x; if (const int d = (x - mx) * (x - mx) + (y - my) * (y - my); d < best && k.area[i] && k.area[i - 1] && k.area[i + 1] && k.area[i - k.w] && k.area[i + k.w]) { best = d; cx = k.x + x; cy = k.y + y; } } }      // a hollow shape: not its middle
             if (!k.usable || k.w < 8 || k.h < 8 || cx < L + 20 || cx > L + (int)a.vw() - 20 || cy > a.cur->snap->h - 6 || n_ > 7) continue;
            control(); if (lost || !a.cur || a.cur->snap->asking) break; a.point(a.anchor, unit(at(cx + .5f, cy + .5f) - a.anchor)); if (!a.hit.on) continue; aimAt(a.hit.at); run(14);
            if (std::abs(a.hit.gx + a.cur->snap->camLeft - cx) > 2 || std::abs(a.hit.gy - a.cur->snap->viewTop - cy) > 2) { ++blocked; continue; } ++n_; if (a.onThing()) { ++yes; edges += a.edged > 0; if (!shown) { shown = true; run(12); snap("_thing"); } } else { const auto &q = *a.cur->snap; std::printf("VR pointer: not on object %d at %d,%d but at %d,%d (on %d), room %d input %d, the game says object %d actor %d, text %d\n", k.id, cx, cy, a.hit.gx + q.camLeft, a.hit.gy - q.viewTop, a.hit.on, q.room, q.inputOn, q.onObject, q.onActor, (int)a.cur->scene.text.size()); } }
        if (a.cur && a.cur->snap->asking) {                // a choice of answers: they react, the room does not
            int no = 0, all = 0, line = 0, lines = 0; const auto s = a.cur->snap; for (auto &k : s->objects) if (k.usable && k.w >= 8 && k.h >= 8 && all < 6) { aimAt(at(k.x + k.w * .5f, k.y + k.h * .5f)); run(14); if (a.inRoom(a.hit)) { ++all; no += !a.onThing(); } }
            V3 q[4]; a.panel(q); for (auto &b : s->verbs) if (b.text && b.y >= s->viewTop + s->h && lines < 3) { aimAt(a.pworld(q[0] + (q[1] - q[0]) * ((b.x + b.w * .5f) / a.vw()) + (q[2] - q[0]) * (((b.y + b.h * .5f) / a.vh() - a.split()) / (1 - a.split())))); run(14); ++lines; line += a.onThing(); }
            snap("_answers"); std::printf("VR pointer: answers to choose from: %d of %d lines grow, %d of %d objects stay quiet: %s\n", line, lines, no, all, line == lines && no == all ? "ok" : "WRONG"); return;
        }
        control(); V3 q[4]; a.panel(q); for (auto &b : acts()) { if (++vn > 3) break; aimAt(a.pworld(q[0] + (q[1] - q[0]) * ((a.pointerGame() ? a.buttonAt(vn - 1) : b.x + b.w * .5f) / a.vw()) + (q[2] - q[0]) * (a.pointerGame() ? .5f : ((b.y + b.h * .5f) / a.vh() - a.split()) / (1 - a.split())))); run(14); verbs += a.onThing(); if (!a.onThing()) std::printf("VR pointer: not on action %d at %d,%d %dx%d but at %d,%d (on %d), room %d input %d\n", b.id, b.x, b.y, b.w, b.h, a.hit.gx, a.hit.gy, a.hit.on, a.cur->snap->room, a.cur->snap->inputOn); }
        std::printf("VR pointer: grows on %d of %d usable objects (%d with a border, %d more behind something nearer to the hand) and %d of %d actions: %s\n", yes, n_, edges, blocked, verbs, std::min(vn, 3), yes == n_ && verbs == std::min(vn, 3) ? (n_ ? "ok" : "ok, but nothing to use in this room") : "WRONG");
    };
    // Sam & Max: the box opens in front of the player, what is in it reacts, a press beside it closes it; then a talk with Max.
    auto boxes = [&] {
        if (!a.pointerGame()) return;
        auto until = [&](auto ok, int n) { for (int i = 0; i < n && !ok(); ++i) run(1); return ok(); };
        auto pull = [&] { env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(12); };
        auto react = [&](const char *n) { int all = 0, on = 0; const auto ui = a.cur->snap->ui; for (auto &p : ui) if (p.w <= 100 && p.id != 1 && !(p.id >= 1064 && p.id <= 1067)) { aimAt(a.pieceAt(p)); run(10); ++all; on += a.onThing(); } snap(n); return std::pair<int, int>{on, all}; };
        a.anchor = a.home; until([&] { return a.cur->snap->inputOn && !a.cur->snap->bar.empty(); }, 600);
        a.openBox(); const bool open = until([&] { return a.cur->snap->page == RoomSnapshot::Box; }, 200); run(20); const auto b = react("_box");
        for (auto &p : a.cur->snap->ui) if (p.id == 883 || p.id == 880) { aimAt(a.pieceAt(p)); run(10); } env("XRMOCK_AIM_YAW", -60); env("XRMOCK_AIM_PITCH", 20); run(10); pull(); const bool shut = until([&] { return a.cur->snap->page == RoomSnapshot::NoPage; }, 200);
        std::printf("VR box: opened %d, %d of %d things react, closed %d: %s\n", open, b.first, b.second, shut, open && b.second && b.first == b.second && shut ? "ok" : "WRONG"); if (a.cur->snap->where) return;      // Sierra: nobody to talk to like Max
        a.host.act(ActTalk); until([&] { return a.cur->snap->act == ActTalk; }, 200); for (auto &k : a.cur->snap->actors) if (k.id == 3) { a.steps = {{Vr::Step::Move, k.bx + k.bw / 2 - a.cur->snap->camLeft, k.by + k.bh / 2}, {Vr::Step::Click, 0, 0}}; break; }
        for (int i = 0; i < 20 && a.cur->snap->page != RoomSnapshot::Answers; ++i) { until([&] { return a.cur->snap->page == RoomSnapshot::Answers; }, 60); if (a.cur->snap->page != RoomSnapshot::Answers) a.host.key(Key::Period); }
        const bool talk = a.cur->snap->page == RoomSnapshot::Answers; run(30); const auto t = react("_answers"); pull(); const bool said = until([&] { return a.cur->snap->page != RoomSnapshot::Answers || !a.cur->scene.text.empty() || !a.cur->snap->inputOn; }, 200); snap("_reply");
        std::printf("VR answers: shown %d, %d of %d react, chosen %d: %s\n", talk, t.first, t.second, said, talk && t.second && t.first == t.second && said ? "ok" : "WRONG");
    };
    if (room) {
        while (SDL_GetTicks() - t0 < 30000 && ready < 20) { run(1); if ((a.cur || a.host.video() == ScummHost::Movie) && !jumped) { a.host.jumpToRoom(room); jumped = true; } else if (a.cur && a.cur->snap->in(room)) ++ready; }
        if (ready < 20) { std::puts("VR room did not appear"); return 1; }
        snap("_home"); env("XRMOCK_HEADX", -.35f); env("XRMOCK_HEADY", .1f); snap("_left"); env("XRMOCK_HEADX", .35f); snap("_right");
        env("XRMOCK_HEADX", 0); env("XRMOCK_HEADY", 0); const bool was = a.build.surround(); _putenv_s("XRMOCK_BUTTONS", "4096"); run(6); _putenv_s("XRMOCK_BUTTONS", "0"); run(60); snap("_toggled");
        if (std::getenv("RDS_BOXES")) boxes(); else pointer();
        if (gob()) {                                         // a pull of the trigger on the floor sends the goblin there, the grip is the right button
            auto ego = [&] { for (auto &k : a.cur->snap->actors) if (k.id == a.cur->snap->ego) return Pt{k.x, k.y}; return Pt{-1, -1}; }; const Pt p = ego(); bool went = false; int tried = 0;
            for (int x = 40; x < 300 && !went; x += 60, ++tried) { aimAt(at(x + .5f, a.cur->snap->h - 34.5f)); run(20); env("XRMOCK_RIGHT_TRIGGER", 1); run(8); env("XRMOCK_RIGHT_TRIGGER", 0); for (int i = 0; i < 240 && !went; ++i) { run(1); const Pt q = ego(); went = std::abs(q.x - p.x) + std::abs(q.y - p.y) > 8; } }
            const int g0 = a.rights; env("XRMOCK_RIGHT_GRIP", 1); run(8); env("XRMOCK_RIGHT_GRIP", 0); run(40); snap("_grip");
            std::printf("VR goblins: the trigger sends the goblin (%d tries): %s, the grip clicks right: %s\n", tried, went ? "ok" : "WRONG", a.rights > g0 ? "ok" : "WRONG");
        }
        std::printf("VR room %d ok; left stick click: surround %s -> %s\n", room, was ? "on" : "off", a.build.surround() ? "on" : "off"); bool bad = was == a.build.surround();
        {   // held: smooth pictures or the original pixels, and nothing else changes
            const bool look = smoothLook, bend = a.build.surround(); _putenv_s("XRMOCK_BUTTONS", "4096"); for (const Uint32 t = SDL_GetTicks(); SDL_GetTicks() - t < 1100;) run(1); _putenv_s("XRMOCK_BUTTONS", "0"); run(60); snap("_look");
            const bool ok = smoothLook != look && a.build.surround() == bend && a.cur && a.cur->scene.curved == smoothLook; toggleLook(); run(60); std::printf("VR left stick held: pictures %s -> %s: %s\n", look ? "smooth" : "original", look ? "original" : "smooth", ok ? "ok" : "WRONG"); bad |= !ok;
        }
        if (a.cur && !a.cur->scene.deep) {   // flat cut-outs: nobody has sides or a rounded front any more; and back
            auto sides = [&] { std::size_t n = 0; for (auto *l : {&a.cur->scene.fixed, &a.cur->scene.actors}) for (auto &m : *l) for (auto &v : m.v) n += v.shade < 1; for (auto &m : a.cur->scene.actors) n += m.bulge > 0; return n; };
            const std::size_t n0 = sides(); a.doQuick(Vr::kThings); run(60); const bool on = a.cur->scene.cards && flatThings; const std::size_t n1 = sides(); env("XRMOCK_HEADX", .35f); snap("_flat"); env("XRMOCK_HEADX", 0);
            a.doQuick(Vr::kThings); run(60); const std::size_t n2 = sides(); const bool ok = on && n0 && !n1 && n2 && !a.cur->scene.cards; std::printf("VR flat things: sides %d -> %d -> %d: %s\n", (int)n0, (int)n1, (int)n2, ok ? "ok" : "WRONG"); bad |= !ok;
        }
        return bad ? 3 : 0;
    }
    while (SDL_GetTicks() - t0 < 50000 && ready < 130) { run(2); if (a.room() && a.cur->snap->inputOn && (badges() || digs() || byItself(a.cur->snap->game) ? a.cur->snap->page == RoomSnapshot::NoPage : a.split() < .9f && !acts().empty())) { ++ready; } else { ready = 0; if (a.cur && a.cur->snap->skippable) {
            static bool tried = false;                     // once: everything but the trigger must leave the scene alone
            if (!tried && a.sceneSince && SDL_GetTicks() - a.sceneSince > Vr::kScene) {
                tried = true; const int k0 = a.skips + a.taps + a.rights; const float m = a.metres; for (const char *g : {"XRMOCK_RIGHT_GRIP", "XRMOCK_LEFT_GRIP"}) { env(g, 1); run(5); env(g, 0); run(5); }
                for (const char *t : {"XRMOCK_RIGHT_TRIGGER", "XRMOCK_LEFT_TRIGGER"}) { env(t, 1); run(5); env(t, 0); run(5); }
                for (const char *b : {"4", "1", "2"}) { _putenv_s("XRMOCK_BUTTONS", b); run(6); _putenv_s("XRMOCK_BUTTONS", "0"); run(4); }
                _putenv_s("XRMOCK_BUTTONS", "8"); run(45); _putenv_s("XRMOCK_BUTTONS", "0"); run(4);
                std::printf("VR scene in room %d: grips and buttons skipped or clicked %d times, holding Y changed the size %.2f -> %.2f\n", a.cur ? a.cur->snap->room : -1, a.skips + a.taps + a.rights - k0, m, a.metres); a.metres = Vr::kNormal; a.lifeSize = false; a.anchor = a.home; if (!a.cur) continue;
                {   // looking away in a scene whose picture had scrolled before: the room stays
                    while (a.cur && SDL_GetTicks() - a.camAt < 750) run(1); if (!a.cur) continue;
                    const int r0 = a.cur->snap->room, c0 = a.cur->snap->camLeft; a.aimCam = c0 - 100; const float y0 = a.yaw; const Uint32 t1 = SDL_GetTicks(); env("XRMOCK_HEADYAW", 70); while (SDL_GetTicks() - t1 < 500) run(1);
                    const bool same = a.cur && a.cur->snap->room == r0 && a.cur->snap->camLeft == c0; std::printf("VR scene, looking away: the room turned %.2f: %s\n", a.yaw - y0, !same ? "the game went on, not measured" : a.yaw == y0 ? "ok" : "WRONG"); env("XRMOCK_HEADYAW", 0); run(4); if (!a.cur) continue;
                }
            }
            const int was = a.skips; _putenv_s("XRMOCK_BUTTONS", "8"); run(4); _putenv_s("XRMOCK_BUTTONS", "0"); run(4); if (a.skips != was && a.cur) std::printf("VR scene in room %d: Y tapped, skip sent\n", a.cur->snap->room); } else if (SDL_GetTicks() - t0 > 25000 && SDL_GetTicks() / 300 % 2) a.host.key(Key::Escape); }
        static int said = -1; if (a.cur) { const auto &q = *a.cur->snap; const int now = q.room * 8 + q.inputOn * 4 + q.skippable * 2 + (a.scr && a.scr->overlay); if (now != said) { said = now; std::printf("VR %u ms: room %d, player in control %d, can be skipped %d, menu %d\n", SDL_GetTicks() - t0, q.room, q.inputOn, q.skippable, now & 1); } }
        static int stuck = 0; const bool page = a.room() && !a.cur->snap->pointer && a.cur->snap->game != "ihnm" && a.cur->snap->h >= 200 && a.cur->snap->inputOn && !a.cur->snap->objects.empty(); stuck = page ? stuck + 1 : 0; // a page with boxes to tick (Monkey Island 2, difficulty)
        if (stuck && stuck % 40 == 0) {
            const auto k = a.cur->snap->objects[stuck / 40 % a.cur->snap->objects.size()]; const int from = a.cur->snap->room; aimAt(at(k.x + k.w * .5f, k.y + k.h * .5f)); run(6); snap("_page");
            env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(60); std::printf("VR page %d: trigger on object %d at %d,%d (hit %d,%d) -> room %d\n", from, k.id, k.x, k.y, a.hit.gx, a.hit.gy, a.cur ? a.cur->snap->room : -1);
        } }
    std::printf("VR first playable room: %d after %u ms\n", a.cur ? a.cur->snap->room : -1, SDL_GetTicks() - t0); if (ready < 130) return 1;
    snap("_home"); if (std::getenv("RDS_TALK")) return talking();
    int bad = 0, n = 0; // pointing at a pixel must select that pixel
    a.home = a.anchor = {}; const V3 eye = a.anchor;
    for (int y = 3; y < a.cur->snap->h; y += 9) for (int x = 3; x < a.cur->snap->w; x += 13) { a.point(eye, unit(at(x + .5f, y + .5f) - eye)); ++n; if (!a.hit.on || a.hit.gx + a.cur->snap->camLeft != x || a.hit.gy - a.cur->snap->viewTop != y) { V3 c[4]; a.panel(c); float u, v, t; if (!Vr::onQuad(c, {}, unit(at(x + .5f, y + .5f) - eye), u, v, t)) ++bad; } }
    std::printf("VR pointing: %d of %d wrong\n", bad, n);
    auto ego = [&] { for (auto &k : a.cur->snap->actors) if (k.id == a.cur->snap->ego) return Pt{k.x, k.y}; return Pt{-1, -1}; };
    // Hold on something in the room, move to a verb, let go: the game must act on it. Tries verbs until the hero answers.
    bool answered = false; int tried = 0; if (badges()) answered = badge(); else if (digs()) answered = digging(); else if (a.loom()) answered = weaving(); else
    for (int o = 0; o < (int)a.cur->snap->objects.size() && !answered && tried < 4; ++o) {
        const auto k = a.cur->snap->objects[o]; const int cx = k.x + k.w / 2, cy = k.y + k.h / 2, L = a.cur->snap->camLeft, S = a.cur->snap->scale();
        if (k.w < 12 * S || k.h < 8 * S || k.w > 160 * S || cx < L + 30 * S || cx > L + 290 * S || cy < 8 * S || cy > a.cur->snap->h - 8 * S || (k.area.size() == (std::size_t)k.w * k.h && !k.area[(std::size_t)(cy - k.y) * k.w + cx - k.x])) continue;
        for (int turn = 0; turn < 2 && !answered; ++turn, ++tried) {
            if (a.actions().empty()) break;
            { float d[3]; a.cur->scene.p.ray(cx + .5f, cy + .5f, d); a.point(a.anchor, unit(::turn(a.yaw, V3{d[0], d[1], d[2]}))); if (!a.hit.on) break; aimAt(a.hit.at); } run(15); env("XRMOCK_RIGHT_TRIGGER", 1); run(30);
            if (!a.wheel.open) { std::printf("VR wheel did NOT open: object %d at %d,%d hit %d at %d,%d in room %d, actions %d, input %d, steps %d\n", k.id, cx, cy, a.hit.on, a.hit.gx, a.hit.gy, a.inRoom(a.hit), (int)a.actions().size(), a.cur->snap->inputOn, (int)a.steps.size()); env("XRMOCK_RIGHT_TRIGGER", 0); run(5); break; }
            int want = a.pointerGame() ? 1 + turn : (turn * 4 + 4) % (int)a.wheel.v.size(); if (a.cur->snap->twice) for (int i = 0; i < (int)a.wheel.v.size(); ++i) if (a.wheel.v[i].id == (turn ? 1 : 9)) want = i;      // push or look, then open
            if (a.cur->snap->game == "ihnm") for (int i = 0; i < (int)a.wheel.v.size(); ++i) if (a.wheel.v[i].id == (turn ? 9 : 3)) want = i;      // look, then push
            aimAt(a.spot(want)); run(10); if (!tried) snap("_wheel"); const int id = a.wheel.v[want].id; const bool right = a.wheel.pick == want;
            env("XRMOCK_RIGHT_TRIGGER", 0); int said = 0; bool full = false, done = false; for (int i = 0; i < 800 && said < 5; ++i) { run(1); said += !a.cur->scene.text.empty(); full |= a.cur->snap->ready; done |= full && !a.cur->snap->ready; }
            if (a.cur->snap->twice) std::printf("VR sentence: complete %d, carried out %d: %s\n", full, done, done ? "ok" : "WRONG");
            std::printf("VR wheel: object %d, verb button %d%s: %s\n", k.id, id, right ? "" : " (WRONG one highlighted)", said ? "the hero answered" : "nothing said"); if (!said) snap("_silent"); if (said) {
                snap("_said"); answered = true;
                // The words must stay readable after going close and after turning away.
                const V3 h0 = a.anchor; const bool stay = !a.brought; auto words = [&] { return a.room() && !a.cur->scene.text.empty(); };
                a.anchor = a.home - unit(a.textAt() - a.home) * (a.metres * 1.05f); run(16); float before = words() ? a.textAngle(a.gazeQ, a.textAt()) * 57.3f : -1, close = words() && a.brought ? a.textAngle(a.gazeQ, a.broughtTo()) * 57.3f : -1; if (words()) snap("_text_close");
                a.anchor = h0; run(35); env("XRMOCK_HEADYAW", 100); run(60); const float away = words() ? a.textAngle(a.gazeQ, a.textAt()) * 57.3f : -1, near_ = words() && a.brought ? a.textAngle(a.gazeQ, a.broughtTo()) * 57.3f : -1; if (words()) snap("_text_turned"); env("XRMOCK_HEADYAW", 0); run(3);
                std::printf("VR text: stays in place at home %d; gone close: it would be %.0f degrees off, now %.0f; turned away: %.0f, now %.0f (-1 = the line was over)\n", stay, before, close, away, near_); run(150); }
        }
    }
    std::printf("VR wheel: %s\n", answered ? "works" : "NOT proven");
    { int calm = 0; for (int i = 0; i < 2500 && calm < 60; ++i) { run(1); calm = quiet() ? calm + 1 : 0; if (i % 150 == 149) a.host.key(Key::Period); } std::printf("VR player has control again: %s\n", calm >= 60 ? "yes" : "no"); }
    int moved = 0;
    for (int col : {a.cur->snap->w * 3 / 4, a.cur->snap->w / 3}) {
        env("XRMOCK_HEADX", .2f); const Pt b = ego(); aimAt(at(col, a.cur->snap->h * .86f)); run(5); const Pt target{a.hit.gx + a.cur->snap->camLeft, a.hit.gy};
        env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(200); const Pt e = ego();
        std::printf("VR trigger at room pixel %d,%d (view starts at %d): hero %d,%d -> %d,%d\n", target.x, target.y, a.cur->snap->camLeft, b.x, b.y, e.x, e.y); moved += b.x != e.x || b.y != e.y;
    }
    // B / A: along the laser and back; drifting sticks change nothing; the trigger still works from the new place.
    bool walks = true;
    {
        auto moved = [&] { return a.home - a.anchor; }; auto len = [](V3 v) { return std::sqrt(dot(v, v)); };
        auto hold = [&](const char *bits, int n) { _putenv_s("XRMOCK_BUTTONS", bits); run(n); _putenv_s("XRMOCK_BUTTONS", "0"); run(3); };
        env("XRMOCK_HEADX", 0); aimAt(a.home + V3{.3f, -.1f, -2}); run(5); a.anchor = a.home;
        for (const char *k : {"XRMOCK_LEFT_STICK_X", "XRMOCK_LEFT_STICK_Y", "XRMOCK_RIGHT_STICK_X", "XRMOCK_RIGHT_STICK_Y"}) env(k, .7f);
        const float size = a.yaw; run(60); float drift = len(moved()) + std::fabs(a.yaw - size) + std::fabs(a.pitch);
        for (const char *k : {"XRMOCK_LEFT_STICK_X", "XRMOCK_LEFT_STICK_Y", "XRMOCK_RIGHT_STICK_X", "XRMOCK_RIGHT_STICK_Y"}) env(k, 0);
        run(3); a.believed[0] = a.believed[1] = false; env("XRMOCK_LEFT_STICK_X", 1); env("XRMOCK_RIGHT_STICK_X", 1);           // stuck at the end from the start: a.believed is set again only near the middle
        run(40); drift += len(moved()) + std::fabs(a.yaw - size); env("XRMOCK_LEFT_STICK_X", 0); env("XRMOCK_RIGHT_STICK_X", 0); run(3);
        auto push = [&](const char *k, float v) { env(k, v); run(40); env(k, 0); run(3); };
        push("XRMOCK_LEFT_STICK_X", 1); const V3 s1 = moved(); a.anchor = a.home; push("XRMOCK_LEFT_STICK_Y", 1); const V3 s2 = moved(); a.anchor = a.home;
        push("XRMOCK_RIGHT_STICK_X", 1); const float y1 = a.yaw - size; snap("_turned"); push("XRMOCK_RIGHT_STICK_X", -1); const float y2 = a.yaw - size;
        push("XRMOCK_RIGHT_STICK_Y", 1); const float p1 = a.pitch; snap("_tilted"); push("XRMOCK_RIGHT_STICK_Y", -1); const float p2 = a.pitch; a.level(); a.yaw = size; a.front = size - (a.cur->scene.p.bend > 0 ? a.centre() * a.cur->scene.p.bend : 0); a.anchor = a.home; run(3);
        const bool sticks = s1.x > .1f && std::fabs(s1.y) < .01f && s2.y > .1f && std::fabs(s2.x) < .01f && y1 > .1f && std::fabs(y2) < .1f && p1 > .1f && std::fabs(p2) < .1f;
        std::printf("VR sticks: right %.2f m, up %.2f m, turn %.0f degrees and back to %.0f, tilt %.0f and back to %.0f: %s\n", s1.x, s2.y, y1 * 57.3f, y2 * 57.3f, p1 * 57.3f, p2 * 57.3f, sticks ? "ok" : "WRONG");
        const V3 d = unit(a.aimDir); hold("2", 60); const V3 f = moved(); snap("_forward"); const float along = dot(f, d), off = len(f - d * along);
        const Pt b = ego(); aimAt(a.world({0, -.45f, -1.9f})); run(5); const Pt to{a.hit.gx + a.cur->snap->camLeft, a.hit.gy}; env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(200);
        for (int i = 0; i < 40 && !a.cur; ++i) { run(40); } if (!a.cur) { snap("_lost"); std::puts("VR the click led into a scene without a room: the rest is left out"); return 3; }      // the hero walked out
        const Pt e = ego(); a.anchor = a.home; aimAt(a.home + V3{.3f, -.1f, -2}); run(5); hold("1", 60); const V3 g = moved(); snap("_backward"); const float backAlong = dot(g, d);
        hold("2", 620); const float far_ = len(moved()); a.anchor = a.home; const int rm = a.cur->snap->room;
        walks = sticks && drift < 1e-4f && along > .1f && off < .02f && backAlong < -.1f && far_ <= 4 * a.metres + .01f && far_ > along;
        std::printf("VR B/A in room %d: forward %.2f m along the laser (%.3f aside), backward %.2f m, furthest %.2f m, drifting sticks moved %.4f: %s\n", rm, along, off, backAlong, far_, drift, walks ? "ok" : "WRONG");
        std::printf("VR trigger after moving, at room pixel %d,%d: hero %d,%d -> %d,%d\n", to.x, to.y, b.x, b.y, e.x, e.y);
        for (const char *k : {"XRMOCK_LEFT_STICK_X", "XRMOCK_LEFT_STICK_Y", "XRMOCK_RIGHT_STICK_X", "XRMOCK_RIGHT_STICK_Y"}) env(k, 0);
    }
    // Size: hold Y until it stops at life-size, X until it stops at the normal size again; taps do not change it; the grip is a right click.
    {
        a.anchor = a.home; auto hold = [&](const char *bits, int most) { _putenv_s("XRMOCK_BUTTONS", bits); int n = 0; for (; n < most && !a.stopped; ++n) run(1); if (n > 30) snap(*bits == '8' ? "_life" : "_normal"); _putenv_s("XRMOCK_BUTTONS", "0"); run(3); };
        run(5); const float m0 = a.metres, life = a.lifeMetres(); hold("4", 6); hold("8", 6); const bool tap = a.metres == m0; hold("8", 400); const float big = a.metres, tallM = std::max(a.tall, .01f) * a.px(); const bool caught = a.lifeSize;
        int bad2 = 0; for (int x = 5; x < a.cur->snap->w; x += 29) { const V3 h = a.anchor; a.point(h, unit(at(x + .5f, 60.5f) - h)); bad2 += a.hit.on && a.hit.gy - a.cur->snap->viewTop == 60 && a.hit.gx + a.cur->snap->camLeft != x; }
        hold("4", 400); const float back = a.metres; aimAt(at(a.centre() + a.cur->scene.p.eyeX, a.cur->snap->h * .5f)); run(5); const int r0 = a.rights; env("XRMOCK_RIGHT_GRIP", 1); run(6); env("XRMOCK_RIGHT_GRIP", 0); run(6); const int one = a.rights - r0;
        const bool same = std::fabs(life - m0) < .05f, good = tap && (same || (caught && std::fabs(tallM - 1.75f) < .02f)) && !a.lifeSize && back == Vr::kNormal && one == 1 && !bad2;   // `same`: at life-size already walks &= good;
        std::printf("VR size: %.1f -> %.1f m (life-size %.1f) -> %.1f, the hero is %.2f m tall, a tap changes nothing: %d, right clicks %d, pointing wrong %d: %s\n", m0, big, life, back, tallM, tap, one, bad2, good ? "ok" : "WRONG");
        a.lifeSize = false; a.resize(Vr::kNormal); a.anchor = a.home; run(60); if (badges() && a.cur && a.cur->snap->page == RoomSnapshot::Box) { env("XRMOCK_AIM_YAW", -60); env("XRMOCK_AIM_PITCH", 20); run(10); env("XRMOCK_RIGHT_GRIP", 1); run(6); env("XRMOCK_RIGHT_GRIP", 0); run(60); }      // the right click opened the skull
    }
    pointer();
    // Only the head moves: every point of the room must stay exactly where it is, also after using the sticks.
    auto still = [&](const char *when) {
        const V3 far_[] = {{0, 0, -.9f}, {-.6f, .2f, -.8f}, {.6f, -.2f, -.5f}}; V3 first[3]; float worst = 0; const float y0 = a.yaw; env("XRMOCK_HEADYAW", 0); run(3);
        for (int i = 0; i < 3; ++i) first[i] = a.real(a.seen, a.world(far_[i] * a.metres));
        for (float h : {-80.f, -40.f, 40.f, 80.f, 0.f}) for (float x : {0.f, .3f}) { env("XRMOCK_HEADYAW", h); env("XRMOCK_HEADX", x); env("XRMOCK_HEADZ", x); run(4); for (int i = 0; i < 3; ++i) { const V3 d = a.real(a.seen, a.world(far_[i] * a.metres)) - first[i]; worst = std::max(worst, std::sqrt(dot(d, d)) / a.metres); } }
        env("XRMOCK_HEADX", 0); env("XRMOCK_HEADZ", 0); run(3); const bool good = worst < .002f && a.yaw == y0; walks &= good; std::printf("VR still %s: turning the head moved the room by %.1f degrees: %s\n", when, worst * 57.3f, good ? "ok" : "WRONG");
    };
    still("at home"); const float y0 = a.yaw, f0 = a.front; auto stick = [&](const char *k, float v, int n) { env(k, v); run(n); env(k, 0); run(3); };
    stick("XRMOCK_RIGHT_STICK_Y", 1, 25); const float t1 = a.pitch; still("after tilting"); stick("XRMOCK_RIGHT_STICK_Y", -1, 90); const float t2 = a.pitch; still("after tilting back");
    std::printf("VR tilt: %.0f degrees, back it stops at %.1f: %s\n", t1 * 57.3f, t2 * 57.3f, t1 > .1f && t2 == 0 ? "ok" : "WRONG");
    stick("XRMOCK_RIGHT_STICK_X", 1, 25); still("after turning"); a.yaw = y0; a.front = f0; a.level(); a.anchor = a.home; a.walk({.4f, 0, -.3f}); still("after walking"); a.anchor = a.home;
    // Drift: 99 % does nothing in any direction, 100 % moves.
    {
        const char *ax[] = {"XRMOCK_LEFT_STICK_X", "XRMOCK_LEFT_STICK_Y", "XRMOCK_RIGHT_STICK_X", "XRMOCK_RIGHT_STICK_Y"}; a.anchor = a.home; const float y0 = a.yaw; auto off = [&] { const V3 d = a.home - a.anchor; return std::sqrt(dot(d, d)) + std::fabs(a.yaw - y0) + std::fabs(a.pitch); };
        float quiet = 0, least = 9; for (auto *k : ax) for (float w : {-1.f, 1.f}) { env(k, .99f * w); run(12); quiet = std::max(quiet, off()); env(k, w); run(12); least = std::min(least, off()); env(k, 0); run(3); a.anchor = a.home; a.yaw = y0; a.level(); }
        a.front = y0 - (a.cur->scene.p.bend > 0 ? a.centre() * a.cur->scene.p.bend : 0); const bool good = quiet < 1e-5f && least > .05f; walks &= good;
        std::printf("VR drift: sticks at 99 %% moved %.4f, at 100 %% at least %.2f: %s\n", quiet, least, good ? "ok" : "WRONG");
    }
    a.work.clear(); for (int i = 0; i < 160; ++i) { aimAt(at(a.cur->snap->camLeft + 30 + i % 40 * 6.5f, 40 + i / 40 * 25.f)); run(1); }
    if (auto w = a.gpu; !w.empty()) { std::sort(w.begin(), w.end()); std::printf("VR graphics card, one eye of %dx%d, %d samples, %s: usually %.2f ms, 1 in 20 above %.2f\n", a.xr.eye[0].w, a.xr.eye[0].h, a.xr.samples, smoothLook ? "smooth" : "original", w[w.size() / 2], w[w.size() * 19 / 20]); }
    { auto w = a.work; std::sort(w.begin(), w.end()); std::printf("VR work per frame while pointing around: usually %.1f ms, 1 in 20 above %.1f, most %.1f\n", w[w.size() / 2], w[w.size() * 19 / 20], w.back()); }
    // Voices: turn the head, go close, turn round.
    if (float m[3]; mouth(a.cur->scene, *a.cur->snap, a.cur->snap->ego, m)) {
        a.listenTo = a.cur->snap->ego; run(5); auto look = [&](float deg, float o[3]) { env("XRMOCK_HEADYAW", deg); run(4); a.host.voiceNow(o); };
        const V3 w = a.world(V3{m[0] - a.cur->scene.p.eyeX, m[1] + a.cur->scene.p.horizon, m[2] - a.cur->scene.p.dist} * a.px()); const float to = std::atan2(-(w - a.head).x, -(w - a.head).z) * 57.29578f;
        float at_[3], left[3], right[3], back[3], close[3]; look(to, at_); look(to + 60, left); look(to - 60, right); look(to + 180, back); look(to, close); a.anchor = a.home - (w - a.home) * .5f; run(3); a.host.voiceNow(close); a.anchor = a.home; env("XRMOCK_HEADYAW", 0); a.listenTo = 0; run(3);
        const bool good = std::fabs(at_[0]) < .06f && left[0] > .6f && right[0] < -.6f && back[1] > .7f && std::fabs(at_[2] - 1) < .06f && close[2] > 1.3f; walks &= good;
        std::printf("VR voice: facing the speaker %.2f, head to the left %.2f, to the right %.2f, back turned %.2f behind, loudness %.2f and half way closer %.2f: %s\n", at_[0], left[0], right[0], back[1], at_[2], close[2], good ? "ok" : "WRONG");
    }
    V3 c[4]; a.panel(c); aimAt(a.pworld(c[0] + (c[1] - c[0]) * .3f + (c[2] - c[0]) * .35f)); run(20); snap("_verb");
    std::printf("VR pointing at the verbs: game screen %d,%d\n", a.hit.gx, a.hit.gy);
    a.host.key(Key::F5); run(150); snap("_menu"); std::printf("VR menu: %s\n", a.scr->overlay ? "open" : "NOT open");
    return bad > 9 || !moved || !answered || !walks ? 3 : 0;
}

// The menu: starts every game with the pointer, leaves it again, and continues the last one.
static int menutest(Vr &a, const std::string &out) {
    auto run = [&](int n) { for (int i = 0; i < n && a.host.running(); ++i) { a.xr.events(); if (a.xr.running) a.frame(); } };
    auto wait = [&](auto ok, Uint32 ms) { const Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < ms && a.host.running()) { run(2); if (ok()) return true; } return false; };
    auto snap = [&](const std::string &n) { a.shot = out + n; run(1); };
    auto press = [&](float x, float y) {
        run(3); V3 c[4]; a.flatScreen(c); const V3 w = a.pworld(c[0] + (c[1] - c[0]) * (x / 1280) + (c[2] - c[0]) * (y / 960)), o{.2f, -.3f, -.3f}, d = unit(a.tilt(w - a.shift, -a.pitch) - o);
        env("XRMOCK_AIM_YAW", std::atan2(-d.x, -d.z) * 57.29578f); env("XRMOCK_AIM_PITCH", std::asin(d.y) * 57.29578f); if (std::getenv("RDS_POKE")) {        // the finger goes through the button
            const V3 at_ = a.tilt(w - a.shift, -a.pitch), n = unit(cross(c[2] - c[0], c[1] - c[0])) * -1.f, q = unit(a.tilt(a.pworld(n) - a.pworld({}), -a.pitch)), m = q.z < 0 ? q : q * -1.f; env("XRMOCK_AIM_YAW", std::atan2(-m.x, -m.z) * 57.29578f); env("XRMOCK_AIM_PITCH", std::asin(m.y) * 57.29578f);
            for (float k : {.06f, .03f, .014f, .009f, .004f, -.004f, -.01f, .004f, .016f, .08f}) { const V3 o_ = at_ - m * (k + .1f); env("XRMOCK_AIM_X", o_.x); env("XRMOCK_AIM_Y", o_.y); env("XRMOCK_AIM_Z", o_.z); run(4); if (k == .009f) snap("_hover"); } return;
        }
#ifndef __ANDROID__
        if (std::getenv("RDS_MOUSE")) {                    // with the mouse, and no controllers
            for (int i = 0; i < 2; ++i) { const V3 q = a.tilt(w - a.head, -a.pitch); SDL_Event e{}; e.type = SDL_MOUSEMOTION; e.motion.xrel = (int)std::lround(-std::remainder(Vr::yawOf(q) - a.mouse.yaw, 6.2831853f) / Mouse::kSpeed); e.motion.yrel = (int)std::lround(-(Vr::pitchOf(q) - a.mouse.pitch) / Mouse::kSpeed); a.event(e, true); run(5); }
            snap("_hover"); for (int t : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) { SDL_Event e{}; e.type = t; e.button.button = SDL_BUTTON_LEFT; a.event(e, true); } run(12); return;
        }
#endif
        run(10); snap("_hover"); env("XRMOCK_RIGHT_TRIGGER", 1); run(6); env("XRMOCK_RIGHT_TRIGGER", 0); run(6);
    };
    auto card = [](int i, float u, float &x, float &y) { x = 40 + i % 3 * 408 + 384 * u; y = 150 + i / 3 * 376 + 317; };
    const int games = std::atoi(std::getenv("RDS_MENU_GAMES") ? std::getenv("RDS_MENU_GAMES") : "3"); int bad = 0; float x, y;
    if (!wait([&] { return a.host.inMenu() && a.scr && a.scr->w == 1280; }, 8000)) { std::puts("VR games menu: did not appear"); return 3; }
    snap("_shelf");
    {   // the headset is put on after the start, or the player sits down: the menu comes along; a game begins where the player is
        bool ok = true; for (float y : {.45f, -.3f, 0.f}) { env("XRMOCK_HEADY", y); wait([] { return false; }, 1200); ok &= std::fabs(a.head.y - a.home.y) < .05f; if (y > .4f) snap("_high"); }
        std::printf("VR games menu: at the height of the eyes: %s\n", ok ? "ok" : "WRONG"); bad += !ok;
    }
    int from = std::getenv("RDS_MENU_FROM") ? std::atoi(std::getenv("RDS_MENU_FROM")) : 0, page = 0;
    for (int i = from; i < games + (from == 0); ++i) {
        const bool again = i == games; const int want = again ? 0 : i / 6; for (; page < want; ++page) press(176, 906); for (; page > want; --page) press(80, 906);      // six on a page
        card(again ? 0 : i % 6, again ? .25f : .75f, x, y); press(x, y);          // the last time: "Continue" on the first card
        const bool up = wait([&] { return !a.host.inMenu() && (a.cur || (a.scr && a.scr->w < 1000)); }, 15000); if (up) wait([&] { return a.cur != nullptr; }, 3000); std::string id = !up ? "-" : a.cur ? a.cur->snap->game : "a flat game"; const int room = up && a.cur ? a.cur->snap->room : -1;
        if (up && i == 0) {                                                                                      // play until there is something to continue
            wait([&] { if (a.cur ? a.cur->snap->skippable : a.scr && a.scr->w < 1000) { a.host.key(Key::Escape); run(30); } return a.cur && a.cur->snap->inputOn && !a.actions().empty(); }, 30000); a.host.save(1); run(120);
        } else run(200);
        snap("_game" + std::to_string(i)); const int now = a.cur ? a.cur->snap->room : -1; bool own = false;
        if (const char *b = std::getenv("RDS_MENU_LAUNCHER")) {      // "x,y" in hundredths: the player's way, "Return to Launcher" in ScummVM's menu
            int bx = 50, by = 50; std::sscanf(b, "%d,%d", &bx, &by); a.host.key(Key::F5); own = wait([&] { return a.scr && a.scr->overlay; }, 5000); run(20); snap("_own" + std::to_string(i));
            if (own) { a.host.mouseMove(a.scr->w * bx / 100, a.scr->h * by / 100); run(10); a.host.mouseButton(false, true); run(6); a.host.mouseButton(false, false); }
            std::printf("VR games menu: ScummVM's menu %s\n", own ? "open" : "NOT open"); bad += !own;
        }
        if (!own) a.host.leaveGame();
        const bool back = wait([&] { return a.host.inMenu() && a.scr->w == 1280 && !a.cur; }, 8000); bad += !up || !back;
        std::printf("VR games menu: card %d%s -> %s, room %d then %d, back in the menu: %s\n", again ? 0 : i, again ? " (continue)" : "", id.c_str(), room, now, back ? "yes" : "NO");
    }
    snap("_after"); press(1280 - 130, 960 - 54); const bool end = wait([&] { return !a.host.running(); }, 5000) || !a.host.running(); std::printf("VR games menu: Quit closes the program: %s\n", end ? "yes" : "NO");
    return bad || !end ? 3 : 0;
}

#ifdef __ANDROID__
// The simulated headset's package only: what to test, from args.txt in the player's folder: NAME=value, or an argument with its value.
static void testOrders(std::string &test, HostOptions &o, int &room) {
    if (void *m = dlopen("librds_xrmock.so", RTLD_NOW)) dlclose(m); else return;
    std::ifstream f(quest::folder() + "/args.txt"); for (std::string a, b; std::getline(f, a);) {
        if (const auto k = a.find('='); k != std::string::npos && a[0] != '-') { setenv(a.substr(0, k).c_str(), a.substr(k + 1).c_str(), 1); continue; }
        if (!std::getline(f, b)) break; if (a == "--selftest") test = b; if (a == "--game") { o.gameDir = b; o.dataDir = quest::folder() + "/test_data"; } if (a == "--slot") o.saveSlot = std::atoi(b.c_str()); if (a == "--room") room = std::atoi(b.c_str());
    }
    if (!o.dataDir.empty()) std::filesystem::create_directories(o.dataDir);
}
void android_main(android_app *app) {
    quest::app = app; if (!quest::start()) std::_Exit(0);
    int room = 0; std::string test; HostOptions o; o.wideMouse = true; o.solidName = true; o.romDir = quest::folder() + "/roms"; o.saveRoot = quest::folder() + "/saves"; testOrders(test, o, room); const bool given = !o.gameDir.empty();
    const EGLDisplay dp = eglGetDisplay(EGL_DEFAULT_DISPLAY); eglInitialize(dp, nullptr, nullptr); EGLConfig cf{}; EGLint n = 0;
    const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE}, three[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE}, small[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    eglChooseConfig(dp, want, &cf, 1, &n); const EGLContext gl = eglCreateContext(dp, cf, EGL_NO_CONTEXT, three); const EGLSurface none = eglCreatePbufferSurface(dp, cf, small);
    int rc = 1;
    try {
        if (!n || !eglMakeCurrent(dp, none, none, gl)) throw std::runtime_error("no OpenGL ES 3");
        ScummHost host(o); auto a = std::make_unique<Vr>(host, nullptr); const std::string keep = given ? o.dataDir : o.saveRoot; agsButtons = true; a->r.init(); depthFolder(given && !test.empty() ? o.dataDir + "/saves" : o.saveRoot); a->sizeFile = keep + "/vr-size.txt"; a->loadSize(); a->viewFile = keep + "/vr-view.txt"; loadLook(keep); smoothEdges = smoothLook.load();
        a->xr.open(dp, cf, gl); a->loadView(); host.start();
        if (!test.empty()) { rc = given ? selftest(*a, test, room) : menutest(*a, test); std::printf("test ended: %d\n", rc); SDL_Delay(500); if (!std::getenv("RDS_FINISH")) std::_Exit(rc); }
        while (host.running() && !a->xr.exit && !quest::closing()) {
            quest::pump(a->xr.running ? 0 : 20); a->xr.events(); if (a->xr.running) a->frame();
            if (room && a->cur) { host.jumpToRoom(room); room = 0; }
        }
        rc = 0;
    } catch (const std::exception &e) { std::printf("stopped: %s\n", e.what()); }
    ANativeActivity_finish(app->activity); for (int i = 0; i < 40 && !quest::closing(); ++i) quest::pump(25); SDL_Delay(200); std::_Exit(rc);      // the game's thread may still be at work: nothing of it is needed
}
#else
int main(int argc, char **argv) {
    // Started without a game folder: the menu. In the shared folder everything lies next to the program.
    char *base = SDL_GetBasePath(); if (base) { std::error_code e; const auto dir = std::filesystem::u8path(base); if (std::filesystem::exists(dir / "rooms", e)) std::filesystem::current_path(dir, e); SDL_free(base); }
    int room = 0; std::string test; HostOptions o; o.wideMouse = true; o.solidName = true; const bool given = argc > 1 && argv[1][0] != '-'; if (given) { o.gameDir = argv[1]; o.dataDir = saveDir(argv[1]); }
    for (int i = given ? 2 : 1; i + 1 < argc; i += 2) { if (!std::strcmp(argv[i], "--room")) room = std::atoi(argv[i + 1]); if (!std::strcmp(argv[i], "--slot")) o.saveSlot = std::atoi(argv[i + 1]); if (!std::strcmp(argv[i], "--selftest")) test = argv[i + 1]; if (!std::strcmp(argv[i], "--roms")) o.romDir = argv[i + 1]; if (!std::strcmp(argv[i], "--saves")) o.saveRoot = argv[i + 1]; }
    if (!test.empty() && given) o.dataDir = test + "_data";   // never touch the player's saves
    if (given) std::filesystem::create_directories(o.dataDir);
    SDL_SetMainReady(); SDL_SetHint("SDL_MOUSE_RELATIVE_SYSTEM_SCALE", "1"); SDL_Init(SDL_INIT_VIDEO);      // as fast as the player has set it in Windows
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *win = SDL_CreateWindow("RetroDepth Adventures VR (left eye)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 800, 800, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    SDL_GLContext gl = SDL_GL_CreateContext(win);
    if (!gl || !gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) { std::fprintf(stderr, "no OpenGL 4.3: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(0);
    int rc = 0;
    try {
        ScummHost host(o); auto a = std::make_unique<Vr>(host, win); agsButtons = true; a->r.init(); depthFolder(given && !test.empty() ? o.dataDir + "/saves" : o.saveRoot); a->sizeFile = (given ? o.dataDir : o.saveRoot) + "/vr-size.txt"; a->loadSize(); a->viewFile = (given ? o.dataDir : o.saveRoot) + "/vr-view.txt"; loadLook(given ? o.dataDir : o.saveRoot); smoothEdges = smoothLook.load();
        SDL_SysWMinfo wm; SDL_VERSION(&wm.version); SDL_GetWindowWMInfo(win, &wm); a->xr.open(wm.info.win.hdc, wglGetCurrentContext()); a->loadView();
        host.start();                                     // only once the headset has answered
        if (!test.empty()) { std::setvbuf(stdout, nullptr, _IONBF, 0); rc = given ? selftest(*a, test, room) : menutest(*a, test); std::fflush(stdout); std::_Exit(rc); }
        Gamepad pad;
        Uint32 lastPad = SDL_GetTicks();
        bool mine = false; int startX = 0, startY = 0; SDL_GetGlobalMouseState(&startX, &startY);
        while (host.running() && !a->xr.exit) {
            // The mouse: ours while our window is in front and the headset is worn, from the first movement or a click into the window. Alt+Tab gives it back.
            const bool front = SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS, worn = a->xr.running && !a->xr.asleep; int gx, gy; SDL_GetGlobalMouseState(&gx, &gy); if (!front || !worn) { startX = gx; startY = gy; }
            auto take = [&](bool on) { if (on == mine) return; if (SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE) && on) return; mine = on; if (!on) { SDL_GetGlobalMouseState(&startX, &startY); a->mouse.drop(); } SDL_SetWindowTitle(win, on ? "RetroDepth Adventures VR (left eye) - the mouse points in the headset, Alt+Tab frees it" : "RetroDepth Adventures VR (left eye)"); };
            if (!front || !worn) take(false); else if (!mine && !a->padUsed && std::hypot(gx - startX, gy - startY) > 40) take(true);
            for (SDL_Event e; SDL_PollEvent(&e);) {
                if (e.type == SDL_QUIT) host.quit(); if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) { take(false); a->mouse.drop(); }
                const bool had = mine; if (e.type == SDL_MOUSEBUTTONDOWN && !mine && front && worn) take(true); a->event(e, had && mine);
            }
            a->xr.events();
            const Uint32 now = SDL_GetTicks();
            pad.update(SDL_GetKeyboardFocus() == win && a->xr.running && !a->xr.asleep);
            a->gamepad(pad, std::min(.05f, (now - lastPad) * .001f));
            lastPad = now;
            if (a->xr.running) a->frame(); else SDL_Delay(10);
            if (room && a->cur) { host.jumpToRoom(room); room = 0; }
        }
    } catch (const std::exception &e) { std::fprintf(stderr, "\n%s\n", e.what()); if (test.empty()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "RetroDepth Adventures VR", e.what(), win); std::_Exit(1); }
    return rc;
}
#endif
