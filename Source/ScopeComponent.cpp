#include "ScopeComponent.h"

using namespace juce::gl;

namespace
{
    // Points arrive in the scene's coordinates (a layer's curve) or a plane's
    // (its guides, at depth 0). They go through the camera, or the plane as
    // the camera sees it, and the perspective, which leaves
    // them in panel coordinates (square, so the same size both ways), and
    // from there to the screen. A corner of a line also knows the segment's
    // other end, and steps sideways from the line as it runs on screen, so a
    // line is equally thick however its plane is turned, and as thick as
    // suits this screen whoever made the points.
    constexpr const char* lineVertexShader = R"(
        attribute vec2 position;
        attribute vec3 other;     // xy: the segment's other end, z: which side, times this line's relative thickness
        attribute vec2 depth;     // z of this point and of the other end
        attribute vec4 colour;
        uniform mat3 orient;      // the points' space (the scene, or a plane) to the viewer's
        uniform vec3 shift;       // and where its centre is for the viewer
        uniform float eye;        // distance of the eye from the panel's centre
        uniform float eyeX;       // and how far it is to the side (stereo)
        uniform float halfWidth;  // half a line's thickness, in panel units
        uniform vec4 transform;   // panel to clip space: xy scale, zw offset
        varying vec4 vColour;

        vec2 project (vec3 q)
        {
            return vec2 (q.x - eyeX, q.y) * (eye / (eye - q.z)) + vec2 (eyeX, 0.0);
        }

