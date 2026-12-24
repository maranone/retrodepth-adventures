// SPDX-License-Identifier: GPL-3.0-or-later
// RoomSnapshot: everything the 3D side needs to know about one game frame. No ScummVM types here.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rds {

struct Pt { int x = 0, y = 0; };

struct WalkBox {
    Pt ul, ur, lr, ll;
    int mask = 0;                       // z-plane that hides an actor standing here (0 = none)
    int flags = 0;                      // 0x80 = invisible
    std::array<int, 4> scale{};         // actor scale (1..255) at ul, ur, lr, ll
};

struct ScaleSlot { int x1, y1, scale1, x2, y2, scale2; };

struct RoomObject { int id = 0, x = 0, y = 0, w = 0, h = 0, state = 0; bool usable = false; };   // usable: has a name and answers at its middle

// One actor, drawn alone and without occlusion. In room pixels.
struct ActorSprite {
    int id = 0, costume = 0, room = 0;
    int x = 0, y = 0, elevation = 0;    // feet on the floor; the picture is drawn at y - elevation
    int scaleX = 255, scaleY = 255, box = 0, layer = 0, facing = 0;
    int zplane = 0;                     // masks[zplane - 1] hides it; 0 = nothing does
    int bx = 0, by = 0, bw = 0, bh = 0; // picture rectangle
    std::vector<std::uint8_t> pixels;   // palette index
    std::vector<std::uint8_t> alpha;    // 0 none, 128 shadow, 255 solid
};

// A button under the room: a verb, an inventory slot, an arrow or a line of dialogue. Screen pixels.
struct VerbButton { int id = 0, x = 0, y = 0, w = 0, h = 0; bool text = false; };

// A picture the game lays over the room, in screen pixels, or a button made of the game's own pictures. (Sam & Max has no row of verbs:
// the pointer's shape says what a click does, and the inventory and the answers in a conversation are pictures over the room.)
struct UiPiece {
    int id = 0, x = 0, y = 0, w = 0, h = 0;
    std::vector<std::uint8_t> pixels;   // palette index
    std::vector<std::uint8_t> alpha;    // 0 none, 255 solid
};
enum Act { ActNone, ActWalk, ActLook, ActPick, ActTalk, ActUse, ActItem, ActMax, ActBox };

struct RoomSnapshot {
    std::string game;                   // ScummVM game id: the folder of its room files
    std::uint64_t frame = 0;
    int room = 0;
    std::uint64_t roomHash = 0;         // of `clean`: identifies the room's art, independent of language
    int w = 0, h = 0;                   // whole room
    std::vector<std::uint8_t> clean;    // room picture without objects (palette index)
    std::vector<std::uint8_t> picture;  // room picture with the objects that are switched on
    std::vector<std::vector<std::uint8_t>> masks; // w*h each, 1 = foreground of z-plane i+1
    std::vector<WalkBox> boxes;
    std::vector<ScaleSlot> slots;
    std::vector<RoomObject> objects;
    std::vector<ActorSprite> actors;    // back to front, in the engine's drawing order
    std::array<std::uint8_t, 768> palette{};
    int camLeft = 0, viewW = 320, viewTop = 0; // the original view: room x at the left edge, screen y of the room's top
    int ego = 0, talker = 0;            // the hero; who is speaking (0 = nobody)
    std::vector<VerbButton> verbs;      // those that can be clicked now
    bool skippable = false;             // a scene is playing that Escape would skip
    int onObject = 0, onActor = 0;      // what the pointer is on, if it has a name: a click does something. At most one of them
    bool pointer = false;               // the game shows its actions by the shape of the pointer (Sam & Max)
    enum { NoPage, Box, Answers }; int page = NoPage;
    std::vector<UiPiece> ui;            // over the room, back to front
    std::vector<UiPiece> bar;           // actions that can be chosen now: id = Act, x and y unused
    int act = ActNone;                  // the action chosen now
    UiPiece cursor;                     // x, y: its hot spot; w = 0: hidden
    bool asking = false;                // the player has to choose a line of dialogue
    bool inputOn = false;               // the player is in control (no cutscene)
    bool lightsOn = true;
    // The original view (viewW * h) as the engine drew it, without speech text. For checks.
    std::vector<std::uint8_t> native;
    // Speech and other text over the room, screen sized; 0xFD = nothing.
    std::vector<std::uint8_t> text;
};

// Checks: something lies over the room at this pixel of the original view.
inline bool covered(const RoomSnapshot &s, int x, int y) { for (auto &p : s.ui) if (x >= p.x && y >= p.y && x < p.x + p.w && y < p.y + p.h && p.alpha[(std::size_t)(y - p.y) * p.w + x - p.x]) return true; return false; }

// What the player would see on a monitor.
struct ScreenFrame {
    std::uint64_t serial = 0;
    int w = 0, h = 0;
    std::vector<std::uint32_t> rgba;    // R in the low byte
    int mouseX = 0, mouseY = 0;
    bool overlay = false;               // ScummVM's own menu is open
};

} // namespace rds
