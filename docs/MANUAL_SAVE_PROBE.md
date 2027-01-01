# Manual saves — five-slot experiment for Windows 1.2.4

Only use the isolated test profile with BCUS98234 1.14. Start with the
original Continue option, wait for stable on-foot solo gameplay, and open
MANUAL SAVES (TEST) from pause. The Windows picker offers Save game, Load
game and Delete save. Wait for gameplay to resume and check the dated row
before leaving. Do not test during scripted interactions, vehicles, movies,
death, loading, co-op or multiplayer. Restricted-state checks are incomplete.

The five campaign-1.kzs through campaign-5.kzs files are written separately
under manual_saves. The earlier probe-slot-01.kzs capture stays untouched.
KZMSP002 records the level ID and active section reported by the engine,
a timestamp, title ID, payload length and native snapshot. SHA-256 covers
the metadata and payload. Only use locally generated saves. This integrity
check cannot make an untrusted file safe.

## Test sequence

1. Save two slots at distinct locations in one section. Check both rows.
2. Load each and compare total ammo, grenades, enemy state and position.
3. Restart Last Checkpoint must still restore the factory checkpoint.
4. Quit completely, Continue, then load a slot in the same section.
5. Try a different section. The test should refuse that load.
6. Test cancelling an overwrite and deleting only a disposable slot.

Check probe-stderr.log for "manual saves:" and "manual save probe:".
The previous one-slot experiment required patching a scratch-file digest
after a restart. This version compares the live level and section instead.
Automatic section transitions and main-menu loading are pending. No PowerShell
capture is required for these five slots.
