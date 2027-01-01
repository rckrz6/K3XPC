# PC SETTINGS in the main menu; GRAPHICS, POST PROCESSING, MOUSE AND KEYBOARD and CONTROLLER in the pause menu's OPTIONS
Code: `runtime/src/port_menu.cpp` (menu), `port_settings.cpp` (values), `gcm.cpp` and `display_sync.cpp` (frame rate), `gpu/state.cpp` `backend_height` (resolution).

This file describes K2XPC's menus. Killzone 3's pages (GUM) are made in port_menu.cpp from `k3_lang` on: PC SETTINGS with DISPLAY, GRAPHICS, MOUSE AND KEYBOARD and CONTROLLER (docs/INPUT_KZ3.md); where a line below says GRAPHICS for the resolution, frame rate, FPS counter, field of view or aspect ratio, that is DISPLAY in Killzone 3 since 26 December 2026.

## The menu
The engine's menus are SVML pages with Lua scripts, packed per language in `LocalCachePS3/lumps/<Language>/CachedJspMainMenu.core` inside `data_ps3.psarc`. The disc is never changed and no game data is shipped:
when the engine opens the archive, `port_menu_overlay` unpacks the 19 packages, adds the entry, the list and a few script functions to the main menu page, and presents them as if they stood behind the end of the archive
(`ArchiveOverlay`: changed table of contents plus appended data). Each edit must match exactly once, otherwise that package stays as it is and the log says so. `KZ_NO_PORT_MENU=1` turns it off.
- Package layout: a table of object sizes, then the objects. A page is {varint size, string}; a string is {FE, u16 length} or {FF, u32 length}; the main menu page is written back in the long form, because with the controls list it is longer than 65,535. Compiled scripts further on are aligned to 4, so the page grows in steps of 16.
- The menu exists twice: in the packages, and as 18 files `Interface/SVO/SVML/<language>/kin/menu/mainmenu.jsp`, from which it comes after the game went online. Both get the additions. The files need a second block each, so the block table grows and what stood behind it moves to the end.
- The pause menu is another page, `kin/menu/campaign/options.jsp`, in `CachedJspIngameSP.core` and in 18 files of its own. GRAPHICS is the fourth entry of its OPTIONS; `gfx_list` and `gfx_functions` write the same rows and scripts for both menus.
- **Some files are in the archive under two spellings** (`Lumps/English/CachedJspIngameSP.core` and `lumps/English/cachedjspingamesp.core`) with the same data; the engine ignores case and takes either. Both entries have to be changed: changing only one, with its block sizes in place, gave the other one broken data and the game's unpacker (SPU elf05) stopped while a mission loaded.
- A package that needs one block more than before gets new places for its block sizes at the end of the table.
- Pages whose script text changed are compiled by the engine from the text.
- The engine caches parts of the archive in `/dev_hdd1/BCES00081/fios`. `fs_cache_dir` keeps a checksum of the additions beside that folder and empties it when they change; otherwise the old menu comes from the cache.

Scripts talk to the port through `ceTrace`, which does nothing in the retail game.

**The graphics page** has one row per entry of `settings` in `port_settings.cpp`, in the style of the game's own button mapping (`ArrowedListbox`): `< 1920X1080 >`. Each value is a list with a single entry whose caption the port changes; left and right never reach the list but
`kbm_menu_side`, which also repeats them while they are held. `PORTD`: was left or right pressed, `PORTG2`: move row 2 that way, `PORTT2`: its text, `PORTR`: the angles of the console again. This dialect of Lua ignores new globals, so the page asks `IsVisible()` of its list instead of keeping a flag.
The controls page (INPUT.md) uses `PORTK5` (row 5 pressed), `PORTV5` (its value as text), `PORTC` (did a value change), `PORTS0.2` and `PORTs` (mouse sensitivity), `PORTW0.2` and `PORTw` (vehicle sensitivity, the second slider; the action rows are numbered after both). Its rows come from `kbm_row_label`.

**The controller page** (CONTROLLER) is another list of the same kind, `listPortPad`, with the rows from `GFX_PAD` on (VIBRATION, INPUT DELAY), and **POST PROCESSING** one more, `listPortPost`, from `GFX_POST` on; `GD` sends
their numbers counted over all lists. The pause menu's OPTIONS had places for six entries (`item0` to `item5`, tags 10 to 15); ours add a seventh, `item6`. An entry without a place stops the page's script.

