import SwiftUI

/// What the controller's buttons do: userdata/controller.txt, read by pad_init() in runtime/pad.c. The list is runtime/buttons.h.
final class ButtonMap: ObservableObject {
    static let count = Int(pad_button_count)
    static func text(_ button: Int, _ what: Int) -> String { String(cString: pad_button_text(Int32(button), Int32(what))) }
    static let actions = (0..<Int32(pad_action_count)).map { (value: String(cString: pad_action_text($0, 0)), label: String(cString: pad_action_text($0, 1))) }

    @Published private(set) var values = (0..<count).map { text($0, 1) }
    @Published var error: String?
    private let file = Game.saves.appendingPathComponent("controller.txt")

    /// The part of a line before "=", and the value after it without a note.
    private static func pair(_ line: String) -> (name: String, value: String)? {
        guard !line.hasPrefix("#"), let at = line.firstIndex(of: "=") else { return nil }
        let value = line[line.index(after: at)...].prefix { $0 != "#" }
        return (line[..<at].trimmingCharacters(in: .whitespaces), value.trimmingCharacters(in: .whitespaces))
    }
    private func lines() -> [String] {
        ((try? String(contentsOf: file, encoding: .utf8)) ?? "").replacingOccurrences(of: "\r\n", with: "\n").components(separatedBy: "\n")
    }
    func load() {
        error = nil
        var new = (0..<Self.count).map { Self.text($0, 1) }
        for case let (name, value)? in lines().map(Self.pair) where !value.isEmpty {
            guard let i = (0..<Self.count).first(where: { Self.text($0, 0) == name }) else { continue }
            new[i] = Self.actions.first { $0.value.lowercased() == value.lowercased() }?.value ?? value
        }
        values = new
    }
    func set(_ button: Int, _ value: String) { values[button] = value; save([button]) }
    func reset() { values = (0..<Self.count).map { Self.text($0, 1) }; save(Array(0..<Self.count)) }

    /// Changes only the lines of these buttons.
    private func save(_ buttons: [Int]) {
        var all = lines()
        for b in buttons {
            let name = Self.text(b, 0), line = "\(name)=\(values[b])"
            let there = all.indices.filter { Self.pair(all[$0])?.name == name }
            if there.isEmpty { all.insert(line, at: all.last == "" ? all.count - 1 : all.count) }
            there.forEach { all[$0] = line }
        }
        do {
            try FileManager.default.createDirectory(at: Game.saves, withIntermediateDirectories: true)
            try all.joined(separator: "\n").write(to: file, atomically: true, encoding: .utf8)
            error = nil
        } catch { self.error = "Couldn’t save the buttons: \(error.localizedDescription)" }
    }
}

struct ButtonsView: View {
    @ObservedObject var map: ButtonMap
    /// Whose names the buttons have: 0 Xbox, 1 PlayStation, 2 Nintendo.
    let kind: Int
    let done: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Controller buttons").font(Font.title3.weight(.semibold)).accessibilityAddTraits(.isHeader)
            HStack(alignment: .top, spacing: 32) {
                column(0..<ButtonMap.count / 2)
                column(ButtonMap.count / 2..<ButtonMap.count)
            }
            Text(map.error ?? "The left stick walks and the right stick moves the pointer. In menus, up and down go from button to button.")
                .font(.callout).foregroundColor(map.error == nil ? .secondary : Color(red: 1, green: 0.55, blue: 0.45))
            HStack {
                Button("Reset to Default") { map.reset() }
                Spacer()
                Button("Done", action: done).keyboardShortcut(.defaultAction)
            }.controlSize(.large)
        }
        .padding(24).frame(width: 700).background(GameInfo.background)
    }
    private func column(_ buttons: Range<Int>) -> some View {
        VStack(spacing: 10) {
            ForEach(buttons, id: \.self) { b in
                let name = ButtonMap.text(b, 2 + kind), value = map.values[b]
                HStack {
                    Text(name).accessibilityHidden(true)
                    Spacer()
                    Picker(name, selection: Binding(get: { value }, set: { map.set(b, $0) })) {
                        ForEach(ButtonMap.actions, id: \.value) { Text($0.label).tag($0.value) }
                        if !ButtonMap.actions.contains(where: { $0.value == value }) { Text("Key: \(value)").tag(value) }
                    }.labelsHidden().frame(width: 190)
                }.frame(height: 24)
            }
        }.frame(maxWidth: .infinity)
    }
}
