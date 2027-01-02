# Manual saves for solo campaign (Beta)

**K3XPC 1.3.0 · Windows, Linux and Steam Deck · Offline solo campaign only** (BCUS98234 update 1.14)

Build and launch normally. No extra flags, scripts or special profile are needed.
The Campaign menu can load a slot before a mission starts. Saving, deleting,
quick actions and their key bindings are available only in solo campaign.
Signing in to an online server, starting multiplayer, Botzone or split-screen
co-op disables the feature and cancels pending requests.

**Native Linux and Steam Deck** use the same slot format and campaign menus.
Use a keyboard or map Deck controls to F5 and F8 in Steam Input for quick actions.
Native Linux and Deck gameplay testing is pending. Other platforms remain excluded.

This branch targets 1.3.0. The gameplay results below come from earlier Windows
builds. Repeat the checklist on 1.3.0 before marking the draft ready for review.

## Quick test

1. Build and launch normally. From the main menu, open **Campaign →
   Load Manual Save (Beta)** to see the five numbered slots and quicksave.
2. Start or continue a solo mission and wait until you have control.
3. Open **Pause → Manual Saves (Beta)**, save in a free slot, move away
   and load it. Check your position and objectives.
4. Restart the game and load the slot from Campaign. **Continue** and
   **Restart Last Checkpoint** still use the game's own checkpoint.

**When can I save?** You can usually save as soon as you gain control in
a solo mission. If the game set a checkpoint during loading, you don't
need to reach another one. If saving is unavailable, wait for the scripted
scene or autosave to finish and try again. Manual saves and quicksaves
preserve the game's normal checkpoint.

Manual slots live in the active profile's `manual_saves` folder, normally
`userdata/manual_saves`. The game can still write a normal autosave when
a mission changes. Use a test profile or keep a backup of your progress.

## Controls

| Action | How to use it |
| --- | --- |
| Save, load or delete | Pause solo campaign and choose **Manual Saves (Beta)**. Overwrite and delete require confirmation. Back cancels. Confirmed deletion is permanent and bypasses the Recycle Bin and Trash. |
| Load after restarting | Choose **Campaign → Load Manual Save (Beta)**. The list includes the quicksave. |
| Quick Save | **F5** replaces the quicksave only. Wait for **Quick save complete** before exiting. |
| Delete a quicksave | In the pause menu, choose **Manual Saves (Beta) → Delete Save**, select the quicksave and confirm. **Back** cancels. |
| Quick Load | **F8** loads the quicksave without confirmation. Unsaved progress will be lost. |
| Change keys | Pause a solo mission and open **PC Settings → Mouse and Keyboard**. The menu shows the current bindings. If a default key was already in use, check for an unbound action. |

The files live under `manual_saves/` as
`campaign-1.kzs` through `campaign-5.kzs` and `quicksave.kzs`.

Use the hotkeys during ordinary gameplay. Menus, movies, death and some
scripted sequences can block requests. Avoid saving during vehicle sequences
or transitions. Quick Save and numbered saves prefer a second of quiet
archive activity. Quick Load prefers a quarter second. After one second
in the queue, background reads alone no longer delay any of these actions.
Gameplay, script and checkpoint checks still apply, with a five-second
dispatch deadline. A movie cancels an unstarted save. A save captures the
moment it runs. You can still take damage while a quickload is queued.
Repeated presses do not stack. Pausing, dying or leaving solo play can
cancel a pending hotkey. After respawning, press Quick Load again once in
control.

If a save fails, wait for normal gameplay and try again. The game must
produce a snapshot or queue a specific save request. A later autosave
cannot complete a dropped request.

Outside solo campaign, assigning a key already used by Quick Save or
Quick Load leaves both bindings unchanged. Reset also stops if a default
would conflict. Change the quick key in a solo mission first.

**Unreadable** slots can be permanently deleted from the pause menu.
They cannot be loaded. If the file changes while you are choosing a slot
or confirming deletion, reopen Delete Save and check the current slot.

If another program changes a numbered slot or fills an empty slot while
you are saving, the game cancels the write. If a sync conflict interrupts
the final move, check for a recovery file such as
`manual_saves/campaign-1.kzs.writing/previous`. Keep the game closed and
move the entire `.writing` folder somewhere safe before retrying.
A queued load also stops if the selected snapshot changes.

## What to expect after loading

The game reconstructs the world from its native campaign snapshot. In testing,
position, overall ammo, grenade counts and enemy kills persisted. Some
temporary details can change during reconstruction.

- **Rounds in the magazine.** A partially used magazine can come back full.
  The beta leaves the weapon's own restore behavior in place. It does not
  force individual weapon counters.
