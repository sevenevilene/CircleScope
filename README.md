# CircleScope

Stereo "circle" oscilloscope plugin (AU / VST3 / Standalone, JUCE + OpenGL),
with two ways to show many instances at once: CircleScope Wall, a grid of
scopes on one computer, and a networked cluster of screens.
Each channel is drawn as a 2D trajectory in its own square:

- **Quadrature**: x = signal, y = the same signal shifted 90° (via an FFT
  analytic signal). A pure sine is a perfect circle.
- **Delay embed**: x = s(t), y = s(t − delay). The default delay of 12.5 ms
  is a quarter period of 20 Hz, so a 20 Hz sine is a circle.
- **Swing**: the signal moves a point along an axis through the centre
  (-1 to 1), and the axis swings round in the plane, so the picture is a
  polar plot of the sound. **Swing motion** is Back and forth (a pendulum,
  180° each way) or Round (turning on and on). The axis makes one swing per
  Window length (**Once per window**), or swings at the **Rate** you set. A
  rate tied to the pitch gives a still figure: a 110 Hz tone with a round
  swing of 55 Hz is a four-petal rose; slightly off, it slowly turns. Swing
  applies to the Side by side and Overlay layouts.

- **Axis**: the signal moves a point along one axis, from -1 to 1, and
  nothing else: up and down (y) on the XY plane, in depth (z) on YZ, left and
  right (x) on XZ. One instance alone draws a line. Three of them summed
  (Sum with, see Planes), one on each plane, put three tracks on the three axes of
  space: a Lissajous figure in 3D.