        void main()
        {
            vColour = colour;
            vec3 a = orient * vec3 (position, depth.x) + shift;
            vec3 b = orient * vec3 (other.xy, depth.y) + shift;

            // The camera can stand among the lines. What is behind the eye
            // is left out, and a segment that passes it is cut off just in
            // front of it.
            float limit = eye - 0.05;
            if (a.z > limit && b.z > limit)
            {
                gl_Position = vec4 (2.0, 2.0, 2.0, 1.0);
                return;
            }
            if (a.z > limit)
                a = mix (b, a, (limit - b.z) / (a.z - b.z));
            else if (b.z > limit)
                b = mix (a, b, (limit - a.z) / (b.z - a.z));

            vec2 here = project (a);
            vec2 along = project (b) - here;
            float len = length (along);
            vec2 across = len > 1.0e-6 ? vec2 (-along.y, along.x) / len : vec2 (0.0, 1.0);
            gl_Position = vec4 ((here + across * other.z * halfWidth) * transform.xy + transform.zw, 0.0, 1.0);
        }
    )";

    constexpr const char* lineFragmentShader = R"(
        uniform float alphaScale;
        varying vec4 vColour;
        void main()
        {
            gl_FragColor = vec4 (vColour.rgb, vColour.a * alphaScale);
        }
    )";

    // The Field mode. A plane of the scene is drawn as one large sheet, a
    // cut through the field; the
    // vertex shader says where in the scene each corner is, and that is
    // handed on to every pixel. The perspective is left to the graphics
    // card (w), so a sheet that passes behind the eye is cut off properly.
    constexpr const char* fieldVertexShader = R"(
        attribute vec2 position;  // on the plane
        uniform mat3 plane;       // the plane to the scene
        uniform vec3 origin;      // the plane's centre in the scene
        uniform mat3 camera;      // the scene to the viewer's space:
        uniform vec3 cameraShift; // turned, then shifted
        uniform float eye;
        uniform float eyeX;       // how far the eye is to the side (stereo)
        uniform vec4 transform;   // panel to clip space: xy scale, zw offset
        varying vec3 where;       // this point in the scene

        void main()
        {
            where = origin + plane * vec3 (position, 0.0);
            vec3 q = camera * where + cameraShift;
            float w = eye - q.z;
            vec2 seen = vec2 (q.x - eyeX, q.y) * eye + vec2 (eyeX, 0.0) * w;
            gl_Position = vec4 (seen * transform.xy + transform.zw * w, 0.0, w);
        }
    )";

    // What both field shaders share: the field of one source at a point.
    //
    // As dots, a source fills space with standing waves along its three
    // axes: a tone gives cos (x) * cos (y) * cos (z) times how far the tone
    // is in its swing, a grid of dots with opposite neighbours. A product
    // of cosines is a sum of four waves running along the diagonals, and
    // the sum over all the tones of one such wave is the sound itself,
    // mirrored about the frame's moment. That is what a row of the waves
    // texture holds, out to "reach": so four look-ups give the field of
    // the whole sound. As rings it is simpler: the row holds the sound
    // going back in time, and a point shows what left the source as long
    // ago as it is far.
    //
    // The sound only reaches so far. Past that it is read back and forth
    // again, so the field goes on for ever, repeating like a reflection.
    //
    // Source k has rows 8k to 8k + 7: its sound in eight bands of pitch,
    // lowest first, each filling -1..1 with its real strength beside it
    // (bandLevel). With the EQ a point gets only the bands about the pitch
    // the curve gives for its distance from the source, so each distance
    // has its own range of pitch.
    //
    // The colour comes from the scene's colour map (ColourScale.h): pitch
    // one way, amplitude the other. A band at +1 has its colour of the
    // scale, at -1 the opposite hue, and in between the two blended, so it
    // changes with the phase of the sound. The bands at a point are
    // averaged by how strong each is there.
    constexpr const char* fieldCommon = R"(
        uniform sampler2D waves;
        uniform float reach;
        uniform float rings;          // 1: rings, 0: dots
        uniform float shells;         // 1: neither, but the spectrum of each source round it
        uniform float eq;             // 1: the EQ is on
        uniform float eqWidth;        // the width of the range of pitch let through, in bands
        uniform float curve[16];      // the pitch at each distance, 0..1 over the eight bands
        uniform vec3 bandColour[8];   // each band's colour on the scale
        uniform float bandLevel[64];  // how strong each band of each source is
        uniform int heardCount[8];    // how many of a source's bands are strong enough to be seen at all,
        uniform float heard[64];      // and which they are, lowest first: only those are gone through
        uniform int anyCount;         // the same for the sources together: the bands any of them has
        uniform float anyHeard[8];
        uniform float sourceFade[8];  // one over the distance at which each source's field ends
        uniform float fadeCurve[128]; // how strong each source's field is on the way there, at 16 distances
        uniform int count;            // of sources
        uniform vec3 sourceAt[8];
        uniform mat3 sourceAxes[8];   // the scene to the source's own axes
        uniform float interfere;      // 1: the sources' waves are added before they are coloured
        uniform float pure;           // how pure the colours are, 0..1

        // How much of source k's field is left at a distance from it.
        float fadeAt (int k, float away)
        {
            float along = away * sourceFade[k];
            if (along >= 1.0)
                return 0.0;

            along *= 15.0;
            int i = int (min (floor (along), 14.0));
            return mix (fadeCurve[k * 16 + i], fadeCurve[k * 16 + i + 1], along - float (i));
        }

        uniform float show[16];       // how visible a point is by how strongly the wave swings there

        // How visible a point with this amplitude is. A wave louder than
        // full scale goes on from the curve's end.
        float seen (float amplitude)
        {
            float along = min (abs (amplitude), 1.0) * 15.0;
            int i = int (min (floor (along), 14.0));
            return mix (show[i], show[i + 1], along - float (i)) * max (abs (amplitude), 1.0);
        }

        // How far along a row of the texture a distance from a source is:
        // the row is the sound out to reach, and mirrored from there on.
        float place (float along)
        {
            float t = 1.0 - abs (1.0 - mod (abs (along) / reach, 2.0));
            return (t * 2047.0 + 0.5) / 2048.0;
        }

        float wave (float along, float row)
        {
            return texture2D (waves, vec2 (place (along), (row + 0.5) / 64.0)).r;
        }

        // The places a point takes its wave from: as rings the one at its
        // distance, as dots four, along the diagonals. They are the same
        // for every band of a source, so they are worked out once for all
        // of them: the volume asks for them a great many times.
        vec4 places (vec3 q)
        {
            if (rings > 0.5)
                return vec4 (place (length (q)));

            return vec4 (place (q.x + q.y + q.z), place (q.x + q.y - q.z), place (q.x - q.y + q.z), place (q.y + q.z - q.x));
        }

        float shape (vec4 at, float row)
        {
            float y = (row + 0.5) / 64.0;
            if (rings > 0.5)
                return texture2D (waves, vec2 (at.x, y)).r;

            return 0.25 * (texture2D (waves, vec2 (at.x, y)).r + texture2D (waves, vec2 (at.y, y)).r
                           + texture2D (waves, vec2 (at.z, y)).r + texture2D (waves, vec2 (at.w, y)).r);
        }

        uniform float colourAlpha;    // the alpha every colour of the scale has

        vec4 tint (vec4 c, float x)
        {
            vec3 opposite = vec3 (max (c.r, max (c.g, c.b)) + min (c.r, min (c.g, c.b))) - c.rgb;
            // The purer, the sooner it is all the one colour or the other.
            return vec4 (mix (opposite, c.rgb, clamp (0.5 + 0.5 * x / (1.0 - 0.97 * pure), 0.0, 1.0)), c.a);
        }

        // The pitch the EQ's curve gives for a point, in bands.
        float pitchAt (vec3 q)
        {
            float along = clamp (length (q) / 2.0, 0.0, 1.0) * 15.0;
            int i = int (min (floor (along), 14.0));
            return mix (curve[i], curve[i + 1], along - float (i)) * 8.0;
        }

        // The field of source k at a point, given in the source's own axes:
        // its amplitude, and its colour there.
        //
        // As shells it is the source's spectrum (the first of its rows:
        // how loud each pitch is, lowest first), laid out by pitch from
        // the source to a distance of 1, in the pitch's colour.
        float field (vec3 q, int k, out vec4 colour)
        {
            if (shells > 0.5)
            {
                float away = length (q);
                float place = clamp (away * 8.0 - 0.5, 0.0, 7.0);
                int b = int (min (floor (place), 6.0));
                colour = vec4 (mix (bandColour[b], bandColour[b + 1], place - float (b)), colourAlpha);
                return wave (away, float (k * 8));
            }

            float pitch = eq > 0.5 ? pitchAt (q) : 0.0;

            float a = 0.0, weight = 0.0;
            vec4 sum = vec4 (0.0);
            vec4 at = places (q);
            for (int j = 0; j < 8; ++j)
            {
                if (j >= heardCount[k])
                    break;

                int b = int (heard[k * 8 + j]);
                float lets = bandLevel[k * 8 + b];
                if (eq > 0.5)
                    lets *= clamp (1.0 + 0.5 * eqWidth - abs (float (b) + 0.5 - pitch), 0.0, 1.0);

                // A band too faint to see is not worth its look-ups.
                if (lets > 0.004)
                {
                    // Where the wave is still there is a little of the
                    // colour left, halfway between the two: the curve
                    // of what is seen may show just those places.
                    float x = shape (at, float (k * 8 + b));
                    a += lets * x;
                    sum += lets * (abs (x) + 0.02) * tint (vec4 (bandColour[b], colourAlpha), x);
                    weight += lets * (abs (x) + 0.02);
                }
            }
            colour = sum / max (weight, 1.0e-6);
            return a;
        }

        // The fields of all the sources at a point of the scene, added as
        // waves: band by band, each source's faded by its distance, so
        // they strengthen each other or cancel. The colour is that of the
        // sums. Returns the amplitude of it all.
        float together (vec3 p, out vec4 colour)
        {
            // Spectra have no waves to cancel: how loud they are is added.
            if (shells > 0.5)
            {
                float loud = 0.0;
                vec4 all = vec4 (0.0);
                for (int k = 0; k < 8; ++k)
                {
                    if (k >= count)
                        break;

                    vec3 q = sourceAxes[k] * (p - sourceAt[k]);
                    vec4 c;
                    float x = field (q, k, c) * fadeAt (k, length (q));
                    loud += x;
                    all += x * c;
                }
                colour = all / max (loud, 1.0e-6);
                return loud;
            }

            vec3 qs[8];
            vec4 ats[8];
            float dims[8];
            float pitches[8];
            for (int k = 0; k < 8; ++k)
            {
                if (k >= count)
                    break;

                qs[k] = sourceAxes[k] * (p - sourceAt[k]);
                ats[k] = places (qs[k]);
                dims[k] = fadeAt (k, length (qs[k]));
                pitches[k] = eq > 0.5 ? pitchAt (qs[k]) : 0.0;
            }

            float a = 0.0, weight = 0.0;
            vec4 sum = vec4 (0.0);
            for (int j = 0; j < 8; ++j)
            {
                if (j >= anyCount)
                    break;

                int b = int (anyHeard[j]);
                float x = 0.0, full = 0.0;
                for (int k = 0; k < 8; ++k)
                {
                    if (k >= count)
                        break;

                    float lets = bandLevel[k * 8 + b] * dims[k];
                    if (eq > 0.5)
                        lets *= clamp (1.0 + 0.5 * eqWidth - abs (float (b) + 0.5 - pitches[k]), 0.0, 1.0);

                    if (lets > 0.004)
                    {
                        x += lets * shape (ats[k], float (k * 8 + b));
                        full += lets;
                    }
                }

                if (full > 0.0)
                {
                    float w = abs (x) + 0.02 * full;
                    a += x;
                    sum += w * tint (vec4 (bandColour[b], colourAlpha), x / full);
                    weight += w;
                }
            }
            colour = sum / max (weight, 1.0e-6);
            return a;
        }
    )";

    // The field on a plane. The amplitude is how bright it is, it fades
    // with distance from the source, and the sources are added as light.
    //
    // A spectrogram is drawn here too. It is no field: each source has a
    // picture (128 rows of the spectra texture, from 128k on: a row per
    // pitch, lowest first, and along it 128 moments, the newest first),
    // and shows it on the square of its own plane, now at the right edge
    // and the oldest at the left, low pitches at the bottom. bandLevel
    // [8k] is how far time has gone on since the newest moment, in steps
    // of the picture. A pitch has its colour of the scale, and how loud it
    // is goes through the curve of what is seen.
    const juce::String fieldFragmentShader = juce::String (fieldCommon) + R"(
        uniform float alphaScale;
        uniform float spectrum;       // 1: a spectrogram
        uniform sampler2D spectra;
        varying vec3 where;

        void main()
        {
            // The alpha of the light is that of its colours, averaged by how
            // strong each source is here.
            vec4 light = vec4 (0.0);
            float weight = 0.0;
            if (spectrum > 0.5)
            {
                for (int k = 0; k < 8; ++k)
                {
                    if (k >= count)
                        break;

                    vec3 q = sourceAxes[k] * (where - sourceAt[k]);
                    if (abs (q.z) < 0.002 && abs (q.x) <= 1.0 && abs (q.y) <= 1.0)
                    {
                        float ago = clamp ((1.0 - q.x) * 63.5 - bandLevel[k * 8], 0.0, 127.0);
                        float up = 0.5 + 0.5 * q.y;
                        float row = float (k) * 128.0 + clamp (up * 128.0, 0.5, 127.5);
                        // It stands nearly still, so the afterglow and the
                        // beam both have all of it: half each.
                        float a = 0.5 * seen (texture2D (spectra, vec2 ((ago + 0.5) / 128.0, row / 1024.0)).r);

                        float place = clamp (up * 8.0 - 0.5, 0.0, 7.0);
                        int b = int (min (floor (place), 6.0));
                        light += a * vec4 (mix (bandColour[b], bandColour[b + 1], place - float (b)), colourAlpha);
                        weight += a;
                    }
                }
            }
            else if (interfere > 0.5)
            {
                vec4 colour;
                weight = seen (together (where, colour));
                light = weight * colour;
            }
            else for (int k = 0; k < 8; ++k)
            {
                if (k >= count)
                    break;

                vec3 q = sourceAxes[k] * (where - sourceAt[k]);
                vec4 colour;
                float a = seen (field (q, k, colour)) * fadeAt (k, length (q));
                light += a * vec4 (colour.rgb, colour.a);
                weight += a;
            }
            gl_FragColor = vec4 (light.rgb, alphaScale * light.a / max (weight, 1.0e-6));
        }
    )";

    // The Field mode as a volume. Every pixel looks along a line from the
    // eye into the scene; the shader walks that line through a ball that
    // holds the field, and at every step adds the light of the field there
    // (as fieldFragmentShader works it out) and lets it hide what comes
    // after, by the density and how strong the field is there. Each pixel starts a different fraction of a
    // step in, which turns the steps' banding into fine grain.
    constexpr const char* volumeVertexShader = R"(
        attribute vec2 position;
        uniform vec4 transform;   // panel to clip space: xy scale, zw offset
        varying vec2 panel;       // this pixel in the panel
        void main()
        {
            panel = (position - transform.zw) / transform.xy;
            gl_Position = vec4 (position, 0.0, 1.0);
        }
    )";

    const juce::String volumeFragmentShader = juce::String (fieldCommon) + R"(
        uniform mat3 cameraBack;  // the viewer's space to the scene, for directions
        uniform vec3 eyeAt;       // where the eye is in the scene
        uniform float eye;
        uniform float eyeX;       // how far the eye is to the side (stereo); eyeAt has it already
        uniform float bound;      // radius of the ball that holds the field
        uniform float endless;    // 1: nothing holds it, it goes on for ever
        uniform float density;
        uniform float lens;       // radius of the lens, in scene units; 0 is a pinhole
        uniform float focus;      // how far in front of the eye things are sharp
        uniform int steps;        // how many steps through the field
        uniform float shuffle;    // moves the steps along the line, another way each frame
        varying vec2 panel;

        void main()
        {
            float count = float (steps);
            vec3 start = eyeAt;
            vec3 sight = normalize (vec3 (panel.x - eyeX, panel.y, -eye));
            vec3 dir = cameraBack * sight;
            float b = dot (start, dir);
            float h = b * b - dot (start, start) + bound * bound;
            vec3 light = vec3 (0.0);

            // The stretch of the line to walk: through the ball, or, in an
            // endless field, from a little in front of the eye to far off,
            // in steps that grow with the distance.
            float enter = 1.0, leave = 16.0;
            if (endless < 0.5)
            {
                float root = sqrt (max (h, 0.0));
                enter = max (-b - root, 0.0);
                leave = root - b;
            }

            if (endless > 0.5 || (h > 0.0 && leave > enter))
            {
                float jitter = fract (sin (dot (gl_FragCoord.xy, vec2 (12.9898, 78.233))) * 43758.5453 + shuffle);
                float spin = fract (sin (dot (gl_FragCoord.xy, vec2 (39.3468, 11.1351))) * 24634.6345 + shuffle * 1.7) * 6.2832;
                float through = 1.0;

                for (int i = 0; i < steps; ++i)
                {
                    float f = (float (i) + jitter) / count;
                    float t = endless > 0.5 ? enter * pow (leave / enter, f) : mix (enter, leave, f);
                    float pace = endless > 0.5 ? t * log (leave / enter) / count : (leave - enter) / count;
                    vec3 p = start + dir * t;

                    // The depth of field. Light from a point reaches the
                    // eye through every part of a lens, and only for points
                    // at the focus distance does all of it land on the same
                    // pixel. So every step looks through another part of
                    // the lens: it is moved sideways by how far that part
                    // is from the lens's middle, times how far off the
                    // focus distance the step is. What is in focus stays
                    // put, the rest is smeared over a disc.
                    if (lens > 0.0)
                    {
                        float turn = float (i) * 2.39996 + spin;
                        float wide = lens * sqrt ((mod (float (i) * 37.0, 64.0) + 0.5) / 64.0);
                        float off = clamp (1.0 + t * sight.z / focus, -3.0, 3.0);
                        p += cameraBack * vec3 (cos (turn), sin (turn), 0.0) * (wide * off);
                    }

                    vec3 glow = vec3 (0.0);
                    float thick = 0.0, strong = 0.0;

                    // The sources' waves added and then shown as one, or
                    // each shown by itself and their light added.
                    if (interfere > 0.5)
                    {
                        vec4 colour;
                        float m = seen (together (p, colour)) * (rings + shells > 0.5 ? 0.3 : 2.0);
                        glow = m * colour.rgb;
                        thick = m * colour.a;
                        strong = m;
                    }
                    else for (int k = 0; k < 8; ++k)
                    {
                        if (k >= count)
                            break;

                        vec3 q = sourceAxes[k] * (p - sourceAt[k]);
                        float dim = fadeAt (k, length (q));

                        // A source with nothing to be seen is as it would
                        // come out of field(): still, and of no colour.
                        if (shells < 0.5 && heardCount[k] == 0)
                        {
                            strong += seen (0.0) * dim * (rings > 0.5 ? 0.3 : 2.0);
                            continue;
                        }

                        vec4 colour;
                        float a = field (q, k, colour);

                        // How solid a point is follows the amplitude (by the
                        // curve of what is seen: as it starts, the same), so the
                        // shape of the sound's wave is the shape of a ball
                        // from its edge to its middle: a smooth wave makes
                        // soft clouds, a steep one hard-edged blocks. A
                        // shell of a ring would hide all the shells inside
                        // it, so rings let most of the light through, and
                        // the shells of a spectrum likewise.
                        float m = seen (a) * dim * (rings + shells > 0.5 ? 0.3 : 2.0);
                        // The colour's alpha is how much of the light behind
                        // it a point hides.
                        glow += m * colour.rgb;
                        thick += m * colour.a;
                        strong += m;
                    }

                    // In an endless field the far away sinks into the dark.
                    float covers = 1.0 - exp (-thick * density * pace);
                    float haze = endless > 0.5 ? exp (-0.12 * t) : 1.0;
                    light += through * covers * haze * glow / max (strong, 1.0e-5);
                    through *= 1.0 - covers;
                    if (through < 0.02)
                        break;
                }
            }

            // It goes into both the afterglow and the beam, so half each.
            gl_FragColor = vec4 (0.5 * light, 1.0);
        }
    )";

    // The field itself, not a view of it: its colour at a point, as the
    // volume shader would add it there, and in its alpha how solid it is
    // there: 1 where a wave at full scale is fully seen and not faded. Or
    // the same over a slab of depth about the point (slabAt): the colours
    // averaged by how solid each is, and how solid it is on average.
    const juce::String cutCommon = juce::String (fieldCommon) + R"(
        vec4 cutAt (vec3 p)
        {
            vec3 glow = vec3 (0.0);
            float thick = 0.0, strong = 0.0;

            if (interfere > 0.5)
            {
                vec4 colour;
                float m = seen (together (p, colour));
                glow = m * colour.rgb;
                thick = m * colour.a;
                strong = m;
            }
            else for (int k = 0; k < 8; ++k)
            {
                if (k >= count)
                    break;

                vec3 q = sourceAxes[k] * (p - sourceAt[k]);
                vec4 colour;
                float m = seen (field (q, k, colour)) * fadeAt (k, length (q));
                glow += m * colour.rgb;
                thick += m * colour.a;
                strong += m;
            }

            return vec4 (clamp (glow / max (strong, 1.0e-5), 0.0, 1.0), clamp (thick, 0.0, 1.0));
        }

        uniform vec3 across;      // the axis a slab is thick along
        uniform float slab;       // half its thickness, in scene units; 0 is a flat cut
        uniform float slabSteps;  // how many cuts it is averaged over, odd, 3 to 31 (slabStepsFor)

        vec4 slabAt (vec3 p)
        {
            if (slab <= 0.0)
                return cutAt (p);

            vec3 light = vec3 (0.0);
            float solid = 0.0;
            for (int i = 0; i < 31; ++i)
            {
                if (float (i) >= slabSteps)
                    break;
                vec4 c = cutAt (p + across * (slab * (2.0 * float (i) / (slabSteps - 1.0) - 1.0)));
                light += c.a * c.rgb;
                solid += c.a;
            }
            return vec4 (light / max (solid, 1.0e-5), solid / slabSteps);
        }
    )";

    // One flat cut through the field, straight on, a pixel to a point, for
    // saving the field as a block of voxels (ScopeComponent::saveVolume) or
    // as a stack of slices (ScopeComponent::saveSlices).
    const juce::String voxelFragmentShader = cutCommon + R"(
        uniform vec3 centre;      // of the block, in the scene
        uniform float halfSide;   // half its side
        uniform float depth;      // of this cut, from the centre along the third axis
        uniform mat3 cutAxes;     // the cut's right, up, and the axis it is cut along
        varying vec2 uv;

        void main()
        {
            gl_FragColor = slabAt (centre + cutAxes * vec3 ((uv * 2.0 - 1.0) * halfSide, depth));
        }
    )";

    // The field as a stack of slices (Slices.h), each a square in the scene
    // (fieldVertexShader puts it there) showing the field as it is where
    // the slice was cut, which is not where it is shown unless the gap is
    // 100 %. Its light is added in front of what is behind it, which it
    // hides by how solid the field is and the opacity: the slices are
    // drawn from the back. Its edge is a thin line (with Guides on), so
    // that an empty slice still shows where it is.
    //
    // Each slice is a layer (the Viewer's Layers panel): its alpha scales
    // it, and its blend mode (scope::SliceBlend) says how it is laid over
    // the slices behind it. Normal and Dissolve are GL blending: the
    // slice's light (premultiplied), or for Dissolve pixels each either
    // whole (the field's colour at full strength, hiding by Opacity) or not
    // there at all, kept where noise fixed to the screen's pixels, and
    // different for each slice, is below how solid the slice is there.
    //
    // Every other mode is mixed here, as GIMP mixes layers, in the terms of
    // the picture as it is seen: what is behind (a copy drawSlices makes of
    // the slices so far) and the slice's light are each put through the
    // layer's Brightness and Contrast as the blend shader will put them
    // (the afterglow and the live beam each hold the slices, so the light
    // there is twice theirs), mixed by the mode, and turned back into light
    // by the same curve backwards. As in the blend shader, a slice is light
    // on black, so the modes in which black would change what is behind
    // only act as much as the slice is bright there; the slice's own
    // opacity scales them all. The edge is drawn on its own, after, with
    // rimOnly.
    const juce::String sliceFragmentShader = cutCommon + R"(
        uniform vec3 cutShift;    // from where the slice is shown to where it was cut
        uniform float opacity;
        uniform float alpha;      // the slice's own, as a layer
        uniform int blend;        // 0 light (Normal), 3 dissolved, 4 mixed here by
        uniform int mode;         // scope::SliceBlend, with
        uniform sampler2D below;  // what is behind it,
        uniform vec2 belowSize;   // this many pixels,
        uniform float exposure;   // as the layer's Brightness
        uniform float contrast;   // and Contrast show it
        uniform float seed;       // for dissolving, the slice's own
        uniform float rimOnly;    // 1: only its edge, laid over normally
        uniform vec3 origin;      // the slice's centre, as shown
        uniform mat3 plane;       // and its right and up
        uniform float halfSide;   // half its side
        uniform vec3 rim;         // the colour of its edge
        varying vec3 where;

        // Light as it is seen, 0..1, and back.
        vec3 shown (vec3 light) { return pow (1.0 - exp (-2.0 * exposure * max (light, 0.0)), vec3 (contrast)); }
        vec3 lightOf (vec3 seen)
        {
            return -log (1.0 - pow (clamp (seen, 0.0, 0.999), vec3 (1.0 / contrast))) / (2.0 * exposure);
        }

        float burnOf (float d, float s)  { return s <= 0.0 ? (d >= 1.0 ? 1.0 : 0.0) : 1.0 - min (1.0, (1.0 - d) / s); }
        float dodgeOf (float d, float s) { return s >= 1.0 ? (d <= 0.0 ? 0.0 : 1.0) : min (1.0, d / (1.0 - s)); }

        // One channel of what is behind, d, and of the slice, s, both 0..1.
        float mixOne (float d, float s)
        {
            if (mode == 1)  return min (1.0, d + s);                                                          // add
            if (mode == 2)  return d + s - d * s;                                                             // screen
            if (mode == 3)  return max (d, s);                                                                // lighten only
            if (mode == 4)  return d * s;                                                                     // multiply
            if (mode == 5)  return min (d, s);                                                                // darken only
            if (mode == 6)  return max (0.0, d - s);                                                          // subtract
            if (mode == 8)  return d < 0.5 ? 2.0 * d * s : 1.0 - 2.0 * (1.0 - d) * (1.0 - s);                 // overlay
            if (mode == 9)                                                                                    // soft light
            {
                float g = d <= 0.25 ? ((16.0 * d - 12.0) * d + 4.0) * d : sqrt (d);
                return s <= 0.5 ? d - (1.0 - 2.0 * s) * d * (1.0 - d) : d + (2.0 * s - 1.0) * (g - d);
            }
            if (mode == 10) return s < 0.5 ? 2.0 * d * s : 1.0 - 2.0 * (1.0 - d) * (1.0 - s);                 // hard light
            if (mode == 11) return dodgeOf (d, s);
            if (mode == 12) return burnOf (d, s);
            if (mode == 13) return max (0.0, d + s - 1.0);                                                    // linear burn
            if (mode == 14) return s < 0.5 ? burnOf (d, 2.0 * s) : dodgeOf (d, 2.0 * s - 1.0);               // vivid light
            if (mode == 15) return s < 0.5 ? min (d, 2.0 * s) : max (d, 2.0 * s - 1.0);                       // pin light
            if (mode == 16) return clamp (d + 2.0 * s - 1.0, 0.0, 1.0);                                       // linear light
            if (mode == 17) return d + s >= 1.0 ? 1.0 : 0.0;                                                  // hard mix
            if (mode == 18) return abs (d - s);                                                               // difference
            if (mode == 19) return d + s - 2.0 * d * s;                                                       // exclusion
            if (mode == 20) return min (1.0, d / max (s, 1.0e-3));                                            // divide
            if (mode == 21) return clamp (d - s + 0.5, 0.0, 1.0);                                             // grain extract
            if (mode == 22) return clamp (d + s - 0.5, 0.0, 1.0);                                             // grain merge
            return s;
        }

        // Hue, saturation, colour and luminosity, as the W3C's compositing has them.
        float lumOf (vec3 c) { return dot (c, vec3 (0.3, 0.59, 0.11)); }
        vec3 clipped (vec3 c)
        {
            float l = lumOf (c), n = min (c.r, min (c.g, c.b)), x = max (c.r, max (c.g, c.b));
            if (n < 0.0) c = l + (c - l) * l / max (l - n, 1.0e-5);
            if (x > 1.0) c = l + (c - l) * (1.0 - l) / max (x - l, 1.0e-5);
            return c;
        }
        vec3 withLum (vec3 c, float l) { return clipped (c + (l - lumOf (c))); }
        float satOf (vec3 c) { return max (c.r, max (c.g, c.b)) - min (c.r, min (c.g, c.b)); }
        vec3 withSat (vec3 c, float s)
        {
            float n = min (c.r, min (c.g, c.b)), x = max (c.r, max (c.g, c.b));
            return x > n ? (c - n) * s / (x - n) : vec3 (0.0);
        }

        vec3 mixed (vec3 d, vec3 s)
        {
            if (mode == 23) return withLum (withSat (s, satOf (d)), lumOf (d));   // hue
            if (mode == 24) return withLum (withSat (d, satOf (s)), lumOf (d));   // saturation
            if (mode == 25) return withLum (s, lumOf (d));                        // colour
            if (mode == 26) return withLum (d, lumOf (s));                        // luminosity
            return vec3 (mixOne (d.r, s.r), mixOne (d.g, s.g), mixOne (d.b, s.b));
        }

        void main()
        {
            if (rimOnly > 0.5)
            {
                vec3 d = where - origin;
                float edge = 1.0 - max (abs (dot (d, plane[0])), abs (dot (d, plane[1]))) / halfSide;
                float line = 1.0 - smoothstep (0.0, 0.006, edge);
                gl_FragColor = vec4 (line * rim, 0.5 * line * max (rim.r, max (rim.g, rim.b)));
                return;
            }

            vec4 c = slabAt (where + cutShift);
            float a = c.a * alpha;
            if (blend == 4)
            {
                // Mixed as seen; what is behind changes only by as much as
                // the mix changes how it is seen, so light past what the
                // curve can show is kept.
                vec4 b = texture2D (below, gl_FragCoord.xy / belowSize);
                vec3 d = shown (b.rgb), l = shown (c.a * c.rgb);
                vec3 r = mixed (d, l);
                if (! (mode == 1 || mode == 2 || mode == 3 || mode == 6 || mode == 11 || mode == 18 || mode == 19))
                    r = mix (d, r, clamp (max (l.r, max (l.g, l.b)), 0.0, 1.0));
                r = mix (d, r, alpha);
                gl_FragColor = vec4 (max (b.rgb + lightOf (r) - lightOf (d), 0.0), b.a + opacity * a * (1.0 - b.a));
            }
            else if (blend == 3)
            {
                vec2 p = floor (gl_FragCoord.xy) + vec2 (seed * 37.0, seed * 91.0);
                float noise = fract (sin (dot (p, vec2 (12.9898, 78.233))) * 43758.5453);
                if (noise >= a)
                    discard;
                gl_FragColor = vec4 (c.rgb, opacity);
            }
            else
                gl_FragColor = vec4 (a * c.rgb, opacity * a);
        }
    )";

    constexpr const char* fullScreenVertexShader = R"(
        attribute vec2 position;
        varying vec2 uv;
        void main()
        {
            uv = position * 0.5 + 0.5;
            gl_Position = vec4 (position, 0.0, 1.0);
        }
    )";

    // One direction of a separable Gaussian. Samples sourceA (+ sourceB when
    // mixB = 1) so the first pass can blur accum + current in one go.
    constexpr const char* blurFragmentShader = R"(
        uniform sampler2D sourceA;
        uniform sampler2D sourceB;
        uniform float mixB;
        uniform vec2 texelStep;
        uniform float sigma;
        uniform int radius;
        varying vec2 uv;
        void main()
        {
            vec3 sum = vec3 (0.0);
            float total = 0.0;
            for (int i = -radius; i <= radius; ++i)
            {
                float w = exp (-float (i * i) / (2.0 * sigma * sigma));
                vec2 p = uv + texelStep * float (i);
                sum += w * (texture2D (sourceA, p).rgb + mixB * texture2D (sourceB, p).rgb);
                total += w;
            }
            gl_FragColor = vec4 (sum / total, 1.0);
        }
    )";

    // One layer onto what is under it. The layer's picture is its afterglow +
    // live beam + blur halo, tone mapped: brightness scales light before a
    // soft-saturating curve, contrast is a power curve after it (higher =
    // darker faint trails). Then it is combined with the canvas below by its
    // blend mode (scope::Blend). A layer is light on black, so the modes in
    // which black would wipe out what is below only act where the layer has
    // light: its brightness serves as its opacity.
    constexpr const char* blendFragmentShader = R"(
        uniform sampler2D below;
        uniform sampler2D accumulation;
        uniform sampler2D current;
        uniform sampler2D halo;
        uniform float exposure;
        uniform float contrast;
        uniform float haloGain;
        uniform int mode;
        varying vec2 uv;
        void main()
        {
            vec3 c = texture2D (accumulation, uv).rgb
                   + texture2D (current, uv).rgb
                   + haloGain * texture2D (halo, uv).rgb;
            vec3 s = pow (1.0 - exp (-c * exposure), vec3 (contrast));
            vec3 d = clamp (texture2D (below, uv).rgb, 0.0, 1.0);
            float a = clamp (max (s.r, max (s.g, s.b)), 0.0, 1.0);

            vec3 o = d + s;                                                   // add
            if (mode == 1)      o = 1.0 - (1.0 - d) * (1.0 - s);              // screen
            else if (mode == 2) o = mix (d, s, a);                            // normal
            else if (mode == 3) o = max (d, s);                               // lighten
            else if (mode == 4) o = mix (d, d * s, a);                        // multiply
            else if (mode == 5) o = mix (d, min (d, s), a);                   // darken
            else if (mode == 6) o = mix (d, mix (2.0 * d * s, 1.0 - 2.0 * (1.0 - d) * (1.0 - s), step (vec3 (0.5), d)), a);   // overlay
            else if (mode == 7) o = abs (d - s);                              // difference
            else if (mode == 8) o = d + s - 2.0 * d * s;                      // exclusion
            else if (mode == 9) o = d - s;                                    // subtract

            gl_FragColor = vec4 (clamp (o, 0.0, 1.0), 1.0);
        }
    )";

    constexpr const char* copyFragmentShader = R"(
        uniform sampler2D image;
        uniform float invert;     // 1: the negative of the image
        uniform float grey;       // above 0: only how bright it is, times this, for an eye of an anaglyph
        varying vec2 uv;
        void main()
        {
            vec3 c = texture2D (image, uv).rgb;
            c = mix (c, 1.0 - clamp (c, 0.0, 1.0), invert);
            if (grey > 0.0)
                c = vec3 (min (max (c.r, max (c.g, c.b)) * grey, 1.0));
            gl_FragColor = vec4 (c, 1.0);
        }
    )";

    using scope::plotRadius;
    constexpr float blueEyeGain = 1.6f;    // Red / blue: how much brighter the blue eye's picture is
    constexpr int panelMargin = 16;        // logical px around each square
    constexpr float baseExposure = 1.2f;   // at 100 % brightness
    constexpr float haloGain = 1.5f;
    constexpr int maxBlurRadius = 48;
    constexpr int previewMaxWidth = 640;
    // The steps through a field as a volume. On the screen each frame's
    // steps are placed differently and the afterglow evens them out, so
    // half as many do; with too short an afterglow for that they stay put,
    // and it takes them all. An image to save is one frame: it has more.
    constexpr int volumeSteps = 64, evenedVolumeSteps = 32, savedVolumeSteps = 192;
    constexpr float eveningAfterglowMs = 100.0f;
    constexpr int volumeSide = 256;        // of a saved volume, in voxels
    constexpr int sliceSide = 2048;        // of a saved slice, in pixels
    constexpr int imageLongSide = 5120;    // of a saved image, in pixels (never less than the screen's)
    constexpr float barY = -0.95f;         // correlation bar height in the goniometer
    constexpr float fieldSheet = 40.0f;    // half the side of a plane of a field: it goes on for ever, this is far enough

    using scope::leftColour;
    using scope::rightColour;
    const juce::Colour backgroundColour (0xff09090b);

    std::unique_ptr<juce::OpenGLShaderProgram> buildShader (juce::OpenGLContext& ctx, const char* vs, const char* fs)
    {
        auto program = std::make_unique<juce::OpenGLShaderProgram> (ctx);
        if (program->addVertexShader (juce::OpenGLHelpers::translateVertexShaderToV3 (vs))
            && program->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (fs))
            && program->link())
            return program;

        DBG ("Shader error: " << program->getLastError());
        return nullptr;
    }

    void bindTexture (int unit, GLuint texture)
    {
        glActiveTexture (GL_TEXTURE0 + (GLenum) unit);
        glBindTexture (GL_TEXTURE_2D, texture);
    }
}

