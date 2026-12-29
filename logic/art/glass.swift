// Turns a CircleScope picture with dark lines on a grey field into a round
// church window: the picture's own lines are the lead, with a rose of panes
// laid over it in jewel colours, lit from behind by the picture's light.
//
//   glass <in> <out.png>
import CoreImage
import CoreImage.CIFilterBuiltins
import AppKit

let args = CommandLine.arguments
let src = CIImage(contentsOf: URL(fileURLWithPath: args[1]))!
let ext = src.extent
let W = Int(ext.width), H = Int(ext.height)
let linear = CGColorSpace(name: CGColorSpace.linearSRGB)!
let ci = CIContext(options: [.workingColorSpace: linear])

func blurred(_ image: CIImage, _ radius: Double) -> CIImage {
    let g = CIFilter.gaussianBlur()
    g.inputImage = image.clampedToExtent()
    g.radius = Float(radius)
    return g.outputImage!.cropped(to: ext)
}

// One float per pixel (the red of a grey picture), first row at the top.
func bitmap(_ image: CIImage) -> [Float] {
    var rgba = [Float](repeating: 0, count: W * H * 4)
    ci.render(image, toBitmap: &rgba, rowBytes: W * 16, bounds: ext, format: .RGBAf, colorSpace: linear)
    return stride(from: 0, to: W * H * 4, by: 4).map { rgba[$0] }
}

let mono = CIFilter.colorControls(); mono.inputImage = src; mono.saturation = 0
let grey = mono.outputImage!.cropped(to: ext)
let fine = bitmap(blurred(grey, 0.6))        // the field with its grain: the glass's texture
let near = bitmap(blurred(grey, 2.0))
let wide = bitmap(blurred(grey, 14))
let glow = bitmap(blurred(grey, 60))         // where the light behind is
let mid = bitmap(blurred(grey, 5))
let far = bitmap(blurred(grey, 30))

typealias RGB = SIMD3<Float>
func hex(_ h: Int) -> RGB {
    let c = RGB(Float((h >> 16) & 255), Float((h >> 8) & 255), Float(h & 255)) / 255
    return RGB(pow(c.x, 2.2), pow(c.y, 2.2), pow(c.z, 2.2))
}
let ruby = hex(0xd0142c), cobalt = hex(0x1440c0), emerald = hex(0x0e9a55), amber = hex(0xf7a81e),
    violet = hex(0x5b2a9a), gold = hex(0xffc93c), pale = hex(0xcfe0ff), teal = hex(0x0f7fa8), rose = hex(0xe8528a),
    night = hex(0x0b1f7a), wine = hex(0x8a0f2a)

// Smooth noise, for the streaks in hand-made glass.
func vnoise(_ x: Float, _ y: Float) -> Float {
    let xi = Int(x.rounded(.down)), yi = Int(y.rounded(.down))
    let fx = x - Float(xi), fy = y - Float(yi)
    let u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy)
    func h(_ a: Int, _ b: Int) -> Float { hash(a &* 73856093 ^ b &* 19349663) }
    let top = h(xi, yi) + (h(xi + 1, yi) - h(xi, yi)) * u
    let bottom = h(xi, yi + 1) + (h(xi + 1, yi + 1) - h(xi, yi + 1)) * u
    return top + (bottom - top) * v
}

@inline(__always) func smooth(_ a: Float, _ b: Float, _ x: Float) -> Float {
    let t = min(max((x - a) / (b - a), 0), 1); return t * t * (3 - 2 * t)
}
@inline(__always) func hash(_ a: Int) -> Float {
    var x = UInt32(truncatingIfNeeded: a) &* 0x9e3779b9; x ^= x >> 16; x = x &* 0x7feb352d; x ^= x >> 15
    x = x &* 0x846ca68b; x ^= x >> 16; return Float(x >> 8) / 16777216.0
}

// The rose: rings of panes about the centre. to: the ring's outer edge in
// pixels, count: panes round it, turn: where the first begins, as a part of
// a pane, colours: taken in turn.
struct Ring { let to: Float; let count: Int; let turn: Float; let colours: [RGB] }
let rings = [
    Ring(to: 58, count: 1, turn: 0, colours: [gold]),
    Ring(to: 150, count: 8, turn: 0, colours: [ruby, cobalt]),
    Ring(to: 256, count: 16, turn: 0, colours: [cobalt, night, cobalt, teal]),
    Ring(to: 304, count: 32, turn: 0.5, colours: [gold, wine, amber, pale]),
    Ring(to: 392, count: 16, turn: 0.5, colours: [night, ruby, cobalt, violet]),
    Ring(to: 470, count: 32, turn: 0, colours: [cobalt, wine, night, emerald]),
]
let rim: Float = 470, stoneTo: Float = 500
let cx = Float(W) / 2, cy = Float(H) / 2 - 2
let lead: Float = 4.2                         // half the width of the rose's own lead

