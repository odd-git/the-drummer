#!/usr/bin/env python3
"""Builds the drummers in Drummers/ from the Groove MIDI Dataset (GMD).

    python3 -I tools/build_styles.py <path to unpacked groove/> <output dir>

GMD (CC BY 4.0, Google LLC): https://magenta.tensorflow.org/datasets/groove
The MIDI-only package is groove-v1.0.0-midionly.zip; it is not part of this
repository, only the files generated from it are.

What it does, per drummer (a GMD drummer playing a set of styles):
  * drops the files and bars that do not follow the click, and moves the bar
    start of files that begin an 8th or a beat late;
  * quantizes every file to a 16th grid (or 8th-triplets when it swings),
    keeping each hit's timing offset ("dt") so the human feel survives;
  * splits it into bars and, per row (kick & snare, hi-hat, ride, toms),
    groups similar bar patterns: the biggest groups, ordered by density,
    become the steps of that row's variation slider;
  * toms as time-keeper are not extracted: the engine moves the hi-hat
    pattern onto the toms, as the kit's "toms" choice does;
  * keeps, per variation, real bars: the most typical first, the busiest
    last, and how often each hit occurs (importance, used to thin the
    pattern at low complexity);
  * collects fills: GMD fill files plus the tom-heavy bars inside beats.

Output format (format 1), positions and offsets in quarter notes:
  { "format": 1, "id", "name", "genre", "description", "kit", "source",
    "tempo": [min, median, max], "grid": 4 | 3 (most files), "quantized": bool,
    "rows": { "kickSnare" | "hihat" | "ride":
              [ { "share": fraction of the bars, "bars": [ [ [pos, note, vel, dt], ... ], ... ],   # typical first, busiest last
                  "importance": [ [pos, note, fraction], ... ] }, ... ] },
    "fills": [ [ [pos, note, vel, dt], ... ], ... ],   # one bar, pos may be < 0 (pickup)
    "presets": [ { "name", settings... } ] }
Notes are General MIDI: 36 kick, 37 side stick, 38 snare, 42/44/46 hi-hat
closed/pedal/open, 48/45/43 toms high/mid/floor, 49/57 crash, 51/53 ride/bell.
"""
import csv, json, os, statistics, struct, sys
from collections import Counter, defaultdict

GHOST_VEL = 45          # snare hits below this are ghost notes
MAX_VARIATIONS = 5
BARS_PER_VARIATION = 10
MAX_FILLS = 40
MIN_GROUP_BARS = 3
MAX_GRID_ERROR = 0.04   # mean distance of the main hits from the grid, in beats (random timing: ~0.06)
BACKBEAT = {"rock", "punk", "pop", "funk", "soul", "gospel", "hiphop", "country", "blues", "dance", "neworleans"}

# GMD (Roland TD-11) pitch -> General MIDI
NOTE_MAP = {36: 36, 38: 38, 40: 38, 37: 37,
            42: 42, 22: 42, 44: 44, 46: 46, 26: 46,
            48: 48, 50: 48, 45: 45, 47: 45, 43: 43, 58: 43,
            49: 49, 55: 49, 52: 49, 57: 57,
            51: 51, 59: 51, 53: 53}
ROWS = {"kickSnare": {36, 37, 38}, "hihat": {42, 44, 46}, "ride": {51, 53}, "toms": {48, 45, 43}}   # ride bars also carry the hi-hat pedal
CRASHES = {49, 57}
# Loudness of each instrument's accents (90th percentile velocity) in every file:
# GMD sessions and e-kit settings differ so much that a kick can peak at 40 or at 127.
VEL_CLASSES = [({36}, 115), ({38}, 120), ({37}, 105), ({42, 46}, 105), ({44}, 85), ({51, 53}, 105),
               ({48, 45, 43}, 115), (CRASHES, 120)]
TOMS = ROWS["toms"]