//==============================================================================
// One layer of a scope: the buffers its picture builds up in. Lives on the
// GL thread.
class ScopeComponent::LayerRenderer
{
public:
    LayerRenderer (ScopeComponent& ownerToUse, const scope::CurveFeed& feedToDraw)
        : owner (ownerToUse), feed (feedToDraw)
    {
    }

    ~LayerRenderer()
    {
        for (auto* target : { &accumTarget, &currentTarget, &blurTempTarget, &blurTarget, &volumeTarget, &sliceTarget, &sliceBelow })
            target->release();
        for (auto texture : { fieldTexture, spectrumTexture })
            if (texture != 0)
                glDeleteTextures (1, &texture);
        for (auto& held : heldFields)
            if (held.texture != 0)
                glDeleteTextures (1, &held.texture);
    }

    // Brings accumTarget, currentTarget and blurTarget up to date.
    // The picture is w x h; pixelW is how many pixels across it is drawn with.
    void render (View, const scope::Camera& camera, int w, int h, int pixelW, float scale, double dtMs);

    // Has a field that fills space, so it can be saved as a volume; and the
    // block about the scene's centre worth saving of it: half its side.
    bool hasVolume() const { return frame != nullptr && frame->numSources > 0 && ! frame->spectrum && fieldTexture != 0; }
    float volumeHalfSide() const;

    // One cut through that field, over the whole of the bound target: at
    // a depth along the third of the axes, as a slab half as thick as slab.
    // slice: the slice it is, if it is one, so a frozen one shows its own field.
    void drawVoxels (float halfSide, float depth, const scope::Mat3& axes = {}, float slab = 0.0f, int slice = -1);

    ScopeComponent& owner;
    const scope::CurveFeed& feed;
    int eye = 0;                                     // which eye's picture this keeps (stereo)
    bool seen = true;                                // still asked for this frame
    Look look {};                                    // what the last render used
    std::shared_ptr<const scope::Frame> frame;       // and the frame it drew, if there is one yet
    int blurRadius = 0;
    RenderTarget accumTarget, currentTarget, blurTempTarget, blurTarget;

private:
    void uploadField();
    void uploadWaves (const scope::Frame&, GLuint& texture, const scope::Frame*& uploaded);
    void useSources (juce::OpenGLShaderProgram&);
    void useSources (juce::OpenGLShaderProgram&, const scope::Frame&, GLuint texture);
    void drawField (const PanelPlacement&, const scope::Camera& camera, float alphaScale);
    void drawVolume (const PanelPlacement&, const scope::Camera& camera);
    void drawSlices (const PanelPlacement&, const scope::Camera& camera);

    RenderTarget volumeTarget;                       // the field as a volume, at half resolution
    RenderTarget sliceTarget;                        // or as slices, at full resolution
    RenderTarget sliceBelow;                         // and the slices behind one that has to see them (SliceBlend)

    GLuint fieldTexture = 0;                         // the sources' waves, one row each
    GLuint spectrumTexture = 0;                      // or their spectrograms, one under the other
    const scope::Frame* fieldUploaded = nullptr;     // the frame whose waves are in it
    std::vector<float> fieldPixels;

    // A frozen slice's field (Frame::sliceHeld): its waves, in a texture of its own.
    struct HeldField
    {
        GLuint texture = 0;
        const scope::Frame* uploaded = nullptr;
    };
    std::array<HeldField, scope::maxSlices> heldFields;
};

