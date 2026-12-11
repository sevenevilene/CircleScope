#pragma once

#include <array>
#include <complex>
#include <map>
#include <memory>
#include <vector>
#include "CurveAnalyser.h"

// Shapes in space, made of nothing but sine waves: a wall's built-in show
// (see NetReceiver.h), one shape per stream.
//
// A shape is three sounds, one for each axis of the scene, each a handful of
// sine waves that are harmonics of the shape's pitch. Each sound goes to an
// instance of its own in the Axis mode, on the XZ, XY and YZ planes, and the
// three are summed (see CurveAnalyser.h): a Lissajous figure in 3D, drawn by
// the same code as any other sound. Since the sines are harmonics the curve
// closes after one period of the pitch and stands still; the camera walks
// round it.
namespace scope
{
    // A sum of harmonics, written as arithmetic: cos (3) is the third
    // harmonic, and sums and products of these are again sums of harmonics
    // (cos a cos b is half cos (a + b) plus half cos (a - b)), so a curve's
    // formula can be put down as it stands and comes out as its sine waves.
    // The value at the angle t is the real part of the sum of
    // parts[k] e^(ikt).
    class Harmonics
    {
    public:
        Harmonics() = default;
        Harmonics (double constant) { add (0, constant); }

        static Harmonics cos (int harmonic, double turns = 0.0)
        {
            Harmonics h;
            h.add (harmonic, std::polar (1.0, juce::MathConstants<double>::twoPi * turns));
            return h;
        }

        static Harmonics sin (int harmonic) { return cos (harmonic, -0.25); }

        friend Harmonics operator+ (const Harmonics& a, const Harmonics& b)
        {
            Harmonics sum = a;
            for (const auto& [k, c] : b.parts)
                sum.add (k, c);
            return sum;
        }

        friend Harmonics operator- (const Harmonics& a, const Harmonics& b) { return a + b * Harmonics (-1.0); }

        friend Harmonics operator* (const Harmonics& a, const Harmonics& b)
        {
            Harmonics product;
            for (const auto& [p, c] : a.parts)
                for (const auto& [q, d] : b.parts)
                {
                    product.add (p + q, 0.5 * c * d);
                    product.add (p - q, 0.5 * c * std::conj (d));
                }
            return product;
        }

        double valueAt (double angle) const
        {
            double value = 0.0;
            for (const auto& [k, c] : parts)
                value += std::abs (c) * std::cos (k * angle + std::arg (c));
            return value;
        }

        const std::map<int, std::complex<double>>& getParts() const { return parts; }

    private:
        void add (int k, std::complex<double> c)
        {
            if (k < 0)
            {
                k = -k;
                c = std::conj (c);
            }
            parts[k] += k == 0 ? std::complex<double> (c.real()) : c;
        }

        std::map<int, std::complex<double>> parts;
    };

    struct Shape
    {
        const char* name;
        double hz;            // the pitch its sines are harmonics of
        Harmonics x, y, z;    // the sound of each axis: x to the right, y up, z towards the viewer
    };

    constexpr int numShapes = 12;

    inline std::array<Shape, numShapes> makeShapes()
    {
        auto C = [] (int k, double turns = 0.0) { return Harmonics::cos (k, turns); };
        auto S = [] (int k) { return Harmonics::sin (k); };

        // A curve that goes round the upright axis: how far out it is and
        // how high, on the way round.
        auto ring = [&] (const char* name, double hz, int turns, const Harmonics& radius, const Harmonics& height)
        {
            return Shape { name, hz, radius * C (turns), height, radius * S (turns) };
        };

        const auto mobiusAcross = 0.45 * S (61);   // back and forth across the band

        return { {
            ring ("Trefoil knot",      110.0, 2, 1.0 + 0.45 * C (3), 0.45 * S (3)),
            ring ("Torus",              40.0, 1, 1.0 + 0.4 * C (24), 0.4 * S (24)),
            { "Sphere",                 55.0, S (1) * C (16), C (1), S (1) * S (16) },
            { "Cylinder",               30.0, C (20), 1.1 * C (1), S (20) },
            { "Hourglass",              80.0, C (1) * C (18), C (1), C (1) * S (18) },
            { "Lissajous 3 : 4 : 5",   220.0, C (3, 0.1), C (4), C (5, 0.2) },
            ring ("Figure-eight knot", 150.0, 3, 2.0 + C (2), 1.3 * S (4)),
            ring ("Cinquefoil knot",   300.0, 2, 1.0 + 0.4 * C (5), 0.4 * S (5)),
            { "Seam of a ball",        500.0, 0.75 * C (1) + 0.25 * C (3), 0.866 * S (2), 0.75 * S (1) - 0.25 * S (3) },
            { "Saddle",                100.0, C (13), 0.6 * (C (13) * C (13) - C (14, 0.125) * C (14, 0.125)), C (14, 0.125) },
            ring ("Moebius band",       25.0, 2, 1.0 + mobiusAcross * C (1), mobiusAcross * S (1)),
            { "Bowl",                  160.0, S (1) * C (16), 1.2 * (S (1) * S (1) - 0.5), S (1) * S (16) },
        } };
    }
}

