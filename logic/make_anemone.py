#!/usr/bin/env python3
"""Writes what the "Anemone" Logic project is built from:

  - a preset of the Harmonics synth for each of its eight tracks (the levels
    of the track's harmonics),
  - a preset of CircleScope for each (its mode and plane; the first track's
    also sums the other seven and has the look and the camera),
  - anemone.mid, eight tracks of one long note each, with the pitch bend
    that puts each a few cents off. Every track has the same note, KEY, so
    that one key on a MIDI keyboard plays the whole figure: a voice that
    sounds lower than that (its "note" below) gets Logic's Transposer MIDI
    effect on its track, set to note - KEY semitones. That is done by hand
    in Logic; this script can't.

The presets go where Logic lists them in each plugin's settings menu:
~/Library/Audio/Presets/<maker>/<plugin>. Change VOICES and run it again,
then load the presets again in Logic.

How the picture comes about: every track is one voice, and CircleScope adds
their points up (Sum with). Two voices turn opposite ways on the floor
(the XZ plane), which draws a rose: its petals. Voices on the upright axis
lift the petals. Each of these has a twin a few cents off, so the two beat
against each other and the figure never stops changing; the notes of the
back-turning voices are not quite two octaves up, so the rose turns.

CircleScope scales every voice to the same size, so how large a harmonic is
can only be set against the other harmonics of its own voice: that is what
the levels are for.
"""
import os, plistlib, struct, time

SCENE = "Anemone"
ROOT = 33            # A1, 55 Hz
KEY = ROOT + 24      # A3: the note in every region, and the key to play
MINUTES = 5

# note: the MIDI note the voice sounds at (KEY, less its track's Transposer) and cents off. harm: harmonic number -> level (-1..1).
# mode: quad (a harmonic is a circle) or axis (it moves along one axis).
# plane: xy, yz or xz, and rot, degrees about x, y and z. A plane turned
# 180 about x makes its circles turn the other way.
VOICES = [
    dict(name="Petals",          note=ROOT,      cents=0,  harm={1: 1, 24: .12},  mode="quad", plane="xz"),
    dict(name="Petals back",     note=ROOT + 24, cents=2,  harm={1: 1},           mode="quad", plane="xz", rot=(180, 0, 0)),
    dict(name="Lift",            note=ROOT,      cents=0,  harm={5: 1},           mode="axis", plane="xy"),
    dict(name="Lift twin",       note=ROOT,      cents=3,  harm={5: .6, 10: .5},  mode="axis", plane="xy"),
    dict(name="Petals twin",     note=ROOT,      cents=5,  harm={1: 1, 36: .08},  mode="quad", plane="xz"),
    dict(name="Petals back twin", note=ROOT + 24, cents=-3, harm={1: 1, 2: .15},  mode="quad", plane="xz", rot=(180, 0, 0)),
    dict(name="Frill",           note=ROOT,      cents=6,  harm={10: 1, 15: .4},  mode="axis", plane="xy"),
    dict(name="Sway",            note=ROOT,      cents=-4, harm={5: 1, 20: .3},   mode="axis", plane="xy"),
]

# What the first track's CircleScope shows the sum with.
LOOK = dict(window=220.0, afterglow=350.0, brightness=140.0, blur=3.0, viewyaw=35.0, viewpitch=25.0)

# The scene's colours, by pitch: place 0..1 (20 Hz to 20 kHz), then r, g, b.
COLOURS = [(0.00, .55, .10, .60), (0.10, 1.0, .25, .45), (0.16, 1.0, .75, .35),
           (0.25, .60, 1.0, .70), (0.40, .30, .80, 1.0), (1.00, .30, .40, 1.0)]

HERE = os.path.dirname(os.path.abspath(__file__))
PRESETS = os.path.expanduser("~/Library/Audio/Presets")


def fourcc(s):
    return struct.unpack(">I", s.encode("ascii"))[0]


def juce_state(xml):
    data = xml.encode("utf-8")
    return b"VC2!" + struct.pack("<I", len(data)) + data + b"\0"


def write_preset(maker, plugin, kind, subtype, manufacturer, name, xml):
    folder = os.path.join(PRESETS, maker, plugin)
    os.makedirs(folder, exist_ok=True)
    preset = {
        "data": bytes(12),                      # no AU parameter values: the state below has them all
        "jucePluginState": juce_state(xml),
        "manufacturer": fourcc(manufacturer), "subtype": fourcc(subtype), "type": fourcc(kind),
        "name": name, "version": 0,
    }
    path = os.path.join(folder, name + ".aupreset")
    with open(path, "wb") as f:
        plistlib.dump(preset, f)
    return path


def params(values):
    return "".join('<PARAM id="%s" value="%s"/>' % (k, repr(float(v))) for k, v in sorted(values.items()))