//==============================================================================
void ScopeComponent::RenderTarget::ensure (int w, int h, bool halfFloat)
{
    w = juce::jmax (1, w);
    h = juce::jmax (1, h);
    if (fbo != 0 && w == width && h == height)
        return;

    release();

    // Half-float so slow decays fade smoothly to zero instead of leaving
    // 8-bit rounding ghosts, and bright overlaps can exceed 1.0.
    glGenTextures (1, &texture);
    glBindTexture (GL_TEXTURE_2D, texture);
    if (halfFloat)
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    else
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture (GL_TEXTURE_2D, 0);

    glGenFramebuffers (1, &fbo);
    glBindFramebuffer (GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    jassert (glCheckFramebufferStatus (GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glClearColor (0.0f, 0.0f, 0.0f, 0.0f);
    glClear (GL_COLOR_BUFFER_BIT);

    width = w;
    height = h;
}

void ScopeComponent::RenderTarget::release()
{
    if (fbo != 0) glDeleteFramebuffers (1, &fbo);
    if (texture != 0) glDeleteTextures (1, &texture);
    fbo = texture = 0;
    width = height = 0;
}

void ScopeComponent::RenderTarget::bind() const
{
    glBindFramebuffer (GL_FRAMEBUFFER, fbo);
    glViewport (0, 0, width, height);
}

//==============================================================================
ScopeComponent::ScopeComponent (LayerProvider layerProvider, bool labels)
    : provider (std::move (layerProvider)), showLabels (labels)
{
    setOpaque (true);

    // macOS only offers modern GL through a core profile. Elsewhere take the
    // driver's default context: a Raspberry Pi 4 has no 3.2 core profile, and
    // everything here also runs on GL 2.1 with the usual extensions.
   #if JUCE_MAC
    context.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
   #endif
    context.setRenderer (this);
    context.setContinuousRepainting (true);
    context.setComponentPaintingEnabled (showLabels);
    context.attachTo (*this);

    if (showLabels)
        startTimerHz (10);
}

ScopeComponent::ScopeComponent (const scope::CurveFeed& feed, bool labels)
    : ScopeComponent ([&feed] (LayerList& list) { list[0] = { &feed, {} }; return 1; }, labels)
{
}

void ScopeComponent::setLayerProvider (LayerProvider layerProvider)
{
    const juce::SpinLock::ScopedLockType lock (providerLock);
    provider = std::move (layerProvider);
}

juce::String ScopeComponent::getRendererName() const
{
    const juce::SpinLock::ScopedLockType lock (rendererNameLock);
    return rendererName;
}

ScopeComponent::~ScopeComponent()
{
    stopTimer();
    context.detach();   // the layers go in openGLContextClosing
}

//==============================================================================
int ScopeComponent::numPanels (Layout layout)
{
    return layout == Layout::sideBySide ? 2 : 1;
}

juce::Rectangle<int> ScopeComponent::panelBounds (Layout layout, int panel, int w, int h, int margin)
{
    if (layout == Layout::sideBySide)
    {
        const int halfW = w / 2;
        const int side = juce::jmax (1, juce::jmin (halfW, h) - margin);
        return { panel * halfW + (halfW - side) / 2, (h - side) / 2, side, side };
    }

    const int side = juce::jmax (1, juce::jmin (w, h) - margin);
    return { (w - side) / 2, (h - side) / 2, side, side };
}

//==============================================================================
void ScopeComponent::timerCallback()
{
    const int layout = drawnLayout.load();
    const bool inverted = pictureInverted.load();
    if (shownLayout.exchange (layout) != layout || inverted != shownInverted)
    {
        shownInverted = inverted;
        repaint();
    }
}

void ScopeComponent::resized()
{
    width.store (getWidth());
    height.store (getHeight());
}

void ScopeComponent::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onDoubleClick)
        onDoubleClick();
}

void ScopeComponent::paint (juce::Graphics& g)
{
    if (shownLayout.load() < 0)
        return;   // a plane turned in space: the labels have no fixed place

    const auto layout = (Layout) juce::jlimit (0, 3, shownLayout.load());
    if (layout == Layout::mono)
        return;
    g.setFont (14.0f);

    if (layout == Layout::sideBySide)
    {
        g.setColour ((shownInverted ? juce::Colours::black : juce::Colours::white).withAlpha (0.45f));
        const auto half = getLocalBounds().withWidth (getWidth() / 2).reduced (12);
        g.drawText ("L", half, juce::Justification::topLeft);
        g.drawText ("R", half.translated (getWidth() / 2, 0), juce::Justification::topLeft);
        return;
    }

    if (layout == Layout::overlay)
    {
        const auto area = getLocalBounds().reduced (12);
        g.setColour (leftColour);
        g.drawText ("L", area, juce::Justification::topLeft);
        g.setColour (rightColour);
        g.drawText ("R", area.translated (16, 0), juce::Justification::topLeft);
        return;
    }

    // Mid / side: label the axes inside the square.
    const auto panel = panelBounds (layout, 0, getWidth(), getHeight(), panelMargin).toFloat();
    auto toPx = [&panel] (float nx, float ny)
    {
        return juce::Point<float> (panel.getX() + (nx * 0.5f + 0.5f) * panel.getWidth(),
                                   panel.getY() + (0.5f - ny * 0.5f) * panel.getHeight());
    };
    auto label = [&g, &toPx] (const juce::String& text, float nx, float ny)
    {
        g.drawText (text, juce::Rectangle<float> (40.0f, 18.0f).withCentre (toPx (nx, ny)),
                    juce::Justification::centred);
    };

    g.setColour ((shownInverted ? juce::Colours::black : juce::Colours::white).withAlpha (0.45f));
    g.setFont (13.0f);
    label ("M", 0.0f, 0.97f);
    label ("S", 0.96f, 0.05f);
    label ("L", -0.68f, 0.72f);
    label ("R", 0.68f, 0.72f);
    g.setFont (11.0f);
    label ("-1", -0.85f, barY + 0.07f);
    label ("0", 0.0f, barY + 0.07f);
    label ("+1", 0.85f, barY + 0.07f);
}

//==============================================================================
void ScopeComponent::newOpenGLContextCreated()
{
    {
        auto text = [] (GLenum name) { return juce::String::fromUTF8 ((const char*) glGetString (name)); };
        const auto name = text (GL_RENDERER) + ", GL " + text (GL_VERSION);
        juce::Logger::writeToLog ("CircleScope renderer: " + name);
        const juce::SpinLock::ScopedLockType lock (rendererNameLock);
        rendererName = name;
    }

    lineShader = buildShader (context, lineVertexShader, lineFragmentShader);
    fieldShader = buildShader (context, fieldVertexShader, fieldFragmentShader.toRawUTF8());
    volumeShader = buildShader (context, volumeVertexShader, volumeFragmentShader.toRawUTF8());
    voxelShader = buildShader (context, fullScreenVertexShader, voxelFragmentShader.toRawUTF8());
    sliceShader = buildShader (context, fieldVertexShader, sliceFragmentShader.toRawUTF8());
    blurShader = buildShader (context, fullScreenVertexShader, blurFragmentShader);
    blendShader = buildShader (context, fullScreenVertexShader, blendFragmentShader);
    copyShader = buildShader (context, fullScreenVertexShader, copyFragmentShader);
    if (lineShader == nullptr || fieldShader == nullptr || blurShader == nullptr || blendShader == nullptr || copyShader == nullptr)
    {
        lineShader.reset();
        fieldShader.reset();
        volumeShader.reset();
        voxelShader.reset();
        sliceShader.reset();
        blurShader.reset();
        blendShader.reset();
        copyShader.reset();
        return;
    }

    linePosition = glGetAttribLocation (lineShader->getProgramID(), "position");
    lineOther = glGetAttribLocation (lineShader->getProgramID(), "other");
    lineDepth = glGetAttribLocation (lineShader->getProgramID(), "depth");
    lineColour = glGetAttribLocation (lineShader->getProgramID(), "colour");

    if (glGenVertexArrays != nullptr)   // optional on a GL 2.1 context
        glGenVertexArrays (1, &vao);
    glGenBuffers (1, &vbo);
}

void ScopeComponent::openGLContextClosing()
{
    layers.clear();
    for (auto& target : canvas)
        target.release();
    for (auto& target : previewTargets)
        target.release();
    if (vbo != 0) glDeleteBuffers (1, &vbo);
    if (vao != 0) glDeleteVertexArrays (1, &vao);
    vbo = vao = 0;
    lineShader.reset();
    fieldShader.reset();
    volumeShader.reset();
    voxelShader.reset();
    sliceShader.reset();
    blurShader.reset();
    blendShader.reset();
    copyShader.reset();
}

//==============================================================================
// How a layer is to be shown, or the defaults where there is none.
ScopeComponent::Look ScopeComponent::readLook (const ScopeParamSet* params)
{
    using namespace scope;
    auto get = [params] (int index) { return params != nullptr ? params->get (index) : paramTable[index].def; };

    return { juce::jlimit (0, 9, (int) get (pBlend)),
             get (pAfterglow),
             get (pBrightness) * 0.01f,
             get (pContrast) * 0.01f,
             get (pBlur),
             get (pViewYaw),
             get (pViewPitch),
             get (pViewRoll),
             { get (pCamX), get (pCamY), get (pCamZ) },
             get (pFieldVolume) > 0.5f,
             0.5f * std::pow (80.0f, get (pFieldDensity) * 0.01f),
             get (pFieldFocus),
             get (pFieldAperture) * 0.01f,
             get (pAlpha) * 0.01f,
             get (pFieldInterfere) > 0.5f,
             get (pFieldSaturation) * 0.01f,
             get (pInvert) > 0.5f,
             sliceStackOf (get) };
}

scope::Camera ScopeComponent::cameraOf (const Look& look)
{
    return { look.viewYaw, look.viewPitch, look.viewRoll, look.cameraAt };
}

// flat: the plane lies in the panel, so nothing can fall outside its square.
// A plane turned in space can reach past it, and may draw anywhere.
ScopeComponent::PanelPlacement ScopeComponent::placePanel (Layout layout, int panel, int w, int h, int margin, View view, bool flat)
{
    // Lay the panels out on the whole virtual canvas, then shift by where
    // this component's part of it starts. GL's y axis points up.
    const float vw = juce::jmax (1.0e-4f, view.w), vh = juce::jmax (1.0e-4f, view.h);
    const int canvasW = juce::roundToInt ((float) w / vw), canvasH = juce::roundToInt ((float) h / vh);
    const int originX = juce::roundToInt (view.x * (float) canvasW);
    const int originY = juce::roundToInt ((1.0f - view.y - vh) * (float) canvasH);

    const auto b = panelBounds (layout, panel, canvasW, canvasH, margin).translated (-originX, -originY);
    return { (float) b.getWidth() / (float) w,
             (float) b.getHeight() / (float) h,
             2.0f * (float) b.getCentreX() / (float) w - 1.0f,
             2.0f * (float) b.getCentreY() / (float) h - 1.0f,
             flat ? b.getIntersection ({ 0, 0, w, h }) : juce::Rectangle<int> (0, 0, w, h) };
}

// Half the line thickness (~2.4 px in all), in panel coordinates. It follows
// the canvas, so every tile of a divided picture draws lines equally thick.
float ScopeComponent::lineHalfWidthFor (Layout layout, View view, int w, int h, int margin, float scale)
{
    const int side = panelBounds (layout, 0, juce::roundToInt ((float) w / juce::jmax (1.0e-4f, view.w)),
                                  juce::roundToInt ((float) h / juce::jmax (1.0e-4f, view.h)), margin).getWidth();
    return 1.2f * scale / (float) side;
}

// Aims the line shader at a panel, for points in the scene (orient: the
// camera) or on a plane (the plane as the camera sees it), with lines of
// the given thickness. False if none of it is on this screen.
bool ScopeComponent::usePanel (const PanelPlacement& p, const scope::Mat3& planeToView, float halfWidth, scope::Vec3 shift)
{
    if (p.scissor.isEmpty())
        return false;

    // The placement is in the picture's pixels; a squeezed eye has fewer across.
    const int left = (int) std::floor ((float) p.scissor.getX() * squeeze);
    const int right = (int) std::ceil ((float) p.scissor.getRight() * squeeze);
    glScissor (left, p.scissor.getY(), right - left, p.scissor.getHeight());
    setLineTransform (p.scaleX, p.scaleY, p.offsetX, p.offsetY);
    lineShader->setUniformMat3 ("orient", planeToView.m, 1, GL_FALSE);
    lineShader->setUniform ("shift", shift.x, shift.y, shift.z);
    lineShader->setUniform ("halfWidth", halfWidth);
    return true;
}

//==============================================================================
void ScopeComponent::addFullScreenQuad (float r, float g, float b, float a)
{
    auto v = [=] (float x, float y) { return Vertex { x, y, r, g, b, a }; };
    vertices.insert (vertices.end(), { v (-1, -1), v (1, -1), v (1, 1), v (-1, -1), v (1, 1), v (-1, 1) });
}

// The guides are half as thick as the traces.
void ScopeComponent::addTrajectoryGuides()
{
    using scope::addSegment;
    const float c = 0.18f, thin = 0.5f;
    auto v = [c] (float x, float y) { return Vertex { x, y, c, c, c * 1.1f, 1.0f }; };

    addSegment (vertices, v (-1.0f, 0.0f), v (1.0f, 0.0f), thin);
    addSegment (vertices, v (0.0f, -1.0f), v (0.0f, 1.0f), thin);

    constexpr int steps = 128;
    for (int i = 0; i < steps; ++i)
    {
        const float a0 = juce::MathConstants<float>::twoPi * (float) i / steps;
        const float a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / steps;
        addSegment (vertices, v (plotRadius * std::cos (a0), plotRadius * std::sin (a0)),
                    v (plotRadius * std::cos (a1), plotRadius * std::sin (a1)), thin);
    }
}

void ScopeComponent::addGoniometerGuides (float shown)
{
    using scope::addSegment;
    const float c = 0.18f, thin = 0.5f;
    auto v = [c] (float x, float y, float k = 1.0f) { return Vertex { x, y, c * k, c * k, c * 1.1f * k, 1.0f }; };

    const float d = plotRadius * 0.7071f;
    addSegment (vertices, v (0.0f, -plotRadius), v (0.0f, plotRadius), thin);           // mono (M)
    addSegment (vertices, v (-plotRadius, 0.0f), v (plotRadius, 0.0f), thin);           // anti-phase (S)
    addSegment (vertices, v (-d, -d, 0.6f), v (d, d, 0.6f), thin);                       // R only
    addSegment (vertices, v (-d, d, 0.6f), v (d, -d, 0.6f), thin);                       // L only

    // Correlation bar: track, centre tick, and a marker coloured by sign.
    const float barHalf = 0.85f;
    addSegment (vertices, v (-barHalf, barY), v (barHalf, barY), thin);
    addSegment (vertices, v (0.0f, barY - 0.02f), v (0.0f, barY + 0.02f), thin);

    const auto markerColour = shown > 0.3f ? juce::Colour (0xff97c459)
                            : shown >= 0.0f ? juce::Colour (0xffef9f27)
                                            : juce::Colour (0xffe24b4a);
    const float mx = barHalf * juce::jlimit (-1.0f, 1.0f, shown);
    const Vertex top { mx, barY + 0.035f, markerColour.getFloatRed(), markerColour.getFloatGreen(), markerColour.getFloatBlue(), 1.0f };
    Vertex bottom = top;
    bottom.y = barY - 0.035f;
    addSegment (vertices, bottom, top, thin * 3.0f);
}

//==============================================================================
void ScopeComponent::drawVertices (const std::vector<Vertex>& toDraw, GLint positionAttrib, GLint colourAttrib)
{
    if (toDraw.empty() || positionAttrib < 0)
        return;

    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (toDraw.size() * sizeof (Vertex)), toDraw.data(), GL_STREAM_DRAW);

    glEnableVertexAttribArray ((GLuint) positionAttrib);
    glVertexAttribPointer ((GLuint) positionAttrib, 2, GL_FLOAT, GL_FALSE, sizeof (Vertex), nullptr);
    if (colourAttrib >= 0)
    {
        glEnableVertexAttribArray ((GLuint) colourAttrib);
        glVertexAttribPointer ((GLuint) colourAttrib, 4, GL_FLOAT, GL_FALSE, sizeof (Vertex),
                               reinterpret_cast<void*> (2 * sizeof (float)));
    }

    // Only the line shader has colours, and with them the lines' corners.
    const GLint otherAttrib = colourAttrib >= 0 ? lineOther : -1;
    const GLint depthAttrib = colourAttrib >= 0 ? lineDepth : -1;
    if (otherAttrib >= 0)
    {
        glEnableVertexAttribArray ((GLuint) otherAttrib);
        glVertexAttribPointer ((GLuint) otherAttrib, 3, GL_FLOAT, GL_FALSE, sizeof (Vertex),
                               reinterpret_cast<void*> (6 * sizeof (float)));
    }
    if (depthAttrib >= 0)
    {
        glEnableVertexAttribArray ((GLuint) depthAttrib);
        glVertexAttribPointer ((GLuint) depthAttrib, 2, GL_FLOAT, GL_FALSE, sizeof (Vertex),
                               reinterpret_cast<void*> (9 * sizeof (float)));
    }

    glDrawArrays (GL_TRIANGLES, 0, (GLsizei) toDraw.size());

    glDisableVertexAttribArray ((GLuint) positionAttrib);
    if (colourAttrib >= 0)
        glDisableVertexAttribArray ((GLuint) colourAttrib);
    if (otherAttrib >= 0)
        glDisableVertexAttribArray ((GLuint) otherAttrib);
    if (depthAttrib >= 0)
        glDisableVertexAttribArray ((GLuint) depthAttrib);
}

