# Manual saves for solo campaign (Windows beta)

**Launch K3XPC normally.** Manual saves are enabled automatically on the
supported Windows build (K3XPC 1.2.4, BCUS98234 update 1.14). No launch flags,
special profile, script or extra software are needed. The feature is limited
to offline solo campaign. Co-op, split-screen and multiplayer are excluded.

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
| Save, load or delete | Pause solo campaign and choose **Manual Saves (Beta)**. Overwrite and delete require confirmation. Back cancels. |
| Load after restarting | Choose **Campaign → Load Manual Save (Beta)**. The list includes the quicksave. |
| Quick Save | **F5** replaces the quicksave only. Wait for **Quick save complete** before exiting. |
| Delete a quicksave | In the pause menu, choose **Manual Saves (Beta) → Delete Save**, select the quicksave and confirm. **Back** cancels. |
| Quick Load | **F8** loads the quicksave without confirmation. Unsaved progress will be lost. |
| Change keys | Use **PC Settings → Mouse and Keyboard**. The menu shows the current bindings. If a default key was already in use, check for an unbound action. |

The files live under `manual_saves/` as
`campaign-1.kzs` through `campaign-5.kzs` and `quicksave.kzs`.

Use the hotkeys during ordinary gameplay. Menus, movies, death and some
scripted sequences can block requests. Avoid saving during vehicle sequences
or transitions. An accepted hotkey request can wait up to five seconds for
loading and checkpoint activity to settle. The save captures the moment
it runs. You can still take damage while a quickload is queued. Repeated
presses do not stack. Pausing, dying or leaving solo play can cancel a
pending request. After respawning, press Quick Load again once in control.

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
The start point must be available in this profile. The beta checks the
section and difficulty again before handing the snapshot to the game. A
mismatch stops the manual restore. Each manual save and quicksave records
the difficulty you were playing on.

A loading screen covers the transition and blocks gameplay input. The beta
requests a skip for the mission intro as loading permits. Normal story
movies and audio settings are unchanged. A mission transition can wait up
to two minutes and the native restore has a separate 15-second timeout.
Pause and choose **Cancel Manual Load** to stop waiting. This leaves you
in the mission that has loaded. Reopen pause for the normal options.

The reader checks file size, format, title ID, context, snapshot structure
and checksum. It accepts V2 and V3 slots and ignores the old V3 magazine
extension. Use your own saves. The checksum detects accidental damage and
does not establish where a file came from.

## Review checklist

- Save in two different slots. Cancel an overwrite and a deletion, then
  restart the game and confirm the original slots still load.
- Load a different mission and difficulty. Verify the location, objectives
  and difficulty. Check that Continue and Restart still use native checkpoints.
- Rebind Quick Save and Quick Load. Check both menu hints and actual keys.
  Try repeated loads during a transition and a queued load interrupted by death.
- Cancel a quicksave deletion and check that Quick Load still works. Then
  confirm deletion and check that Quick Load reports no quicksave, numbered
  saves still load and Quick Save can create a new quicksave.
- Check that co-op, movies and restricted states prevent manual saves.
- For unexpected behavior, include the section, difficulty, action and
  relevant `manual saves:` lines from `userdata/k3xpc.log` on a normal launch.
  Copy those lines before the next launch.
