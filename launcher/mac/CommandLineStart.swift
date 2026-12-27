import Foundation

/// Starts without the window, for RecompLauncher (https://recomplauncher.com):
/// --prepare --game=PATH [--art] imports, with its progress on stdout (--art draws the sharper interface as well); --play starts the imported game.
enum CommandLineStart {
    static func run() {
        let arguments = CommandLine.arguments.dropFirst()
        switch arguments.first {
        case "--prepare": exit(prepare(arguments.dropFirst().first { $0.hasPrefix("--game=") }.map { String($0.dropFirst(7)) }, art: arguments.contains("--art")))
        case "--play" where Importer.check(Game.imported) == .ready: play()
        default: break
        }
    }

    private static func say(_ line: String) { print(line); fflush(stdout) }

    /// The game takes this process's place, so its exit code reaches whoever started it.
    private static func play() {
        try? FileManager.default.createDirectory(at: Game.dataFolder, withIntermediateDirectories: true)
        for (name, value) in Game.gameEnvironment { setenv(name, value, 1) }
        var arguments: [UnsafeMutablePointer<CChar>?] = [strdup(Game.engine.path), strdup(Game.imported.path), nil]
        execv(Game.engine.path, &arguments)
        say("The game could not be started: \(String(cString: strerror(errno)))")
        exit(1)
    }

    private static func size(_ url: URL) -> Int {
        let fm = FileManager.default, keys: [URLResourceKey] = [.isRegularFileKey, .fileSizeKey]
        func one(_ url: URL) -> Int { (try? url.resourceValues(forKeys: Set(keys))).flatMap { $0.isRegularFile == true ? $0.fileSize : nil } ?? 0 }
        guard let all = fm.enumerator(at: url, includingPropertiesForKeys: keys) else { return one(url) }
        return all.reduce(one(url)) { $0 + (($1 as? URL).map(one) ?? 0) }
    }

    /// Whatever happens here, the game itself is ready.
    private static func drawArt() {
        let done = DispatchSemaphore(value: 0)
        var reason = ""
        let helper = Helper(Art.arguments, on: DispatchQueue(label: "art"), line: { line in
            if let part = Art.progress(line) { if part < 1 { say(String(format: "progress %.3f Drawing the sharper interface", 0.1 + 0.9 * part)) } } else { reason = line }
        }, end: { done.signal() })
        if helper != nil { done.wait() }
        withExtendedLifetime(helper) {}
        if !Art.ready { say(Art.failed + reason) }
    }

    private static func prepare(_ path: String?, art: Bool) -> Int32 {
        let fm = FileManager.default, target = Game.imported, staging = target.appendingPathExtension("importing")
        try? fm.removeItem(at: staging)     // what a cancelled run left behind
        func finish(_ text: String) -> Int32 {
            do { try "1.2.18\n".write(to: target.appendingPathComponent("imported.txt"), atomically: true, encoding: .utf8) }
            catch { say("Couldn’t write in the game’s folder: \(error.localizedDescription)"); return 1 }
            if art, !Art.ready { drawArt() }
            say("progress 1 \(text)")
            return 0
        }
        if Importer.isComplete(target) { return finish("Already built") }
        guard let path, !path.isEmpty else { say("The imported game files are missing or damaged. Pick your copy of the game again."); return 1 }
        guard fm.fileExists(atPath: path) else { say("wrong-input game That file or folder is no longer there."); return 1 }
        say("progress 0 Reading your copy")
        let source = URL(fileURLWithPath: path)
        let copy = Importer.installer(source) ?? Importer.find(source)
        let whole = max(1, copy.map { size($0.resolvingSymlinksInPath()) } ?? 1), need = whole + whole / 8
        try? fm.createDirectory(at: Game.dataFolder, withIntermediateDirectories: true)
        if let free = try? fm.attributesOfFileSystem(forPath: Game.dataFolder.path)[.systemFreeSize] as? NSNumber, free.intValue < need {
            say("Not enough free space: the import needs \(need / 1_000_000 + 1) MB.")
            return 1
        }
        let queue = DispatchQueue(label: "progress"), watch = DispatchSource.makeTimerSource(queue: queue)
        watch.schedule(deadline: .now() + 1, repeating: 1)
        watch.setEventHandler { say(String(format: "progress %.3f Copying the game files", (art ? 0.1 : 1) * min(0.98, Double(size(staging)) / Double(whole)))) }
        watch.resume()
        let result = Result { try Importer.run(from: source, to: target, unpacker: Game.unpacker) }
        watch.cancel()
        queue.sync {}     // no progress line after the last word
        switch result {
        case .success: return finish("Ready to play")
        case .failure(let error):
            say(((error as? Importer.Failure)?.wrongCopy == true ? "wrong-input game " : "") + error.localizedDescription)
            return 1
        }
    }
}
