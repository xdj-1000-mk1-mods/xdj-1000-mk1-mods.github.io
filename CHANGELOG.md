# Changelog

All versions are for the XDJ-1000 MK1 on firmware 1.13. The first enabler
(0.1.x) keeps working with every later version's `MODS.BIN` + `MODS2.BIN`; 0.2.0
adds a second enabler that can also load the mods over LINK.

## 0.3.2 (2026-12-16)

**Fixed: the 2-decimal BPM moved in jerks while the TEMPO fader moved.** The display checked its
value against the screen's own copy of the BPM, which lags behind the fader; while the fader
moved it kept falling back to x.x0 between the real values (120.47, 120.50, 120.63, 120.70 …).
It now checks against the value the pitch engine works out from the same inputs at the same moment,
so the hundredths follow the fader.

**New: pick a version on the page.** A menu above the drop area builds the latest version, the
latest with the stock 1-decimal BPM display, or 0.2.3. `./xdjmod stick --bpm 1` builds the
1-decimal variant on the command line.

- Tested in qemu: the BPM cell at several track BPMs and pitches, a TEMPO fader sweep slow and
  fast (0.3.1 fell back to x.x0 on 10 of 19 redraws in the fast sweep, 0.3.2 on none), and all
  mods together for both builds. Not yet tested on a real deck.

`MODSX.BIN` sha256 b67e4adb…, `MODS2.BIN` 66ffff9b…, `MODS.BIN` effc015d… (unchanged); 1 decimal:
`MODSX.BIN` ca7c4f4b…, `MODS2.BIN` 6eb13664…. The enabler and the restore are unchanged.

## 0.3.1 (2026-12-10)