- **Field**: not a curve but a field of standing waves, worked out on the
  graphics card. The picture is filled with dots that stay where they are
  and swing between the colour of their pitch and its opposite. Every tone
  in the sound makes a grid of them, each dot the opposite of its
  neighbours, and as large as the tone is low: a bass note is a few big
  dots, the highest notes are dots of a pixel, like fine noise, and a
  sound is the grids of all its tones added. **Window** is the scale: the
  shorter it is, the larger everything gets. The colours are the scene's
  (see **Colours** below): the sound is split into eight bands of pitch,
  and each takes its colour from the scale where it is positive, the
  opposite hue where it is negative, and a blend of the two in between, so
  a dot changes colour with the phase of its tone. Where bands overlap,
  their colours are averaged by strength. **Field fade** dims the field
  with distance from the instance's position.

  **Field shape** can be Rings instead of Dots. Then the instance is a
  point that its sound spreads out from in all directions: at a distance
  from it you see the sound of a moment ago, so a tone makes rings round
  it, shells in space. Two instances apart make interference patterns
  where their rings cross. As a volume the shells are thin and
  see-through, like bubbles inside each other, since a solid shell would
  hide everything in it.

  Or it can be a Spectrogram, which is no field in space but a flat
  picture on the square of the instance's plane: time across (now at the
  right edge, **Span** seconds ago at the left), pitch up (20 Hz at the
  bottom, 20 kHz at the top), and each point as bright as that pitch was
  loud then, from -72 dB to full scale, in the pitch's colour of the
  scale. The "Seen" curve says how bright each loudness is. Lock, speed,
  fade, polarity, Interfere, the EQ and Volume do nothing to it.

  Or a Spectrum: the sound as it is now, laid out by pitch round the
  instance's position, 20 Hz at the centre and 20 kHz one plane unit out
  (the edge of the square) in every direction. A tone is a circle on a
  plane and the shell of a ball in the volume, as bright as it is loud
  and in its pitch's colour; a chord is circles inside each other. It
  has Volume, Density, Focus and Aperture like the dots, and the "Seen"
  curve; the Window, fade, lock, polarity, Interfere and the EQ do
  nothing to it.

  Or Pitch dots, which are the dots themselves, standing waves, pulsing,
  cancelling and all, but sorted by pitch the same way: at each distance
  from the instance's position only the dots of the pitch that belongs
  there show, the large ones of the lowest notes at the centre and finer
  ones further out, to the finest where the field ends. **Size** (the
  Field fade slider, under another name) is how far out that is: 50 % is
  the edge of the square, 100 % twice that. It is the Field EQ with a
  fixed straight curve and the narrowest range, so it sorts in the same
  eight bands of pitch; the fade's curve and the EQ itself are not there
  to set.

  The real swing is far too fast for a screen, so **Lock to wave** works
  like a stroboscope: it takes the picture at the same point of the wave
  every frame, moved on a little each time, and the dots pulse in slow
  motion (rings move outward slowly). **Field speed** is how fast, in
  percent of real time (0 stands still). Unlocked, the picture is of the moment and flickers. The field
  fills the whole picture and is of the two channels' average, whatever
  the layout, and it runs about a tenth of a second behind the sound.

  The field has no edge: it goes on for ever, repeating like a reflection
  where the sound it is made from runs out. Field fade is what bounds it,
  to a ball round the instance's position. With the fade at 0 the volume
  is endless, the camera stands inside it, and what is far away sinks into
  the dark; a low Density lets you see further in.

  **Aperture** gives the volume a depth of field, like opening the lens
  of a camera: what is at the depth of **Focus** stays sharp (0 is the
  centre of the scene, positive nearer to you), and everything else blurs
  the more the further it is in front of or behind that. At 0 all is
  sharp. Sweep Focus to move through the block.

  **EQ by distance** gives every distance from the instance's position its
  own range of pitch. Which pitch is a curve you draw under the controls:
  distance runs to the right (the centre at the left, two plane units and
  beyond at the right), pitch upward (20 Hz to 20 kHz). **EQ width** is how
  wide the range is, in octaves. So a rising curve keeps the low notes'
  large balls in the centre and puts finer and finer ones round them, a
  falling one does the opposite, and a narrow width tunes in to the
  pattern of a single pitch. The curve is saved with the session; it is
  drawn, so the DAW cannot automate it (the width it can). With Sum with,
  the curve of the instance that does the summing goes for all of them,
  each from its own position. A
  short Afterglow keeps it crisp.

  The grid runs along all three axes of the instance's plane, so in space
  the dots are balls. With **Volume** on (the default) you see them all: a
  block of coloured balls in space, the near ones hiding the far ones, so
  turn the view (say yaw 35, pitch 25) to look into it. **Density** is how
  solid they are: low, you see deep into the block; high, only its outside.
  How solid a ball is at each point follows the amplitude, so the wave's
  shape is the ball's: a smooth tone makes soft clouds, a square wave or a
  sharp attack hard-edged blocks. The curve under Density says what is
  seen: left is where the wave is still (the gaps between the dots), right
  where it swings most, and its height how visible that is. Drag to draw
  it. A rising line, as it starts, shows the dots; a falling one turns the
  field inside out, so the dots go and the still places between them
  show, pale, like the sand on a Chladni plate. A bump in the middle shows
  only the dots' skins. It works on the planes too. Field fade carves the block down to a ball round the
  instance's position. With Volume off, only the instance's plane is drawn,
  as a cut through the balls: lighter work for the graphics card (a
  Raspberry Pi should use this). With **Sum
  with** every instance added has a field of its own, with its own
  position, turn, hue and fade, and every instance's plane shows all of
  them, added as light: an XY and a YZ plane show the same spheres cut two
  ways.

  With **Interfere** on, the instances' waves are added first and the
  sum is coloured, so they strengthen each other or cancel. **Polarity**
  is what an instance's wave is multiplied by on the way in: 1 as it is,
  -1 turned over, 0 none of it. Put the left and the right channel on an
  instance each, at the same position and plane: with both at 1 you see
  what is left of them in mono, and what is out of phase goes dark; with
  one at -1 you see only where the two differ, so a mix that is fine in
  mono goes almost black. Apart from each other, the two make fringes
  between them, like two speakers in a room. With Interfere off, a
  negative Polarity only swaps the instance's colours for their opposites.

  **Saturation** is how pure the colours are. At 0 a colour goes over to
  its opposite through grey as the wave swings, which makes much of the
  field pale; at 100 it is the one or the other, and only dark in the
  gaps between.