void ScopeComponent::drawFullScreen (const juce::OpenGLShaderProgram& program)
{
    vertices.clear();
    addFullScreenQuad (0.0f, 0.0f, 0.0f, 0.0f);
    drawVertices (vertices, glGetAttribLocation (program.getProgramID(), "position"), -1);
}

void ScopeComponent::useLineShader (float alphaScale)
{
    lineShader->use();
    lineShader->setUniform ("alphaScale", alphaScale);
    lineShader->setUniform ("eye", scope::eyeDistance);
    lineShader->setUniform ("eyeX", eyeX);
    lineShader->setUniform ("halfWidth", 0.0f);
    lineShader->setUniformMat3 ("orient", scope::Mat3().m, 1, GL_FALSE);
    lineShader->setUniform ("shift", 0.0f, 0.0f, 0.0f);
    setLineTransform (1.0f, 1.0f, 0.0f, 0.0f);
}

void ScopeComponent::setLineTransform (float scaleX, float scaleY, float offsetX, float offsetY)
{
    lineShader->setUniform ("transform", scaleX, scaleY, offsetX, offsetY);
}

//==============================================================================
void ScopeComponent::LayerRenderer::render (View view, const scope::Camera& camera, int w, int h, int pixelW, float scale, double dtMs)
{
    // Take the newest frame, and say this feed is being watched so one that
    // is made on demand gets its next. With no new one the last is drawn
    // again; with none at all yet, only the afterglow is kept up.
    if (auto newest = feed.getLatest())
        frame = std::move (newest);
    feed.request();

    look = readLook (&feed.params);
    const auto layout = frame != nullptr ? frame->layout : Layout::sideBySide;
    const bool flat = (frame == nullptr || frame->flat) && camera.atRest();

    // The afterglow decays by the time since the last frame, so it does not
    // depend on the frame rate.
    const float keep = look.afterglowMs >= 1.0f ? (float) std::exp (-dtMs / (double) look.afterglowMs) : 0.0f;
    const int margin = juce::roundToInt ((float) panelMargin * scale);
    const float halfWidth = lineHalfWidthFor (layout, view, w, h, margin, scale);

    accumTarget.ensure (pixelW, h);
    currentTarget.ensure (pixelW, h);
    blurTempTarget.ensure (pixelW / 2, h / 2);
    blurTarget.ensure (pixelW / 2, h / 2);

    // 1. Afterglow decays (dst *= keep); the live-beam buffer starts empty.
    accumTarget.bind();
    owner.useLineShader (1.0f);
    glBlendFunc (GL_ZERO, GL_SRC_ALPHA);
    owner.vertices.clear();
    owner.addFullScreenQuad (0.0f, 0.0f, 0.0f, keep);
    owner.drawVertices (owner.vertices, owner.linePosition, owner.lineColour);

    currentTarget.bind();
    glClearColor (0.0f, 0.0f, 0.0f, 0.0f);
    glClear (GL_COLOR_BUFFER_BIT);

    // 2. This frame's traces: added to the afterglow at (1 - keep) so its
    //    steady state matches "off", and to the live beam at full strength
    //    so a shape that just moved is never dim.
    glBlendFunc (GL_SRC_ALPHA, GL_ONE);
    if (frame != nullptr && frame->numSources > 0)
    {
        uploadField();
        const auto placement = placePanel (layout, 0, w, h, margin, view, false);

        // A spectrogram is flat: it is on its plane, volume or not.
        const bool slices = look.slices.count > 0 && owner.sliceShader != nullptr && ! frame->spectrum;
        if (slices || (look.fieldVolume && owner.volumeShader != nullptr && ! frame->spectrum))
        {
            // The slices, or the volume at half size (or whole, drawn
            // fine), once; then that onto both buffers.
            auto& target = slices ? sliceTarget : volumeTarget;
            if (slices)
            {
                target.ensure (pixelW, h);
                target.bind();
                glClearColor (0.0f, 0.0f, 0.0f, 0.0f);
                glClear (GL_COLOR_BUFFER_BIT);
                glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                drawSlices (placement, camera);
            }
            else
            {
                const int part = owner.fineVolume ? 1 : 2;
                target.ensure (pixelW / part, h / part);
                target.bind();
                glDisable (GL_BLEND);
                drawVolume (placement, camera);
                glEnable (GL_BLEND);
            }

            glBlendFunc (GL_CONSTANT_ALPHA, GL_ONE);
            owner.copyShader->use();
            owner.copyShader->setUniform ("image", (GLint) 0);
            owner.copyShader->setUniform ("invert", 0.0f);
            owner.copyShader->setUniform ("grey", 0.0f);
            for (auto* target : { &accumTarget, &currentTarget })
            {
                target->bind();
                glBlendColor (0.0f, 0.0f, 0.0f, target == &accumTarget ? 1.0f - keep : 1.0f);
                bindTexture (0, slices ? sliceTarget.texture : volumeTarget.texture);
                owner.drawFullScreen (*owner.copyShader);
            }
            bindTexture (0, 0);
            glBlendFunc (GL_SRC_ALPHA, GL_ONE);
        }
        else
        {
            accumTarget.bind();
            drawField (placement, camera, 1.0f - keep);
            currentTarget.bind();
            drawField (placement, camera, 1.0f);
        }
    }

    glEnable (GL_SCISSOR_TEST);
    for (int panel = 0; frame != nullptr && frame->numSources == 0 && panel < numPanels (layout); ++panel)
    {
        const auto placement = placePanel (layout, panel, w, h, margin, view, flat);

        for (auto* target : { &accumTarget, &currentTarget })
        {
            target->bind();
            owner.useLineShader ((target == &accumTarget ? 1.0f - keep : 1.0f) * look.alpha);
            if (owner.usePanel (placement, camera.turn, halfWidth, camera.shift))
                owner.drawVertices (frame->panels[panel].triangles, owner.linePosition, owner.lineColour);
        }
    }
    glDisable (GL_SCISSOR_TEST);

    // 3. Gaussian blur of (afterglow + beam) at half resolution, two passes.
    blurRadius = juce::jlimit (0, maxBlurRadius, juce::roundToInt (look.blurPx * scale * 0.5f));
    if (blurRadius > 0)
    {
        auto& shader = *owner.blurShader;
        glDisable (GL_BLEND);
        shader.use();
        shader.setUniform ("sourceA", (GLint) 0);
        shader.setUniform ("sourceB", (GLint) 1);
        shader.setUniform ("sigma", juce::jmax (0.5f, (float) blurRadius / 2.5f));
        shader.setUniform ("radius", (GLint) blurRadius);

        blurTempTarget.bind();
        bindTexture (0, accumTarget.texture);
        bindTexture (1, currentTarget.texture);
        shader.setUniform ("mixB", 1.0f);
        shader.setUniform ("texelStep", 1.0f / (float) blurTempTarget.width, 0.0f);
        owner.drawFullScreen (shader);

        blurTarget.bind();
        bindTexture (0, blurTempTarget.texture);
        bindTexture (1, blurTempTarget.texture);
        shader.setUniform ("mixB", 0.0f);
        shader.setUniform ("texelStep", 0.0f, 1.0f / (float) blurTarget.height);
        owner.drawFullScreen (shader);
        glEnable (GL_BLEND);
    }
}

// Puts the mirrored sound of the frame's sources in the texture, one row
// each. Their spectrograms, which are as many values but in another shape,
// have a texture of their own.
void ScopeComponent::LayerRenderer::uploadField()
{
    uploadWaves (*frame, frame->spectrum ? spectrumTexture : fieldTexture, fieldUploaded);
}

void ScopeComponent::LayerRenderer::uploadWaves (const scope::Frame& from, GLuint& texture, const scope::Frame*& uploaded)
{
    const bool spectrum = from.spectrum;
    const int perSource = scope::fieldSamples * scope::fieldBands;
    const int across = spectrum ? scope::spectrumSize : scope::fieldSamples;
    const int rows = scope::maxFieldSources * perSource / across;

    if (texture == 0)
    {
        glGenTextures (1, &texture);
        glBindTexture (GL_TEXTURE_2D, texture);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, across, rows, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        uploaded = nullptr;
    }

    if (uploaded == &from)
        return;
    uploaded = &from;

    fieldPixels.assign ((size_t) (across * rows), 0.0f);
    for (int k = 0; k < juce::jmin (from.numSources, scope::maxFieldSources); ++k)
    {
        // A source's rows: its bands of pitch, or its picture.
        const auto& samples = from.sources[k].samples;
        std::copy_n (samples.begin(), juce::jmin (samples.size(), (size_t) perSource), fieldPixels.begin() + k * perSource);
    }

    glBindTexture (GL_TEXTURE_2D, texture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, across, rows, GL_RED, GL_FLOAT, fieldPixels.data());
    glBindTexture (GL_TEXTURE_2D, 0);
}

// Tells a field shader about the frame's sources, and gives it their sound.
void ScopeComponent::LayerRenderer::useSources (juce::OpenGLShaderProgram& shader)
{
    useSources (shader, *frame, fieldTexture);
}

// The same for the sources of another frame, whose waves are in texture:
// a frozen slice's. Everything but the sound and where it comes from is
// still the live frame's.
void ScopeComponent::LayerRenderer::useSources (juce::OpenGLShaderProgram& shader, const scope::Frame& from, GLuint texture)
{
    const int count = juce::jmin (from.numSources, scope::maxFieldSources);
    float at[scope::maxFieldSources * 3] {}, fade[scope::maxFieldSources] {};
    float level[scope::maxFieldSources * scope::fieldBands] {};
    float fadeCurve[scope::maxFieldSources * scope::fieldCurvePoints] {};
    float axes[scope::maxFieldSources * 9] {};
    float heard[scope::maxFieldSources * scope::fieldBands] {}, anyHeard[scope::fieldBands] {};
    GLint heardCount[scope::maxFieldSources] {}, anyCount = 0;
    bool anyBand[scope::fieldBands] {};

    for (int k = 0; k < count; ++k)
    {
        const auto& s = from.sources[k];
        at[k * 3] = s.at.x;     at[k * 3 + 1] = s.at.y;     at[k * 3 + 2] = s.at.z;
        fade[k] = s.fade;
        std::copy_n (s.fadeCurve, scope::fieldCurvePoints, fadeCurve + k * scope::fieldCurvePoints);
        std::copy_n (s.level, scope::fieldBands, level + k * scope::fieldBands);

        // The bands the shaders need not go through: those they would find
        // too faint at every point (0.004, there). A fade curve above 1
        // makes a band stronger than its level somewhere.
        const float most = juce::jmax (1.0f, *std::max_element (s.fadeCurve, s.fadeCurve + scope::fieldCurvePoints));
        for (int b = 0; b < scope::fieldBands; ++b)
            if (s.level[b] * most > 0.004f)
            {
                heard[k * scope::fieldBands + heardCount[k]++] = (float) b;
                anyBand[b] = true;
            }

        // The plane turned back: its transpose.
        for (int col = 0; col < 3; ++col)
            for (int row = 0; row < 3; ++row)
                axes[k * 9 + col * 3 + row] = s.plane.m[row * 3 + col];
    }

    for (int b = 0; b < scope::fieldBands; ++b)
        if (anyBand[b])
            anyHeard[anyCount++] = (float) b;

    shader.use();
    const auto program = shader.getProgramID();
    glUniform1iv (glGetUniformLocation (program, "heardCount"), scope::maxFieldSources, heardCount);
    glUniform1fv (glGetUniformLocation (program, "heard"), scope::maxFieldSources * scope::fieldBands, heard);
    glUniform1fv (glGetUniformLocation (program, "anyHeard"), scope::fieldBands, anyHeard);
    shader.setUniform ("anyCount", anyCount);
    glUniform3fv (glGetUniformLocation (program, "sourceAt"), scope::maxFieldSources, at);
    glUniform3fv (glGetUniformLocation (program, "bandColour"), scope::fieldBands, &frame->bandColour[0][0]);
    glUniform1fv (glGetUniformLocation (program, "bandLevel"), scope::maxFieldSources * scope::fieldBands, level);
    glUniform1fv (glGetUniformLocation (program, "sourceFade"), scope::maxFieldSources, fade);
    glUniform1fv (glGetUniformLocation (program, "fadeCurve"), scope::maxFieldSources * scope::fieldCurvePoints, fadeCurve);
    glUniformMatrix3fv (glGetUniformLocation (program, "sourceAxes"), scope::maxFieldSources, GL_FALSE, axes);
    shader.setUniform ("count", (GLint) count);
    shader.setUniform ("colourAlpha", look.alpha);
    shader.setUniform ("interfere", look.fieldInterfere ? 1.0f : 0.0f);
    shader.setUniform ("pure", juce::jlimit (0.0f, 1.0f, look.fieldPure));
    shader.setUniform ("reach", juce::jmax (1.0e-3f, from.reach));
    shader.setUniform ("rings", from.rings ? 1.0f : 0.0f);
    shader.setUniform ("shells", frame->shells ? 1.0f : 0.0f);
    shader.setUniform ("eq", frame->eq ? 1.0f : 0.0f);
    shader.setUniform ("eqWidth", frame->eqWidth / scope::fieldBandOctaves);
    glUniform1fv (glGetUniformLocation (program, "curve"), scope::fieldCurvePoints, frame->curve);
    glUniform1fv (glGetUniformLocation (program, "show"), scope::fieldCurvePoints, frame->show);
    shader.setUniform ("eye", scope::eyeDistance);
    shader.setUniform ("eyeX", owner.eyeX);
    shader.setUniform ("waves", (GLint) 0);
    bindTexture (0, texture);
}

