import SwiftUI
import UniformTypeIdentifiers

/// Artwork, two columns of settings, Play.
struct LauncherView: View {
    @ObservedObject var game: Game
    @State private var dropTargeted = false
    @State private var showButtons = false
    @StateObject private var buttons = ButtonMap()

    var body: some View {
        VStack(spacing: 0) {
            header
            VStack(spacing: 18) {
                HStack(alignment: .top, spacing: 36) {
                    display
                    graphics
                }
                footer
            }
            // The hidden title bar still adds its height below the content.
            .padding([.horizontal, .top], 24)
        }
        .frame(width: 740)
        .frame(maxHeight: .infinity, alignment: .top)
        .background(GameInfo.background.edgesIgnoringSafeArea(.all))
        .accentColor(GameInfo.accent)
        .sheet(isPresented: $showButtons) { ButtonsView(map: buttons, kind: kind) { showButtons = false }.accentColor(GameInfo.accent) }
        .onDrop(of: [.fileURL], isTargeted: $dropTargeted) { items in
            guard let item = items.first else { return false }
            _ = item.loadObject(ofClass: URL.self) { url, _ in
                if let url = url { DispatchQueue.main.async { game.importFiles(from: url) } }
            }
            return true
        }
        .overlay(Group { if dropTargeted { Rectangle().strokeBorder(GameInfo.accent, lineWidth: 4) } })
        .edgesIgnoringSafeArea(.all)
    }

    private var header: some View {
        Image(nsImage: NSImage(named: "header.jpg") ?? NSImage())
            .resizable()
            .interpolation(.high)
            .aspectRatio(contentMode: .fill)
            .frame(width: 740, height: 416)
            .clipped()
            .overlay(LinearGradient(gradient: Gradient(colors: [GameInfo.background.opacity(0), GameInfo.background]), startPoint: .top, endPoint: .bottom)
                        .frame(height: 90), alignment: .bottom)
            .accessibilityLabel(Text(GameInfo.name))
    }

    private var display: some View {
        Column("Display and controls") {
            Row("Aspect ratio") {
                Picker("Aspect ratio", selection: $game.settings.wide) {
                    Text("4:3").tag(false)
                    Text("Widescreen").tag(true)
                }.pickerStyle(SegmentedPickerStyle())
            }
            Row("Mode") {
                Picker("Mode", selection: $game.settings.fullscreen) {
                    Text("Window").tag(false)
                    Text("Full screen").tag(true)
                }.pickerStyle(SegmentedPickerStyle())
            }
            Row("Window size") {
                Picker("Window size", selection: $game.settings.window) {
                    ForEach(Settings.windowHeights, id: \.self) { Text(game.settings.windowLabel($0)).tag($0) }
                }.disabled(game.settings.fullscreen)
            }
            let menu = Pad.menu(game.pads, chosen: game.settings.controller)
            Row("Controller", width: 252) {
                HStack {
                Picker("Controller", selection: Binding(get: { menu.selected }, set: { game.settings.controller = $0.text })) {
                    ForEach(menu.items, id: \.pad) { Text($0.label).tag($0.pad) }
                }.help("The controller the game uses. Automatic: the one you pressed last.")
                    Button("Buttons…") { buttons.load(); showButtons = true }.fixedSize().help("Choose what each button does.")
                }
            }
        }
    }

    private var kind: Int {
        let pad = Pad.menu(game.pads, chosen: game.settings.controller).selected
        return pad == .auto ? game.pads.first?.kind ?? 0 : pad.kind
    }

    private var graphics: some View {
        Column("Graphics") {
            toggle("Smooth motion", $game.settings.smooth, "Draws movement between the game’s 18 steps per second.")
            toggle("Anti-aliasing", $game.settings.antialias, "Smooths the outlines of everything in the world.")
            toggle("Redrawn interface", $game.settings.art, "Interface, icons, portraits and text, drawn once on this Mac from your game files. Off shows the original art, enlarged.")
        }
    }
    private func toggle(_ name: String, _ value: Binding<Bool>, _ help: String) -> some View {
        Row(name) { Toggle(name, isOn: value).toggleStyle(SwitchToggleStyle(tint: GameInfo.accent)).help(help) }
    }

    private var footer: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 3) {
                Text(status).font(.callout).fixedSize(horizontal: false, vertical: true)
                if let error = game.error {
                    Text(error).font(.callout).foregroundColor(Color(red: 1, green: 0.55, blue: 0.45))
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: 12)
            if game.importing { ProgressView().controlSize(.small) }
            if game.files == .ready {
                Button("Replace Files…") { game.chooseFiles() }.controlSize(.large).disabled(game.importing)
                Button { game.play() } label: { Text("Play").frame(width: 110) }
                    .modifier(Prominent()).keyboardShortcut(.defaultAction).disabled(game.importing || game.running)
            } else {
                Button("Import Game Files…") { game.chooseFiles() }
                    .modifier(Prominent()).keyboardShortcut(.defaultAction).disabled(game.importing)
            }
        }
        .frame(minHeight: 44)
    }

    private var status: String {
        if game.importing { return "Importing game files…" }
        switch game.files {
        case .ready:
            guard let done = game.drawing else { return "Ready to play" }
            return "Ready to play. Drawing the sharper interface: \(Int(done * 100)) %. It goes on while this window is open."
        case .missing: return "Import GOG’s Throne of Darkness (version 1.2.18) to play."
        case .unsupported: return "The imported game files are a version this app can’t run."
        }
    }
}

private struct Prominent: ViewModifier {
    func body(content: Content) -> some View {
        if #available(macOS 12, *) { content.buttonStyle(.borderedProminent).tint(GameInfo.accent).controlSize(.large) }
        else { content.controlSize(.large) }
    }
}

private struct Column<Content: View>: View {
    let title: String
    let content: Content
    init(_ title: String, @ViewBuilder content: () -> Content) { self.title = title; self.content = content() }
    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(title).font(Font.title3.weight(.semibold)).accessibilityAddTraits(.isHeader)
            content
        }.frame(maxWidth: .infinity)
    }
}

private struct Row<Content: View>: View {
    let label: String
    let width: CGFloat
    let content: Content
    init(_ label: String, width: CGFloat = 160, @ViewBuilder content: () -> Content) { self.label = label; self.width = width; self.content = content() }
    var body: some View {
        HStack {
            Text(label).accessibilityHidden(true)
            Spacer()
            content.labelsHidden().frame(width: width, alignment: .trailing)
        }.frame(height: 24)
    }
}