The **Mono** layout draws one picture, of the two channels' average. On a
mono track the plugin always draws that way, whatever the layout says: there
is no second channel to put beside it.

Colour shows instantaneous frequency, and brightness shows the trail's age.

**Colours** is the scene's colour scale: a strip from 20 Hz at the left to
20 kHz at the right (red to blue until you change it). Click it to add a
stop, drag a stop to move it, double-click one to choose its colour, and
right-click one (or drag it well off the strip) to remove it. There is one
scale for the whole scene: every instance in the host shows and edits the
same one, every mode takes its colours from it, and it is saved with the
session. A host that runs each plugin in a process of its own gives each
instance its own. **Test tone** shows 20 Hz + 60 Hz on L and
20 Hz + 60.5 Hz on R, so the two channels slowly drift apart.

## Planes

Everything above is drawn on a plane, and the plane sits in a 3D scene. So
with more tracks than one stereo pair, each track's instance can have a plane
of its own in the same space:

- **Plane** is XY (facing you, the flat picture), YZ (the side wall) or XZ
  (the floor). **Turn X / Y / Z** turn the plane further about the scene's
  axes, for any plane in between.
- **Position X / Y / Z** move the plane's centre: x to the right, y up, z
  towards you, with 1 at the edge of the picture's square. So an instance
  can be placed in space as well as turned, like a microphone on a stand.
  In a sum of curves the positions add up, like the points do.
- **View yaw / pitch / roll** are the camera, and turn the whole drawing,
  summed planes and all: yaw walks round it, pitch looks at it from above or
  below, roll turns the picture itself. At rest you look straight at XY, and
  YZ and XZ are edge on, so turn the view (say yaw 35, pitch 20) to see them.
- **The camera pad** shows in the lower left corner of the plugin's scope
  while the mouse is over it. Each control works for as long as it is held.
  **Orbit** takes the camera round the point it looks at (View yaw and
  pitch). **Look** turns it where it stands, like turning your head.
  **Move** has six arrows: right, left, up, down, and forward and back along
  the line of sight. Hold forward and steer with Look to fly through the
  scene. The camera's place is **Camera X / Y / Z**, the point it looks at
  from four units away; like the view angles they are host parameters, so a
  flight can be recorded as automation. **Reset** on the pad (or a
  double-click on it) puts the view back: straight on, at the centre, with
  no roll.
  **View** on the pad looks at the scene from a side: Front, Back, Top,
  Bottom, Left or Right, the same sides a wall cell or a node output can
  show. It sets View yaw and pitch and takes the roll off, and leaves the
  point the camera looks at where it is.