// The field of the frame, on each of the planes its sources lie on,
// into the bound target.
void ScopeComponent::LayerRenderer::drawField (const PanelPlacement& p, const scope::Camera& camera, float alphaScale)
{
    auto& shader = *owner.fieldShader;
    useSources (shader);
    shader.setUniform ("alphaScale", alphaScale);
    shader.setUniform ("spectrum", frame->spectrum ? 1.0f : 0.0f);
    shader.setUniform ("spectra", (GLint) 1);
    bindTexture (1, spectrumTexture);
    shader.setUniform ("transform", p.scaleX, p.scaleY, p.offsetX, p.offsetY);
    shader.setUniformMat3 ("camera", camera.turn.m, 1, GL_FALSE);
    shader.setUniform ("cameraShift", camera.shift.x, camera.shift.y, camera.shift.z);

    owner.vertices.clear();
    auto v = [] (float x, float y) { return Vertex { x * fieldSheet, y * fieldSheet, 0.0f, 0.0f, 0.0f, 0.0f }; };
    owner.vertices.insert (owner.vertices.end(), { v (-1, -1), v (1, -1), v (1, 1), v (-1, -1), v (1, 1), v (-1, 1) });
    const auto position = glGetAttribLocation (shader.getProgramID(), "position");

    // Each plane once, however many sources lie on it.
    const int count = juce::jmin (frame->numSources, scope::maxFieldSources);
    for (int k = 0; k < count; ++k)
    {
        const auto& s = frame->sources[k];
        bool drawn = false;
        for (int j = 0; j < k; ++j)
            drawn = drawn || (frame->sources[j].plane.isNear (s.plane) && frame->sources[j].at.isNear (s.at));
        if (drawn)
            continue;

        shader.setUniformMat3 ("plane", s.plane.m, 1, GL_FALSE);
        shader.setUniform ("origin", s.at.x, s.at.y, s.at.z);
        owner.drawVertices (owner.vertices, position, -1);
    }
    bindTexture (1, 0);
    bindTexture (0, 0);
}

// A field with no end is saved as far as the picture's square reaches; one
// that fades out, as far as it goes, up to twice that.
float ScopeComponent::LayerRenderer::volumeHalfSide() const
{
    float bound = 0.5f;
    for (int k = 0; k < juce::jmin (frame->numSources, scope::maxFieldSources); ++k)
    {
        const auto& s = frame->sources[k];
        if (s.fade <= 0.01f)
            return 1.0f;
        bound = juce::jmax (bound, std::sqrt (s.at.x * s.at.x + s.at.y * s.at.y + s.at.z * s.at.z) + 1.0f / s.fade);
    }
    return juce::jmin (bound, 2.0f);
}

// How many cuts a slab is averaged over: more the thicker it is, so that a
// slab as deep as the block (halfSide either side) still looks smooth.
static float slabStepsFor (float slab, float halfSide)
{
    const float fraction = juce::jlimit (0.0f, 1.0f, slab / juce::jmax (1.0e-5f, halfSide));
    return (float) (7 + 2 * juce::roundToInt (12.0f * fraction));
}

void ScopeComponent::LayerRenderer::drawVoxels (float halfSide, float depth, const scope::Mat3& axes, float slab, int slice)
{
    auto& shader = *owner.voxelShader;
    const auto* held = slice >= 0 && slice < scope::maxSlices ? frame->sliceHeld[slice].get() : nullptr;
    if (held != nullptr && held->numSources > 0)
    {
        auto& mine = heldFields[(size_t) slice];
        uploadWaves (*held, mine.texture, mine.uploaded);
        useSources (shader, *held, mine.texture);
    }
    else
    {
        useSources (shader);
    }
    shader.setUniform ("centre", 0.0f, 0.0f, 0.0f);
    shader.setUniform ("halfSide", halfSide);
    shader.setUniform ("depth", depth);
    shader.setUniformMat3 ("cutAxes", axes.m, 1, GL_FALSE);
    shader.setUniform ("across", axes.m[6], axes.m[7], axes.m[8]);
    shader.setUniform ("slab", slab);
    shader.setUniform ("slabSteps", slabStepsFor (slab, halfSide));
    owner.drawFullScreen (shader);
    bindTexture (0, 0);
}

// The field of the frame as a stack of slices (Slices.h) in the scene,
// into the bound target, which blends them over what is behind. They are
// squares across the block a saved volume holds, drawn from the one
// furthest from the eye to the nearest.
void ScopeComponent::LayerRenderer::drawSlices (const PanelPlacement& p, const scope::Camera& camera)
{
    const auto& stack = look.slices;
    auto& shader = *owner.sliceShader;
    useSources (shader);

    const float half = volumeHalfSide();
    const auto axes = stack.orientation();
    const scope::Vec3 along { axes.m[6], axes.m[7], axes.m[8] };
    shader.setUniform ("transform", p.scaleX, p.scaleY, p.offsetX, p.offsetY);
    shader.setUniformMat3 ("camera", camera.turn.m, 1, GL_FALSE);
    shader.setUniform ("cameraShift", camera.shift.x, camera.shift.y, camera.shift.z);
    shader.setUniformMat3 ("plane", axes.m, 1, GL_FALSE);
    shader.setUniform ("halfSide", half);
    shader.setUniform ("across", along.x, along.y, along.z);
    shader.setUniform ("opacity", juce::jlimit (0.0f, 1.0f, stack.opacity));
    shader.setUniform ("exposure", baseExposure * look.brightness);
    shader.setUniform ("contrast", look.contrast);

    // Where the eye is in the scene: the camera turned back, its transpose.
    scope::Mat3 back;
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row)
            back.m[col * 3 + row] = camera.turn.m[row * 3 + col];
    const auto eyeAt = back * scope::Vec3 { owner.eyeX - camera.shift.x, -camera.shift.y, scope::eyeDistance - camera.shift.z };
    const float eyeAlong = eyeAt.x * along.x + eyeAt.y * along.y + eyeAt.z * along.z;

    struct Shown { int index; float cut, at; };
    std::array<Shown, scope::maxSlices> order;
    const int count = juce::jmin (stack.count, scope::maxSlices);
    for (int i = 0; i < count; ++i)
    {
        const float cut = stack.cutAt (i, frame->sliceNudge[i]);
        order[(size_t) i] = { i, cut, stack.shownAt (i, cut) };
    }
    // The slices are parallel, so the furthest from the eye is the one
    // furthest from it along their axis.
    std::sort (order.begin(), order.begin() + count, [half, eyeAlong] (const Shown& a, const Shown& b)
               { return std::abs (a.at * half - eyeAlong) > std::abs (b.at * half - eyeAlong); });

    owner.vertices.clear();
    auto v = [half] (float x, float y) { return Vertex { x * half, y * half, 0.0f, 0.0f, 0.0f, 0.0f }; };
    owner.vertices.insert (owner.vertices.end(), { v (-1, -1), v (1, -1), v (1, 1), v (-1, -1), v (1, 1), v (-1, 1) });
    const auto position = glGetAttribLocation (shader.getProgramID(), "position");

    // Their frames are guides: shown with the layer's Guides on. The one
    // the controls point at is picked out either way.
    const bool guides = feed.params.get (scope::pGuides) > 0.5f;
    const scope::Frame* sourcesOf = frame.get();   // whose sources the shader has
    for (int n = 0; n < count; ++n)
    {
        const auto& slice = order[(size_t) n];

        // A frozen slice shows the field it was frozen with.
        const auto* held = frame->sliceHeld[slice.index].get();
        const auto* wanted = held != nullptr && held->numSources > 0 ? held : frame.get();
        if (wanted != sourcesOf)
        {
            if (wanted == frame.get())
                useSources (shader);
            else
            {
                auto& mine = heldFields[(size_t) slice.index];
                uploadWaves (*wanted, mine.texture, mine.uploaded);
                useSources (shader, *wanted, mine.texture);
            }
            sourcesOf = wanted;
        }

        const float shownAt = slice.at * half, shift = (slice.cut - slice.at) * half;
        shader.setUniform ("origin", along.x * shownAt, along.y * shownAt, along.z * shownAt);
        shader.setUniform ("cutShift", along.x * shift, along.y * shift, along.z * shift);
        const float slab = stack.halfThicknessOf (frame->sliceThickness[slice.index]) * half;
        shader.setUniform ("slab", slab);
        shader.setUniform ("slabSteps", slabStepsFor (slab, half));

        // The slice as a layer, by its blend mode; hidden, only its edge.
        if (const float alpha = frame->sliceAlpha[slice.index]; alpha > 0.0f)
        {
            int kind = 0;
            const int mode = frame->sliceBlend[slice.index];
            glBlendEquation (GL_FUNC_ADD);
            if (! scope::sliceBlendReadsBelow (mode))
            {
                glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                kind = mode == (int) scope::SliceBlend::dissolve ? 3 : 0;
            }
            else
            {
                // The rest see what is behind: the slices so far, copied,
                // and the shader gives the result itself.
                sliceBelow.ensure (sliceTarget.width, sliceTarget.height);
                glBindFramebuffer (GL_READ_FRAMEBUFFER, sliceTarget.fbo);
                glBindFramebuffer (GL_DRAW_FRAMEBUFFER, sliceBelow.fbo);
                glBlitFramebuffer (0, 0, sliceTarget.width, sliceTarget.height, 0, 0, sliceTarget.width, sliceTarget.height,
                                   GL_COLOR_BUFFER_BIT, GL_NEAREST);
                sliceTarget.bind();
                shader.setUniform ("below", (GLint) 3);
                shader.setUniform ("belowSize", (float) sliceTarget.width, (float) sliceTarget.height);
                bindTexture (3, sliceBelow.texture);
                glActiveTexture (GL_TEXTURE0);
                glBlendFunc (GL_ONE, GL_ZERO);
                kind = 4;
            }
            shader.setUniform ("mode", (GLint) frame->sliceBlend[slice.index]);
            shader.setUniform ("alpha", alpha);
            shader.setUniform ("blend", (GLint) kind);
            shader.setUniform ("seed", (float) slice.index + 1.0f);
            shader.setUniform ("rimOnly", 0.0f);
            owner.drawVertices (owner.vertices, position, -1);
        }

        float rim[3] { 0.0f, 0.0f, 0.0f };
        if (slice.index == frame->sliceSelected)
            rim[0] = 0.5f, rim[1] = 0.47f, rim[2] = 0.87f;
        else if (guides)
            rim[0] = rim[1] = 0.09f, rim[2] = 0.1f;
        if (rim[0] > 0.0f)
        {
            glBlendEquation (GL_FUNC_ADD);
            glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            shader.setUniform ("rim", rim[0], rim[1], rim[2]);
            shader.setUniform ("rimOnly", 1.0f);
            owner.drawVertices (owner.vertices, position, -1);
        }
    }
    glBlendEquation (GL_FUNC_ADD);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    bindTexture (3, 0);
    bindTexture (0, 0);
}

// The field of the frame as a volume, over the whole of the bound target.
void ScopeComponent::LayerRenderer::drawVolume (const PanelPlacement& p, const scope::Camera& camera)
{
    auto& shader = *owner.volumeShader;
    useSources (shader);

    // A ball about the centre of the scene that holds every source's field,
    // as far as its fade lets it reach; it has to stay in front of the eye.
    // With no fade, or one that reaches past the eye (the camera may have
    // moved into it), the field is endless.
    float bound = 0.5f;
    bool endless = false;
    for (int k = 0; k < juce::jmin (frame->numSources, scope::maxFieldSources); ++k)
    {
        const auto& s = frame->sources[k];
        endless = endless || s.fade <= 0.01f;
        bound = juce::jmax (bound, std::sqrt (s.at.x * s.at.x + s.at.y * s.at.y + s.at.z * s.at.z) + 1.0f / juce::jmax (0.01f, s.fade));
    }

    // The camera turned back: its transpose.
    scope::Mat3 back;
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row)
            back.m[col * 3 + row] = camera.turn.m[row * 3 + col];

    const auto eyeAt = back * scope::Vec3 { owner.eyeX - camera.shift.x, -camera.shift.y, scope::eyeDistance - camera.shift.z };
    const float eyeOut = std::sqrt (eyeAt.x * eyeAt.x + eyeAt.y * eyeAt.y + eyeAt.z * eyeAt.z);
    endless = endless || bound > eyeOut - 0.5f;
    shader.setUniform ("bound", juce::jmax (0.01f, juce::jmin (bound, eyeOut - 0.5f)));
    shader.setUniform ("eyeAt", eyeAt.x, eyeAt.y, eyeAt.z);
    shader.setUniform ("endless", endless ? 1.0f : 0.0f);
    shader.setUniform ("density", look.fieldDensity);
    shader.setUniform ("lens", look.fieldAperture * 0.5f);
    shader.setUniform ("focus", juce::jmax (0.5f, scope::eyeDistance - look.fieldFocus));
    const bool evened = ! owner.fineSteps && look.afterglowMs >= eveningAfterglowMs;
    shader.setUniform ("steps", (GLint) (owner.fineSteps ? savedVolumeSteps : evened && ! owner.fineVolume ? evenedVolumeSteps : volumeSteps));
    shader.setUniform ("shuffle", evened ? (float) std::fmod (owner.frameCount * 0.6180339887, 1.0) : 0.0f);
    shader.setUniform ("transform", p.scaleX, p.scaleY, p.offsetX, p.offsetY);
    shader.setUniformMat3 ("cameraBack", back.m, 1, GL_FALSE);
    owner.drawFullScreen (shader);
    bindTexture (0, 0);
}

