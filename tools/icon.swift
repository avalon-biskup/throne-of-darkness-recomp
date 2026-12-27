// icon.swift in.png out.png : 1024x1024 macOS-style rounded tile holding the artwork
import AppKit
let a = CommandLine.arguments, n = 1024
let src = NSImage(contentsOfFile: a[1])!.cgImage(forProposedRect: nil, context: nil, hints: nil)!
let g = CGContext(data: nil, width: n, height: n, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
g.interpolationQuality = .high
let tile = CGRect(x: 100, y: 100, width: 824, height: 824)
g.addPath(CGPath(roundedRect: tile, cornerWidth: 185, cornerHeight: 185, transform: nil)); g.clip()
g.setFillColor(CGColor(red: 0, green: 0, blue: 0, alpha: 1)); g.fill(tile)
let h = 760.0, w = h * Double(src.width) / Double(src.height)      // slight margin so the corners miss the logo
g.draw(src, in: CGRect(x: 512 - w/2, y: 512 - h/2, width: w, height: h))
try! NSBitmapImageRep(cgImage: g.makeImage()!).representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: a[2]))