- **Stereo**, in the same View menu, draws the scene for two eyes on this
  instance's own scopes (the editor's and the full screen one, where `E`
  steps through it). The two eyes look through the same window, the flat
  picture's plane: what lies there sits on the screen, what is nearer
  comes out of it and what is further lies behind. So it shows on scenes
  with depth: a turned view, planes in space, a field as a volume.
  - **Red / cyan**: both eyes in one picture, for red and cyan glasses: the
    left eye's in red, the right eye's in cyan. What is on the screen's
    plane stays white, and the rest splits into a red and a cyan picture,
    further apart the further it is from there. The scene's own colours are
    given up for it: each eye's picture is only how bright it is.
  - **Red / blue** (last in the list): the same for red and blue glasses.
    The right eye's picture is in blue alone, and brighter, since blue is
    the dimmest colour to the eye; the green a blue glass stops anyway is
    left out, so none of it leaks through the red one. What is on the
    screen's plane is magenta.
  - **Wiggle**: one picture that goes back and forth between the two eyes'
    some times a second (**Wiggle rate**, 8 to start with). The jump reads
    as depth with no glasses, on any screen, and the colours stay. What is
    on the screen's plane keeps still. It costs a shimmer, and both eyes are
    drawn every frame so each keeps its own afterglow.
  - **Left eye / Right eye**: one eye's picture, for a pair of projectors.
  - **Side by side**: both, each half a picture of its own, left eye on the
    left. For a viewer, or two projectors on one wide output.
  - **Cross-eyed**: the same with the eyes changed over, to look at with
    crossed eyes on any screen.
  - **3D TV**: both in one picture's shape, each squeezed to half its width,
    which is what a 3D TV or projector takes as "side by side".
  - **Depth** is how far apart the eyes are: 100% is as a viewer's are, at
    a distance of twice the picture's width.

  It belongs to the screen, not to the scene, so it is saved with the
  instance but is not a host parameter and is not sent to the network: a
  wall's cell and a node's output have their own.

**Sum with...** adds other CircleScope instances in the same session to
this instance's drawing: the button lists them by track name, tick the ones
to add. At every moment each instance gives a point on its own plane; the
points are added as vectors, so together they give one point in space and
draw a single curve in 3D. With each track's picture as (u, v) on its
plane, three tracks on XY, YZ and XZ make the point
(u1 + u3, v1 + v2, u2 - v3).

The summing happens in the plugin, so the instance you did this on shows the
whole 3D drawing in its own window, and it is the only one that needs its
Streams switched on to put it on a wall or a node. The drawing has that
instance's look: its layout, window, colours, afterglow, brightness, blend
and view. Every instance added keeps its own mode, delay, band limits, plane
and auto-gain, and the sum is scaled to fill the picture. The choice is saved
with the session.

A sum is of samples from the same moment: the instances in a host share its
clock (the song position while it plays, its audio clock while stopped) and
are lined up by it. A host that runs every plugin in a process of its own
hides the instances from each other, and then the list stays empty.

Instances that are streamed separately to the same stream of a wall or a
node are layers there (see below) and share the scene: their planes cross at
the centre, like the three coordinate planes. There is one camera for all of
them: set the view on any one instance (if several have, the lowest layer's
counts). Every plane in use shows its guides once.

**Invert** shows the finished picture as its negative, the way a photo editor
inverts an image: every colour becomes its opposite and the black background
white. It is of the whole picture, so on a wall or node it is on for a stream
if any of its layers has it on.

All of these are host parameters, so the DAW can automate a turning plane or
an orbiting camera. Lines keep their thickness whatever the angle. The drawing
modes know nothing of this (`Source/Plane.h`), so a new mode works on every
plane.

## Build

```bash
git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git external/JUCE
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```

This builds the plugin, `CircleScope Viewer`, `CircleScope Wall`, `CircleScopeNode` and `CircleScope Control`. The build copies the AU to `~/Library/Audio/Plug-Ins/Components` and the VST3
to `~/Library/Audio/Plug-Ins/VST3`. To validate the AU: `auval -v aufx Crc1 Cscp`.

## Controlling it

Every look parameter is a host parameter, so a DAW can automate it. Each one
also answers to a MIDI controller (CC 102 to 119, then 85 to 90 and 20 to 31, then 14, 15, 3 and 9, in the order of
`Source/ScopeParams.h`; 0 to 127 covers the full range; Camera X / Y / Z have none) in the standalone app
and in hosts that send MIDI to audio effects. Logic does not send MIDI to an
audio effect, so use track automation there.

**Low cut / High cut** band-limit what is drawn, so several instances can each
show one band of the same audio.

Full screen is clean: no controls, labels or cursor. Keys: `Esc` exits,
`M` mode, `L` layout, `C` colour, `G` guides, `T` test tone, `S` save an
image, `V` save a volume, `X` save the slices.

