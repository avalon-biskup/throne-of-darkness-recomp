// Draws the port's own few words (runtime/words.h): opacity only, two picture points per game pixel.  usage: swift tools/words.swift > runtime/words.h
import AppKit
print("/* Made by tools/words.swift. */")
let font = NSFont(name: "Copperplate", size: 38)!
for (name, t) in [("saved", "Game saved"), ("unsaved", "The game could not be saved")] {
    let s = NSAttributedString(string: t, attributes: [.font: font, .foregroundColor: NSColor.white]), z = s.size(), w = Int(z.width) + 16, h = Int(z.height) + 8
    let c = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!
    NSGraphicsContext.current = NSGraphicsContext(cgContext: c, flipped: false); s.draw(at: NSPoint(x: 8, y: 4))
    let p = c.data!.assumingMemoryBound(to: UInt8.self)
    print("static const unsigned char \(name)_px[] = {\((0..<w*h).map { String(p[$0]) }.joined(separator: ","))}; enum { \(name)_w = \(w), \(name)_h = \(h) };")
}