//==============================================================================
// The shapes, sounding: every one with its three instances, their analyser
// and the feed a scope draws. Nothing is worked out until a scope asks its
// feed for a frame, but the instances' rings are there from the start, about
// 12 MB a shape.
class ShapeBank
{
public:
    static constexpr int blockLength = 512;   // the most samples render takes at a time

    ShapeBank()
    {
        const auto shapes = scope::makeShapes();
        for (int i = 0; i < scope::numShapes; ++i)
            voices[(size_t) i] = std::make_unique<Voice> (shapes[(size_t) i]);
        turn (0.0);
    }

    // Streams past the last shape start again at the first.
    const scope::CurveFeed& getFeed (int stream) const { return voice (stream).feed; }
    const char* getName (int stream) const { return voice (stream).name; }

    // The next samples of every shape's three sounds. One thread only.
    void render (int numSamples, double sampleRate)
    {
        for (auto& v : voices)
            v->render (numSamples, sampleRate);
    }

    // Walks the cameras on, round their shapes and a little up and down.
    void turn (double seconds)
    {
        for (int i = 0; i < scope::numShapes; ++i)
        {
            auto& look = *voices[(size_t) i]->axes[0].source;
            const double yaw = std::fmod (seconds * 14.0 + i * 30.0, 360.0) - 180.0;
            look.local[scope::pViewYaw].store ((float) yaw);
            look.local[scope::pViewPitch].store ((float) (32.0 + 10.0 * std::sin (seconds * 0.23 + i)));
        }
    }

private:
    struct Partial { int harmonic; float level, phase; };

    struct Axis
    {
        std::shared_ptr<ScopeSource> source = std::make_shared<ScopeSource>();
        std::vector<Partial> partials;
    };

    struct Voice
    {
        explicit Voice (const scope::Shape& shape) : name (shape.name), hz (shape.hz)
        {
            // The whole shape is scaled to reach just as far as a full-scale
            // tone does, and the instances' auto-gain is off, so it keeps
            // its proportions.
            double reach = 1.0e-6;
            for (int i = 0; i < 4096; ++i)
            {
                const double t = juce::MathConstants<double>::twoPi * i / 4096.0;
                const double x = shape.x.valueAt (t), y = shape.y.valueAt (t), z = shape.z.valueAt (t);
                reach = juce::jmax (reach, std::sqrt (x * x + y * y + z * z));
            }

            // The Axis mode moves along x on the XZ plane, y on XY and z on YZ.
            const scope::Harmonics* sounds[3] = { &shape.x, &shape.y, &shape.z };
            const scope::Plane planes[3] = { scope::Plane::xz, scope::Plane::xy, scope::Plane::yz };
            constexpr float periodsShown = 3.0f;

            for (int a = 0; a < 3; ++a)
            {
                auto& axis = axes[a];
                for (const auto& [k, c] : sounds[a]->getParts())
                    if (std::abs (c) > 1.0e-9)
                        axis.partials.push_back ({ k, (float) (std::abs (c) / reach), (float) std::arg (c) });

                auto& s = *axis.source;
                s.mono.store (true);
                s.fixedGain.store (scope::plotRadius);
                s.clockDomain.store ((int) scope::Clock::hostTime);   // the three are pushed in step
                s.local[scope::pMode].store ((float) scope::Mode::axis);
                s.local[scope::pPlane].store ((float) planes[a]);
                s.local[scope::pGuides].store (0.0f);
                s.local[scope::pLayout].store ((float) scope::Layout::mono);
                s.local[scope::pWindow].store (periodsShown * 1000.0f / (float) hz);
            }
        }

        void render (int numSamples, double sampleRate)
        {
            const double step = juce::MathConstants<double>::twoPi * hz / sampleRate;
            float out[blockLength];

            for (auto& axis : axes)
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    const double t = angle + step * i;
                    float value = 0.0f;
                    for (const auto& p : axis.partials)
                        value += p.level * (float) std::cos (p.harmonic * t + p.phase);
                    out[i] = value;
                }

                axis.source->sampleRate.store (sampleRate);
                axis.source->rings[0].push (out, numSamples);
                axis.source->rings[1].push (out, numSamples);
            }
            angle = std::fmod (angle + step * numSamples, juce::MathConstants<double>::twoPi);
        }

        const char* name;
        const double hz;
        double angle = 0.0;
        Axis axes[3];   // x, y, z; the first is the instance the others are summed with
        scope::CurveFeed feed { *axes[0].source };
        CurveAnalyser analyser { *axes[0].source, feed, [this]
                                 {
                                     return std::vector<std::shared_ptr<const ScopeSource>> { axes[1].source, axes[2].source };
                                 } };
    };

    const Voice& voice (int stream) const { return *voices[(size_t) ((juce::jmax (1, stream) - 1) % scope::numShapes)]; }

    std::array<std::unique_ptr<Voice>, scope::numShapes> voices;
};
