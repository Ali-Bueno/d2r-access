# D2RAccess.exe, the launcher

Why: D2RLoader runs the game offline, and Blizzard blocks offline play 30 days after the account
last reached the main menu online. Measured live: starting the unmodded `D2R.exe` and reaching the main
menu writes `"User Last Online"` in `Saved Games\Diablo II Resurrected\Settings.json`
([release-launch.md](release-launch.md), "Asked again, 2026-11-01"). The launcher does that
automatically, without sight, then starts `D2RLoader.exe`. It also offers newer releases ("Self-update" below).

Shipped in the game folder next to `D2R.exe` and `D2RLoader.exe`. Sources: `launcher/` (pure logic in
`launcher_logic.*`, tested by `tests/launcher_logic_tests.cpp`; Win32 in `launcher_system.*`; flow in
`launcher_main.cpp`). Sentences: the `launcher*` fields of `src/speech_strings.h`, all 13 languages.

## Flow

1. Game folder is the exe's own folder. Arguments (Steam's `%command%` adds the `D2R.exe` path) go to
   `D2RLoader.exe` unchanged, environment inherited.
2. No `Settings.json`: it is created with only `"First Time": 1`; one without `"First Time": 1` gets
   it, the original kept once as `Settings.json.before-d2raccess` ("First run" below). `User Last
   Online` younger than 20 days: fresh. Otherwise speak that the license is validated online (about
   half a minute).
