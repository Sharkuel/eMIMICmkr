<p align="center"><img src="assets/banner.png" alt="eMIMICmkr: Record, Convert, Play!"></p>

# eMIMICmkr
Tool to record samples from your VST libraries, and convert them into the Pearl Mimic.

Pronunciation (e-MIMIC-maker)

Why was it created? 

Simply: Convenience for the Drummer. 

Any Pearl Mimic user is aware of the painful process of creating kit pieces, and full blown drum kits, 
specially if you want to use one of your sound libraries, without the trouble of setting up a PC/Laptop 
with a VST, loaded through a DAW. 

The open sound architecture of the Pearl Mimic allows for the user to pretty much use any sound on the module, 
and it is common knowledge that drummers use tools to record the sample velocities of their VST libraries to 
use them on their kit, but the process was painfully slow, and could take hours to build your dream kit on the Mimic: 
  1. Load up your VST in your preferred (or compatible) DAW;
  2. Load up the plugin;
  3. Setup the zones and velocities;
  4. Render the audio
  5. Open up the MIMIC Instrument Editor, and build your kit piece by piece;
  6. Save the instrument on a .mci file;
  7. Package the .mic files on a .kit file;
  8. Transfer the files to a USB pen-drive to load them up on the Mimic.  

The eMIMICmkr basically covers all those steps above with a couple of clicks, and does it at lightning fast speeds, specially on solid state drives. 

You can load your VST, have the eMIMICmkr recognize most of the keys, tweak a thing or two, and let it record the samples offline, 
build the .mci files, and load them directly on a USB drive, within a few minutes. 

eMIMICmkr hosts a drum plugin (Superior Drummer 3, BFD3, Addictive Drums and others)
and works out which MIDI note plays which kit piece and zone. It records every zone
at several velocities and builds Pearl Mimic instruments (.mci) with the layers
sorted by how hard each hit was played.

## Status

| Part | State |
| --- | --- |
| .mci format | Decoded. Reader and writer work, tested on five Editor files ([docs/mci-format.md](docs/mci-format.md)) |
| Plugin hosting | Find plugins, load one, show its window, listen to any zone |
| Kit auto-mapping | Editable note map with Roland e-drum and General MIDI presets; reading the plugin's own map not yet |
| Multi-velocity recording | Batch recording of a whole kit, hi-hat openness on CC4; awaiting a Superior Drummer 3 test |
| .mci export | In the app (`Source/Core/Mci`, `WavToMci`): every instrument type, plus the WAV-folder converter. `tools/mci` holds the Python reference implementation |

## Downloads

Every push builds the app for Linux, Windows and macOS on GitHub (Actions tab, "Build",
artifacts at the bottom of a run); a version tag such as `v1.0.0` publishes them under
Releases. To release, set the version in `CMakeLists.txt` (`project(eMIMICmkr VERSION ...)`)
and `packaging/nix/package.nix`, then push a matching tag: `git tag v1.0.0 && git push origin v1.0.0`.

| File | For |
| --- | --- |
| `eMIMICmkr-Windows-x64-Setup.exe` | Windows 10/11: installs with a Start menu entry and an uninstaller. It is unsigned, so SmartScreen may warn: click More info, then Run anyway |
| `eMIMICmkr-Windows-x64.zip` | Windows, portable: unzip and run `eMIMICmkr.exe` |
| `eMIMICmkr-macOS.dmg` | macOS 11 or newer (Apple silicon and Intel): open it and drag eMIMICmkr into Applications. It is unsigned: right-click it and choose Open the first time |
| `eMIMICmkr-macOS.zip` | The same app, zipped |

Linux comes in four forms, all built for x86-64 on Ubuntu 22.04 (glibc 2.35 or newer):

| File | For |
| --- | --- |
| `emimicmkr_<version>_amd64.deb` | Debian, Ubuntu, Mint, Pop!_OS: `sudo apt install ./emimicmkr_*.deb` |
| `emimicmkr-<version>.x86_64.rpm` | Fedora: `sudo dnf install ./emimicmkr-*.rpm`; openSUSE: `sudo zypper install ./emimicmkr-*.rpm` |
| `eMIMICmkr-x86_64.AppImage` | Any distribution: `chmod +x` it and run it (needs FUSE 2, `libfuse2` on most distributions) |
| `eMIMICmkr-Linux-x86_64.tar.gz` | The bare program, with `eMIMICmkr.desktop` and `eMIMICmkr.png` for a menu entry |