void ScopeComponent::renderOpenGL()
{
    const float scale = (float) context.getRenderingScale();
    const int w = juce::roundToInt ((float) width.load() * scale);
    const int h = juce::roundToInt ((float) height.load() * scale);

    GLint screenFbo = 0;
    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &screenFbo);

    glViewport (0, 0, w, h);
    glClearColor (backgroundColour.getFloatRed(), backgroundColour.getFloatGreen(), backgroundColour.getFloatBlue(), 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);

    if (lineShader == nullptr || w <= 0 || h <= 0)
        return;

    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = lastFrameMs > 0.0 ? juce::jlimit (1.0, 100.0, now - lastFrameMs) : 16.0;
    lastFrameMs = now;

    if (vao != 0)
        glBindVertexArray (vao);

    drawScene ((GLuint) screenFbo, w, h, scale, dt);
    saveWantedImage ((GLuint) screenFbo, w, h, scale);
    saveWantedVolume ((GLuint) screenFbo, w, h);
    saveWantedSlices ((GLuint) screenFbo, w, h);

    for (int unit = 3; unit >= 0; --unit)
        bindTexture (unit, 0);
    glEnable (GL_BLEND);

    capturePreview ((GLuint) screenFbo, w, h);
    captureThumbnails ((GLuint) screenFbo, w, h);

    if (vao != 0)
        glBindVertexArray (0);

    ++framesInWindow;
    if (now - fpsWindowStartMs >= 1000.0)
    {
        framesPerSecond.store (fpsWindowStartMs > 0.0 ? (float) (framesInWindow * 1000.0 / (now - fpsWindowStartMs)) : 0.0f);
        fpsWindowStartMs = now;
        framesInWindow = 0;
    }
}

// An image of the picture as it is now, far larger than the screen: the
// scene is drawn once more, w x h scaled up, into a buffer of its own, and
// that is written to the file on another thread. It has layers of its own
// too, so the afterglow on the screen carries on undisturbed, and they
// start empty: the image is of this one frame at full strength, which is
// what a picture standing still (scrubbed) has become on the screen.
void ScopeComponent::saveWantedImage (GLuint screenFbo, int w, int h, float scale)
{
    juce::File file;
    {
        const juce::SpinLock::ScopedLockType lock (imageLock);
        std::swap (file, imageWanted);
    }
    if (file == juce::File())
        return;

    GLint largest = 4096;
    glGetIntegerv (GL_MAX_TEXTURE_SIZE, &largest);
    const float factor = juce::jmax (1.0f, (float) juce::jmin (imageLongSide, (int) largest) / (float) juce::jmax (w, h));
    const int imageW = juce::roundToInt ((float) w * factor), imageH = juce::roundToInt ((float) h * factor);

    RenderTarget target;
    target.ensure (imageW, imageH, false);
    target.bind();
    glClearColor (backgroundColour.getFloatRed(), backgroundColour.getFloatGreen(), backgroundColour.getFloatBlue(), 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);

    std::vector<std::unique_ptr<LayerRenderer>> shown;
    std::swap (layers, shown);
    drawScene (target.fbo, imageW, imageH, scale * factor, 1.0e9);
    layers.clear();
    std::swap (layers, shown);

    auto pixels = std::make_shared<std::vector<juce::uint8>> ((size_t) imageW * (size_t) imageH * 4);
    glBindFramebuffer (GL_READ_FRAMEBUFFER, target.fbo);
    glPixelStorei (GL_PACK_ALIGNMENT, 1);
    glReadPixels (0, 0, imageW, imageH, GL_RGBA, GL_UNSIGNED_BYTE, pixels->data());
    const bool drawn = glGetError() == GL_NO_ERROR;
    target.release();

    // The canvases are that size now: let go of them, the next frame makes its own.
    for (auto& c : canvas)
        c.release();
    glBindFramebuffer (GL_FRAMEBUFFER, screenFbo);
    glViewport (0, 0, w, h);

    juce::Component::SafePointer<ScopeComponent> safeThis (this);
    juce::Thread::launch ([safeThis, file, pixels, imageW, imageH, drawn]
    {
        bool saved = false;
        if (drawn && file.getParentDirectory().createDirectory().wasOk())
        {
            // Not the platform's own kind of image, which may keep an alpha to go with RGB.
            juce::Image image (juce::Image::RGB, imageW, imageH, false, juce::SoftwareImageType());
            {
                juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < imageH; ++y)
                {
                    const auto* src = pixels->data() + (size_t) (imageH - 1 - y) * (size_t) imageW * 4;   // GL rows run bottom-up
                    auto* dest = out.getLinePointer (y);
                    for (int x = 0; x < imageW; ++x, src += 4, dest += out.pixelStride)
                        ((juce::PixelRGB*) dest)->setARGB (255, src[0], src[1], src[2]);
                }
            }

            file.deleteFile();
            if (auto stream = file.createOutputStream())
                saved = juce::PNGImageFormat().writeImageToStream (image, *stream);
        }

        juce::MessageManager::callAsync ([safeThis, file, saved]
        {
            if (safeThis != nullptr && safeThis->onImageSaved)
                safeThis->onImageSaved (file, saved);
        });
    });
}

juce::File ScopeComponent::newImageFile (const juce::String& extension)
{
    return juce::File::getSpecialLocation (juce::File::userPicturesDirectory)
               .getChildFile ("CircleScope")
               .getNonexistentChildFile ("CircleScope " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S"), extension, false);
}

void ScopeComponent::saveImage (const juce::File& file)
{
    const juce::SpinLock::ScopedLockType lock (imageLock);
    imageWanted = file;
}

void ScopeComponent::saveVolume (const juce::File& file)
{
    const juce::SpinLock::ScopedLockType lock (imageLock);
    volumeWanted = file;
}

// The field on the screen as a block of voxels: the lowest layer that has
// one, cut volumeSide times from the back to the front, each cut read back.
// The files are written on another thread: the NRRD, which is a few lines
// of text saying what the numbers are and then the numbers, gzipped; and
// beside it a folder with every cut as a PNG, its light on black.
void ScopeComponent::saveWantedVolume (GLuint screenFbo, int w, int h)
{
    juce::File file;
    {
        const juce::SpinLock::ScopedLockType lock (imageLock);
        std::swap (file, volumeWanted);
    }
    if (file == juce::File())
        return;

    constexpr int n = volumeSide;
    const auto found = std::find_if (layers.begin(), layers.end(), [] (const auto& layer) { return layer->hasVolume(); });
    const bool there = voxelShader != nullptr && found != layers.end();
    const float halfSide = there ? (*found)->volumeHalfSide() : 1.0f;
    const float step = 2.0f * halfSide / (float) n;
    auto voxels = std::make_shared<std::vector<juce::uint8>> (there ? (size_t) n * n * n * 4 : (size_t) 0);

    if (there)
    {
        RenderTarget target;
        target.ensure (n, n, false);
        glDisable (GL_BLEND);
        glPixelStorei (GL_PACK_ALIGNMENT, 1);
        for (int z = 0; z < n; ++z)
        {
            target.bind();
            (*found)->drawVoxels (halfSide, -halfSide + ((float) z + 0.5f) * step);
            glReadPixels (0, 0, n, n, GL_RGBA, GL_UNSIGNED_BYTE, voxels->data() + (size_t) z * n * n * 4);
        }
        target.release();
        glEnable (GL_BLEND);
        glBindFramebuffer (GL_FRAMEBUFFER, screenFbo);
        glViewport (0, 0, w, h);
    }

    juce::Component::SafePointer<ScopeComponent> safeThis (this);
    juce::Thread::launch ([safeThis, file, voxels, halfSide, step]
    {
        const auto slices = file.getSiblingFile (file.getFileNameWithoutExtension() + " slices");
        bool saved = ! voxels->empty() && file.getParentDirectory().createDirectory().wasOk() && slices.createDirectory().wasOk();

        if (saved)
        {
            // x to the right, y up, z towards the viewer, in plane units.
            const float first = -halfSide + 0.5f * step;
            juce::String header;
            header << "NRRD0004\n# CircleScope field: colour and how solid, per voxel\n"
                   << "type: uint8\ndimension: 4\nsizes: 4 " << n << " " << n << " " << n << "\n"
                   << "kinds: RGBA-color domain domain domain\nencoding: gzip\nspace dimension: 3\n"
                   << "space directions: none (" << step << ",0,0) (0," << step << ",0) (0,0," << step << ")\n"
                   << "space origin: (" << first << "," << first << "," << first << ")\n\n";

            file.deleteFile();
            if (auto stream = file.createOutputStream())
            {
                stream->write (header.toRawUTF8(), header.getNumBytesAsUTF8());
                juce::GZIPCompressorOutputStream zip (*stream, 6, juce::GZIPCompressorOutputStream::windowBitsGZIP);
                saved = zip.write (voxels->data(), voxels->size());
            }
            else
            {
                saved = false;
            }
        }

        for (int z = 0; z < n && saved; ++z)
        {
            juce::Image image (juce::Image::RGB, n, n, false, juce::SoftwareImageType());
            {
                juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < n; ++y)
                {
                    const auto* src = voxels->data() + ((size_t) z * n + (size_t) (n - 1 - y)) * n * 4;   // GL rows run bottom-up
                    auto* dest = out.getLinePointer (y);
                    for (int x = 0; x < n; ++x, src += 4, dest += out.pixelStride)
                        ((juce::PixelRGB*) dest)->setARGB (255, (juce::uint8) (src[0] * src[3] / 255), (juce::uint8) (src[1] * src[3] / 255), (juce::uint8) (src[2] * src[3] / 255));
                }
            }

            if (auto stream = slices.getChildFile ("slice " + juce::String (z).paddedLeft ('0', 3) + ".png").createOutputStream())
                saved = juce::PNGImageFormat().writeImageToStream (image, *stream);
            else
                saved = false;
        }

        juce::MessageManager::callAsync ([safeThis, file, saved]
        {
            if (safeThis != nullptr && safeThis->onImageSaved)
                safeThis->onImageSaved (file, saved);
        });
    });
}

void ScopeComponent::saveSlices (const juce::File& folder)
{
    const juce::SpinLock::ScopedLockType lock (imageLock);
    slicesWanted = folder;
}

// The field's slices as they are shown: the lowest layer that has a field
// in space and slices, each slice cut straight on, sliceSide pixels square,
// read back, and written on another thread as PNGs, with stack.txt.
void ScopeComponent::saveWantedSlices (GLuint screenFbo, int w, int h)
{
    juce::File folder;
    {
        const juce::SpinLock::ScopedLockType lock (imageLock);
        std::swap (folder, slicesWanted);
    }
    if (folder == juce::File())
        return;

    constexpr int n = sliceSide;
    const auto found = std::find_if (layers.begin(), layers.end(), [] (const auto& layer) { return layer->hasVolume() && layer->look.slices.count > 0; });
    const bool there = voxelShader != nullptr && found != layers.end();

    struct Cut { int index; float cut, shown, half; int blend; float alpha; std::vector<juce::uint8> pixels; };   // half: half its thickness; blend, alpha: as a layer
    auto cuts = std::make_shared<std::vector<Cut>>();
    scope::SliceStack stack;
    float half = 1.0f;

    if (there)
    {
        const auto& layer = **found;
        stack = layer.look.slices;
        half = layer.volumeHalfSide();
        const auto axes = stack.orientation();

        RenderTarget target;
        target.ensure (n, n, false);
        glDisable (GL_BLEND);
        glPixelStorei (GL_PACK_ALIGNMENT, 1);
        for (int i = 0; i < stack.count; ++i)
        {
            const float cut = stack.cutAt (i, layer.frame->sliceNudge[i]);
            const float own = stack.halfThicknessOf (layer.frame->sliceThickness[i]);
            cuts->push_back ({ i, cut, stack.shownAt (i, cut), own, layer.frame->sliceBlend[i], layer.frame->sliceAlpha[i], std::vector<juce::uint8> ((size_t) n * n * 4) });
            target.bind();
            (*found)->drawVoxels (half, cut * half, axes, own * half, i);
            glReadPixels (0, 0, n, n, GL_RGBA, GL_UNSIGNED_BYTE, cuts->back().pixels.data());
        }
        target.release();
        glEnable (GL_BLEND);
        glBindFramebuffer (GL_FRAMEBUFFER, screenFbo);
        glViewport (0, 0, w, h);
    }

    juce::Component::SafePointer<ScopeComponent> safeThis (this);
    juce::Thread::launch ([safeThis, folder, cuts, stack, half]
    {
        bool saved = ! cuts->empty() && folder.createDirectory().wasOk();

        // Where each was cut and where it is shown, from the back, in
        // plane units (the picture's square is 2 across) and as a fraction
        // of the block, which is what to scale a physical stack by.
        static const char* axisNames[] = { "depth (z, towards the viewer)", "height (y, up)", "width (x, to the right)" };
        juce::String text;
        text << "CircleScope slices\n\n"
             << "Each slice is " << n << " x " << n << " pixels and shows a square " << juce::String (2.0f * half, 4) << " plane units across,\n"
             << "the block about the centre of the scene that a saved volume holds. Its colour is the field's,\n"
             << "and its alpha how solid the field is there: put it over black to see it as on the screen.\n\n"
             << "Cut along: " << axisNames[juce::jlimit (0, 2, stack.axis)] << "\n"
             << "Slices: " << stack.count << "\n"
             << "Thickness: each slice's below, in plane units, the field averaged over it (0: a flat cut)\n"
             << "Gap: " << juce::String (stack.gap * 100.0f, 1) << " %" << (stack.even ? ", stacked evenly" : "") << "\n\n"
             << "Depths are from -1 (the back of the block) to 1 (its front), and in plane units.\n\n"
             << "Each slice is saved whole; its layer (mode, and opacity, 0 if hidden) says how it is laid over those behind it.\n\n"
             << "slice  file           cut at              shown at            thickness  layer\n";
        for (const auto& c : *cuts)
            text << juce::String (c.index + 1).paddedLeft (' ', 5) << "  slice " << juce::String (c.index + 1).paddedLeft ('0', 2) << ".png   "
                 << juce::String (c.cut, 4).paddedLeft (' ', 7) << " (" << juce::String (c.cut * half, 4).paddedLeft (' ', 7) << ")   "
                 << juce::String (c.shown, 4).paddedLeft (' ', 7) << " (" << juce::String (c.shown * half, 4).paddedLeft (' ', 7) << ")   "
                 << juce::String (2.0f * c.half * half, 4).paddedLeft (' ', 7) << "    "
                 << scope::sliceBlendName (c.blend) << " " << juce::roundToInt (c.alpha * 100.0f) << " %\n";
        saved = saved && folder.getChildFile ("stack.txt").replaceWithText (text);

        for (const auto& c : *cuts)
        {
            if (! saved)
                break;

            juce::Image image (juce::Image::ARGB, n, n, true, juce::SoftwareImageType());
            {
                juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < n; ++y)
                {
                    const auto* src = c.pixels.data() + (size_t) (n - 1 - y) * n * 4;   // GL rows run bottom-up
                    auto* dest = out.getLinePointer (y);
                    for (int x = 0; x < n; ++x, src += 4, dest += out.pixelStride)
                    {
                        juce::PixelARGB pixel;
                        pixel.setARGB (src[3], src[0], src[1], src[2]);
                        pixel.premultiply();
                        *(juce::PixelARGB*) dest = pixel;
                    }
                }
            }

            if (auto stream = folder.getChildFile ("slice " + juce::String (c.index + 1).paddedLeft ('0', 2) + ".png").createOutputStream())
                saved = juce::PNGImageFormat().writeImageToStream (image, *stream);
            else
                saved = false;
        }

        juce::MessageManager::callAsync ([safeThis, folder, saved]
        {
            if (safeThis != nullptr && safeThis->onImageSaved)
                safeThis->onImageSaved (folder, saved);
        });
    });
}

