// SPDX-License-Identifier: GPL-3.0-or-later
// RoomSnapshot: everything the 3D side needs to know about one game frame. No ScummVM types here.
#pragma once
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <algorithm>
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

struct RoomObject { int id = 0, x = 0, y = 0, w = 0, h = 0, state = 0; bool usable = false; std::vector<std::uint8_t> area; };   // area: its exact shape, w * h, if the game knows it
//   // usable: has a name and answers at its middle

// Half-transparent dots, as large as the picture they belong to: 0xAABBGGRR, colours already multiplied by A. The same object as long as nothing changes.
using Veil = std::shared_ptr<const std::vector<std::uint32_t>>;

// True colours, 5:6:5, beside the palette numbers and as many (Wintermute). The same object as long as nothing changes.
using Rich = std::shared_ptr<const std::vector<std::uint16_t>>;

// One actor, drawn alone and without occlusion. In room pixels.
struct ActorSprite {
    int id = 0, costume = 0, room = 0;
    int x = 0, y = 0, elevation = 0;    // feet on the floor; the picture is drawn at y - elevation
    int scaleX = 255, scaleY = 255, box = 0, layer = 0, facing = 0;      // box -1: does not stand, lies on what is behind it
    int zplane = 0;                     // masks[zplane - 1] hides it; 0 = nothing does
    int bx = 0, by = 0, bw = 0, bh = 0; // picture rectangle
    std::vector<std::uint8_t> pixels;   // palette index
    std::vector<std::uint8_t> alpha;    // 0 none, 128 shadow, 255 solid
    std::vector<std::uint16_t> rich;    // its true colours, or empty
    Veil veil;                          // its half-transparent dots (`alpha` is 0 there); empty: none
};

// A button under the room: a verb, an inventory slot, an arrow or a line of dialogue. Screen pixels.
struct VerbButton { int id = 0, x = 0, y = 0, w = 0, h = 0; bool text = false; };

// A picture the game lays over the room, in screen pixels, or a button made of the game's own pictures. (Sam & Max has no row of verbs:
// the pointer's shape says what a click does, and the inventory and the answers in a conversation are pictures over the room.)
struct UiPiece {
    int id = 0, x = 0, y = 0, w = 0, h = 0;
    std::vector<std::uint8_t> pixels;   // palette index
    std::vector<std::uint8_t> alpha;    // 0 none, 255 solid
    std::vector<std::uint16_t> rich;    // its true colours, or empty
    Veil veil; bool idle = false;       // half-transparent dots; does not answer to the pointer
    bool on(int px, int py) const { if (px < x || py < y || px >= x + w || py >= y + h) return false; const std::size_t i = (std::size_t)(py - y) * w + px - x; return alpha[i] || (veil && (*veil)[i] >> 24 > 90); }
    bool same(const UiPiece &o) const { return id == o.id && x == o.x && y == o.y && w == o.w && h == o.h && veil == o.veil && rich == o.rich && pixels == o.pixels && alpha == o.alpha; }
};
constexpr int kTalkY = 398;     // Broken Sword: the row where the things carried are shown during a talk (the game has them at the upper edge)
enum Act { ActNone, ActWalk, ActLook, ActPick, ActTalk, ActUse, ActItem, ActMax, ActBox, ActSmell, ActTaste, ActDeeds, ActMagic, ActAsk, ActOpen, ActMove, ActTape, ActPanel };      // deeds, magic: a menu of running and resting, of spells; tape and panel (Gabriel Knight): the recorder, the settings
inline bool opens(int act) { return act == ActBox || act == ActDeeds || act == ActMagic || act == ActTape || act == ActPanel; }

