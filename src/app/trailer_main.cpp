// SPDX-License-Identifier: GPL-3.0-or-later
// Tool: a short film of one room, the camera going around it and closer while the game runs.
//   rds_trailer <gameDir> --out film.mp4 --data <folder for saves> [--room N] [--slot N] [--col C] [--move 0..3] [--time s] [--warm s] [--hero x,y] [--turn deg] [--near k]
// First the running game is kept for a few seconds, then it is drawn at leisure: always smooth. Needs ffmpeg.
#include <SDL.h>
#include <glad/glad.h>
#include "bridge/host.h"
#include "render/renderer.h"
#include "scene/room_scene.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
using namespace rds;

int main(int argc, char **argv) {
    std::string out, data; float still = -1; int room = 0, slot = -1, move = 0, hx = -1, hy = -1; float col = -1, secs = 2.5f, warm = 3, turn = 17, close = .62f; bool hd = false; int top = -1, low = -1; bool framed = false;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string k = argv[i]; const char *v = argv[i + 1];
        if (k == "--out") out = v; else if (k == "--data") data = v; else if (k == "--room") room = std::atoi(v); else if (k == "--slot") slot = std::atoi(v); else if (k == "--move") move = std::atoi(v);
        else if (k == "--col") col = (float)std::atof(v); else if (k == "--time") secs = (float)std::atof(v); else if (k == "--warm") warm = (float)std::atof(v); else if (k == "--turn") turn = (float)std::atof(v); else if (k == "--near") close = (float)std::atof(v);
        else if (k == "--still") still = (float)std::atof(v); else if (k == "--smooth") hd = std::atoi(v); else if (k == "--rows") std::sscanf(v, "%d,%d", &top, &low); else if (k == "--framed") framed = std::atoi(v); else if (k == "--hero") std::sscanf(v, "%d,%d", &hx, &hy);
    }
    if (argc < 2 || out.empty() || data.empty()) { std::puts("usage: rds_trailer <gameDir> --out film.mp4 --data folder --room N ..."); return 2; }
    fillAtOnce = true; smoothEdges = hd; flatCards = framed;      // --rows a,b: the part of the picture to look at; --framed 1: hide what sticks out of the picture
    SDL_SetMainReady(); SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *win = SDL_CreateWindow("film", 0, 0, 640, 360, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN); SDL_GLContext gl = SDL_GL_CreateContext(win);
    if (!gl || !gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) { std::fprintf(stderr, "no OpenGL 3.3\n"); return 1; }
    Renderer r; r.init(); r.smooth = hd;
    HostOptions o; o.gameDir = argv[1]; o.dataDir = data; o.saveSlot = slot; std::filesystem::create_directories(data);
    ScummHost host(o); host.start();

    struct Shot { Uint32 t; std::shared_ptr<const RoomSnapshot> s; }; std::vector<Shot> film;
    const Uint32 t0 = SDL_GetTicks(); Uint32 since = 0, rec = 0, asked = 0; bool placed = hx < 0; const Uint32 lead = (Uint32)(warm * 1000);
    while (host.running() && SDL_GetTicks() - t0 < 60000) {
        SDL_Delay(1); const Uint32 now = SDL_GetTicks(); auto n = host.room();
        if (std::getenv("RDS_ESC") && !asked) { static Uint32 e = 0; if (now - t0 > 2500 && now - e > 1500) { host.key(Key::Escape); e = now; } if (now - t0 < 14000) continue; }   // an intro first
        if (!n) continue;
        if (!n->in(room)) { since = 0; film.clear(); rec = 0; if (n->frame >= (slot >= 0 ? 3u : 1u) && (!asked || now - asked > 6000)) { host.jumpToRoom(room); asked = now; } continue; }
        if (!since) since = now;
        if (!placed && now - since > lead / 2) { host.placeHero(hx, hy); placed = true; }
        if (now - since < lead) continue;
        if (!rec) rec = now;
        if (film.empty() || film.back().s != n) film.push_back({now - rec, n});
        if (now - rec > secs * 1000) break;
    }
    if (film.empty()) { std::printf("FILM %s room %d: never got there\n", argv[1], room); std::fflush(stdout); std::_Exit(1); }

    const int W = 2560, H = 1440, fps = 60, total = (int)std::lround(secs * fps); unsigned fb, rb[2];
    glGenFramebuffers(1, &fb); glBindFramebuffer(GL_FRAMEBUFFER, fb); glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    const bool pic = still >= 0; const int runs = pic ? 2 : 1;      // --still u: one picture at that moment (0..1) of the movement, in both looks
    for (int run = 0; run < runs; ++run) {
    if (pic) smoothEdges = r.smooth = run; const std::string name = pic ? out + (run ? "_smooth.png" : "_original.png") : out;
    const std::string cmd = std::string("ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgba -s 2560x1440 -r 60 -i - -vf vflip,scale=1280:720:flags=area ") + (pic ? "-frames:v 1" : "-c:v libx264 -preset fast -crf 12 -pix_fmt yuv420p") + " \"" + name + "\"";
    FILE *p = _popen(cmd.c_str(), "wb"); if (!p) return 1;
    RoomScene scene; scene.surround = true; std::shared_ptr<const RoomSnapshot> cur; std::vector<std::uint32_t> px((std::size_t)W * H); std::size_t at = 0;
    for (int f = pic ? (int)(still * (total - 1)) : 0; f < (pic ? (int)(still * (total - 1)) + 1 : total); ++f) {
        while (!pic && at + 1 < film.size() && film[at + 1].t <= f * 1000u / fps) ++at;
        if (film[at].s != cur) {
            const unsigned had = scene.texture, geo = scene.geometry; auto n = film[at].s; updateScene(scene, *n, cur.get(), "rooms/" + n->game);
            if (scene.texture != had || scene.geometry != geo) { r.setRoom(scene, !scene.deep || scene.geometry != geo); r.setAround(scene, n->picture, n->palette); }
            r.setActors(scene.actors); r.setVeils(scene.veils); if (static const bool plain = std::getenv("RDS_NOFADE"); plain) r.setPalette(n->palette); else r.setPalette(n->palette, n->fade); cur = n;      // a jump leaves some games dark
        }
        const Perspective &q = scene.p; const float aspect = (float)W / H, bend = q.bend > 0 ? q.bend : 1 / q.dist;
        const float a0 = ((col < 0 ? std::clamp(cur->camLeft + cur->viewW * .5f, cur->viewW * .5f, cur->w - cur->viewW * .5f) : col) - q.eyeX) * bend;
        const float y0 = low > top ? (float)top : 0.f, y1 = low > top ? (float)low : (float)cur->h, half = std::min((y1 - y0) * .5f, cur->viewW * .5f / aspect) * .97f, drop = q.horizon - (y0 + y1) * .5f, R = q.dist * 1.35f;
        // The point in the middle of the room the camera goes around.
        const float F[3] = {q.eyeX + std::sin(a0) * R, -q.horizon + drop * R / q.dist, q.dist - std::cos(a0) * R};
        const float u = f / (float)(total - 1), s = u * u * (3 - 2 * u), w = .35f * u + .65f * s, rad = turn * 3.14159f / 180, bump = std::sin(3.14159f * u);
        float th, k, up;                           // around, distance, up
        switch (move & 3) {
        case 0: th = -rad + 2 * rad * w; k = 1 - (1 - close) * bump; up = .06f * bump; break;                 // from left to right, in and out again
        case 1: th = rad - 2 * rad * w; k = close + (1 - close) * w; up = .10f * (1 - w); break;              // starts close, draws back
        case 2: th = rad - 1.8f * rad * w; k = 1 - (1 - close) * w; up = .02f + .10f * w; break;              // goes in, rising
        default: th = rad * std::sin(6.28318f * u) * .9f; k = 1 - (1 - close) * bump; up = .08f * bump; break; // swings both ways
        }
        const float D = R * k, a = a0 - th, e[3] = {F[0] - std::sin(a) * D, F[1] - drop / q.dist * D + up * R, F[2] + std::cos(a) * D};
        const float vx = F[0] - e[0], vy = F[1] - e[1], vz = F[2] - e[2], yaw = std::atan2(-vx, -vz), pitch = std::atan2(vy, std::hypot(vx, vz));
        const float n = 5, y = half / q.dist * n; const Mat4 vp = mul(frustum(-y * aspect, y * aspect, -y, y, n, 40000), viewFrom(e[0], e[1], e[2], yaw, pitch));
        glViewport(0, 0, W, H); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (framed) r.setFrame(scene, e, true); r.drawAround(vp, e); r.draw(vp);
        glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        if (std::fwrite(px.data(), 4, px.size(), p) != px.size()) break;
    }
    const int bad = _pclose(p);
    std::printf("FILM %s room %d: %zu game pictures, %dx%d, %s%s\n", argv[1], cur->room, film.size(), cur->w, cur->h, scene.flat ? "FLAT" : "3D", bad ? ", ffmpeg failed" : "");
    std::fflush(stdout); if (run + 1 == runs) std::_Exit(bad ? 1 : 0); }
}
