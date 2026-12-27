import CryptoKit
import Foundation

/// Copies the player's own game into the app's data folder. Only reads what was chosen.
enum Importer {
    enum Files { case missing, unsupported, ready }
    struct Failure: LocalizedError {
        let errorDescription: String?
        let wrongCopy: Bool     // the chosen file or folder is at fault
        init(_ text: String, wrongCopy: Bool = true) { errorDescription = text; self.wrongCopy = wrongCopy }
    }

    /// A file or folder of that name, whatever its capitals.
    static func item(_ name: String, in folder: URL) -> URL? {
        (try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil))?
            .first { $0.lastPathComponent.lowercased() == name.lowercased() }
    }
    static func check(_ folder: URL) -> Files {
        for (name, sum) in GameInfo.sha1 {
            guard let file = item(name, in: folder), let data = try? Data(contentsOf: file) else { return .missing }
            if Insecure.SHA1.hash(data: data).map({ String(format: "%02x", $0) }).joined() != sum { return .unsupported }
        }
        return .ready
    }

    /// The nearest folder holding Throne.exe: the chosen one, or one a few levels inside it.
    static func find(_ source: URL) -> URL? {
        let fm = FileManager.default
        func isFolder(_ url: URL) -> Bool { (try? url.resolvingSymlinksInPath().resourceValues(forKeys: [.isDirectoryKey]))?.isDirectory == true }
        var level = [isFolder(source) ? source : source.deletingLastPathComponent()], seen = 0
        for _ in 0..<4 {
            if let hit = level.first(where: { item("Throne.exe", in: $0.resolvingSymlinksInPath()) != nil }) { return hit }
            level = level.flatMap { (try? fm.contentsOfDirectory(at: $0.resolvingSymlinksInPath(), includingPropertiesForKeys: nil, options: .skipsHiddenFiles)) ?? [] }
                .filter { $0.pathExtension != "app" && isFolder($0) }
            seen += level.count
            if seen > 20_000 { return nil }
        }
        return nil
    }

    /// GOG's installer: the file itself, or one in the chosen folder.
    static func installer(_ source: URL) -> URL? {
        let folder = (try? source.resolvingSymlinksInPath().resourceValues(forKeys: [.isDirectoryKey]))?.isDirectory == true
        let files = folder ? (try? FileManager.default.contentsOfDirectory(at: source, includingPropertiesForKeys: nil)) ?? [] : [source]
        return files.first { $0.pathExtension.lowercased() == "exe" && $0.lastPathComponent.lowercased().hasPrefix("setup") }
    }

    /// Copies next to `target` first, so a failed import never touches a working one.
    static func run(from source: URL, to target: URL, unpacker: URL) throws {
        let fm = FileManager.default, staging = target.appendingPathExtension("importing")
        try fm.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
        try? fm.removeItem(at: staging)
        defer { try? fm.removeItem(at: staging) }
        let ready: URL
        if let setup = installer(source) {
            try unpack(setup, to: staging, with: unpacker)
            guard let game = find(staging) else { throw Failure("“\(setup.lastPathComponent)” isn’t the Throne of Darkness installer.") }
            try verify(game, called: setup.lastPathComponent)
            ready = game
        } else {
            guard let link = find(source) else {
                throw Failure("No game in “\(source.lastPathComponent)”. Choose GOG’s installer (setup_throne_of_darkness….exe) or the installed game’s folder.")
            }
            let game = link.resolvingSymlinksInPath()
            try verify(game, called: link.lastPathComponent)
            guard game != target.resolvingSymlinksInPath() else { return }
            try fm.copyItem(at: game, to: staging)
            ready = staging
        }
        if fm.fileExists(atPath: target.path) { _ = try fm.replaceItemAt(target, withItemAt: ready) }
        else { try fm.moveItem(at: ready, to: target) }
    }

    private static func hasArchives(_ game: URL) -> Bool {
        guard let lots = item("LotFiles", in: game) else { return false }
        return item("World.lot", in: lots) != nil && item("Patch2.lot", in: lots) != nil
    }
    static func isComplete(_ game: URL) -> Bool { check(game) == .ready && hasArchives(game) }

    private static func verify(_ game: URL, called name: String) throws {
        switch check(game) {
        case .ready: break
        case .missing: throw Failure("HMG_KERNEL.dll or HMG_SPS_Plus.dll is missing from “\(name)”. Copy the whole game.")
        case .unsupported: throw Failure("“\(name)” is another version of the game. This app needs version 1.2.18 from GOG.")
        }
        guard hasArchives(game) else {
            throw Failure("Game archives are missing from “\(name)”. Copy the whole game.")
        }
    }

    /// Reads the game's files out of the installer; the installer itself never runs.
    private static func unpack(_ setup: URL, to folder: URL, with unpacker: URL) throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let process = Process()
        process.executableURL = unpacker
        process.arguments = ["--silent", "--include", "app", "--output-dir", folder.path, setup.path]
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        try process.run()
        process.waitUntilExit()
        guard process.terminationStatus == 0 else { throw Failure("“\(setup.lastPathComponent)” could not be unpacked. The download may be damaged, or the disk full.") }
    }
}