3. A copy of neither store: outside a Steam library and not in Battle.net's list of installs,
   `%ProgramData%\Battle.net\Agent\product.db`, which names each game's folder (a Battle.net game can
   sit in any folder, so the path alone cannot tell). Nothing can validate it, so the loader starts
   at once, whatever the date's age, logged `copy of neither store`. The game's own offline limit is
   not touched. With Battle.net installed and the list unreadable, or in a format that does not name
   its own `Battle.net/Agent` folder, the normal flow runs, so a real copy keeps its validation.
   Otherwise the store app is opened if closed, on both paths (the user, 2026-11-03). A copy in a Steam
   library (`<library>\steamapps\common\<folder>`) or with `steam_appid.txt` is a Steam copy (the
   file is not installed by Steam: D2RLoader writes it at its first run, so a new player's copy
   was taken for Battle.net, reported by drg 2026-11-03): `steam.exe -silent` if not running, then up to 60 s for
   `ActiveUser`. Any other copy is a Battle.net copy: `Battle.net.exe` from the running process
   (`QueryFullProcessImageNameW`) or from `InstallLocation` of the Uninstall entry `Battle.net`
   (32-bit view); fresh path: started without arguments if not running (no signed-in check is
   known); validation: always run with `--exec="launch OSI"`, which a running app takes over and a
   closed one opens with. Failure: an error box ("could not start the game, this copy needs Steam /
   the Battle.net app open and signed in"), exit. Fresh: start the loader. Under Wine the Steam
   check is skipped whole (`Sys::UnderWine`): Steam is the host's Linux client, outside the prefix,
   so there is no `steam.exe` to open and no `ActiveUser` in the prefix registry; that wait timed
   out and the launcher exited on a fresh license (reproduced under Proton, 2026-11-09). Proton
   gives the game its Steam connection itself; the Battle.net path is unchanged.
4. Validation starts the unmodded game. Steam: `D2R.exe` without arguments, after writing a missing
   `steam_appid.txt` with the `appid` of the `steamapps\appmanifest_*.acf` whose `installdir` is the
   game folder's name (without it `D2R.exe` quits in 1.5 s and asks Steam to start it again, which
   runs the Steam launch options; measured 2026-11-03). Battle.net (a direct
   `D2R.exe` or the game's own launcher exe only opens the Battle.net app, reported 2026-11-03):
   wait up to 90 s for the `D2R.exe` it launches and open it by name. None: an error box (install
   or update the game in Battle.net first, or validate by hand: Play, main menu, close), then step 6.
5. Every 250 ms read `Settings.json`; every 1.5 s hold Escape 600 ms in the game window
   (SendInput, scan code). The window is brought forward only until it has had the focus once: from
   then on a player in another program is left there (a tester could not reach a browser to link
   their account, 2026-12-03), no key is pressed, "validation paused" is said once, and the time spent
   away does not count toward the timeout (whole wait capped at 15 min, `PlayerWaitLimitMs`). Back in
   the game, the presses resume. With the game in front, no date and no link screen after 45 s of the
   launcher's own waiting, a sentence says a screen may need the player's screen-reader OCR
   ("Account linking" below). Escape never activates Play at the main menu. When the date changes, the
   presses go on until two of them have reached the game and 5 s have passed since the first
   (`AfterNewDate`), so the title screen is passed and the online main menu is up; then release,
   `WM_CLOSE`, wait 10 s, `TerminateProcess`, speak "License validated" and start the loader. When no
   press reaches the game (Windows refused to bring it forward, logged once) it is closed 30 s after
   the date. Why (issue #8, 2026-11-15): the game writes the date on its title screen by itself, about
   2 minutes in with no key at all (measured 2026-11-16) or 21 s in on the tester's PC, whose launcher
   log has no "validating" sentence, so it never got the game forward and closed it on the title
   screen 4 s after the date. Under the loader that license still showed the 30-day modal, until the
   tester ran the game to the online main menu by hand. Here a title-screen date was enough (the
   loader reached the menu, 2026-11-16), so the cause is that tester's word; what else the game
   stores at the main menu is not known: on this PC `Settings.json` was the only file written in the
   save, Blizzard and Battle.net folders, and no Blizzard registry key changed. Verified live
   2026-11-16 with `--validate`: date 17 s after `D2R.exe` started, 4 presses and 5.8 s later the game
   closed, the loader reached the main menu with no modal.
6. Timeout (120 s of the launcher's own waiting), the game exiting by itself, or any start failure: close the game. Date 20-30 days
   old: speak that the game starts anyway and start the loader. 30 days or more, or no date at all:
   speak to check the internet and try again; no loader.

Language: `text_locale` under `[d2rloader]` in `d2rloader\config\d2rloader.toml`, else English.
Speech: PRISM from `d2rloader\plugins\d2r-access\prism\prism.dll`; silent if it cannot load. The first
sentence interrupts the screen reader, the later ones queue; the launcher waits about 70 ms per
character of what is still queued before exiting. Progress is said as it goes (the user, 2026-11-03:
silence felt like a long wait): launcher started, opening Steam / Battle.net (only when the launcher
opens it), validating, validated, starting the game.

## First run

Measured live 2026-11-03 (the user's Steam copy, the save folder moved aside so the game started as
on a new PC; the user's idea after players failed to validate). With no `Settings.json` the game shows,
after the logos and the title screen, three screens that each have one button, "Continuar", and no
Close: "Calibración gamma", "Calibración de espacio de pantalla" and "Calibración de daltonismo" (with
a "Texto a voz" checkbox), then the full intro cinematic. Escape (tap or hold) and Enter do nothing
on them; only a click on "Continuar" passes them (or a controller's A). The validation held Escape
until its timeout, and once the game stopped responding on the gamma screen (Windows' "no responde"
box after about 18 s of Escape holds). Clicking through them, then holding Escape past the cinematic,
reached the main menu and wrote `User Last Online`; no EULA or account-linking box came (this account
had accepted and linked before).

The game writes `"First Time": 1` in `Settings.json` once they are done. A `Settings.json` holding only
that key skips all three and the cinematic: title screen, main menu, date written, the game filling
in its other defaults. So the launcher writes it when the file is missing (`CreateFileW`
`CREATE_NEW`, never over an existing file, the folder created if needed; constant
`FirstRunSettings`). Verified live end to end the same day with no save folder at all: file written,
the date 15 s after `D2R.exe` started, the loader started.

A Russian player on 1.0.3 still timed out: their log had no "Settings.json missing" line, so the file
existed without the date, and their modded game showed the gamma screen. Measured here, neither a
`WM_CLOSE` on the gamma screen nor D2RLoader writes `Settings.json` on a new PC, so theirs came from
elsewhere (perhaps an older install; not known). Since then any `Settings.json` without
`"First Time": 1` gets the key (a `0` or other number becomes `1`, a missing key is added after the
`{`, nothing else changes; written through a `.tmp` file and `MoveFileExW`), the original kept as
`Settings.json.before-d2raccess` (never overwritten). Verified live with the user's old file minus
"First Time" and the date, and no `steam_appid.txt`: marked, the appid written from the manifest, the
date 16 s after `D2R.exe` started, the loader started, one launcher run.

Not covered: an account that never accepted the EULA (`EULAModal`, Accept / Cancel): online-only,
needs the player, not reproducible on the user's account; only the 45 s hint of Flow 5 points at it.

## Account linking

A Steam account never linked to Battle.net gets the game's `AccountLinkingModal` during the
validation (reported by a tester 2026-12-03): title, description, a code and a web address
(`blizzard.com/link`), then OK. Layout `game-data/global/ui/Layouts/AccountLinkingModalHD.json`: the
`UserCode` box sits right on the `Url` box; strings `AccountLinkingRequestTitle`/`AccountLinkingRequest`
in `local/lng/strings/ui.json`; code and address are filled at run time. The game is unmodded there,
so the plugin cannot read it: the launcher reads the window with Windows' own OCR
(`launcher_ocr.cpp`, `Windows.Media.Ocr` through C++/WinRT, no shipped DLL).

- Every 2 s while the date has not changed, the game is in front and Escape is not held: GDI copy of
  the client area from the screen (shrunk to `OcrEngine::MaxImageDimension`), recognized with the
  user-profile languages, else `en-US`. `FindLinkPrompt` (`launcher_logic.cpp`, tested): the line
  holding `/link` or `blizzard.com`, spaces dropped (OCR reads "BATTLE. NET"); the code is the line
  right above it when only letters, digits and dashes (4–16), upper-cased; otherwise empty and the
  sentence says to read the code with the screen reader's OCR.
- The code is read a second time (`link_code.cpp`, tested). The game draws its letters about two
  letter heights apart, and OCR read them as separate lines, joined "W" as "VV" and dropped letters
  ("WSWFVS" was "w", "SVVFV", "s"; "BHGRSP" lost its "P"). `FindCodeRow` takes the OCR words nearest
  above the address; `PackCode` finds each letter as a run of bright columns in that row (continuing
  past the words while the next letter is near), copies the letters close together on black and
  enlarges them to about 58 px; that picture is recognized again. The code is said only when its
  length equals the letters counted (`AcceptCode`); otherwise the no-code sentence.
- Seen: said once with the code spelled; again when the code changes or the player comes back to the
  game. No Escape while it is up (it could dismiss the modal), the 120 s timeout does not run. Gone
  after two readings without it; the presses resume.
- The WinRT libraries (`api-ms-win-core-winrt-l1-1-0`, `…-winrt-error-l1-1-1`) are delay-loaded
  (`CMakeLists.txt`), loaded first with `__HrLoadAllImportsForDll`; OCR is off under Wine
  (`Sys::UnderWine`), without them, or with no recognizer language: logged `OCR: …`, the flow runs as
  before with the 45 s hint. `CoIncrementMTAUsage` keeps the multithreaded apartment for the process:
  C++/WinRT caches the engine's factory, and a reading after the apartment ended crashed (seen
  2026-12-04).
- Verified live 2026-12-04 (Steam copy, windowed 1706x960): about 70 ms a reading; the logos give no
  text, then "CONECTANDO CON BATTLE. NET", the main menu's buttons and its quit box are read. A
  `--validate` run with the player switched to another window for 14 s: logged left / back, no focus
  taken, date and loader as before.
- Link screen verified live 2026-12-18 (Steam copy, 1920x1080, unlinked account): before the second
  reading the codes were said wrong ("S V V F V" for WSWFVS); after it, 3 new codes in a row were
  said right (QGCDPX, PXVDGH, GTGHDM), checked against screenshots.

## Constants

`launcher/launcher_logic.h`: `ValidateAfterDays` 20, `OfflineLimitDays` 30, `EscapeHoldMs` 600,
`EscapePeriodMs` 1500, `PollMs` 250, `WaitTimeoutMs` 120000, `CloseWaitMs` 10000, `KillWaitMs` 5000,
`SteamTimeoutMs` 60000, `GameAppearTimeoutMs` 90000, `PressesPastTitle` 2, `MenuSettleMs` 5000,
`PastTitleTimeoutMs` 30000, `ReadScreenPeriodMs` 2000, `LinkGoneReadings` 2, `ScreenHintAfterMs` 45000,
`PlayerWaitLimitMs` 900000. `launcher_main.cpp`: `BattleNetLaunch`.

## Log

`d2rloader\logs\d2r-access-launcher.log`, appended: start, language, the date's age, each step and
sentence, the result. Nothing per poll.

## Build

`D2RAccess.exe` is a CMake target; the build copies it to `D2R_GAME_DIR` best effort
(`cmake/BestEffortCopy.cmake`, warns if the folder or file is unavailable). `tools/test-release.ps1`
stages it at the zip root. The installer's desktop shortcut is the installer repo's job.

## Verified live (2026-11-01, the user, Steam copy, `--validate`)

`D2R.exe` started 10:18:27, the date written 10:18:43 (Escape held past the videos and "Press any
key", window brought forward from the background), `WM_CLOSE` closed the game in 1.4 s, "License
validated" said, D2RLoader started; the fresh path (0 days) started the loader at once.

2026-11-03, the user, Steam copy: with Steam closed the launcher opened it and went on, on the
fresh path and with `--validate`.

2026-11-09, the reporter's box (Arch, Proton Experimental, Cthulhu), launcher built from this
change: fresh path logged `under Wine: Steam is the host's client, not checked` and started the
loader; with `--validate`, `D2R.exe` started, the date changed 12 s later (the foreground window
and Escape holds work through Wine), `License validated`, loader started, `exit 0`.

2026-11-03, the user's Battle.net app (Diablo IV installed, no D2R): with the app running,
`Battle.net.exe --exec="launch Fen"` (Fen: Diablo IV's code, from bnetlauncher) started
`Diablo IV.exe` within 1 s. So `--exec` presses Play in the current app, not only selects the game
(bnetlauncher <https://github.com/dafzor/bnetlauncher> warned that some versions only select it).

## Not verified live

- Everything on a Battle.net copy of D2R: `OSI` as its `--exec` code (one source, a Lutris installer,
  <https://lutris.net/games/install/37245/view>), whether its `Settings.json` gets the same date,
  whether D2RLoader needs Battle.net open. A closed Battle.net app opened with `--exec`.
- The "app not open" boxes on both stores; the progress sentences heard in order.
- A real Battle.net copy of D2R in `product.db`: the list was read with Diablo, Diablo IV and
  Hearthstone only. Its log must not say `copy of neither store`. The path itself ran on 2026-11-06 in
  a throwaway folder with stand-in exes, Steam and Battle.net both installed: loader started, neither
  app touched, `Settings.json` unchanged.
- Rejected: `D2R.exe -uid OSI` needs a `WEB_TOKEN` that Battle.net writes under
  `HKCU\SOFTWARE\Blizzard Entertainment\Battle.net\Launch Options\OSI` and an elevated start
  (<https://github.com/shupershuff/d2r-multiboxing-without-a-script>); `-username -password` needs the
  player's credentials.
- With the date missing from `Settings.json` a failed validation counts as past the limit.

## Self-update

Port of the Path of Exile 2 launcher's updater. Sources: `launcher_update.*` (flow), `launcher_download.*`
(WinHTTP, BCrypt SHA-256), `launcher_install.*` (copy with rollback), `update_logic.*` (pure, tested by
`tests/launcher_update_tests.cpp`). Boxes: the `launcherUpdate*` fields of `src/speech_strings.h`.

Flow, at each start before the license step:

1. Skipped, logged, when the launcher has no tag (a dev build: `D2R_ACCESS_RELEASE` empty, set by
   `build.ps1 -Release` and `tools/test-release.ps1`), when `update-check=0` is in
   `d2rloader\plugins\d2r-access\settings.txt` (the plugin's Ctrl+S switch "update-check", on by
   default and so absent until changed), or when `D2R.exe` is running.
2. Download `releases/latest/download/release.json` (no API, no rate limit; 5 s): `tag`, `asset`,
   `sha256`, `notes`. Tags `test-YYYY-MM-DD[-N]` and `vYYYY.MM.DD[-N]` compare as (y, m, d, n);
   numbered tags `MAJOR.MINOR[.PATCH]` (from 1.0, 2026-11-02) compare part by part and are newer
   than every dated one; only a strictly newer tag is offered. A launcher from before 1.0 cannot read
   a numbered tag, so testers on a `test-` build get 1.0 from the installer or the zip, not offered. Any failure (offline, 404, bad JSON) is logged and the launcher goes on.
3. A Yes/No `MessageBox` (topmost) in the game's language: new and installed tag, the first 1500
   characters of the notes (only the release's news since 2026-11-02, none without a news file), and that it takes about a minute without speech. No: go on to the game.
4. Download `releases/download/<tag>/<asset>` (pinned to the tag; 10 min; the asset is `D2RAccess.zip` again, below) to `%TEMP%\D2RAccessUpdate\<tag>\`,
   check the SHA-256, extract with `System32	ar.exe -xf` (exit code checked).
5. Copy every file over the game folder. Never overwritten when they exist: any `*.toml`, and the plugin's
   `settings.txt`, `tutorial.txt` and `explored\`. Each replaced file is backed up first; the two files
   the launcher holds open, `D2RAccess.exe` and `prism.dll`, are renamed to `<name>.old`. Any failure
   restores the backups, deletes created files, moves those two back, shows a failure box and goes on
   to the game with the old version.
6. Success: an "updated" box, the new `D2RAccess.exe` starts with the same arguments, this one exits.
   At start each leftover `.old` is deleted (10 tries, 300 ms apart).

Constants: `launcher/update_logic.h`. Log lines: `update check ...` (skipped and why, installed and
latest tag), `update declined`/`accepted`, `download:`, `update: checksum`, `tar.exe exit`, `install:`,
`updated to <tag>`. Release side: `tools/test-release.ps1` writes `release.json` and uploads it with the zip.

**No launcher from 1.0.1 to 1.0.4 could install an update (found 2026-11-03).** From 1.0.1 the launcher
says "started" before `Update::Offer`, so `prism.dll` is loaded while it installs, and Windows refuses to
overwrite a loaded library: `install: cannot copy to ...prism.dll: ... being used by another process`,
then the rollback and the failure box, on every try. 1.0 said nothing before the offer. Reproduced with
the published 1.0.3 launcher in a throwaway folder; with `prism.dll` removed from it, the same launcher
installed 1.0.4 whole. A launcher built from the fix with the tag 1.0.3 installed the real 1.0.4, with
`prism.dll` in the zip (`install: 24 replaced, 0 created`, `prism.dll.old` left for the next start).
`tests/launcher_install_tests.cpp` loads a library and covers the install and the rollback.

**`D2RUpdate.zip`.** The fix cannot reach an installed launcher through itself, so `release.json` names
`D2RUpdate.zip`: the release's zip without `prism.dll`, which those launchers then never touch.
`D2RAccess.zip` stays whole for the installer and the always-latest link. The name is outside the
installer's `D2RAccess*.zip`, whose first match would otherwise be a package without PRISM. PRISM has
not changed since 1.0, and `tools/test-release.ps1` stops if it does: a new `prism.dll` must be shipped
knowingly, and reaches 1.0.1 to 1.0.4 only through the installer or the zip. Those players still go
through this zip once; from then on their launcher could install a whole one.

Verified on the published 1.0.5: the 1.0.1 and 1.0.4 launchers installed it through `D2RUpdate.zip`
(`install: 23 replaced, 0 created`). Not verified live: the boxes read by a screen reader.

**PRISM in its own folder (2026-11-08).** PRISM 0.18.3 had to ship for [Proton](proton.md). It now
lives in `d2rloader\plugins\d2r-access\prism\`, a folder no launcher up to 1.0.10 holds anything in,
so every launcher installs it as new files, and `release.json` names the whole `D2RAccess.zip` again
(`D2RUpdate.zip` is no longer made). Launchers from this change hold `prism\prism.dll` and rename it
as above. The old `d2r-access\prism.dll` stays in installed games, unused; `tools/test-release.ps1`
refuses a package with a file at that path. Not yet run: an old launcher installing this layout.

## Forcing a validation

`D2RAccess.exe --validate` validates whatever the date's age (logged `validation forced by
--validate`); the flag is not passed to the loader. It is how the validation path is tried while
the license is fresh, and a way for a player to renew it before a long time offline.
