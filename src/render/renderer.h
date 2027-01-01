// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene/room_scene.h"
#include <array>
namespace rds {
using Mat4 = std::array<float, 16>;            // column-major
Mat4 mul(const Mat4 &a, const Mat4 &b);
Mat4 frustum(float l, float r, float b, float t, float n, float f);
Mat4 viewFrom(float x, float y, float z, float yaw, float pitch); // radians; yaw 0 looks along -z

class Renderer {
public:
    void init();                               // needs a current GL 3.3 context
    void setFixed(const std::vector<Mesh> &m); // shapes and textures
    void setRoom(const RoomScene &s, bool shapes);   // both, or only the pictures
    void setFixedTextures(const std::vector<Mesh> &m);
    void setActors(const std::vector<Mesh> &m);
    void setVeils(const std::vector<Mesh> &m) { upload(veils_, m); }      // half-transparent, the farthest first
    void setPalette(const std::array<std::uint8_t, 768> &p, const std::array<float, 4> &fade = {1, 0, 0, 0});
    void setGlow(const Glow &g);
    bool smooth = false, film = false;         // rooms and characters redrawn finer than their pixels; flat pictures only if they are a film: the others are menus and text
    float low = -1e9f;                         // the far sheet ends at this height (room units)
    float glow = 0;                            // how strongly the border shows, 0..1
    // Solid pictures over the room (see `pieces`): 0 those of the game, 1 the buttons, 2 the pointer. `one` >= 0: only that one.
    void setBoard(int which, const std::vector<Mesh> &m) { upload(board_[which], m); }
    void drawBoard(int which, const Mat4 &vp, int one = -1, bool fresh = true);
    void setText(const std::vector<Mesh> &m);  // drawn last, over everything
    void setScreen(const ScreenFrame &f);
    enum class Plate { Menu, Keyboard };
    void setPlate(const ScreenFrame &f, Plate layer = Plate::Menu);
    void drawPlate(const Mat4 &vp, const float c[4][3], Plate layer = Plate::Menu);
    void drawScreen(float y0, float y1);       // fills the viewport with rows y0..y1 (0..1) of the game screen
    void drawQuad(const Mat4 &vp, const float c[4][3], float y0, float y1, float x0 = 0, float x1 = 1, float gain = 1); // same, on a quad: top-left, top-right, bottom-left, bottom-right
    void drawGlow(const Mat4 &vp, const float c[4][3]);  // behind a flat screen: its blurred light on the wall
    void drawSolid(const Mat4 &vp, const std::vector<float> &xyz, float r, float g, float b, float a, bool solid = false);
    void draw(const Mat4 &viewProj, const Mat4 *lettering = nullptr);   // lettering: speech placed elsewhere
    // Beyond the edges of a bent room: its own colours, mirrored and more and more blurred, all around the viewer.
    void setAround(const RoomScene &s, const std::vector<std::uint8_t> &picture, const std::array<std::uint8_t, 768> &pal, int left = 0, int width = 0);      // left, width: only this part of a wide picture
    float light = 1;                       // how bright the surroundings are; 0: black
    void drawAround(const Mat4 &viewProj, const float cam[3]);   // cam: the player, in room units
    // The room is seen through a frame (RoomScene::window): what sticks out of it is covered with the surroundings, or with nothing. False: no frame, or the player is past it.
    bool setFrame(const RoomScene &s, const float cam[3], bool surroundings, float left = 0, float right = 0);      // left, right: only these columns
    void noFrame() { frame_ = 0; }
private:
    std::array<float, 4> fade_{1, 0, 0, 0};
    struct Gpu { unsigned vao = 0, vbo = 0, tex = 0; int n = 0, extra = 0, bit = 0, actor = 0; float w = 1, h = 1; bool rich = false, model = false, body = false; unsigned tbo = 0, show = 0; Veil veil; };
    struct Skin { std::shared_ptr<const std::vector<std::uint16_t>> of; unsigned tex = 0; int idle = 0; }; std::vector<Skin> skins_;      // pictures of bodies that stay the same
    unsigned skin(const Mesh &m);
    bool coarse_ = false;                      // the flat picture has few dots
    std::vector<Gpu> fixed_, actors_, veils_, text_, board_[3]; unsigned vprog_ = 0; void veils(const Mat4 &vp, const std::vector<Gpu> &l);
    float aroom_[3] = {};   // floor height, wall distance, has a sky
    unsigned plate_ = 0, keyboard_ = 0; unsigned prog_ = 0, pal_ = 0, sprog_ = 0, stex_ = 0, svao_ = 0, qprog_ = 0, qvao_ = 0, qvbo_ = 0, aprog_ = 0, gprog_ = 0, gsam_ = 0, atex_ = 0, asky_ = 0, avao_ = 0, avbo_ = 0; int an_ = 0; Perspective ap_; float aleft_ = 0, aw_ = 1, ah_ = 1; int uVp_ = -1, uSize_ = -1, uRows_ = -1;
    unsigned gtex_ = 0; int uGlow_ = -1, uBit_ = -1, uRich_ = -1, uPush_ = -1, uLow_ = -1, uModel_ = -1, gActor_ = 0; bool gOn_ = false, gfresh_ = true;
    void around(const Mat4 &vp, const float cam[3], unsigned vao, int n, float size);
    int frame_ = 0; float fcam_[3] = {}, feye_[3] = {}; std::vector<float> ring_, hole_; void ringBuffer(const std::vector<float> &v); unsigned rvao_ = 0, rvbo_ = 0; void drawFrame(const Mat4 &vp);     // 1: surroundings, 2: nothing
    void upload(std::vector<Gpu> &g, const std::vector<Mesh> &m); void one(const Gpu &g);
};
}
