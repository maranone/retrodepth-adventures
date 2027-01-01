// SPDX-License-Identifier: GPL-3.0-or-later
// The ScummVM backend: screen, mouse, sound, clock and files for an engine that runs inside our program.
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include <SDL.h>
#undef main
#include "common/scummsys.h"
#include "common/events.h"
#include "common/config-manager.h"
#include "common/fs.h"
#include "backends/modular-backend.h"
#include "backends/graphics/graphics.h"
#include "backends/mixer/mixer.h"
#include "backends/events/default/default-events.h"
#include "backends/timer/default/default-timer.h"
#include "backends/saves/default/default-saves.h"
#ifdef _WIN32
#include "backends/fs/windows/windows-fs-factory.h"
#else
#include "backends/fs/posix/posix-fs-factory.h"
#include <pthread.h>
#define WindowsFilesystemFactory POSIXFilesystemFactory
#endif
#include "audio/mixer_intern.h"
#include "base/main.h"
#include "graphics/surface.h"

#include "host.h"
#include "shelf.h"
#include "engines/engine.h"
#include "scumm/bomp.h"
#include "capture.h"
#include "capture_sci.h"
#include "capture_gob.h"
#include "capture_kyra.h"
#include "capture_ags.h"
#include "capture_wme.h"
#include "capture_sky.h"
#include "capture_sword1.h"
#include "capture_saga.h"
#include "capture_blade.h"
#include "capture_grim.h"
#include "voice.h"
#include "name.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>
#include <filesystem>
#include <fstream>
#include <ctime>

namespace Scumm {
class ScummEngine; class Actor;
extern void (*g_rdsFrameHook)(ScummEngine *);
extern void (*g_rdsActorHook)(ScummEngine *, Actor *);
extern void (*g_rdsBlastHook)(ScummEngine *, const BompDrawData &, int);
extern void (*g_rdsStageHook)(ScummEngine *, int);
extern void (*g_rdsVideoHook)(bool);
extern bool g_rdsWideMouse;
}