// Blade Runner: a room the game itself knows in three dimensions. The picture has true colours, every dot its real distance.
struct Deep {
    int w = 640, h = 480; float dist = 640, tilt = 0;           // picture plane in dots from the eye; how far the camera looks down (radians)
    std::uint64_t shape = 0;                                    // changes with the distances
    std::shared_ptr<const std::vector<float>> near_;            // per dot: 1 / t; 99: "in front of everybody", the game knows no distance; 0: "behind everybody", sky or not worth telling
    std::vector<std::uint16_t> rgb;                             // 5:6:5
};
// A character or thing as a solid body. Same order as `actors`.
struct Solid {
    std::vector<float> v;                                       // triangles; per corner x, y (up), t, u, v: x and y in dots of the picture plane at t = 1, from its middle
    int texW = 0, texH = 0; std::vector<std::uint16_t> tex; float t = 1; std::shared_ptr<const std::vector<std::uint16_t>> skin;      // skin: instead of `tex`, the same object as long as the picture stays the same
    std::vector<std::uint32_t> tint;                            // Grim Fandango: the light on every corner, 0xAABBGGRR; `skin` then has holes, colour 0x0821
};

// Games made with an engine for many, and Broken Sword, whose engine knows the slope of its floors: their rooms get their depth by themselves.
inline bool byItself(const std::string &game) { return game.rfind("ags-", 0) == 0 || game.rfind("wme-", 0) == 0 || game == "sword1" || game == "ihnm"; }

struct RoomSnapshot {
    std::shared_ptr<const Deep> deep; std::vector<Solid> solids;      // Blade Runner only
    std::string game;                   // ScummVM game id: the folder of its room files
    std::uint64_t frame = 0;
    int room = 0;                       // names its room file: the room, in SCI games the picture (several rooms may share one)
    int where = 0;                      // SCI: the number of the room in the scripts; else 0
    bool in(int r) const { if (deep) return room % 1000 == r; if (r >= 100000) return room == r - 100000; return where ? where == r : room == r; }
    std::uint64_t roomHash = 0;         // of `clean`: identifies the room's art, independent of language
    int w = 0, h = 0;                   // whole room
    std::vector<std::uint8_t> clean;    // room picture without objects (palette index)
    std::vector<std::uint8_t> picture;  // room picture with the objects that are switched on
    Rich richClean, richPicture, richFar;      // `clean`, `picture` and `farPicture` in true colours, or null
    std::array<float, 4> fade{1, 0, 0, 0};     // true colours while the game fades: times the first, plus the others (0..1). `palette` has it already
    std::vector<std::vector<std::uint8_t>> masks; // w*h each, 1 = foreground of z-plane i+1
    std::vector<std::uint8_t> border;   // Adventure Game Studio: black borders in front of the picture. They hide people, but are no things. Empty: none
    std::vector<std::uint8_t> known;    // Wintermute: 1 = `clean` really shows what is behind the things there. Empty: not known
    std::vector<int> maskStand;         // SCI: the row where the things of that z-plane stand; empty: not known
    std::vector<WalkBox> boxes;
    std::vector<ScaleSlot> slots;
    std::vector<RoomObject> objects;
    std::vector<ActorSprite> actors;    // back to front, in the engine's drawing order
    std::array<std::uint8_t, 768> palette{};
    int camLeft = 0, viewW = 320, viewH = 200, viewTop = 0; // the original view: room x at the left edge, screen y of the room's top
    int ego = 0, talker = 0;            // the hero; who is speaking (0 = nobody)
    std::vector<VerbButton> verbs;      // those that can be clicked now
    bool skippable = false;             // a scene is playing that Escape would skip
    int onObject = 0, onActor = 0;      // what the pointer is on, if it has a name: a click does something. At most one of them
    bool pointer = false;               // the game shows its actions by the shape of the pointer (Sam & Max)
    enum { NoPage, Box, Answers, Badge }; int page = NoPage;   // Badge: Full Throttle's four actions around a thing, while the button is held
    Pt badge;                           // its middle, screen pixels
    std::vector<uint8_t> far_, farPicture;     // a sky moving by itself: 1 = seen, 2 = behind something; its picture; empty: none
    int scale() const { return std::max(1, viewW / 320); }     // 2 for the games drawn at 640 x 480
    Pt shut{220, 36}; bool shutRight = false, shutEdge = false;    // a click here closes the box; with the right button; without a click
    bool label = false;                 // the pointer only shows the name of what it is on: nothing is carried
    int strip = 0;                      // the box is only so many rows at the upper edge (Beneath a Steel Sky); it opens when the mouse is on the first two
    std::vector<UiPiece> ui;            // over the room, back to front
    bool windows = false;               // Adventure Game Studio: `ui` are the game's windows, shown at their places on the screen all the time
    Pt top{-1, -1};                     // a window opens when the pointer comes to this place at the upper edge
    std::vector<UiPiece> bar;           // actions that can be chosen now: id = Act, x and y unused
    int act = ActNone;                  // the action chosen now (Badge: the one the pointer is on)
    UiPiece cursor;                     // x, y: its hot spot; w = 0: hidden
    bool asking = false;                // the player has to choose a line of dialogue
    bool inputOn = false;               // the player is in control (no cutscene)
    bool lightsOn = true;
    bool twice = false, ready = false;  // The Last Crusade, Maniac Mansion: a second click on a thing does what the sentence says; the sentence is complete and waits for it
    int usual = 0;                      // Maniac Mansion: the verb that fits the thing under the pointer
    enum { NoFight, Fists, Flight }; int fight = NoFight; int foe = 0;    // The Last Crusade: played with the digits, without a pointer; the other fighter
    // The original view (viewW * h) as the engine drew it, without speech text. For checks.
    std::vector<std::uint8_t> native; std::vector<std::uint32_t> nativeTrue;      // the second: in true colours (0xAABBGGRR), if the game has them
    // Speech and other text over the room, screen sized; 0xFD = nothing.
    std::vector<std::uint8_t> text;
};

