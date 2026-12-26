// SPDX-License-Identifier: GPL-3.0-or-later
#include "quest.h"
#include "SDL.h"
#include "version.h"
#include <aaudio/AAudio.h>
#include <android/asset_manager.h>
#include <android/configuration.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <jni.h>
#include <mutex>
#include <sstream>
#include <thread>
#include <unistd.h>
#include <vector>
namespace fs = std::filesystem;

// ---- clock
static const auto t0 = std::chrono::steady_clock::now();
Uint32 SDL_GetTicks() { return (Uint32)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); }
void SDL_Delay(Uint32 ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// ---- sound: one stream at a time
namespace {
struct Sound {
    std::mutex m; AAudioStream *s = nullptr; SDL_AudioSpec spec{}; bool wanted = false, held = false; std::atomic<bool> lost{false};
    static aaudio_data_callback_result_t data(AAudioStream *, void *u, void *out, int32_t frames) { auto &k = ((Sound *)u)->spec; k.callback(k.userdata, (Uint8 *)out, frames * 4); return AAUDIO_CALLBACK_RESULT_CONTINUE; }
    static void error(AAudioStream *, void *u, aaudio_result_t) { ((Sound *)u)->lost = true; }      // other speakers, for example: opened again by tend()
    bool open() {
        AAudioStreamBuilder *b = nullptr; if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16); AAudioStreamBuilder_setChannelCount(b, 2); AAudioStreamBuilder_setSampleRate(b, spec.freq);
        AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME); AAudioStreamBuilder_setFramesPerDataCallback(b, spec.samples);
        AAudioStreamBuilder_setDataCallback(b, data, this); AAudioStreamBuilder_setErrorCallback(b, error, this);
        const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s); AAudioStreamBuilder_delete(b); if (r != AAUDIO_OK) { s = nullptr; std::fprintf(stderr, "no sound: %s\n", AAudio_convertResultToText(r)); return false; }
        lost = false; return true;
    }
    void apply() { if (!s) return; if (wanted && !held) AAudioStream_requestStart(s); else AAudioStream_requestPause(s); }
    void close() { if (s) { AAudioStream_requestStop(s); AAudioStream_close(s); s = nullptr; } }
    void tend() { if (!lost) return; std::lock_guard<std::mutex> l(m); if (!spec.callback) return; close(); if (open()) apply(); else lost = false; }
    void hold(bool h) { std::lock_guard<std::mutex> l(m); held = h; apply(); }
} sound;
}
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *, int, const SDL_AudioSpec *want, SDL_AudioSpec *got, int) { std::lock_guard<std::mutex> l(sound.m); sound.close(); sound.spec = *want; sound.wanted = false; if (got) *got = *want; if (sound.open()) return 1; sound.spec.callback = nullptr; return 0; }
void SDL_PauseAudioDevice(SDL_AudioDeviceID, int p) { std::lock_guard<std::mutex> l(sound.m); sound.wanted = !p; sound.apply(); }
void SDL_CloseAudioDevice(SDL_AudioDeviceID) { std::lock_guard<std::mutex> l(sound.m); sound.close(); sound.spec.callback = nullptr; }

