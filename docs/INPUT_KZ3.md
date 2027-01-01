# Controllers, keyboard and mouse in Killzone 3 (K3XPC)

## Keyboard and mouse (21 December 2026)
Ported from K2XPC's latest sources (21 December 2026, read only). kbm.cpp: Windows raw input, key names, settings (`userdata/controls.txt`), the pointer's picture, test scripts. kbm_state.h: what the
files share. kz3_input.cpp: play. kz3_cursor.cpp: the pointer in menus. kz3_prompts.cpp: pictures and names of keys. The hooks are listed in tools/ppurecomp/hooks.txt, each with its purpose.

- **Keys**: K2XPC's, without SWITCH GRENADE, the knife and the explosives, which Killzone 3 does not have. Nothing passes through a controller: the engine's questions "is this action down, pressed, let go"
  (4DD798, 4DE160, 4DE268, 4DE36C, ..) are answered per action (the 84 of table EA72BC, `fn_act`). FIRE also is the second kind of fire where the player's layout has both on one button (R1, as at first).
- **Q (SWITCH WEAPON)**: a tap (under 180 ms) is the next weapon. Held, the game's own weapon display stays open (854690 visible, 854D94 wants to be seen; element +238 state, +234 seconds left), the mouse
  stops turning the view, a flick left, down or right (70 counts) or the wheel marks a weapon, and letting go takes it: the engine is told that the d-pad is held that way (695D30). 1, 2, 3 work too.
- **Looking**: a count is .005 degrees times MOUSE SENSITIVITY (times AIM SENSITIVITY while aiming), whatever the frame rate, no curve, no pull towards targets. Measured: 609 counts at 10.0 = 30.44 degrees.
  The game's logic runs at 30 Hz (tick .0333 s). Between ticks the player's soldier is drawn turned by what the mouse did meanwhile (376E9C, his two matrices about the eye); the camera and the arms hang on
  his skeleton (5D1030) and follow, so the view moves in the very next frame.
