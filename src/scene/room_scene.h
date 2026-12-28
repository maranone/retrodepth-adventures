// SPDX-License-Identifier: GPL-3.0-or-later
// Turns a RoomSnapshot into 3D surfaces. No graphics API here.
//
// Units are room pixels. The room picture lies in the plane z = 0 (x right, y = -row) and the home eye sits
// `dist` in front of it. A room pixel can be moved along its line of sight by a depth factor t (1 = in the picture
// plane, 2 = twice as far from the eye) without changing the view from home. All depth is expressed as t.
#pragma once
#include "bridge/snapshot.h"
#include <array>
#include <atomic>
#include <string>
#include <memory>
#include <vector>

namespace rds {

struct Vtx { float x, y, z, u, v, shade; };   // u, v in texels of the mesh's texture

// One change by a player: a layer of the room file by its name (the n-th of that name), a cut-out of the game's own mask n by a pixel of it, the walls,
// or a cut-out somebody has drawn (`name` tells them apart, `q` is its outline). Add, Rub: `q` belongs to that thing too, or no longer.
struct DepthMove { enum Kind { Layer, Mask, Wall, Cut } kind = Layer; std::string name; int n = 0, x = 0, y = 0; float t = 1; enum Op { Move, Add, Rub } op = Move; std::vector<Pt> q;
    bool same(const DepthMove &o) const { return kind == o.kind && name == o.name && n == o.n && x == o.x && y == o.y; } };
unsigned depthRevision();                      // see adjust.h; grows with every change
std::vector<DepthMove> depthMoves(const std::string &game, int room, const std::string &roomDir);

struct Mesh {
    enum Kind { Background, Prop, Actor, Sky } kind = Background;
    int id = 0;                                // props: the game's z-plane, 0 for hand-made layers
    std::vector<std::uint8_t> mask;            // props: room-sized, 1 = belongs to it
    float t = 1;                               // props and actors: their depth
    int layer = -1; float want = 0;            // props: which layer of the room file; the depth asked for, before the wall or floor behind it stopped it
    Pt at{};                                   // props from the game's masks: the pixel they are known by
    std::shared_ptr<const std::vector<std::uint8_t>> core;       // and what the game's mask covers, if a player has changed the shape
    float bulge = 0;                           // how far (in t) the rounded front comes out of it, at most
    std::vector<std::array<float, 6>> box;     // bounds of every kBlock vertices, to find a hit quickly
    static constexpr std::size_t kBlock = 192;
    std::vector<Vtx> v;                        // triangles
    std::size_t extra = 0;                     // so many of them, the last ones, go on past the edges of the picture: only seen through a frame
    int texW = 0, texH = 0;
    std::vector<std::uint8_t> tex;             // palette indices
    std::vector<std::uint16_t> rich;           // or true colours, 5:6:5 (Blade Runner)
    std::shared_ptr<const std::vector<std::uint16_t>> skin;      // the same, kept by the graphics chip as long as it is the same object
    Veil veil;                                 // or half-transparent dots: drawn after everything solid
    std::vector<std::uint32_t> tint;           // a model of the game (Grim Fandango): the light on every corner; its picture has holes and is evened out
    std::vector<std::pair<int, int>> under;    // props: pixels where it goes on behind nearer ones, and the pixels of its own shown there
};

// How deep rooms are: 1 = as the room files say, less = shallower. The old games shrink their characters less than a true
// view would, so what stands at the back is really too big when one goes there; a shallower room has less of that.
// 1/t is mixed with 1: planes stay planes, and from home nothing changes.
float deep(float t);
struct Perspective {
    float eyeX = 160, horizon = 50;            // home eye: room column and row
    float vanish = 50;                         // row the floor runs towards: the eye's row, or higher where the picture looks down (the floor slopes)
    float dist = 300; int scale = 1;           /* 2: the picture has twice the dots each way */
    float frontRow = 143;                      // floor row where t = 1
    bool fromScale = false;                    // horizon calculated from the game's actor scaling
    float bend = 0;                            // > 0: the picture is bent around the viewer, this many radians per column
    void ray(float col, float row, float d[3]) const;   // from the home eye to a point of the picture (t = 1)
    float floorT(float row) const;             // depth of the floor at a row (below the horizon)
};

// Hand-made description of a room (rooms/<game>/<number>.room, see docs/ROOM_FILES.md).
struct RoomFile {
    struct Outline { std::vector<Pt> q; bool loose = false, masked = false; };   // loose: background inside the outline is peeled away; masked: only what one of the game's masks covers
    struct Layer { std::string name; float t = 0, stand = -1; bool slant = false; int object = 0; float round = -1; Pt a, b; float ta = 1, tb = 1; std::vector<Outline> polys; std::vector<Pt> keep, drop; std::string cut; };      // cut: drawn by a player, see DepthMove
    bool present = false, hasHorizon = false, hasFront = false;
    bool hasEye = false; float eye = 0;        // row of the eyes, if not the horizon
    float horizon = 0, front = 0, wall = 0;    // wall: fixed depth for everything above `base`; 0 = where the floor ends
    std::vector<Pt> base;
    bool tunnel = false; Pt centre; float radius = 0;
    std::vector<Layer> layers;                 // front to back
    float titleHue = -1, titleT = 1; std::vector<Pt> title;   // lettering the game paints into the picture: its hue (degrees) and outline
    float thick = .055f;                       // of the layers
    float round = 5;                           // layers swell towards the viewer over this many pixels from their edge; 0 = flat
    std::vector<int> bands; bool allBands = false;   // SCI: the game's own zones of priority that are things of their own, by the row they stand on
    int contour = 0;                           // layers take the drawn line around them along, at most this many pixels wide
    bool open = false;                         // no ground around the picture (roofs, masts)
    bool indoors = false;                      // the sky is only seen through windows
    float cast = 0;                            // > 0: characters are at this depth, for scenes without a floor (cutaways, views from above)
    std::vector<std::vector<Pt>> local;        // outlines of what must not go on in the surroundings (a moon at the edge); the first corner has the colour that does
    std::vector<std::vector<Pt>> plain;        // outlines where the game's own masks are ignored (light on the floor)
    std::vector<std::vector<Pt>> painted;      // moving pictures whose middle is inside lie on whatever is behind them (mist, glitter on water)
    std::vector<std::vector<Pt>> sky;          // outlines of sky and sea: far behind everything
    std::vector<std::string> errors;
};
RoomFile loadRoomFile(const std::string &path);

struct RoomScene {
    float window = 0;                          // > 0: a room with its own depth is seen through a frame standing at this depth, as in a cinema
    bool deep = false; std::uint64_t shape = 0; float tilt = 0; std::shared_ptr<struct DeepWork> work; std::shared_ptr<const std::vector<Mesh>> solid;      // Blade Runner: see deep_scene.cpp; tilt: how far the picture looks down; solid: the shapes, shared, for they are big: `fixed` only has their pictures
    int room = 0, w = 0, h = 0; bool curved = false, cards = false;      // curved: built with smooth outlines; cards: without sides
    bool surround = false;                     // wanted: bend the room around the viewer (set before updateScene)
    bool flat = true;                          // no usable floor: shown as a picture
    bool floor = false;                        // has a floor, `frontRow` below the picture's top edge
    float wallT = 2;                           // typical depth of the walls
    std::vector<std::uint8_t> title;           // 1 = lettering in the current picture
    std::vector<std::uint8_t> sky;             // 1 = pixel belongs to the far backdrop
    Perspective p;
    RoomFile file; float wallAs = 0; std::vector<DepthMove> moves; unsigned moved = 0;      // wallAs: as in the file; moves: changed depths, up to which revision
    std::vector<std::uint8_t> hole;            // background pixels hidden by props
    std::vector<std::uint8_t> bare;            // background pixels behind a thing the game draws over the empty room: that room shows there
    std::vector<int> shown;                    // state of the objects that are layers of their own
    unsigned geometry = 0, texture = 0;        // counters: what changed in `fixed`
    std::vector<float> base;                   // per column: row where the floor meets the wall
    std::vector<Mesh> fixed;                   // background and props
    std::vector<Mesh> actors;
    std::vector<Mesh> veils;                   // what is half-transparent about them, the farthest first
    std::vector<Mesh> text;                    // speech, floating in front of the room
    // What shows behind cut-out things: at first the nearest pixels, a moment later matching pieces of the picture, searched on another
    // thread. [0] background, [1] sky.
    struct Behind { std::size_t key = 0, asked = 0; std::shared_ptr<const std::vector<int>> map; std::shared_ptr<struct FillJob> job; };
    Behind behind[2];
    std::vector<std::uint8_t> lastPalette; int steady = 0;   // the search waits until fading in is over
};
extern std::atomic<bool> smoothEdges;                       // outlines drawn as curves instead of along the squares of the pixels
extern std::atomic<bool> noFrame;                           // the frame is left out (a room on the table, seen from all sides)
extern std::atomic<bool> movieCards;                        // the room is only seen from its own place, through a frame (VR: Movie)
extern std::atomic<bool> flatCards;                         // people, things and lettering as flat cut-outs: no sides, no rounded fronts. Not for games that bring their own depth
extern bool fillAtOnce;                        // tools: wait for that search

// The room pixel seen at a 3D point (inverse of the projection from home).
void roomPixel(const Perspective &p, const float pos[3], float &col, float &row);
// Where the mouth of a character is. False if it is not in the room.
bool mouth(const RoomScene &scene, const RoomSnapshot &s, int actor, float pos[3]);
// Loudness of a voice at a place, 1 at the home eye.
float loudness(const Perspective &p, const float mouth[3], const float ear[3]);
// Where a ray that misses the room passes its picture: may be outside of it. False if it never does.
bool besidePixel(const Perspective &p, const float origin[3], const float dir[3], float &col, float &row);
// First surface hit by a ray. False if it misses the room.
bool pick(const RoomScene &s, const float origin[3], const float dir[3], float &col, float &row, float *dist = nullptr, const Mesh **which = nullptr);

// All pixels inside a closed line, also where it crosses itself.
void lasso(const std::vector<Pt> &q, int w, int h, std::vector<std::uint8_t> &on);
// Where a new cut-out of this shape is put at first: a little in front of what it is taken from.
float cutDepth(const RoomScene &s, const std::vector<std::uint8_t> &mask);

// A border around one thing, one pixel wide, in the pixels of the pictures the meshes wear: it lies on their surfaces.
struct Glow {
    int actor = 0;                             // != 0: a character, `px` belongs to its own picture
    int w = 0, h = 0;
    enum { Near = 1, Back = 2, Far = 4 };      // which meshes show it: props and characters, background, sky
    std::vector<std::uint8_t> px;              // empty = nothing
};
Glow outline(const RoomScene &scene, const RoomSnapshot &s, int object, int actor);

// Pictures that lie over the room or make up a button, as solid things: one mesh each, in pixels, x right, y up, z towards the viewer,
// seen straight on from far away. `centred`: every one around 0,0; else where they are on the screen.
std::vector<Mesh> pieces(const std::vector<UiPiece> &l, bool centred, int screenW = 320, int screenH = 200);

// Rebuilds only what changed since `prev` (may be null or another room).
void updateScene(RoomScene &scene, const RoomSnapshot &s, const RoomSnapshot *prev, const std::string &roomDir);

// The picture the surroundings are made of.
std::vector<std::uint8_t> surroundings(const RoomScene &s, const std::vector<std::uint8_t> &picture);
} // namespace rds
