import CoreImage
import CoreImage.CIFilterBuiltins
import AppKit

// usage: kintsugi <in> <outdir>
// For a picture with thin dark lines on a grey field: the lines become raised gold seams on dark glaze.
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


func blurred(_ image: CIImage, _ radius: Double) -> CIImage {
    let g = CIFilter.gaussianBlur()
    g.inputImage = image.clampedToExtent()
    g.radius = Float(radius)
    return g.outputImage!.cropped(to: ext)
}

func scaled(_ image: CIImage, _ k: Double, _ bias: Double = 0) -> CIImage {
    let m = CIFilter.colorMatrix()
    m.inputImage = image
    m.rVector = CIVector(x: k, y: 0, z: 0, w: 0)
    m.gVector = CIVector(x: 0, y: k, z: 0, w: 0)
    m.bVector = CIVector(x: 0, y: 0, z: k, w: 0)
    m.biasVector = CIVector(x: bias, y: bias, z: bias, w: 0)
    let c = CIFilter.colorClamp()
    c.inputImage = m.outputImage!
    return c.outputImage!.cropped(to: ext)
}

func minus(_ a: CIImage, _ b: CIImage) -> CIImage {
    let f = CIFilter.subtractBlendMode()
    f.inputImage = b
    f.backgroundImage = a
    return f.outputImage!.cropped(to: ext)
}

func screen(_ a: CIImage, over b: CIImage) -> CIImage {
    let f = CIFilter.screenBlendMode()
    f.inputImage = a
    f.backgroundImage = b
    return f.outputImage!.cropped(to: ext)
}

let mono = CIFilter.colorControls()
mono.inputImage = src
mono.saturation = 0
let grey = mono.outputImage!.cropped(to: ext)

// The seams: where the picture is darker than its surroundings. A little
// blur first, so the grain is not taken for lines.
let seams = scaled(minus(blurred(grey, 14), blurred(grey, 2.2)), 6.5, -0.16)
let fine = scaled(minus(blurred(grey, 5), blurred(grey, 1.4)), 6.0, -0.2)      // the hairlines beside the main ones

// The glaze: the field itself, brought up from its dark greys.
let field = scaled(blurred(grey, 0.7), 2.3)

let glaze: [Stop] = [(0.00, hex(0x05060c)), (0.25, hex(0x0c1a33)), (0.55, hex(0x15465c)), (0.80, hex(0x2f8580)),
                     (1.00, hex(0x9fd6c2))]
let wine: [Stop] = [(0.00, hex(0x070508)), (0.30, hex(0x2a0c22)), (0.60, hex(0x6e1f3d)), (0.85, hex(0xb5523f)),
                    (1.00, hex(0xe9b48a))]
let gold: [Stop] = [(0.00, hex(0x000000)), (0.25, hex(0x3a2408)), (0.55, hex(0xb27a1e)), (0.85, hex(0xe9b94a)),
                    (1.00, hex(0xffe19a))]

let d = Double(ext.height)
func piece(_ ground: [Stop], _ rim: [Stop], _ name: String) {
    let base = blend(mapped(field, ground), mapped(field, rim), mask: radialMask(inner: d * 0.28, outer: d * 0.75))
    let leaf = screen(scaled(mapped(fine, gold), 0.5), over: mapped(seams, gold))
    var out = screen(leaf, over: base)
    out = lit(out, by: relief(seams, smooth: 2.5, reach: 2.5, strength: 0.7))
    save(finish(out, bloom: 0.35, vignette: 0.6), name)
}
piece(glaze, wine, "chladni-kintsugi")
piece(wine, glaze, "chladni-kintsugi-wine")