var out = [Float](repeating: 0, count: W * H * 4)
var dark = [Float](repeating: 0, count: W * H)      // where there is lead: put on after the glow, so it stays black
DispatchQueue.concurrentPerform(iterations: H) { y in
    for x in 0 ..< W {
        let i = y * W + x
        let dx = Float(x) - cx, dy = Float(y) - cy
        let r = (dx * dx + dy * dy).squareRoot()
        var angle = atan2(dy, dx) / (2 * .pi); if angle < 0 { angle += 1 }
        var colour = RGB(repeating: 0)

        if r < rim {
            // which pane, and how far it is to the pane's nearest edge
            var k = 0
            while k < rings.count - 1 && r > rings[k].to { k += 1 }
            let ring = rings[k]
            let inner = k == 0 ? 0 : rings[k - 1].to
            var edge = min(ring.to - r, k == 0 ? 1000 : r - inner)
            var pane = 0
            if ring.count > 1 {
                let a = angle * Float(ring.count) + ring.turn
                pane = Int(a.rounded(.down)) % ring.count
                let frac = a - a.rounded(.down)
                edge = min(edge, min(frac, 1 - frac) / Float(ring.count) * 2 * .pi * r)
            }
            let id = k * 100 + pane
            var glass = ring.colours[pane % ring.colours.count]
            glass *= 0.7 + 0.6 * hash(id)                                    // no two panes quite alike
            let streak = vnoise(angle * 260 + Float(id), r * 0.035) * 0.5 + vnoise(Float(x) * 0.05, Float(y) * 0.05) * 0.5
            glass *= 0.62 + 0.76 * streak
            glass *= 0.55 + 0.45 * smooth(0, 16, edge)                       // thicker, darker glass at the lead
            // the light behind: the picture's own, plus its grain as the glass's unevenness
            let light = 0.35 + 3.2 * glow[i] + 2.2 * (fine[i] - near[i]) + 0.8 * fine[i]
            colour = glass * max(light, 0.05)
            // the picture's dark lines, and the rose's edges, are lead
            let seam = min(max((wide[i] - near[i]) * 11 - 0.22, 0), 1)       // its thin straight lines
            let band = min(max((far[i] - mid[i]) * 16 - 0.25, 0), 1)         // its soft curved ones and its ring
            let came = 1 - smooth(lead - 1, lead + 1, edge)
            dark[i] = 1 - (1 - seam) * (1 - came) * (1 - 0.85 * band)
            colour *= 1 - 0.5 * smooth(rim - 40, rim, r)                     // darker toward the stone
        } else {
            // the stone round it: dark, rough, catching a little of the window's light on its inner edge
            let rough = 0.6 + 0.8 * hash(i) * 0.5 + 0.4 * hash(i / 7)
            let stone = RGB(0.0045, 0.0042, 0.005) * rough
            let lip = 1 - smooth(rim, stoneTo, r)
            colour = stone * (1 + 6 * lip) + RGB(0.03, 0.02, 0.012) * lip
            let spill = max(0, 1 - (r - rim) / 420)
            colour += RGB(0.010, 0.006, 0.016) * spill * spill
        }
        out[i * 4] = colour.x; out[i * 4 + 1] = colour.y; out[i * 4 + 2] = colour.z; out[i * 4 + 3] = 1
    }
}

let data = out.withUnsafeBufferPointer { Data(buffer: $0) }
var picture = CIImage(bitmapData: data, bytesPerRow: W * 16, size: CGSize(width: W, height: H), format: .RGBAf, colorSpace: linear)
let bloom = CIFilter.bloom(); bloom.inputImage = picture.clampedToExtent(); bloom.radius = 16; bloom.intensity = 0.55
picture = bloom.outputImage!.cropped(to: ext)
var lit = [Float](repeating: 0, count: W * H * 4)
ci.render(picture, toBitmap: &lit, rowBytes: W * 16, bounds: ext, format: .RGBAf, colorSpace: linear)
for i in 0 ..< W * H {
    let keep = 1 - dark[i]
    lit[i * 4] *= keep; lit[i * 4 + 1] *= keep; lit[i * 4 + 2] *= keep; lit[i * 4 + 3] = 1
}
let leaded = lit.withUnsafeBufferPointer { Data(buffer: $0) }
picture = CIImage(bitmapData: leaded, bytesPerRow: W * 16, size: CGSize(width: W, height: H), format: .RGBAf, colorSpace: linear)
try! ci.writePNGRepresentation(of: picture, to: URL(fileURLWithPath: args[2]), format: .RGBA8,
                               colorSpace: CGColorSpace(name: CGColorSpace.sRGB)!)
print(args[2])