## MSAA and POST PROCESSING
MSAA (GRAPHICS, below RESOLUTION): ORIGINAL (the console's two samples with its filter), 2X, 4X, 8X (RENDERER.md). OFF was taken out: the lights need both samples, so it was no faster than 2X (`KZ_MSAA=1` still shows it for tests). POST PROCESSING: RESOLUTION (ORIGINAL 640x360, up to the size of the picture), and MOTION BLUR,
DEPTH OF FIELD, BLOOM, LENS REFLECTIONS, FILM GRAIN, COLOR GRADING, VIGNETTE, each ON or OFF (POST.md). All of them take effect at once, also in the pause menu. ORIGINAL and ON are what the game does.
**First launch** (no `port_settings.txt`): ASPECT RATIO AUTO, the size of the screen, FRAME RATE MONITOR (the monitor's refresh), CUTSCENE FRAME RATE UNLOCKED (cut scenes at that rate too; since 19 December 2026, when their crash was fixed), post effects at 1920x1080 (never more than the resolution), MSAA ORIGINAL, every effect ON, BORDERLESS. Settings missing from an older file take these too.

## FPS counter
FPS COUNTER (GRAPHICS, below FRAME RATE): OFF, FPS (frame rate of the last half second and its average frame time), DETAILED (also the 1 % low and the longest frame of the last
3 seconds, and a bar for each of the last frames, newest at the right; the top line is twice the usual frame time, longer frames are red). The times are those of the flips.
`gpu/counter.cpp`: a thread draws the panel four times a second with Direct2D at the size of the window's picture (Bahnschrift Condensed, the menus' dark panel and red bar);
it is laid over the picture top right when the frame is presented (`overlay.frag`, a render pass on the swapchain image), so F9 pictures, KZ_SHOT pictures and the pause
screen do not have it. Runs without a window have no counter. Checked by screen captures in a window: it reads 204 where the flips measured 203.

## Display mode
DISPLAY MODE (first row of DISPLAY in Killzone 3): WINDOWED, BORDERLESS (default: a window over the whole monitor) or FULLSCREEN. In both of the last the window covers the monitor; the swapchain then says
VK_EXT_full_screen_exclusive DISALLOWED (BORDERLESS: Windows composes it, switching away is instant) or ALLOWED (FULLSCREEN: the driver may give the monitor to the game alone). Taking it explicitly
(APPLICATION_CONTROLLED, `vkAcquireFullScreenExclusiveModeEXT`) was refused by NVIDIA's driver 621 with VK_ERROR_INITIALIZATION_FAILED, also with the window at full size and in front; the driver
says it can (`fullScreenExclusiveSupported`, logged). Whether it did in a session is not visible to the game. A change applies at once (`display_mode_changed`). F11 and Alt+Enter switch between a
window and the chosen kind for that run only. `KZ_FULLSCREEN=1` (older start scripts) makes WINDOWED borderless for a run.

## Vibration
VIBRATION (CONTROLLER): OFF keeps the motors of PS4 and XInput controllers still (`cellPadSetActDirect` sends zeros; the game is told it worked), stops them at once when switched off, and the
system setting the game can ask for (0x0156) says off.

## The frame rate
The engine's vertical-blank handler (v1.00: 0x48660) counts 0xEC1134 down from 2 and lets the next frame go at 0. Above 30 fps the counter is set to 1 before each call; at 120 fps the blanks come twice as often. The engine measures
its time step, so its speed stays the same.

CUTSCENE FRAME RATE (below FRAME RATE; `cut_fps` 30 or 1): ORIGINAL keeps cut scenes, and the 2 s after one, at 30 frames a second, as the console ran them; UNLOCKED lets them run at FRAME RATE and
asks first: the console never ran them faster, and one crashed above 30 until its cause was found and fixed (The Cruiser's Landing Bay: STATUS.md, 19 December 2026); the others were not tried at high rates. The question is the game's own popup (`cut_functions` in port_menu.cpp; "PORTX" asks whether it is due, "PORTU" undoes the choice).

FRAME RATE goes 30, 45, 60, 75, 90, 120, MONITOR (the monitor's refresh, e.g. MONITOR 144; `fps 0`), half of it (MONITOR 72 on 144 Hz; `fps -2`) and UNCAPPED (`fps -1`).
45 keeps the engine's own count of two blanks a frame, with blanks at 89.91 Hz (30: two at 59.94); the others let every blank go, at their rate times 1000/1001. UNCAPPED gives a blank 1000 times a second
from a timer that sleeps only (nothing spins), is never matched to the monitor, and shows each image at once (present mode IMMEDIATE: it may tear). With MAILBOX NVIDIA's driver held a window to the
monitor's 144 Hz. Measured at 1440p in Corinth Sands: 45.0, 74.9, 89.9 fps; UNCAPPED 219 to 221 fps windowless and 203 to 205 in a window (borderless and fullscreen), against 206 with the old limit of 240. The refresh is the one of the mode of the
monitor the window is on (`QueryDisplayConfig`, exact: 59.94 is 60000/1001), looked at again when the window moves.
- **A fixed refresh**: the blanks follow the monitor's own (`D3DKMTWaitForVerticalBlankEvent`) when its refresh is the rate or a whole multiple of it (120 on 120 Hz, 60 or 120 on 240 Hz,
  MONITOR 72 on 144 Hz: every second refresh). Each frame is then shown for the same number of refreshes; with a timer, 120 frames on a 144 Hz monitor show every fifth frame twice.
- **A variable refresh** (G-SYNC, FreeSync, Windows' dynamic refresh) shows each frame when it is presented, so even timing of the frames is all that matters: its blanks follow the
  presents and are not followed. It is recognised by the time between blanks: a whole number of periods with a fixed refresh (more than one when the thread missed some), anything with
  a variable one. Checked over 24 blanks when the monitor is opened and over every 256 blanks while they are followed (26 uneven ones: variable). The development machine's 144 Hz monitor
  is variable: 6.8 to 20.8 ms between blanks with the game closed. The log says which (`display: ...`).
- Otherwise a timer without drift, 59.94 Hz for 30 and 60, 119.88 Hz for 120, the mode's refresh for MONITOR. It waits on a high-resolution timer until 0.6 ms before the blank and spins
  only the rest (before: the last 1.6 ms; the thread now uses 0.14 instead of 0.50 Gcycles/s at 120).
- **Below the limit** (and UNCAPPED, or with a timer at the limit) frames are evened out by `pacing.cpp` since 27 December 2026: `docs/STATUS.md`, "Even frames below the limit".
- `KZ_DISPLAY_SYNC=0` keeps to the timer; `KZ_DISPLAY_SYNC=1` follows the main monitor also without a window (measurements; runs with `KZ_NO_WINDOW` keep to the timer otherwise).
  `KZ_PRESENT_LOG=1` logs the time of every flip, present and followed blank (`build/runs/pace.py RUN` counts the refreshes between flips).

## Quit to desktop
QUIT TO DESKTOP is the last entry of the main menu (below CREDITS) and of the pause menu (below OPTIONS). It opens the game's own popup (`popupgeneric.jsp`, "Are you sure you want to close
the game?"); OK calls `ceTrace("PORTQ")`, which asks the game to quit the way closing the window does (`sysutil_request_exit`: the system event 0x0101; the game saves what it saves and
exits). In the pause menu it is `gMenu[5]`; a developer build would put its debug entries there, the retail game has none.

## Field of view
The game's cameras are data (class 0xF61B84): `+68` zoom, `+6C` the horizontal angle of the world, `+70` the one of weapon and arms. The soldier's camera has 80 and 60, a weapon's sights have their own at `+C` of each sight setting (a pistol 70 and 50). `camera_angles` in `kbm.cpp` changes
these numbers for the player's camera and for the sights of the weapon in hand, and the engine goes from one to the other by itself. FIELD OF VIEW, WEAPON FOV and AIMING FOV stand for 80, 60 and 70; everything else changes in proportion. Telescopic sights (less than 40 degrees) keep their power.
The camera copies its angle (`+130`) when a level begins, so that copy is changed as well. The mouse stays exact (measured at 110 degrees: 0.0001 degrees per frame). Cut scenes, mounted guns and vehicles are not changed.

In Killzone 3 cover, melee, mounted and heavy guns, ammo boxes, valves and dying follow the setting too since 29 December 2026 (docs/INPUT_KZ3.md); films and vehicles seen from outside do not.

### Water at a wide view (Killzone 3, issue 20, 29 December 2026)
Above 80 degrees, and in wide pictures, water was missing in strips and blocks, mostly when looking down. (A warning stood beside the slider from 27 to 29 December; it is gone.)
- The water job (wws46) makes each plate of water out of square cells. It begins with cells of 128 m and goes on, 1/sqrt(2) of the size at a time, with those in the view at a depth of less than 25 cells (M+620 / 128; M = 0x15972B0). A step may have 9216 cells (M+632: 16 bytes each, which fills the
  SPU's memory). When there are more, b3d0 takes rows away until it fits, and there is no water there. At 80 degrees the largest step was 88x92; at 95 degrees one of 104x112 lost six strips.
- `kz3_water.cpp` (hook 2134C4, right before the job starts) works out the cells of every step for each plate in view, and when one is too large makes the 25 smaller for that picture, and the 10 cells for the height of the waves (M+820) with it. Views no wider than the console's 80 degrees in 16:9 keep the game's own numbers.
- Checked: 36 jobs each at 110 degrees in 16:9 and in 32:9 with no strip lost (before the fix the job lost strips from 95 to 100 degrees on); the least detail was 8.1 of 25, at 32:9 and 110 looking down. The detail swinging between 11 and 25 with the camera still does not show (`KZ_WATER_SWING`).
- Tests: `KZ_WATER=0` the old way, `KZ_WATER_LOG=1`; `build/watrun.sh TAG` (a sweep with captured jobs), `build/watinst.py` (the job with prints, for tools/spujob), `build/watcuts.sh TAG`, `build/watmodel.py`, `build/waterst.py`. Only the flooded road of Evacuation Orders 4 was seen from inside the water; Six Months On 3 from beside it.

## Aspect ratio (Killzone 3, 26 December 2026)
GRAPHICS > ASPECT RATIO: AUTO (the screen's shape, the default), 16:9, 16:10, 21:9, 32:9, and under it RESOLUTION with the sizes of that shape, as in K2XPC. 16:9: 640x360, 854x480, 960x540, 1280x720, 1600x900, 1920x1080,
2560x1440, 3840x2160. 16:10: 960x600 to 2560x1600. 21:9: 2560x1080, 2880x1200, 3440x1440, 3840x1600. 32:9: 3840x1080, 5120x1440. With AUTO the screen's own size is among them. Until the player chooses, the screen's own size is taken.
- The engine always draws a picture of 1280x720; the renderer makes every surface as much wider and higher as the picture is (`res_x`, `res_y` in `gpu/memory.h`; the same at 16:9).
- `kz3_aspect.cpp`: `sub_00805EC8` tells the shape of the picture. The camera (`397C38`) asks twice, first for the angle from top to bottom, then for the shape; the weapon's view (`811240`) only for the first. A wide picture goes on with
  16:9 for that angle: top to bottom stays, more is seen at the sides. A picture taller than 16:9 shows more above and below. The FOV options keep their meaning. The engine's own answer is multiplied, not replaced (two players' halves have another shape).
- Detail: the camera's scale of the detail distances (`sub_00805EE8`, camera +178, made by `sub_00806398`; the scene's view +7F0) compares its angle from top to bottom with that of a normal picture, for which the engine divides by the shape.
  A wide picture keeps the angle, so scenery became simple at three quarters (21:9) or half (32:9) of the distance: low walls, stairs and rubble were missing. The hook takes that out again; the scale is the same in all shapes now (0.2101 at the checkpoint).
- The HUD works out places in the world with the player's frustum from `sub_0080BD78`, which only the HUD asks (seven callers): it gets a 16:9 one, since its page is 16:9.
- `flat_draw` in `gpu/state.cpp` puts what is drawn flat (HUD, menus, films, loading) on a 16:9 page in the middle; whole layers, post effects, fades and backdrops fill the picture; a film gets black sides. What lies wholly beside the page is
  left out: the game draws a thin green frame just outside the screen round its films (x -1.011..-1.005).
- The visor of the prologue is two models in front of the camera, drawn into a picture of their own (C1300000): the grid of red lines, which also darkens, and the signs. The grid is a third wider than 16:9, so its rim stood in a wide picture; `is_visor_grid`
  (gpu/state.cpp, by its two programs) pulls it as wide or as high as the picture. The signs stay in the middle. `KZ_FLAT_ALL=N` lists every draw of one frame in N; `build/hudshape.sh RUN LEVEL NODE ASPECT SECONDS` takes the pictures.
- Post effects: POST_KZ3.md, "Other shapes". Menu: RESOLUTION is a select of three values that all say the size, a step at a time like the FOV rows, because its list depends on the row above.
- Tests: `KZ_ASPECT` = 0..4 with `KZ_HEIGHT` (alone it means 16:9); `KZ_SCREEN=WxH` pretends a screen; `KZ_FLAT_LOG=1` lists each kind of flat draw and where it was put; `KZ_ASPECT_LOG=1` who asks for the shape and the views made; `rsxreplay --width`;
  `build/same16.sh` compares every surface of four recordings with the renderer before this.

## DISPLAY, SHADOW QUALITY and LEVEL OF DETAIL (Killzone 3, 26 December 2026)
- DISPLAY (`k3_disp` in port_menu.cpp): DISPLAY MODE (`build/modetest.sh` tries all three), ASPECT RATIO, RESOLUTION, FRAME RATE, CUTSCENE FRAME RATE, FPS COUNTER, HDR, HDR BRIGHTNESS, HDR HIGHLIGHTS (docs/HDR.md), the three FOV bars, SET FOV TO DEFAULT. The page takes the place of the unused developer page `multiplayer/cheats.gum`. GRAPHICS keeps SHADOW QUALITY, LEVEL OF DETAIL, POST PROCESS RESOLUTION (since 27 December; POST_KZ3.md; a select of three values like RESOLUTION, because its list ends at the picture's height) and the post effects.
- SHADOW QUALITY (`shadows`, 0 = AUTO): AUTO (grows with the resolution, as before; the number shown is its size), 1024 (ORIGINAL), 2048, 3072, 4096. RENDERER.md, "Shadow maps of their own size".
- LEVEL OF DETAIL (`lod`): 50 to 300 %, 100% (ORIGINAL). A scene or light view (made in 812D68) has two numbers: +7F0 times the distance chooses the model, and an object is not drawn any more when that passes its last distance times +7F4. Above 100 % only +7F0 shrinks (hook on 00805EE8, return address 812FE4): finer models, and objects seen from farther. Below 100 % both grow (hook on 00812D68): coarser models, nothing goes away. With +7F0 alone, 50 and 60 % made walls that give cover vanish at the user's checkpoint. The streaming cameras (4E37D8, 4E3B30) keep the console's number, so loading is unchanged.
- Test runs: `KZ_SHADOWS`, `KZ_LOD` (such a run does not save the settings). Live rows (`gfx/ROW/STEPS`): 10 FIELD OF VIEW, 11 WEAPON FOV, 12 AIMING FOV, 13 SHADOW QUALITY, 14 LEVEL OF DETAIL.
- Cost at the user's checkpoint, value and 100 % by turns in the same battle (`build/optsweep.sh`; 100 % against itself differs by up to 5 % there, the first value looks too slow), 720p: 50 % no measurable difference, 200 % -12 %, 300 % -20 % (197 fps). Shadows at 2160p: 1024 and 2048 within that error, 4096 -5.5 % (171 fps, GPU +0.31 ms). Defaults, old build against new: 720p 305 / 305, 1440p 296 / 296, 2160p 214 / 215 fps.
- Pictures: `build/lodbattle.sh TAG "50 300"` (the battle), `build/lodstill.sh` (a section's first view).

## AIM ASSIST and CUSTOM CONTROLS (Killzone 3, 26 December 2026)
AIM ASSIST is on MOUSE AND KEYBOARD, CUSTOM CONTROLS and its rows on CONTROLLER; both are OFF on a first start. What they do and how they were tested: `docs/INPUT_KZ3.md`. The rows are `k3_pad` (port_menu.cpp, script
Aiming always goes with the zoom since 30 December 2026, the row SCALE AIM WITH ZOOM of 1.2.1 is gone: INPUT_KZ3.md.
word `PORTw`), written in 20 languages. A bar shows its value again only when it is told to (`sliders_moved`), which every step of a row does. While a button is waited for, the pointer and the wheel rest; any key cancels.

## Trophies (Killzone 3, 27 December 2026)
TROPHIES in the main menu, below PC SETTINGS: ALL TROPHIES (icon, grey until completed; name, what it asks for, grade, day completed; "TROPHIES n / total") and TROPHY OPTIONS (switch TROPHIES, ON at first).
The three pages take the place of GUM/PREVIEW's COVERSCREEN, PLAYFOOTAGE and TROPHYCHECK, which the full game never opens. A list 997 wide marks the page: `kz3_cursor.cpp` reads where its rows
stand (list's rectangle + the row's offset at +20; a row's own rectangle is stale once it has scrolled out of sight) and `gpu/trophies.cpp` lays the icons over them. Text boxes are 10 taller than their lines:
the engine scrolls and fades a text that is taller than its box. The pop-up stands top right, below the FPS counter and a match's score, 5 s each, one after the other; with HDR too.

## Stereoscopic 3D (Killzone 3, 29 December 2026)
The game's own 3D, OFF by default: main menu > OPTIONS > SET UP 3D TV, with our row 3D FORMAT (SIDE BY SIDE, TOP AND BOTTOM). Always 16:9. docs/STEREO3D.md.

## CHEATS (Killzone 3, 29 December 2026)
The last entry of PC SETTINGS, as in Killzone 2 (`cheats.cpp`, whose head says which question of the engine each answers): INFINITE AMMO (OFF, WITH RELOADING, NO RELOADING), INFINITE GRENADES, GOD MODE (OFF, WITH HIT EFFECTS, NO HIT EFFECTS),
CROSSHAIR ON ELITE; in the main menu also UNLOCK ALL LEVELS and UNLOCK ELITE DIFFICULTY. All OFF at first, 20 languages, at once in play. In port_settings.txt: `cheat_ammo` 0 to 2, `cheat_grenades`, `cheat_god` 0 to 2, `cheat_crosshair`, `cheat_levels`,
`cheat_elite`. The page stands in place of COMMON/DEBUGLOADINGHINTS, which nothing opens. The two unlocks are played in a campaign of their own, `<save>-CHEATS`, a copy of the player's at first; the player's own save is not written meanwhile.
Trophies count with cheats on, as in Killzone 2.
- Checked in play: rifle, a heavy gun off its mount (300 rounds stay), grenades with none left, both god modes with grenades at one's own feet (blood and shake with the one, a still and clean picture with the other), the HAMR under its gun, a fall
  into the sea (deadly as ever), Elite with and without crosshair, all nine chapters and Elite in the menus and gone again, a start without a save, the pause menu, all 20 languages. The player's PROFILE.DAT stayed the same to the byte.
- **Not tried**: being grabbed or knifed, fire, C4 and other placed things, exoskeleton and ice saw, split screen, BOTZONE.
- Tests: `KZ_CHEAT_LOG=1`; `build/cheatrun.sh`, `cheatshoot.sh`, `cheathit.sh`, `shake.py`, `pausecheat.sh`, `empties.sh`, `fall.sh`, `langcheat.sh`.

NO REVIVES and NO AMMO BOXES (30 December 2026, issue 41, campaign only, `cheat_no_revive`, `cheat_no_ammo_boxes`, OFF at first): the first clears CanBeMortallyWounded (+3B0) in the player's soldier data, so a death goes to the checkpoint at once, and puts it back when switched off;
the second answers for every place named Action_ReplenishAmmo (361A54, through the object's table) that it cannot be used, so there is no prompt either. Tried: single player on and off, split screen (one dies, both go back to the checkpoint). Tests: `build/cheatrun.sh`, `build/boxtry.sh`, `KZ_TEST_FRAIL=N`.

## LEFT and RIGHT STICK DEADZONE (Killzone 3, 29 December 2026)
On CONTROLLER, below VIBRATION, for every controller, with CUSTOM CONTROLS or without (`left_deadzone`, `right_deadzone`, 0 = the game's own; `stick_zone.h`). **The game's own is 13 %** (.1333), not the 29 % that stand beside it: those are for a Sixaxis,
and this port says that every controller has the DualShock 3's sticks (`build/padobj.py` reads which one is used). Measured with `build/zone.sh`: a push of 10 % turns nothing at ORIGINAL and 1.6 degrees a second at 6 %; at 25 % one of 20 % does nothing.
A full push stays full. Not tried with a real controller. `tests/pad/run.sh` checks every place of a stick.

## SATURATION (Killzone 3, 29 December 2026)
As in K2XPC: on DISPLAY below FPS COUNTER (`saturation`), 0 to 200 % on a slider in steps of 5; 100 % (ORIGINAL) is the game's own picture and the default. It works at once on everything the game shows, menus, films and loading screens too; the FPS counter and trophies are drawn on top, unchanged.
At 100 % the frame is copied to the screen as before, no extra work. At any other value `hdr_present` (gpu/hdr.cpp) has it drawn with `glsl/saturation.frag` in the place of that copy (`coloured` in vk.cpp), once for each eye in 3D: the brightness (BT.709) stays, the distance from grey is multiplied; a colour the screen cannot show is taken only as far as it goes. With HDR glsl/hdr.frag does the same.
Tests: `KZ_SATURATION=50,100,..` (one after the other, a frame each); `build/satshot.sh` compares what went to the screen itself with the formula (`PAUSE=1`: a still picture). `KZ_SHOT` pictures are taken before the effect and do not show it.

## Settings
`userdata/port_settings.txt`: `aspect` 0 (AUTO), 1 (16:9), 2 (16:10), 3 (21:9), 4 (32:9); `resolution` the lines of the picture, 0 until the player chooses; `msaa` 0 (ORIGINAL), 2, 4, 8; `post_process_resolution` 0 (ORIGINAL, until the player chooses), 720, 1080, 1440, 2160 (Killzone 2: `post_resolution`, 1080 until the player chooses); `motion_blur`, `depth_of_field`, `bloom`, `lens_reflections`, `film_grain`, `color_grading`, `vignette` 1 or 0; `fps` also 45, 75, 90, -1 (UNCAPPED); `counter` 0, 1 (FPS), 2 (DETAILED); `display` 0 (window), 1 (borderless, the default), 2 (fullscreen); `vibration` 1 or 0; `resolution` 720, 900, 1080 (until the player chooses), 1440, 2160; `fps` 30, 60 (until the player chooses), 120, 0 (MONITOR), -2 (half of it); `fov` 60..110 (80); `weapon_fov` 40..90 (60); `aim_fov` 40..100 (70). `KZ_HEIGHT` and `KZ_FPS` override for one run, and such a run does not change the file.
On a Steam Deck the first start differs in one thing: POST PROCESS RESOLUTION is ORIGINAL (640x360) there and does not follow the picture (`original_first` in `port_settings.cpp`; STEAMDECK.md, "The graphics chip"). It can be raised as everywhere.
For tests the live word `gfx/ROW/STEPS` moves a row, counted from 0. `give/NAME` stops the game when the section does not have that weapon.

## TRIGGER THRESHOLD (Killzone 3)

PC SETTINGS > CONTROLLER: both L2 and R2 activate at the selected percentage of analog travel (8–60%, default 15%, one-percent steps). The menu labels 15% DEFAULT and 60% ORIGINAL (approximate stock activation, with hysteresis still enabled). The setting is saved as `trigger_threshold` in the port settings file.
Release is below activation by 25% of the selected threshold, rounded to whole percentage points and limited to 2–5 points; at 15% the release threshold is 11%. This avoids repeated changes near activation without adding a time delay.
The stock engine pressure threshold is 150/255; its standard L2/R2 entries are lowered to 13/255, below the minimum host release point. Actual analog pressure is passed while active and zero otherwise, with matching digital bits. Native PlayStation, XInput and Linux controller reads share the gate. Mouse and keyboard gameplay is unchanged.