# Who plays what. Names and lines are ours; the playing is GMD's.
PERSONAS = [
    # id,             name,     genre,         GMD drummer,  styles,                          default kit,         line
    ("rock-tess",     "Tess",   "Rock",        "drummer1",  ["rock", "punk"],                 "AVL_Red_Zeppelin",  "Straight-ahead rock with a punk streak."),
    ("rock-wren",     "Wren",   "Rock",        "drummer7",  ["rock"],                         "PowerKit2",         "Tight modern rock with plenty of variations."),
    ("rock-oskar",    "Oskar",  "Rock",        "drummer6",  ["rock"],                         "Power Drums",       "Heavy rock that keeps it simple."),
    ("song-hazel",    "Hazel",  "Songwriter",  "drummer7",  ["pop", "country"],               "AVL_Blonde_Bop",    "A light touch for pop and country songs."),
    ("song-ruben",    "Ruben",  "Songwriter",  "drummer5",  ["rock", "blues", "soul"],        "Room Drums",        "Unhurried grooves for blues and soul ballads."),
    ("rnb-odette",    "Odette", "R&B",         "drummer8",  ["funk", "soul"],                 "AVL Black Pearl",   "A deep, steady funk pocket."),
    ("rnb-cyrus",     "Cyrus",  "R&B",         "drummer1",  ["funk", "soul", "gospel"],       "StandardKit3",      "Funk and gospel grooves with busy fills."),
    ("rnb-bea",       "Bea",    "R&B",         "drummer7",  ["funk", "soul"],                 "AVL Blonde Bop HotRod", "Crisp, modern soul and funk."),
    ("rnb-gus",       "Gus",    "R&B",         "drummer5",  ["neworleans"],                   "Room Drums",        "New Orleans second line, shuffle and funk."),
    ("hiphop-nico",   "Nico",   "Hip Hop",     "drummer8",  ["hiphop"],                       "HipHop-1",          "Laid-back boom bap."),
    ("hiphop-juno",   "Juno",   "Hip Hop",     "drummer7",  ["hiphop"],                       "HipHop-2",          "Head-nodding hip hop with a live feel."),
    ("jazz-felix",    "Felix",  "Jazz",        "drummer1",  ["jazz"],                         "Jazz Drums",        "Swing, jazz-funk and march grooves."),
    ("jazz-ines",     "Ines",   "Jazz",        "drummer10", ["jazz"],                         "AVL_Blonde_Bop",    "Relaxed swing for small groups."),
    ("latin-paz",     "Paz",    "Latin",       "drummer5",  ["latin", "afrocuban"],           "Room Drums",        "Brazilian grooves on the kit, from samba to bossa."),
    ("latin-tomas",   "Tomas",  "Latin",       "drummer8",  ["latin", "afrobeat", "highlife"], "AVL Black Pearl",  "Afrobeat and highlife grooves that keep rolling."),
    ("latin-lucia",   "Lucia",  "Latin",       "drummer1",  ["latin", "afrocuban", "afrobeat"], "StandardKit3",    "Afro-Cuban and South American patterns with a rock drummer's punch."),
    ("latin-ade",     "Ade",    "Latin",       "drummer5",  ["reggae", "middleeastern"],      "Room Drums",        "One-drop reggae and a Middle Eastern groove."),
    ("elec-kai",      "Kai",    "Electronic",  "drummer1",  ["dance"],                        "HouseKit",          "Four-on-the-floor dance beats, quantized to the grid."),
]
QUANTIZED = {"Electronic"}   # drum-machine feel: no timing offsets
GROUP_STYLES = {             # fill pools when a persona has too few of its own
    "Rock": ["rock", "punk"], "Songwriter": ["pop", "country", "rock"], "R&B": ["funk", "soul", "gospel", "neworleans"],
    "Hip Hop": ["hiphop", "funk"], "Jazz": ["jazz"], "Latin": ["latin", "afrocuban", "afrobeat", "reggae"],
    "Electronic": ["hiphop", "funk"],
}


