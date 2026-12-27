import SwiftUI

final class Delegate: NSObject, NSApplicationDelegate {
    let game = Game()
    var window: NSWindow!

    func applicationDidFinishLaunching(_ note: Notification) {
        window = NSWindow(contentRect: .zero, styleMask: [.titled, .closable, .miniaturizable, .fullSizeContentView], backing: .buffered, defer: false)
        window.title = GameInfo.name
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.isMovableByWindowBackground = true
        window.isReleasedWhenClosed = false
        window.appearance = NSAppearance(named: .darkAqua)
        window.backgroundColor = NSColor(GameInfo.background)
        let view = NSHostingView(rootView: LauncherView(game: game))
        window.contentView = view
        window.setContentSize(view.fittingSize)
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }
    // The window is only hidden, not closed, while the game runs.
    func applicationShouldTerminateAfterLastWindowClosed(_ app: NSApplication) -> Bool { !game.running }

    @objc func importFiles() { game.chooseFiles() }
    @objc func showData() { game.showData() }

    func makeMenu() -> NSMenu {
        func menu(_ title: String, _ items: [NSMenuItem]) -> NSMenuItem {
            let top = NSMenuItem(), sub = NSMenu(title: title)
            items.forEach(sub.addItem)
            top.submenu = sub
            return top
        }
        let bar = NSMenu(), mine = [NSMenuItem(title: "Import Game Files…", action: #selector(importFiles), keyEquivalent: "o"),
                                    NSMenuItem(title: "Show Game Data in Finder", action: #selector(showData), keyEquivalent: "")]
        mine.forEach { $0.target = self }
        bar.addItem(menu(GameInfo.name, [NSMenuItem(title: "About \(GameInfo.name)", action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)), keyEquivalent: ""), .separator(),
                                         NSMenuItem(title: "Hide \(GameInfo.name)", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h"),
                                         NSMenuItem(title: "Quit \(GameInfo.name)", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")]))
        bar.addItem(menu("File", mine + [.separator(), NSMenuItem(title: "Close", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")]))
        return bar
    }
}

CommandLineStart.run()
let app = NSApplication.shared
let delegate = Delegate()
app.delegate = delegate
app.setActivationPolicy(.regular)
app.mainMenu = delegate.makeMenu()
app.run()
