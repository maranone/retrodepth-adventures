// SPDX-License-Identifier: GPL-3.0-or-later
// Runs ScummVM on its own thread. The app side only sees this header and snapshot.h.
#pragma once
#include "snapshot.h"
#include <atomic>
#include <string>
#include <vector>

namespace rds {

// Saves and settings, one folder per game version: a save of one language does not fit another.
inline std::string saveDir(std::string game) { while (!game.empty() && (game.back() == '/' || game.back() == '\\')) game.pop_back(); return "output/data/" + game.substr(game.find_last_of("/\\") + 1); }
// How the pictures are drawn: smooth (curves, colours that flow) or with the original's pixels. One setting for everything, kept in the folder of the saves.
inline std::atomic<bool> smoothLook{true}, flatThings{false}, movieLook{false};      // flatThings: people and things as flat cut-outs, without sides
inline std::atomic<int> edgeLight{100};      // VR: how bright the blurred surroundings are, in per cent; 0 = black
void setEdgeLight(int percent, bool keep); void loadLook(const std::string &folder); void toggleLook(); void toggleThings();      // shelf.cpp
struct HostOptions {
    std::string gameDir;       // folder with TENTACLE.000 etc.; empty: show the menu, and come back to it after each game
    std::string romDir = "roms", saveRoot = "saves";   // for the menu
    std::string dataDir;       // settings and saves
    int saveSlot = -1;         // load this slot at start
    bool fast = false;         // no sound, no waiting: the game runs on its own clock (tools)
    bool solidName = false;    // the app draws the name over the menu itself (VR: solid letters)
    bool wideMouse = false;    // accept mouse positions left and right of the original view (whole room)
    std::vector<std::string> extraArgs;
};

enum class Key { Escape, Return, Period, Space, F5, Up, Down, Left, Right, Letter, F9 };

class ScummHost {
public:
    explicit ScummHost(HostOptions o);
    ~ScummHost();              // asks the game to quit and waits
    void start();
    bool running() const;
    int exitCode() const;

    std::shared_ptr<const RoomSnapshot> room() const;     // latest, or null
    std::shared_ptr<const ScreenFrame> screen() const;    // latest, or null

    // Where the speaker is, seen from the head: right, up, behind (any unit) and how loud (1 = as recorded).
    void voiceFrom(float right, float up, float behind, float gain);
    void voiceNow(float out[3]) const;                    // tests: side, behind, loudness
    void voicePlain();                                    // nobody to be seen: as recorded
    void mouseMove(int x, int y);                         // game screen pixels (320 x 200)
    void mouseButton(bool right, bool down);
    void textKey(char key);                              // printable ASCII, Backspace or Enter, sent straight to the game
    void key(Key k, char ascii = 0);
    enum { NoVideo, Movie, Fight, Page }; int video() const;     // a video is on the screen. Fight: it answers to the mouse. Page: a screen of the game's own (Blade Runner's KIA) that Escape closes
    void act(int a);                                      // Sam & Max: choose an action (Act in snapshot.h)
    void save(int slot);
    void debugVars();                                     // tools only: prints the game's variables that changed since the last call
    void jumpToRoom(int room);                            // tools only; 1000000 + 1000 * script + argument starts a script
    void placeHero(int x, int y);                         // tools only: room pixels
    void quit();                                          // closes everything
    int nameLetters() const;                              // letters of the name that have appeared
    bool menuThing() const;                               // the pointer is on a button of the menu
    bool inMenu() const;                                  // the menu of games is showing
    void leaveGame();                                     // back to the menu
};

} // namespace rds