On Arch, `packaging/aur/PKGBUILD` builds `emimicmkr-git` from the latest source (`makepkg -si`
in that folder); it is ready to publish on the AUR once the repository is public. On Nix and NixOS, the
flake at the repository root builds it: `nix run github:Sharkuel/eMIMICmkr` to try it, or add
`inputs.emimicmkr.url = "github:Sharkuel/eMIMICmkr";` to your system flake and
`emimicmkr.packages.${pkgs.system}.default` to `environment.systemPackages` (yabridge is in
nixpkgs too). There is no
Flatpak: its sandbox can't reach plugins installed on the system or run yabridge's Wine.

## Building the app

You need CMake 3.22+ and a C++17 compiler. JUCE 8 is downloaded automatically.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

On Linux, install the JUCE dependencies first, for example on Debian/Ubuntu:

```
sudo apt install libasound2-dev libx11-dev libxrandr-dev libxinerama-dev \
  libxcursor-dev libfreetype-dev libfontconfig1-dev
```

On Linux, Windows plugins can run through a bridge such as yabridge, which exposes
them as VST3 plugins the app can load.

## Recording a kit

Not sure what a button does? Click **Help** (top right): while it's on, clicking any button, box or
table column shows what it does instead of running it. Click **Help** again to leave.

1. **Find plugins**, pick your drum plugin and **Load plugin**. Load a kit in the plugin window.
   Type in **Search plugins** to narrow a long list (any part of the name or maker). Drum plugins
   are listed first, other plugins below them. With yabridge, run `yabridgectl sync` after adding
   a plugin folder, then **Find plugins** again: the bridged copies land in `~/.vst3/yabridge`.
   A plugin that failed or took over 5 minutes to open is skipped; remove it from the Find plugins
   list and scan again to retry it.
   The plugin you used last reopens, with its kit, when eMIMICmkr starts. If eMIMICmkr didn't
   close normally last time (it crashed, or was killed because the plugin kept it from responding),
   it starts without the plugin instead. Hold Shift while it starts, or run `eMIMICmkr --no-plugin`,
   to skip the reopen yourself.
2. Pick the note map. **e-drum (Roland TD, hi-hat on CC4)** is the default: set the plugin's
   MIDI input map to its Roland TD preset (Superior Drummer 3: Settings > MIDI In/E-Drums) so
   the notes match and the hi-hat opens and closes with CC4. Every cell of the table can be
   edited: double-click a note to change it, untick a zone to skip it.
