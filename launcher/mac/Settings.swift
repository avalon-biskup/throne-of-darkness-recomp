import SwiftUI

enum GameInfo {
    static let name = "Throne of Darkness"
    /// The program files the native code was translated from (GOG's release 1.2.18); any other release has other addresses.
    static let sha1 = ["Throne.exe": "8994ca44bf27fc8a6ac9c2b89cd2272856facc86",
                       "HMG_KERNEL.dll": "bac45f023ca779206ad4ddfd9e077b25f7aabbfe",
                       "HMG_SPS_Plus.dll": "e87e1385f055cce4aa2da6ab1418caf752ae5939"]
    static let accent = Color(red: 0.72, green: 0.16, blue: 0.10)
    static let background = Color(red: 0.055, green: 0.045, blue: 0.04)
}

/// userdata/settings.txt, "name=number" lines read by settings() in runtime/video.c.
struct Settings: Equatable {
    static let windowHeights = [600, 720, 900, 1080, 1440]
    var wide = true, fullscreen = false, window = 720, smooth = true, antialias = true, art = true, controller = "auto"

    init() {}
    init(folder: URL) {
        guard let file = try? String(contentsOf: folder.appendingPathComponent("settings.txt"), encoding: .utf8) else { return }
        for line in file.split(whereSeparator: \.isNewline) {
            let pair = line.split(separator: "=", maxSplits: 1).map { $0.trimmingCharacters(in: .whitespaces) }
            if pair.count == 2, pair[0] == "controller", !pair[1].isEmpty { controller = pair[1] }
            guard pair.count == 2, let n = Int(pair[1]) else { continue }
            switch pair[0] {
            case "wide": wide = n != 0
            case "fullscreen": fullscreen = n != 0
            case "window": window = Self.windowHeights.contains(n) ? n : 720
            case "smooth": smooth = n != 0
            case "antialias": antialias = n != 0
            case "art": art = n != 0
            default: break
            }
        }
    }
    func save(folder: URL) throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        // The notes are the same in launcher/pc/common.h.
        let lines: [(String, Any, String)] = [("wide", wide ? 1 : 0, "The shape of the picture. 0: 4:3, as in 2001. 1: widescreen."),
                     ("fullscreen", fullscreen ? 1 : 0, "0: in a window. 1: full screen. Alt+Enter switches while you play."),
                     ("window", window, "The height of the window: 600, 720, 900, 1080 or 1440."),
                     ("controller", controller, "The controller the game uses. auto: the one you pressed last. 1 to 4: the first, second, third or fourth connected. Or the one picked in the launcher."),
                     ("smooth", smooth ? 1 : 0, "Smooth motion between the game's own steps. 0: off. 1: on."),
                     ("antialias", antialias ? 1 : 0, "Softer edges. 0: off. 1: on."),
                     ("art", art ? 1 : 0, "The interface, icons and faces redrawn at a higher resolution. 0: off. 1: on.")]
        let title = "# Throne of Darkness: settings. The launcher writes this file; you can also change it by hand while the game is closed.\n"
        try (title + lines.map { "\n# \($0.2)\n\($0.0)=\($0.1)\n" }.joined()).write(to: folder.appendingPathComponent("settings.txt"), atomically: true, encoding: .utf8)
    }
    func windowLabel(_ height: Int) -> String { "\(wide ? height * 16 / 9 : height * 4 / 3) × \(height)" }
}