**Recording, freezing and stepping** are off until asked for, with keys in
the scope (the editor's, clicked in first, or the full screen one). `R`
turns recording on or off: from then on the instance's sound is kept to go
back through, as much as it holds, about eleven seconds at 48 kHz. `F`
freezes the picture, and again lets it go. While it is frozen the instance
takes in no sound at all (it still passes it on), so what was recorded
stays for as long as it is frozen. Frozen, the left and right arrows go a
frame back or on (a sixtieth of a second of sound; ten with Shift), as far
back as was recorded, and so does dragging left and right in the scope,
four seconds to the width of the view, a tenth of that with Shift. The
instances summed with this one are held with it: they take in no sound
either while it is frozen, so the whole drawing stands still and goes back
together (as far as each of them holds, recording or not), and their own
scopes stand still too. What it sends to a wall or a cluster follows.

A frozen picture has the time to be drawn better, so a field shown as a
volume then is: at full size instead of half, and with twice the steps
through it. It takes about eight times as long to draw, so it is drawn
fewer times a second.

A volume is drawn with steps through it that are placed differently every
frame, so that the afterglow evens out their grain (the longer the
afterglow, the smoother), and half as many steps do. With an afterglow
under a tenth of a second there is nothing to even them out: the steps then
stay where they are, and it takes all of them. A saved image is one frame:
it has six times the steps instead, frozen or not. Bands of pitch too faint
to be seen, and sources with none that can, are left out of the drawing
before it starts, so a sound with few of them is drawn faster. A spectrogram gone back in shows what it still has of that
moment.

**Saving an image**: `S`, in the editor (click in the scope first, so it
has the keys) or in full screen, also while the picture is frozen,
saves the picture as a PNG in `Pictures/CircleScope`, drawn again for it at
5120 pixels across. It is the one frame at full strength, without the
trails of the afterglow.

**Saving a volume**: `V`, in the same places, saves the field itself (the
Field mode; not a spectrogram) as a block of 256 voxels a side about the
centre of the scene: as far as the field reaches, at most two plane units
each way, and one each way where it has no end. Every voxel has the
field's colour there and, as its alpha, how solid it is: what is seen of
the wave there, faded with distance; Density, the camera, focus and stereo
are of the view, not the field, and are not in it. It is written to
`Pictures/CircleScope` as an NRRD file (gzipped, with its scale in plane
units; ParaView, 3D Slicer and Fiji open it) and, in a folder beside it,
as 256 PNG slices from back to front, the light of each cut on black.

Blender opens no NRRD files. `blender/import_circlescope_volume.py` brings
one in: run it in Blender's Scripting tab and it asks for the file (and
adds File > Import > CircleScope volume (.nrrd) for the next one), then
writes the field as an OpenVDB file beside the NRRD (grids `density` and `color`), imports that and gives it a
glowing material.

**Slices**: in the Field mode (not a spectrogram) **Slices** above 0 shows
the field as a stack of flat cuts through that same block, in place of the
volume or the planes, and they live with the sound like the rest. **Depth**,
**Height** or **Width** is what they are cut along. **Centre** and **Range**
spread them evenly through the block; the strip below moves each one by
hand: drag a slice to cut it at another depth, double-click it to put it
back, drag elsewhere to move them all, double-click there to put all back.
Each slice in the strip is as wide as the slab of the block it holds, the
field averaged through it: drag its left or right edge (the cursor turns
to a left-right arrow) to make it thicker, up to the whole block's depth
with all of the volume in that one plane, or thinner, down to a flat cut.
Until then it goes by **Thickness** below; double-click an edge to put it
back to that.
The slice under the mouse is picked out on the screen. Where a slice is cut
is apart from where it is shown: **Gap** at 100 % shows each where it was
cut, more spreads them apart to see between them, 0 lays them all on one
plane; **Stack evenly** shows them evenly spaced whatever depths they were
cut at, like sheets in a stack. **Thickness** makes each a slab, the field
averaged through it (at 100 % the slabs of an even stack meet), and
**Opacity** is how much a slice hides those behind it. **Save slices** (or
`X`) writes each one as a 2048-pixel PNG, with the field's colour and how
solid it is as its alpha, to a folder in `Pictures/CircleScope`, with
`stack.txt` saying where each was cut and where it is shown.

