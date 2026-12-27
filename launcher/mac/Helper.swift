import Foundation

/// The game program with --art or --pads, in the background. It ends by itself when its input closes, so also when the launcher ends.
final class Helper {
    private var process: Process?
    private var input: Pipe?

    /// `line` and `end` are called on the main queue unless another is given; neither after stop().
    init?(_ arguments: [String], on queue: DispatchQueue = .main, line: @escaping (String) -> Void, end: @escaping () -> Void = {}) {
        let process = Process(), input = Pipe(), output = Pipe()
        process.executableURL = Game.engine
        process.arguments = arguments
        process.environment = ProcessInfo.processInfo.environment.merging(Game.gameEnvironment) { $1 }.merging(["TOD_PARENT": "1"]) { $1 }
        process.standardInput = input
        process.standardOutput = output
        process.qualityOfService = .utility
        do { try process.run() } catch { return nil }
        self.process = process
        self.input = input
        Thread.detachNewThread { [weak self] in
            var text = Data()
            func pass(_ work: @escaping () -> Void) { queue.async { if self?.process != nil { work() } } }
            while case let some = output.fileHandleForReading.availableData, !some.isEmpty {
                text.append(some)
                while let at = text.firstIndex(of: 10) {
                    let one = String(decoding: text[..<at], as: UTF8.self)
                    text = Data(text[(at + 1)...])
                    pass { line(one) }
                }
            }
            process.waitUntilExit()
            pass(end)
        }
    }
    func stop() {
        guard let running = process else { return }
        process = nil
        try? input?.fileHandleForWriting.close()
        running.waitUntilExit()
    }
    deinit { stop() }
}

/// The sharper interface, drawn on this Mac from the player's own game files; the game uses what there is.
enum Art {
    static let file = Game.dataFolder.appendingPathComponent("art.pak")
    static let model = Bundle.main.resourceURL!.appendingPathComponent("model.bin")
    static var ready: Bool { FileManager.default.fileExists(atPath: file.path) }
    static var arguments: [String] { ["--art", Game.imported.path, file.path, model.path] }
    static let failed = "The sharper interface can’t be drawn on this Mac; the game shows its original one. "
    /// "progress 0.42 text": the number; nil: another line, which says what is wrong.
    static func progress(_ line: String) -> Double? {
        line.hasPrefix("progress ") ? Double(line.dropFirst(9).prefix { $0 != " " }) : nil
    }
}

/// A controller as "throne --pads" lists it and userdata/settings.txt keeps it: "ID#N NAME"; also "auto", or "1" to "4".
struct Pad: Hashable {
    let text: String
    /// Whose names its buttons have: 0 Xbox, 1 PlayStation, 2 Nintendo.
    var kind = 0
    static let auto = Pad(text: "auto")
    var id: Substring { text.prefix { $0 != " " } }
    var name: String { String(text.dropFirst(id.count + 1)) }

    /// What the menu offers: every connected controller, and the chosen one also while it is away.
    static func menu(_ connected: [Pad], chosen: String) -> (items: [(pad: Pad, label: String)], selected: Pad) {
        var items = [(pad: auto, label: "Automatic")]
        for (i, pad) in connected.enumerated() {
            let same = connected[..<i].filter { $0.name == pad.name }.count
            items.append((pad, pad.name + (same > 0 ? " (\(same + 1))" : "")))
        }
        let want = Pad(text: chosen)
        if want.text == auto.text { return (items, auto) }
        if let there = connected.first(where: { $0.id == want.id }) ?? connected.first(where: { !want.name.isEmpty && $0.name == want.name }) { return (items, there) }
        items.append((want, want.name.isEmpty ? "Controller \(chosen)" : "Not connected: \(want.name)"))
        return (items, want)
    }
}