- **AIM SENSITIVITY** counts while the weapon's sights in use are not the first (none), as in K2XPC: the engine's own test, the weapon in hand (61F8F8) asked at its +384 (its +1D8 is the number of the sights).
- **Aiming goes with the zoom, always** (30 December 2026, the user's decision, as in K2XPC; in 1.2.1 it was the switch SCALE AIM WITH ZOOM, OFF at first and for the mouse only). The mouse, and the right stick while CUSTOM CONTROLS is on, are multiplied by tan(half the angle seen now) / tan(half the angle from the hip), so what the mouse points at
  moves across the screen as far as from the hip at every magnification, on the way to the sights and back too. `zoom_factor` (kz3_input.cpp) reads the angle the picture is drawn with: the soldier's player (virtual 0x130, table F397C0) +80, there +10 the camera's view (table F34000) {+64 degrees from top to bottom, +68 shape}, filled by 397C38.
  - AIM SENSITIVITY comes on top, 100 % at first: the same feel as from the hip. Saved as `aim_scaled_sensitivity`; `aim_sensitivity` and `aim_scaled` of older files are ignored.
  - The stick (`stick_zooms`, only with CUSTOM CONTROLS; without them it stays as the game has it, .45 of the hip's speed on the test gun): the sights' own curve (4DDA48) and their own number in the aim help (+4C; 790B88, 790BE0, `weapon_factor`) give way to those from the hip, then the zoom's factor counts. Split screen: for each player's own controller.
  - Measured with the stick, share of the hip's speed (the picture's in brackets): .442 (.434), .329 (.328) at FOV 110, LMG .639 (.649), Marksman's scope .2405 (.2409), second player in split screen .466 (.465). A test's controller.txt needs `custom 1` and `layout 0`.
  - Stick tests: `build/stickzoom.sh`, `build/coopzoom.sh` (player 2), `build/botlive.sh` with `build/yawspeed.py`. `build/adsthree.sh` still sets the old switch.
  - In split screen the engine makes another angle of the camera's, so there "from the hip" is what was seen last while the player did not aim and the view stood still.
  - Measured, degrees a count at 10.0: hip .05; sights that enlarge 2 times .4338 of that (tan 20 / tan 40), a scope of 3.5 times .241; 60 and 120 fps, FOV 80 and 110, 16:10, 21:9, 32:9, split screen, BOTZONE. The rest, up to .07 degrees over a second, is the weapon's breathing (it is there with the mouse at rest).
  - Not scaled: the zoom of mounted guns and vehicles (VEHICLE SENSITIVITY). Not tried: weapons whose scope has several steps.
  - Tests: `build/adsmeasure.sh`, `build/adsthree.sh`, `build/adscoop.sh`, `build/adsbot.sh` (Marksman), `build/adsticks.py RUN` (every tick against the factor), `KZ_ZOOM_LOG=1`.
  Measured at 10.0: .050 degrees a count from the hip, .025 aiming at 50 %. (The first build of 21 December, 14:09, read a wrong flag, so the slider did nothing.)
- **AIM, SPRINT, CROUCH**: HOLD or TOGGLE. Aiming and crouching use the game's own switches (profile +26C, +274), set only while the soldier is updated, so the player's own controller options stay.
- **AIM ASSIST** (26 December 2026, `aim_assist` in controls.txt, OFF on a first start; row on MOUSE AND KEYBOARD). Controllers always keep the game's. OFF takes the help from **carried weapons that do not
  lock on** and from nothing else: the shot bent to a target (8EDAC0 answers "no target" and 6CF580 "no lead", only while the soldier's aim 69E348 is worked out). Kept whole: weapons that lock on (class
  F5E2D0, or an ejector with homing; `locks_on`), mounted guns (5F8638), vehicles (642B84, 6447CC) and the exoskeleton (7890F8). In Killzone 2 an option that covered those made a gunship section unplayable.
  Measured with OFF and ON (`KZ_AIM_LOG=1`, `KZ_AIM_ASSIST=1` = ON): the soldier finds as many targets either way (The Reckoning 161 and 180, BOTZONE 12 and 14), with OFF nothing asks for the bend; the
  fighter's gun (Interception) locks with OFF (76 of 574 looks); the WASP is told as a weapon that locks. **Not seen**: a WASP rocket flying to its target, the HAMR and the exoskeleton with an enemy in reach.
- **Vehicles**: VEHICLE SENSITIVITY; mounted guns 5F7970 (the dropship's minigun, the fighter of Fleet Battle: 182 counts at 10.0 = 9.10 degrees), exoskeleton 7881B0, the camera behind a vehicle 5AB570, land
  vehicles 642430 and 6431C0. Guns multiply by a factor of their own (790B88, 790BE0), which is 1 while the mouse turns them. The ice saw (6445E0) has no aiming, only steering: A and D, and the mouse as well.
  Jetpack: F climbs (its own row, JETPACK), Space bursts, Shift only sprints. Tried: minigun, fighter, ice saw, jetpack. The HAMR (Pyrrhus 1): left mouse machine gun, right mouse cannon, VEHICLE ZOOM (middle mouse) zooms. Not tried: other tank-like vehicles, valves and charges with the mouse. Not done: the view between ticks of a mounted
  gun (it follows up to 1/30 s later); the exoskeleton has it, below.
- **The mouse in the exoskeleton** (30 December 2026; K2XPC's issue 177, found and first patched there by 3941701; the engine differs, so this is our own). A count is now the same angle whichever way and however quickly, at once.
  - Before, measured on Pyrrhus 3 (3-3) at VEHICLE SENSITIVITY 10: a flick of 114 degrees turned 67, a turn of 180 degrees a second had the view up to 25 degrees behind the hand, and the guns up to 37 beside the body.
  - Why: the legs (783418 > 782E08, 15 ticks a second) take a new turning speed by at most data+244 = 100 degrees a second per tick; the guns swing (63B348 gives the limits) at 180; and the upper part, cockpit, arms and eye, is posed
    before the legs turn, so it stands one tick's turn behind them (measured: exactly that, whatever the guns aim at).
  - Now, only while the mouse turns it: `exo_legs` gives the legs the speed asked for and takes the guns' aim points (exo+17C, +188) along with the turn, `exo_limits` lifts the guns' limits, and in `HOOK(00376E9C)` the exoskeleton, the player in it and its two
    guns are drawn at the newest heading plus what the mouse did since, up and down about the eye and no further than its limits (+864 upper, +872 lower). Both functions are called only through tables, so no rebuild of the game.
  - After: 99.9 of 100 degrees at the moment the hand stops, at most 1.6 beside it in a turn of 180 degrees a second (the machine's own lean), guns 0.5; unevenness from picture to picture 1.3 to 0.03 degrees. The same at 30 and 120 fps, and zoomed in.
    A controller: as on the console (its slow start and trailing guns seen in the log). Hands and cockpit while walking: as in 1.2.2, compared by pictures.
  - **VEHICLE VERTICAL** (`vehicle_vertical`, 10 to 200 %, 70 at first, as in K2XPC): up and down beside sideways, in the exoskeleton and the camera behind a vehicle. Mounted guns keep the same both ways.
  - Not seen: the camera behind a vehicle (5AB570) in play, no section uses it for the player; the exoskeleton in split screen; getting out of it.
- **JETPACK has its own key** (27 December 2026, the user's wish; `A_JET`, "jetpack" in controls.txt, F at first). Until then the climb (action 69) was on SPRINT, so Shift did both. F is the flashlight on foot and LEAVE VEHICLE too, so a row now
  says where its key counts (`ActInfo::where`: on foot, in a vehicle, with the jetpack) and only another row of the same place loses it. The engine asks for 69 at 69C3A0 in every tick in which the weapon in hand is the jetpack, and there alone
  (7C980C asks for all 84 actions in a loop, so the place counts, not the number). For 300 ms after that the key is the jetpack's alone; JUMP (the burst) and PAUSE are let through. The game's two hints (JetpackClimb, JetpackBoost) follow by themselves. A controller keeps L1.
  Measured in Icy Incursion 3 (`build/section.sh 5 3`): F alone 11.2 to 17.2 m, Shift alone stays at 11.25, W + Shift 8 m/s, F + W + Space 6 to 15 m/s; F reaches neither the flashlight nor LEAVE VEHICLE there, on foot (5-5) nothing is held back.
  The page in German, Portuguese and Chinese: `build/keypage.sh`. **Not tried**: split screen with the jetpack, a jetpack in BOTZONE.
- **Films**: Enter, Space or Esc pauses a film, "[ENTER] SKIP [ESC] RESUME" shows, Enter skips, Esc goes on. The pages LOADING.GUM and MOVIEMENU.GUM say how things stand (`k3_film`, ceTrace "PORTf0..3"). In a
  real-time cut scene Enter is the game's SkipSequence (action 28).
- **The pointer in menus**: a page is a tree of elements with layouts (rectangles on 1280x720); see the head of kz3_cursor.cpp. The layouts are kept by the object behind view+8 (+34 count, +38 list). The first build
  read them behind the end of the view, where that object lies only by luck: in 8 of 18 pauses the pointer was dead. Clicks made in play do not count when a menu opens (`kz3_last_play`). `tools/kz3/pointer_check.py`. The entry under it gets the focus by the function behind the pages' SetFocus
  (10ED9C), a click is X, on a row of values its left half goes back and its right half forward, the wheel is up and down, the right button is back, and the legend at the bottom can be clicked. Greyed entries and
  those half out of their list are passed over.
- **Wheel and pointer in a scrolled list** (23 December 2026): two things pulled at the list. (1) After a notch of the wheel, any shake of the mouse gave the focus back to the row under the pointer; now the pointer keeps out until it has
  moved 14 units and 200 ms have passed. A click always counts. (2) The engine (0x13A468) works out the scrolling from the focused row alone, "far enough from the top for it to fit", so pointing at any row of a scrolled list slid the list away.
  Once the mouse has chosen in a list, by pointing or by the wheel, the list moves only as far as the focused row needs, for the keys too. A list only used with keys or a controller scrolls as on the PS3.
- **Questions ("Are you sure?")** (23 December 2026): the answers are not elements of the page. One element (class F25968, a child of the page's root) shows whatever question is asked, and only its layout (F27140) knows the rows: +160 count, +164 the rows, each
  with +A0 "chosen" and its rectangle at +B0. The pointer chooses with the menu's own up and down; a click is passed on once the game shows that answer as chosen. The page behind gets nothing meanwhile. Right button: cancel.
- **The spawn point before a life in a match** (27 December 2026): CAREER SELECTION's row SPAWNPOINT is an element of its own (class F80EC8, a select whose values are the points), which the pointer did not know. Pointing at it gives it the focus, and the map beside it
  shows then. A point of the map under the pointer (within 24 units; the place comes from the engine's own 8281D8) is chosen, a click on it spawns, and so does a click on "PRESS .. TO SPAWN". A row with a single value does nothing on a click there (X would spawn).
  Guerrilla Warfare has no points at all (0 values, the row says SPAWN): there a click on the row or on the map spawns (29 December 2026, issue 12). `build/spawnpage.sh RUN MODE MAP "WORDS WAIT" ..` plays that page.
  On "PRESS .. TO RESPAWN", while the camera looks at the dead player, the key for jumping goes on, as the text says, and Enter too. `build/warspawn.sh`, `build/spacetest.sh`; KZ_SPAWN_LOG=1 logs the points' places.
- **Arrows of a row of values** (23 December 2026): the arrow back stands about 11 left of the value. The port took the value's box to be 250 wide at most, so on GRAPHICS (box from 550) and on the game's own pages (BOTZONE: from 410) a click on that arrow
  went forward. Now the place comes from the row's layout (`value_way`; +11C, its last part is the value). At the first value the whole box goes forward, a row of two values changes over wherever it is clicked. `build/seldump.py` lists the rows' layouts.
- **PC SETTINGS > MOUSE AND KEYBOARD**: main menu and pause menu, one page (it takes the place of COMMON/DEBUGOPTIONS.GUM, which only opens with cheats): three sensitivities with bars that can be dragged,
  INVERT MOUSE, the three switches, 29 keys (accept, then press the key; Delete: none; Esc: as it was), SET TO DEFAULT. Words come by script in the 20 languages (port_menu.cpp, `k3_keys`).
- **Pictures**: key caps in the style of Killzone 3's own buttons (black, small corners, thin edge, light at the top, Bahnschrift, which is DIN like the game's). Killzone 3's sheet has no empty part, so the copy the
  renderer shows has 704 rows instead of 512 with the caps below (icons.h `ICON_ROWS`; texture coordinates are scaled in state.cpp). The Xbox buttons are drawn the same way at the places of the game's own.
- **Title screen**: "Press ENTER to start" with the keyboard, "Press MENU to start" with an Xbox controller (the user's wish, 27 December 2026; START from 22 December until then), the game's own "Press Start" with a PS4 or PS5 one.
  Other languages keep their own sentence with ENTER or MENU in it. It follows the device while the screen stands (`k3_title`, PORTE; the log says `start screen: ..`).
- **Another device while a page is open** (22 December 2026): the engine lays a text out once and keeps it, so a page that came up with a controller kept its [A] [B], or a PS4 controller's pictures, when the keyboard took over,
  and the other way round. Now each text with buttons remembers the device it was laid out for (0x12F468 while 0x128858 runs). Its turn in the frame (0x12FBD0) lays it out again when another is used: builder +4 "read the string again",
  layout +1B0 "second pass". The legend (0x129900) places its entries by their widths only when its element says so (+178), so that is set one frame later. The string stays, so the decoding effect does not run again.
  Tests: `build/swall.sh OUT.png` (Xbox, keyboard, PS4, at once), `build/swtest.sh RUN pad keys` (`SW_BEFORE="down ok"` for another page), `build/titletest.sh RUN keys pad`, `build/langset.sh RUN GERMAN`; `KZ_PROMPTS=pad=ps` takes any controller for a PS4 one.
- **Tests**: `build/langs.sh LANGUAGE ..` (the page in a language), `build/langs_multi.sh GERMAN RUSSIAN ..` (PC SETTINGS, GRAPHICS, CONTROLLER in several at once), `build/startmenu.sh RUN`, `build/fastlevel.sh RUN`, `build/section.sh LEVEL NODE` (any section of the campaign, through a page of our own given with KZ_GUM_TEST), `build/kword.sh "WORDS" HOLD`,
  `build/startkeys.sh RUN` (keyboard alone), `tools/kz3/switches.py` (HOLD and TOGGLE, degrees per count), `tools/kz3/dragtest.py` (a slider), `tools/kz3/camyaw.py`, `build/eye.sh`. KZ_KBM_LOG, KZ_CAM_LOG, KZ_PROMPT_LOG.

## Done (20 December 2026, phase 2)
- **Controllers**: PS4, PS5 and Xbox controllers drive the game through the device layer as in K2XPC, unchanged (input.cpp, ds4.cpp). Seen: the user's PS4
  controller found ("controllers: 1 (1 PS4)"); the game's "Motion Sensor Function" (profile +0xB6) is on by default (read in a running game).
- **CUSTOM CONTROLS** (26 December 2026; `pad_map.cpp`, file `controller.txt`, OFF on a first start; page CONTROLLER). K2XPC's: a button for each action, AIM / SPRINT / CROUCH hold or toggle, four sensitivities,
  look inverted in X and Y, sticks swapped, five presets and MODERN, ACTIONS PER BUTTON (ONE, SEVERAL), COPY THE GAME'S CONTROLS. Not taken over, at the user's wish: gyro, stick acceleration, input delay.
  Everything goes through the engine's own two questions, "which button is action N" (4D40B8) and "which axis" (4DD344), for player 0 and not for the game's own page of layouts, so foot, guns, vehicles, exoskeleton
  and prompts follow by themselves. Look speed and inversion: 4DDA48. A row holds every action that has to stay together: SHOW OBJECTIVES is 75 **and 77** (77, the Move's calibration, starts a clock when it is
  pressed, and 75 opens the page only while that runs: with 75 alone on another button the page never opened). A mounted gun asks for the zoom on foot (2); within 300 ms of its other questions that means 68.
  Fixed: valves and charges (L1, R1), START, driving, the weapon display's directions. Prompts and the tab on the grenades show the new button.
  Tests: `bash tests/pad/run.sh` (57,783 checks of the map), `build/padfour.sh LEVEL NODE` (five sets of controls at once: each button, both sticks, sprint, crouch, aim), `build/padcar.sh` (guns and vehicles),
  `build/objtest.sh`, `build/pausepad.sh` (bound from the pause menu), `build/dragpad.sh`, `PADPAGE=1 build/langs_multi.sh GERMAN ..`; `KZ_PAD_CHECK=1` logs every action the engine hears ("pad act") and compares
  each answer with the engine's own: a copied layout differs in none of 58,852. Tried in play: foot, fighter, minigun, HAMR, ice saw. **Not tried**: exoskeleton and jetpack rows, a real controller.
- **MODERN and buttons with several actions** (27 December 2026, K2XPC's newest rules; `pad_share.h`, `share_tick` and `share_answer` in `kz3_input.cpp`). MODERN has USE on SQUARE with reload and pick up (it was on L1, a grip of the valves), and loading it
  sets ACTIONS PER BUTTON to SEVERAL. Which action a press means: something to use in reach (soldier +290 count, +294 list; the thing's data +58 names its action) takes the press alone; a weapon to pick up (+2A8) takes holding, a short press does the rest;
  at a gun, valve, charge or in a vehicle the way out goes by a press, or by holding 0.45 s if the button also does something there (a gun that must be reloaded, driving), or moves to circle if that something is held (grips, triggers).
  Unlike in Killzone 2 crouching does not count at a gun: guns here take the wish (control word +264, bit 0x20) and never act on it (state +904 stays 0; the bit's readers are soldiers on foot), so with USE and CROUCH on one button a single press gets off.
  Tried in play with a scripted controller: weapons on the ground (9-1), machine gun (4-5), valve (2-3, five times on and off), charge (5-4), firing in the exoskeleton (3-3) and the minigun (3-1); prompts show the new button. The game's own layout copied: 142,046 and 139,390 answers, none different.
  Whether a mounted gun has a magazine is read in the gun's own update (5F6BB4: +20 of the controller is the GUN, its weapons at +2BC and +2C8). Up to 1.0.3 those were read from the soldier who had walked last, where other things stand:
  a crash with CUSTOM CONTROLS and a controller at a gun or in a vehicle (K3XPC's issue 13, `kz3_input.cpp`, "guest read of unmapped address" with lr 004DC5B0). Test: `build/twosec.sh RUN "2 5" "3 3" build/runs/c13.txt`.
  Not reached in play: a mounted gun with a magazine (those of Pyrrhus Evac are endless), getting out of a vehicle or an exoskeleton. A real controller was not used.
  Test aids: `KZ_LUA_LIVE=FILE` runs a line of script inside the level (`build/lua.py`), "PUT x y z" in it places the player; `build/live.sh`, `build/try.py`, `build/around.py` (from where a thing can be used), `build/usables.py` and `build/usesurvey.sh` (what lies where in each section), `KZ_SHARE_LOG=1`.
- **Valves and charges**: as in K2XPC, with nothing to add: PS4/PS5 controllers turn them with their motion sensors; an Xbox controller with LB and RB held
  and the left stick (`pad_tilt`, input.cpp), which Killzone 3 reads as a turned controller (its grab takes L1 or R1). Not yet tried at a valve or a charge.
- **Keyboard in play**: `in_game()` (kbm.cpp) uses Killzone 3's own test of who has the controller (the input owner [0x15FCF80+0x774], or +0x770 when that is 0
  or +0x850 is set, against the game's [0x141C030]; the joystick update 0x4DC190 clears the joystick otherwise). In play the keyboard's menu keys no longer press
  controller buttons; in menus they still do. Checked: owner GAME in play, a menu with the pause menu open; Enter in play left the game in play.
  `tools/kz3/watch.py` shows both in a running game. kbm_init's Killzone 2 table writes and KZ_TEST_UNLOCK are behind `KZ_GAME == 2`; Killzone 3 does not
  hold the mouse in the window during play (the mouse does not play yet).
- **Xbox prompts** (runtime/src/kz3_prompts.cpp, hooks 5B0DF4, 12F468, 82B424, 82B644):
  - the button sheet: Killzone 3's is the same picture as Killzone 2's (1024x512 DXT5, the buttons at the same places: its 27 records and the decoded picture),
    so K2XPC's Xbox buttons are drawn over it (Y B A X, LB RB and greyed, LT RT, VIEW MENU, the sticks L R LS RS, the grenade tab, the two "turn the controller"
    pictures). Its texture object: {+8 width, +0xA height, 16 bits each; +0x20 address; +0x24 size}. Seen: "VIEW Review objectives" in the first level.
  - menus: `<icon name=..>` becomes [A] [B] [Y] [X] [LB] [RB] [LT] [RT] [LS] [RS] [MENU] [VIEW]; the d-pad, sticks and logos keep the game's pictures.
    Seen: the pause menu's "[A] SELECT [B] CLOSE".
  - hints: the five that speak of turning the wireless controller are exchanged (port_text.cpp `hint_for_kz3`), in all 20 languages; {LS} is the left
    stick's picture ([ICON group=axisfunction id=MoveX]) because the rotating pictures (default 1, 2) are not on the sheet. `tests/text/run_kz3.sh`: 198 hint
    texts of the player's archive, 133 exchanges, 0 wrong (every language has all five, no Move hint is touched).
  - **On the Steam Deck** its own controls get their own names: L1 R1 L2 R2 L3 R3, VIEW, MENU, grey A B X Y (`pad_deck_prompts()`: kind 5 of `xinput_kind()`, the pad with 28DE:1205); any other controller connected to the Deck gets what it gets on Windows. `KZ_PROMPTS=deck` for tests.
  - PS4/PS5 controllers keep the game's pictures and words. `KZ_PROMPTS=xbox|ps`, `KZ_HINT_LOG=1`, `KZ_HINT_TEST=..`, `KZ_PROMPT_LOG=1` (the sheet and its records),
    `KZ_ICONS_OUT=file` (the sheet with the Xbox buttons, 4096x2048 BGRA).
- **Languages**: port_text.cpp has Killzone 3's 20 (added English UK, Latin American Spanish, Brazilian Portuguese, Turkish to every text). The language of
  the texts is taken from the subtitles of the films the game opens (MOVIES/SUBS/.._<LANGUAGE>.SUB, all 20 named there): the game opens its text lumps from
  the archive (read through the FIOS cache), so their folder is not seen; the films' subtitles are opened as files at the start and before every level.
  Not checked: that the game opens them when subtitles are switched off.
- Not done: the Xbox wording when the game's Motion Sensor Function is off (the game then turns valves with the right stick by itself); the SETUP /
  control mapping page still shows a PS3 controller; hints at an actual valve and charge not yet seen; translations not checked by native speakers.

## Movies
**In the port since 22 December 2026:** START or Esc pauses the three films of the start (logo, story, intro) and offers SKIP, which leads to the title screen; X alone does not skip them
(STATUS.md, "a shorter start"). The films before levels keep the game's own pause. What follows is how the console does it.

Study of 20 December 2026: static only. Sources: the EBOOT, the menu pages `INTERFACE/MENU/GUM/*.GUM` of `data_ps3.psarc` (plain text, read with
tools/psarc), the player's `PROFILE.DAT` and `K3XPC log.txt` in play/ (read only). The game was not run for this.

**How Killzone 3 skips a film.** The game has no "skip" button of its own. The film's menu page decides:

| page | films | how to skip on the console |
|---|---|---|
| LOGO.GUM | LOGOGG.BIK (Guerrilla logo) | cannot be skipped (its panel has no input) |
| PREINTRO.GUM, then INTRO.GUM | KZ3_PRENARRATIVE.BIK, then "KZ3_INTR.bik", which the game plays from **KZ3_ONBS_L0_CART.BIK** (stopframe 2590; the log opens KZ3_INTR's subtitles and then L0_CART) | **X** (Cross) goes to the next page: `onaccept` → `NextPage()`, which does it only `if not gPlayerProfile:IsFirstTimeBoot()`. INTRO's `OnPageOff` sets FirstTimeBoot false and saves the profile. So the first boot ever shows both films in full; after that X skips each one. **START does nothing here.** |
| LOADING.GUM (`object://gameloading`) | a level's loading film, e.g. KZ3_ONBS_L0_CART.BIK before the first level | **START** pauses (`PausePressed`) and shows the legend; once loading is done (`isloadingdone`) the legend offers SKIP on **Square** (`onoptions`), which stops the film and calls `gPlayerParty:SetMovieSkipped(true)`. Circle resumes. While loading is not done the legend shows the loading text and Square does nothing. |
| MOVIEMENU.GUM (`object://movie`, the "moviemenu" widget) | the films of a MovieResource (cut scenes) | the same: START pauses, **Square** skips (`SkipMovie`) only if `moviecanbeskipped`; Circle resumes. |
| PLAYFOOTAGE.GUM | attract films (ATTRACTMOVIE1..4, KZ3_INTR) | X goes back to the title |
| ENDCREDITSMAIN.GUM | SP08_SS_CRED.BIK from the main menu's credits | X skips |
| ENDCREDITS.GUM, ENDCREDITS2.GUM | SP08_SS_CRED.BIK, SP08_SS_POST.BIK after the last level | cannot be skipped (no input) |

MENUBACKGROUND*.BIK and MENULEVEL*.BIK are menu backgrounds, not films to skip.

Evidence in the EBOOT:
- Menu events (table built at 0xFC7D4): onup 0, ondown 1, onleft 2, onright 3, onaccept 6, oncancel 8, oninbox 0xB, **onoptions 0xC**, **onstart 0xD**,
  onintel 0xE. The button of each event (0x101EF4, indexed by event): accept = Cross (Circle when 0x8E0D4 says circle confirms, Japan), cancel = Circle,
  inbox = Triangle, **options = Square**, **start = Start**, intel = Select. Button numbers from the name table 0xEA6B40: Triangle 0, Circle 1, Cross 2,
  Square 3, L2 4, R2 5, L1 6, R1 7, Start 8, Select 9, L3 0xA, R3 0xB, Up 0xC, Right 0xD, Down 0xE, Left 0xF. The pages' own comments say "pressing []".
- MovieResource fields (attribute table 0x13E4B10): SkipLocations +0xC, Subtitles +0x18, MovieNameOverride +0x24, Looping +0x28, IsCachePersistent +0x29,
  **IsLoadingMovie +0x2A, CanBeSkipped +0x2B**, ShouldRunIn30Hz +0x2C, IsCriticalPrefetch +0x2D, LevelId +0x30. The film being played: `[0x15FF7B8]`
  (written at 0x7D12E8, 0x8F1C10, 0x8FB3B0; cleared 0x8D7778, 0x8E6DA0).
- The page's data object (vtable 0xF81218, constructor 0x8BE11C): +0x4F = IsLoadingMovie, +0x4E = CanBeSkipped, +0x4D "may skip now" = CanBeSkipped and
  not IsLoadingMovie (no resource: loading 1, skippable 1, may skip 0). Its update 0x8D796C sets +0x4D once a loading film that CanBeSkipped finds the
  load finished (0x3222E0 on `[[0x141C030]+0x210]+0x48` returns 0), and tells the party. `moviecanbeskipped` = 0x8D78AC: +0x4D, and in an online party
  only if every member's flag (+0x75) is set as well.
- FirstTimeBoot: IsFirstTimeBoot 0xBB0B18 reads profile +0x119FA; SetFirstTimeBoot 0xBB0B28. The profile is saved from +0x30 (0x4D23E4 copies 0x11EE8
  bytes to +0x30), so it is **PROFILE.DAT byte 0x119CA** (checked against the gamma 0.5 at +0x88 = file 0x58 and the screen 1280x640 at file 0x5C/0x60).
- Script bindings: {OPD, 0, return type, name, arguments} records, e.g. IsFirstTimeBoot at 0x13DDB98 (OPD 0x1362D20), SkipMovie 0x8B8320,
  PausePressed 0x8B83B4, SetMovieSkipped 0x141FAA8.

**K3XPC.** Nothing in the port stands in the way, as far as static reading goes:
- movie_pause.cpp (K2XPC's own START → SKIP menu) is inert in Killzone 3 twice over: it acts only for films named GameIntro/Credits, and only while a
  cellVdec decoder is open (codecs.cpp `movie_video`), which Bink never uses. So START and X reach the game unchanged.
- input.cpp passes the controller as it is; kbm_menu_pad only adds keyboard keys (Enter = Cross, O = START (until 23 December 2026 Enter was both), Esc = Circle, the X key = Square). Xbox: A = Cross,
  X = Square, MENU = START, B = Circle; the legend's Square shows as [X] (kz3_prompts.cpp).
- The save keeps the flag: PROFILE.DAT 0x119CA is 0 (not the first boot) in play/userdata and in build/runs/k3g, k3h, k3w. The log of the user's session
  shows the profile read at start and written right after the intro film ended (INTRO.GUM's OnPageOff).
- Most likely cause of "START does not skip": that is how Killzone 3 works. At start-up X skips the two films (not START); before a level START pauses and
  Square (Xbox X) skips once loading is done.

Not verified (needs a run while nobody plays): X at PREINTRO and INTRO, START then Square in the first level's loading film, the legend appearing, the Xbox
picture for Square. Which cut-scene films have CanBeSkipped set is not read: the MovieResources sit in `assets_description.application_application_assets.core`
(RTTIBin<1.73>, objects not decoded); at run time it is `[0x15FF7B8]+0x2B` while a film plays (tools/debug/peek.py). Real-time (in-engine) cut scenes
have their own skip (SkipSequence, NonSkippableSequence) and were not studied here.

The rest of this file is the study (phase 1) the work above follows.


Phase 1 (20 December 2026): study only. Nothing in the runtime, hooks.txt or generated/ was changed and the game was not run.
Everything below comes from Killzone 3 1.14's EBOOT (`../BCUS98234/USRDIR/EBOOT.elf`), the disc's `data_ps3.psarc` (read only) and,
for comparison, Killzone 2 1.29's EBOOT (read only, K2XPC's folder). "Seen in code" means read in the disassembly; nothing here
is measured in a running game yet. K2XPC's design is in INPUT.md; the goal is the same controls: Xbox controllers with their own
prompts, PS4 and PS5 controllers with real motion sensors, valves and charges as in K2XPC.

## 1. Device layer: nothing game-specific
`input.cpp` and `ds4.cpp` only speak cellPad and work as they are. Killzone 3 imports cellPadInit/End/GetInfo2/PeriphGetInfo/
GetData/SetPortSetting/SetActDirect, all present; Move (cellGem) answers "none connected".
- The sensors: Killzone 3 reads the accelerometer through its joystick object (0x4DDD20, three floats picked by the profile's axis
  order at profile +0x244/+0x248/+0x24C) and turns valves and charges by the roll `atan(-x / sqrt(y*y + z*z))` (0x4DDDF0). `pad_tilt`
  (left stick while LB and RB are both held, input.cpp) moves x and y on the same circle, so it produces that roll. An Xbox pad at rest
  reports the level controller (PadState defaults 512/399/512), the same as K2XPC.
- Grabbing: Killzone 3 closes the hands when GrabLeftHand **or** GrabRightHand is down (0x61AC20). K2XPC's rule "tilt only while LB
  and RB are both held" therefore still works (both held is also "either"), and it keeps LB alone (aiming) from tilting the virtual
  controller, which matters because Killzone 3 also feeds the accelerometer into aiming (0x698A98, see 3.4).
- Rumble, DualSense/DualShock 4 decoding, the PS4-first port order and `pad_xbox_prompts()` are game-independent.
- Not game-independent, all in kbm.cpp/movie_pause.cpp, none of them breaks controllers today:
  - `kbm_init` writes Killzone 2 addresses into `kz_func_table` (0x4776E8, 0x49FD48, 0x47E358, 0x478BD8, 0x47BA48, 0x127368, 0xB12268).
    In Killzone 3 all seven fall in the middle of functions, so no call ever lands there (checked: none is a function start, no data
    refers to them). Harmless, but it should be behind `KZ_GAME == 2`.
  - `kbm_menu_pad`: `in_game()` depends on the Killzone 2 joystick hook, so in Killzone 3 it is never true and the keyboard's menu keys
    (arrows/WASD = d-pad, Enter = cross, O = START, Esc = circle, Q/E = L1/R1, X, Z, Tab) are pressed on port 0 during play as well.
    `KZ_TEST_UNLOCK` writes through a Killzone 2 address (0x11B0540 + 0x240): must not be used with Killzone 3.
  - INPUT DELAY: REDUCED (`stick_main`, the 0x81F10 hook) never engages in Killzone 3: the controller turns as on the console. Fine for now.
  - The movie pause/skip only knows Killzone 2's film names (GameIntro, Credits); for Killzone 3's films it does nothing.

## 2. Killzone 3's equivalents of K2XPC's game hooks
Found by the engine's type records (name at record +0x30, size +0xC, constructor descriptor +0x10; the constructor stores the vtable),
by the strings the code uses, and by comparing the code with Killzone 2's. `tools/versions/match.py` finds none of these (the code was
rebuilt throughout), so every address below was matched by structure.

| K2XPC (KZ2 1.29) | role | Killzone 3 1.14 | evidence |
|---|---|---|---|
| 0xC49B0 | hints: the words before they are laid out | **0x5B0DF4** | the only function using "group", "button", "axisfunction", "gamefunction", "default", "[invalid icon id]" (0xEB6DC4..0xEB6E3C); same arguments: r4+0x10 is the text {+8 length, +0x10 UTF-16BE}, same `[[` escape loop at the start |
| 0x293950 | icons: a button's place on the sheet | **0x82B424** (wrapper 0x82B4B0) | same loop: count sheet+0xC, records sheet+0x10 of 0x30 bytes {+0 button, +4 axis, +0x20 w, +0x24 h}, corners sheet+0x20 + i*0x20 |
| 0x2939D0 | icons: the button of a game function | **0x82B4D8** | called for "gamefunction"; signature changed: (sheet, function, owner, corners**, size*); maps function to button with 0x4D40B8 (profile, function, layout; swap options at profile +0x27C..0x27E), then 0x82B424 |
| 0x293A48 | icons: a stick's place on the sheet | **0x82B644** | same loop on record +4; called for "axisfunction" after 0x4DD344 (axis function to stick, honours "Swap Stick Functions", profile +0x27C) |
| 0x2DC278 | menu text: `<buttonimage name=..>` | **0x12F468** | Killzone 3 writes `<icon name=..>`; uses the two name lists 0xE84B5C ("name=cancel\|triangle\|..") and 0xE84C44 ("name=ok\|..") like KZ2's 0xBFDD58/0xBFDE30 |
| 0x64768 | circle confirms? | **0x8E0D4** | `[0x13AA244] == 0`, same shape |
| 0x517D18 | find the name in a list | **0x1C6064** | same call site and arguments (text, attributes, list, &index, 0) |
| 0x517398 | append a character to a text | **0x1C56F8** | the only `clrlwi rX,r4,16` text function in that block; 198 instructions against 194 |
| 0x127368 (via kz_func_table) | ValveJoystickController update | **0x61AEB4** (vtable 0xF517B0 slot +0x58) | identical body: base update, then 0x61ADF0 (angle) and 0x61AC20 (hands) |
| inside 0x127210 | the valve's hand angle | **0x61ADF0** | writes the wanted angle to +0x108 (KZ2 +0x100), smoothed +0x114, step +0x118 |
| inside 0x127120 | the valve's hands | **0x61AC20** | Grab 30 or 31 down: +0x10C and +0x110 (KZ2 +0x104/+0x108) |
| 0x119C90 | a charge being armed | **0x6126E4**, called from 0x6127A4 (vtable 0xF500F0 slot +0x58) | angle to +0x108 (KZ2 +0x100), "held still" byte +0x114 (KZ2 +0x10C), smoothed +0x118 |
| 0x82248 / 0x82418 | joystick: is down / ignore until released | **0x4DD798 / 0x4D4218** | called with 0x1E/0x1F where KZ2 passes 0x14/0x15 |

Game functions (Killzone 3's EDeviceFunction, table {value, name} at 0xEA72BC): PrimaryFire 0, SecondaryFire 1, ZoomSwitch 2,
ZoomModeSwitch 3, SprintToggle 4, Jump 5, Use 6, PickupWeapon 7, QuickThrowGesture 8, QuickThrow 9, Reload 10, .. CloseCombat 20, ..
GrabLeftHand 30, GrabRightHand 31 (KZ2: 20, 21). The axis functions: MoveX 0, MoveY 1, LookX 2, LookY 3.
The player profile is `[0x15FCF80 + 0x77C]`; its byte +0xB6 is **CanUseSixaxisMotion** (script bindings Set/CanUseSixaxisMotion,
0xBB0CB4 / 0xBB0CD4, names at 0xEA961C / 0xEA9634).

## 3. The motion sections
### 3.1 How they read the controller
Valves (0x61ADF0) and charges (0x6126E4) both branch on profile +0xB6:
- **On** (the "Motion Sensor Function" option): roll from the accelerometer (0x4DDDF0), or the Move's roll when a Move is in use.
  The charge's "held still" comes from a motion filter on the accelerometer (0x4E1660, counter +0x12C).
- **Off**: the angle at which the look stick (axis functions 2/3, i.e. the right stick unless sticks are swapped) points,
  `atan2` of its two axes (0x61AD40 for valves, 0x6124C8 for charges; the charge's "held still" from a second stick reading, 0x4DD428).
  So Killzone 3 has its own no-motion mode. It is a different control from K2XPC's (point the right stick versus hold LB+RB and push
  the left stick), and the game's hint texts do not change for it (no stick text exists in any language).
The default of +0xB6 and where the option sits in the menu are **not verified** (read it at run time, phase 2).

### 3.2 Where they are (level scripts, `Levels/Single_Player/*/Scripts`)
| hint (script name) | levels | English text (Wireless Controller version) |
|---|---|---|
| tutorial_valve | Flooded Pyrrhus (section_hgh_burning_valve_tutorial), Stahl Arms Research (valve_tutorial), Space Station | "Hold [L1] or [R1] and turn the Wireless Controller to the left [CCW]\nThen release the button, turn the Wireless Controller back to the right [CW] and repeat" |
| tutorial_valve (two steps) | Space Station (section_ring1_valve_tutorial, valve E_RING1_VALVE) | "Rotate the Wireless Controller clockwise [CW] and then hold [L1] or [R1] to grab onto the valve" / "Rotate the Wireless Controller anti-clockwise [CCW] and then release [L1] or [R1] to turn the valve.\nGrab and Turn until the valve dial points all the way down." |
| tutorial_dcharge_grab | Flooded Pyrrhus, Frozen Shores (3 charges), Scrapyard (2), Space Station (2) | "Hold [R1] to begin activating the D-Charge" |
| tutorial_dcharge_rotate | the same | "[CCW] Rotate the Wireless Controller to arm the D-Charge" (Flooded Pyrrhus) / "Hold [CCW] and rotate the Wireless Controller to arm the D-Charge" (others) |
| tutorial_dcharge_pullpush, _trigger, _next | the same | buttons only ("Press [Use] to finish planting", "press [PrimaryFire] to trigger"): nothing to change |
Frozen Shores also has valve doors (jons_valvedoor.lua, shaftvalve.lua) without a hint of their own. Each text also exists in a Motion
Controller (Move) version with pictures 6, 7, 8; without a Move the game shows the Wireless Controller version.

### 3.3 The texts in every language
Read from the player's copy: the level lumps `LocalCachePS3/lumps/<language>/localized.lumps.<level>.core` (records `[2c+1][c]`, or
`[0x81][b16][c]` and `[0x81][b16][0xFE][c16]` for long ones, then c UTF-16BE characters). The pictures are the same in every
language, so each hint is known by its set of pictures, never by its words:

| pictures | hint |
|---|---|
| GrabLeftHand, GrabRightHand, default 2, default 1 | valve, turn and repeat |
| default 1, GrabLeftHand, GrabRightHand | Space Station valve, grab |
| default 2, GrabLeftHand, GrabRightHand | Space Station valve, turn |
| GrabRightHand alone | charge, grab |
| default 2 alone | charge, rotate |

All five exist in all 20 language folders that have texts: english, english_uk, french, italian, german, spanish, latamsp, dutch,
portuguese, latampor, danish, finnish, norwegian, polish, swedish, russian, tur, japanese, korean, chinese_traditional
(chinese_simplified has no level texts). Several languages word them differently per level (German has three charge wordings);
matching by pictures covers that. The loading tip "Steady your aim by keeping the Wireless Controller level." (basemenu lump) has no
picture and is not a hint; K2XPC left its sniper text alone for Xbox as well.

**Languages: a decision for the user/coordinator.** port_text.cpp holds 16 languages (K2XPC). Killzone 3 has 20 (adds English UK,
Latin American Spanish, Brazilian Portuguese, Turkish). Every new text needs all of the game's languages, so either the table grows
to 20 columns (English UK can repeat English), or the four new ones are added only for the new texts. Also: in this tree the current
language is only ever set by K2XPC's menu page edits (KZ_GAME == 2), so `text_lang()` is always English in Killzone 3; phase 2 must take it
from the lump folder the game opens (`text_lang_from` with Killzone 3's folder names).

### 3.4 Aiming with the accelerometer
0x698A98 (called by the soldier's large input function 0x69A078) reads the accelerometer and a factor pair of the weapon (+0x8C/+0x90
of what its +0x378 virtual returns) and offsets the aim: the sniper's "keep the controller level". With an Xbox pad the virtual
controller is level except while LB and RB are both held, so its aim is steady; PS4/PS5 controllers behave as a PS3 one. Not verified
which weapons have non-zero factors.

## 4. Prompts
- **The button sheet.** Hint pictures come from `sheet = [context + 0x40]` of the hint parser (texture at sheet + 0x28, the 0x30-byte
  records above). Its size and format (K2XPC's sheet was 1024x512 DXT5, recognised by size and format in gpu/icons.cpp) are **not known**:
  the sheet is a `ButtonIconCollection` inside a .core lump. Phase 2 logs it from the first lookup: texture size, format, address, and
  every record (button id, axis id, rectangle). The Xbox caps are then placed from the game's own rectangles, not from numbers typed in.
- **The rotate pictures** (`[ICON group=default id=1/2]`) are not on the sheet: they come from a list at context +0x28 (count) / +0x2C
  (16-byte records), and the glyph gets no texture and no corners (0x5B1EA4..0x5B1EF0 store r17, which is 0 for the whole
  function), probably an animated HUD icon (`HUDAnimatedIconResource`).
  Drawing over them like K2XPC did is not possible as such. Simplest: the Xbox hint texts use `[ICON group=axisfunction id=MoveX]`
  (the left stick picture on the sheet, which becomes the Xbox "L" stick) instead of the default pictures. To be checked by eye.
- **Menus**: 0x12F468 gets the same treatment as K2XPC's 0x2DC278 (`[A] [B] [Y] [X] [LB] [RB] [LT] [RT] [LS] [RS] [MENU] [VIEW]`,
  d-pad and stick pictures kept). Killzone 3's list adds cursor, arrow, HR, asterix, LAnalog, RAnalog, familylogo, ps3logo,
  scediamondlogo, saveprofile, registered, trademark, cross: `cross` becomes A, the rest keep the game's picture.
- Not yet looked at: HUD pictures that might not use the sheet (weapon and grenade selection, action icons; resources
  `HUDActionIconResource`, `HUDCloseCombatIconResource`, `HUDPickUpIconResource`, `NextTabIcon`), and the SETUP / Control mapping
  page, which shows a picture of the PS3 controller (it stays as it is unless the user wants otherwise).

## 5. Plan for phase 2 (after the optimizer is done)
1. **hooks.txt** (Killzone 3 addresses): `5B0DF4 hints: the words, before they are laid out`, `12F468 menu text: a button picture`,
   `82B424 icons: where a button is on the sheet`, `82B644 icons: where a stick is on the sheet` (and `82B4D8 icons: the button of a game
   function`, needed later for key caps). Regenerate generated/ppu once, rebuild, compare that nothing else changed.
2. **Runtime, Killzone 3 only** (a `KZ_GAME == 3` part next to the Killzone 2 one, so K2XPC's code stays byte-for-byte as it is):
   - the hint hook: K2XPC's HOOK(000C49B0) body at 0x5B0DF4 with a Killzone 3 rule list (the five picture sets above). Check first, at
     run time, that a text object's header is {refs, -1, length, room} as in Killzone 2 before building our own.
   - the menu hook: K2XPC's HOOK(002DC278) body with 0x8E0D4, 0x1C6064, 0x1C56F8, the lists 0xE84B5C/0xE84C44 (64 slots each).
   - the sheet: learnt in 0x82B424/0x82B644 (or from the hint context); `rsx::icon_caps` gets the size and format as found instead of
     1024x512 DXT5, the Xbox caps their places from the sheet's records.
   - guard `kbm_init`'s seven table writes and `KZ_TEST_UNLOCK` with `KZ_GAME == 2`.
   - the current language from the lump path (`text_lang_from`, Killzone 3 folder names).
3. **Texts** (port_text.cpp, all the game's languages; proposed English, the marks as in K2XPC; {LS} = the left stick picture):
   - valve, turn and repeat: "Hold both {L} & {R} and push the left stick to the left {LS}\nThen let go of both buttons and repeat"
   - Space Station valve, grab: "Hold both {L} & {R} to grab onto the valve"
   - Space Station valve, turn: "Push the left stick to the left {LS}, then let go of {L} & {R}.\nGrab and turn until the valve dial points all the way down."
   - charge, grab: "Hold both {L} & {R} to begin activating the D-Charge"
   - charge, rotate: "Keep {L} & {R} held and push the left stick {LS} to arm the D-Charge"
   Wording of "left/anti-clockwise" to be settled after seeing which way the valve and the charge actually go with `tiltl`/`tiltr`.
   PS4/PS5: the game's own texts. When the game's Motion Sensor Function is off (profile +0xB6 = 0), the game turns valves with the right
   stick by itself: then leave the game's texts or say "right stick" (decide after seeing it).
4. **Device layer**: unchanged. Optional: a test word for `KZ_PAD_LIVE` that applies the XInput rule (LB+RB held + left stick = tilt),
   so the Xbox path can be driven without an Xbox pad; and a tests/pad case for that rule.

## 6. Testing
Without a controller:
- `KZ_PROMPTS=xbox` / `=ps` forces the prompt style; `KZ_HINT_LOG=1` logs every hint with pictures and what replaced it;
  `KZ_HINT_TEST=".."` shows one text in every hint; `KZ_ICONS_OUT=file` writes the sheet with the Xbox caps. Pictures of: the pause menu
  legend, a level's first hints, a charge and a valve hint.
- `KZ_PAD_LIVE` words `l1 r1 tiltl` / `tiltr` hold both grabs and tilt the virtual controller (pad_tilt), as the Xbox rule does: turn a
  valve and arm a charge, logging +0x108/+0x10C/+0x110 of the controller and the valve's value (`M_GetValveValue`) per tick.
- tests/text: adapt `tests/text/hints.py` to Killzone 3's record format (section 3.3): every hint with pictures in every language,
  exactly the five sets replaced, the rest untouched; every new text complete in all languages.
- Getting there needs a save or a way to choose the sections (Flooded Pyrrhus, Frozen Shores, Scrapyard, Space Station, Stahl Arms);
  K2XPC's `KZ_TEST_UNLOCK` is Killzone 2 only. To be found, or a save from the user.
Needs the user's controllers:
- An Xbox controller: that it is found, LB+RB and the left stick at a real valve and charge, the prompts switching between Xbox and
  PlayStation pictures when both kinds are used, rumble.
- PS4 and PS5 controllers: real tilt at a valve and a charge with Killzone 3's formula (the axis order comes from the profile, not
  checked against hardware), sniper steadiness, rumble, Bluetooth.

## 7. For mouse and keyboard later (not done here)
The same addresses serve it: 0x61AEB4 (valve controller: write +0x108 target and +0x10C/+0x110 hands after the engine), 0x6126E4
(charge: +0x108, +0x114), the joystick functions 0x4DD798 (down) and 0x4D4218 (ignore until released), 0x82B4D8 for key caps by game
function, the function numbers above (K2XPC's `fn_act` table needs Killzone 3's numbering), the keyboard-in-play leak in
`kbm_menu_pad` (section 1). The Valve object's own update (K2XPC's 0x125BF0) is not identified yet (Valve vtable 0xF510C0;
candidates +0x48 0x619A28, +0x5C 0x6196F8).

## Field of view (22 Dec 2026, kz3_input.cpp)
- Camera record (table F46B98): +68 zoom, +70 angle of the world, +74 of weapon and arms. The soldier's: his data (+E4) +AC, 80 and 60 degrees. Each sight (F76AD0, +C) has its own, 80 and 20 to 60 with a zoom of 1.2 to 3.5.
- Camera at work: +1C table F468F8, +E4 its record, +164 its angle. It takes the record's values only while it begins: 35FE98(camera, t) mixes the record before (+154) and its own. Hooked: cameras are kept there and follow the player's
  angle once a tick, if theirs came from the record. (A path from the soldier to his camera worked in some levels only; 5A72D0, 5C5C38 and 5C5D78 look alike but are other cameras.)
- **Every camera of the first person follows (29 Dec 2026, K3XPC's issue 4).** What the soldier does has records of its own, of the same class: in cover (HumanoidCoverStateResource +C4), a brutal melee (CloseCombatComponentResource +34), at a
  mounted gun (+164), a heavy gun in the hands (the weapon's), reloading (+20C), ammo boxes, valves and doors (PlayAnimationObject +AC), dying (F47220). Until then only the soldier's own and the sights were changed, and the view jumped to 80 and back.
  `camera_met` changes a record just before its camera begins (35FE98), so nothing has to be listed. Left alone: films (F34BC0), flyovers (F476F8), vehicles seen from outside.
- Where a record has the same angle for world and arms (80 and 80: ammo box, valve, melee) the arms take the world's new angle, or the hands would miss what they touch. A "sight" that enlarges 1.05 times or less counts as the bare eye (FOV, not AIMING FOV).
- Tests: `build/nearcover.sh`, `tools/kz3/gocover.py` (walks to a place for cover, which level designers set by hand: `covers.py`), `goplace.py` + `things.py` (ammo box 2-3, gun 2-4: tap Q to grab it, holding Q is the weapon list), `chase.py` with
  `build/botchase.sh` (brutal melee in BOTZONE), `build/camlive.py`. KZ_KBM_LOG=1 logs every camera and its record. The page's rows: 10, 11, 12 are the FOVs (`gfx/10/20`).
- The numbers stand for 80, 60 and 70 as in K2XPC; sights that show less than 40 degrees stay. Test: `build/fovset.sh RUN NAME`; `tools/kz3/cams.py` lists the records.

## Vibration (22 Dec 2026)
- The engine's motors: AEAD80(pad, small, large), called from EDB.. once a frame while something shakes, sent by 73D.. through cellPadSetActDirect if the controller says it can (capability 10, cellPadPeriphGetInfo). 7C7D30 stops them at a pause.
  A rifle shot: small on, large 255 falling to 0 in seven frames; a grenade's throw: large 73 falling. VIBRATION OFF sends zeros and tells the game it worked.
- Log: `KZ_PAD_LOG=1`. With `KZ_PAD_REAL=1` the scripted pad words do nothing: fire with the mouse (`mouse1`).

## CO-OP, split screen (27 Dec 2026)
- Two controllers: as on the PS3, player 1 (left) and 2 (right); the user confirmed it with an Xbox and a PS4 controller. Keyboard and mouse then join player 1.
- **One controller**: keyboard and mouse are player 1, the controller is player 2 (`pad_seated()`, input.cpp). The game is told of two controllers all the while, else the menu refuses CO-OP. In play the
  controller is on port 1; in menus both devices work: it goes to port 0, or stays on port 1 when START or SELECT of player 2 opened the page, since a pause page listens only to the player who opened it.
- Who is who: `[G+0x778]+0x100` split screen on; a controller object's +0 is the player; any thing's virtual 0x130 is its player, whose +BC is that object. Every keyboard and mouse hook asks this first.
  CUSTOM CONTROLS belong to the one controller (player 2); with two controllers to player 1.
- Prompts per player (kz3_prompts.cpp): the hint does not say whose it is, so the eleven HUD element functions that lay hints out set it (`ELEMENT`, +C of the element). The sheet holds the controller's
  buttons, the key caps are beside them. A menu's legend follows the device used last. The grenade tab is one picture for both.
- **TAB never opened the objectives** (reported by the user, single player too): action 75 opens them on release, but only while the time that action 77 notes on the press runs (7C9290). 77 had no key; now it has the same one.
- Tests: `build/coop.sh RUN` (into CO-OP), `build/coopsteps.py RUN` (one input at a time, what each player did), `KZ_COOP_LOG=1`, second controller `KZ_PAD_LIVE2=file`; any section in split screen:
  `section.sh L N KZ_GUM_TEST=build/runs/gum/levelscoop.gum`.
- Tried with scripted input: moving, looking, firing, aiming, grenade, weapon change, Q display, HAMR guns of both, objectives and pause from either player, checkpoint restart, quitting, a normal campaign afterwards.
  Installed in play/ the same day (md5 f7365e1d.. kz2.exe), backup build/snapshots/play_before_coop. 720p 272 and 271 fps against 268 and 270; suites, 6 quits, 184 pictures without a difference.
  **Not tried**: a real controller here, pulling it out while playing, vibration, jetpacks, exoskeletons, valves and charges in split screen, a whole level.

## Skipping real-time cut scenes, and the d-pad's pictures (27 December 2026)
- **Skipping.** The story's real-time scenes do not use the input mode of the death camera (6A7E80, `kz3_death_camera`), so Enter was never let through. They are a SkipSequenceEvent: 71CC68 asks for the actions 28 SkipSequence and 29 SkipSequenceMove, and is the
  only place that does. So Enter answers 28 at any time (kz3_input.cpp). It asks in every second tick only, while "pressed" (4DE160) holds for one: about half of the quick presses were lost, a controller's as well. A press now waits up to 300 ms
  until the scene has seen it (`kz3_skip_pressed`). The scene ends a tick after the press. Its record: +10 -> resource {+3D not to be skipped: a message comes instead}, +14 -> sequence {+148 may be skipped, +154 where it is, +E4 -> {+A0 length}}, +18 pressed, +19 armed.
  Test: Six Months On 2 begins with one (`FILM=1 build/section.sh 4 2`, KZ_ASK_LOG=1 tells its state).
- **D-pad, keyboard.** Hints name SelectUp, Down, Left, Right (71 to 74), which the game never listens to. `meant()` gives what the d-pad does there: up is the sniper's zoom where the hint speaks of zooming (`hint_zooms`), else the way to the objective; down, left, right are the weapons.
  "Press the Right button [..]" loses "the Right button" beside a key, in all languages (`hint_no_dpad`; checked by tests/text/run_kz3.sh against the archive). LandVehicleResetCamera (48, square) has the RELOAD key now.
- **D-pad, Xbox.** The four pictures on the sheet are drawn over (`xbox_caps`), menus write [UP], [LEFT/RIGHT].. .
- **CO-OP with different controllers**. AUTO follows each player's layout for button hints, including Xbox, Nintendo, Steam Deck and PlayStation. The sheet keeps the PlayStation pictures when present, otherwise it shows the first player's layout. The second layout uses separate pictures (`pad_key`). The grenade tab remains shared. A manual icon choice applies to both players.
  Tests: KZ_PAD_KINDS=1 or 2 (who has the Xbox one), KZ_HINT_TEST="=text with [ICON ..]".

## The mouse read just in time (29 December 2026)
Issue 22: the mouse felt slower than in K2XPC. It is read right before the blank that lets the frame go: STATUS.md, "Issue 22, first half", and the comment in gcm.cpp.