**Recipes**: **Save recipe**, in the scope's upper right corner, saves the
drawing as what makes it rather than as pixels: the sound of the moment
shown (frozen and stepped to, or now) and every setting of the instance
and of those summed with it, curves, slices and colour scale included, as
a `.circlescope` file in `Pictures/CircleScope`. It is small: about 0.7 s of
sound per instance, which is all the analyser reads. It is a zip of
`recipe.xml` (the settings, as the plugin keeps them in a session), a
32-bit float WAV per instance, and `thumbnail.png`, the picture as it was
on the screen (its longer side 1024 px), only to look at.

In the Finder a recipe's icon is its drawing, and Quick Look (space bar)
shows it, through a Quick Look extension inside CircleScope Viewer. The
Finder finds it once the Viewer has been opened from where it was built;
after moving or rebuilding the Viewer, open it once again (or
`lsregister -f` it). Recipes saved before thumbnails, or while the scope
drew nothing (its window hidden), keep the plain icon.

**CircleScope Viewer** opens a recipe (double-click it, drop it on the
window, or File > Open) and draws it again with the plugin's own scope and
controls and no audio coming in: live, at any size, with everything still
to change. With Lock to wave on it goes on moving as it did. It is laid out
like an image editor: the picture fills the window, the controls are a
column in a panel on the right, in sections, that scrolls (Tab hides it),
a toolbar along the top saves an image, a volume, the slices or the recipe
(S, V and X do the first three), and a status bar along the bottom says
what was saved and how fast it draws. File > Save Recipe As saves the
recipe where you choose; double-click the picture for full screen.

Under the controls the slices are **Layers**, as in GIMP or Photoshop, the
front slice at the top. Each row has an eye, to show or hide that slice,
and a lock, which keeps it from being moved in the strip or changed (drag
down the eyes or the locks to set several). Select a row to give that
slice a **Mode** and an **Opacity**: Normal, Dissolve (less opacity breaks
it into grains instead of fading it), and GIMP's lighten, darken,
contrast, compare and colour modes, Screen, Multiply, Overlay, Soft light,
Difference, Hue and the rest. They mix each slice with the slices behind
it as the picture is seen, after Brightness and Contrast; a slice is light
on black, so the modes in which black would change what is behind act only
where the slice is bright. Most of them show nothing over nothing, as in
GIMP. The layers are saved with the session and in recipes, and stack.txt
lists each saved slice's.

## CircleScope Wall

For composing on one computer, with no cluster: one app that divides its
window into a grid, one scope per cell.

- In **CircleScope** (the plugin), switch on one or more of the **Streams**
  1 to 16. On the wall a stream is a cell, so this picks the cells the
  instance appears in. With **Divide** off its picture is repeated in each
  of them; with Divide on, one picture is split across them (across the
  smallest block of cells that holds them all).
- **CircleScope Wall** shows one stream in each cell. Press `Tab` for the
  setup bar: grid size (up to 6 x 6) and, for the selected cell, its stream
  or Off. A new grid starts with streams 1, 2, 3... in reading order. The
  settings are remembered.
- Each cell also has a **view**: the side it shows its scene from, Front
  (the default), Back, Top, Bottom, Left or Right (`V` steps through them).
  Give several cells the same stream and different views to see one scene
  from several sides at once. The view comes on top of the instance's
  camera, so turning or moving the camera turns all of them together. A
  flat picture is edge-on from the sides, so this is for scenes with depth.