- **Enemy bodies.** Enemies killed before saving stayed dead in testing,
  but their bodies could disappear. The native restore does not reliably
  recreate temporary objects.
- **Health.** The game handles health and regeneration normally.

Exact magazine contents and body persistence are possible follow-ups.
Neither issue blocked campaign progress in the sections tested.

## How loading works

A same-section restore uses the game's native checkpoint reader. It supplies
the selected snapshot for the read, then restores the previous buffer when
the same world and allocation are still valid. If the snapshot and live
checkpoint are incompatible at the final read, the game may fall back to
its own checkpoint.

**Cross-mission loading is experimental.** Continue can lead to a different
checkpoint, so the beta first starts the saved section through Mission Select.
The saved start node must be unlocked. If the saved section history extends
the checkpoint's history on that same node, the loader asks the game to
stream the named destination. It waits up to 30 seconds for activation.
Section IDs can skip numbers. When the game still holds the earlier checkpoint,
a temporary capture verifies the destination in memory without writing a slot.
The loader accepts the original path or a direct jump from the same checkpoint
to the same active section. Repeated IDs, conflicting paths and transitions
that need additional mission scripting may prevent a restore.
The beta checks the section and difficulty again before handing the snapshot
to the game. A
mismatch or a change to the selected snapshot during the transition
stops the manual restore. Each manual save and quicksave records
the difficulty you were playing on.

A loading screen covers the transition and blocks gameplay input. The beta
requests a skip for the mission intro as loading permits. Normal story
movies and audio settings are unchanged. A mission transition can wait up
to two minutes and the native restore has a separate 15-second timeout.
Pausing and resuming keeps the loading screen and the original deadline.

The reader checks file size, format, title ID, context, snapshot structure
and checksum. It accepts V2 and V3 slots and ignores the old V3 magazine
extension. Use your own saves. The checksum detects accidental damage and
does not establish where a file came from.

## Review checklist

- Save in Courtyard Battle after entering from City Blocks. Restart, load
  the save and verify location and objectives. Without reaching another
  checkpoint, save to an empty slot, reload it, then quicksave, move and
  quickload. Check that Restart Last Checkpoint uses the native checkpoint.
  Repeat from City Blocks with F8.
- Repeat on another mission with a streamed section. Check the destination,
  objectives, and player position after restarting the game and loading.
  Confirm that saving and reloading still work before the next checkpoint.
- Test Quick Load while moving through a streaming area and after revival.
- During background streaming, test F5 and a pause-menu save to an empty
  or disposable slot. Reload both and verify the location and objectives.
  Check the dispatch times and the checkpoint restoration log. If a movie
  interrupts a queued save, verify it never writes in the next mission.

- Save in two different slots. Cancel an overwrite and a deletion, then
  restart the game and confirm the original slots still load.
- After a failed save, reach a native autosave. Check that the manual file
  stayed unchanged and Restart Last Checkpoint uses the new autosave.
- Pause during a cross-mission load. Resume with Back and with Start. Check
  that the temporary checkpoint stays hidden.
- On a disposable profile, replace a slot while its delete prompt is open.
  Confirm and check that the replacement survives. Delete a damaged copy
  and verify the other slots are intact.
- Change a numbered slot after confirming an overwrite or fill an empty
  slot before the save finishes. Verify the newer file survives. Change a
  slot during a cross-mission load and check that the restore cancels.
- From main-menu settings, try to bind a quick key to another action.
  Check that the warning appears and the original binding survives a restart.
- Load a different mission and difficulty. Verify the location, objectives
  and difficulty. Check that Continue and Restart still use native checkpoints.
- Rebind Quick Save and Quick Load. Check both menu hints and actual keys.
  Try repeated loads during a transition and a queued load interrupted by death.
- Cancel a quicksave deletion and check that Quick Load still works. Then
  confirm deletion and check that Quick Load reports no quicksave, numbered
  saves still load and Quick Save can create a new quicksave.
- Check that movies, scripted sequences and death block saves. During a
  cross-mission load, verify the intended save opens after the loading screen.
- Enter Botzone, split-screen co-op and online multiplayer. Check that the
  save menu and key bindings are absent. F5 and F8 must leave all slot files
  unchanged and produce no messages or loading screen. Return to offline solo
  play and verify that no earlier request runs.
- On native Linux and Steam Deck, repeat the solo and blocked-mode tests. Check the restore cover, save notices and key bindings. Confirm Back preserves a disposable slot and Delete removes only that slot.
- For unexpected behavior, include the section, difficulty, action and
  relevant `manual saves:` lines from `userdata/k3xpc.log` on a normal launch.
  Copy those lines before the next launch.