namespace rds {
namespace {

struct Shared {
    HostOptions opt; bool fromMenu = false;
    std::thread thread;
    std::atomic<bool> sierra{false}, running{false}, quit{false}, close{false}, menu{false}, ran{false}, menuThing{false}, vars{false}; std::atomic<bool> naming{false}, titles{false};   // close: the whole program; ran: a game engine has started
    std::atomic<int> blade{-1}, saga{0}, video{0}, code{0}, jump{0}, save{-1}, place{-1}, act{0};
    mutable std::mutex m;
    std::shared_ptr<const RoomSnapshot> room;
    std::shared_ptr<const ScreenFrame> screen, card;      // card: the last picture with the player in control
    std::deque<Common::Event> events; std::deque<std::pair<uint32, Common::Event>> later;
    int mx = 160, my = 100;
    std::uint64_t frame = 0, serial = 0;
} g;

struct MutexImpl final : Common::MutexInternal {
    std::recursive_mutex m;
    bool lock() override { m.lock(); return true; }
    bool unlock() override { m.unlock(); return true; }
};

// Speech goes through a VoiceStream, everything else as usual.
class PlacedMixer final : public Audio::MixerImpl {
public:
    using MixerImpl::MixerImpl;
    void playStream(SoundType type, Audio::SoundHandle *handle, Audio::AudioStream *in, int id, byte volume, int8 balance, DisposeAfterUse::Flag own, bool permanent, bool reverse) override {
        if (in && type == kSpeechSoundType) { in = new VoiceStream(in, own == DisposeAfterUse::YES); own = DisposeAfterUse::YES; }
        MixerImpl::playStream(type, handle, in, id, volume, balance, own, permanent, reverse);
    }
};

class Mixer final : public MixerManager {
    SDL_AudioDeviceID dev = 0;
    double owed = 0; long blocks = 0, loud = 0;
    static void cb(void *self, Uint8 *out, int len) { static_cast<Mixer *>(self)->_mixer->mixCallback(out, len); }
public:
    ~Mixer() override { close(); }
    void init() override {
        int rate = 44100;
        if (!g.opt.fast && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            SDL_AudioSpec want{}, got{};
            want.freq = rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
            want.callback = cb; want.userdata = this;
            dev = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
            if (!dev) SDL_Log("no sound: %s", SDL_GetError());
        }
        _mixer = new PlacedMixer(rate, true, 1024);
        _mixer->setReady(true);
        if (dev) SDL_PauseAudioDevice(dev, 0);
    }
    void close() { if (dev) { SDL_CloseAudioDevice(dev); dev = 0; } }
    // Without a sound device the music still has to advance: the game waits for it.
    void pump(double ms) {
        if (dev || !_mixer) return;
        owed += ms * 44.1;
        std::int16_t buf[2 * 512];
        while (owed >= 512) { _mixer->mixCallback((byte *)buf, sizeof buf); owed -= 512; double e = 0; for (auto v : buf) e += (double)v * v; ++blocks; loud += e / 1024 > 100 * 100; if (blocks % 860 == 0 && getenv("RDS_SOUND")) std::fprintf(stderr, "SOUND %.0f s mixed, %.1f s with something to hear\n", blocks * 512 / 44100., loud * 512 / 44100.); }
    }
    void suspendAudio() override { if (dev) SDL_PauseAudioDevice(dev, 1); _audioSuspended = true; }
    int resumeAudio() override { if (dev) SDL_PauseAudioDevice(dev, 0); _audioSuspended = false; return 0; }
};

class Gfx final : public GraphicsManager {
public: inline static Gfx *one = nullptr; private:
    Graphics::Surface scr, ovl;
    byte pal[768]{}, cpal[768]{};
    bool useCpal = false, overlay = false, cursorOn = false;
    std::vector<byte> cur; int cw = 0, ch = 0, hx = 0, hy = 0; uint32 key = 0; int cbpp = 1;
    Graphics::PixelFormat cfmt;
    int change = 0;
    const Graphics::PixelFormat ofmt{2, 5, 6, 5, 0, 11, 5, 0, 0};
public:
    Gfx() { ovl.create(1280, 960, ofmt); one = this; }
    ~Gfx() override { scr.free(); ovl.free(); one = nullptr; }
    bool pointer(UiPiece &p) const {
        p = {}; if (!cursorOn || cur.empty() || cbpp != 1 || !cw || !ch) return false;
        p.x = hx; p.y = hy; p.w = cw; p.h = ch; p.pixels = cur; p.alpha.resize(cur.size()); bool any = false; for (std::size_t i = 0; i < cur.size(); ++i) any |= (p.alpha[i] = cur[i] == key ? 0 : 255) != 0; if (!any) p = {}; return any;
    }
    bool hasFeature(OSystem::Feature f) const override { return f == OSystem::kFeatureCursorPalette; }
    void setFeatureState(OSystem::Feature f, bool on) override { if (f == OSystem::kFeatureCursorPalette) useCpal = on; }
    bool getFeatureState(OSystem::Feature f) const override { return f == OSystem::kFeatureCursorPalette && useCpal; }
#ifdef USE_RGB_COLOR
    Graphics::PixelFormat getScreenFormat() const override { return scr.format; }
    Common::List<Graphics::PixelFormat> getSupportedFormats() const override {
        Common::List<Graphics::PixelFormat> l; if (rich()) l.push_back(deep()); else { if (films()) l.push_back(deep()); l.push_back(Graphics::PixelFormat::createFormatCLUT8()); } return l;
    }
#endif
    void initSize(uint w, uint h, const Graphics::PixelFormat *f) override {
        scr.free(); scr.create(w, h, rich() || (films() && f && !f->isCLUT8()) ? deep() : Graphics::PixelFormat::createFormatCLUT8()); ++change;
    }
    static bool rich() { const auto e = ConfMan.get("engineid"); return e == "bladerunner" || e == "grim" || e == "ags" || e == "wintermute"; }      // the games with true colours
    static bool films() { return ConfMan.get("engineid") == "sword1"; }      // 256 colours, but some of its films have more
    static Graphics::PixelFormat deep() { return ConfMan.get("engineid") == "wintermute" ? Graphics::PixelFormat(4, 8, 8, 8, 8, 24, 16, 8, 0) : Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0); }      // Wintermute insists on its own
    int getScreenChangeID() const override { return change; }
    void beginGFXTransaction() override {}
    OSystem::TransactionError endGFXTransaction() override { return OSystem::kTransactionSuccess; }
    int16 getHeight() const override { return scr.h; }
    int16 getWidth() const override { return scr.w; }
    void setPalette(const byte *c, uint s, uint n) override { memcpy(pal + s * 3, c, n * 3); }
    void grabPalette(byte *c, uint s, uint n) const override { memcpy(c, pal + s * 3, n * 3); }
    void copyRectToScreen(const void *b, int p, int x, int y, int w, int h) override { scr.copyRectToSurface(b, p, x, y, w, h); }
    Graphics::Surface *lockScreen() override { return &scr; }
    void unlockScreen() override {}
    void fillScreen(uint32 c) override { scr.fillRect(Common::Rect(scr.w, scr.h), c); }
    void fillScreen(const Common::Rect &r, uint32 c) override { scr.fillRect(r, c); }
    void setShakePos(int, int) override {}
    void setFocusRectangle(const Common::Rect &) override {}
    void clearFocusRectangle() override {}
    void showOverlay(bool) override { overlay = true; }
    void hideOverlay() override { overlay = false; }
    bool isOverlayVisible() const override { return overlay; }
    Graphics::PixelFormat getOverlayFormat() const override { return ofmt; }
    void clearOverlay() override { ovl.fillRect(Common::Rect(ovl.w, ovl.h), 0); }
    void grabOverlay(Graphics::Surface &s) const override { s.copyRectToSurface(ovl, 0, 0, Common::Rect(ovl.w, ovl.h)); }
    void copyRectToOverlay(const void *b, int p, int x, int y, int w, int h) override { ovl.copyRectToSurface(b, p, x, y, w, h); }
    int16 getOverlayHeight() const override { return ovl.h; }
    int16 getOverlayWidth() const override { return ovl.w; }
    float getHiDPIScreenFactor() const override { return 2; }      // ScummVM's own menus: laid out for 640 x 480, drawn with four times the dots
    bool showMouse(bool v) override { const bool o = cursorOn; cursorOn = v; return o; }
    void warpMouse(int x, int y) override { std::lock_guard<std::mutex> l(g.m); g.mx = x; g.my = y; }
    void setMouseCursor(const void *b, uint w, uint h, int x, int y, uint32 k, bool, const Graphics::PixelFormat *f, const byte *) override {
        cfmt = f ? *f : Graphics::PixelFormat::createFormatCLUT8(); cbpp = cfmt.bytesPerPixel;
        cw = w; ch = h; hx = x; hy = y; key = k;
        cur.assign((const byte *)b, (const byte *)b + (b ? w * h * cbpp : 0));
    }
    void setCursorPalette(const byte *c, uint s, uint n) override { memcpy(cpal + s * 3, c, n * 3); useCpal = true; }