- And each cell has a **stereo** setting (`E` steps through it): Mono, red and
  cyan, wiggle, one eye's picture, or both side by side, as in the plugin. Two cells on one
  stream, one Left eye and one Right eye, are a stereo pair. **Depth** and
  the wiggle rate are for the whole wall.

### Layers

Instances that share a stream are layers of that cell, up to 8, each drawn
with its own settings. So one instance can fill the whole grid while another
sits on a single cell on top of it. Per instance:

- **Layer** (1 to 8) is the stacking order, 1 at the bottom.
- **Blend** is how the instance is combined with the layers under it: Add
  (the default), Screen, Normal, Lighten, Multiply, Darken, Overlay,
  Difference, Exclusion or Subtract. A layer is light on black, so in Normal,
  Multiply, Darken and Overlay its brightness serves as its opacity: where it
  is dark, what is underneath shows through unchanged.

The streams, Layer, Blend and Divide are host parameters like the rest, so
the DAW can automate where an instance appears and how it blends.

Run it in a window next to the DAW, or drag it to a second monitor or TV and
press `F` for full screen there. Full screen is clean: no bar, captions or
cursor. It can also run on another computer on the same network.

### Shapes

**Shapes** in the setup bar (or `H`, or `--shapes` on the command line)
fills the wall with shapes in space with no plugin running: a knot, a
torus, a sphere, a Moebius band and so on, one per stream (twelve; streams
13 to 16 start again at the first), each slowly turned by its camera. Try
`--grid 4x3 --shapes`. A shape is three sounds, one for each axis of space,
and each sound is a few sine waves, harmonics of one pitch. They go through
the Axis mode on the XZ, XY and YZ planes and are summed, exactly as three
tracks in a DAW would be (see Planes), so every shape is a Lissajous figure
in 3D: a torus is a slow sine round the ring and a fast one round the tube.
The formulas are in `Source/Shapes.h`, written as sums and products of
sines, which is the place to add one. While Shapes is on, nothing from the
network is shown.

Keys: `F` full screen (`Esc` leaves it, so does a double-click), `Tab`/`S`
setup bar, arrows select a cell, `+`/`-` change its stream, `T` test tone,
`H` shapes, `Q` quit. `--help` lists the command line options (`--grid 3x2`,
`--fullscreen`, `--display N`, ...).

A wall does no analysis: the plugin sends the finished drawing, so every
cell shows exactly what the plugin's own window shows.

To the plugin a wall is one more node: it is found the same way and gets the
same streams, so a wall and a cluster can run side by side. The control app
does not list walls; a wall is set up in its own window.

## Cluster

For an installation with many screens.

Three programs work together on one network:

- **CircleScope** (the plugin): switch on one or more **Streams** (1 to 16)
  and it sends its drawing, plus its parameters, to every node showing
  one of them. It is the finished drawing that is sent, the points of the
  curves in 3D (in Field mode, the sources of the field and their sound) about sixty times a second, not audio: a node only draws, so
  all the screens show the same thing and a Raspberry Pi has little to do.
  It is more data than audio would be (15 to 20 Mbit/s for a full curve, and
  about as much per source of a field), so use wired Ethernet. Instances sharing a stream are layers there too (see Layers
  above); Divide only applies to a wall, since a node has its own place in
  the video wall set from the control app.
- **CircleScopeNode**: runs on each display machine (Raspberry Pi 4, or any
  Mac/Linux box). Clean full screen on every display, drawing its stream.
  `--span` uses one window across all displays, `--windowed` is for testing.
  Keys: `Esc`/`Q` quit, `T` test tone, `I` identify.
