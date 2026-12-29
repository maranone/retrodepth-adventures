// SPDX-License-Identifier: GPL-3.0-or-later
// Minimal deterministic OpenXR 1.0 runtime: a simulated headset for tests (RDS_XR_RUNTIME=output/bin/xrmock.json).
// It checks the caller as a real runtime would: poses echoed as located, images acquired, waited for and released in order,
// one xrEndFrame per xrWaitFrame.
//
// Knobs (all optional):
//   XRMOCK_IPD   metres between eye centres            (default 0.064)
//   XRMOCK_W / XRMOCK_H   recommended image size       (default 1440 x 1440)
//   XRMOCK_IMG   swapchain images per eye              (default 3)
//   XRMOCK_MSAA  recommended sample count              (default 1)
//   XRMOCK_HZ    frame pacing                          (default 72)
//   XRMOCK_FOVL/FOVR/FOVU/FOVD  half-angles in degrees (default 25/25/20/20)
//   XRMOCK_TOE   per-eye convergence yaw in degrees    (default 0 = parallel)
//   XRMOCK_HEADX/Y/Z  head position in the LOCAL space (default 0/0/0)
//   XRMOCK_HEADYAW/HEADPITCH/HEADROLL  head rotation about LOCAL +y/+x/+z, degrees
//                     (default 0/0)
//   XRMOCK_BUTTONS    Touch click bitmask: A=1, B=2, X=4, Y=8, menu=16,
//                     right-stick-click=32 (default 0)
//   XRMOCK_LEFT_STICK_X/Y, XRMOCK_RIGHT_STICK_X/Y  action axes (default 0)
//   XRMOCK_PAD_SCRIPT  frontend input transitions as simulationTick:hexMask,...

#define XR_NO_PROTOTYPES
#ifdef __ANDROID__                    // OpenGL ES, for tests of the Quest version in Android's emulator
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <time.h>
#else
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#include <windows.h>
#include <GL/gl.h>
#endif

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef __ANDROID__
#define XrGraphicsBindingOpenGLWin32KHR XrGraphicsBindingOpenGLESAndroidKHR
#define XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR
#define hGLRC context
#define XrSwapchainImageOpenGLKHR XrSwapchainImageOpenGLESKHR
#define XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR
#define XrGraphicsRequirementsOpenGLKHR XrGraphicsRequirementsOpenGLESKHR
#define _putenv_s(n, v) setenv(n, v, 1)
#define SetEnvironmentVariableA(n, v) (void)0
#define EXPORTED __attribute__((visibility("default")))
#else
#define EXPORTED __declspec(dllexport)
#endif

#define XM(...)                                        \
    do {                                               \
        std::printf("[xrmock] " __VA_ARGS__);          \
        std::printf("\n");                             \
        std::fflush(stdout);                           \
    } while (0)
#define XME(...)                                        \
    do {                                                \
        std::printf("[xrmock MOCK-ERROR] " __VA_ARGS__);\
        std::printf("\n");                              \
        std::fflush(stdout);                            \
    } while (0)

namespace
{

// ------------------------------------------------------------------ config
double EnvD(const char* n, double d)
{
    const char* v = std::getenv(n);
    if (!v || !*v) return d;
    char* end = nullptr;
    const double r = std::strtod(v, &end);
    return end == v ? d : r;
}

uint32_t EnvU(const char* n, uint32_t d)
{
    const double v = EnvD(n, (double)d);
    return v < 1.0 ? d : (uint32_t)v;
}

float Rad(double deg) { return (float)(deg * 3.1415926535897931159976 / 180.0); }

XrTime NowNs()
{
#ifdef __ANDROID__
    timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec;
#else
    // GetTickCount64 advances in coarse system ticks (often 15.625 ms), which
    // cannot represent a 120 Hz display. QPC provides a monotonic fine clock.
    static const LONGLONG frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart; }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return (counter.QuadPart / frequency) * 1000000000LL +
        (counter.QuadPart % frequency) * 1000000000LL / frequency;
#endif
}

struct Cfg
{
    float ipd = 0.064f;
    uint32_t w = 1440, h = 1440, img = 3, msaa = 1;
    float hz = 72.0f;
    float fovL = 25.0f, fovR = 25.0f, fovU = 20.0f, fovD = 20.0f;
    float toe = 0.0f;
    float headX = 0.0f, headY = 0.0f, headZ = 0.0f;
    float headYaw = 0.0f, headPitch = 0.0f, headRoll = 0.0f;

    void Load()
    {
        ipd = (float)EnvD("XRMOCK_IPD", ipd);
        w = EnvU("XRMOCK_W", w);
        h = EnvU("XRMOCK_H", h);
        img = EnvU("XRMOCK_IMG", img);
        msaa = EnvU("XRMOCK_MSAA", msaa);
        hz = (float)EnvD("XRMOCK_HZ", hz);
        fovL = (float)EnvD("XRMOCK_FOVL", fovL);
        fovR = (float)EnvD("XRMOCK_FOVR", fovR);
        fovU = (float)EnvD("XRMOCK_FOVU", fovU);
        fovD = (float)EnvD("XRMOCK_FOVD", fovD);
        toe = (float)EnvD("XRMOCK_TOE", toe);
        headX = (float)EnvD("XRMOCK_HEADX", headX);
        headY = (float)EnvD("XRMOCK_HEADY", headY);
        headZ = (float)EnvD("XRMOCK_HEADZ", headZ);
        headYaw = (float)EnvD("XRMOCK_HEADYAW", headYaw);
        headPitch = (float)EnvD("XRMOCK_HEADPITCH", headPitch);
        headRoll = (float)EnvD("XRMOCK_HEADROLL", headRoll);
        if (hz < 1.0f) hz = 1.0f;
        if (ipd <= 0.0f) ipd = 0.064f;
    }
};

Cfg g;
Cfg& C() { return g; }

// -------------------------------------------------------------- mock objects
struct MockInstance
{
    std::deque<XrEventDataBuffer> events;
    std::unordered_map<std::string, XrPath> paths;
    std::unordered_map<XrPath, std::string> pathStrings;
    XrPath nextPath = 1;
    int sessions = 0;
    std::vector<std::pair<long, unsigned long>> padScript;

    // bookkeeping for the shutdown summary
    long waits = 0, begins = 0, ends = 0, endsEmpty = 0, locates = 0, acquires = 0;
    long poseMismatch = 0, fovMismatch = 0, orderErrors = 0, otherErrors = 0;
    bool frameOpen = false;
};

struct MockAction;
struct MockActionSet
{
    MockInstance* inst = nullptr;
    std::string name;
    std::vector<MockAction*> actions;
};

struct MockAction
{
    MockActionSet* set = nullptr;
    XrActionType type = XR_ACTION_TYPE_BOOLEAN_INPUT;
    std::string name;
    std::vector<XrPath> subactionPaths;
    std::vector<std::string> bindings;
};

struct MockSession
{
    MockInstance* inst = nullptr;
    XrSystemId sys = 0;
    void* dev = nullptr;
    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    bool begun = false;
    XrTime next = 0;
    XrView located[2]{};      // last xrLocateViews result, for layer validation
    bool locatedValid = false;
    std::vector<MockActionSet*> actionSets;
};

struct MockSpace
{
    MockSession* ses = nullptr;
    XrReferenceSpaceType type = XR_REFERENCE_SPACE_TYPE_LOCAL;
    MockAction* action = nullptr;
    XrPosef actionPose{};
    XrPath subactionPath = XR_NULL_PATH;
};

struct MockSwapchain
{
    MockSession* ses = nullptr;
    XrSwapchainCreateInfo ci{};
    std::vector<XrSwapchainImageOpenGLKHR> imgs;
    std::vector<GLuint> own;   // released on destroy
    uint32_t nextReady = 0;
    int acquired = -1;                   // image acquired but not yet released
};

void PushState(MockInstance* i, XrSession ses, XrSessionState to)
{
    XrEventDataBuffer e{};
    e.type = XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED;
    auto* s = reinterpret_cast<XrEventDataSessionStateChanged*>(&e);
    s->session = ses;
    s->state = to;
    s->time = NowNs();
    i->events.push_back(e);
}

const XrBaseInStructure* Chain(const void* next, XrStructureType want)
{
    for (const XrBaseInStructure* n = reinterpret_cast<const XrBaseInStructure*>(next);
         n; n = n->next)
        if (n->type == want) return n;
    return nullptr;
}

// ------------------------------------------------------------- core entry pts
void LoadPadScript(MockInstance*);