// Draws the scene, w x h pixels, into a framebuffer that has been cleared.
// scale is how many pixels a logical one is; dt how long ago the last frame
// was, in milliseconds, for the afterglow.
void ScopeComponent::drawScene (GLuint screenFbo, int w, int h, float scale, double dt)
{
    // What to draw this frame, bottom layer first.
    LayerList list;
    int count = 0;
    {
        const juce::SpinLock::ScopedLockType lock (providerLock);
        if (provider != nullptr)
            count = juce::jlimit (0, maxLayers, provider (list));

        // An image to save (dt is then endless) has more steps instead:
        // it is one frame, with no others to even it out, and many times
        // the screen's size already.
        fineSteps = dt > 1.0e8;
        fineVolume = ! fineSteps && fineWhen != nullptr && fineWhen();
        if (! fineSteps)
            ++frameCount;
    }

    // Each layer keeps its renderer for as long as it is asked for, so its
    // afterglow carries on from frame to frame. In stereo each eye has one.
    for (auto& layer : layers)
        layer->seen = false;

    glEnable (GL_BLEND);

    // One camera for the whole scene, so turning it turns the drawing as a
    // whole: that of the lowest layer that has turned its view, so it can be
    // done from any one instance without knowing which is at the bottom.
    // Moving it counts as turning it.
    scope::Camera camera;
    for (int i = 0; i < count && camera.atRest(); ++i)
        camera = cameraOf (readLook (&list[(size_t) i].feed->params));

    // And this scope's own side of it.
    if (const auto from = (scope::Perspective) perspective.load(); from != scope::Perspective::front)
        camera = camera.turnedBy (scope::perspectiveTurn (from));

    // One picture, or one for each eye (see Plane.h): where on the screen an
    // eye's picture goes, what shape it has (w across) and how many pixels
    // it gets across.
    struct EyeView { float x; int left, w, pixelW; };
    const auto mode = (scope::Stereo) stereo.load();
    const float apart = scope::eyeSeparation * 0.01f * (float) stereoDepth.load();
    const int half = w / 2;
    EyeView eyes[2] { { 0.0f, 0, w, w }, {} };
    int numEyes = 1;
    int shown = -1;                                  // Wiggle: the only eye that reaches the screen this frame

    switch (mode)
    {
        case scope::Stereo::wiggle:
            // Both are drawn every frame, so each one's afterglow carries on.
            eyes[0] = { -0.5f * apart, 0, w, w };
            eyes[1] = { 0.5f * apart, 0, w, w };
            numEyes = 2;
            shown = (int) ((juce::Time::currentTimeMillis() * stereoRate.load() / 1000) % 2);
            break;
        case scope::Stereo::redBlue:
        case scope::Stereo::anaglyph:   eyes[0] = { -0.5f * apart, 0, w, w };        eyes[1] = { 0.5f * apart, 0, w, w };               numEyes = 2; break;
        case scope::Stereo::leftEye:    eyes[0].x = -0.5f * apart; break;
        case scope::Stereo::rightEye:   eyes[0].x = 0.5f * apart; break;
        case scope::Stereo::sideBySide: eyes[0] = { -0.5f * apart, 0, half, half };  eyes[1] = { 0.5f * apart, w - half, half, half };  numEyes = 2; break;
        case scope::Stereo::crossed:    eyes[0] = { 0.5f * apart, 0, half, half };   eyes[1] = { -0.5f * apart, w - half, half, half }; numEyes = 2; break;
        case scope::Stereo::squeezed:   eyes[0] = { -0.5f * apart, 0, w, half };     eyes[1] = { 0.5f * apart, w - half, w, half };     numEyes = 2; break;
        case scope::Stereo::off:        break;
    }

    if (half < 1)
        numEyes = 1;

    bool inverted = false;
    for (int e = 0; e < numEyes; ++e)
    {
        const auto& see = eyes[e];
        eyeX = see.x;
        squeeze = (float) see.pixelW / (float) see.w;
        glEnable (GL_BLEND);

        LayerRenderer* drawn[maxLayers] {};
        for (int i = 0; i < count; ++i)
        {
            auto found = std::find_if (layers.begin(), layers.end(),
                                       [&] (const auto& layer) { return &layer->feed == list[(size_t) i].feed && layer->eye == e && ! layer->seen; });
            if (found == layers.end())
            {
                layers.push_back (std::make_unique<LayerRenderer> (*this, *list[(size_t) i].feed));
                found = layers.end() - 1;
                (*found)->eye = e;
            }
            (*found)->seen = true;
            drawn[i] = found->get();
        }

        for (int i = 0; i < count; ++i)
            drawn[i]->render (list[(size_t) i].view, camera, see.w, h, see.pixelW, scale, dt);

        // The canvas starts as the background with the guides, which are not
        // affected by any image control. A frame says which of its planes want
        // guides; every plane gets them once, from the lowest layer on it. With
        // nothing to draw yet, the default picture's.
        struct Guides { Layout layout; View view; scope::Mat3 planeToView; float correlation; scope::Vec3 shift; };
        Guides guides[maxLayers * scope::maxGuidePlanes];
        int numGuides = 0;
        bool anyFrame = false;
        for (int i = 0; i < count; ++i)
        {
            const auto* frame = drawn[i]->frame.get();
            if (frame == nullptr)
                continue;
            anyFrame = true;

            for (int k = 0; k < frame->numGuides; ++k)
            {
                const auto planeToView = camera.turn * frame->guides[k];
                const auto shift = camera.toView (frame->guidesAt[k]);
                if (std::none_of (guides, guides + numGuides, [&] (const Guides& g) { return g.planeToView.isNear (planeToView) && g.shift.isNear (shift); }))
                    guides[numGuides++] = { frame->layout, list[(size_t) i].view, planeToView, frame->correlation, shift };
            }
        }
        if (! anyFrame)
            guides[numGuides++] = { Layout::sideBySide, View(), camera.turn, 1.0f, camera.shift };

        // The labels only fit a single flat picture.
        const auto* bottom = count > 0 ? drawn[0]->frame.get() : nullptr;
        drawnLayout.store (numEyes == 1 && camera.atRest() && (bottom == nullptr || bottom->flat)
                               ? (int) (bottom != nullptr ? bottom->layout : Layout::sideBySide) : -1);

        canvas[0].ensure (see.pixelW, h);
        canvas[1].ensure (see.pixelW, h);
        canvas[0].bind();
        glClearColor (backgroundColour.getFloatRed(), backgroundColour.getFloatGreen(), backgroundColour.getFloatBlue(), 1.0f);
        glClear (GL_COLOR_BUFFER_BIT);

        glBlendFunc (GL_SRC_ALPHA, GL_ONE);
        useLineShader (1.0f);
        glEnable (GL_SCISSOR_TEST);
        for (int i = 0; i < numGuides; ++i)
        {
            const auto& g = guides[i];
            const int margin = juce::roundToInt ((float) panelMargin * scale);
            const float halfWidth = lineHalfWidthFor (g.layout, g.view, see.w, h, margin, scale);
            const bool flat = g.planeToView.isIdentity() && g.shift.isZero();

            for (int panel = 0; panel < numPanels (g.layout); ++panel)
            {
                if (! usePanel (placePanel (g.layout, panel, see.w, h, margin, g.view, flat), g.planeToView, halfWidth, g.shift))
                    continue;

                vertices.clear();
                if (g.layout == Layout::midSide)
                    addGoniometerGuides (g.correlation);
                else
                    addTrajectoryGuides();
                drawVertices (vertices, linePosition, lineColour);
            }
        }
        glDisable (GL_SCISSOR_TEST);

        // Each layer in turn is combined with the canvas so far into the other
        // canvas buffer: a blend mode has to read what is under it.
        glDisable (GL_BLEND);
        blendShader->use();
        blendShader->setUniform ("below", (GLint) 0);
        blendShader->setUniform ("accumulation", (GLint) 1);
        blendShader->setUniform ("current", (GLint) 2);
        blendShader->setUniform ("halo", (GLint) 3);

        int top = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto& layer = *drawn[i];
            canvas[1 - top].bind();
            bindTexture (0, canvas[top].texture);
            bindTexture (1, layer.accumTarget.texture);
            bindTexture (2, layer.currentTarget.texture);
            bindTexture (3, layer.blurTarget.texture);
            blendShader->setUniform ("exposure", baseExposure * layer.look.brightness);
            blendShader->setUniform ("contrast", layer.look.contrast);
            blendShader->setUniform ("haloGain", layer.blurRadius > 0 ? haloGain : 0.0f);
            blendShader->setUniform ("mode", (GLint) layer.look.blend);
            drawFullScreen (*blendShader);
            top = 1 - top;
        }

        glBindFramebuffer (GL_FRAMEBUFFER, screenFbo);
        glViewport (see.left, 0, see.pixelW, h);
        // The whole picture as its negative, if any layer asks for it.
        for (int i = 0; i < count; ++i)
            inverted = inverted || drawn[i]->look.invert;

        copyShader->use();
        copyShader->setUniform ("image", (GLint) 0);
        copyShader->setUniform ("invert", inverted ? 1.0f : 0.0f);
        // An anaglyph's eyes share the screen: the left has its red, the
        // right its green and blue, or its blue alone, made brighter.
        const bool redBlue = mode == scope::Stereo::redBlue;
        const bool anaglyph = (redBlue || mode == scope::Stereo::anaglyph) && numEyes == 2;
        copyShader->setUniform ("grey", ! anaglyph ? 0.0f : redBlue && e == 1 ? blueEyeGain : 1.0f);
        bindTexture (0, canvas[top].texture);

        if (anaglyph)
            glColorMask (e == 0, e == 1 && ! redBlue, e == 1, GL_TRUE);
        if (shown < 0 || shown == e || numEyes == 1)
            drawFullScreen (*copyShader);
        glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    }

    pictureInverted.store (inverted);
    eyeX = 0.0f;
    squeeze = 1.0f;
    layers.erase (std::remove_if (layers.begin(), layers.end(), [] (const auto& layer) { return ! layer->seen; }), layers.end());
}

// Shrinks the finished frame by repeated halving (each step a clean 2x2
// average) until its longer side is at most maxSide, or as near as four
// halvings get, and reads the small copy back. exact: the last step goes
// to maxSide itself (less than half, so still clean) rather than halving
// past it.
juce::Image ScopeComponent::shrinkFrame (GLuint screenFbo, int w, int h, int maxSide, bool exact)
{
    glDisable (GL_BLEND);
    GLuint from = screenFbo;
    int fromW = w, fromH = h;
    const RenderTarget* last = nullptr;

    for (auto& target : previewTargets)
    {
        if (juce::jmax (fromW, fromH) <= maxSide && last != nullptr)
            break;
        int toW = juce::jmax (1, fromW / 2), toH = juce::jmax (1, fromH / 2);
        if (exact && juce::jmax (toW, toH) < maxSide && juce::jmax (fromW, fromH) > maxSide)
        {
            const float fit = (float) maxSide / (float) juce::jmax (fromW, fromH);
            toW = juce::jmax (1, juce::roundToInt ((float) fromW * fit));
            toH = juce::jmax (1, juce::roundToInt ((float) fromH * fit));
        }
        target.ensure (toW, toH, false);
        glBindFramebuffer (GL_READ_FRAMEBUFFER, from);
        glBindFramebuffer (GL_DRAW_FRAMEBUFFER, target.fbo);
        glBlitFramebuffer (0, 0, fromW, fromH, 0, 0, toW, toH, GL_COLOR_BUFFER_BIT, GL_LINEAR);

        last = &target;
        from = target.fbo;
        fromW = toW;
        fromH = toH;
    }

    previewPixels.resize ((size_t) (fromW * fromH * 4));
    glBindFramebuffer (GL_READ_FRAMEBUFFER, last->fbo);
    glPixelStorei (GL_PACK_ALIGNMENT, 1);
    glReadPixels (0, 0, fromW, fromH, GL_RGBA, GL_UNSIGNED_BYTE, previewPixels.data());
    glBindFramebuffer (GL_FRAMEBUFFER, screenFbo);
    glEnable (GL_BLEND);

    // Not the platform's own kind of image: it goes to other threads.
    juce::Image image (juce::Image::RGB, fromW, fromH, false, juce::SoftwareImageType());
    {
        juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < fromH; ++y)
        {
            const auto* src = previewPixels.data() + (size_t) ((fromH - 1 - y) * fromW * 4);   // GL rows run bottom-up
            for (int x = 0; x < fromW; ++x, src += 4)
                pixels.setPixelColour (x, y, juce::Colour (src[0], src[1], src[2]));
        }
    }
    return image;
}

// A small copy of the frame, now and then, for onPreview.
void ScopeComponent::capturePreview (GLuint screenFbo, int w, int h)
{
    const int interval = previewIntervalMs.load();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (interval <= 0 || onPreview == nullptr || now - lastPreviewMs < (double) interval)
        return;
    lastPreviewMs = now;
    onPreview (shrinkFrame (screenFbo, w, h, previewMaxWidth));
}

void ScopeComponent::takeThumbnail (std::function<void (const juce::Image&)> done)
{
    const juce::SpinLock::ScopedLockType lock (imageLock);
    thumbnailsWanted.push_back (std::move (done));
}

void ScopeComponent::captureThumbnails (GLuint screenFbo, int w, int h)
{
    std::vector<std::function<void (const juce::Image&)>> wanted;
    {
        const juce::SpinLock::ScopedLockType lock (imageLock);
        std::swap (wanted, thumbnailsWanted);
    }
    if (wanted.empty())
        return;

    auto image = shrinkFrame (screenFbo, w, h, thumbnailMaxSide, true);
    juce::MessageManager::callAsync ([callbacks = std::move (wanted), image]
    {
        for (auto& done : callbacks)
            done (image);
    });
}
