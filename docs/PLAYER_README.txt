RETRODEPTH ADVENTURES: classic point-and-click adventures in 3D

  retrodepth-vr.exe       in a VR headset (connect it first: Virtual Desktop, Meta Link or SteamVR)
  retrodepth-desktop.exe  on a normal screen

Put your games into the "roms" folder (see the note in there), start either program and choose a game.
Both share the same games and saves. Quitting a game brings you back to the menu.

VIRTUAL KEYBOARD

When a game asks for a name or number code, select the text field first.

- In VR or on Quest, press and hold the right stick to open the quick menu and choose Keyboard.
  Point at a key and pull the trigger or pinch to type.
- On desktop, click Keyboard at the bottom right and select keys with the mouse.
- On Windows, F7 or a click of the Xbox left stick opens the keyboard directly.
  Use the left stick to point and A to type.

Shift capitalizes the next letter. Backspace deletes one character.
Enter sends the Return key and closes the keyboard. Close hides it without pressing Return.

XBOX CONTROLLERS ON WINDOWS

Connect your Xbox controller by USB or Bluetooth before or during play. Click the game window to give it focus.
In PC VR, put on the headset first.

- Move the pointer with the left stick. A left-clicks and B right-clicks.
- X skips a line of speech. Y skips a scene.
- Pan with the D-pad, turn or tilt with the right stick, and press the right stick to recenter.
- LT moves the room farther away and RT brings it closer.
- On desktop, Menu opens save/load. In PC VR, Menu opens the quick menu and View opens save/load.

If the pointer stays still, press Win+R, run joy.cpl and check that the buttons respond in Properties.
A saved Bluetooth pairing alone doesn't mean the controller is connected.