def read_midi(path):
    """Note-ons of a type 0/1 SMF as (beats, note, velocity)."""
    d = open(path, "rb").read()
    if d[:4] != b"MThd":
        raise ValueError("not a MIDI file: " + path)
    _, ntrk, div = struct.unpack(">HHH", d[8:14])
    pos, notes = 14, []

    def varlen(p):
        v = 0
        while True:
            b = d[p]; p += 1; v = (v << 7) | (b & 0x7F)
            if b < 0x80:
                return v, p

    for _ in range(ntrk):
        if d[pos:pos + 4] != b"MTrk":
            raise ValueError("bad track in " + path)
        end = pos + 8 + struct.unpack(">I", d[pos + 4:pos + 8])[0]
        p, t, status = pos + 8, 0, 0
        while p < end:
            dt, p = varlen(p); t += dt
            if d[p] == 0xFF:                       # meta
                ln, p = varlen(p + 2); p += ln; continue
            if d[p] in (0xF0, 0xF7):               # sysex
                ln, p = varlen(p + 1); p += ln; continue
            if d[p] & 0x80:
                status = d[p]; p += 1
            kind = status & 0xF0
            if kind in (0xC0, 0xD0):
                p += 1; continue
            a, b = d[p], d[p + 1]; p += 2
            if kind == 0x90 and b > 0 and a in NOTE_MAP:
                notes.append((t / div, NOTE_MAP[a], b))
        pos = end
    return notes


def normalize(notes):
    """Scales each instrument so its accents reach the same level in every file."""
    scale = {}
    for cls, target in VEL_CLASSES:
        vs = sorted(v for _, n, v in notes if n in cls)
        if len(vs) >= 4:
            for n in cls:
                scale[n] = target / vs[int(len(vs) * 0.9)]
    return [(t, n, max(1, min(127, round(v * scale.get(n, 1.0))))) for t, n, v in notes]


def grid_of(notes):
    """4 (16ths) or 3 (8th triplets), whichever the hits sit closer to."""
    def err(g):
        return statistics.mean(abs(t * g - round(t * g)) / g for t, _, _ in notes)
    return 3 if err(3) < 0.7 * err(4) else 4


def is_core(n, v):
    return v >= GHOST_VEL and n in (36, 38, 42, 46, 51)


def phase_score(q, r, backbeat):
    """How conventional the bar looks with its start moved by r beats."""
    score = 0.0
    for g, n, v in q:
        p = round(((g - r) % 4) * 12) / 12
        if n == 38 and v >= GHOST_VEL and backbeat and p in (1.0, 3.0):
            score += 1
        elif n == 36 and p == 0.0:
            score += 1
        elif n == 44 and p in (1.0, 3.0):
            score += 1
        elif n in (42, 46, 51) and p == int(p):
            score += 0.25
    return score


