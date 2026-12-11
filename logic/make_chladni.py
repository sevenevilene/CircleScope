#!/usr/bin/env python3
"""Writes what the "Chladni" Logic project is built from, for the same eight
tracks as Anemone (see make_anemone.py, which this borrows from): a preset
of the Harmonics synth and one of CircleScope for each track (load
"Chladni N ..." on track N's two plugins), and chladni.mid, the chords.
To put the chords in the project: delete its regions, select track 1 with
the playhead at the start, and in Logic's All Files browser select
chladni.mid and press Import (without the tempo).

How the picture comes about: every CircleScope is in the Field mode, flat on
the XY plane (Volume off), and the first sums the other seven with Interfere
on. A sine wave makes a square grid of standing waves on its plane. The same
tone on planes turned 0, 30 and 60 degrees about z adds up to a figure with
twelve-fold symmetry, like a quasicrystal; the third harmonic does the same
at 15, 45 and 75 degrees, and the two tracks that sound two octaves up add
fine detail at half strength (Polarity 0.5). The "Seen" curve falls, so what
shows is where the sum is still: the sand of a Chladni plate.

Lock to wave makes it a slow-motion picture of one period of the first
track's note. The harmonics swing at different rates through that period,
so the figure goes through a cycle of shapes; Field speed is how fast.
Window is the zoom: a shorter one makes everything larger. A higher note
makes it finer, as a higher pitch does on a real plate.
"""
import os, time
import make_anemone as base

SCENE = "Chladni"

# harm: the synth's harmonics. turn: the plane's turn about z, in degrees.
# strength: the instance's Polarity. Tracks 2 and 6 have no Transposer, so
# they sound two octaves above the others. cents: how far off the track is
# tuned (a pitch bend in the MIDI file): the Thirds are a little sharp, so
# they slide against the Plates and the cycle of shapes never quite repeats.
VOICES = [
    dict(name="Plate",       harm={1: 1}, turn=0),
    dict(name="Grain",       harm={1: 1}, turn=0,  strength=0.5),
    dict(name="Plate 30",    harm={1: 1}, turn=30),
    dict(name="Plate 60",    harm={1: 1}, turn=60),
    dict(name="Third 15",    harm={3: 1}, turn=15, cents=4),
    dict(name="Grain 45",    harm={1: 1}, turn=45, strength=0.5),
    dict(name="Third 45",    harm={3: 1}, turn=45, cents=4),
    dict(name="Third 75",    harm={3: 1}, turn=75, cents=4),
]

# The first track's instance draws the sum, so these are the scene's.
LOOK = dict(window=25.0, afterglow=60.0, brightness=100.0, blur=0.0, viewyaw=0.0, viewpitch=0.0)

# Sand: pale, a little warmer for low notes than for high ones.
COLOURS = [(0.00, 1.0, .82, .60), (0.20, 1.0, .90, .75), (0.45, .95, .95, .90), (1.00, .80, .90, 1.0)]

POINTS = 16
SEEN = [max(0.0, 1 - i / 2.5) for i in range(POINTS)]           # only where the wave is nearly still: thin lines
FADE = [1.0] * POINTS                                           # not used: Field fade is 0, the plate has no rim
EQ = [0.15 + 0.7 * i / (POINTS - 1.0) for i in range(POINTS)]    # not used: the Field EQ is off


def scope_xml(k, voice, stamp):
    p = dict(base.SCOPE_DEFAULTS)
    p.update(mode=base.MODES["field"], plane=base.PLANES["xy"], planerotz=voice["turn"], layout=3, guides=0,
             fieldvolume=0, fieldinterfere=1, fieldpolarity=voice.get("strength", 1.0), fieldsaturation=0,
             fieldlock=1, fieldspeed=1.0, fieldfade=0, fieldshape=0, fieldeq=0)
    p.update(LOOK)      # on all of them, so any one of them shows the same if it is made to sum
    n = len(VOICES)
    others = ",".join(base.instance_id(j) for j in range(n) if j != k) if k == 0 else ""
    line = lambda values: ",".join("%.4f" % v for v in values)
    return ('<?xml version="1.0" encoding="UTF-8"?> <STATE instanceId="%s" sumWith="%s" fieldCurve="%s" fadeCurve="%s" '
            'showCurve="%s" colourScale="%s" colourScaleChanged="%d" stereo="0" stereoDepth="100" stereoRate="8">%s</STATE>'
            % (base.instance_id(k), others, line(EQ), line(FADE), line(SEEN),
               ",".join("%.4f" % v for stop in COLOURS for v in stop), stamp, base.params(p)))


# The chords, four bars each, over and over. root: the note of the six low
# tracks, written two octaves above where it sounds (their Transposers take it
# down). upper: the notes of the two Grain tracks, which sound as written.
# The picture is locked to the root, so it is the root that sets how fine the
# figure is; the upper notes are not whole multiples of it, so their part of
# the figure drifts and shimmers instead of standing still.
CHORDS = [
    dict(name="Am", root=57, upper=(60, 64)),     # A   | C E
    dict(name="F",  root=53, upper=(57, 60)),     # F   | A C
    dict(name="C",  root=60, upper=(64, 67)),     # C   | E G
    dict(name="G",  root=55, upper=(59, 62)),     # G   | B D
]
BARS_PER_CHORD = 4
ROUNDS = 10
GRAINS = [k for k, v in enumerate(VOICES) if v["name"].startswith("Grain")]


def write_midi(path):
    ppq, bpm = 480, 120
    span = BARS_PER_CHORD * 4 * ppq
    name = lambda s: b"\xff\x03" + base.varlen(len(s.encode())) + s.encode()
    tracks = [base.midi_track([(0, name(SCENE)), (0, b"\xff\x51\x03" + (60000000 // bpm).to_bytes(3, "big")),
                               (0, b"\xff\x58\x04\x04\x02\x18\x08")])]
    for k, v in enumerate(VOICES):
        bend = 8192 + round(v.get("cents", 0) / 200.0 * 8191)        # the synth bends 2 semitones
        events = [(0, name(v["name"])), (0, bytes([0xC0, 0])),       # a program, so Logic makes it an instrument track
                  (0, bytes([0xE0, bend & 0x7f, bend >> 7]))]
        wait = 0
        for chord in CHORDS * ROUNDS:
            note = chord["upper"][GRAINS.index(k)] if k in GRAINS else chord["root"]
            events.append((wait, bytes([0x90, note, 127])))
            events.append((span, bytes([0x80, note, 0])))
            wait = 0
        tracks.append(base.midi_track(events))
    with open(path, "wb") as f:
        f.write(b"MThd" + (6).to_bytes(4, "big") + (1).to_bytes(2, "big") + len(tracks).to_bytes(2, "big")
                + ppq.to_bytes(2, "big") + b"".join(tracks))
    return path


if __name__ == "__main__":
    print(write_midi(os.path.join(base.HERE, "chladni.mid")))
    stamp = int(time.time() * 1000)
    for k, v in enumerate(VOICES):
        label = "%s %d %s" % (SCENE, k + 1, v["name"])
        print(base.write_preset("Harmonics Synth", "Harmonics", "aumu", "Hrmn", "Hsyn", label, base.harmonics_xml(v)))
        print(base.write_preset("CircleScope", "CircleScope", "aufx", "Crc1", "Cscp", label, scope_xml(k, v, stamp)))