// Checks: something lies over the room at this pixel of the original view.
inline bool covered(const RoomSnapshot &s, int x, int y) { for (auto &p : s.ui) if (p.on(x, y)) return true; return false; }

// The Last Crusade: the digit for a pull at this place (screen pixels). Fists: at the height of the head, the belly or the legs, a punch or
// (guard) a block; behind the hero, a step back. The biplane: towards the place; 5 = straight on.
inline char fightKey(const RoomSnapshot &s, int x, int y, bool guard) {
    const ActorSprite *me = nullptr, *foe = nullptr; const int hero = s.fight == RoomSnapshot::Flight ? 10 : s.ego;
    for (auto &a : s.actors) { if (a.id == hero) me = &a; if (a.id == s.foe) foe = &a; }
    if (!me || !me->bw || !me->bh) return 0; x += s.camLeft; y -= s.viewTop;
    if (s.fight == RoomSnapshot::Flight) {
        const int dx = x - me->bx - me->bw / 2, dy = y - me->by - me->bh / 2; auto step = [](int d, int o) { return std::abs(d) < 14 || std::abs(d) * 5 < std::abs(o) * 2 ? 0 : d > 0 ? 1 : -1; };
        return (char)('5' + step(dx, dy) - 3 * step(dy, dx));
    }
    if (!foe || !foe->bh) return 0;
    const bool right = foe->x > me->x; const float t = (y - me->by) / (float)me->bh; const int row = t < .3f ? 6 : t < .6f ? 3 : 0;      // 7 8 9 above, 1 2 3 below
    if (guard) return (char)('2' + row);
    if ((right ? me->x - x : x - me->x) > 14) return right ? '4' : '6';
    return (char)((right ? '3' : '1') + row);
}

// What the player would see on a monitor.
struct ScreenFrame {
    std::uint64_t serial = 0;
    int w = 0, h = 0;
    std::vector<std::uint32_t> rgba;    // R in the low byte
    int mouseX = 0, mouseY = 0;
    bool overlay = false;               // ScummVM's own menu is open
};

} // namespace rds