**New: BPM with two decimals.** The BPM display shows 120.19 instead of 120.2, on the
main and the PERFORM screen, in the stock digits and colours. The value is the track's BPM
at the current pitch, worked out the same way as the firmware's own one-decimal value.
From 200 BPM up the stock display stays (it wouldn't fit in the frame).

**New: the TEMPO range is remembered.** ±6 / ±10 / ±16 % / WIDE is saved on the stick
with the other settings (UTILITY > SAVE TO USB, or automatically at the next track load)
and set again when the stick is read; linked decks without their own settings take it
over LINK. `MODSCFG.BIN` grows to 24 bytes; older versions still read it.

- Tested on a real deck, and in qemu: PERFORM and main screen, MASTER and non-master cell
  (two linked decks), pitch changes, the 200 BPM fallback; the TEMPO range saved, restored
  after a reboot and kept after a track load.

`MODSX.BIN` sha256 `e7cfb690…`, `MODS2.BIN` `450cc695…`, `MODS.BIN` `effc015d…`; the enabler
and the restore are unchanged.

## 0.2.3 (2026-12-09)

**Fixed: a deck showing another track's waveform after a long session.** On a deck
playing from its own stick while another player loaded tracks from that same stick over
LINK, the colour waveforms could get stuck on an earlier track: the small and the large
waveform showed the wrong song, and 3-BAND went blue. It didn't recover until a restart.
The cause: the deck took its colour data from a buffer the firmware also uses to answer
the other player's LINK requests, so it could pick up the other player's track.

- A deck now reads the colour data of every track it loads from its own stick straight
  from the stick (the way it already did for LINK tracks), so other players can't mix in.
- With PLAY MODE set to continue, the next track's colour data is read when the deck
  prepares that track (about 30 s before the end) and switched in when it starts.
  Tracks longer than about 11 minutes fall back to the old way at that switch; a manual
  load always reads them directly.
- Also: the first track loaded after power-on could miss its 3-BAND centre waveform.
- Also: on linked decks the large waveform could briefly show the previous track's data
  while a new LINK track loaded.
- Tested on real hardware (linked decks, the setup of the original report) and in qemu:
  two linked decks, one auto-continuing three tracks in a row while the other loaded 12 tracks from its stick;
  a 400-track library; repeated LINK loads.

`MODSX.BIN` sha256 `60246212…`, `MODS2.BIN` `89a1e0a6…`; `MODS.BIN`, the enabler and the
restore are unchanged.

## 0.2.2 (2026-12-05)

(Replaces 0.2.1, which was withdrawn: it had SAVE TO USB and the 1.18 restore, but saved
settings didn't reach the other decks yet.)

**New: saved settings reach the other decks over LINK.** A deck that has no saved
settings of its own (no stick of its own, or its stick has no `MODSCFG.BIN`) now takes
the settings saved on the linked player's stick. It does that the first time you open
UTILITY or load a track (from its own stick or over LINK), once per power-on, so changes
you make on that deck afterwards stay. A deck with its own saved settings keeps them.

- Tested on real hardware (two XDJ-1000 MK1s) and in qemu with two linked decks: no
  stick of its own (takes the settings when UTILITY opens, with no track loaded), own
  stick without a settings file (takes them at its first track load), own stick with
  settings (keeps its own), and a change made afterwards survives later LINK loads.

**New: SAVE TO USB in UTILITY.** A new last row in UTILITY saves your WAVEFORM COLOR
and PHASE METER settings to the stick right away: push, turn to **SAVE**, push. The
next time the deck starts with that stick, it starts with those settings. Before,
settings were only saved at the next track load from the deck's own stick, so a
change followed by power-off was lost.

- The save writes `MODSCFG.BIN` on the stick in the deck where you press it. A deck
  without its own stick (mods over LINK) has nothing to save to, but takes the linked
  stick's saved settings (see above).
- The automatic save at track loads still works as before.
- Tested on real hardware (XDJ-1000 MK1) and in qemu: the file on the stick holds the
  saved settings, the stick's file system checks clean, and the deck stays responsive.
- Update: rebuild on the page and replace `MODSX.BIN` and `MODS2.BIN` on the stick. No
  reflash needed.

**Changed: the stock restore is now labelled 1.18 (was 1.16).** The deck's updater
only installs files it considers newer. Enabler v2 is labelled 1.17, so a 1.16
restore might be refused on a deck running it. 1.18 is above both enablers. The
file is still Pioneer's own 1.13 with only the version label and its checksum
changed, so the deck runs plain stock 1.13 afterwards.

- **If you're on enabler v2, download the new restore** (`XDJ1000_restore_1.18.UPD`)
  and keep it instead of the 1.16 one.
- Tested on a deck (2026-12-05): enabler v2 → restore 1.18 → stock 1.13 (UTILITY shows
  1.13 again).

`MODSX.BIN` sha256 `54b5efc6…`, `MODS2.BIN` `bd83322c…`, restore `e4bfce7c…`; enabler
(`f61d2f5c…`) and `MODS.BIN` (`52e09b74…`) unchanged.

## 0.2.0 (2026-11-11)

**New: colour and 3-band waveforms for tracks loaded over LINK.** When a deck loads a
track from another player's stick, the mod now looks the track up in that stick's
rekordbox database, reads the colour and 3-band data from its analysis files over the
link, and shows them. Before, LINK tracks were stock blue.

**New enabler (v2): mods load over LINK.** A deck with the new enabler gets the mods
from **its own stick or from the linked player's stick**, whichever shows up first. One
mods stick in one deck is enough for every linked MK1 that has the new enabler.

- Tested on real hardware: an XDJ-1000 MK1 with the new enabler, mods and colour over
  LINK from another deck's stick, and with a CDJ-2000NXS as the source player.
- Tested in qemu with two linked decks: mods over LINK; a damaged file (refused); the
  other deck joining later; a track already loaded (refused until the next power-on
  with no track loaded); colour data byte-identical to the source stick's files.
- **Stick files:** the page now gives three: `MODSX.BIN` (for the new enabler) and
  `MODS.BIN` + `MODS2.BIN` (for the first enabler). Put all three on the stick: each
  deck takes the ones it understands.
- **Do I need to reflash?** Only for "mods from the other deck's stick". Colour over
  LINK also works with the first enabler: just replace the stick files. To move to the
  new enabler, build it on the page and install it like before (`XDJ1000.UPD`); the
  restore file is unchanged.
- Known limits: each LINK load reads the other stick's database and analysis files
  first, which adds a little load time (more on big libraries; not measured yet). Builds
  with stems have no tested reference in this version.

Enabler v2 sha256 `f61d2f5c…`, `MODSX.BIN` `fd14c59c…`, `MODS2.BIN` `8a4d163f…`,
`MODS.BIN` `52e09b74…` (unchanged), restore `7c8419b4…` (unchanged; replaced by 1.18 in 0.2.1).

## 0.1.3 (2026-11-10)

**Fixed: colour waveform stuck on an earlier song for tracks loaded over LINK.**
A track loaded over Pro DJ Link from another player's USB never fills the place
the colour waveform is read from, so the overview and the big waveform kept
showing the colours of the last track loaded from the deck's own stick. The same
thing happened after moving the mods stick to the other deck. Now the deck checks
that the colour data belongs to the loaded track (by comparing beat grids), and
shows the stock blue waveform when it doesn't.

- LINK tracks show the stock blue waveform; the MK1 doesn't receive colour data for
  them. For colour on both decks, keep the mods stick in the MK1 and let the other
  player load from it over LINK. Fetching colour over LINK is being looked into.
- Update: rebuild on the page and replace **`MODS2.BIN`** on your stick. `MODS.BIN`
  and the enabler are unchanged.
- Tested in qemu with two linked decks: the old build shows the previous track's
  colours, the new one doesn't (`src/mk1/link_rgb_emu.py`).

`MODS2.BIN` sha256 `2e17d033…` (page / no stems), `efe58fc7…` (with stems).

## 0.1.2 (2026-11-09)

**Fixed: the update didn't start ("Connect USB storage device into top USB port").**
The deck's updater only looks for a file named exactly `XDJ1000.UPD`. The page now
saves the enabler under that name, and the docs explain the rename for the restore
file and for `xdjmod` output. The file contents didn't change: renaming an earlier
download works too.

## 0.1.1 (2026-11-08)

First public version.

- Web page: drop the official `XDJ1000.UPD` (v1.13) and get the stick-loader enabler,
  the stock restore, `MODS.BIN` and `MODS2.BIN`, built in your browser.
- Mods: colour and 3-band waveforms (3-band from rekordbox's `.2EX`), phase meter with
  the tempo master's row (any player, also for LINK loads), WAVEFORM COLOR and PHASE
  METER saved per stick, BEAT JUMP paging; stems mixer via the command line.
- Enabler sha256 `9bc1f58e…`, restore `7c8419b4…`.