3. Select a row and **Listen to zone** to check the note plays the right sound. Where you click the button
   sets the velocity: its left end plays soft, its right end hard (127). The slider under it shows the
   velocity, and you can drag it or type one there. Other ways to
   build the map, since each library maps notes its own way:
   - **Learn notes**: select a row, hit the pad or key on your e-kit or MIDI keyboard (or click
     the drum in the plugin's window: the app first plays every note once and matches the click
     by sound), and the
     note is filled in and the next row selected.
   - **Find notes**: plays every note once, adds any the map lacks as "?" rows to listen to and
     name, and shows mapped rows that play nothing in red.
   - **Read plugin**: with Superior Drummer 3, BFD3, MODO DRUM, Ugritone's drums (KVLT Drums II), DW Soundworks, Addictive Drums 2 or ML Drums, reads the loaded kit straight from the
     plugin: every instrument slot, its articulations and their notes (main zones ticked). BFD3
     also gives each drum's name ("Snare AXM Open High") and library ("Crush Drums"), which fill
     Name on the Mimic and Library. Drums loaded into BFD3 slots its MIDI map leaves out (say, a
     dozen extra snares and cymbals to export at once) get free notes in BFD3's map, then the notes
     that start grooves, so they can be recorded too; save the BFD3 project afterwards only if you
     want to keep that map. MODO DRUM gives each instrument's name ("Crash 16 Custom") and
     leaves out the slots switched off in its kit. Each MODO DRUM drum has a note per hand: the left
     hand's is ticked, the right hand's is there to tick. Ugritone gives each panel's drum ("DM Custom Z17"),
     the kit name and its Midinote Settings map. DW Soundworks gives each drum's name
     ("DW TrueCast 6.5x14 Snare Drum") and kit ("DW Maple Mahogany"); its hi-hat openings, snares-off
     snare (another snare piece, unticked) and cymbal bells are there to tick. DW can put several
     drums on one note and plays them together; only the first is ticked, the others say which drum
     they share the note with: give each its own note in DW to record it alone. Addictive Drums 2
     gives the kit preset ("Black Room"), its ADpak ("Black Oyster") and the note of every
     articulation in its key map, but no drum names: type them once and they are kept by AD2's ID
     for the drum. Its cymbal slots come in as crashes, its Flexi slots as percussion, and its open
     hats fill the Mimic hat's bow and edge alike. ML Drums gives the note of every articulation in
     its MIDI map but no drum names: type them once and they are kept by ML Drums' ID for the drum.
     Its hi-hat openings are notes of their own (tip closed, edge closed, three half-opens, open), not
     pedal positions. Other VST3 plugins fill the "Name in plugin" column from their
     note names. **Open map...** also opens an SD3 preset (.sd3p) or a BFD3 kit preset (.bfd3kit)
     the same way; a BFD3 kit preset has no MIDI map, so BFD3's default "BFD 3.0" map is assumed.
     A BFD3 drum that its MIDI map gives no note (the default map has none for some cymbal slots)
     is left out: give it a note in BFD3's key map and read again.
     It also opens the MIDI map that MDL Tone's Ultimate Heavy Drums saves from Kontakt (.nka): Kontakt
     keeps no kit in its own state, so save the library's mapping and open it here. Kick, snare, six
     toms, both hi-hats, two rides and the chinas, crashes and splashes come in with their main
     articulations ticked; chokes, the tight hat, the second hat and the second kick are there to tick.
     Other Kontakt libraries keep their kit encrypted in Kontakt's state, so their default maps are
     built in: pick Eloy Drums (CasaGroove, CasaGrande), Trivium Drums, Krimh Drums, GGD Invasion or Odeholm Drums (its default map, or the other one some videos show) in the note map
     list. They follow each library's default Mapping page; if you changed it there, fix the notes here
     or with Learn.
   - **Piece** groups rows into one Mimic instrument. Typing a piece name changes that row only:
     another piece's name moves the row into it, a new name makes a new piece.
   - Pieces whose labels start with PERC (or OCTOBAN, COWBELL, SHAKER...) become Mimic percussion
     instruments with up to four zones: labels ending MAIN, SECONDARY, ADD1 and ADD2 take those
     zones, other labels fill them in order. SD3 slots that aren't drums or cymbals (octobans,
     chimes) are read this way.
   - **Name on the Mimic**, **Library** and **Image**: what the Mimic shows for each piece (the
     Editor's "Displayed Instrument Name", "Displayed Library Name" and 94x63 PNG image). Empty
     names and libraries show greyed what the Mimic gets instead (the kit name and piece; the kit
     name). Double-click to type; a library name applies to every piece from the same plugin
     library. Click an Image cell to choose, paste or capture a picture, or drop an image file on
     it; any picture is resized to 94x63. A picture from a file (chosen, dropped, or copied in a
     file manager and pasted) can also name the piece: "5x14_DW_Timeless_Timber_Maple.png" offers
     "5x14 DW Timeless Timber Maple" and "YamahaVintage.png" "Yamaha Vintage" (the Image menu's last item does it without asking). With SD3, names and pictures are remembered by SD3's ID
     for the drum and come back in every kit that uses it. Mimic kit presets find instruments by
     name, so settle the names before saving kit presets on the Mimic.
   - **Capture...**: **Capture from plugin** takes a picture of the plugin's window itself, with the
     system's own calls (no screenshot tool, and windows on top of it don't get in the way; macOS 14 or
     newer, which asks once for Screen Recording permission), and shows it in a window. If that can't be
     done, and for **Capture from the screen...** in an Image cell's menu, it takes a screenshot (with grim
     on Hyprland and Sway, Spectacle on KDE, or gnome-screenshot, scrot, maim or ImageMagick on Linux;
     built in on macOS and Windows) and shows it full screen. Drag a box
     around a piece's picture or name in the plugin's window and choose **Picture of**, **Name
     of** or **Library name**; names are read from the picture with
     [Tesseract OCR](https://github.com/tesseract-ocr/tesseract), which must be installed. Esc
     or right-click closes it.
   - **Save map...** / **Open map...**: keep a map per library as a .csv file
     (`piece,zone,note,cc4,record,hits,instrument,name,library,image`), which a spreadsheet can edit too.
   Tom rimclicks and the snare rimclick have no Roland note, so their rows start unticked.
4. Set **Most hits per zone** (default 127, spread from velocity 127 down to 1) and **Record kit**.
   With **Fit Editor limits** on, each piece records only as many hits as the Mimic Instrument
   Editor allows (kick 64, snare 300, toms 200, crashes 200, rides 300, shared across the
   piece's zones). Tick **Stock sound limits** to size them like Pearl's own instruments instead
   (kick 48, snare 140, toms 70, crashes 64, rides 112): the Mimic keeps part of every hit in
   memory, and on the stock disk kits with more glitch once several instruments are loaded. The **Hits** column shows the count per row. Double-click a Hits cell to set a zone's
   count yourself (marked *); the piece's other ticked zones share what is left.
   **Mics** picks how each hit is recorded. **One mix** (the default) records the plugin's main
   output. **Separate mics** records the close mics, the overheads and the room apart, so the Mimic's
   kit mixer can set each one like on Pearl's own kits. In the plugin, send every close mic to one
   output, the overheads to a second and the room mics to a third (Superior Drummer 3: the output of
   each Mixer channel), then pick those three outputs here. The instruments are built the way Pearl's
   are: kick, snare and toms get a close mic and a stereo room (their overheads go into the room
   pair), crashes, splashes and chinas stereo overheads and room, rides, hi-hats and percussion all
   three. Their files are 3 to 5 times bigger, but the Mimic preloads the same amount of each hit (the
first 32768 values), so the memory a kit needs stays about the same. Not tried yet on a Mimic: if yours won't play
   them apart, tick **Build them as one mix anyway**, which mixes them back into one sound when converting.
   Recording a kit again finds the hits already made: each zone folder's `recording.txt` says how
   they were made (note, pedal, velocities, mics, length, plugin). **Record what's missing** keeps those
   made the same way and records the rest, to finish a recording that stopped or after changing a few
   rows; **Record everything again** starts over. eMIMICmkr can't hear a change made inside the plugin
   (another kit piece on the same note, a mic or an effect), so after one of those record everything
   again. Either way, a zone's old hits that the new recording doesn't make are removed.
   **Zones from another library**: a library missing a zone (SD3's Metal Foundry has no snare sidestick, say)
   can borrow it from another. Record the first kit, then load the other library, type the **same kit name**,
   tick only the missing rows (same piece, Snare) and record: the new hits join the piece's folder and Convert
   builds one instrument from both. When the second recording comes from another library or plugin, the zones,
   name, library and picture recorded before stay, and the new hits are brought to their level: a zone both
   tables have (the snare's CENTER row, ticked or not) is played once at the loudest velocity recorded before
   and compared over its first quarter second; the change shows in the recording's report. With separate
   mics, record both the same way.
   **Settings...** (next to Mics) has two pages. **Kit pieces** sets defaults for each kind of piece: kick,
   snare, toms, hi-hat, ride, crashes (with splashes and chinas) and percussion. Each has its own **most hits per
   zone** (in place of the main one), **softest** and **hardest velocity**, and **longest recording**; how long its
   hits are kept in the Mimic instrument (**longest hit kept**, in place of the Pearl-like lengths: kick 2.5 s,
   snare 3 s, toms 5 s, cymbals 16 s, rides 20 s); and the **volume**, **tune** and **pan** its slot starts with
   when Build Mimic kit or the Kit editor puts that kind of instrument in a kit (an empty slot only: a slot that
   already holds something keeps its mixer settings). A piece with settings of its own is marked * in the list;
   anything left at its default (double-click a fader) changes nothing. The Hits column follows them. The
   Hi-hat page also sets **pedal openings**: how many CC4 positions each hat area (bow, edge, bell) is recorded at,
   2 to 5 (default 5). The table's hat rows change to match (with 3: CLOSED 127, OPEN1 64, OPEN2 0), and the
   converter shares them out over the Mimic's five steps (closed, closed, half, open, open) instead of repeating the
   most open. Hats whose openings are notes of their own (ML Drums) keep their rows. Its **Build as** choice can
   also, or instead, make a closed hi-hat for a 2- or 3-zone cymbal pad (a second hat pad for double bass, say):
   a ride-type instrument from each area's closed hits, bow on the bow, edge on the edge and the hat's bell on the
   bell (its edge when no bell was recorded). Built with the hi-hat it is named "<hi-hat> 3-zone"; built alone it
   keeps the hi-hat's name, and only the closed rows are recorded (openings, pedal and foot splash are skipped).
   Build Mimic kit puts it in a Ride slot, or the first free Aux or Xtra slot.
   **Files and folders** sets where Convert puts a recorded kit's Mimic files (the kit's folder,
   `<Save to>/<kit>/Mimic`, by default; or one Mimic folder, `<Save to>/Mimic/<kit>`; or every kit together in
   `<Save to>/Mimic`; or as a `.lib` folder, `<Save to>/<kit>/<kit>.lib` or `<Save to>/Mimic/<kit>.lib`, which the
   Mimic's own import (Settings > Files) takes as a whole without renaming), how instrument names are written on the Mimic and in the .mci file names (as typed, UPPER,
   lower or Title Case; the library name before or after it; shortened to a number of characters, the name giving
   way before the library, and two names that come out the same numbered 2, 3...), and whether a recorded kit's WAV
   hits are deleted once all its Mimic files built (off by default; Convert WAV folder never deletes anything, and a
   kit without its hits can't be finished with Record what's missing).
   **Theme** sets the app's colours, as Mimic OS 2's Settings > THEME does: Dark or Light, and a palette (the app's
   own look, the default; Pearl; Anthropic; or a palette of the Noctalia shell: Noctalia, Ayu, Catppuccin, Dracula,
   Eldritch, Gruvbox, Kanagawa, Nord, Rose Pine, Tokyo Night). A pick shows at once and is kept for next time.
5. When the recording ends, the app asks whether to convert the WAV files to Mimic instruments now.
   **Convert** builds them into `<Save to folder>/<kit name>/Mimic/` and opens that folder;
   **Choose folder...** builds them anywhere else, such as a USB stick for the Mimic (remembered for next time);
   **Not now** leaves the WAV files for **Convert WAV folder...** later.

**Queue...** (under Record kit) records several kits one after another, say overnight. Load a kit in
the plugin, set its rows and name here, and **Add this kit**; then the next kit, and so on. Each queued
kit keeps the plugin's whole state and the rows, in `<Save to folder>/Queue/`. **Record the queue**
loads each kit in the plugin in turn, waits until it sounds (up to 5 minutes while it loads its samples),
records it with the export settings as they are then, and converts it into its `Mimic/` folder. A kit
leaves the queue once it's done, and a queue that stopped carries on where it was, keeping the hits
already recorded. Afterwards the plugin gets its own kit back, and `Queue/last run.txt` says how each
kit went. Superior Drummer 3 and BFD3 keep the loaded kit in their state; with another plugin, check
that a queued kit really comes back before leaving a queue overnight.

**Send to Mimic** (with [Mimic OS 2](https://github.com/Sharkuel/Pearl-Mimic-OS-2.0)): its
mimic-share puts the Mimic's Instruments and Kits folders on the computer as `~/Mimic`, over a USB
Ethernet adapter. When that drive is there, the question after a recording also offers **Send to
Mimic**: it converts as Convert does, then copies the instruments to
`Instruments/eMIMICmkr/<kit name>/` on the Mimic, and **Build Mimic kit** offers **Build and send to
Mimic**, which sends the kit (as `Kits/[U] <kit name>.kit`) along with its instruments. Instruments
that found no slot in the kit (a second hi-hat, a fifth tom) are sent too: Mimic OS 2 plays them as
extras, beyond the 26 slots, once one is put on a free input (HOME page's +, or EXTRAS). The Mimic
shows them about 10 seconds after the copy, with no restart. Each file is copied under a hidden name
the Mimic ignores, checked, then renamed into place; files already there with the same bytes are
skipped. If the drive is mounted somewhere else (SSHFS-Win on Windows, macFUSE on macOS), pick that
folder once with **Choose folder...** (or as the output of **Convert WAV folder...**): any folder
holding `Instruments` and `Kits` is taken as the Mimic and remembered. Without it, nothing changes:
USB sticks work as before.

**Convert WAV folder...** builds Mimic instruments from one or several folders (or a .zip) of WAV hits in
the layout below, such as a kit you recorded yourself or a WAV library, into a `Mimic`
folder inside it.
A piece folder (the one holding its zone folders) may hold `mimic.txt` (`name: ...` and
`library: ...` lines) and `mimic.png` (94x63); recordings get them from the table, and the
converter puts them in the instrument.

**Build Mimic kit...** makes a Mimic kit preset (`.kit`) from `.mci` files (pick them, or the
folder holding them). It starts from one of your own Mimic kits, picked once and remembered
(**Other kit to start from...** changes it), so its pad and trigger settings and its mixer
carry over; the instruments go in its slots (kick, snare, hi-hat, ride, toms smallest first,
crashes, then Aux and Xtra), every other slot is emptied, and each channel is panned to the
centre. The kit is written next to the instruments as `<kit name>.mdp/[U] <kit name>.kit`,
the way the Mimic stores its own. The Mimic finds a slot's instrument by its name and library,
so keep the `.mci` files as they were made, and copy them to the Mimic along with the kit.

Both Build Mimic kit and the Kit editor say how much memory the kit asks of the Mimic: the start of
every sample it preloads (about 107 KB per wave cell), against Pearl's own 105 kits, which preload 88 to
169 MB. Green is within that, yellow up to a quarter past Pearl's biggest kit, red beyond, where a kit may
glitch (how far past it a Mimic still plays clean hasn't been tried). The Kit editor finds the instruments
of an opened kit among the .mci files beside it, as Build Mimic kit leaves them; any it can't find are
listed as not counted.

**Kit editor** (in the BUILDER box) opens a page to edit a Mimic kit: **Open kit...** one of
yours, or **New kit...** to start an empty one from one of your kits (its pad settings carry
over). Drop a `.mci` on any of the 26 slots (or double-click a slot to pick one), or **Fill from
folder** to place a whole folder as Build Mimic kit does. For the selected slot you can turn it
on or off, set its volume and tune, and each mic's level, pan and mute; **Centre all pans** centres
every mic in the kit. Double-click a fader to reset it. **Save** writes over the kit, or saves a
new one beside it when you changed its name; **Save as...** asks for a folder.

**Cell editor** (in BUILDER) opens a Mimic instrument (`.mci`) cell by cell, as Pearl's
Instrument Editor shows it: each zone (with the pad zone that plays it), its velocity layers, and
their round robins. Click a cell to hear it. Open a second instrument on the right to take from:
**Copy zone** puts the zone picked there in place of the zone the same pad zone plays (a better
rimshot), or adds it when there is none (the sidestick a library lacks, from a similar drum in
another); **Copy cell** adds the cell picked there to the layer picked on the left. **Add WAVs...**
adds WAV hits (44.1 kHz) to the picked layer, **Remove cell** takes one out (a layer left empty
goes). **PICKED ZONE** tunes the zone picked on the left: **Pitch** in semitones (by resampling, so up
is also shorter, as the Mimic's tune knob) and **Gain** in dB, both applied when saving and heard when
you let go of the fader. **Auto match** sets them for a zone taken from the instrument open on the
right, so it sits here as it sat there: both instruments' centers (or another pad zone they share)
are measured, pitch from how the head rings and loudness over the first quarter second of the hardest
layer, and the zone moves by the difference. **Reset** puts both back to 0. **Picture...** gives the
instrument the picture the Mimic shows (PNG or JPEG, fitted to 94x63 on black as Convert does), so a
converted piece gets one without converting it again. Both
instruments need the same channels (one mix, or the same separate mics). **Save** writes over the
file, **Save as...** to a new one; everything else in the instrument stays as it was.

**Play...** (under the selected slot) plays its instrument on the PC the way the Mimic does: pick an
articulation and a velocity and press **Hit** (each hit takes the layer's next round robin), or
**Play every layer** to hear them soft to hard. It lists each layer's level and flags a layer louder
than the one above it, or more than 6 dB above the one below, so a bad layer shows up before you copy
anything over. With no instrument found for the slot, it asks for any `.mci`.

Hits are recorded offline at 44.1 kHz, mixed to centred mono from the plugin's main output,
and saved as 32-bit float WAVs (so a hit louder than full scale isn't clipped) under `<Save to folder>/<kit name>/` (Documents/eMIMICmkr unless you pick another with **Change...**), one folder per zone, in
the layout the converter reads (below). Each hit runs until it has rung down to 90 dB below
its own peak (or to -100 dBFS), up to 30 s, so soft hits keep their whole tail too. The hi-hat is recorded at five pedal positions
(CC4 127, 96, 64, 32, 0) on both bow and edge, plus the pedal chick. With separate mics each WAV holds
five channels: close (the close-mic output averaged to mono), overheads left and right, room left and right.

`cmake --build build --target eMIMICmkr_tests` builds a check of the recorder against a
stand-in plugin; `tests/test_batch_recording.py` runs it and converts the result.
Every push runs these checks on GitHub (`.github/workflows/tests.yml`): both C++ test programs, the
Python tests, and Mimic OS 2's own reader opening what eMIMICmkr writes.

## The .mci tools

`tools/mci/mci.py` reads, writes and builds Mimic instruments, with no dependencies
beyond Python 3. To run its tests against your own Editor files:

```
pip install pytest
MCI_SAMPLES=/path/to/folder/with/mci python3 -m pytest tests
```

### Converting rendered WAVs

The app turns hits rendered by SDSE, a similar tool or its own batch recorder into Mimic
instruments, with no Python needed (`emk::WavToMci` in `Source/Core`). It reads a zip or a
folder laid out one folder per zone, with files named
`<piece> - <ZONE> - <hit>v<velocity>.wav`, and writes one `.mci` per kit piece. Several
folders given together (say a ride's `BOW`, `BELL` and `EDGE` folders, or several kit
pieces) are read as one input, their files named relative to the folder holding them all,
so they convert exactly like that folder would; a single zone folder converts on its own too.
A .zip among several inputs is skipped: convert it on its own.

Each zone's hits are sorted by velocity and split into velocity layers of about 4 to 6
round robins: 6 on snare heads and rims, 5 on tom heads and rims, 4 on kicks, sidesticks,
rimclicks and cymbals. That makes round(hits / round robins) layers, from 1 to 20; when a
zone has more than 6 hits per layer to fill, it keeps an even spread of velocities. Hi-hats
keep 8 layers of up to 32 hits.

A hi-hat's bell (`HATS BELL`: Superior Drummer 3's hatsBellTrig, recorded at the same five
openings as the bow and edge, or a BFD3 hat's bell: ClosedB to OpenB, or a Bell Tip recorded closed) goes in the hat's third pedal zone, which Mimic OS 2 plays on
the bell of a 3-zone hi-hat pad (`type hihat3`, "Hi-hat 3" on its trigger screen).

Cymbals with a bell become 3-zone ride-type instruments, the rest 2-zone cymbals, and a
choke sound is made from the hardest edge hit when none was recorded. A bell recorded both with the
stick's tip (`BELL TIP`, Superior Drummer 3's BT, ticked by default on rides) and its shank (`BELL`, SD3's
BL) becomes one bell: the tip hits play from velocity 1 to 64 and the shank hits from 65, so a soft
bell hit sounds like the tip and a hard one like the shank. Kicks, snares and
toms are recognised too, and SDSE hi-hat folders become a Mimic hi-hat (add `--hat-as-ride` for
a 3-zone ride-type version as well). WAVs must be 44.1 kHz.

Each hit is cut to a length that suits the piece and faded out to silence: kicks 2.5 s;
snares, hi-hats and percussion 3 s; toms 5 s; cymbals 16 s; ride-type cymbals (with a bell)
20 s; open and half-open hi-hats and foot splashes 8 s. Percussion that rings like something
else takes its length: a tam-tam or gong 16 s like a cymbal, a timp-tom or floor 5 s like a tom. Cymbals, rides and open hi-hats fade
over the second half of that length, so the fade blends into
their own ring instead of sounding like a cutoff; the rest fade over their last half second.
Shorter hits are left as they are. `--full-length` keeps every tail as recorded.

Five-channel WAVs (the recorder's separate mics) become instruments with Pearl's mic layout for
the type, described in [docs/mci-format.md](docs/mci-format.md#separate-mics); `--mix-mics` mixes them
into one sound instead.

Each instrument is then turned up (or down) as a whole so its loudest hit peaks at -1 dBFS,
as SDSE's are. Quiet libraries play as loud as the rest, and the balance between soft and
hard hits stays as recorded.

Instruments use the Instrument Editor's wave-cell limits. "Stock sound limits" in the app, or
`--stock-limits`, uses the sizes of Pearl's own instruments instead, for kits that glitch when
many instruments are loaded. `--cells-percent N` builds each instrument with that share of its
limit (and of the 32 hits per hi-hat articulation).

A snare's shallow rimshots (zone labels with `SHALLOW`, or `RIMSHOT SIDE`) fill the Mimic's
Rim Shot Side zone. Most libraries have none; then each rimshot is mixed 50/50 with the rim
click (or, without one, the head hit) nearest its velocity, so that zone still plays.
A snare's `EDGE` hits (near the edge of the head) fill its Side zone. `OFF CENTER` hits have
no Mimic zone and are left out, so they don't mix into the center hits.
Snare `EDGE` hits are ticked by default, and Superior Drummer 3's Rimshot Edge (`MR`) records
as `RIMSHOT SHALLOW`: on Mimic OS 2, xplay blends Side with the center hits and Rim Shot Side
with the rimshots, by where the pad is hit.

The converter also runs headless, from the `eMIMICmkr_mci_tests` console tool:

```
cmake --build build --target eMIMICmkr_mci_tests
build/eMIMICmkr_mci_tests_artefacts/Release/eMIMICmkr_mci_tests --convert "22 ZILDJIAN K Dark Medium Ride.zip" --out ~/Mimic
build/eMIMICmkr_mci_tests_artefacts/Release/eMIMICmkr_mci_tests --convert "My Kit Ride/BOW" "My Kit Ride/BELL" "My Kit Ride/EDGE"
```

Options: `--out DIR` (default: next to the input, or for several, the folder holding them all), `--name NAME` (only when the input holds
one piece), `--no-choke` (leave the Choke Ring empty), `--hat-as-ride`, `--full-length`, `--stock-limits`, `--cells-percent N` and `--mix-mics`. Run with no
arguments, the tool checks the codec and builders instead.

`tools/mci/wav2mci.py` stays as the reference implementation and takes the same options:

```
python3 tools/mci/wav2mci.py "22 ZILDJIAN K Dark Medium Ride.zip" --out ~/Mimic
```

`tests/test_cpp_converter.py` converts the same inputs with both and checks the files are
identical: metadata, RAM heads and compressed audio (so far byte for byte). Set
`EMIMICMKR_MCI_TESTS` to the tool's path when the build folder is not `./build`, and
`MCI_REAL=1` to include the real SDSE zips in `MCI_SAMPLES` (slow: the Python side takes
minutes per zip).

### Checking playback on a Mimic

`tools/mci/playcheck.py` checks, frame for frame, that a Mimic running Mimic OS 2 plays what
eMIMICmkr wrote. `make DIR` writes `Playback Check.mci` (3 s of noise). Put it in a kit's
Kick slot with the slot's effects off. Then record the Kick's output with HOME > Record
while you hit the pad a few times, a second or more apart. Last, run
`check "Playback Check.mci" TAKE.wav`, which reports any frame the Mimic dropped or played
twice, and where:

```
python3 tools/mci/playcheck.py make ~/Mimic/Instruments/eMIMICmkr
python3 tools/mci/playcheck.py check ~/Mimic/Instruments/eMIMICmkr/"Playback Check.mci" "Mimic Recordings/Take 001/03 Line Out 1 - Kick.wav"
```

## Licensing

eMIMICmkr is an independent project, not made or endorsed by Pearl or Slate Digital. Pearl, Mimic
and Mimic Pro are their owners' trademarks.


eMIMICmkr is GPLv3. JUCE 8's open-source licence is AGPLv3, so the app as a whole is
distributed under AGPLv3 terms unless a JUCE commercial licence is used.

Converted kits contain samples owned by the plugin maker. Check your plugin's licence
before using them anywhere but your own Mimic, and never share or sell them.
