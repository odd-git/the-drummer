# The Drummer

A virtual drummer for your DAW, as a VST3 plugin and a standalone app for Linux.
You choose a drummer, lay out the song in sections and tell each section how to
play: simpler or busier, softer or harder, which pieces of the kit, how many
fills, how much swing. The drummer follows your DAW's transport to the sample and
plays real grooves recorded by real drummers.

The Drummer is a fork of [jdrummer](https://github.com/jmantra/jdrummer) by
Justin Ehrlichman. It keeps jdrummer's SoundFont kits, pads and mixer, and
replaces its loop browser with a drummer that is generated from the
[Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove).

## What it does

- **18 drummers in 7 genres**: Rock, Songwriter, R&B, Hip Hop, Jazz, Latin and
  Electronic. Each one comes from a drummer of the Groove MIDI Dataset playing a
  set of styles, with their own patterns, fills, velocities and timing, and a
  matching kit.
- **Sections along the song.** The lane above the editor shows the sections
  with a small picture of what they play and a mark where each fill falls.
  Drag the edges to resize a section and the body to move it, double-click a
  gap to add one, right-click to rename, duplicate, refresh or delete. Gaps
  between sections are silence. A section ending with a fill lands the next one
  on a crash.
- **One editor per section.** Changes apply to every selected section
  (shift-click to select more than one):
  - five presets per drummer;
  - an XY pad from simple to complex and from soft to loud;
  - the kit pieces with their pattern variations: percussion (tambourine,
    shaker, clap), the time keeper (hi-hat, ride or toms) and kick & snare with
    half and double time;
  - fills and swing, each with a lock that keeps its value when you pick
    another preset;
  - feel (ahead of or behind the beat), ghost notes and how open the hi-hat
    is;
  - Refresh, for the same settings played another way.
- **Follow.** Send a track (a bass line works best) to the plugin's sidechain
  input and turn on Follow in a section: the kick plays where the track has a
  hit and the snare keeps the backbeat. The drummer learns a bar by hearing it
  once from start to end, so play the song once and it follows from the second
  time on. Hits are placed on the DAW's 16th-note grid, so the track has to be
  played to the click.
- **Drag to your DAW as MIDI.** Drag a section out of the plugin window and
  drop it on a track: you get a MIDI clip with exactly the notes the drummer
  plays there (all selected sections, gaps included), General MIDI drum notes
  on channel 10. The plugin also sends everything it plays to its MIDI output.
- **Linked clips in SoundCraft.** Right-click a section and pick *Link to a
  SoundCraft clip*. The plugin puts the section's notes in a MIDI clip on its
  own track and rewrites the clip every time the section changes, while you
  drag the XY pad as well. When SoundCraft plays, the clip plays those bars
  and the plugin skips them; the plugin's own Play still plays them. A linked
  section is marked SC and can't be moved or resized. *Unlink* or deleting the
  section removes the clip. If you delete or move the clip in SoundCraft, the
  section is unlinked at its next change and plays from the plugin again.
  Things to know:
  - each rewrite adds 4 steps to SoundCraft's undo history, which keeps 64;
  - a rewrite replaces whatever else is in those bars on the drummer's track;
  - a rewrite takes about a quarter of a second while SoundCraft is in use, and
    several seconds when it has sat idle or minimized for a while, because it
    then answers once a second.

  The link uses SoundCraft's control channel, which is off unless SoundCraft
  starts with a port: `soundcraft --control 7800`. To have it on every time,
  put `SOUNDCRAFT_CONTROL_PORT=7800` in a file such as
  `~/.config/environment.d/soundcraft.conf` and log in again.
- **Kit view.** Choose and search the kits, play the pads, set volume, pan,
  mute and solo for each piece. Each piece can also go to its own output for
  mixing in the DAW.
- Everything is saved with the project: drummer, sections, kit, mixer, what
  Follow heard and the window size. Undo and redo cover every edit.
- When the DAW is stopped, Play loops the selected sections at the DAW's tempo.
  In the standalone app it uses the tempo in the header.

Only 4/4 for now.

## Building on Linux

Dependencies (Debian/Ubuntu):

```bash
sudo apt install build-essential cmake git libasound2-dev libjack-jackd2-dev \
    libfreetype6-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev \
    libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libglu1-mesa-dev mesa-common-dev
```

Fedora:

```bash
sudo dnf install gcc-c++ make cmake git alsa-lib-devel jack-audio-connection-kit-devel \
    freetype-devel fontconfig-devel libX11-devel libXcomposite-devel libXcursor-devel \
    libXext-devel libXinerama-devel libXrandr-devel libXrender-devel mesa-libGLU-devel mesa-libGL-devel
```

Arch:

```bash
sudo pacman -S base-devel cmake git alsa-lib jack2 freetype2 fontconfig libx11 \
    libxcomposite libxcursor libxext libxinerama libxrandr libxrender glu mesa
```

Build:

```bash
git clone https://github.com/odd-git/jdrummer.git
cd jdrummer
git checkout drummer
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

JUCE is downloaded by CMake on the first build. The build copies
`The Drummer.vst3` to `~/.vst3`, with the kits and the drummers inside the
bundle. The standalone app is
`build/jdrummer_artefacts/Release/Standalone/The Drummer`.

To build a package instead, configure with
`-DCOPY_PLUGIN_AFTER_BUILD=OFF -DLINUX_INSTALL_SYSTEM=ON` and run
`cmake --install build`: the kits and the drummers go to
`/usr/share/the-drummer`.

The other platforms of jdrummer may still build, but the fork is only tested on
Linux.

### Checks

```bash
./build/jdrummer_render --check
```

runs the self-checks: sample-accurate timing against the transport, seeks and
loops, the drummer engine (same seed gives the same part, busier never plays
fewer notes, fills, ghost notes, pieces turned off, swing, presets and locks),
section editing, saved state, Follow, the MIDI export and linked sections.
`--soundcraft-check PORT` tests the linked clips against a SoundCraft started
with `--control PORT`, on its first track playing The Drummer. It rewrites that
track, so use a test session.
`--drummer <id> out.wav` renders one 4-bar section per preset of a drummer, and
`--snapshot ui.png` saves a picture of both views.

## Kits and drummers

The plugin looks for the `soundfonts` and `Drummers` folders in
`~/.local/share/the-drummer/`, then in `/usr/share/the-drummer/`, then inside the
plugin bundle, and uses the first folder that has files in it. To add a kit, put
its `.sf2` file next to the others in that folder.

The drummers are built from the MIDI-only package of the Groove MIDI Dataset
(`groove-v1.0.0-midionly.zip`), which is not part of this repository:

```bash
python3 -I tools/build_styles.py <path to the unpacked groove folder> Drummers
```

The script uses only the Python standard library. It drops files and bars that
do not follow the click, quantizes each performance while keeping the timing of
every hit, groups similar bars into pattern variations, collects the fills and
writes one JSON file per drummer. `Drummers/percussion.json` is written by hand.
The drummer names and descriptions are made up and do not refer to the people
who recorded the dataset.

## Credits

- [jdrummer](https://github.com/jmantra/jdrummer) by Justin Ehrlichman, GPL-3.0:
  the plugin this one is forked from, with its SoundFont playback, pads, mixer
  and kit collection.
- [Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) by
  Google LLC, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/): the
  grooves and fills of every drummer. See `Drummers/NOTICE.md` for what was
  changed.

  ```bibtex
  @inproceedings{groove2019,
      Author = {Jon Gillick and Adam Roberts and Jesse Engel and Douglas Eck and David Bamman},
      Title = {Learning to Groove with Inverse Sequence Transformations},
      Booktitle = {International Conference on Machine Learning (ICML)},
      Year = {2019},
  }
  ```
- [JUCE](https://juce.com/) and [TinySoundFont](https://github.com/schellingb/TinySoundFont)
  by Bernhard Schelling.
- SoundFonts, as collected by jdrummer:
  - [GeneralUser GS](https://schristiancollins.com/generaluser.php) by S. Christian Collins
  - [AVL Drumkits](https://www.bandshed.net/avldrumkits/) by Glen MacArthur, CC-BY-SA 3.0
  - [Hydrogen drum kits](https://sourceforge.net/projects/hydrogen/files/Sound%20Libraries/Main%20sound%20libraries/)
  - [Kor Tiny](https://www.vogons.org/viewtopic.php?f=24&t=57273)
  - SoniNeko and NIN Kit from Musical Artifacts

## License

GPL-3.0, like jdrummer. See `LICENSE`.