def to_bars(notes, grid, backbeat):
    """{bar index: [[pos, note, vel, dt], ...]} with pos on the grid, or None when
    the playing does not follow the file's grid (some GMD files are off the
    click). Offsets are centred on the file's median offset: what is left is
    the feel between the hits, not the session's latency. Files that start an
    8th or a beat late are moved so the backbeat falls on 2 and 4 (cymbals on
    the beat for the other styles)."""
    core = [t for t, n, v in notes if is_core(n, v)]
    if len(core) < 8:
        return None
    centre = statistics.median(t - round(t * grid) / grid for t in core)
    if statistics.mean(abs((t - centre) * grid - round((t - centre) * grid)) / grid for t in core) > MAX_GRID_ERROR:
        return None
    q = [(round((t - centre) * grid) / grid, n, v) for t, n, v in notes]
    candidates = [k / grid for k in range((4 if backbeat else 1) * grid)]
    best = max(candidates, key=lambda r: phase_score(q, r, backbeat))
    if phase_score(q, best, backbeat) < 1.25 * phase_score(q, 0.0, backbeat) + 2:
        best = 0.0
    shift = centre + best
    bars = defaultdict(list)
    for t, n, v in notes:
        u = t - shift
        g = round(u * grid) / grid
        bar = int(g // 4)
        if bar >= 0:
            bars[bar].append([round(g - bar * 4, 4), n, v, round(u - g, 4)])
    return bars


def bar_in_time(hits):
    core = [abs(h[3]) for h in hits if is_core(h[1], h[2])]
    return not core or statistics.mean(core) <= MAX_GRID_ERROR


def is_fill_bar(hits):
    toms = sum(1 for h in hits if h[1] in TOMS)
    snares = sum(1 for h in hits if h[1] == 38 and h[2] >= GHOST_VEL)
    return toms >= 3 or snares >= 8


def jaccard(a, b):
    return len(a & b) / max(1, len(a | b))


def variations(row_bars):
    """Groups bar patterns of one row; returns variations ordered simple -> busy."""
    keyed = [(frozenset((h[0], h[1]) for h in bar if h[2] >= GHOST_VEL or h[1] != 38), bar)
             for bar in row_bars]
    keyed = [(k, b) for k, b in keyed if k]
    freq = Counter(k for k, _ in keyed)
    centers, groups = [], defaultdict(list)
    for key, _ in freq.most_common():
        best = max(range(len(centers)), key=lambda i: jaccard(key, centers[i]), default=None)
        if best is None or jaccard(key, centers[best]) < 0.6:
            centers.append(key)
    for key, bar in keyed:
        groups[max(range(len(centers)), key=lambda i: jaccard(key, centers[i]))].append((key, bar))

    out = []
    total = len(keyed)
    for members in sorted(groups.values(), key=len, reverse=True)[:MAX_VARIATIONS]:
        if len(members) < MIN_GROUP_BARS:
            continue
        counts = Counter(x for key, _ in members for x in key)
        # most typical bars first (closest to the hits in at least half the bars), the busiest last
        core = {x for x, c in counts.items() if c / len(members) >= 0.5}
        typical = sorted(members, key=lambda kb: (-jaccard(kb[0], core), len(kb[1])))
        busiest = max(members, key=lambda kb: (len(kb[0]), len(kb[1])))[1]
        bars = [b for _, b in typical if b is not busiest][:BARS_PER_VARIATION - 1] + [busiest]
        out.append({"share": round(len(members) / total, 3),          # how much of the playing it is
                    "bars": [sorted(b) for b in bars],
                    "importance": sorted([pos, n, round(c / len(members), 2)] for (pos, n), c in counts.items()),
                    "_density": statistics.mean(len(k) for k, _ in members)})
    out.sort(key=lambda v: v["_density"])
    for v in out:
        del v["_density"]
    return out


def describe(line, tempos, ghost_share, prefers_ride):
    lo, hi = int(min(tempos)), int(max(tempos))
    parts = [line, f"Recorded at {lo}–{hi} BPM." if lo != hi else f"Recorded at {lo} BPM."]
    if ghost_share >= 0.6:
        parts.append("Lots of ghost notes.")
    elif ghost_share <= 0.25:
        parts.append("Few ghost notes.")
    if prefers_ride:
        parts.append("Keeps time on the ride.")
    return " ".join(parts)


def presets(rows, prefers_ride, genre):
    """Steady starts from the drummer's most played variation, the others move
    towards the busier ones. feel > 0 = behind the beat."""
    time = "ride" if prefers_ride else "hihat"
    top = lambda row: max(0, len(rows.get(row, [])) - 1)
    main = lambda row: max(range(len(rows.get(row, [None]))), key=lambda i: rows[row][i]["share"]) if rows.get(row) else 0
    up = lambda row: min(top(row), main(row) + 1)
    base = {"timePiece": time}
    return [
        dict(base, name="Steady",    x=0.3,  y=0.45, ksVar=main("kickSnare"), timeVar=main(time), fills=0.25),
        dict(base, name="Driving",   x=0.5,  y=0.7,  ksVar=up("kickSnare"), timeVar=main(time), fills=0.4),
        dict(base, name="Busy",      x=0.85, y=0.65, ksVar=top("kickSnare"), timeVar=top(time), fills=0.6, ghost=0.8),
        dict(base, name="Laid Back", x=0.35, y=0.3,  ksVar=main("kickSnare"), timeVar=up(time), fills=0.3, feel=0.3),
        dict(base, name="Big Finish", x=0.65, y=0.9, ksVar=up("kickSnare"), timeVar=top(time), fills=0.85),
    ]


def build(root, out_dir):
    rows_csv = list(csv.DictReader(open(os.path.join(root, "info.csv"))))
    os.makedirs(out_dir, exist_ok=True)
    report = []

    def fill_bars(files):
        fills = []
        for r in files:
            notes = normalize(read_midi(os.path.join(root, r["midi_filename"])))
            bars = to_bars(notes, grid_of(notes), False) if notes else None
            if not bars:
                continue
            # the bar with the most non-crash notes, plus the pickup before it
            b = max(bars, key=lambda i: sum(1 for h in bars[i] if h[1] not in CRASHES))
            hits = [h for h in bars[b] if h[1] not in CRASHES]
            hits += [[round(h[0] - 4, 4)] + h[1:] for h in bars.get(b - 1, []) if h[0] >= 3.0 and h[1] not in CRASHES]
            if len(hits) >= 4:
                fills.append(sorted(hits))
        return fills

    for pid, name, genre, drummer, styles, kit, line in PERSONAS:
        files = [r for r in rows_csv if r["drummer"] == drummer and r["style"].split("/")[0] in styles
                 and r["time_signature"] == "4-4"]
        beats = [r for r in files if r["beat_type"] == "beat"]
        quantized = genre in QUANTIZED

        parsed = [(r, normalize(read_midi(os.path.join(root, r["midi_filename"])))) for r in beats]
        parsed = [(r, n) for r, n in parsed if n]
        grids = Counter()
        for r, n in parsed:
            grids[grid_of(n)] += float(r["duration"])
        grid = grids.most_common(1)[0][0]

        row_bars, inbeat_fills, snare_vels, used_files, tempos = defaultdict(list), [], [], 0, []
        for r, notes in parsed:     # each file on its own grid: swung files keep their triplets
            bars = to_bars(notes, grid_of(notes), r["style"].split("/")[0] in BACKBEAT)
            if not bars:
                continue
            used_files += 1
            tempos.append(float(r["bpm"]))
            last = max(bars)
            for b, hits in bars.items():
                if b == last or not bar_in_time(hits):   # endings are often partial
                    continue
                if quantized:
                    hits = [h[:3] + [0.0] for h in hits]
                if is_fill_bar(hits):
                    inbeat_fills.append(sorted(h for h in hits if h[1] not in CRASHES))
                    continue
                for row, notes_in_row in ROWS.items():
                    if row == "toms":    # time kept on toms is derived from the hi-hat by the engine
                        continue
                    sel = [h for h in hits if h[1] in notes_in_row]
                    if row != "kickSnare" and any(h[1] in CRASHES for h in hits):
                        continue         # the crash took the place of the first hits: the engine adds its own
                    if row == "hihat" and all(h[1] == 44 for h in sel):
                        continue         # a pedal-only bar keeps time on the ride: it goes with it
                    if row == "ride" and sel:
                        sel += [h for h in hits if h[1] == 44]
                    if sel:
                        row_bars[row].append(sel)
                snare_vels += [h[2] for h in hits if h[1] == 38]

        rows = {row: variations(bs) for row, bs in row_bars.items()}
        rows = {row: v for row, v in rows.items() if v}

        own = fill_bars([r for r in files if r["beat_type"] == "fill"]) + inbeat_fills
        if len(own) < 12:
            pool = [r for r in rows_csv if r["beat_type"] == "fill" and r["style"].split("/")[0] in GROUP_STYLES[genre]]
            own += fill_bars(pool)
        own.sort(key=len)
        if len(own) > MAX_FILLS:
            step = (len(own) - 1) / (MAX_FILLS - 1)
            own = [own[round(i * step)] for i in range(MAX_FILLS)]

        prefers_ride = len(row_bars.get("ride", [])) > len(row_bars.get("hihat", []))
        ghost_share = sum(1 for v in snare_vels if v < GHOST_VEL) / max(1, len(snare_vels))
        drummer_json = {
            "format": 1, "id": pid, "name": name, "genre": genre,
            "description": describe(line, tempos, ghost_share, prefers_ride),
            "kit": kit,
            "source": f"Groove MIDI Dataset, {drummer} ({', '.join(styles)})",
            "tempo": [int(min(tempos)), int(statistics.median(tempos)), int(max(tempos))],
            "grid": grid, "quantized": quantized,
            "rows": rows, "fills": own,
            "presets": presets(rows, prefers_ride, genre),
        }
        path = os.path.join(out_dir, pid + ".json")
        with open(path, "w") as f:
            json.dump(drummer_json, f, separators=(",", ":"))
        report.append((pid, genre, used_files, sum(len(v) for v in row_bars.values()),
                       {row: len(v) for row, v in rows.items()}, len(own), grid, os.path.getsize(path)))

    write_percussion(out_dir)
    write_notice(out_dir)
    for pid, genre, nfiles, nbars, rows, nfills, grid, size in report:
        print(f"{pid:14} {genre:11} files {nfiles:3}  row-bars {nbars:5}  variations {rows}  fills {nfills:2}  grid {grid}  {size // 1024} KB")


def write_percussion(out_dir):
    """Hand-made percussion layers (GMD has none): one bar per variation,
    importance from the metric position (beat > 8th > 16th)."""
    def bar(spec, note):
        hits = []
        for step, vel in spec:
            pos = step / 4
            imp = 1.0 if step % 4 == 0 else (0.6 if step % 2 == 0 else 0.3)
            hits.append([pos, note, vel, 0.0, imp])
        return hits

    tamb = [bar([(4, 100), (12, 100)], 54),
            bar([(s, 100 if s in (4, 12) else 70) for s in range(0, 16, 2)], 54),
            bar([(s, 105 if s in (4, 12) else (75 if s % 2 == 0 else 50)) for s in range(16)], 54)]
    shaker = [bar([(s, 85 if s % 4 == 0 else 65) for s in range(0, 16, 2)], 70),
              bar([(s, 90 if s % 4 == 2 else 55) for s in range(16)], 70),
              bar([(s, 95 if s in (2, 6, 7, 10, 14, 15) else 50) for s in range(16)], 70)]
    clap = [bar([(4, 110), (12, 110)], 39),
            bar([(4, 110), (12, 110), (15, 70)], 39),
            bar([(4, 110), (7, 60), (12, 110), (14, 70)], 39)]
    data = {"format": 1, "tambourine": tamb, "shaker": shaker, "clap": clap,
            "comment": "bar hits are [pos, note, vel, dt, importance]"}
    with open(os.path.join(out_dir, "percussion.json"), "w") as f:
        json.dump(data, f, separators=(",", ":"))


def write_notice(out_dir):
    with open(os.path.join(out_dir, "NOTICE.md"), "w") as f:
        f.write(
            "# Drummers: attribution\n\n"
            "The drummer files in this folder (except `percussion.json`) are derived from the\n"
            "[Groove MIDI Dataset](https://magenta.tensorflow.org/datasets/groove) by Google LLC,\n"
            "licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).\n\n"
            "Changes: files and bars that do not follow the click were left out, velocities were\n"
            "scaled per file and instrument, performances were quantized to a grid (timing offsets kept\n"
            "per hit), split into bars, grouped into pattern variations, remapped from Roland TD-11 to\n"
            "General MIDI notes, and fills were extracted.\n\n"
            "The drummer names and descriptions are ours; they do not refer to the people who recorded\n"
            "the dataset. Generated by `tools/build_styles.py`.\n\n"
            "Jon Gillick, Adam Roberts, Jesse Engel, Douglas Eck, David Bamman.\n"
            "*Learning to Groove with Inverse Sequence Transformations.* ICML 2019.\n")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__.split("\n\n")[1])
    build(sys.argv[1], sys.argv[2])
