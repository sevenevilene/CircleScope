import CoreImage
import CoreImage.CIFilterBuiltins
import AppKit

// usage: colorize <in> <outdir>
let args = CommandLine.arguments
let src = CIImage(contentsOf: URL(fileURLWithPath: args[1]))!
let outDir = args[2]
let ctx = CIContext(options: [.workingColorSpace: CGColorSpace(name: CGColorSpace.sRGB)!])
let ext = src.extent
let centre = CGPoint(x: ext.midX, y: ext.midY)

typealias Stop = (Double, (Double, Double, Double))

func hex(_ h: Int) -> (Double, Double, Double) {
    (Double((h >> 16) & 255) / 255, Double((h >> 8) & 255) / 255, Double(h & 255) / 255)
}

// A 256 x 1 picture of the palette, dark to light, for CIColorMap.
func ramp(_ stops: [Stop]) -> CIImage {
    let cs = CGColorSpace(name: CGColorSpace.sRGB)!
    let c = CGContext(data: nil, width: 256, height: 1, bitsPerComponent: 8, bytesPerRow: 0, space: cs,
                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    let colours = stops.map { CGColor(colorSpace: cs, components: [$0.1.0, $0.1.1, $0.1.2, 1])! } as CFArray
    let places = stops.map { CGFloat($0.0) }
    let g = CGGradient(colorsSpace: cs, colors: colours, locations: places)!
    c.drawLinearGradient(g, start: .zero, end: CGPoint(x: 256, y: 0), options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
    return CIImage(cgImage: c.makeImage()!)
}

func mapped(_ image: CIImage, _ stops: [Stop]) -> CIImage {
    let f = CIFilter.colorMap()
    f.inputImage = image
    f.gradientImage = ramp(stops)
    return f.outputImage!.cropped(to: ext)
}

// White at the centre, black at the rim: where the first palette shows.
func radialMask(inner: Double, outer: Double) -> CIImage {
    let f = CIFilter.radialGradient()
    f.center = centre
    f.radius0 = Float(inner)
    f.radius1 = Float(outer)
    f.color0 = .white
    f.color1 = .black
    return f.outputImage!.cropped(to: ext)
}

func blend(_ a: CIImage, _ b: CIImage, mask: CIImage) -> CIImage {
    let f = CIFilter.blendWithMask()
    f.inputImage = a
    f.backgroundImage = b
    f.maskImage = mask
    return f.outputImage!
}

func finish(_ image: CIImage, bloom: Double, vignette: Double) -> CIImage {
    let b = CIFilter.bloom()
    b.inputImage = image.clampedToExtent()
    b.radius = 18
    b.intensity = Float(bloom)
    var out = b.outputImage!.cropped(to: ext)
    let v = CIFilter.vignette()
    v.inputImage = out
    v.intensity = Float(vignette)
    v.radius = Float(ext.width * 0.55)
    out = v.outputImage!
    return out
}

// The picture read as a height map (white is high), lit from the upper left.
// Returns a grey picture: 0.5 is flat ground, lighter faces the light.
func relief(_ height: CIImage, smooth: Double, reach: Double, strength: Double) -> CIImage {
    let g = CIFilter.gaussianBlur()
    g.inputImage = height.clampedToExtent()
    g.radius = Float(smooth)
    let h = g.outputImage!
    func scaled(_ im: CIImage, _ k: Double, _ bias: Double) -> CIImage {
        let m = CIFilter.colorMatrix()
        m.inputImage = im
        m.rVector = CIVector(x: k, y: 0, z: 0, w: 0)
        m.gVector = CIVector(x: 0, y: k, z: 0, w: 0)
        m.bVector = CIVector(x: 0, y: 0, z: k, w: 0)
        m.biasVector = CIVector(x: bias, y: bias, z: bias, w: 0)
        return m.outputImage!
    }
    let toward = scaled(h.transformed(by: CGAffineTransform(translationX: -reach, y: reach)), strength, 0.5)
    let away = scaled(h.transformed(by: CGAffineTransform(translationX: reach, y: -reach)), strength, 0)
    let f = CIFilter.subtractBlendMode()
    f.inputImage = away
    f.backgroundImage = toward
    return f.outputImage!.cropped(to: ext)
}

func lit(_ colour: CIImage, by light: CIImage) -> CIImage {
    let f = CIFilter.hardLightBlendMode()
    f.inputImage = light
    f.backgroundImage = colour
    return f.outputImage!.cropped(to: ext)
}

func save(_ image: CIImage, _ name: String) {
    let url = URL(fileURLWithPath: outDir).appendingPathComponent(name + ".png")
    try! ctx.writePNGRepresentation(of: image, to: url, format: .RGBA8, colorSpace: CGColorSpace(name: CGColorSpace.sRGB)!)
    print(url.path)
}

// A touch more contrast first, so the grain inside the rings carries the middle colours.
let tone = CIFilter.colorControls()
tone.inputImage = src
tone.contrast = 1.08
tone.saturation = 0
let grey = tone.outputImage!.cropped(to: ext)

let ember: [Stop] = [(0.00, hex(0x07060d)), (0.18, hex(0x2a0f45)), (0.40, hex(0x8a1c5a)), (0.62, hex(0xe0562f)),
                     (0.82, hex(0xf7b24a)), (1.00, hex(0xfff3d6))]
let tide: [Stop] = [(0.00, hex(0x04070d)), (0.20, hex(0x0b2a4a)), (0.45, hex(0x14677a)), (0.68, hex(0x3fb3a1)),
                    (0.86, hex(0xb9e6c9)), (1.00, hex(0xf4fbef))]
let verdigris: [Stop] = [(0.00, hex(0x050807)), (0.22, hex(0x0f3a36)), (0.48, hex(0x2c8c7c)), (0.70, hex(0x9bc79a)),
                         (0.86, hex(0xe6c36a)), (1.00, hex(0xfff6dc))]
let cyanotype: [Stop] = [(0.00, hex(0x061a3a)), (0.30, hex(0x0f3f7d)), (0.60, hex(0x4d86c4)), (0.85, hex(0xcfe0ee)),
                         (1.00, hex(0xfbf8ee))]
let rose: [Stop] = [(0.00, hex(0x0a0508)), (0.25, hex(0x3b1230)), (0.50, hex(0x9a3558)), (0.72, hex(0xe58a7a)),
                    (0.88, hex(0xf6d1b0)), (1.00, hex(0xfffaf0))]

let d = Double(ext.height)
// 1. Ember at the heart, going over to sea colours toward the rim.
save(finish(blend(mapped(grey, ember), mapped(grey, tide), mask: radialMask(inner: d * 0.22, outer: d * 0.85)),
            bloom: 0.55, vignette: 0.5), "chladni-ember-tide")
// 2. Old copper and gold.
save(finish(blend(mapped(grey, verdigris), mapped(grey, rose), mask: radialMask(inner: d * 0.30, outer: d * 1.0)),
            bloom: 0.5, vignette: 0.45), "chladni-verdigris-rose")
// 3. A blueprint.
save(finish(mapped(grey, cyanotype), bloom: 0.35, vignette: 0.6), "chladni-cyanotype")

// 4-6. The same picture taken as depth: white is near, black is far.
let light = relief(grey, smooth: 5, reach: 4, strength: 2.2)
save(light, "chladni-relief-plain")
let stone: [Stop] = [(0.00, hex(0x14110f)), (0.35, hex(0x4a4038)), (0.70, hex(0xa39382)), (1.00, hex(0xefe6d6))]
save(finish(lit(mapped(grey, stone), by: light), bloom: 0.1, vignette: 0.5), "chladni-relief-stone")
save(finish(lit(blend(mapped(grey, ember), mapped(grey, tide), mask: radialMask(inner: d * 0.22, outer: d * 0.85)),
                      by: relief(grey, smooth: 6, reach: 4, strength: 1.3)),
            bloom: 0.3, vignette: 0.5), "chladni-relief-ember-tide")
