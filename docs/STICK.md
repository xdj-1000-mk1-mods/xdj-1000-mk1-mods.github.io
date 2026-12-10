# The mods stick

Get `MODSX.BIN`, `MODS.BIN` and `MODS2.BIN` from the project web page (drop your `XDJ1000.UPD`), or build them:

```bash
./xdjmod stick --upd XDJ1000.UPD [--waveform rgb|3band|blue] [--stems-screenshot PERFORM.png]
./xdjmod write --to /Volumes/MYSTICK
```

Copy all three files (or let `write` copy them) to the **root** of any rekordbox USB stick (one that
has a `PIONEER` folder). Your music and the export stay untouched.

| File | Size | Role |
|---|---|---|
| `MODSX.BIN` | 246 KB | enabler v2: all the mods in one file, read from this stick or over LINK |
| `MODS.BIN` | 1.7 KB | first enabler: installs a second loader |
| `MODS2.BIN` | 244 KB | first enabler: read by the second loader in the same insert: all the mods |
| `MODSCFG.BIN` | 20 or 24 B | **written by the deck**: your WAVEFORM COLOR, PHASE METER and TEMPO range settings |

Don't rename them. Each deck takes the files its enabler understands and ignores the rest.

**Over LINK (enabler v2):** a deck without a mods stick installs the mods from the linked
player's stick as soon as that stick shows up on the link, as long as no track is loaded
on it yet. If a track is already loaded, it waits for the next power-on.

## Using it

1. Power-cycle the deck. The mods install once per power-on, and only while **no track is loaded**.
2. Insert the stick. The mods install while the deck reads the stick (a second or two).
3. Load a track: colour waveforms, phase meter, and so on.

Mods stay until power-off, even if you pull the stick. Another stick (with or
without the files) works normally. Its own `MODSCFG.BIN` settings, if it has
one, are applied when you insert it.

## Settings file (MODSCFG.BIN)

- **Read** on every stick insert, then applied.
- **Saved right away** with UTILITY > **SAVE TO USB** (the last row): push, turn to
  **SAVE**, push. The row then shows "-" again.
- **Also saved automatically** on the next track load from the deck's own stick after you
  changed WAVEFORM COLOR, PHASE METER or the TEMPO range. If nothing changed, it's never written. After 3
  failed writes it stops trying until the next power-on.
- **Over LINK:** a deck without saved settings of its own (no stick of its own, or a stick
  without `MODSCFG.BIN`) takes the linked player's saved settings the first time you open
  UTILITY or load a track, once per power-on. A deck with its own saved settings keeps
  them. Saving always goes to the deck's own stick; a deck without one can't save.
- **Missing or damaged** means the defaults (the `--waveform` you built with, phase meter ON).
  Delete the file to reset.
- A change made right before power-off is only kept if you pressed SAVE TO USB or loaded a
  track from the deck's own stick after it.
- Pulling the stick during that brief write can damage this one file. The deck then ignores it.

## Troubleshooting

| Symptom | Check |
|---|---|
| Nothing changes after inserting the stick | UTILITY shows `1.13-MOD`? Both files in the stick **root**? Deck power-cycled, no track loaded before inserting? |
| Still nothing | `./xdjmod deck-status` over USB-B: the `loader status` line says why (`NOFILE`, `BADCRC`, `NOTSTOCK` = a track was loaded / mods already in, ...) |
| 3-BAND looks like RGB | that track has no `ANLZ0000.2EX` 3-band data: re-analyse it in rekordbox 6/7 and export again |
| Phase meter blue row has no ticks | the track has no beat grid; `deck-status` prints `pm_n` (beats found) and the deck's grid table |
| Blue waveform on a track loaded over LINK | needs the 0.2.0 stick files on the deck showing it; the source stick must be a rekordbox export with colour analysis ([MODS.md](MODS.md#colour-waveforms)) |
| Orange row mirrors your own deck | this deck is tempo master, which is how it should behave |

If you open an issue, include the `deck-status` output.
