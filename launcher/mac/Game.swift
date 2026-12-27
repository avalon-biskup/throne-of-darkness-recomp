import AppKit

/// Game files, import and launching.
final class Game: ObservableObject {
    @Published private(set) var files = Importer.Files.missing
    @Published private(set) var importing = false
    @Published private(set) var running = false
    @Published var error: String?
    @Published var settings: Settings { didSet { if settings != oldValue { saveSettings(); updateArt() } } }
    @Published private(set) var pads: [Pad] = []
    /// How much of the sharper interface is drawn, while that goes on.
    @Published private(set) var drawing: Double?
    private var artHelper: Helper?, padHelper: Helper?, artFailed = false

    static let launcherData = ProcessInfo.processInfo.environment["RECOMPLAUNCHER_DATA"].flatMap { $0.hasPrefix("/") ? URL(fileURLWithPath: $0) : nil }     // started by RecompLauncher: everything goes there
    static let dataFolder = launcherData
        ?? ProcessInfo.processInfo.environment["TOD_DATA"].map { URL(fileURLWithPath: $0) }     // for tests
        ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent(GameInfo.name)
    static let imported = dataFolder.appendingPathComponent("Game")
    static let saves = dataFolder.appendingPathComponent("userdata")
    static let log = dataFolder.appendingPathComponent("throne.log")
    static let engine = Bundle.main.executableURL!.deletingLastPathComponent().appendingPathComponent("throne")
    static let unpacker = engine.deletingLastPathComponent().appendingPathComponent("innoextract")
    static let appFolder = Bundle.main.bundleURL.deletingLastPathComponent()

    static var gameEnvironment: [String: String] { ["TOD_USER": saves.path, "TOD_LOG": log.path, "RC_ART": Art.file.path] }

    init() {
        settings = Settings(folder: Self.saves)
        refresh()
        updateArt()
        watchPads()
    }
    private var artUnfinished: Bool { settings.art && !artFailed && !Art.ready }
    /// Draws the sharper interface when it is wanted and not there yet; stops otherwise.
    private func updateArt() {
        let wanted = files == .ready && !importing && !running && artUnfinished
        guard wanted != (artHelper != nil) else { return }
        artHelper?.stop()
        artHelper = nil
        drawing = nil
        guard wanted else { return }
        var reason = ""
        drawing = 0
        artHelper = Helper(Art.arguments, line: { line in
            if let done = Art.progress(line) { self.drawing = done } else { reason = line }
        }, end: {
            self.artHelper = nil
            self.drawing = nil
            if !Art.ready { self.artFailed = true; self.error = self.error ?? Art.failed + reason }
        })
        if artHelper == nil { drawing = nil }
    }
    private func watchPads() {
        var list: [Pad] = []
        padHelper = Helper(["--pads"], line: { line in
            if line == "." { self.pads = list; list = [] } else if line.hasPrefix("+") { list[list.count - 1].kind = Int(line.dropFirst()) ?? 0 }
            else { list.append(Pad(text: line)) }
        })
    }
    private func refresh() { files = Importer.check(Self.imported) }

    func chooseFiles() {
        guard !importing, !running else { return }
        let panel = NSOpenPanel()
        panel.message = "Choose GOG’s installer (setup_throne_of_darkness….exe) or the folder of the installed game"
        panel.prompt = "Import"
        panel.canChooseDirectories = true
        panel.canChooseFiles = true
        panel.directoryURL = Self.appFolder
        if panel.runModal() == .OK, let url = panel.url { importFiles(from: url) }
    }

    func importFiles(from source: URL) {
        guard !importing, !running else { return }
        importing = true
        updateArt()
        error = nil
        DispatchQueue.global(qos: .userInitiated).async {
            let result = Result { try Importer.run(from: source, to: Self.imported, unpacker: Self.unpacker) }
            DispatchQueue.main.async {
                self.importing = false
                if case .failure(let e) = result { self.error = e.localizedDescription }
                self.refresh()
                self.updateArt()
            }
        }
    }

    func showData() {
        try? FileManager.default.createDirectory(at: Self.dataFolder, withIntermediateDirectories: true)
        NSWorkspace.shared.open(Self.dataFolder)
    }

    private func saveSettings() {
        do { try settings.save(folder: Self.saves) } catch { self.error = "Couldn’t save the settings: \(error.localizedDescription)" }
    }

    func play() {
        guard files == .ready, !running, !importing else { return }
        error = nil
        saveSettings()
        let process = Process()
        process.executableURL = Self.engine
        process.arguments = [Self.imported.path]
        process.environment = ProcessInfo.processInfo.environment.merging(Self.gameEnvironment) { $1 }
        process.terminationHandler = { finished in
            let crashed = finished.terminationReason == .uncaughtSignal || finished.terminationStatus != 0
            DispatchQueue.main.async { self.gameEnded(crashed: crashed) }
        }
        running = true
        updateArt()     // the graphics card is the game's now
        padHelper?.stop()
        padHelper = nil
        do {
            try process.run()
            // The game has its own Dock icon while it runs.
            NSApp.windows.forEach { $0.orderOut(nil) }
            NSApp.setActivationPolicy(.accessory)
        } catch {
            running = false
            updateArt()
            watchPads()
            self.error = "Couldn’t start the game: \(error.localizedDescription)"
        }
    }

    private func gameEnded(crashed: Bool) {
        running = false
        guard crashed || artUnfinished else { NSApp.terminate(nil); return }
        updateArt()
        watchPads()
        if crashed { error = "The game stopped unexpectedly. throne.log, in the game data folder, says why." }
        NSApp.setActivationPolicy(.regular)
        NSApp.windows.first { $0.canBecomeMain }?.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }
}
