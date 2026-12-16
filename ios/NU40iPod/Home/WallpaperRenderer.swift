import UIKit

/// Turns any picture into what the device shows: 320x240, dimmed so the clock stays readable,
/// packed as RGB565 (little endian) with a little ordered dithering against banding.
enum WallpaperRenderer {
    static let width = 320
    static let height = 240

    struct Preset: Identifiable {
        let id: String
        let top: UIColor
        let bottom: UIColor
    }

    static let presets: [Preset] = [
        Preset(id: "밤하늘", top: UIColor(red: 16/255, green: 22/255, blue: 50/255, alpha: 1), bottom: UIColor(red: 110/255, green: 60/255, blue: 150/255, alpha: 1)),
        Preset(id: "노을", top: UIColor(red: 255/255, green: 150/255, blue: 90/255, alpha: 1), bottom: UIColor(red: 110/255, green: 40/255, blue: 120/255, alpha: 1)),
        Preset(id: "바다", top: UIColor(red: 30/255, green: 120/255, blue: 170/255, alpha: 1), bottom: UIColor(red: 10/255, green: 24/255, blue: 60/255, alpha: 1)),
        Preset(id: "숲", top: UIColor(red: 60/255, green: 140/255, blue: 100/255, alpha: 1), bottom: UIColor(red: 8/255, green: 30/255, blue: 26/255, alpha: 1)),
        Preset(id: "벚꽃", top: UIColor(red: 255/255, green: 180/255, blue: 205/255, alpha: 1), bottom: UIColor(red: 130/255, green: 80/255, blue: 120/255, alpha: 1)),
        Preset(id: "그라파이트", top: UIColor(red: 90/255, green: 92/255, blue: 100/255, alpha: 1), bottom: UIColor(red: 14/255, green: 14/255, blue: 18/255, alpha: 1)),
    ]

    static func gradient(_ p: Preset) -> UIImage {
        let size = CGSize(width: width, height: height)
        let fmt = UIGraphicsImageRendererFormat()
        fmt.scale = 1
        fmt.opaque = true
        return UIGraphicsImageRenderer(size: size, format: fmt).image { ctx in
            let colors = [p.top.cgColor, p.bottom.cgColor] as CFArray
            let g = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0, 1])!
            ctx.cgContext.drawLinearGradient(g, start: .zero, end: CGPoint(x: 0, y: size.height), options: [])
        }
    }

    /// Returns the RGB565 bytes for the device and a preview of exactly what the device will show.
    static func render(_ image: UIImage, brightness: Double) -> (data: Data, preview: UIImage)? {
        let w = width, h = height
        // 1) aspect-fill into 320x240 (this also applies the photo's orientation)
        let fmt = UIGraphicsImageRendererFormat()
        fmt.scale = 1
        fmt.opaque = true
        let filled = UIGraphicsImageRenderer(size: CGSize(width: w, height: h), format: fmt).image { _ in
            let s = max(CGFloat(w) / image.size.width, CGFloat(h) / image.size.height)
            let dw = image.size.width * s, dh = image.size.height * s
            image.draw(in: CGRect(x: (CGFloat(w) - dw) / 2, y: (CGFloat(h) - dh) / 2, width: dw, height: dh))
        }
        guard let cg = filled.cgImage else { return nil }

        // 2) read the pixels as RGBA
        let rgba = UnsafeMutablePointer<UInt8>.allocate(capacity: w * h * 4)
        rgba.initialize(repeating: 0, count: w * h * 4)
        defer { rgba.deallocate() }
        guard let ctx = CGContext(data: rgba, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                  space: CGColorSpaceCreateDeviceRGB(),
                                  bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return nil }
        ctx.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))

        // 3) dim + dither + pack
        let bayer: [Int] = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
        let k = max(0.2, min(1.0, brightness))
        var out = Data(count: w * h * 2)
        let preview = UnsafeMutablePointer<UInt8>.allocate(capacity: w * h * 4)
        preview.initialize(from: rgba, count: w * h * 4)
        defer { preview.deallocate() }
        out.withUnsafeMutableBytes { raw in
            let p = raw.bindMemory(to: UInt8.self)
            for y in 0..<h {
                for x in 0..<w {
                    let i = (y * w + x) * 4
                    let t = Double(bayer[(y & 3) * 4 + (x & 3)]) / 16.0 - 0.5          // -0.5 ... +0.5 of one level
                    let r = Double(rgba[i]) * k, g = Double(rgba[i + 1]) * k, b = Double(rgba[i + 2]) * k
                    let r5 = min(31, max(0, Int((r / 255 * 31 + t + 0.5).rounded(.down))))
                    let g6 = min(63, max(0, Int((g / 255 * 63 + t + 0.5).rounded(.down))))
                    let b5 = min(31, max(0, Int((b / 255 * 31 + t + 0.5).rounded(.down))))
                    let v = UInt16(r5 << 11 | g6 << 5 | b5)
                    let o = (y * w + x) * 2
                    p[o] = UInt8(v & 0xFF)
                    p[o + 1] = UInt8(v >> 8)
                    preview[i] = UInt8(r5 * 255 / 31)
                    preview[i + 1] = UInt8(g6 * 255 / 63)
                    preview[i + 2] = UInt8(b5 * 255 / 31)
                }
            }
        }
        guard let pctx = CGContext(data: preview, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                   space: CGColorSpaceCreateDeviceRGB(),
                                   bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue),
              let pimg = pctx.makeImage() else { return nil }
        return (out, UIImage(cgImage: pimg))
    }
}