    void updateScreen() override {
        if (g.ran && !g_engine) return;                    // the game is over: nothing of ScummVM's own launcher
        const Graphics::Surface &src = overlay ? ovl : scr;
        if (!src.getPixels()) return;
        auto f = std::make_shared<ScreenFrame>();
        f->w = src.w; f->h = src.h; f->overlay = overlay; f->rgba.resize((std::size_t)src.w * src.h);
        auto rgb = [](const byte *p, int i) { return 0xFF000000u | p[i * 3] | p[i * 3 + 1] << 8 | p[i * 3 + 2] << 16; };
        for (int y = 0; y < src.h; ++y)
            for (int x = 0; x < src.w; ++x) {
                uint32 &d = f->rgba[(std::size_t)y * src.w + x];
                if (overlay) { byte r, gr, b; ofmt.colorToRGB(*(const uint16 *)src.getBasePtr(x, y), r, gr, b); d = 0xFF000000u | r | gr << 8 | b << 16; }
                else if (scr.format.bytesPerPixel == 2) { const uint16 c = *(const uint16 *)src.getBasePtr(x, y); d = 0xFF000000u | (c >> 11) * 255 / 31 | ((c >> 5 & 63) * 255 / 63) << 8 | ((c & 31) * 255 / 31) << 16; }
                else if (scr.format.bytesPerPixel == 4) { const uint32 c = *(const uint32 *)src.getBasePtr(x, y); d = 0xFF000000u | c >> 24 | (c >> 16 & 255) << 8 | (c >> 8 & 255) << 16; }
                else d = rgb(pal, *(const byte *)src.getBasePtr(x, y));
            }
        std::lock_guard<std::mutex> l(g.m);
        f->mouseX = g.mx; f->mouseY = g.my; f->serial = ++g.serial;
        if (cursorOn && !cur.empty())
            for (int y = 0; y < ch; ++y)
                for (int x = 0; x < cw; ++x) {
                    const int px = g.mx - hx + x, py = g.my - hy + y;
                    if (px < 0 || py < 0 || px >= src.w || py >= src.h) continue;
                    uint32 c;
                    if (cbpp == 1) { const byte i = cur[y * cw + x]; if (i == key) continue; c = rgb(useCpal ? cpal : pal, i); }
                    else {
                        uint32 v = cbpp == 2 ? ((const uint16 *)cur.data())[y * cw + x] : ((const uint32 *)cur.data())[y * cw + x];
                        if (v == key) continue;
                        byte a, r, gr, b; cfmt.colorToARGB(v, a, r, gr, b); if (!a) continue; c = 0xFF000000u | r | gr << 8 | b << 16;
                    }
                    f->rgba[(std::size_t)py * src.w + px] = c;
                }
        g.screen = std::move(f);
    }
};

class System final : public ModularMixerBackend, public ModularGraphicsBackend, Common::EventSource {
    using Clock = std::chrono::steady_clock;
    Clock::time_point t0 = Clock::now();
    double fake = 0;               // the game's own clock in fast mode, ms
    uint32 lastPump = 0;
    std::thread ticker; std::atomic<bool> stopTicker{false};
    // The engine gave up; it cannot be started twice in such a state. From the menu: start the program anew, which then says what happened.
    void fatalError() override {
        if (g.fromMenu) Shelf::restart("That game stopped with an error. Is it complete, and a version ScummVM knows?");
        std::_Exit(3);
    }
    void tick() {
        while (!stopTicker) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); ((DefaultTimerManager *)_timerManager)->handler(); }
    }
    void advance(double ms) {      // fast mode: everything happens on the engine thread
        while (ms > 0) {
            const double s = ms < 10 ? ms : 10; ms -= s; fake += s;
            ((DefaultTimerManager *)_timerManager)->handler();
            static_cast<Mixer *>(_mixerManager)->pump(s);
        }
    }
public:
    System() { _fsFactory = new WindowsFilesystemFactory(); }
    ~System() override { stop(); }
    void stop() {
        stopTicker = true; if (ticker.joinable()) ticker.join();
        if (_mixerManager) static_cast<Mixer *>(_mixerManager)->close();
    }
    void initBackend() override {
        _timerManager = new DefaultTimerManager();
        _eventManager = new DefaultEventManager(this);
        _savefileManager = new DefaultSaveFileManager(Common::Path(g.opt.dataDir.c_str(), '/'));
        _graphicsManager = new Gfx();
        _mixerManager = new Mixer();
        _mixerManager->init();
        // Here, not earlier: loading the config clears it, and the engine sets its own default later.
        // The original menu needs a keyboard; ScummVM's works with a pointer.
        ConfMan.set("original_gui", "false", Common::ConfigManager::kSessionDomain);
        ConfMan.set("enable_high_resolution_graphics", "false", Common::ConfigManager::kSessionDomain);      // Sierra: only doubles every dot
        ConfMan.set("autosave_period", "60", Common::ConfigManager::kSessionDomain);      // "Continue" in the menu
        ConfMan.set("check_gamedata", "false", Common::ConfigManager::kSessionDomain); ConfMan.set("renderer", "software", Common::ConfigManager::kSessionDomain); ConfMan.set("dirtyrects", "false", Common::ConfigManager::kSessionDomain);      // Grim Fandango: we take the pictures of its software renderer
        BaseBackend::initBackend();
        if (!g.opt.fast) ticker = std::thread([this] { tick(); });
    }
    bool toldQuit = false;
    bool pollEvent(Common::Event &e) override {
        if (!g.opt.fast) { const uint32 now = getMillis(); static_cast<Mixer *>(_mixerManager)->pump(now - lastPump); lastPump = now; }
        if (g.quit.exchange(false)) { e.type = Common::EVENT_QUIT; return true; }
        // "Return to launcher", or a game that failed to start: ScummVM opens its launcher, which we do not use.
        // Said once, then silence while it is quitting: ScummVM asks until there is nothing more, so "quit" every time would never end.
        if (!g_engine && (g.ran || !ConfMan.getActiveDomain())) { toldQuit = !toldQuit && !getEventManager()->shouldQuit(); e.type = Common::EVENT_QUIT; return toldQuit; }
        std::lock_guard<std::mutex> l(g.m);
        if (!g.later.empty() && getMillis(true) >= g.later.front().first) { e = g.later.front().second; g.later.pop_front(); return true; }
        if (g.events.empty()) return false;
        e = g.events.front(); g.events.pop_front();
        return true;
    }
    Common::MutexInternal *createMutex() override { return new MutexImpl; }
    uint32 getMillis(bool) override { return g.opt.fast ? (uint32)(fake += .002) : (uint32)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count(); }
    uint32 getMillis() { return getMillis(true); }
    void delayMillis(uint ms) override { if (g.opt.fast) advance(ms ? ms : 1); else std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
    void getTimeAndDate(TimeDate &td, bool) const override {
        static const time_t began = time(nullptr); const time_t c = g.opt.fast ? began + (time_t)(fake / 1000) : time(nullptr); const tm t = *localtime(&c);
        td.tm_sec = t.tm_sec; td.tm_min = t.tm_min; td.tm_hour = t.tm_hour; td.tm_mday = t.tm_mday; td.tm_mon = t.tm_mon; td.tm_year = t.tm_year; td.tm_wday = t.tm_wday;
    }
    void quit() override { g.quit = true; }
    void logMessage(LogMessageType::Type, const char *m) override { fputs(m, stderr); fflush(stderr); }
    Common::Path getDefaultConfigFileName() override { return Common::Path((g.opt.dataDir + "/scummvm.ini").c_str(), '/'); }
};