namespace rds::quest {
android_app *app = nullptr;
namespace {
std::string g_folder; bool g_private = false; std::atomic<bool> g_resumed{false}, g_closing{false};
void onCommand(android_app *, int32_t c) {
    if (c == APP_CMD_RESUME) { g_resumed = true; sound.hold(false); }
    if (c == APP_CMD_PAUSE) { g_resumed = false; sound.hold(true); }
    if (c == APP_CMD_DESTROY) g_closing = true;
}
// Java, from any thread. A failure is noted and leaves empty hands.
struct Java {
    JNIEnv *e = nullptr; bool mine = false;
    Java() { if (app->activity->vm->GetEnv((void **)&e, JNI_VERSION_1_6) != JNI_OK) mine = app->activity->vm->AttachCurrentThread(&e, nullptr) == JNI_OK; if (e) e->PushLocalFrame(48); }
    ~Java() { if (e) { bad(); e->PopLocalFrame(nullptr); } if (mine) app->activity->vm->DetachCurrentThread(); }
    bool bad() { if (!e->ExceptionCheck()) return false; e->ExceptionDescribe(); e->ExceptionClear(); return true; }
    jobject me() const { return app->activity->clazz; }
    jmethodID method(jclass c, const char *n, const char *s) { jmethodID m = e->GetMethodID(c, n, s); return bad() ? nullptr : m; }
    template <class... A> jobject call(jobject o, const char *n, const char *s, A... a) { if (!o) return nullptr; jmethodID m = method(e->GetObjectClass(o), n, s); if (!m) return nullptr; jobject r = e->CallObjectMethod(o, m, a...); return bad() ? nullptr : r; }
    template <class... A> int number(jobject o, const char *n, const char *s, A... a) { if (!o) return -1; jmethodID m = method(e->GetObjectClass(o), n, s); if (!m) return -1; const int r = e->CallIntMethod(o, m, a...); return bad() ? -1 : r; }
    template <class... A> bool run(jobject o, const char *n, const char *s, A... a) { if (!o) return false; jmethodID m = method(e->GetObjectClass(o), n, s); if (!m) return false; e->CallVoidMethod(o, m, a...); return !bad(); }
    template <class... A> jobject make(const char *c, const char *s, A... a) { jclass k = e->FindClass(c); if (bad()) return nullptr; jmethodID m = method(k, "<init>", s); if (!m) return nullptr; jobject r = e->NewObject(k, m, a...); return bad() ? nullptr : r; }
    template <class... A> jobject fixed(const char *c, const char *n, const char *s, A... a) { jclass k = e->FindClass(c); if (bad()) return nullptr; jmethodID m = e->GetStaticMethodID(k, n, s); if (bad()) return nullptr; jobject r = e->CallStaticObjectMethod(k, m, a...); return bad() ? nullptr : r; }
    jstring text(const char *s) { return e->NewStringUTF(s); }
};
const char *kStorage = "android.permission.WRITE_EXTERNAL_STORAGE";
bool allowed() { Java j; return j.e && j.number(j.me(), "checkSelfPermission", "(Ljava/lang/String;)I", j.text(kStorage)) == 0; }
void ask() { Java j; if (!j.e) return; jobjectArray a = j.e->NewObjectArray(1, j.e->FindClass("java/lang/String"), j.text(kStorage)); j.run(j.me(), "requestPermissions", "([Ljava/lang/String;I)V", a, 1); }

// What the program prints goes to Android's log and, for reports of problems, to log.txt in the player's folder.
void keepLog() {
    int p[2]; if (pipe(p)) return; std::setvbuf(stdout, nullptr, _IOLBF, 0); std::setvbuf(stderr, nullptr, _IONBF, 0); dup2(p[1], 1); dup2(p[1], 2); ::close(p[1]);
    std::thread([fd = p[0], name = g_folder + "/log.txt"] {
        std::ofstream f(name, std::ios::trunc); std::string line; std::size_t all = 0; char b[1024];
        for (ssize_t n; (n = read(fd, b, sizeof b)) > 0;) for (ssize_t i = 0; i < n; ++i) if (b[i] != '\n') line += b[i]; else {
            __android_log_write(ANDROID_LOG_INFO, "RetroDepth", line.c_str()); if (all < 2000000) { f << line << '\n'; f.flush(); all += line.size() + 1; } line.clear(); }
    }).detach();
}
bool copyAsset(const std::string &from, const fs::path &to) {
    AAsset *a = AAssetManager_open(app->activity->assetManager, from.c_str(), AASSET_MODE_STREAMING); if (!a) return false;
    std::error_code e; fs::create_directories(to.parent_path(), e); std::ofstream o(to, std::ios::binary | std::ios::trunc); std::vector<char> b(1 << 16); int n; while ((n = AAsset_read(a, b.data(), b.size())) > 0) o.write(b.data(), n);
    AAsset_close(a); o.close(); return n == 0 && o.good();
}
std::string slurp(const fs::path &p) { std::ifstream f(p, std::ios::binary); std::ostringstream o; o << f.rdbuf(); return o.str(); }
bool writable(const std::string &d) { std::error_code e; fs::create_directories(d + "/roms", e); fs::create_directories(d + "/saves", e); const std::string t = d + "/.try"; { std::ofstream f(t); f << 1; if (!f.good()) return false; } fs::remove(t, e); return fs::exists(d + "/roms", e); }
}

void pump(int wait) {
    for (;;) { android_poll_source *s = nullptr; int ev; const int id = ALooper_pollOnce(wait, nullptr, &ev, (void **)&s); if (id < 0) break; if (s) s->process(app, s); if (app->destroyRequested) { g_closing = true; break; } wait = 0; }
    sound.tend();
}
bool closing() { return g_closing || app->destroyRequested; }
bool resumed() { return g_resumed; }
const std::string &folder() { return g_folder; }
bool folderIsPrivate() { return g_private; }
std::string language() { char l[3] = {}; AConfiguration_getLanguage(app->config, l); return l; }

bool start() {
    app->onAppCmd = onCommand;
    while (!g_resumed && !closing()) pump(50);
    if (!allowed() && !closing()) {      // the question covers the program: it pauses, and comes back with the answer
        ask(); bool away = false; for (int i = 0; i < 1200 && !closing(); ++i) { pump(50); if (!g_resumed) away = true; if (allowed()) break; if (away && g_resumed) { for (int k = 0; k < 10; ++k) pump(50); if (g_resumed) break; } }
    }
    if (closing()) return false;
    g_folder = "/sdcard/RetroDepth"; if (!allowed() || !writable(g_folder)) { g_folder = app->activity->externalDataPath ? app->activity->externalDataPath : app->activity->internalDataPath; g_private = true; writable(g_folder); }
    keepLog(); std::printf("RetroDepth Adventures %s, folder %s\n", RDS_VERSION, g_folder.c_str());
    // Rooms and tables: from the package to the program's own storage, once for each package.
    const fs::path in = app->activity->internalDataPath; std::error_code e; fs::create_directories(in, e);
    copyAsset("files.txt", in / "files.new"); const std::string list = slurp(in / "files.new");
    if (list.empty() || list != slurp(in / "files.txt")) {
        fs::remove_all(in / "rooms", e); fs::remove_all(in / "engine-data", e); std::istringstream f(list); std::string n; bool good = !list.empty(); std::getline(f, n);      // first line: the build
        while (std::getline(f, n)) if (!n.empty() && !copyAsset(n, in / n)) { good = false; std::printf("missing in the package: %s\n", n.c_str()); }
        if (good) fs::rename(in / "files.new", in / "files.txt", e);
    }
    copyAsset("PUT GAMES HERE.txt", g_folder + "/roms/PUT GAMES HERE.txt"); fs::current_path(in, e);
    if (const std::string s = slurp("say.txt"); !s.empty()) { setenv("RDS_SAY", s.c_str(), 1); fs::remove("say.txt", e); }
    return true;
}
std::string fetch(const char *address) {
    std::string out; Java j; if (!j.e) return out; jobject u = j.make("java/net/URL", "(Ljava/lang/String;)V", j.text(address)), c = j.call(u, "openConnection", "()Ljava/net/URLConnection;"); if (!c) return out;
    j.run(c, "setConnectTimeout", "(I)V", 5000); j.run(c, "setReadTimeout", "(I)V", 5000); j.run(c, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V", j.text("User-Agent"), j.text("retrodepth-adventures"));
    if (j.number(c, "getResponseCode", "()I") != 200) return out; jobject in = j.call(c, "getInputStream", "()Ljava/io/InputStream;"); if (!in) return out;
    jbyteArray b = j.e->NewByteArray(4096); for (int n; out.size() < 65536 && (n = j.number(in, "read", "([B)I", b)) > 0;) { const auto at = out.size(); out.resize(at + n); j.e->GetByteArrayRegion(b, 0, n, (jbyte *)&out[at]); }
    j.run(in, "close", "()V"); return out;
}
void openPage(const char *address) {
    Java j; if (!j.e) return; jobject u = j.fixed("android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;", j.text(address)), i = j.make("android/content/Intent", "(Ljava/lang/String;Landroid/net/Uri;)V", j.text("android.intent.action.VIEW"), u);
    if (i) j.run(j.me(), "startActivity", "(Landroid/content/Intent;)V", i);
}
void restart(const std::string &message) {
    { std::ofstream f(std::string(app->activity->internalDataPath) + "/say.txt"); f << message; }
    { Java j; if (j.e) { jobject i = j.make("android/content/Intent", "()V"), name = j.call(j.me(), "getComponentName", "()Landroid/content/ComponentName;"); if (i && name) { j.call(i, "setComponent", "(Landroid/content/ComponentName;)Landroid/content/Intent;", name);
        j.call(i, "setAction", "(Ljava/lang/String;)Landroid/content/Intent;", j.text("android.intent.action.MAIN")); j.call(i, "addCategory", "(Ljava/lang/String;)Landroid/content/Intent;", j.text("org.khronos.openxr.intent.category.IMMERSIVE_HMD")); j.call(i, "addCategory", "(Ljava/lang/String;)Landroid/content/Intent;", j.text("com.oculus.intent.category.VR"));
        j.call(i, "addFlags", "(I)Landroid/content/Intent;", 0x10000000 | 0x8000); j.run(j.me(), "startActivity", "(Landroid/content/Intent;)V", i); } } }
    usleep(200000); std::_Exit(0);
}
}
