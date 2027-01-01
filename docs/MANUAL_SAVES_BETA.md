# Manual saves (Beta) for K3XPC 1.2.4 on Windows

This Windows build supports solo campaign on BCUS98234 update 1.14. Keep the
beta in its own folder, separate from your regular installation. Back up the
profile before testing. A mission change can trigger normal autosaves.

Run `Start-ManualSavesBeta.ps1` from the extracted folder with PowerShell 7.4
or later. Use `-GameRoot` to point to an existing built game and `-CheckOnly`
to check paths without launching. The launcher reuses the existing
`manual-save-probe-userdata` folder next to the beta executable. Keep that
folder in place when updating so your slots and key bindings carry over.

## Menus

- Campaign > Load Manual Save (Beta) starts an offline campaign load.
  The saved start point must be available in solo Mission Select.
- Pause in solo campaign and choose Manual Saves (Beta) to save, load or delete. The five slots appear
  in the game menu. Successful writes show the slot number for two seconds.
  Overwrite and delete require confirmation. Back cancels.
- Continue and Restart Last Checkpoint still use the game's checkpoint.
  The separate files are manual_saves/campaign-1.kzs through campaign-5.kzs.
  Loading from the pause menu asks before discarding unsaved progress.

## Quick Save and Quick Load

- F5 replaces only manual_saves/quicksave.kzs. While Saving... is visible,
  the game may still be waiting for a safe moment. It captures your position
  when the save runs. Wait for Quick save complete before leaving.
- F8 requests a load without asking for confirmation. Unsaved progress will be lost.
  Both hotkeys wait up to five seconds for background loading and
  checkpoint activity to settle. While Quick load queued... is visible,
  you can still take damage. Repeated presses do not queue extra loads.
  Pausing, dying or leaving solo play cancels the pending request.
  After respawning, press Quick Load again once you have control.
  Switching missions still requires the saved section in Mission Select.
- Bind both actions in PC Settings > Mouse and Keyboard. Manual Saves shows
  the current keys. A conflicting existing binding leaves the new action unbound.
- Use these keys during ordinary solo campaign gameplay. They do not work in
  menus, co-op, movies or restricted scenes. The load menus also list the
  quicksave so you can resume from Campaign after restarting the game.

## What the game can restore

Manual saves use the game's campaign snapshot. The engine rebuilds the world
from that snapshot and can reset some temporary details.

- In same-section tests, position, overall ammo, grenades and enemy kills
  persisted. The game can refill a magazine when rebuilding a weapon.
  This version leaves that behavior alone. It never forces weapon counters.
- Bodies can disappear even when the enemies stay dead. The native restore
  does not reliably recreate temporary objects. Health follows the game's
  normal regeneration and restore behavior.
- Solo only. A single player's snapshot does not cover synchronized players
  or network state. Some restricted states disable the rows. Avoid vehicles,
  scripted interactions, films, death and transitions. The game needs a
  controllable player and an idle save manager. A request can time out.
- Cross-mission loading is experimental. Continue can launch an unrelated
  checkpoint in the same mission, so the loader uses Mission Select and
  checks the start point before launch. It waits up to two minutes for
  playable conditions. Pause and choose Cancel Manual Load to stop waiting.
  This leaves you in the loaded mission. Reopen pause to see the normal
  options. A section or difficulty mismatch stops the restore to avoid
  mixing mission scripts. See probe-stderr.log for transition details.
- Slots without a difficulty can only be restored from the same section.
  Resave to another slot on the desired difficulty to enable mission loading.
  V2 and V3 files are checked before loading. V3 magazine records are ignored.
  Use only your own saves. Checksums help detect accidental file damage.

## Loading movies

Manual mission launches request a movie stop when the loading page opens.
The script opens the native BasicLoading page directly while the level loads,
even if stopping the movie does not trigger the usual movie-end callback.
If playback continues, the normal skip is requested when loading finishes.
Audio output stays enabled. A loading screen covers manual restores even when no
movie plays. The mission transition times out after two minutes and the
native restore has a separate 15-second limit. During the loading screen,
gameplay input is suppressed. Start or the pause key can still bring up the
pause menu. Separate story movies and ordinary Continue are unchanged.

## Test checklist

1. From Campaign load a slot with a recorded difficulty. Older slots marked
   "Unknown" lack the difficulty required to launch a mission.
2. From another mission load the same slot. Verify the position and objectives.
3. Check that Restart Last Checkpoint and Continue still use normal checkpoints.
4. Cancel an overwrite, restart and verify both slots. Delete only a spare.
5. Rebind Quick Save and Quick Load. Check the menu hints and load a quicksave
   from a different mission. Verify that the regular slots remain intact.
6. Check that the hotkeys stay inactive during films, menus and co-op.