void onFrame(Scumm::ScummEngine *e) {
    g.ran = true; g.video = 0;
    if (g.vars.exchange(false)) printVars(*e);
    if (int a = g.act; a && chooseAct(*e, a)) g.act.compare_exchange_strong(a, 0);      // else as soon as the player is in control
    if (const int k = g.save.exchange(-1); k >= 0) saveGame(*e, k);
    if (const int p = g.place.exchange(-1); p >= 0) placeHero(*e, p >> 12, p & 4095);
    if (const int r = g.jump.exchange(0)) { jumpToRoom(*e, r); return; }
    std::shared_ptr<const RoomSnapshot> prev;
    { std::lock_guard<std::mutex> l(g.m); prev = g.room; }
    auto s = captureRoom(*e, prev.get());
    if (s && s->h > (s->viewW > 320 ? 960 : 400)) s = nullptr;          // a flight of the camera down a very high picture (Full Throttle): it is film
    if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && (s->h < 200 || (s->pointer && !s->page)) && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// The same for Sierra's engine.
void onSci(SciEvent what) {
    g.ran = g.sierra = true;
    if (what != SciEvent::Frame) { g.video = what == SciEvent::Movie ? 1 : 0; std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }
    if (g.vars.exchange(false)) sciVars();
    if (int a = g.act; a && sciChooseAct(a)) g.act.compare_exchange_strong(a, 0);
    if (const int k = g.save.exchange(-1); k >= 0) sciSave(k);
    if (const int p = g.place.exchange(-1); p >= 0) sciPlace(p >> 12, p & 4095);
    if (const int r = g.jump.exchange(0)) { sciJump(r); std::lock_guard<std::mutex> l(g.m); Common::Event e; e.type = Common::EVENT_MOUSEMOVE; e.mouse = Common::Point(g.mx = 100, g.my = 101); g.events.push_back(e); return; }      // King's Quest VI changes the room only after the mouse has moved once
    std::shared_ptr<const RoomSnapshot> prev;
    { std::lock_guard<std::mutex> l(g.m); prev = g.room; }
    auto s = sciCapture(prev.get()); if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && !s->page && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// The same for Coktel Vision's.
void onGob() {
    g.ran = true;
    if (g.vars.exchange(false)) gobVars();
    g.act = 0;
    {   // The name of a saved game: a hand controller has no letters, so the date and the time are written there, and a click accepts them. Whoever has a keyboard may change them.
        static int since = 0; const bool now = gobNaming(); since = now ? since + 1 : 0; g.naming = since > 14;
        if (since == 12) { char t[24]; const std::time_t c = std::time(nullptr); std::strftime(t, sizeof t, "%d%b %H%M", std::localtime(&c)); std::lock_guard<std::mutex> l(g.m); for (char *p = t; *p; ++p) { Common::Event e; const char a = *p >= 'A' && *p <= 'Z' ? *p + 32 : *p; e.kbd = Common::KeyState((Common::KeyCode)a, (uint16)*p); e.type = Common::EVENT_KEYDOWN; g.events.push_back(e); e.type = Common::EVENT_KEYUP; g.events.push_back(e); } }
    }
    if (const int k = g.save.exchange(-1); k >= 0) gobSave(k);
    if (const int p = g.place.exchange(-1); p >= 0) gobPlace(p >> 12, p & 4095);
    if (const int r = g.jump.exchange(0)) { gobJump(r); return; }
    std::shared_ptr<const RoomSnapshot> prev;
    { std::lock_guard<std::mutex> l(g.m); prev = g.room; }
    auto s = gobCapture(prev.get()); if (s) s->frame = ++g.frame;
    // The first game cannot save, it gives out words for its levels instead. We remember the level by a file, and go on from there.
    if (s && s->game == "gob1") {
        static int kept = 0; if (g.frame < 40) kept = 0;
        if (g.opt.saveSlot > 0 && g.opt.saveSlot < 100 && s->room == 900) { kept = g.opt.saveSlot; g.opt.saveSlot = -1; gobJump(kept); return; }
        if (s->inputOn && s->room > 0 && s->room < 100 && s->room != kept) { kept = s->room; char n[16]; std::snprintf(n, sizeof n, "/level.%03d", kept); std::ofstream(std::filesystem::u8path(g.opt.dataDir + n)) << kept; }
    }
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// The same for Westwood's.
void onKyra() {
    g.ran = true; g.act = 0;
    if (g.vars.exchange(false)) kyraVars();
    if (const int k = g.save.exchange(-1); k >= 0) kyraSave(k);
    if (const int p = g.place.exchange(-1); p >= 0) kyraPlace(p >> 12, p & 4095);
    g.video = kyraIntro() ? 1 : 0;
    { static int n = 0; if ((g.jump || kyraWaits()) && ++n % 20 == 0) { Common::Event e; e.kbd = Common::KeyState(Common::KEYCODE_ESCAPE, Common::ASCII_ESCAPE); std::lock_guard<std::mutex> l(g.m); e.type = Common::EVENT_KEYDOWN; g.events.push_back(e); e.type = Common::EVENT_KEYUP; g.events.push_back(e); } }
    if (g.video || kyraMenu()) { std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }      // the menu lies over room and inventory: a flat picture
    if (const int r = g.jump.exchange(0)) { kyraJump(r); return; }
    std::shared_ptr<const RoomSnapshot> prev;
    { std::lock_guard<std::mutex> l(g.m); prev = g.room; }
    auto s = kyraCapture(prev.get()); if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// The same for Revolution's.
void onSky() {
    g.ran = true;
    if (g.vars.exchange(false)) skyVars();
    if (int a = g.act; a && !skyIntro() && skyChooseAct(a)) g.act.compare_exchange_strong(a, 0);
    if (const int k = g.save.exchange(-1); k >= 0) skySave(k);
    if (const int p = g.place.exchange(-1); p >= 0) skyPlace(p >> 12, p & 4095);
    g.video = skyIntro() ? 1 : 0;
    if (g.video) { if (g.jump || g.opt.fast) { Common::Event e; e.kbd = Common::KeyState(Common::KEYCODE_ESCAPE, Common::ASCII_ESCAPE); std::lock_guard<std::mutex> l(g.m); e.type = Common::EVENT_KEYDOWN; g.events.push_back(e); e.type = Common::EVENT_KEYUP; g.events.push_back(e); } std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }
    if (const int r = g.jump.exchange(0)) { skyJump(r); return; }
    if (skyWaits()) return;
    std::shared_ptr<const RoomSnapshot> prev;
    { std::lock_guard<std::mutex> l(g.m); prev = g.room; }
    auto s = skyCapture(prev.get()); if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && !s->page && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// Broken Sword.
void onSword(SwordEvent what) {
    g.ran = true; if (what == SwordEvent::Back) { g.video = 0; return; }
    if (what == SwordEvent::Film || what == SwordEvent::Page) { g.video = what == SwordEvent::Film ? ScummHost::Movie : ScummHost::Page; if (what == SwordEvent::Film && (g.jump || g.opt.fast)) swordKey(); std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }
    std::shared_ptr<RoomSnapshot> s;
    if (what == SwordEvent::Fade) {      // nothing is drawn any more, the room gets dark
        g_system->delayMillis(g.opt.fast ? 10 : 3);      // the engine waits without a pause
        static uint32 last = 0; const uint32 now = g_system->getMillis(); if (now - last < 30) return; last = now; std::array<std::uint8_t, 768> p; g_system->getPaletteManager()->grabPalette(p.data(), 0, 256);
        std::shared_ptr<const RoomSnapshot> was; { std::lock_guard<std::mutex> l(g.m); was = g.room; } if (!was || was->palette == p) return; s = std::make_shared<RoomSnapshot>(*was); s->palette = p; s->inputOn = false; s->frame = ++g.frame;
        std::lock_guard<std::mutex> l(g.m); g.room = std::move(s); return;
    }
    g.video = 0; if (g.vars.exchange(false)) swordVars();
    if (int a = g.act; a && swordChooseAct(a)) g.act.compare_exchange_strong(a, 0);
    if (const int k = g.save.exchange(-1); k >= 0) swordSave(k);
    if (const int p = g.place.exchange(-1); p >= 0) swordPlace(p >> 12, p & 4095);
    if (const int r = g.jump.exchange(0)) swordJump(r);
    if (swordWaits()) return;
    const auto t0 = std::chrono::steady_clock::now(); s = swordCapture(g.opt.fast); if (s) s->frame = ++g.frame;
    if (static const bool say = getenv("RDS_MS"); say) { static double sum = 0; static int n = 0; sum += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); if (++n == 50) { printf("SWORD capture %.2f ms\n", sum / n); fflush(stdout); sum = n = 0; } }
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && !s->page && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// The Dreamers Guild.
void onSaga(SagaEvent what) {
    g.ran = true; g.titles = what == SagaEvent::Film; if (const int k = g.saga.exchange(0)) sagaKey(k, 0); if (g.vars.exchange(false)) sagaVars();
    if (what == SagaEvent::Film) { g.video = ScummHost::Movie; if (g.jump || g.opt.fast) { Common::Event e; e.kbd = Common::KeyState(Common::KEYCODE_ESCAPE, Common::ASCII_ESCAPE); e.type = Common::EVENT_KEYDOWN; std::lock_guard<std::mutex> l(g.m); g.events.push_back(e); } std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }
    if (const int k = g.save.exchange(-1); k >= 0) sagaSave(k);
    if (const int p = g.place.exchange(-1); p >= 0) sagaPlace(p >> 12, p & 4095);
    if (static const char *first = getenv("RDS_ROOM"); first && !g.titles) { sagaJump(atoi(first)); first = nullptr; }      // tools: the game begins with films and a page, so nothing 3D would ever come up by itself
    if (const int r = g.jump.exchange(0)) sagaJump(r);
    if (sagaWaits()) return; g.video = sagaScene() ? ScummHost::Movie : 0;
    static uint32 last = 0; const uint32 now = g_system->getMillis(); if (now - last < 15) return; last = now;      // the engine draws a hundred times a second, and nothing moves that fast
    auto s = sagaCapture(g.opt.fast); if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// Adventure Game Studio.
void onAgs() {
    g.ran = true; if (g.vars.exchange(false)) agsVars();
    if (const int k = g.save.exchange(-1); k >= 0) agsSave(k);
    if (const int r = g.jump.exchange(0)) agsJump(r);
    if (agsWaits()) return;
    auto s = agsCapture(g.opt.fast); if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// Wintermute Engine.
void onWme() {
    g.ran = true; if (g.vars.exchange(false)) wmeVars();
    if (const int k = g.save.exchange(-1); k >= 0) wmeSave(k);
    if (const int r = g.jump.exchange(0)) wmeJump(r);
    if (wmeWaits()) return;
    auto s = wmeCapture(g.opt.fast); if (s) s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s && s->inputOn && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// Westwood's Blade Runner.
void onBlade(BladeEvent what) {
    g.ran = true; if (const int k = g.blade.exchange(-1); k >= 0) bladeKey(k); if (what == BladeEvent::Same) return;
    if (g.vars.exchange(false)) bladeVars();
    g.video = what == BladeEvent::Film ? ScummHost::Movie : what == BladeEvent::Page ? ScummHost::Page : 0;
    if (what == BladeEvent::Film && (g.jump || g.opt.fast)) bladeKey(1);      // tools: no films
    if (what != BladeEvent::Frame) { std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }
    if (int a = g.act; a && bladeChooseAct(a)) g.act.compare_exchange_strong(a, 0);
    if (const int k = g.save; k >= 0 && bladeCanSave()) { g.save = -1; bladeSave(k, "rds"); }
    if (const int p = g.place.exchange(-1); p >= 0) bladePlace(p >> 12, p & 4095);
    if (g.jump && bladeCanSave()) { bladeJump(g.jump.exchange(0)); return; }
    {   // the game itself saves only between its acts; "Continue" in the menu needs more
        static auto when = std::chrono::steady_clock::now(); static bool fresh = true; const auto now = std::chrono::steady_clock::now(); if (g.frame < 5) { when = now; fresh = true; }
        if (!g.opt.fast && now - when > std::chrono::seconds(fresh ? 20 : 90) && bladeCanSave()) { fresh = false; when = now; bladeSave(0, "RetroDepth"); }
    }
    auto s = bladeTake(); if (!s) return; s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s->inputOn && !s->page && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

// LucasArts' Grim Fandango.
void onGrim(GrimEvent what) {
    g.ran = true; if (g.vars.exchange(false)) grimVars(); if (int a = g.act; a && grimChooseAct(a)) g.act.compare_exchange_strong(a, 0);
    if (what == GrimEvent::Same) return;
    g.video = what == GrimEvent::Film ? ScummHost::Movie : what == GrimEvent::Page ? ScummHost::Page : 0;
    if (what != GrimEvent::Frame) { std::lock_guard<std::mutex> l(g.m); g.room = nullptr; return; }
    if (const int k = g.save; k >= 0 && grimCanSave()) { g.save = -1; if (g_engine) g_engine->saveGameState(k, "rds"); }
    if (g.jump && grimCanSave()) { grimJump(g.jump.exchange(0)); return; }
    {   // no saving by itself: "Continue" in the menu needs it
        static auto when = std::chrono::steady_clock::now(); static bool fresh = true; const auto now = std::chrono::steady_clock::now(); if (g.frame < 5) { when = now; fresh = true; }
        if (!g.opt.fast && now - when > std::chrono::seconds(fresh ? 20 : 90) && grimCanSave()) { fresh = false; when = now; g_engine->saveGameState(0, "RetroDepth"); }
    }
    auto s = grimTake(); if (!s) return; s->frame = ++g.frame;
    std::lock_guard<std::mutex> l(g.m);
    if (s->inputOn && !s->page && g.screen && !g.screen->overlay) g.card = g.screen;
    g.room = std::move(s);
}

void push(const Common::Event &e) { std::lock_guard<std::mutex> l(g.m); g.events.push_back(e); }

} // namespace
void hostEvent(const Common::Event &e) { push(e); }
void hostMouse(int x, int y, int click) {
    std::lock_guard<std::mutex> l(g.m); Common::Event e; if (x >= 0) { g.mx = x; g.my = y; e.type = Common::EVENT_MOUSEMOVE; e.mouse = Common::Point(x, y); g.events.push_back(e); } if (!click) return;
    if (click == 3) {      // held for a moment, then let go and moved away; by the clock, for the game may not draw meanwhile (Gabriel Knight's bar)
        const uint32 t = g_system->getMillis(); e.mouse = Common::Point(g.mx, g.my); e.type = Common::EVENT_LBUTTONDOWN; g.events.push_back(e); e.type = Common::EVENT_LBUTTONUP; g.later.push_back({t + 250, e});
        g.my = 100; e.mouse = Common::Point(g.mx, g.my); e.type = Common::EVENT_MOUSEMOVE; g.later.push_back({t + 450, e}); return;
    }
    e.mouse = Common::Point(g.mx, g.my); e.type = click == 2 ? Common::EVENT_RBUTTONDOWN : Common::EVENT_LBUTTONDOWN; g.events.push_back(e); e.type = click == 2 ? Common::EVENT_RBUTTONUP : Common::EVENT_LBUTTONUP; g.events.push_back(e);
}
bool gamePointer(UiPiece &p) { return Gfx::one && Gfx::one->pointer(p); }

ScummHost::ScummHost(HostOptions o) { g.opt = std::move(o); }
ScummHost::~ScummHost() { quit(); if (g.thread.joinable()) g.thread.join(); }
bool ScummHost::running() const { return g.running; }
int ScummHost::exitCode() const { return g.code; }
void ScummHost::quit() { g.close = true; g.quit = true; }
void ScummHost::leaveGame() { if (!g.menu) g.quit = true; }
static int g_letters = 0;
int ScummHost::nameLetters() const { return g_letters; }
bool ScummHost::menuThing() const { return g.menuThing; }
bool ScummHost::inMenu() const { return g.menu; }
void ScummHost::jumpToRoom(int r) { g.jump = r; }
void ScummHost::placeHero(int x, int y) { g.place = x << 12 | y; }
void ScummHost::save(int slot) { g.save = slot; }
void ScummHost::act(int a) { g.act = a; }
int ScummHost::video() const { return g.menu ? 0 : (int)g.video; }
void ScummHost::debugVars() { g.vars = true; }
std::shared_ptr<const RoomSnapshot> ScummHost::room() const { std::lock_guard<std::mutex> l(g.m); return g.room; }
std::shared_ptr<const ScreenFrame> ScummHost::screen() const { std::lock_guard<std::mutex> l(g.m); return g.screen; }

static int runGame() {
    std::vector<std::string> a = {"rdscumm", "--path=" + g.opt.gameDir, "--savepath=" + g.opt.dataDir, "--subtitles"};
    if (g.opt.saveSlot >= 0) a.push_back("--save-slot=" + std::to_string(g.opt.saveSlot));
    { std::error_code e; for (const char *d : {"engine-data", "third_party/scummvm/dists/engine-data"}) if (std::filesystem::exists(std::filesystem::path(d) / "kyra.dat", e)) { a.push_back("--extrapath=" + std::filesystem::absolute(d, e).string()); break; } }      // tables ScummVM needs for some engines
    { std::error_code e; for (const char *d : {"engine-data", "third_party/scummvm/gui/themes"}) if (std::filesystem::exists(std::filesystem::path(d) / "scummremastered.zip", e)) { a.push_back("--themepath=" + std::filesystem::absolute(d, e).string()); break; } }      // the look of its menus. By name: not every engine lets it be found by searching
    if (manyLanguages(g.opt.gameDir)) a.push_back("--language=" + speaks(g.opt.gameDir));
    for (auto &x : g.opt.extraArgs) a.push_back(x);
    if (const char *k = getenv("RDS_BOOT")) a.push_back(std::string("--boot-param=") + k);        // tools: the makers' own way to start somewhere else
    // Not Windows' own synthesizer, ScummVM's first choice: the sound cards of the time. The MT-32 needs its ROMs in the game's folder.
    int roms = 0; std::error_code err;
    for (auto &f : std::filesystem::directory_iterator(std::filesystem::u8path(g.opt.gameDir), err)) { std::string n = f.path().filename().string(); for (auto &c : n) c = (char)toupper((unsigned char)c); roms += n == "MT32_CONTROL.ROM" || n == "MT32_PCM.ROM"; }
    const char *music = getenv("RDS_MUSIC"); a.push_back(std::string("--music-driver=") + (music && *music ? music : roms == 2 ? "mt32" : "adlib"));
    a.push_back("--auto-detect");
    std::vector<char *> v; for (auto &x : a) v.push_back(x.data());
    v.push_back(nullptr);
    g.ran = g.sierra = false; g.video = 0;
    auto *sys = new System;
    g_system = sys;
    Scumm::g_rdsWideMouse = g.opt.wideMouse;
    Scumm::g_rdsFrameHook = onFrame;
    Scumm::g_rdsActorHook = [](Scumm::ScummEngine *e, Scumm::Actor *a) { captureActor(*e, *a); };
    Scumm::g_rdsBlastHook = [](Scumm::ScummEngine *e, const Scumm::BompDrawData &d, int id) { captureBlast(*e, d, id); };
    Scumm::g_rdsStageHook = [](Scumm::ScummEngine *e, int part) { captureStage(*e, part); };
    Scumm::g_rdsVideoHook = [](bool fight) { g.ran = true; g.video = fight ? 2 : 1; std::lock_guard<std::mutex> l(g.m); g.room = nullptr; };      // a video is a flat picture
    sciStart(onSci); gobStart(onGob); kyraStart(onKyra); skyStart(onSky); swordStart(onSword); sagaStart(onSaga); bladeStart(onBlade); grimStart(onGrim); agsStart(onAgs); wmeStart(onWme);
    const int code = scummvm_main((int)a.size(), v.data());
    Scumm::g_rdsFrameHook = nullptr; Scumm::g_rdsActorHook = nullptr; Scumm::g_rdsBlastHook = nullptr; Scumm::g_rdsStageHook = nullptr; Scumm::g_rdsVideoHook = nullptr;
    sciStart(nullptr); gobStart(nullptr); kyraStart(nullptr); skyStart(nullptr); swordStart(nullptr); sagaStart(nullptr); bladeStart(nullptr); grimStart(nullptr); agsStart(nullptr); wmeStart(nullptr);
    sys->stop();
    g_system->destroy(); g_system = nullptr;
    return code;
}

// The menu of games, until one is chosen (true) or the program is closed (false).
static bool choose(Shelf &shelf) {
    { std::lock_guard<std::mutex> l(g.m); g.room = nullptr; g.events.clear(); }
    shelf.scan(); bool fresh = true;
    if (const char *t = getenv("RDS_SAY")) { shelf.message(t);
#ifdef _WIN32
        _putenv("RDS_SAY=");
#else
        unsetenv("RDS_SAY");
#endif
    }
    static const auto t0 = std::chrono::steady_clock::now(); static int &letters = g_letters;      // the name appears letter by letter, once per start
    for (g.menu = true; !g.close; std::this_thread::sleep_for(std::chrono::milliseconds(8))) {
        std::deque<Common::Event> ev; { std::lock_guard<std::mutex> l(g.m); ev.swap(g.events); }
        for (auto &e : ev) {
            if (e.type == Common::EVENT_MOUSEMOVE) fresh |= shelf.move(e.mouse.x, e.mouse.y);
            if (e.type != Common::EVENT_LBUTTONDOWN) continue;
            shelf.move(e.mouse.x, e.mouse.y); int n = -1; const auto act = shelf.click(n); fresh = true;
            if (act == Shelf::Act::Close) { g.close = true; break; }
            if (act != Shelf::Act::Play && act != Shelf::Act::Continue) continue;
            const ShelfGame &k = shelf.games[n]; g.opt.gameDir = k.dir; g.opt.dataDir = k.saves; g.opt.saveSlot = act == Shelf::Act::Continue ? k.slot : -1;
            std::error_code err; std::filesystem::create_directories(std::filesystem::u8path(k.saves), err);
            auto f = std::make_shared<ScreenFrame>(); Shelf::loading(*f, k.title); shelf.message("");
            std::lock_guard<std::mutex> l(g.m); f->serial = ++g.serial; g.screen = std::move(f); g.events.clear(); g.menu = false; return true;
        }
        fresh |= shelf.news(); g.menuThing = shelf.onThing();
        if (letters < Name::kLetters) if (const int n = std::min(Name::kLetters, (int)(std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count() / .13f)); n != letters) { letters = n; fresh = true; }
        if (fresh && !g.close) { fresh = false; auto f = std::make_shared<ScreenFrame>(); shelf.draw(*f, g.opt.solidName ? 0 : letters); std::lock_guard<std::mutex> l(g.m); f->serial = ++g.serial; g.screen = std::move(f); }
    }
    return g.menu = false;
}

static void play() {
    if (!g.opt.gameDir.empty()) g.code = runGame();
    else for (Shelf shelf(g.opt.romDir, g.opt.saveRoot); choose(shelf);) {
        g.quit = false; g.code = runGame(); g.quit = false;
        std::shared_ptr<const ScreenFrame> last; { std::lock_guard<std::mutex> l(g.m); last = g.card; g.card = nullptr; }
        if (last) Shelf::savePicture(*last, g.opt.dataDir);
        if (!g.ran) shelf.message("That game could not be started. Is the folder complete?");
    }
    g.running = false;
}
void ScummHost::start() {
    g.running = true; g.fromMenu = g.opt.gameDir.empty();
#ifdef _WIN32
    g.thread = std::thread(play);
#else       // Android gives a thread one megabyte for its calls: not enough for these engines
    g.thread = std::thread([] { pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16 << 20); pthread_t t; if (pthread_create(&t, &a, [](void *) -> void * { play(); return nullptr; }, nullptr)) play(); else pthread_join(t, nullptr); });
#endif
}

void ScummHost::voiceFrom(float r, float u, float b, float gain) {
    const float n = std::sqrt(r * r + u * u + b * b); if (n < 1e-6f) return voicePlain();
    g_voice.side = r / n; g_voice.behind = std::max(0.f, b / n); g_voice.gain = gain;
}
void ScummHost::voiceNow(float o[3]) const { o[0] = g_voice.side; o[1] = g_voice.behind; o[2] = g_voice.gain; }
void ScummHost::voicePlain() { g_voice.side = 0; g_voice.behind = 0; g_voice.gain = 1; }
void ScummHost::mouseMove(int x, int y) {
    Common::Event e; e.type = Common::EVENT_MOUSEMOVE; e.mouse = Common::Point(x, y);
    std::lock_guard<std::mutex> l(g.m); if (g.room && g.room->game == "gob2" && y < 8) e.mouse.y = y = 0;      // its strip of commands opens in the topmost row only
    if (g.room && g.room->page == RoomSnapshot::Answers && g.room->game == "sword1" && y >= kTalkY && y < kTalkY + 40) e.mouse.y = y -= kTalkY;
    g.mx = x; g.my = y; g.events.push_back(e);
}
void ScummHost::mouseButton(bool right, bool down) {
    if (g.naming) { if (down) key(right ? Key::Escape : Key::Return); return; }
    Common::Event e;
    e.type = right ? (down ? Common::EVENT_RBUTTONDOWN : Common::EVENT_RBUTTONUP) : (down ? Common::EVENT_LBUTTONDOWN : Common::EVENT_LBUTTONUP);
    std::lock_guard<std::mutex> l(g.m); e.mouse = Common::Point(g.mx, g.my); g.events.push_back(e);
}
void ScummHost::textKey(char key) {
    const unsigned char ascii = key;
    if (ascii != Common::ASCII_BACKSPACE && ascii != Common::ASCII_RETURN && (ascii < ' ' || ascii > '~')) return;
    const bool upper = ascii >= 'A' && ascii <= 'Z';
    Common::KeyCode code = Common::KEYCODE_INVALID;
    if (ascii == '~') code = Common::KEYCODE_TILDE;
    else if (ascii != '{' && ascii != '|' && ascii != '}') code = static_cast<Common::KeyCode>(upper ? ascii - 'A' + 'a' : ascii);
    else if (ascii == '{') code = Common::KEYCODE_LEFTBRACKET;
    else if (ascii == '|') code = Common::KEYCODE_BACKSLASH;
    else code = Common::KEYCODE_RIGHTBRACKET;

    Common::Event e;
    e.kbd = Common::KeyState(code, ascii, upper || ascii == '{' || ascii == '|' || ascii == '}' ? Common::KBD_SHIFT : 0);
    std::lock_guard<std::mutex> l(g.m);
    e.type = Common::EVENT_KEYDOWN;
    g.events.push_back(e);
    e.type = Common::EVENT_KEYUP;
    g.events.push_back(e);
}
void ScummHost::key(Key k, char letter) {
    const struct { Common::KeyCode c; uint16 a; } t[] = {
        {Common::KEYCODE_ESCAPE, Common::ASCII_ESCAPE}, {Common::KEYCODE_RETURN, Common::ASCII_RETURN}, {Common::KEYCODE_PERIOD, '.'},
        {Common::KEYCODE_SPACE, ' '}, {Common::KEYCODE_F5, Common::ASCII_F5}, {Common::KEYCODE_UP, 0}, {Common::KEYCODE_DOWN, 0},
        {Common::KEYCODE_LEFT, 0}, {Common::KEYCODE_RIGHT, 0}, {(Common::KeyCode)letter, (uint16)letter}, {Common::KEYCODE_F9, Common::ASCII_F9}};
    Common::Event e;
    if (bladeRuns()) {      // it knows actions, not keys. The menu button: saving, loading, back to the launcher, as in all the others
        if (k == Key::F5) { e.type = Common::EVENT_MAINMENU; push(e); return; } if (k != Key::Escape && k != Key::Period && k != Key::Return) return;
        g.blade = k == Key::Escape ? g.video == ScummHost::Movie ? 1 : 0 : 2; return;
    }
    if (swordRuns()) {      // actions, not keys, here too. In a room there is nothing to leave
        if (k == Key::F5) { e.type = Common::EVENT_MAINMENU; push(e); return; } if ((k == Key::Escape || k == Key::Period) && (g.video == ScummHost::Movie || g.video == ScummHost::Page)) swordKey(); return;
    }
    if (sagaRuns()) {
        if (k == Key::F5) { e.type = Common::EVENT_MAINMENU; push(e); return; } if ((k == Key::Escape || k == Key::Period) && !g.titles && !(g.screen && g.screen->overlay)) { g.saga = k == Key::Escape ? 1 : 2; return; }
    }
    if ((agsRuns() || wmeRuns()) && k == Key::F5) { e.type = Common::EVENT_MAINMENU; push(e); return; }
    if (grimRuns() && k == Key::F5) { e.type = Common::EVENT_MAINMENU; push(e); return; }
    if (auto s = room(); (s && (s->where || s->game.rfind("gob", 0) == 0)) || g.sierra || kyraMenu()) { if (k == Key::F5) { e.type = Common::EVENT_MAINMENU; push(e); return; } if (k == Key::Period) k = Key::Escape; }     // Sierra: Escape puts a message away
    e.kbd = Common::KeyState(t[(int)k].c, t[(int)k].a);
    e.type = Common::EVENT_KEYDOWN; push(e); e.type = Common::EVENT_KEYUP; push(e);
}

} // namespace rds