# ---------------------------------------------------------------- Harmonics
def harmonics_xml(voice):
    slots, root = 257, 128
    amps = [0.0] * slots
    for n, level in voice["harm"].items():
        amps[root + n - 1] = level
    centre = [0.707107] * slots
    table = lambda t: " ".join("%.6f" % v for v in t)
    p = dict(attack=400.0, release=1500.0, volume=1.0, weight=0.0, tilt=1.0, center=8.0, width=2.0, amount=1.0,
             spread=0.8, reach=16.0, glide=0.0, spectrum=3.0, panCurve=0.0)
    return ('<?xml version="1.0" encoding="UTF-8"?> <Harmonics>%s<Tables amps="%s" panL="%s" panR="%s"/><MidiLearn/></Harmonics>'
            % (params(p), table(amps), table(centre), table(centre)))


# --------------------------------------------------------------- CircleScope
SCOPE_DEFAULTS = dict(
    mode=0, window=60, delay=12.5, colour=0, layout=0, afterglow=250, brightness=100, contrast=100, blur=4,
    lowcut=20, highcut=20000, guides=1, test=0, blend=0, layer=0, divide=0, swingmotion=0, swingrate=1,
    swingsync=1, plane=0, planerotx=0, planeroty=0, planerotz=0, viewyaw=0, viewpitch=0, viewroll=0,
    posx=0, posy=0, posz=0, fieldfade=45, fieldlock=1, fieldspeed=1, fieldvolume=1, fielddensity=50,
    fieldshape=0, fieldeq=0, fieldeqwidth=2, fieldfocus=0, fieldaperture=0, camx=0, camy=0, camz=0,
    alpha=100, fieldpolarity=1, fieldinterfere=0, fieldsaturation=0, fieldspan=4, invert=0,
    **{"netstream%d" % i: 0 for i in range(1, 17)})

MODES = dict(quad=0, delay=1, swing=2, axis=3, field=4)
PLANES = dict(xy=0, yz=1, xz=2)


def instance_id(k):
    return "a2e3020%d5c1e4f6b9d7a000000000%03d" % (k % 10, k)


def scope_xml(k, voice, stamp):
    p = dict(SCOPE_DEFAULTS)
    rot = voice.get("rot", (0, 0, 0))
    p.update(mode=MODES[voice["mode"]], plane=PLANES[voice["plane"]], layout=3, guides=0,
             planerotx=rot[0], planeroty=rot[1], planerotz=rot[2])
    if k == 0:
        p.update(LOOK)
    others = ",".join(instance_id(j) for j in range(len(VOICES)) if j != k) if k == 0 else ""
    line = lambda n, f: ",".join("%.4f" % f(i) for i in range(n))
    return ('<?xml version="1.0" encoding="UTF-8"?> <STATE instanceId="%s" sumWith="%s" fieldCurve="%s" fadeCurve="%s" '
            'showCurve="%s" colourScale="%s" colourScaleChanged="%d" stereo="0" stereoDepth="100" stereoRate="8">%s</STATE>'
            % (instance_id(k), others,
               line(16, lambda i: 0.15 + 0.7 * i / 15), line(16, lambda i: 1 - i / 15), line(16, lambda i: i / 15),
               ",".join("%.4f" % v for stop in COLOURS for v in stop), stamp, params(p)))


# ---------------------------------------------------------------------- MIDI
def varlen(n):
    out = [n & 0x7f]
    while n > 0x7f:
        n >>= 7
        out.append((n & 0x7f) | 0x80)
    return bytes(reversed(out))


def midi_track(events):
    data = b"".join(varlen(dt) + ev for dt, ev in events) + b"\x00\xff\x2f\x00"
    return b"MTrk" + struct.pack(">I", len(data)) + data


def write_midi(path):
    ppq, bpm = 480, 120
    length = MINUTES * bpm * ppq
    name = lambda s: b"\xff\x03" + varlen(len(s.encode())) + s.encode()
    tracks = [midi_track([(0, name(SCENE)), (0, b"\xff\x51\x03" + struct.pack(">I", 60000000 // bpm)[1:]),
                          (0, b"\xff\x58\x04\x04\x02\x18\x08")])]
    for k, v in enumerate(VOICES):
        bend = max(0, min(16383, 8192 + round(v["cents"] / 200.0 * 8191)))   # the synth bends 2 semitones
        tracks.append(midi_track([
            (0, name(v["name"])),
            (0, bytes([0xC0, 0])),               # a program, so Logic makes it an instrument track
            (0, bytes([0xE0, bend & 0x7f, bend >> 7])),
            (0, bytes([0x90, KEY, 127])),
            (length, bytes([0x80, KEY, 0])),
        ]))
    with open(path, "wb") as f:
        f.write(b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), ppq) + b"".join(tracks))
    return path


if __name__ == "__main__":
    stamp = int(time.time() * 1000)
    for k, v in enumerate(VOICES):
        label = "%s %d %s" % (SCENE, k + 1, v["name"])
        print(write_preset("Harmonics Synth", "Harmonics", "aumu", "Hrmn", "Hsyn", label, harmonics_xml(v)))
        print(write_preset("CircleScope", "CircleScope", "aufx", "Crc1", "Cscp", label, scope_xml(k, v, stamp)))
    print(write_midi(os.path.join(HERE, "anemone.mid")))