XRAPI_ATTR XrResult XRAPI_CALL MockCreateInstance(
    const XrInstanceCreateInfo* info, XrInstance* instance)
{
    if (!info || !instance) return XR_ERROR_VALIDATION_FAILURE;
    if (XR_VERSION_MAJOR(info->applicationInfo.apiVersion) != 1)
        return XR_ERROR_API_VERSION_UNSUPPORTED;
    auto* i = new MockInstance();
    LoadPadScript(i);
    *instance = reinterpret_cast<XrInstance>(i);
    XM("instance '%s'/%s api %u.%u.%u, %u extension(s) requested",
       info->applicationInfo.applicationName, info->applicationInfo.engineName,
       (unsigned)XR_VERSION_MAJOR(info->applicationInfo.apiVersion),
       (unsigned)XR_VERSION_MINOR(info->applicationInfo.apiVersion),
       (unsigned)XR_VERSION_PATCH(info->applicationInfo.apiVersion),
       info->enabledExtensionCount);
    for (uint32_t k = 0; k < info->enabledExtensionCount; ++k)
        XM("  extension %s", info->enabledExtensionNames[k]);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockDestroyInstance(XrInstance instance)
{
    auto* i = reinterpret_cast<MockInstance*>(instance);
    if (!i) return XR_ERROR_HANDLE_INVALID;
    XM("summary: waits=%ld begins=%ld ends=%ld (empty %ld) locates=%ld acquires=%ld sessions=%d",
       i->waits, i->begins, i->ends, i->endsEmpty, i->locates, i->acquires, i->sessions);
    XM("summary: poseMismatch=%ld fovMismatch=%ld orderErrors=%ld otherErrors=%ld",
       i->poseMismatch, i->fovMismatch, i->orderErrors, i->otherErrors);
    delete i;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockGetSystem(
    XrInstance instance, const XrSystemGetInfo* info, XrSystemId* systemId)
{
    if (!reinterpret_cast<MockInstance*>(instance) || !info || !systemId)
        return XR_ERROR_HANDLE_INVALID;
    if (info->formFactor != XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY)
        return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
    const uint32_t unavailable = EnvU("XRMOCK_NO_HMD_ATTEMPTS", 0);
    if (unavailable) {
        char remaining[24] = {};
        std::snprintf(remaining, sizeof(remaining), "%u", unavailable - 1);
        // EnvU reads through the CRT environment; keep it in sync with the
        // Win32 process environment so the remaining count survives a runtime
        // DLL unload/reload during the retry test.
        _putenv_s("XRMOCK_NO_HMD_ATTEMPTS", remaining);
        SetEnvironmentVariableA("XRMOCK_NO_HMD_ATTEMPTS", remaining);
        XM("simulating temporary HMD unavailability (%u attempt(s) remain)", unavailable - 1);
        return XR_ERROR_FORM_FACTOR_UNAVAILABLE;
    }
    *systemId = 1;
    XM("system 1 = mock HMD (LOCAL reference space only)");
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockEnumerateViewConfigurations(
    XrInstance instance, XrSystemId systemId, uint32_t capacity,
    uint32_t* count, XrViewConfigurationType* types)
{
    if (!reinterpret_cast<MockInstance*>(instance) || systemId != 1 || !count)
        return XR_ERROR_HANDLE_INVALID;
    if (capacity == 0) { *count = 2; return XR_SUCCESS; }
    if (capacity < 2) return XR_ERROR_SIZE_INSUFFICIENT;
    types[0] = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    types[1] = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_MONO;
    *count = 2;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockGetViewConfigurationProperties(
    XrInstance instance, XrSystemId systemId,
    XrViewConfigurationType viewConfigurationType,
    XrViewConfigurationProperties* props)
{
    if (!reinterpret_cast<MockInstance*>(instance) || systemId != 1 || !props)
        return XR_ERROR_HANDLE_INVALID;
    props->viewConfigurationType = viewConfigurationType;
    props->fovMutable = XR_FALSE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockEnumerateViewConfigurationViews(
    XrInstance instance, XrSystemId systemId,
    XrViewConfigurationType viewConfigurationType, uint32_t capacity,
    uint32_t* count, XrViewConfigurationView* views)
{
    if (!reinterpret_cast<MockInstance*>(instance) || systemId != 1 || !count)
        return XR_ERROR_HANDLE_INVALID;
    if (viewConfigurationType != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO)
        return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
    if (capacity == 0) { *count = 2; return XR_SUCCESS; }
    if (capacity < 2) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < 2; ++i)
    {
        if (views[i].type != XR_TYPE_VIEW_CONFIGURATION_VIEW)
        {
            // Spec requires the caller to pre-set the type; flag it, then fix it
            // so a single sloppy field cannot mask the rest of the run.
            XME("XrViewConfigurationView[%u].type = %d, not XR_TYPE_VIEW_CONFIGURATION_VIEW", i,
                (int)views[i].type);
            views[i].type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
        }
        views[i].recommendedImageRectWidth = C().w;
        views[i].recommendedImageRectHeight = C().h;
        views[i].maxImageRectWidth = 4096;
        views[i].maxImageRectHeight = 4096;
        views[i].recommendedSwapchainSampleCount = C().msaa;
        views[i].maxSwapchainSampleCount = 4;
    }
    *count = 2;
    XM("views: %ux%u sample %u; fov half-angles L %.2f R %.2f U %.2f D %.2f deg; "
       "ipd %.4f m; toe %.2f deg; head (%.3f, %.3f, %.3f) yaw %.2f pitch %.2f roll %.2f deg",
       C().w, C().h, C().msaa, C().fovL, C().fovR, C().fovU, C().fovD,
       (double)C().ipd, (double)C().toe,
       (double)C().headX, (double)C().headY, (double)C().headZ,
       (double)C().headYaw, (double)C().headPitch, (double)C().headRoll);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockEnumerateEnvironmentBlendModes(
    XrInstance instance, XrSystemId systemId,
    XrViewConfigurationType viewConfigurationType, uint32_t capacity,
    uint32_t* count, XrEnvironmentBlendMode* modes)
{
    if (!reinterpret_cast<MockInstance*>(instance) || systemId != 1 || !count)
        return XR_ERROR_HANDLE_INVALID;
    const uint32_t n = EnvU("XRMOCK_REAL", 0) == 1 ? 2 : 1; // RDSCUMM: 1 = the real room by transparent dots, 2 = by Meta's extension
    if (capacity == 0) { *count = n; return XR_SUCCESS; }
    if (capacity < n) return XR_ERROR_SIZE_INSUFFICIENT;
    modes[0] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    if (n > 1) modes[1] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
    *count = n;
    return XR_SUCCESS;
}

// ------------------------------------------------------------------- session
XRAPI_ATTR XrResult XRAPI_CALL MockCreateSession(
    XrInstance instance, const XrSessionCreateInfo* info, XrSession* session)
{
    auto* inst = reinterpret_cast<MockInstance*>(instance);
    if (!inst || !info || !session) return XR_ERROR_HANDLE_INVALID;
    if (info->systemId != 1) return XR_ERROR_HANDLE_INVALID;

    const XrBaseInStructure* g = Chain(info->next, XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR);
    if (!g)
    {
        XME("XrSessionCreateInfo chain has no XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR");
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    }
    auto* bind = reinterpret_cast<const XrGraphicsBindingOpenGLWin32KHR*>(g);
    if (!bind->hGLRC)
    {
        XME("graphics binding carries a null ID3D11Device");
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    }

    auto* s = new MockSession();
    s->inst = inst;
    s->sys = info->systemId;
    s->dev = bind->hGLRC;
    // No xrAttachSession needed, so the session is created straight in READY.
    s->state = XR_SESSION_STATE_READY;
    s->next = NowNs();
    inst->sessions++;

    // A runtime that never needs xrAttachSession starts READY; vr3d_xr.cpp
    // begins the session from that event, exactly as it would on a real HMD.
    *session = reinterpret_cast<XrSession>(s);
    PushState(inst, *session, XR_SESSION_STATE_READY);
    XM("session created (device %p), state -> READY", (void*)s->dev);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockDestroySession(XrSession session)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s) return XR_ERROR_HANDLE_INVALID;
    delete s;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockBeginSession(
    XrSession session, const XrSessionBeginInfo* info)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info) return XR_ERROR_HANDLE_INVALID;
    if (s->state != XR_SESSION_STATE_READY)
    {
        XME("xrBeginSession from state %d (needs READY)", (int)s->state);
        s->inst->orderErrors++;
        return XR_ERROR_SESSION_NOT_READY;
    }
    if (info->primaryViewConfigurationType != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO)
    {
        XME("xrBeginSession primary view configuration %d unsupported",
            (int)info->primaryViewConfigurationType);
        return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
    }
    s->begun = true;
    s->state = XR_SESSION_STATE_READY;
    s->next = NowNs();
    XM("session begun (stereo)");
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockEndSession(XrSession session)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s) return XR_ERROR_HANDLE_INVALID;
    if (!s->begun) return XR_ERROR_CALL_ORDER_INVALID;
    s->begun = false;
    s->locatedValid = false;
    s->state = XR_SESSION_STATE_IDLE;
    XM("session ended");
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockRequestExitSession(XrSession session)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s) return XR_ERROR_HANDLE_INVALID;
    PushState(s->inst, session, XR_SESSION_STATE_STOPPING);
    XM("exit requested -> STOPPING");
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockPollEvent(XrInstance instance, XrEventDataBuffer* event)
{
    auto* i = reinterpret_cast<MockInstance*>(instance);
    if (!i || !event) return XR_ERROR_HANDLE_INVALID;
    if (i->events.empty()) return XR_EVENT_UNAVAILABLE;
    *event = i->events.front();
    i->events.pop_front();
    return XR_SUCCESS;
}

// -------------------------------------------------------------- spaces/views
XRAPI_ATTR XrResult XRAPI_CALL MockCreateReferenceSpace(
    XrSession session, const XrReferenceSpaceCreateInfo* info, XrSpace* space)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info || !space) return XR_ERROR_HANDLE_INVALID;
    if (info->referenceSpaceType != XR_REFERENCE_SPACE_TYPE_LOCAL &&
        info->referenceSpaceType != XR_REFERENCE_SPACE_TYPE_VIEW)
    {
        // The mock has no room-scale tracking; LOCAL (and VIEW) only.
        XME("reference space type %d unsupported by mock", (int)info->referenceSpaceType);
        return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
    }
    auto* sp = new MockSpace();
    sp->ses = s;
    sp->type = info->referenceSpaceType;
    *space = reinterpret_cast<XrSpace>(sp);
    XM("reference space type %d created", (int)sp->type);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockDestroySpace(XrSpace space)
{
    auto* sp = reinterpret_cast<MockSpace*>(space);
    if (!sp) return XR_ERROR_HANDLE_INVALID;
    delete sp;
    return XR_SUCCESS;
}

// --------------------------------------------------------- input/actions
XRAPI_ATTR XrResult XRAPI_CALL MockStringToPath(
    XrInstance instance, const char* pathString, XrPath* path)
{
    auto* i = reinterpret_cast<MockInstance*>(instance);
    if (!i || !pathString || !path) return XR_ERROR_HANDLE_INVALID;
    if (pathString[0] != '/' || std::strlen(pathString) > XR_MAX_PATH_LENGTH)
        return XR_ERROR_PATH_FORMAT_INVALID;
    const auto found = i->paths.find(pathString);
    if (found != i->paths.end()) { *path = found->second; return XR_SUCCESS; }
    const XrPath id = i->nextPath++;
    i->paths.emplace(pathString, id);
    i->pathStrings.emplace(id, pathString);
    *path = id;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockCreateActionSet(
    XrInstance instance, const XrActionSetCreateInfo* info,
    XrActionSet* actionSet)
{
    auto* i = reinterpret_cast<MockInstance*>(instance);
    if (!i || !info || !actionSet) return XR_ERROR_HANDLE_INVALID;
    auto* set = new MockActionSet();
    set->inst = i;
    set->name = info->actionSetName;
    *actionSet = reinterpret_cast<XrActionSet>(set);
    XM("action set '%s' created", set->name.c_str());
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockCreateAction(
    XrActionSet actionSet, const XrActionCreateInfo* info, XrAction* action)
{
    auto* set = reinterpret_cast<MockActionSet*>(actionSet);
    if (!set || !info || !action) return XR_ERROR_HANDLE_INVALID;
    auto* a = new MockAction();
    a->set = set;
    a->type = info->actionType;
    a->name = info->actionName;
    if (info->countSubactionPaths && !info->subactionPaths) {
        delete a;
        return XR_ERROR_VALIDATION_FAILURE;
    }
    if (info->countSubactionPaths)
        a->subactionPaths.assign(info->subactionPaths,
                                 info->subactionPaths + info->countSubactionPaths);
    set->actions.push_back(a);
    *action = reinterpret_cast<XrAction>(a);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockSuggestInteractionProfileBindings(
    XrInstance instance, const XrInteractionProfileSuggestedBinding* info)
{
    auto* i = reinterpret_cast<MockInstance*>(instance);
    if (!i || !info || (info->countSuggestedBindings && !info->suggestedBindings))
        return XR_ERROR_VALIDATION_FAILURE;
    for (uint32_t n = 0; n < info->countSuggestedBindings; ++n) {
        auto* action = reinterpret_cast<MockAction*>(info->suggestedBindings[n].action);
        const auto path = i->pathStrings.find(info->suggestedBindings[n].binding);
        if (!action || action->set->inst != i || path == i->pathStrings.end())
            return XR_ERROR_PATH_INVALID;
        action->bindings.push_back(path->second);
    }
    const auto profile = i->pathStrings.find(info->interactionProfile);
    XM("interaction profile %s accepted with %u bindings",
       profile == i->pathStrings.end() ? "<unknown>" : profile->second.c_str(),
       info->countSuggestedBindings);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockAttachSessionActionSets(
    XrSession session, const XrSessionActionSetsAttachInfo* info)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info || (info->countActionSets && !info->actionSets))
        return XR_ERROR_VALIDATION_FAILURE;
    for (uint32_t n = 0; n < info->countActionSets; ++n) {
        auto* set = reinterpret_cast<MockActionSet*>(info->actionSets[n]);
        if (!set || set->inst != s->inst) return XR_ERROR_HANDLE_INVALID;
        s->actionSets.push_back(set);
    }
    XM("attached %u action set(s)", info->countActionSets);
    return XR_SUCCESS;
}

bool ActionAttached(const MockSession* s, const MockAction* a)
{
    if (!s || !a) return false;
    for (const auto* set : s->actionSets) if (set == a->set) return true;
    return false;
}

unsigned long MockButtonMask()
{
    const char* text = std::getenv("XRMOCK_BUTTONS");
    if (!text || !*text) return 0;
    char* end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 0);
    return end == text ? 0 : value;
}

unsigned long MockPadMask(const MockInstance* inst)
{
    if (!inst || inst->padScript.empty()) return MockButtonMask();
    const long tick = (long)(inst->waits * 60.0 / (double)C().hz);
    unsigned long mask = 0;
    for (const auto& event : inst->padScript) {
        if (event.first > tick) break;
        mask = event.second;
    }
    return mask;
}

void LoadPadScript(MockInstance* inst)
{
    const char* text = std::getenv("XRMOCK_PAD_SCRIPT");
    if (!inst || !text || !*text) return;
    std::string input(text);
    size_t start = 0;
    while (start < input.size()) {
        const size_t comma = input.find(',', start);
        const std::string item = input.substr(start, comma == std::string::npos ? comma : comma - start);
        const size_t colon = item.find(':');
        if (colon != std::string::npos) {
            const std::string tickText = item.substr(0, colon);
            const std::string maskText = item.substr(colon + 1);
            char* tickEnd = nullptr;
            char* maskEnd = nullptr;
            const long tick = std::strtol(tickText.c_str(), &tickEnd, 10);
            const unsigned long mask = std::strtoul(maskText.c_str(), &maskEnd, 16);
            if (tickEnd && *tickEnd == '\0' && tick >= 0 && maskEnd && maskEnd != maskText.c_str() && *maskEnd == '\0')
                inst->padScript.emplace_back(tick, mask);
        }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
}
XRAPI_ATTR XrResult XRAPI_CALL MockSyncActions(
    XrSession session, const XrActionsSyncInfo* info)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info || (info->countActiveActionSets && !info->activeActionSets))
        return XR_ERROR_VALIDATION_FAILURE;
    for (uint32_t n = 0; n < info->countActiveActionSets; ++n) {
        auto* set = reinterpret_cast<MockActionSet*>(info->activeActionSets[n].actionSet);
        if (!set || set->inst != s->inst) return XR_ERROR_HANDLE_INVALID;
        bool attached = false;
        for (const auto* candidate : s->actionSets) attached |= candidate == set;
        if (!attached) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    }
    return XR_SUCCESS;
}

// RDSCUMM: XRMOCK_HANDS (at the start): 1 = hand tracking, 2 = with Meta's aim as well. XRMOCK_BARE=1 (any time): the controllers are put down.
static bool BareHands() { return EnvU("XRMOCK_HANDS", 0) && EnvU("XRMOCK_BARE", 0); }
// RDSCUMM: XRMOCK_GONE=1 (any time): no controllers at all, as when they are broken or off.
static bool Gone() { return EnvU("XRMOCK_GONE", 0) != 0; }
static XrQuaternionf QMul(const XrQuaternionf& a, const XrQuaternionf& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
static XrVector3f QRot(const XrQuaternionf& q, float x, float y, float z)
{
    const XrQuaternionf r = QMul(QMul(q, {x, y, z, 0}), {-q.x, -q.y, -q.z, q.w});
    return {r.x, r.y, r.z};
}
static XrPosef HandPose(bool left)
{
    XrPosef p{};
    const float yaw = Rad(EnvD("XRMOCK_AIM_YAW", 0)) * .5f, pitch = Rad(EnvD("XRMOCK_AIM_PITCH", 0)) * .5f;
    p.orientation = {std::cos(yaw) * std::sin(pitch), std::sin(yaw) * std::cos(pitch), -std::sin(yaw) * std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    p.position = {(float)EnvD("XRMOCK_AIM_X", .2), (float)EnvD("XRMOCK_AIM_Y", -.3), (float)EnvD("XRMOCK_AIM_Z", -.3)};
    if (left) p.position = {(float)EnvD("XRMOCK_LEFT_X", -.2), (float)EnvD("XRMOCK_LEFT_Y", -.3), (float)EnvD("XRMOCK_LEFT_Z", -.3)};
    return p;
}
struct MockHand { bool left; };
XRAPI_ATTR XrResult XRAPI_CALL MockCreateHandTracker(XrSession, const XrHandTrackerCreateInfoEXT* info, XrHandTrackerEXT* out)
{
    if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
    *out = reinterpret_cast<XrHandTrackerEXT>(new MockHand{info->hand == XR_HAND_LEFT_EXT});
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL MockDestroyHandTracker(XrHandTrackerEXT h) { delete reinterpret_cast<MockHand*>(h); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MockLocateHandJoints(XrHandTrackerEXT t, const XrHandJointsLocateInfoEXT*, XrHandJointLocationsEXT* l)
{
    auto* m = reinterpret_cast<MockHand*>(t);
    if (!m || !l || l->jointCount != XR_HAND_JOINT_COUNT_EXT) return XR_ERROR_VALIDATION_FAILURE;
    l->isActive = BareHands() ? XR_TRUE : XR_FALSE;
    XrPosef p = HandPose(m->left);
    const float index = (float)EnvD(m->left ? "XRMOCK_LEFT_TRIGGER" : "XRMOCK_RIGHT_TRIGGER", 0), middle = (float)EnvD(m->left ? "XRMOCK_LEFT_GRIP" : "XRMOCK_RIGHT_GRIP", 0);
    const bool palm = m->left && EnvU("XRMOCK_LEFT_PALM", 0); // turned towards the face
    XrQuaternionf q = p.orientation;
    if (palm) q = {std::sin(Rad(-135) * .5f), 0, 0, std::cos(Rad(-135) * .5f)};
    // Fingers straight ahead: across (thumb side towards the middle), forwards. A pinch brings the thumb to the finger's tip.
    const float side = m->left ? 1.f : -1.f, across[5] = {.045f, 0.f, -.02f, -.04f, -.06f};
    for (uint32_t j = 0; j < XR_HAND_JOINT_COUNT_EXT; ++j) {
        float x = 0, z = 0;
        if (j == XR_HAND_JOINT_PALM_EXT) { x = -.02f; z = -.01f; } else if (j == XR_HAND_JOINT_WRIST_EXT) { x = -.02f; z = .06f; }
        else { const int f = j < 6 ? 0 : 1 + (j - 6) / 5, k = j < 6 ? j - 2 + 1 : (j - 6) % 5; x = across[f]; z = .05f - .0375f * k; }
        if (j == XR_HAND_JOINT_THUMB_TIP_EXT) {
            if (index >= middle) { x = .05f + (.008f - .05f) * index; z = -.06f - .04f * index; }
            else { x = .05f + (-.012f - .05f) * middle; z = -.06f - .04f * middle; }
        }
        auto& o = l->jointLocations[j];
        const XrVector3f v = QRot(q, x * side, 0, z);
        o.pose.position = {p.position.x + v.x, p.position.y + v.y, p.position.z + v.z};
        o.pose.orientation = q; o.radius = .008f;
        o.locationFlags = l->isActive ? 0xF : 0;
    }
    for (auto* n = reinterpret_cast<XrBaseOutStructure*>(l->next); n; n = n->next)
        if (n->type == XR_TYPE_HAND_TRACKING_AIM_STATE_FB) {
            auto* a = reinterpret_cast<XrHandTrackingAimStateFB*>(n);
            a->status = l->isActive ? XR_HAND_TRACKING_AIM_COMPUTED_BIT_FB | XR_HAND_TRACKING_AIM_VALID_BIT_FB : 0;
            if (index > .5f) a->status |= XR_HAND_TRACKING_AIM_INDEX_PINCHING_BIT_FB;
            if (middle > .5f) a->status |= XR_HAND_TRACKING_AIM_MIDDLE_PINCHING_BIT_FB;
            if (palm) a->status |= XR_HAND_TRACKING_AIM_SYSTEM_GESTURE_BIT_FB;
            a->aimPose = p; a->pinchStrengthIndex = index; a->pinchStrengthMiddle = middle;
        }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL MockExtensions(const char* layer, uint32_t capacity, uint32_t* count, XrExtensionProperties* p)
{
    if (layer || !count) return XR_ERROR_VALIDATION_FAILURE;
    std::vector<const char*> all{"XR_KHR_opengl_enable", "XR_KHR_opengl_es_enable"};
    if (EnvU("XRMOCK_HANDS", 0)) all.push_back(XR_EXT_HAND_TRACKING_EXTENSION_NAME);
    if (EnvU("XRMOCK_HANDS", 0) == 2) all.push_back(XR_FB_HAND_TRACKING_AIM_EXTENSION_NAME);
    if (EnvU("XRMOCK_REAL", 0) == 2) all.push_back(XR_FB_PASSTHROUGH_EXTENSION_NAME);
    *count = (uint32_t)all.size();
    if (!capacity) return XR_SUCCESS;
    if (capacity < all.size()) return XR_ERROR_SIZE_INSUFFICIENT;
    for (size_t i = 0; i < all.size(); ++i) { std::snprintf(p[i].extensionName, sizeof p[i].extensionName, "%s", all[i]); p[i].extensionVersion = 1; }
    return XR_SUCCESS;
}
static int g_realOn = 0, g_realLayer = 0; // Meta's picture of the real room: started, its layer running
XRAPI_ATTR XrResult XRAPI_CALL MockCreatePassthrough(XrSession, const XrPassthroughCreateInfoFB* i, XrPassthroughFB* o) { g_realOn = (i->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB) != 0; *o = reinterpret_cast<XrPassthroughFB>(&g_realOn); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MockPassthroughStart(XrPassthroughFB) { g_realOn = 1; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MockPassthroughPause(XrPassthroughFB) { g_realOn = 0; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MockCreatePassthroughLayer(XrSession, const XrPassthroughLayerCreateInfoFB* i, XrPassthroughLayerFB* o) { if (i->purpose != XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB) return XR_ERROR_VALIDATION_FAILURE; g_realLayer = (i->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB) != 0; *o = reinterpret_cast<XrPassthroughLayerFB>(&g_realLayer); return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MockPassthroughLayerResume(XrPassthroughLayerFB) { g_realLayer = 1; return XR_SUCCESS; }
XRAPI_ATTR XrResult XRAPI_CALL MockPassthroughLayerPause(XrPassthroughLayerFB) { g_realLayer = 0; return XR_SUCCESS; }

// RDSCUMM: a binding only counts for the hand the application asks about.
static bool ForHand(MockSession* s, const XrActionStateGetInfo* info, const std::string& binding)
{
    if (info->subactionPath == XR_NULL_PATH) return true;
    const auto p = s->inst->pathStrings.find(info->subactionPath);
    return p != s->inst->pathStrings.end() && binding.compare(0, p->second.size() + 1, p->second + "/") == 0;
}

XRAPI_ATTR XrResult XRAPI_CALL MockGetActionStateBoolean(
    XrSession session, const XrActionStateGetInfo* info,
    XrActionStateBoolean* state)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    auto* a = info ? reinterpret_cast<MockAction*>(info->action) : nullptr;
    if (!s || !a || !state || a->type != XR_ACTION_TYPE_BOOLEAN_INPUT ||
        !ActionAttached(s, a)) return XR_ERROR_HANDLE_INVALID;
    static const char* paths[] = {
        "/user/hand/right/input/a/click", "/user/hand/right/input/b/click",
        "/user/hand/left/input/x/click", "/user/hand/left/input/y/click",
        "/user/hand/left/input/menu/click", "/user/hand/right/input/thumbstick/click"};
    static const unsigned frontendBits[] = { 1u << 0, 1u << 8, 1u << 1, 1u << 9, 1u << 3, 1u << 2 };
    const bool scripted = !s->inst->padScript.empty();
    const unsigned long padMask = scripted ? MockPadMask(s->inst) : MockButtonMask();
    unsigned bit = 0;
    for (const auto& binding : a->bindings)
        if (ForHand(s, info, binding)) for (unsigned n = 0; n < 6; ++n)
            if (binding == paths[n]) bit |= scripted ? frontendBits[n] : (1u << n);
    for (const auto& binding : a->bindings) // bit 12: free of the stick bits 4..7
        if (!scripted && binding == "/user/hand/left/input/thumbstick/click" && ForHand(s, info, binding)) bit |= 1u << 12;
    state->currentState = (padMask & bit) ? XR_TRUE : XR_FALSE;
    state->changedSinceLastSync = XR_TRUE;
    state->lastChangeTime = NowNs();
    state->isActive = Gone() ? XR_FALSE : XR_TRUE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockGetActionStateFloat(
    XrSession session, const XrActionStateGetInfo* info,
    XrActionStateFloat* state)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    auto* a = info ? reinterpret_cast<MockAction*>(info->action) : nullptr;
    if (!s || !a || !state || a->type != XR_ACTION_TYPE_FLOAT_INPUT ||
        !ActionAttached(s, a)) return XR_ERROR_HANDLE_INVALID;
    float value = 0.0f;
    for (const auto& binding : a->bindings) {
        if (!ForHand(s, info, binding)) continue;
        const char* env = nullptr;
        if (binding == "/user/hand/left/input/squeeze/value") env = "XRMOCK_LEFT_GRIP";
        else if (binding == "/user/hand/right/input/squeeze/value") env = "XRMOCK_RIGHT_GRIP";
        else if (binding == "/user/hand/left/input/trigger/value") env = "XRMOCK_LEFT_TRIGGER";
        else if (binding == "/user/hand/right/input/trigger/value") env = "XRMOCK_RIGHT_TRIGGER";
        if (env) {
            value = BareHands() ? 0.0f : (float)EnvD(env, 0.0);

            break;
        }
    }
    state->currentState = value;
    state->changedSinceLastSync = XR_TRUE;
    state->lastChangeTime = NowNs();
    state->isActive = Gone() ? XR_FALSE : XR_TRUE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockGetActionStateVector2f(
    XrSession session, const XrActionStateGetInfo* info,
    XrActionStateVector2f* state)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    auto* a = info ? reinterpret_cast<MockAction*>(info->action) : nullptr;
    if (!s || !a || !state || a->type != XR_ACTION_TYPE_VECTOR2F_INPUT ||
        !ActionAttached(s, a)) return XR_ERROR_HANDLE_INVALID;
    bool left = false;
    for (const auto& binding : a->bindings)
        if (ForHand(s, info, binding)) { left = binding == "/user/hand/left/input/thumbstick"; break; }
    const char* x = left ? "XRMOCK_LEFT_STICK_X" : "XRMOCK_RIGHT_STICK_X";
    const char* y = left ? "XRMOCK_LEFT_STICK_Y" : "XRMOCK_RIGHT_STICK_Y";
    state->currentState.x = (float)EnvD(x, 0.0);
    state->currentState.y = (float)EnvD(y, 0.0);
    if (left) {
        const unsigned long mask = MockPadMask(s->inst);
        if (mask & (1u << 4)) state->currentState.y = 1.0f;
        if (mask & (1u << 5)) state->currentState.y = -1.0f;
        if (mask & (1u << 6)) state->currentState.x = -1.0f;
        if (mask & (1u << 7)) state->currentState.x = 1.0f;
    }
    state->changedSinceLastSync = XR_TRUE;
    state->lastChangeTime = NowNs();
    state->isActive = Gone() ? XR_FALSE : XR_TRUE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockGetActionStatePose(
    XrSession session, const XrActionStateGetInfo* info,
    XrActionStatePose* state)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    auto* a = info ? reinterpret_cast<MockAction*>(info->action) : nullptr;
    if (!s || !a || !state || a->type != XR_ACTION_TYPE_POSE_INPUT ||
        !ActionAttached(s, a)) return XR_ERROR_HANDLE_INVALID;
    state->isActive = BareHands() || Gone() ? XR_FALSE : XR_TRUE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockCreateActionSpace(
    XrSession session, const XrActionSpaceCreateInfo* info, XrSpace* space)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    auto* a = info ? reinterpret_cast<MockAction*>(info->action) : nullptr;
    if (!s || !a || !space || a->type != XR_ACTION_TYPE_POSE_INPUT ||
        a->set->inst != s->inst) return XR_ERROR_HANDLE_INVALID;
    auto* sp = new MockSpace();
    sp->ses = s;
    sp->action = a;
    sp->actionPose = info->poseInActionSpace;
    sp->subactionPath = info->subactionPath;
    *space = reinterpret_cast<XrSpace>(sp);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockLocateSpace(
    XrSpace space, XrSpace baseSpace, XrTime time, XrSpaceLocation* location)
{
    auto* sp = reinterpret_cast<MockSpace*>(space);
    auto* base = reinterpret_cast<MockSpace*>(baseSpace);
    if (!sp || !base || !location || sp->ses != base->ses)
        return XR_ERROR_HANDLE_INVALID;
    location->pose = sp->action ? sp->actionPose : XrPosef{};
    if (!location->pose.orientation.w) location->pose.orientation.w = 1.0f;
    if (sp->action) {
        const auto path = sp->ses->inst->pathStrings.find(sp->subactionPath);
        location->pose.position.x = path != sp->ses->inst->pathStrings.end() &&
            path->second == "/user/hand/left" ? -0.2f : 0.2f;
        location->pose.position.y += 1.2f;
        location->pose.position.z -= 0.4f;
        const float yaw = Rad(EnvD("XRMOCK_AIM_YAW", 0)) * .5f, pitch = Rad(EnvD("XRMOCK_AIM_PITCH", 0)) * .5f;
        location->pose.position = {(float)EnvD("XRMOCK_AIM_X", .2), (float)EnvD("XRMOCK_AIM_Y", -.3), (float)EnvD("XRMOCK_AIM_Z", -.3)};
        if (path != sp->ses->inst->pathStrings.end() && path->second == "/user/hand/left" && std::getenv("XRMOCK_LEFT_X")) location->pose.position = {(float)EnvD("XRMOCK_LEFT_X", -.2), (float)EnvD("XRMOCK_LEFT_Y", location->pose.position.y), (float)EnvD("XRMOCK_LEFT_Z", location->pose.position.z)}; // RDSCUMM: the hands apart
        location->pose.orientation = {std::cos(yaw) * std::sin(pitch), std::sin(yaw) * std::cos(pitch), -std::sin(yaw) * std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    }
    location->locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
        XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT |
        XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    if (sp->action && BareHands()) location->locationFlags = 0;
    (void)time;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockApplyHapticFeedback(
    XrSession session, const XrHapticActionInfo* info,
    const XrHapticBaseHeader* hapticFeedback)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    auto* a = info ? reinterpret_cast<MockAction*>(info->action) : nullptr;
    if (!s || !a || !hapticFeedback || a->type != XR_ACTION_TYPE_VIBRATION_OUTPUT ||
        !ActionAttached(s, a)) return XR_ERROR_HANDLE_INVALID;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockLocateViews(
    XrSession session, const XrViewLocateInfo* info, XrViewState* viewState,
    uint32_t viewCapacityInput, uint32_t* viewCountOutput, XrView* views)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info || !viewState || !viewCountOutput) return XR_ERROR_HANDLE_INVALID;
    if (info->viewConfigurationType != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO)
        return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
    if (viewCapacityInput == 0) { *viewCountOutput = 2; return XR_SUCCESS; }
    if (viewCapacityInput < 2) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < 2; ++i)
        if (views[i].type != XR_TYPE_VIEW)
        {
            XME("XrView[%u].type = %d, not XR_TYPE_VIEW", i, (int)views[i].type);
            views[i].type = XR_TYPE_VIEW;
        }

    // Deterministic head: fixed position, fixed yaw/pitch (both 0 by default).
    // Eye i sits at -/+ ipd/2 (left eye is view 0 in OpenXR convention).
    // Optional toe-in yaws each eye inward so a convergence test is possible.
    C().Load(); // tests move the head while running
    const float half = 0.5f * C().ipd;
    const float yaw[2] = { Rad(-C().toe + C().headYaw), Rad(C().toe + C().headYaw) };
    const float pitch = Rad(C().headPitch);
    const float roll = Rad(C().headRoll);
    for (uint32_t i = 0; i < 2; ++i)
    {
        // q = qy(yaw) (x) qx(pitch) (x) qz(roll): intrinsic turn about the
        // view frame's own +y, then +x, then +z — the yaw-pitch-roll a real
        // runtime reports. qz multiplies on the RIGHT, so the roll axis is the
        // head's forward axis, not the world one.
        const float y = 0.5f * yaw[i], p = 0.5f * pitch, r = 0.5f * roll;
        const float cy = (float)std::cos(y), sy = (float)std::sin(y);
        const float cx = (float)std::cos(p), sx = (float)std::sin(p);
        const float cz = (float)std::cos(r), sz = (float)std::sin(r);
        const float x1 = cy * sx, y1 = sy * cx, z1 = -sy * sx, w1 = cy * cx;  // qy (x) qx
        views[i].pose.orientation.x = cz * x1 + sz * y1;
        views[i].pose.orientation.y = cz * y1 - sz * x1;
        views[i].pose.orientation.z = cz * z1 + sz * w1;
        views[i].pose.orientation.w = cz * w1;
        views[i].pose.position.x = (i == 0 ? -half : half) + C().headX;
        views[i].pose.position.y = C().headY;
        views[i].pose.position.z = C().headZ;
        views[i].fov.angleLeft = -Rad(C().fovL);
        views[i].fov.angleRight = Rad(C().fovR);
        views[i].fov.angleUp = Rad(C().fovU);
        views[i].fov.angleDown = -Rad(C().fovD);
        s->located[i] = views[i];
    }
    s->locatedValid = true;
    viewState->viewStateFlags = XR_VIEW_STATE_POSITION_TRACKED_BIT |
                                XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
    *viewCountOutput = 2;
    s->inst->locates++;
    return XR_SUCCESS;
}

// ----------------------------------------------------------------- swapchain
XRAPI_ATTR XrResult XRAPI_CALL MockEnumerateSwapchainFormats(
    XrSession session, uint32_t capacity, uint32_t* count, int64_t* formats)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !count) return XR_ERROR_HANDLE_INVALID;
    // D3D11 swapchain formats are DXGI_FORMAT values; most-preferred first.
    static const int64_t kFmt[] = {
        0x8C43, 0x8058, // GL_SRGB8_ALPHA8, GL_RGBA8
    };
    if (capacity == 0) { *count = (uint32_t)(sizeof(kFmt) / sizeof(kFmt[0])); return XR_SUCCESS; }
    if (capacity < sizeof(kFmt) / sizeof(kFmt[0])) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < sizeof(kFmt) / sizeof(kFmt[0]); ++i) formats[i] = kFmt[i];
    *count = (uint32_t)(sizeof(kFmt) / sizeof(kFmt[0]));
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockCreateSwapchain(
    XrSession session, const XrSwapchainCreateInfo* info, XrSwapchain* swapchain)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info || !swapchain) return XR_ERROR_HANDLE_INVALID;
    if (info->createFlags != 0)
    {
        XME("swapchain createFlags 0x%lx unsupported", (unsigned long)info->createFlags);
        return XR_ERROR_RUNTIME_FAILURE;
    }
    if (!info->width || !info->height || info->faceCount != 1 || info->arraySize != 1)
        return XR_ERROR_SWAPCHAIN_RECT_INVALID;
    if (info->sampleCount == 0 || info->sampleCount > 4)
        return XR_ERROR_VALIDATION_FAILURE;
    if (!(info->usageFlags & XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT))
    {
        XME("swapchain usage flags 0x%lx lack COLOR_ATTACHMENT",
            (unsigned long)info->usageFlags);
        return XR_ERROR_RUNTIME_FAILURE;
    }

    auto* sc = new MockSwapchain();
    sc->ses = s;
    sc->ci = *info;
    sc->imgs.resize(info->arraySize * C().img);
    sc->own.resize(info->arraySize * C().img, 0);

    for (uint32_t i = 0; i < sc->imgs.size(); ++i) {
        glGenTextures(1, &sc->own[i]); glBindTexture(GL_TEXTURE_2D, sc->own[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)info->format, info->width, info->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        sc->imgs[i].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR; sc->imgs[i].image = sc->own[i];
    }

    *swapchain = reinterpret_cast<XrSwapchain>(sc);
    XM("swapchain %ux%u fmt %lld sample %u images %u usage 0x%lx (textures on app device)",
       info->width, info->height, (long long)info->format, info->sampleCount,
       (unsigned)sc->imgs.size(), (unsigned long)info->usageFlags);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockDestroySwapchain(XrSwapchain swapchain)
{
    auto* sc = reinterpret_cast<MockSwapchain*>(swapchain);
    if (!sc) return XR_ERROR_HANDLE_INVALID;
    glDeleteTextures((GLsizei)sc->own.size(), sc->own.data());
    delete sc;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockEnumerateSwapchainImages(
    XrSwapchain swapchain, uint32_t capacity, uint32_t* count,
    XrSwapchainImageBaseHeader* images)
{
    auto* sc = reinterpret_cast<MockSwapchain*>(swapchain);
    if (!sc || !count) return XR_ERROR_HANDLE_INVALID;
    if (capacity == 0) { *count = (uint32_t)sc->imgs.size(); return XR_SUCCESS; }
    if (capacity < sc->imgs.size()) return XR_ERROR_SIZE_INSUFFICIENT;
    auto* arr = reinterpret_cast<XrSwapchainImageOpenGLKHR*>(images);
    for (uint32_t i = 0; i < sc->imgs.size(); ++i)
    {
        if (arr[i].type != XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR)
        {
            XME("swapchain image %u type = %d, not XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR", i,
                (int)arr[i].type);
            arr[i].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
        }
        arr[i].image = sc->imgs[i].image;
    }
    *count = (uint32_t)sc->imgs.size();
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockAcquireSwapchainImage(
    XrSwapchain swapchain, const XrSwapchainImageAcquireInfo* info, uint32_t* index)
{
    auto* sc = reinterpret_cast<MockSwapchain*>(swapchain);
    if (!sc || !info || !index) return XR_ERROR_HANDLE_INVALID;
    if (sc->acquired >= 0)
    {
        XME("acquire while image %d still unreleased", sc->acquired);
        sc->ses->inst->orderErrors++;
        return XR_ERROR_CALL_ORDER_INVALID;
    }
    // Simple round-robin ready queue: exactly what a runtime does with N images.
    const uint32_t n = (uint32_t)sc->imgs.size();
    *index = sc->nextReady % n;
    sc->nextReady = (sc->nextReady + 1) % n;
    sc->acquired = (int)*index;
    sc->ses->inst->acquires++;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockWaitSwapchainImage(
    XrSwapchain swapchain, const XrSwapchainImageWaitInfo* info)
{
    auto* sc = reinterpret_cast<MockSwapchain*>(swapchain);
    if (!sc || !info) return XR_ERROR_HANDLE_INVALID;
    if (sc->acquired < 0)
    {
        XME("wait with no acquired image");
        sc->ses->inst->orderErrors++;
        return XR_ERROR_CALL_ORDER_INVALID;
    }
    return XR_SUCCESS;   // mock images are always ready
}

XRAPI_ATTR XrResult XRAPI_CALL MockReleaseSwapchainImage(
    XrSwapchain swapchain, const XrSwapchainImageReleaseInfo* info)
{
    auto* sc = reinterpret_cast<MockSwapchain*>(swapchain);
    if (!sc || !info) return XR_ERROR_HANDLE_INVALID;
    if (sc->acquired < 0)
    {
        XME("release with no acquired image");
        sc->ses->inst->orderErrors++;
        return XR_ERROR_CALL_ORDER_INVALID;
    }
    sc->acquired = -1;
    return XR_SUCCESS;
}

// --------------------------------------------------------------------- frame
XRAPI_ATTR XrResult XRAPI_CALL MockWaitFrame(
    XrSession session, const XrFrameWaitInfo* info, XrFrameState* state)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info || !state) return XR_ERROR_HANDLE_INVALID;
    if (!s->begun)
    {
        XME("xrWaitFrame before xrBeginSession");
        s->inst->orderErrors++;
        return XR_ERROR_SESSION_NOT_RUNNING;
    }

    // Pace like a real display so frame pacing / predicted display time are real.
    const XrTime interval = (XrTime)(1000000000.0 / (double)C().hz);
    XrTime now = NowNs();
    if (s->next < now) s->next = now + interval / 2;
#ifdef __ANDROID__
    if (const XrTime left = s->next - now; left > 0) { const timespec t{(time_t)(left / 1000000000), (long)(left % 1000000000)}; nanosleep(&t, nullptr); }
#else
    // Sleep(DWORD) can overshoot by a Windows timer quantum and made the
    // 120 Hz pacing fixture run around 100 Hz even with <1 ms application
    // work. Use a high-resolution wait plus a bounded final yield instead.
    static HANDLE frameTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x2, TIMER_ALL_ACCESS);
    XrTime remaining = s->next - now;
    if (remaining > 250000 && frameTimer) {
        LARGE_INTEGER due;
        due.QuadPart = -(remaining - 200000) / 100;
        if (SetWaitableTimer(frameTimer, &due, 0, nullptr, nullptr, FALSE))
            WaitForSingleObject(frameTimer, INFINITE);
    } else if (remaining > 2000000) Sleep((DWORD)(remaining / 1000000) - 1);
    while (NowNs() < s->next) SwitchToThread();
#endif
    s->next += interval;

    if (s->state != XR_SESSION_STATE_FOCUSED)
    {
        // Real runtimes walk SYNCHRONIZED -> VISIBLE -> FOCUSED after the first
        // wait; feed the same sequence so the app's state machine is exercised.
        const XrSessionState steps[] = {
            XR_SESSION_STATE_SYNCHRONIZED, XR_SESSION_STATE_VISIBLE, XR_SESSION_STATE_FOCUSED
        };
        int want = (int)XR_SESSION_STATE_SYNCHRONIZED;
        for (auto st : steps)
        {
            if ((int)s->state < want)
            {
                PushState(s->inst, session, st);
                s->state = st;
            }
            want++;
        }
    }

    state->type = XR_TYPE_FRAME_STATE;
    state->next = nullptr;
    state->predictedDisplayTime = s->next;
    state->predictedDisplayPeriod = (XrDuration)(1000000000.0 / (double)C().hz);
    state->shouldRender = XR_TRUE;
    s->inst->waits++;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockBeginFrame(
    XrSession session, const XrFrameBeginInfo* info)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info) return XR_ERROR_HANDLE_INVALID;
    if (!s->begun) return XR_ERROR_SESSION_NOT_RUNNING;
    if (s->inst->frameOpen)
    {
        XME("xrBeginFrame while a frame is still open");
        s->inst->orderErrors++;
        return XR_ERROR_CALL_ORDER_INVALID;
    }
    s->inst->frameOpen = true;
    s->inst->begins++;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL MockEndFrame(
    XrSession session, const XrFrameEndInfo* info)
{
    auto* s = reinterpret_cast<MockSession*>(session);
    if (!s || !info) return XR_ERROR_HANDLE_INVALID;
    if (!s->inst->frameOpen)
    {
        XME("xrEndFrame without xrBeginFrame");
        s->inst->orderErrors++;
        return XR_ERROR_CALL_ORDER_INVALID;
    }
    s->inst->frameOpen = false;
    s->inst->ends++;
    if (info->layerCount == 0) { s->inst->endsEmpty++; return XR_SUCCESS; }
    if (!info->layers) return XR_ERROR_VALIDATION_FAILURE;

    for (uint32_t k = 0; k < info->layerCount; ++k)
    {
        const auto* base = info->layers[k];
        if (!base) return XR_ERROR_VALIDATION_FAILURE;
        if (base->type == XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB) { // RDSCUMM: behind everything, and the picture over it must be see-through
            const bool ok = k == 0 && g_realOn && g_realLayer && EnvU("XRMOCK_REAL", 0) == 2 && info->layerCount > 1 && (info->layers[1]->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT);
            if (!ok) { XME("the real room's layer is not first, not running, or hidden"); s->inst->otherErrors++; }
            static bool said = false; if (ok && !said) { said = true; XM("the real room is shown (extension)"); }
            continue;
        }
        if (info->environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND) {
            const bool ok = EnvU("XRMOCK_REAL", 0) == 1 && (base->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT);
            if (!ok) { XME("transparent picture without support or flag"); s->inst->otherErrors++; }
            static bool said = false; if (ok && !said) { said = true; XM("the real room is shown (transparent dots)"); }
        }
        if (base->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION)
        {
            XME("layer %u has unsupported type %d (mock only draws projection)", k, (int)base->type);
            s->inst->otherErrors++;
            continue;
        }
        const auto* p = reinterpret_cast<const XrCompositionLayerProjection*>(base);
        if (p->viewCount != 2)
        {
            XME("projection layer viewCount %u (mock is stereo)", p->viewCount);
            s->inst->otherErrors++;
            continue;
        }
        for (uint32_t v = 0; v < p->viewCount; ++v)
        {
            const auto& lv = p->views[v];
            if (!lv.subImage.swapchain)
            {
                XME("view %u subImage has no swapchain", v);
                s->inst->otherErrors++;
                continue;
            }
            auto* sc = reinterpret_cast<MockSwapchain*>(lv.subImage.swapchain);
            if (sc->ses != s)
            {
                XME("view %u swapchain belongs to another session", v);
                s->inst->otherErrors++;
            }
            if (lv.subImage.imageRect.extent.width != (int32_t)sc->ci.width ||
                lv.subImage.imageRect.extent.height != (int32_t)sc->ci.height)
            {
                XME("view %u imageRect %dx%d != swapchain %ux%u", v,
                    lv.subImage.imageRect.extent.width, lv.subImage.imageRect.extent.height,
                    sc->ci.width, sc->ci.height);
                s->inst->otherErrors++;
            }
            if (!s->locatedValid) continue;
            const XrPosef& a = lv.pose;
            const XrPosef& b = s->located[v].pose;
            const float dp = std::fabs(a.position.x - b.position.x) +
                             std::fabs(a.position.y - b.position.y) +
                             std::fabs(a.position.z - b.position.z) +
                             std::fabs(a.orientation.x - b.orientation.x) +
                             std::fabs(a.orientation.y - b.orientation.y) +
                             std::fabs(a.orientation.z - b.orientation.z) +
                             std::fabs(a.orientation.w - b.orientation.w);
            if (dp > 1e-6f)
            {
                XME("view %u layer pose differs from xrLocateViews by %.6f", v, (double)dp);
                s->inst->poseMismatch++;
            }
            const float df = std::fabs(lv.fov.angleLeft - s->located[v].fov.angleLeft) +
                             std::fabs(lv.fov.angleRight - s->located[v].fov.angleRight) +
                             std::fabs(lv.fov.angleUp - s->located[v].fov.angleUp) +
                             std::fabs(lv.fov.angleDown - s->located[v].fov.angleDown);
            if (df > 1e-6f)
            {
                XME("view %u layer fov differs from xrLocateViews by %.6f rad", v, (double)df);
                s->inst->fovMismatch++;
            }
        }
    }
    return XR_SUCCESS;
}

// -------------------------------------------------------------- function table
XRAPI_ATTR XrResult XRAPI_CALL MockGetOpenGLRequirements(XrInstance, XrSystemId, XrGraphicsRequirementsOpenGLKHR* r)
{
    if (!r) return XR_ERROR_VALIDATION_FAILURE;
    r->minApiVersionSupported = XR_MAKE_VERSION(3, 3, 0); r->maxApiVersionSupported = XR_MAKE_VERSION(4, 6, 0);
    return XR_SUCCESS;
}
struct Entry { const char* name; PFN_xrVoidFunction fn; };

const Entry kTable[] = {
    {"xrGetInstanceProcAddr", nullptr},
#ifdef __ANDROID__
    {"xrGetOpenGLESGraphicsRequirementsKHR", (PFN_xrVoidFunction)MockGetOpenGLRequirements},
#endif
    {"xrGetOpenGLGraphicsRequirementsKHR", (PFN_xrVoidFunction)MockGetOpenGLRequirements},
    {"xrCreateInstance", (PFN_xrVoidFunction)MockCreateInstance},
    {"xrDestroyInstance", (PFN_xrVoidFunction)MockDestroyInstance},
    {"xrGetSystem", (PFN_xrVoidFunction)MockGetSystem},
    {"xrEnumerateViewConfigurations", (PFN_xrVoidFunction)MockEnumerateViewConfigurations},
    {"xrGetViewConfigurationProperties", (PFN_xrVoidFunction)MockGetViewConfigurationProperties},
    {"xrEnumerateViewConfigurationViews", (PFN_xrVoidFunction)MockEnumerateViewConfigurationViews},
    {"xrEnumerateEnvironmentBlendModes", (PFN_xrVoidFunction)MockEnumerateEnvironmentBlendModes},
    {"xrCreateSession", (PFN_xrVoidFunction)MockCreateSession},
    {"xrDestroySession", (PFN_xrVoidFunction)MockDestroySession},
    {"xrBeginSession", (PFN_xrVoidFunction)MockBeginSession},
    {"xrEndSession", (PFN_xrVoidFunction)MockEndSession},
    {"xrRequestExitSession", (PFN_xrVoidFunction)MockRequestExitSession},
    {"xrPollEvent", (PFN_xrVoidFunction)MockPollEvent},
    {"xrCreateReferenceSpace", (PFN_xrVoidFunction)MockCreateReferenceSpace},
    {"xrDestroySpace", (PFN_xrVoidFunction)MockDestroySpace},
    {"xrStringToPath", (PFN_xrVoidFunction)MockStringToPath},
    {"xrCreateActionSet", (PFN_xrVoidFunction)MockCreateActionSet},
    {"xrCreateAction", (PFN_xrVoidFunction)MockCreateAction},
    {"xrSuggestInteractionProfileBindings", (PFN_xrVoidFunction)MockSuggestInteractionProfileBindings},
    {"xrAttachSessionActionSets", (PFN_xrVoidFunction)MockAttachSessionActionSets},
    {"xrSyncActions", (PFN_xrVoidFunction)MockSyncActions},
    {"xrGetActionStateBoolean", (PFN_xrVoidFunction)MockGetActionStateBoolean},
    {"xrGetActionStateFloat", (PFN_xrVoidFunction)MockGetActionStateFloat},
    {"xrGetActionStateVector2f", (PFN_xrVoidFunction)MockGetActionStateVector2f},
    {"xrGetActionStatePose", (PFN_xrVoidFunction)MockGetActionStatePose},
    {"xrCreateActionSpace", (PFN_xrVoidFunction)MockCreateActionSpace},
    {"xrLocateSpace", (PFN_xrVoidFunction)MockLocateSpace},
    {"xrApplyHapticFeedback", (PFN_xrVoidFunction)MockApplyHapticFeedback},
    {"xrLocateViews", (PFN_xrVoidFunction)MockLocateViews},
    {"xrEnumerateSwapchainFormats", (PFN_xrVoidFunction)MockEnumerateSwapchainFormats},
    {"xrCreateSwapchain", (PFN_xrVoidFunction)MockCreateSwapchain},
    {"xrDestroySwapchain", (PFN_xrVoidFunction)MockDestroySwapchain},
    {"xrEnumerateSwapchainImages", (PFN_xrVoidFunction)MockEnumerateSwapchainImages},
    {"xrAcquireSwapchainImage", (PFN_xrVoidFunction)MockAcquireSwapchainImage},
    {"xrWaitSwapchainImage", (PFN_xrVoidFunction)MockWaitSwapchainImage},
    {"xrReleaseSwapchainImage", (PFN_xrVoidFunction)MockReleaseSwapchainImage},
    {"xrWaitFrame", (PFN_xrVoidFunction)MockWaitFrame},
    {"xrBeginFrame", (PFN_xrVoidFunction)MockBeginFrame},
    {"xrEndFrame", (PFN_xrVoidFunction)MockEndFrame},
    {"xrEnumerateInstanceExtensionProperties", (PFN_xrVoidFunction)MockExtensions},
    {"xrCreateHandTrackerEXT", (PFN_xrVoidFunction)MockCreateHandTracker},
    {"xrDestroyHandTrackerEXT", (PFN_xrVoidFunction)MockDestroyHandTracker},
    {"xrLocateHandJointsEXT", (PFN_xrVoidFunction)MockLocateHandJoints},
    {"xrCreatePassthroughFB", (PFN_xrVoidFunction)MockCreatePassthrough},
    {"xrPassthroughStartFB", (PFN_xrVoidFunction)MockPassthroughStart},
    {"xrPassthroughPauseFB", (PFN_xrVoidFunction)MockPassthroughPause},
    {"xrCreatePassthroughLayerFB", (PFN_xrVoidFunction)MockCreatePassthroughLayer},
    {"xrPassthroughLayerResumeFB", (PFN_xrVoidFunction)MockPassthroughLayerResume},
    {"xrPassthroughLayerPauseFB", (PFN_xrVoidFunction)MockPassthroughLayerPause},
};

XRAPI_ATTR XrResult XRAPI_CALL MockGetInstanceProcAddr(
    XrInstance instance, const char* name, PFN_xrVoidFunction* fn)
{
    if (!name || !fn) return XR_ERROR_VALIDATION_FAILURE;
    if (!std::strcmp(name, "xrGetInstanceProcAddr"))
    {
        *fn = (PFN_xrVoidFunction)MockGetInstanceProcAddr;
        return XR_SUCCESS;
    }
    for (const auto& e : kTable)
        if (e.fn && !std::strcmp(name, e.name)) { *fn = e.fn; return XR_SUCCESS; }
    *fn = nullptr;
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}

}  // namespace

// ------------------------------------------------------------- loader ABI glue
// The only symbol a loader may call before negotiation, so it has to be an
// undecorated dllexport (OpenXR runtimes do the same via XRA_EXPORT).
extern "C" EXPORTED XrResult XRAPI_CALL xrNegotiateLoaderRuntimeInterface(
    const XrNegotiateLoaderInfo* loaderInfo, XrNegotiateRuntimeRequest* runtimeRequest)
{
    if (!loaderInfo || !runtimeRequest) return XR_ERROR_VALIDATION_FAILURE;
    if (loaderInfo->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        loaderInfo->structVersion != XR_LOADER_INFO_STRUCT_VERSION ||
        loaderInfo->structSize != sizeof(XrNegotiateLoaderInfo) ||
        runtimeRequest->structType != XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST ||
        runtimeRequest->structSize != sizeof(XrNegotiateRuntimeRequest))
    {
        XME("negotiate struct mismatch (loader type %d v%u size %zu; request type %d size %zu)",
            (int)loaderInfo->structType, loaderInfo->structVersion, loaderInfo->structSize,
            (int)runtimeRequest->structType, runtimeRequest->structSize);
        return XR_ERROR_RUNTIME_FAILURE;
    }
    if (loaderInfo->minInterfaceVersion > XR_CURRENT_LOADER_RUNTIME_VERSION ||
        loaderInfo->maxInterfaceVersion < XR_CURRENT_LOADER_RUNTIME_VERSION)
    {
        XME("loader interface %u..%u unsupported", loaderInfo->minInterfaceVersion,
            loaderInfo->maxInterfaceVersion);
        return XR_ERROR_RUNTIME_FAILURE;
    }
    if (XR_VERSION_MAJOR(loaderInfo->minApiVersion) > 1 ||
        XR_VERSION_MAJOR(loaderInfo->maxApiVersion) < 1)
    {
        XME("loader api %llu..%llu unsupported",
            (unsigned long long)loaderInfo->minApiVersion,
            (unsigned long long)loaderInfo->maxApiVersion);
        return XR_ERROR_API_VERSION_UNSUPPORTED;
    }

    g.Load();
    runtimeRequest->runtimeInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
    runtimeRequest->runtimeApiVersion = XR_MAKE_VERSION(1, 0, 34);
    runtimeRequest->getInstanceProcAddr = MockGetInstanceProcAddr;
    XM("negotiated: loader interface %u, api 1.0.34; mock ready",
       XR_CURRENT_LOADER_RUNTIME_VERSION);
    return XR_SUCCESS;
}