GAMES   Day of the Tentacle, The Secret of Monkey Island, Monkey Island 2,
        Indiana Jones and the Fate of Atlantis, Sam & Max Hit the Road, Full Throttle, The Dig,
        The Curse of Monkey Island, Loom (CD version for DOS),
        Indiana Jones and the Last Crusade (DOS, 256 or 16 colours), Maniac Mansion (DOS, enhanced version),
        King's Quest VI (DOS or Windows), Space Quest IV (DOS, 256 colours),
        Quest for Glory 1 (DOS, the 256 colour version),
        Gobliiins and Gobliins 2 (DOS, CD or 256 colour version),
        The Legend of Kyrandia (the first one; DOS, CD or floppy version),
        Gabriel Knight: Sins of the Fathers (DOS, CD or floppy version),
        Beneath a Steel Sky (DOS, CD or floppy version),
        Blade Runner (Windows, the original of 1997, not the Enhanced Edition),
        Grim Fandango (Windows, the original of 1998, not Remastered; with its official update gfupd101.exe),
        Broken Sword: The Shadow of the Templars (the first one, for Windows; not the Director's Cut),
        I Have No Mouth, and I Must Scream (DOS version, also from GOG or Steam).

        Games made with Adventure Game Studio (Wadjet Eye Games, Postmodern Adventures and many others): those that ScummVM knows.
        Games made with the Wintermute Engine (Dirty Split, The White Chamber, Rosemary and others), without 3D characters: those that ScummVM knows.
        The depth of both is made automatically; close-ups and maps stay flat.

        Green card: 3D, made by hand, or "Automatic depth". Yellow: runs on a flat screen, no depth yet. Red: files missing or not supported.

WRONG DEPTH?   Move the thing yourself: Adjust depth in the VR quick menu (hold the right stick), or F3 and the mouse wheel on the desktop.
        Something is missing or cut out badly? Draw around it. Desktop: F3, then hold the left button; with Shift it is added to the thing where you
        start, with Ctrl it is rubbed out of it. VR: Draw cut-outs in the quick menu, then hold the trigger. Step by step, with tips:
        github.com/maranone/retrodepth-adventures, "The cut-out editor".
        Your changes are in the folder my-rooms and stay when you copy a newer version over this one. F4, or Share my changes in VR, writes them into
        one file in my-rooms\share: post it on github.com/maranone/retrodepth-adventures/issues and everyone can have them.

NEWER VERSIONS   The menu says when one is out and which games it adds; whether to get it is up to you.
        For that it reads one small file from github.com/maranone/retrodepth-adventures at the start. It sends nothing about you or your games.
        To switch it off, put an empty file called no-update-check.txt into the "saves" folder.

(All controls as a table: CONTROLS.pdf)

VR
  Trigger          click / walk; hold it on something: wheel of actions, move to one and let go
  Grip             right click (the usual action)
  Laser            its square grows and turns green on what you can use; the thing gets a green border
  B / A            move forwards / backwards along the laser
  Left stick       move sideways, up, down          (both sticks only react when pushed all the way)
  Right stick      turn, tilt
  Y, tapped        in a cutscene or film: skip it (no other button does, so you can point, move, turn and resize)
  X, tapped        skip a line of speech (not in cutscenes)
  Y / X, held      the world gets bigger / smaller. It stops at life-size (green mark) and at the normal size
                   (blue mark); press again to go on. It is remembered.
  Left menu button save, load, quit the game
  Stick clicks     left: curved or flat room; left, held: smooth pictures or the original pixels; right: recentre
  Right stick, held   the quick menu: skip, save and load, tabletop, movie, normal size, life-size, your own room, pictures, solid or flat things, recentre,
                   and at the bottom a slider that makes the blurred edges around the picture darker, down to black
  Touch            come close to a thing with the controller: the laser goes away, the thing gets its border; the trigger and the grip work as always
  Grab             grip of the hand that does not point: hold and move the room; both grips: turn it, make it bigger or smaller

MOVIE (quick menu)   A screen with depth that stays still, like a film in 3D. Leaning does not change the picture, so there are no gaps behind things
                   and nothing sticks out. B / A: nearer, farther. Y / X: bigger, smaller. It is remembered.

TABLETOP (quick menu)   The room is a small model in front of you, made to be touched. In this mode flat buttons can also be pushed with the
                   controller's tip. It stays where you put it, also in the next rooms.

BARE HANDS (where the headset tracks them: put the controllers down)
  Point and pinch  thumb and index finger: the trigger; hold: the wheel of actions
  Middle finger    thumb and middle finger: the grip (right click)
  Touch            the tip of the index finger. Flat buttons can simply be pushed.
  Grab             pinch with both hands: move, turn, bigger, smaller. Pinch beside the room and move the hand: move it
  Quick menu       turn the left palm to your face and pinch

MOUSE AND KEYBOARD IN THE HEADSET (Windows; no controllers needed)
                   Move the mouse: a pointer appears where you look, also in the menu of games.
  Left button      do it; hold it on a thing: the wheel of actions      Right button     the usual action
  Mouse wheel      nearer, farther (also E / Q)                          Tab, middle button   quick menu
  W A S D          move      Arrow keys   turn and tilt      + / -   bigger, smaller world      Home   start again from here
  Esc / . / F5     skip a scene / skip a line / save, load, quit the game      F3   adjust depths, with the mouse wheel
                   The other keys are those of the desktop version, below. The game's window must be in front: click into it once if the
                   mouse does nothing. Alt+Tab gives the mouse back to Windows. Back to a controller: leave the mouse alone for two
                   seconds, then pull a trigger.

YOUR OWN ROOM (quick menu)   Shows the real room around the game (passthrough). It depends on the headset and on the program that connects it to
                   the PC; where it cannot work the button is grey.

DESKTOP
  Mouse            left: click on the room and on the verbs; right: the usual action
  W A S D          move up, left, down, right
  Arrow keys       turn left / right, tilt up / down (or hold the middle button and move the mouse)
  E / Q, or wheel  move forwards / backwards, towards the pointer
  Home             back to the start position
  Esc / . / F5     skip a scene / skip a line / save, load, quit the game
  F2               smooth pictures or the original pixels (also in the menu of games: "Pictures")
  F6               people and things solid, or flat cut-outs without sides (also in the menu of games: "Things");
                   Blade Runner and Grim Fandango: a clean frame around the picture, or open edges

SAM & MAX has no list of verbs: the picture at the pointer says what a click does.
  VR               row of pictures below the room, or hold the trigger on a thing; grip: next picture
                   The box (last picture) holds what you carry. A press beside the open box closes it.
  Desktop          right mouse button: next picture. Keys 1 walk, 2 look, 3 pick up, 4 talk, 5 use, 6 what you hold, 7 Max,
                   8 open or close the box (or click on it in the corner)

FULL THROTTLE has a badge with four actions: hold the trigger (or the left mouse button) on a thing, move to the fist, the boot, the eyes or
  the mouth, and let go.
  VR               grip: the skull with your things; grip or trigger beside it closes it. Films: tap Y to skip them.
                   Fights and rides: point where to steer or strike, trigger to strike.
  Desktop          right mouse button or 5: the skull. Keys on what the pointer is on: 1 fist, 2 boot, 3 eyes, 4 mouth
  The filmed scenes and the fights are the original films on a big screen; the rooms are 3D.

THE DIG needs no choice of action: a click does what makes sense with the thing or the person.
  VR               trigger: do it; grip, or the picture below the room: your things. Take one and point away from the box: the box closes
                   and the thing stays in your hand. A press beside the box closes it, the grip puts the thing back.
                   Talking: choose a picture from the row; a press beside it ends the talk.
  Desktop          left mouse button: do it; right mouse button or 8: your things

THE CURSE OF MONKEY ISLAND has a coin with three actions: hold the trigger (or the left mouse button) on a thing, move to the hand, the
  skull (look) or the parrot (talk), and let go.
  VR               grip: the chest with your things; grip or trigger beside it closes it. Take a thing and point away from the chest:
                   it closes and the thing stays in your hand. Answers: point at a line and pull the trigger.
  Desktop          right mouse button or 4: the chest. Keys on what the pointer is on: 1 look, 2 hand, 3 talk

LOOM has no verbs and no inventory, only the distaff and its threads: a thing you choose appears beside them, four notes are a draft.
  VR               trigger on a thing: choose it; grip on it: use it (or pull the trigger on its picture beside the distaff).
                   Trigger on a thread of the distaff: play its note. Write down the drafts you hear.
  Desktop          left mouse button: choose; right mouse button: use. Notes: click on the threads, or keys 1 to 8.
                   F9 switches the texts on and off.

THE LAST CRUSADE has the list of verbs, and some fist fights.
  VR               hold the trigger on a thing: wheel of verbs; grip: look at it. To use one thing on another: choose "Use", then point at the
                   second thing and pull the trigger.
                   Fist fights: point at the other one's head, belly or legs. Trigger: punch there; grip: block there. A pull of the
                   trigger behind Indy: a step back. The biplane: hold the trigger and it flies to where you point.
  Desktop          left mouse button: click a verb, then the thing twice; right mouse button: look at it.
                   Fist fights: left mouse button punches, right blocks, at the height you point at; or keys 1 to 9 as on the number pad.
                   The biplane: hold the left mouse button, or keys 1 to 9.
  The 16 colour version asks a question from its printed manual at the start. The answer is in your manual, not in this program.

MANIAC MANSION is also hidden in Day of the Tentacle: its MANIAC folder is found by itself. Choose two kids and START, then play with the list of verbs.
  VR               hold the trigger on a thing: wheel of verbs; grip: what fits the thing (open, close, pick up, read, use ...).
                   "New kid" shows the three names on the panel; choose one.
                   To use one thing on another: choose "Use", then pull the trigger on the first and on the second.
  Desktop          left mouse button: click a verb, then the thing twice; right mouse button: what fits the thing.

KING'S QUEST VI, SPACE QUEST IV and QUEST FOR GLORY 1 have a row of actions: walk, look, use, talk, the thing you hold, your things (the bag). Space Quest IV adds smell and taste, Quest for Glory a menu for running, sneaking and resting, and one for spells once you know some. Its hero needs no name: without a keyboard, click start.
  VR               a pull of the trigger does the action chosen in the row; hold it on a thing for the wheel. Grip: next action.
                   Messages stand in the room as boards; the trigger closes them. In the box of your things choose the hand or the arrow
                   first, then the thing; OK, or a press beside the box, closes it.
  Desktop          left mouse button: do it; right mouse button: next action. Keys 1 walk, 2 look, 4 talk, 5 use, 6 what you hold, 8 your things;
                   Space Quest IV: 3 smell, 7 taste; Quest for Glory: 3 run, sneak, rest, 7 spells
  King's Quest VI: the first and last scenes are films on a big screen.

GOBLIIINS and GOBLIINS 2 have no verbs: a click sends the goblin there, or lets him do what he can do with the thing.
  VR               trigger: do it; grip: the other mouse button (Gobliins 2: your things; again, or a click beside them, closes them).
                   Another goblin: point at him and pull the trigger.
                   Gobliins 2: point at the upper edge of the picture for its row of commands (first picture: save, load).
                   A saved game gets the date and time as its name; pull the trigger to accept it.
  Desktop          left mouse button: do it; right mouse button: the same as the grip
  Gobliiins cannot save: it gives you a word for every level. "Continue" in our menu starts the last level you reached again.
  CDs with several languages: the one of Windows is used, or English. For another one put an empty file called spanish.txt, english.txt,
  french.txt, german.txt or italian.txt into the game's folder.

THE LEGEND OF KYRANDIA has no verbs either: a click does what can be done with the thing, or picks it up. Click again to use, give or drop it.
  VR               trigger: do it. Your things, the amulet and OPTIONS (save, load) are on the panel below the room.
                   A saved game gets the date and time as its name.
  Desktop          left mouse button: do it

GABRIEL KNIGHT has a row of actions: walk, look, ask (a long conversation), talk (a short one), pick up, open or close, use, move, the thing you
  hold, your things, the tape recorder and the settings (save, load).
  VR               a pull of the trigger does the action chosen in the row; hold it on a thing for the wheel. Grip: next action.
                   Conversations are the game's own screen: point at a topic and pull the trigger.
  Desktop          left mouse button: do it; right mouse button: next action; or click in the bar at the top of the game's picture
  The films are the original ones on a big screen; tap Y (Esc) to skip them. The version for DOS has no opening film: INTRO starts the first day.

BENEATH A STEEL SKY has no verbs: one button looks, the other uses.
  VR               trigger: look at it, or walk there; grip: use, take, open, talk, attack. The bag below the room: your things. In it the
                   trigger looks at a thing and the grip takes it into the hand; then point into the room and use it with either one.
                   A press beside the bag closes it. Answers: point at a line and pull the trigger.
  Desktop          left mouse button: look, walk; right mouse button: use, take, talk; your things: key 8, or move the mouse to the upper edge
  The CD holds several languages (the voices are English). The one of Windows is used, or English. For another one put an empty file
  called spanish.txt, english.txt, french.txt, german.txt or italian.txt into the game's folder. The opening film: tap Y (Esc) to skip it.

BLADE RUNNER has no verbs: a click walks, talks, takes or looks, whatever fits. The gun is the other button.
  VR               trigger: do it, or shoot when the gun is drawn; grip: draw the gun or put it away.
                   The small device below the room: the KIA, your computer with the clues, the settings, save and load. Y closes it.
                   Answers: point at a line and pull the trigger. A pull of the trigger twice in a row makes McCoy run.
  Desktop          left mouse button: do it, shoot; right mouse button: gun; KIA: key 8 or Esc; Esc also closes it and skips films
  The game chooses McCoy's answers by itself. To choose them yourself, choose the question mark beside the four faces in the settings of the KIA.
  Its KIA, its photo machine (ESPER) and the films are the original screens, flat and large. The streets and rooms are 3D.

SOUND   Speech comes from whoever is speaking: turn your head or go closer. Best with headphones.
        (The CD version of Monkey Island 1 has no speech.)

The game is saved by itself every minute where it allows it: "Continue" in the menu goes on from the newest position.

THANKS   This stands on the work of the ScummVM team (www.scummvm.org), who have kept these games alive for over twenty years.
         ScummVM runs the games; this program only adds the depth. Please report its problems to us, not to them.

LICENCE  RetroDepth Adventures is free software under the GNU GPL version 3 (LICENSE.txt). It contains ScummVM (www.scummvm.org) and the
         libraries listed in "licenses". Whoever passes the programs on must also offer their source code: github.com/maranone/retrodepth-adventures
         It is powered by ScummVM, but not made or endorsed by the ScummVM team or by the owners of the games.