- **CircleScope Control**: shows a live preview of every output of every node
  in a grid. Select a tile to set its stream and its place in a video wall
  (wall size in screens, this screen's column and row, how many it spans),
  and its view: the side it shows the scene from, as for a cell of the wall.
  And its stereo setting, depth and wiggle rate: two outputs on one stream, one Left eye
  and one Right eye, feed a pair of projectors.
  A wall of 4 x 3 screens on one stream draws one picture across all twelve.

Nodes announce themselves by UDP broadcast (port 47800), so nothing needs an
address typed in. The drawing and parameters go by UDP from 47801, control and
previews by TCP from 47901. There is no authentication: keep it on a network
you trust. `Source/NetProtocol.h` describes the wire format.

On a Mac with the firewall on, allow incoming connections for CircleScope
Control and the plugin's host when macOS asks, or the beacons never arrive.

`cluster/setup-node.sh` prepares a Raspberry Pi (build, auto-start at boot).
A Pi with no monitor attached needs a forced video mode to have something to
render to: add `video=HDMI-A-1:1920x1080@60D` to `/boot/firmware/cmdline.txt`.

## Layout

- `Source/ScopeParams.h`: the one table of parameters (ranges, defaults, CCs)
- `Source/Plane.h`: the 3D scene: plane orientations, the camera
- `Source/CameraPad.h`: the camera's sticks and arrows in the plugin's scope
- `Source/ScopeSource.h`, `RingBuffer.h`: an instance's sample rings and parameter values
- `Source/CurveAnalyser.*`: audio to drawing: analytic signal, band limits, auto-gain, the modes, summing instances
- `Source/ColourScale.h`, `ColourScaleEditor.h`: the scene's colour scale, and the strip it is set with
- `Source/ScopeCurve.h`: the drawing itself: frames of curve points, and the feed that hands them on
- `Source/ScopeComponent.*`: draws frames: OpenGL rendering (lines, the field shaders), layers, wall regions, previews
- `Source/InstanceRegistry.h`: the instances in one host, for Sum with
- `Source/PluginProcessor.*`, `PluginEditor.*`, `ControlPanel.h`, `FullScreenWindow.h`: the plugin
- `Source/Slices.h`: the field as a stack of slices: where each is cut and shown, and their blend modes
- `Source/SliceLayers.h`: the viewer's Layers panel: each slice's mode, opacity, eye and lock
- `Source/Recipe.*`: a drawing as its sound and settings, saved and read back
- `Source/Viewer/ViewerMain.cpp`: the viewer, which draws a recipe again with the plugin's editor
- `Source/QuickLook/`: the viewer's Quick Look extension, which shows a recipe's thumbnail in the Finder
- `Source/NetProtocol.h`, `NetSender.h`, `NetReceiver.h`: wire format, the plugin's sender, the receiver of walls and nodes
- `Source/Wall/WallMain.cpp`: the wall
- `Source/Shapes.h`: the wall's shapes made of sine waves
- `Source/Node/NodeMain.cpp`: the cluster node
- `Source/Control/ControlMain.cpp`: the control center

## To do

- **Frame-locked tiles**, once it can be tested on a real cluster. Every
  node now gets the same frames, so the tiles of a split picture show the
  same curve with the same gain. What is left is when: each node draws a
  frame as it arrives, so two screens can be a frame apart for an instant.
  They could hold each frame until a time stamped on it.

## Ideas next

- Field mode: the volume is drawn at half resolution with 64 steps along
  each line of sight; a quality setting could trade speed for sharpness.

- Swing mode: lock the swing rate to the detected pitch, with a ratio, so
  figures stand still while the notes change.
- Swing mode: let one channel move the point and the other swing the axis.
- Swing mode in 3D: more planes (XY, XZ, YZ), each with its own swing, so
  the axis moves over a sphere; drawn through a rotating 3D view.
- 3D delay embedding with rotation.
- A cymatics (Chladni plate) mode.

## License

The CircleScope source code is MIT licensed (see `LICENSE`). JUCE is not
included in this repository and has its own license (AGPLv3 or a commercial
JUCE license), which applies to the plugin binaries you build with it.
