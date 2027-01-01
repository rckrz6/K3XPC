# Manual saves: engine experiment (Windows, 1.2.4)

## Second-stage disk-load experiment

The first probe restored the player's exact location, total ammunition,
grenades and killed enemies; magazines refill and bodies disappear. The
snapshot was lost on returning to the main menu. A read-only diagnostic of
the isolated test instance found a distinct native snapshot buffer in the
world save manager. The buffer length and hash changed on a new manual save.

For the next test only, the diagnostic captured one independent slot as
`manual_saves/probe-slot-01.kzs` in the test userdata. Its container has
`KZMSP001`, a little-endian payload length, the SHA-256 of the factory scratch
checkpoint, the SHA-256 of the snapshot, and the native payload. No game
files are included in the build. This is not yet a shipping save format.

After restarting the test game, choose the original Continue, then in stable
solo gameplay select MANUAL SAVES (TEST) > Load captured disk slot 1. The
loader rejects missing/corrupt files and a different factory checkpoint. It
uses the original native restore request and briefly supplies the validated
payload to the engine's native load state, then attempts to restore the
previous native checkpoint buffer. Verify the position, ammo, grenade count,
enemies, and factory Continue afterward. Inspect the probe log if the load
fails. A successful build or a submitted Lua call is not evidence of correct
restoration. Cross-level loads, save-from-menu, multiple slots, loading from
main menu, and all restricted-area enforcement remain unimplemented.

This is a diagnostic build on the personal controller branch, not a released
save-anywhere feature. It does not add a new checkpoint format, override a
normal slot, or claim that a native save request succeeded. The native engine
may change **the test profile's** built-in checkpoint when a request is sent.
That is why the feature is unavailable in regular userdata.

## What is known

- The user's 1.14 game executable exposes level-script methods named
  CreateSaveGame, CreateSectionSaveGame, LoadSaveGame, IsCampaign and
  IsCoopGame. The save method requests work via the engine rather than
  synchronously returning a complete world snapshot.
- The existing host save-data implementation translates the original game's
  save callbacks into disk writes, using a transactional SaveStore. The engine
  also uses a scratch savegame/savedata.dat in its cache. The existing host
  implementation is not a general savestate serializer.
- A live local solo-campaign pause in the user's 1.14 executable established
  profile mode 0, noncompetitive and nonsplit flags, session type 0, world
  vtable 0x00F78B40 and mode vtable 0x00F7DFB0. The latter's co-op slot points
  to a constant -1 stub, not a boolean zero. The probe now requires the
  observed native types and rejects other or active-session states, instead
  of relying on the misleading Lua IsCampaign/IsCoopGame results. Other
  modes and game variants have not been tested.
- The game's recompiled module can be loaded from the existing test install.
  The probe uses the same runtime interface and does not require another copy
  of the game archives. No game assets are included in the CI artifact.

## Running the probe

Extract the artifact in a new folder (under the Codex workspace, not over any
existing K3XPC installation). Close other K3XPC processes. Run
Start-ManualSaveProbe.ps1 in PowerShell 7.4 or newer. If the existing personal
test install has a different path, use -GameRoot with that directory.

The script points the runtime at the existing read-only disc, update and
compiled module, creates separate manual-save-probe-userdata and GPU caches,
and writes its logs beside the probe executable. The game starts with a fresh
campaign profile. There is no need to copy the player's original saves or game
data. DLC is deliberately disabled for this campaign-only experiment.

Select a solo campaign and reach ordinary on-foot gameplay. Pause and select
MANUAL SAVES (TEST). The temporary Windows picker offers native save or restore
requests; use the mouse for this picker. The feature is hidden if the
game-mode checks fail, and the request is checked again after returning to
gameplay. Use it only in normal, stable on-foot gameplay, **not** in a cutscene,
movie, loading screen, death, vehicle, puzzle, co-op or multiplayer. Some
scripted gameplay conditions do not yet have reliable detectors.

## Tests that must pass before implementing real manual slots

1. Wait for an original checkpoint, walk to a different position, change aim,
   weapons, ammo and (if safe) health. Record the current state.
2. Request a native save, remain in gameplay, and inspect the log. A
   "native save requested" result is only a submitted script call, not
   evidence of capture. Look for actual save-data writes and completions.
3. Move again, change ammo/health and kill or move an enemy. Before reaching
   another factory checkpoint, request native restore. Compare position,
   ammo, health, enemies, objectives and scripted world state. If it goes
   back to the original checkpoint or only restores selected fields, record
   that as a failed true-save test.
4. Repeat across a process exit and launch. A save that only exists in the
   engine's memory is not a persistent manual save. Record what CONTINUE
   restores; do not treat ordinary checkpoint continuation as success.
5. Check that the test menu is absent from the main menu, Botzone, multiplayer
   and split-screen/co-op; and not usable in restricted states. Any failure
   blocks release.

## Acceptance criteria for the eventual full feature

- The original checkpoint / restart section / continue options retain their
  stock behavior. A separate MANUAL SAVES pause-menu page offers Save,
  Load and Delete with multiple dated slots, empty-slot and overwrite
  confirmation, status/errors, and a separate load view for entering the
  single-player campaign. No manual saves from menus outside an active
  single-player session; no co-op or multiplayer support.
- The slot contains the actual tested world state, not a disguised checkpoint
  or just the player coordinates. It survives a complete process exit and
  can restore a previous manual save after subsequent automatic checkpoints.
- Each manual save is stored in its own transactional directory with format
  version, game build identifier, timestamp, integrity validation and
  rollback on failure, separate from original save-data files.
- Factory checkpoint isolation includes the in-memory checkpoint as well as
  its disk files. Merely copying the native checkpoint after requesting a save
  would not establish that isolation.
- If the engine only serializes scripted checkpoints, a reliable independent
  world serializer or deeper engine changes are required; do not ship a
  misleading save-anywhere menu.
