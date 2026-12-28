import Cocoa
import CoreGraphics
import Carbon
import ApplicationServices

// Local Easy-Switch only. These preferences are independent of screen
// input routing, clipboard authorization and the other computer's identity.
enum HandoffMouse: Int32, CaseIterable {
    case vertical = 1, master3 = 3
    var label: String { self == .vertical ? "MX Vertical" : "MX Master 3" }
}

enum HandoffKeyboard: Int32, CaseIterable {
    case k380 = 2, mxKeys = 4
    var label: String { self == .k380 ? "K380" : "MX Keys" }
}

enum HandoffEdge: Int, CaseIterable {
    case off, left, right, top, bottom
    var label: String { ["关闭", "左边缘", "右边缘", "上边缘", "下边缘"][rawValue] }

    // AppKit Y increases upwards. The largest projection across *all*
    // desktops defines this edge, even when some desktops are unselected.
    fileprivate func limit(_ frame:NSRect) -> CGFloat {
        switch self {
        case .left: return -frame.minX
        case .right: return frame.maxX
        case .top: return frame.maxY
        case .bottom: return -frame.minY
        case .off: return 0
        }
    }
    fileprivate func distance(_ p:NSPoint, in frame:NSRect) -> CGFloat {
        switch self {
        case .left: return p.x-frame.minX
        case .right: return frame.maxX-p.x
        case .top: return frame.maxY-p.y
        case .bottom: return p.y-frame.minY
        case .off: return .infinity
        }
    }
}

// Persist virtual keys, not typed characters. Button numbers follow NSEvent:
// 0 and 1 are never bindable, even with modifiers.
struct HandoffBinding: Equatable {
    typealias Flags = NSEvent.ModifierFlags
    static let supported: Flags = [.control,.option,.shift,.command]
    static let defaultDirect = HandoffBinding(key:UInt16(kVK_ANSI_K),modifiers:[.control,.option])
    static let defaultChord = HandoffBinding(modifiers:.control)
    let key: UInt16?
    let button: Int?
    let modifiers: Flags

    init(key:UInt16? = nil, button:Int? = nil, modifiers:Flags = []) {
        self.key = key
        self.button = button
        self.modifiers = modifiers.intersection(Self.supported)
    }
    private static let functionKeys: [UInt16] = [
        122,120,99,118,96,97,98,100,101,109,103,111,105,107,113,106,64,79,80,90
    ]
    private static let names: [UInt16:String] = [
        0:"A",1:"S",2:"D",3:"F",4:"H",5:"G",6:"Z",7:"X",8:"C",9:"V",10:"§",11:"B",
        12:"Q",13:"W",14:"E",15:"R",16:"Y",17:"T",18:"1",19:"2",20:"3",21:"4",22:"6",
        23:"5",24:"=",25:"9",26:"7",27:"-",28:"8",29:"0",30:"]",31:"O",32:"U",33:"[",
        34:"I",35:"P",36:"Return",37:"L",38:"J",39:"'",40:"K",41:";",42:"\\",43:",",
        44:"/",45:"N",46:"M",47:".",48:"Tab",49:"空格",50:"`",51:"⌫",53:"Esc",
        65:"小数点",67:"小键盘 *",69:"小键盘 +",71:"Clear",75:"小键盘 /",76:"Enter",
        78:"小键盘 -",81:"小键盘 =",82:"小键盘 0",83:"小键盘 1",84:"小键盘 2",85:"小键盘 3",
        86:"小键盘 4",87:"小键盘 5",88:"小键盘 6",89:"小键盘 7",91:"小键盘 8",92:"小键盘 9",
        114:"Help",115:"Home",116:"Page Up",117:"⌦",119:"End",121:"Page Down",
        123:"←",124:"→",125:"↓",126:"↑"
    ]
    var validChord: Bool {
        if let button { return key == nil && (2...31).contains(button) }
        guard let key else { return !modifiers.isEmpty }
        return Self.functionKeys.contains(key) || Self.names[key] != nil
    }
    var validDirect: Bool {
        guard validChord else { return false }
        guard let key else { return button != nil }
        return !modifiers.intersection([.control,.option,.command]).isEmpty ||
            Self.functionKeys.contains(key) || [115,116,119,121,123,124,125,126].contains(key)
    }
    var buttonMask: Int {
        guard let button, (2...31).contains(button) else { return 0 }
        return 1 << button
    }
    var label: String {
        var text = ""
        if modifiers.contains(.control) { text += "⌃" }
        if modifiers.contains(.option) { text += "⌥" }
        if modifiers.contains(.shift) { text += "⇧" }
        if modifiers.contains(.command) { text += "⌘" }
        let name: String
        if let button {
            name = button == 2 ? "鼠标中键" : "鼠标 \(button+1)"
        } else if let key {
            if let index = Self.functionKeys.firstIndex(of:key) { name = "F\(index+1)" }
            else { name = Self.names[key] ?? "未知按键" }
        } else {
            switch modifiers {
            case .control: return "⌃ Control"
            case .option: return "⌥ Option"
            case .shift: return "⇧ Shift"
            case .command: return "⌘ Command"
            default: return text
            }
        }
        return text.isEmpty ? name : "\(text) \(name)"
    }
    // Apple virtual key numbers are local to macOS. Sync physical positions
    // using USB keyboard page 0x07, never translated characters.
    private static let usages: [UInt16:Int32] = {
        var codes: [UInt16:Int32] = [
            36:40,51:42,48:43,49:44,27:45,24:46,33:47,30:48,42:49,
            41:51,39:52,50:53,43:54,47:55,44:56,114:73,115:74,116:75,
            117:76,119:77,121:78,124:79,123:80,125:81,126:82,
            71:83,75:84,67:85,78:86,69:87,76:88,82:98,65:99,10:100,81:103
        ]
        let alpha: [UInt16] = [0,11,8,2,14,3,5,4,34,38,40,37,46,45,31,35,12,15,1,17,32,9,13,7,16,6]
        let digits: [UInt16] = [18,19,20,21,23,22,26,28,25,29]
        let pad: [UInt16] = [83,84,85,86,87,88,89,91,92]
        for (i,code) in alpha.enumerated() { codes[code] = Int32(i+4) }
        for (i,code) in digits.enumerated() { codes[code] = Int32(i+30) }
        for (i,code) in pad.enumerated() { codes[code] = Int32(i+89) }
        for (i,code) in functionKeys.enumerated() { codes[code] = Int32(i < 12 ? i+58 : i+92) }
        return codes
    }()
    var usage: Int32 {
        if let button { return 0x1000 + Int32(button) }
        if let key { return Self.usages[key] ?? -1 }
        return 0
    }
    var modifierCode: Int32 {
        var result: Int32 = 0
        if modifiers.contains(.control) { result |= 1 }
        if modifiers.contains(.option) { result |= 2 }
        if modifiers.contains(.shift) { result |= 4 }
        if modifiers.contains(.command) { result |= 8 }
        return result
    }
    init?(usage:Int32, mods:Int32) {
        guard (0...15).contains(mods) else { return nil }
        var flags: Flags = []
        if mods & 1 != 0 { flags.insert(.control) }
        if mods & 2 != 0 { flags.insert(.option) }
        if mods & 4 != 0 { flags.insert(.shift) }
        if mods & 8 != 0 { flags.insert(.command) }
        if usage == 0 { self.init(modifiers:flags) }
        else if (0x1002...0x101f).contains(usage) {
            self.init(button:Int(usage-0x1000),modifiers:flags)
        } else if let code = Self.usages.first(where:{ $0.value == usage })?.key {
            self.init(key:code,modifiers:flags)
        } else { return nil }
        guard validChord else { return nil }
    }
    var exchanged: Self? {
        guard modifiers.contains(.control) != modifiers.contains(.command) else { return nil }
        return Self(key:key,button:button,modifiers:modifiers.symmetricDifference([.command,.control]))
    }
    fileprivate var saved: [String:Int] {
        var values = ["modifiers":Int(modifiers.rawValue)]
        values["key"] = key.map { Int($0) }
        values["button"] = button
        return values
    }
    fileprivate init?(saved:[String:Int]?) {
        guard let saved, let raw = saved["modifiers"], raw >= 0,
              UInt(raw) & ~Self.supported.rawValue == 0 else { return nil }
        if let code = saved["key"], UInt16(exactly:code) == nil { return nil }
        self.init(key:saved["key"].flatMap { UInt16(exactly:$0) },button:saved["button"],
                  modifiers:Flags(rawValue:UInt(raw)))
        guard validChord else { return nil }
    }
}

struct HandoffChannels: Equatable {
    var mouse: Int32
    var keyboard: Int32
    var label: String {
        func number(_ channel:Int32) -> String { channel > 0 ? String(channel) : "未知" }
        return "鼠标 \(number(mouse)) · 键盘 \(number(keyboard))"
    }
}

struct HandoffOptions {
    let defaults: UserDefaults
    private let mapped: () -> Bool
    init(_ defaults:UserDefaults = .standard, mapped:@escaping () -> Bool = { mi_desk_layout() != 0 }) {
        self.defaults = defaults
        self.mapped = mapped
    }

    // Older installations had a single selector, implicitly 2 on Mac. Keep
    // both directions when upgrading, including an enabled default setup.
    // Read-only checks must never change either channel.
    var channels: HandoffChannels {
        get {
            if let saved = defaults.dictionary(forKey:"Handoff.Channels") as? [String:Int],
               let mouse = saved["mouse"], let keyboard = saved["keyboard"],
               (1...3).contains(mouse), (1...3).contains(keyboard) {
                return HandoffChannels(mouse:Int32(mouse),keyboard:Int32(keyboard))
            }
            let legacy = ["Handoff.Local","Handoff.Enabled","Handoff.Mouse","Handoff.Edge"]
            if legacy.contains(where:{ defaults.object(forKey:$0) != nil }) {
                let old: Int32 = defaults.integer(forKey:"Handoff.Local") == 1 ? 1 : 2
                return HandoffChannels(mouse:old,keyboard:old)
            }
            return HandoffChannels(mouse:1,keyboard:2)
        }
        nonmutating set {
            guard (1...3).contains(newValue.mouse), (1...3).contains(newValue.keyboard) else { return }
            defaults.set(["mouse":Int(newValue.mouse),"keyboard":Int(newValue.keyboard)],forKey:"Handoff.Channels")
        }
    }
    private func save(_ value:Any, forKey key:String) {
        // Snapshot the initial pair before the first new preference so a
        // fresh installation doesn't turn into a legacy one on next launch.
        if defaults.object(forKey:"Handoff.Channels") == nil {
            let initial = channels
            channels = initial
        }
        defaults.set(value,forKey:key)
    }
    var enabled: Bool {
        get { defaults.bool(forKey:"Handoff.Enabled") }
        nonmutating set { save(newValue,forKey:"Handoff.Enabled") }
    }
    var mouse: HandoffMouse {
        get { defaults.integer(forKey:"Handoff.Mouse") == 3 ? .master3 : .vertical }
        nonmutating set { save(Int(newValue.rawValue),forKey:"Handoff.Mouse") }
    }
    // Preserve the manually chosen sides when a shared map enables or
    // pauses a gesture. Seed each mapped flag from its legacy value once.
    private func direction(_ key:String) -> HandoffEdge {
        let activeKey = mapped() && defaults.object(forKey:key + ".Mapped") != nil ? key + ".Mapped" : key
        return HandoffEdge(rawValue:defaults.integer(forKey:activeKey)) ?? .off
    }
    var edge: HandoffEdge {
        get { direction("Handoff.Edge") }
        nonmutating set { save(newValue.rawValue,forKey:mapped() ? "Handoff.Edge.Mapped" : "Handoff.Edge") }
    }
    var chordEdge: HandoffEdge {
        get { direction("Handoff.ChordEdge") }
        nonmutating set { save(newValue.rawValue,forKey:mapped() ? "Handoff.ChordEdge.Mapped" : "Handoff.ChordEdge") }
    }
    static let delays = [100,180,300,500]
    var delay: Int {
        get {
            let value = defaults.integer(forKey:"Handoff.Delay")
            return Self.delays.contains(value) ? value : 180
        }
        nonmutating set {
            if Self.delays.contains(newValue) { save(newValue,forKey:"Handoff.Delay") }
        }
    }
    // Legacy Hub.TriggerScreens governs the toolbar. Routing channels has
    // its own opt-in restriction so a notch-only toolbar does not exclude
    // an external monitor from the keyboard/mouse edge.
    var triggerScreens: [String:String] {
        get { defaults.dictionary(forKey:"Handoff.TriggerScreens") as? [String:String] ?? [:] }
        nonmutating set { defaults.set(newValue,forKey:"Handoff.TriggerScreens") }
    }
    var allowExchanged: Bool {
        get { defaults.bool(forKey:"Handoff.ControlCommandAlias") }
        nonmutating set { save(newValue,forKey:"Handoff.ControlCommandAlias") }
    }
    var directEnabled: Bool {
        get { defaults.object(forKey:"Handoff.DirectEnabled") as? Bool ?? true }
        nonmutating set { save(newValue,forKey:"Handoff.DirectEnabled") }
    }
    var portable: MIDeskTriggers {
        MIDeskTriggers(edge:Int32(edge.rawValue),chordEdge:Int32(chordEdge.rawValue),
                       direct:directEnabled ? 1 : 0,chordKey:chord.usage,chordMods:chord.modifierCode,
                       directKey:direct.usage,directMods:direct.modifierCode)
    }

    // Apply compatible fields even if one of the two key bindings is native
    // to another OS. Never use an invalid binding to capture ordinary typing.
    func merge(_ state:MIDeskTriggers,toolbar:HubShortcut) -> String {
        guard let basic = HandoffEdge(rawValue:Int(state.edge)),
              let held = HandoffEdge(rawValue:Int(state.chordEdge)),
              (0...1).contains(state.direct) else { return "切换方式无效，已保留本机设置。" }
        let reserved = toolbar.binding
        let nextChord = HandoffBinding(usage:state.chordKey,mods:state.chordMods)
        let nextDirect = HandoffBinding(usage:state.directKey,mods:state.directMods)
        var ignored = false
        if edge != basic { edge = basic }
        if let binding = nextChord, held == .off || binding != reserved {
            if chord != binding { chord = binding }
            if chordEdge != held { chordEdge = held }
        } else {
            ignored = true
            if held == .off && chordEdge != .off { chordEdge = .off }
        }
        if let binding = nextDirect, binding.validDirect,
           state.direct == 0 || (binding != reserved && (chordEdge == .off || binding != chord)) {
            if direct != binding { direct = binding }
            if directEnabled != (state.direct != 0) { directEnabled = state.direct != 0 }
        } else {
            ignored = true
            if state.direct == 0 && directEnabled { directEnabled = false }
        }
        return ignored ? "部分按键不适用或有冲突，已保留本机对应按键。" : ""
    }
    var direct: HandoffBinding {
        get {
            let saved = defaults.dictionary(forKey:"Handoff.Direct") as? [String:Int]
            guard let binding = HandoffBinding(saved:saved), binding.validDirect else { return .defaultDirect }
            return binding
        }
        nonmutating set { if newValue.validDirect { save(newValue.saved,forKey:"Handoff.Direct") } }
    }
    var chord: HandoffBinding {
        get {
            let saved = defaults.dictionary(forKey:"Handoff.Chord") as? [String:Int]
            return HandoffBinding(saved:saved) ?? .defaultChord
        }
        nonmutating set { if newValue.validChord { save(newValue.saved,forKey:"Handoff.Chord") } }
    }
}

// Quartz accessibility uses logical points measured down from the first
// screen, including negative Y for a display stacked above it. At y == top
// macOS may return AXWindow even on an icon. Inspect the centre of the bar.
struct HandoffMenuSpot: Equatable {
    let frame: NSRect
    let bar: CGRect
    let x: CGFloat
    let owner: pid_t

    static func current(_ point:NSPoint, in frame:NSRect) -> Self? {
        let screens = NSScreen.screens
        guard let primary = screens.first, let screen = screens.first(where:{ $0.frame == frame }),
              let owner = NSWorkspace.shared.menuBarOwningApplication?.processIdentifier else { return nil }
        let height = frame.maxY-screen.visibleFrame.maxY
        guard height >= 16, height <= 80 else { return nil } // hidden or transitioning
        let bar = CGRect(x:frame.minX,y:primary.frame.maxY-frame.maxY,width:frame.width,height:height)
        return Self(frame:frame,bar:bar,x:point.x,owner:owner)
    }

    func sameBar(_ other:Self) -> Bool { frame == other.frame && bar == other.bar && owner == other.owner }
    func matches(_ other:Self) -> Bool { sameBar(other) && abs(x-other.x) <= 4 }

    // Require bare menu bar on both sides too. This excludes icon padding
    // and narrow gaps within a cluster. Never infer free space from a
    // missing role, another screen's bar, or a failed accessibility query.
    func blank(hit:(CGPoint) -> CGRect?) -> Bool {
        for offset:CGFloat in [0,-10,10] {
            let point = CGPoint(x:x+offset,y:bar.midY)
            guard let r = hit(point), r.contains(point),
                  abs(r.minX-bar.minX) <= 1, abs(r.minY-bar.minY) <= 1,
                  abs(r.width-bar.width) <= 1, abs(r.height-bar.height) <= 1 else { return false }
        }
        return true
    }

    func menuReason() -> Int32 {
        guard AXIsProcessTrusted() else { return Int32(MI_EDGE_AX) }
        let system = AXUIElementCreateSystemWide()
        AXUIElementSetMessagingTimeout(system,0.08)
        var reason = Int32(MI_EDGE_UNVERIFIED)
        let clear = blank { point in
            var element:AXUIElement?
            guard AXUIElementCopyElementAtPosition(system,Float(point.x),Float(point.y),&element) == .success,
                  let element else { return nil }
            AXUIElementSetMessagingTimeout(element,0.08)
            let names = [kAXRoleAttribute,kAXPositionAttribute,kAXSizeAttribute] as CFArray
            var attrs:CFArray?
            guard AXUIElementCopyMultipleAttributeValues(element,names,[],&attrs) == .success,
                  let values = attrs as? [AnyObject], values.count == 3,
                  let role = values[0] as? String else { return nil }
            guard role == kAXMenuBarRole else { reason = Int32(MI_EDGE_MENU); return nil }
            var origin = CGPoint.zero, size = CGSize.zero
            let p = values[1], s = values[2]
            guard CFGetTypeID(p) == AXValueGetTypeID(), CFGetTypeID(s) == AXValueGetTypeID(),
                  AXValueGetValue(p as! AXValue,.cgPoint,&origin),
                  AXValueGetValue(s as! AXValue,.cgSize,&size) else { return nil }
            let reported = CGRect(origin:origin,size:size)
            if !reported.contains(point) { reason = Int32(MI_EDGE_INACTIVE) }
            return reported
        }
        return clear ? 0 : reason
    }
}

// Reply on both acceptance and rejection. A cancelled gesture should
// not tie up the HID queue for the full timeout. One completion per call.
private final class HandoffCheckReply {
    let deadline = DispatchTime.now() + .milliseconds(160)
    private let done = DispatchSemaphore(value:0)
    private var allowed = false
    func finish(_ accepted:Bool) {
        allowed = accepted && DispatchTime.now() < deadline
        done.signal()
    }
    func wait() -> Bool { done.wait(timeout:deadline) == .success && allowed }
}

// One visit per approach. No interprocess queries on the animation thread
// or while parked away from an armed, eligible top edge. A late result can
// only affect the visit that started it, never a later gesture.
final class HandoffTopVisit {
    enum State { case checking, restart, blocked, clear }
    private static let reader = DispatchQueue(label:"OrbitHub.menuHit",qos:.userInitiated)
    private(set) var spot: HandoffMenuSpot
    var validate: (() -> HandoffMenuSpot?)?
    private var updated: TimeInterval?
    private var retryAt:TimeInterval?
    private var retries = 0
    private var state = State.checking
    private(set) var reason = Int32(MI_EDGE_UNVERIFIED)
    var rejection: Int32? { state == .blocked ? reason : nil }

    init(_ spot:HandoffMenuSpot) { self.spot = spot }

    // While the active screen changes, macOS can briefly return the other
    // screen's AXMenuBar. Retry within the dwell, never accept that frame.
    // An actual menu item, a permission failure or a timeout stops at once.
    func received(_ result:Int32, started:TimeInterval, completed:TimeInterval) {
        guard state == .checking else { return }
        updated = completed
        retryAt = nil
        reason = result == 0 ? Int32(MI_EDGE_UNVERIFIED) : result
        guard completed-started <= 0.16 else { state = .blocked; return }
        if result == MI_EDGE_INACTIVE && retries < 2 {
            retries += 1
            retryAt = completed + 0.035
            return
        }
        state = result == 0 ? .clear : .blocked
    }

    func check(_ current:HandoffMenuSpot, at time:TimeInterval, allowDrift:Bool = false) -> State {
        let moved = !spot.matches(current)
        guard state != .blocked, !moved || (allowDrift && spot.sameBar(current)) else {
            state = .blocked
            return state
        }
        if let retryAt {
            guard time >= retryAt else { return .checking }
            self.retryAt = nil
        } else if let updated {
            if state == .checking {
                if time-updated > 0.16 { state = .blocked }
                return state
            }
            if !moved && time-updated < 0.08 { return state }
        }
        // A diagonal push may slide along open space. Only a confirmed
        // blank may start a fresh dwell without retreating into the screen.
        if moved { spot = current }
        updated = time
        state = .checking
        Self.reader.async { [weak self] in
            guard self != nil else { return }
            let reason = current.menuReason()
            DispatchQueue.main.async { [weak self] in
                self?.received(reason,started:time,completed:ProcessInfo.processInfo.systemUptime)
            }
        }
        return moved ? .restart : state
    }

    // Called on the HID worker after device wake-up. Bound the wait even
    // if another app's accessibility server or our main loop stops replying.
    func confirm() -> Bool {
        let reply = HandoffCheckReply()
        DispatchQueue.main.async { [weak self] in
            guard DispatchTime.now() < reply.deadline, let current = self?.validate?() else {
                reply.finish(false)
                return
            }
            Self.reader.async { [weak self] in
                guard DispatchTime.now() < reply.deadline else { reply.finish(false); return }
                let reason = current.menuReason()
                DispatchQueue.main.async { [weak self] in
                    guard let self, DispatchTime.now() < reply.deadline else { reply.finish(false); return }
                    if reason != 0 { self.reason = reason; self.state = .blocked }
                    guard self.state != .blocked, let final = self.validate?() else { reply.finish(false); return }
                    reply.finish(final.sameBar(current) && abs(final.x-current.x) <= 1)
                }
            }
        }
        return reply.wait()
    }
}

// The HID worker may spend time waking a device. Every edge must still
// be valid before the first write. Top uses the extra menu-bar check.
private final class HandoffConfirmation {
    let visit:HandoffTopVisit?
    let check:() -> Bool
    init(visit:HandoffTopVisit?, check:@escaping () -> Bool) {
        self.visit = visit
        self.check = check
    }
    func confirm() -> Bool {
        if let visit { return visit.confirm() }
        let reply = HandoffCheckReply()
        DispatchQueue.main.async { [weak self] in
            reply.finish(DispatchTime.now() < reply.deadline && self?.check() == true)
        }
        return reply.wait()
    }
}

// A pointer already parked at the edge on wake, arrival or activation
// cannot trigger a switch. First move back inside the selected desktop.
struct HandoffGate {
    static let dwell: TimeInterval = 0.180
    static let heldDwell = TimeInterval(MI_EDGE_HELD_MS)/1000
    private(set) var armed = false
    private(set) var since: TimeInterval?
    private(set) var canPrepare = false
    var dwelling: Bool { since != nil }
    private(set) var destination: HandoffDestination?
    private var lastSample: TimeInterval?
    private var frame: NSRect?
    private var side: HandoffEdge = .off
    private var approach: (NSPoint,TimeInterval)?

    static func outer(_ edge:HandoffEdge, screens:[HubTriggerScreen]) -> [HubTriggerScreen] {
        guard edge != .off, let extreme = screens.map({ edge.limit($0.anchor.frame) }).max() else { return [] }
        return screens.filter { edge.limit($0.anchor.frame) == extreme }
    }

    static func screen(_ p:NSPoint, screens:[HubTriggerScreen]) -> HubTriggerScreen? {
        // NSEvent returns coordinates in logical points, including maxY
        // and, on scaled displays, fractional values at the last pixel.
        return screens.first { $0.anchor.frame.contains(p) } ?? screens.first {
            let f = $0.anchor.frame.insetBy(dx:-0.5,dy:-0.5)
            return (f.minX...f.maxX).contains(p.x) && (f.minY...f.maxY).contains(p.y)
        }
    }
    static func eligibleFrame(_ p:NSPoint, edge:HandoffEdge, screens:[HubTriggerScreen],
                              selected:[String:String], excluded:CGDirectDisplayID?, mapped:Bool = false) -> NSRect? {
        guard edge != .off, let current = screen(p,screens:screens), current.matches(selected,mode:.automatic),
              excluded == nil || current.id != excluded else { return nil }
        let r = current.anchor.frame
        let limit = edge.limit(r)
        // A manual edge uses the whole desktop's extreme. In map mode only
        // another display in the pointer's path blocks that part of the edge.
        // Include unselected local displays so a seam can never hand off.
        let blocked = screens.contains { other in
            let f = other.anchor.frame
            guard edge.limit(f) > limit else { return false }
            guard mapped else { return true }
            if edge == .left || edge == .right { return p.y >= f.minY && p.y < f.maxY }
            return p.x >= f.minX && p.x < f.maxX
        }
        return blocked ? nil : r
    }

    // Normalize a fractional outermost coordinate onto the last logical
    // pixel inside the display before converting AppKit's upward Y axis.
    static func desktopPoint(_ point:NSPoint, in frame:NSRect) -> (x:Int32,y:Int32) {
        let x = max(frame.minX,min(floor(point.x),frame.maxX-1))
        let y = max(-frame.maxY,min(floor(-point.y),-frame.minY-1))
        return (Int32(x),Int32(y))
    }
    static func touching(_ p:NSPoint, edge:HandoffEdge, frame:NSRect) -> Bool {
        guard (-0.5...1).contains(edge.distance(p,in:frame)) else { return false }
        let margin = CGFloat(MI_EDGE_CORNER_SIZE)
        if edge == .left || edge == .right {
            return p.y >= frame.minY+margin && p.y <= frame.maxY-margin
        }
        return p.x >= frame.minX+margin && p.x <= frame.maxX-margin
    }

    mutating func sample(_ p:NSPoint, at now:TimeInterval, edge:HandoffEdge,
                         screens:[HubTriggerScreen], selected:[String:String],
                         excluded:CGDirectDisplayID?, dwell:TimeInterval = HandoffGate.dwell,
                         mapped:Bool = false, resolve: (NSRect) -> HandoffDestination? = { _ in nil },
                         topCheck: (NSRect) -> HandoffTopVisit.State = { _ in .clear },
                         busy: @autoclosure () -> Bool) -> Bool {
        canPrepare = false
        if let lastSample, now < lastSample || now-lastSample > TimeInterval(MI_EDGE_GAP_MS)/1000 { self = HandoffGate() }
        guard let r = Self.eligibleFrame(p,edge:edge,screens:screens,selected:selected,excluded:excluded,mapped:mapped)
        else {
            self = HandoffGate()
            // A quick flick can cross the entire upper display in one poll.
            // Count a real sample on another desktop as an approach, never
            // an initial parked pointer or one previously in a forbidden zone.
            if let other = screens.first(where:{ $0.anchor.frame.contains(p) }),
               other.matches(selected,mode:.automatic), other.id == nil || other.id != excluded,
               screens.contains(where:{ edge.limit($0.anchor.frame) > edge.limit(other.anchor.frame) }) {
                side = edge
                approach = (p,now)
            }
            return false
        }
        if frame != r || side != edge {
            // A mapped, exposed ledge is eligible in its own right. Carry
            // its approach only to a display farther out, never sideways.
            let advancing = frame.map { mapped && edge.limit($0) < edge.limit(r) } ?? true
            let prior = side == edge && advancing ? approach : nil
            self = HandoffGate()
            frame = r
            side = edge
            if let (point,time) = prior, now > time, now-time < 0.15, edge.distance(point,in:r) >= CGFloat(MI_EDGE_ARM) {
                armed = true
            }
        }
        lastSample = now
        let distance = edge.distance(p,in:r)
        // Only the immediately preceding interior sample may bridge a
        // one-poll jump. Hovering or dwelling at this edge cancels it.
        approach = mapped && distance >= CGFloat(MI_EDGE_ARM) && r.contains(p) ? (p,now) : nil
        if distance >= CGFloat(MI_EDGE_ARM) { armed = true; since = nil; return false }
        guard distance <= 1 else { since = nil; return false }
        guard armed, Self.touching(p,edge:edge,frame:r), !busy() else { self = HandoffGate(); return false }
        let protection = edge == .top ? topCheck(r) : .clear
        guard protection != .blocked else { self = HandoffGate(); return false }
        // Drifting from B's part of a shared edge onto C's starts a fresh
        // dwell. The same applies to a model/channel edit from another host.
        let current = resolve(r)
        guard let began = since, current == destination, protection != .restart else {
            destination = current
            since = now
            return false
        }
        // Ignore stale samples after a stalled run loop or desktop change.
        guard now-began < 0.75 else { self = HandoffGate(); return false }
        guard protection == .clear else { return false }
        if now-began < dwell {
            let early = mi_edge_prepare_ms(Int32((dwell*1000).rounded()))
            canPrepare = (current?.slot ?? -1) >= 0 && now-began >= Double(early)/1000
            return false
        }
        self = HandoffGate()
        destination = current
        return true
    }
}

// Snapshot the complete hardware route, not just a letter. A remote change
// while the user holds a key must never switch a newly assigned channel.
struct HandoffDestination: Equatable, Codable {
    let slot, mouse, keyboard, ml, kl, mt, kt: Int32
    init(_ value:MIDeskRoute) {
        slot = value.slot
        mouse = value.mouse
        keyboard = value.keyboard
        ml = value.ml
        kl = value.kl
        mt = value.mt
        kt = value.kt
    }
}

// A preparation belongs to exactly one uninterrupted automatic dwell.
// The serial HID queue can discover devices early, but cannot issue either
// ChangeHost until the normal gate has finished AND the final guard passes.
// No device handles, channel numbers or approval survive a new gesture.
final class HandoffPreparation {
    let side:HandoffEdge
    let began:TimeInterval
    let target:HandoffDestination
    let pointer:MIHandoffPointer
    private let condition = NSCondition()
    private var decided = false
    private var validation:(() -> Bool)?
    // Only the serial HID queue reads or writes the result.
    private(set) var result = MIHandoffResult(code:Int32(MI_HANDOFF_CANCELLED),mouse_host:0,keyboard_host:0)

    init(side:HandoffEdge, began:TimeInterval, target:HandoffDestination, pointer:MIHandoffPointer) {
        self.side = side
        self.began = began
        self.target = target
        self.pointer = pointer
    }
    func matches(_ side:HandoffEdge, _ route:HandoffDestination, _ source:MIHandoffPointer) -> Bool {
        self.side == side && target == route && pointer.product == source.product && pointer.location == source.location
    }
    func resolve(_ check:(() -> Bool)?) {
        condition.lock()
        defer { condition.unlock() }
        guard !decided else { return }
        decided = true
        validation = check
        condition.signal()
    }
    func confirm() -> Bool {
        let deadline = Date(timeIntervalSinceNow:0.45)
        condition.lock()
        while !decided {
            if !condition.wait(until:deadline) { decided = true; break }
        }
        let check = validation
        validation = nil
        condition.unlock()
        return check?() == true
    }
    #if !HUB_PREVIEW
    func discover() {
        condition.lock()
        let cancelled = decided && validation == nil
        condition.unlock()
        if cancelled { return }
        let r = target
        let operation = r.keyboard == MI_K380 ? MI_HANDOFF_SEND_WITH_FALLBACK : MI_HANDOFF_SEND
        result = withUnsafePointer(to:pointer) { source in
            mi_handoff_route_guarded(r.ml,r.kl,r.mt,r.kt,r.mouse,r.keyboard,Int32(operation),source,{ context in
                guard let context else { return 0 }
                return Unmanaged<HandoffPreparation>.fromOpaque(context).takeUnretainedValue().confirm() ? 1 : 0
            },Unmanaged.passUnretained(self).toOpaque())
        }
    }
    #endif
}

// System Settings can quit and reopen us without keeping any launch flags.
// Remember only a recent failed Detect, never an input event or a send command.
struct HandoffProbeRetry {
    private struct Ticket: Codable {
        let route: HandoffDestination
        let created: Date
    }
    private let key = "OrbitHub.Handoff.pendingDetection"
    let defaults: UserDefaults

    func record(_ route: HandoffDestination, at time: Date = Date()) {
        let ticket = Ticket(route:route,created:time)
        defaults.set(try? PropertyListEncoder().encode(ticket),forKey:key)
    }

    func clear() {
        if defaults.object(forKey:key) != nil { defaults.removeObject(forKey:key) }
    }

    func matches(_ route: HandoffDestination, at time: Date = Date()) -> Bool {
        guard let data = defaults.data(forKey:key) else { return false }
        guard let ticket = try? PropertyListDecoder().decode(Ticket.self,from:data),
              (0.0..<300.0).contains(time.timeIntervalSince(ticket.created)),
              ticket.route == route, route.slot >= 0 else {
            clear()
            return false
        }
        return true
    }

    func take(_ route: HandoffDestination, granted: Bool, at time: Date = Date()) -> Bool {
        guard matches(route,at:time), granted else { return false }
        clear()
        return true
    }
}

// A direct mouse button is a click, while a held edge binding may move
// along the same outer edge. Both cancel on an unrelated button/modifier.
struct HandoffRelease {
    enum State { case waiting, cancelled, ready }
    let binding: HandoffBinding
    let began: TimeInterval
    var click: NSPoint?
    var edgeFrame: NSRect?
    var side: HandoffEdge = .off
    var target: HandoffDestination?


    func state(at now:TimeInterval, point:NSPoint, buttons:Int, modifiers:NSEvent.ModifierFlags,
               mainKeyDown:Bool, atEdge:Bool, newKeyPress:Bool = false) -> State {
        guard !newKeyPress, now >= began, now-began < TimeInterval(MI_EDGE_RELEASE_MS)/1000, edgeFrame == nil || atEdge,
              buttons & ~binding.buttonMask == 0, modifiers.isSubset(of:binding.modifiers)
        else { return .cancelled }
        if let click, hypot(point.x-click.x,point.y-click.y) > 10 { return .cancelled }
        return buttons == 0 && modifiers.isEmpty && !mainKeyDown ? .ready : .waiting
    }
}

// Resolve the three routes once per settings change. A conflict disables
// only the affected route, without silently changing the saved bindings.
struct HandoffPlan {
    var edge: HandoffEdge = .off
    var chordEdge: HandoffEdge = .off
    var unavailableEdge: HandoffEdge = .off
    var unavailableReason: Int32 = 0
    var delay = HandoffGate.dwell
    var chord = HandoffBinding.defaultChord
    var direct: HandoffBinding?
    var extraDirect: HandoffBinding?
    var extraChord: HandoffBinding?
    var warnings = [String]()

    init() {}
    init(_ options:HandoffOptions, toolbar:HubShortcut, canCheckKey:Bool) {
        guard options.enabled else { return }
        edge = options.edge
        chordEdge = options.chordEdge
        chord = options.chord
        delay = Double(options.delay)/1000
        let reserved = toolbar.binding
        if chordEdge != .off {
            if chord == reserved {
                unavailableEdge = chordEdge
                unavailableReason = Int32(MI_EDGE_KEY_CONFLICT)
                chordEdge = .off
                warnings.append("触边按键与工具台快捷键相同。")
            } else if chord.key != nil && !canCheckKey {
                unavailableEdge = chordEdge
                unavailableReason = Int32(MI_EDGE_INPUT)
                chordEdge = .off
                warnings.append("按键触边暂不可用，请在「权限检查」中核对输入监控。")
            }
        }
        if options.allowExchanged && chordEdge != .off, let extra = chord.exchanged {
            if extra == reserved || (options.directEnabled && extra == options.direct) {
                warnings.append("互换后的触边按键冲突，已保留原按键。")
            } else { extraChord = extra }
        }
        guard options.directEnabled else { return }
        if options.direct == reserved {
            warnings.append("直接快捷键与工具台快捷键相同。")
        } else if options.chordEdge != .off, options.direct == chord {
            warnings.append("触边和直接快捷键相同，请更改其中一个。")
        } else {
            direct = options.direct
            if options.allowExchanged, let extra = options.direct.exchanged {
                if extra == reserved || (chordEdge != .off && extra == chord) {
                    warnings.append("互换后的切换快捷键冲突，已保留原按键。")
                } else { extraDirect = extra }
            }
        }
    }
}

final class HubHandoff {
    let options = HandoffOptions()
    var panelBusy: () -> Bool = { false }
    var toolbarContains: (NSPoint) -> Bool = { _ in false }
    private var topVisit: HandoffTopVisit?
    private var topFailure:Int32 = 0
    private var cancellation = Int32(MI_EDGE_CANCELLED)
    private var feedback = Array(repeating:MIEdgeFeedback(),count:HandoffEdge.allCases.count)
    private var feedbackFrame:NSRect?
    var onChange: (() -> Void)?
    var recording = false {
        didSet { if oldValue != recording { configure() } }
    }
    private let shortcut = HubHotKey()
    private let alternate = HubHotKey()
    private let io = DispatchQueue(label:"OrbitHub.handoff",qos:.userInitiated)
    private var running = false
    private var toolbar: HubShortcut = .off
    private var plan = HandoffPlan()
    private var inputAccess: Bool?
    private var probeRetry: HandoffProbeRetry { HandoffProbeRetry(defaults:options.defaults) }
    private var awaitingProbe = false

    // Run after applying the shared profile. A launch flag cannot schedule a scan.
    func restorePendingProbe() -> Bool {
        awaitingProbe = probeRetry.matches(HandoffDestination(mi_desk_probe_route()))
        return awaitingProbe
    }
    private func cancelPendingProbe() {
        if awaitingProbe { probeRetry.clear(); awaitingProbe = false }
    }
    private var screenList = [HubTriggerScreen]()
    private var selection = [String:String]()
    private var gates = Array(repeating:HandoffGate(),count:HandoffEdge.allCases.count)
    private var chordGates = Array(repeating:HandoffGate(),count:HandoffEdge.allCases.count)
    private var mapped = false
    private var timer: Timer?
    private var pending: HandoffRelease?
    private var preparation:HandoffPreparation?
    private func cancelPreparation() {
        preparation?.resolve(nil)
        preparation = nil
    }
    private var previousButtons: Int?
    private var edgePointer = MIHandoffPointer()
    private var nextSwitch: TimeInterval = 0
    private(set) var busy = false
    private static let unchecked = "仅检测本机键鼠和通道，不会切换。"
    private var probed: HandoffDestination?
    private(set) var status = "仅检测本机键鼠和通道，不会切换。"
    var conflict: Bool { !plan.warnings.isEmpty }
    var conflictText: String? { conflict ? plan.warnings.joined() : nil }
    private var now: TimeInterval { ProcessInfo.processInfo.systemUptime }

    func start() {
        running = true
        shortcut.action = { [weak self] in self?.shortcutReleased(alias:false) }
        alternate.action = { [weak self] in self?.shortcutReleased(alias:true) }
        configure()
    }
    func stop() {
        running = false
        watchKeyboard()
        awaitingProbe = false
        watchPointer(false)
        shortcut.stop()
        alternate.stop()
        resetTimer()
    }
    func reserveToolbar(_ value:HubShortcut) {
        guard toolbar != value else { return }
        toolbar = value
        configure()
    }
    // Key-state polling and vendor HID access are different capabilities.
    // Only retry an explicit read-only probe, once, on the original route.
    // A failed ChangeHost must never be replayed on a privacy notification.
    func refreshInputAccess(_ checked: Permissions.InputAccess? = nil) {
        guard running, !recording, usesEdges || inputAccess != nil || awaitingProbe else { return }
        if usesEdges { onChange?() } // refresh the optional top-edge permission hint on return
        let access = checked ?? Permissions.inputAccess
        watchPointer(usesEdges && access.policy == .granted)
        if let previous = inputAccess, previous != access.canListen {
            configure(inputAvailable: access.canListen)
        }
        if !busy, awaitingProbe, access.policy == .granted {
            let route = HandoffDestination(mi_desk_probe_route())
            awaitingProbe = false
            if probeRetry.take(route,granted:true) {
                run(test:true,expected:route)
            }
        }
    }
    func configure(inputAvailable: Bool? = nil) {
        guard running else { return }
        shortcut.stop()
        alternate.stop()
        if !busy { status = Self.unchecked; probed = nil }
        plan = HandoffPlan()
        inputAccess = nil
        #if !HUB_PREVIEW
        if options.enabled && !recording {
            // A status check never opens the system permission prompt.
            if options.chordEdge != .off && options.chord.key != nil {
                inputAccess = inputAvailable ?? Permissions.inputAccess.canListen
            }
            plan = HandoffPlan(options,toolbar:toolbar,canCheckKey:inputAccess ?? true)
            if let binding = plan.direct, binding.key != nil {
                shortcut.applyHandoff(binding)
                if !shortcut.registered { plan.warnings.append("直接快捷键被占用，请换一组按键。") }
                if let extra = plan.extraDirect {
                    alternate.applyHandoff(extra,identity:3)
                    if !alternate.registered { plan.warnings.append("互换后的快捷键被占用，原快捷键不受影响。") }
                }
            }
        }
        #endif
        watchPointer(usesEdges && Permissions.inputAccess.policy == .granted)
        watchKeyboard()
        resetTimer()
        onChange?()
    }
    private var usesEdges: Bool { plan.edge != .off || plan.chordEdge != .off || plan.unavailableEdge != .off }
    private func watchKeyboard() {
        #if !HUB_PREVIEW
        if running && options.enabled && !busy { mi_desk_k380_watch(mi_handoff_k380_presence) }
        else { mi_desk_k380_watch(nil) }
        #endif
    }

    private func watchPointer(_ enabled: Bool) {
        #if !HUB_PREVIEW
        mi_handoff_watch_motion(enabled ? 1 : 0)
        #endif
    }
    func updateScreens(_ screens:[HubTriggerScreen], selected:[String:String]) {
        screenList = screens
        selection = selected
        resetTimer()
    }

    func invalidateGesture() {
        resetGestures()
        if awaitingProbe { _ = restorePendingProbe() }
        if let probed, probed != HandoffDestination(mi_desk_probe_route()) {
            self.probed = nil
            status = Self.unchecked
        }
    }
    private func resetGestures() {
        cancelPreparation()
        for i in gates.indices {
            gates[i] = HandoffGate()
            chordGates[i] = HandoffGate()
        }
        pending = nil
        topVisit = nil
        previousButtons = nil
    }
    private func observeLayout(_ current:Bool) {
        guard mapped != current else { return }
        feedbackFrame = nil
        mapped = current
        resetGestures()
    }
    private var needsPolling: Bool {
        plan.direct?.button != nil || (!screenList.isEmpty && usesEdges)
    }
    private func resetTimer() {
        feedbackFrame = nil
        timer?.invalidate()
        timer = nil
        resetGestures()
        if running && needsPolling { startTimer() }
    }
    private func startTimer() {
        guard timer == nil else { return }
        // Key-only configurations stay idle until Carbon signals release.
        let interval = plan.direct?.button != nil ? 0.012 : (plan.chordEdge != .off ? 0.015 : 0.020)
        let pulse = Timer(timeInterval:interval,repeats:true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            self.check()
            if self.pending == nil && !self.needsPolling { self.resetTimer() }
        }
        pulse.tolerance = 0.002
        timer = pulse
        RunLoop.main.add(pulse,forMode:.common)
    }

    // These are elapsed durations sampled at different instants. When
    // both counters share a baseline, the second read is slightly larger.
    // Read release first so that sampling latency cannot invent a held key.
    static func typing(since read:(CGEventType) -> TimeInterval) -> Bool {
        let up = read(.keyUp)
        let down = read(.keyDown)
        return down < HandoffGate.dwell || down < up
    }
    private var typing: Bool {
        // Timing only. We never install a keyboard tap or enumerate keys.
        Self.typing { CGEventSource.secondsSinceLastEventType(.combinedSessionState,eventType:$0) }
    }
    private func chordKeyDown() -> Bool {
        // Read only the configured key, at the outer edge or while waiting
        // for that same key to be released.
        guard let key = plan.chord.key else { return false }
        return CGEventSource.keyState(.combinedSessionState,key:key)
    }
    private func chordHeld(_ buttons:Int, _ modifiers:NSEvent.ModifierFlags) -> Bool {
        guard buttons == plan.chord.buttonMask,
              modifiers == plan.chord.modifiers || modifiers == plan.extraChord?.modifiers else { return false }
        return plan.chord.key == nil ? !typing : chordKeyDown()
    }

    private func topCheck(_ point:NSPoint, in frame:NSRect, at time:TimeInterval,
                          allowDrift:Bool = false) -> HandoffTopVisit.State {
        guard !toolbarContains(point) else { topFailure = Int32(MI_EDGE_QUIET); return .blocked }
        guard let spot = HandoffMenuSpot.current(point,in:frame) else {
            topFailure = Int32(MI_EDGE_UNVERIFIED)
            return .blocked
        }
        let visit = topVisit ?? HandoffTopVisit(spot)
        topVisit = visit
        let state = visit.check(spot,at:time,allowDrift:allowDrift)
        if state == .blocked { topFailure = visit.reason }
        return state
    }

    private func validEdge(_ side:HandoffEdge, frame:NSRect, target:HandoffDestination,
                           pointer:MIHandoffPointer, since start:TimeInterval) -> Bool {
        let point = NSEvent.mouseLocation
        let elapsed = now-start
        guard running, !recording, options.enabled, NSApp.modalWindow == nil else { return false }
        guard !panelBusy(), !toolbarContains(point), NSEvent.pressedMouseButtons == 0 else {
            cancellation = Int32(MI_EDGE_QUIET)
            return false
        }
        guard NSEvent.modifierFlags.intersection(HandoffBinding.supported.union(.function)).isEmpty else {
            cancellation = Int32(MI_EDGE_MODIFIERS)
            return false
        }
        let latest = mi_handoff_pointer()
        if latest.product != 0 && Self.changedPointer(pointer,latest) {
            cancellation = Int32(MI_EDGE_POINTER)
            return false
        }
        guard HandoffGate.touching(point,edge:side,frame:frame),
              HandoffGate.eligibleFrame(point,edge:side,screens:screenList,
                  selected:selection,excluded:nil,mapped:mapped) == frame else { return false }
        guard HandoffDestination(route(side:side,point:point)) == target else {
            cancellation = Int32(MI_EDGE_CHANGED)
            return false
        }
        for type:CGEventType in [.leftMouseDown,.rightMouseDown,.otherMouseDown,.keyDown] {
            if CGEventSource.secondsSinceLastEventType(.combinedSessionState,eventType:type) < elapsed {
                cancellation = Int32(type == .keyDown ? MI_EDGE_TYPING : MI_EDGE_QUIET)
                return false
            }
        }
        return true
    }

    // Another mouse cannot finish a dwell or release a gesture started
    // with the first one. A direct shortcut has no pointing-device constraint.
    static func changedPointer(_ old: MIHandoffPointer, _ new: MIHandoffPointer) -> Bool {
        old.product != 0 && (old.product != new.product || old.location != new.location)
    }

    private func explain(_ reason:Int32, at point:NSPoint) {
        guard reason > MI_EDGE_QUIET else { return }
        ClipboardHUD.shared.showHandoff(String(cString:mi_edge_text(reason)),warning:true,at:point)
    }

    // Diagnose the same samples as the sending gates. Retain the first
    // rejection while the pointer rests on the edge, not the pointer path.
    private func edgeFeedback(_ p:NSPoint, at time:TimeInterval, busyReason:Int32 = 0) {
        guard usesEdges, let screen = HandoffGate.screen(p,screens:screenList) else { feedbackFrame = nil; return }
        let r = screen.anchor.frame
        if feedbackFrame != r {
            feedbackFrame = r
            feedback = Array(repeating:MIEdgeFeedback(),count:feedback.count)
        }
        for side in HandoffEdge.allCases where side != .off {
            let auto = plan.edge == side || (mapped && plan.edge != .off)
            let chord = plan.chordEdge == side || (mapped && plan.chordEdge != .off)
            let disabled = plan.unavailableEdge == side || (mapped && plan.unavailableEdge != .off)
            guard auto || chord || disabled else { continue }
            let i = side.rawValue
            let distance = side.distance(p,in:r)
            var reason = Int32(0)
            if distance <= 1 && feedback[i].armed != 0 {
                let flags = NSEvent.modifierFlags
                let buttons = NSEvent.pressedMouseButtons
                let mods = flags.intersection(HandoffBinding.supported)
                let held = chord && chordHeld(buttons,mods)
                if (side == .top && toolbarContains(p)) || (buttons != 0 && !held) {
                    reason = Int32(MI_EDGE_QUIET)
                } else if !screen.matches(selection,mode:.automatic) {
                    reason = Int32(MI_EDGE_NOT_SELECTED)
                } else if HandoffGate.eligibleFrame(p,edge:side,screens:screenList,
                                    selected:selection,excluded:nil,mapped:mapped) == nil {
                    reason = Int32(MI_EDGE_SEAM)
                }
                let busy = !auto && disabled ? plan.unavailableReason : busyReason
                let other = !mods.isEmpty || flags.contains(.function) || (chord && chordKeyDown())
                reason = mi_edge_reason(reason,HandoffGate.touching(p,edge:side,frame:r) ? 0 : 1,busy,
                                        auto ? 1 : 0,held ? 1 : 0,other ? 1 : 0,!held && typing ? 1 : 0,1)
                if reason == 0 {
                    if side == .top && topFailure != 0 { reason = topFailure }
                    else if !gates[i].armed && !chordGates[i].armed { reason = Int32(MI_EDGE_REARM) }
                }
            } else if feedback[i].touching != 0 && NSEvent.pressedMouseButtons != 0 {
                reason = Int32(MI_EDGE_QUIET)
            }
            let delay = Int32((auto ? plan.delay : HandoffGate.heldDwell)*1000)
            let notice = mi_edge_feedback(&feedback[i],UInt64(time*1000),Int32(ceil(distance)),reason,delay)
            if notice != 0 { explain(notice,at:p); return }
        }
    }

    private func check() {
        let time = now
        topFailure = 0
        if busy {
            if usesEdges && !panelBusy() { edgeFeedback(NSEvent.mouseLocation,at:time,busyReason:Int32(MI_EDGE_BUSY)) }
            if let visit = topVisit {
                guard let current = visit.validate?(), visit.check(current,at:time) != .blocked else {
                    topVisit = nil
                    return
                }
            }
            return
        }
        defer {
            if let job = preparation, pending != nil || gates[job.side.rawValue].since != job.began {
                cancelPreparation()
            }
            let top = HandoffEdge.top.rawValue
            if !busy && pending?.side != .top && !gates[top].dwelling && !chordGates[top].dwelling {
                topVisit = nil
            }
        }
        guard running, !recording, NSApp.modalWindow == nil else {
            feedbackFrame = nil
            resetGestures()
            return
        }
        if time < nextSwitch {
            if usesEdges && !panelBusy() { edgeFeedback(NSEvent.mouseLocation,at:time,busyReason:Int32(MI_EDGE_COOLDOWN)) }
            resetGestures()
            return
        }
        observeLayout(mi_desk_layout() != 0)
        if usesEdges {
            let source = mi_handoff_pointer()
            let changed = Self.changedPointer(edgePointer,source)
            edgePointer = source
            if changed && (pending?.edgeFrame != nil || (pending == nil &&
                (gates.contains { $0.dwelling } || chordGates.contains { $0.dwelling }))) {
                let point = NSEvent.mouseLocation
                if !panelBusy() && !toolbarContains(point) && NSEvent.pressedMouseButtons == 0 {
                    explain(Int32(MI_EDGE_POINTER),at:point)
                }
                feedbackFrame = nil
                resetGestures()
                return
            }
        }
        let point = NSEvent.mouseLocation
        let buttons = NSEvent.pressedMouseButtons
        let rawFlags = NSEvent.modifierFlags
        let modifiers = rawFlags.intersection(HandoffBinding.supported)
        let pressed = previousButtons == 0 && buttons != 0
        previousButtons = buttons
        if let pending {
            let onEdge = pending.edgeFrame != nil
            let atEdge = pending.edgeFrame.map { frame in
                !panelBusy() &&
                    HandoffGate.eligibleFrame(point,edge:pending.side,screens:screenList,
                                              selected:selection,excluded:nil,mapped:mapped) == frame &&
                    HandoffGate.touching(point,edge:pending.side,frame:frame) &&
                    (pending.side != .top || topCheck(point,in:frame,at:time) != .blocked)
            } ?? false
            let lastDown = CGEventSource.secondsSinceLastEventType(.combinedSessionState,eventType:.keyDown)
            let state = pending.state(at:time,point:point,buttons:buttons,modifiers:modifiers,
                                      mainKeyDown:onEdge && chordKeyDown(),atEdge:atEdge,
                                      newKeyPress:lastDown < time-pending.began)
            if state == .waiting { return }
            guard state == .ready else {
                if onEdge && buttons == 0 && !toolbarContains(point) && !panelBusy() {
                    explain(topFailure != 0 ? topFailure : Int32(MI_EDGE_RELEASE),at:point)
                }
                resetGestures()
                return
            }
            // A click or modifier-only chord followed by typing is not a switch.
            if pending.binding.key == nil && typing {
                if onEdge { explain(Int32(MI_EDGE_TYPING),at:point) }
                resetGestures()
                return
            }
            run(test:false,side:pending.side,point:point,expected:pending.target)
            return
        }
        let click = modifiers == plan.direct?.modifiers ? plan.direct : plan.extraDirect
        if pressed, !rawFlags.contains(.function), let binding = click, binding.buttonMask == buttons,
           binding.modifiers == modifiers, !typing {
            pending = HandoffRelease(binding:binding,began:time,click:point,
                                     target:HandoffDestination(mi_desk_route(0,0,0)))
            return
        }
        guard usesEdges else { return }
        guard !panelBusy() else { feedbackFrame = nil; resetGestures(); return }
        // Each side keeps its own re-entry gate. Selecting the nearest side
        // would lose the arming sample when approaching from the centre.
        for side in HandoffEdge.allCases where side != .off {
            let index = side.rawValue
            let resolve: (NSRect) -> HandoffDestination? = { frame in
                let p = HandoffGate.desktopPoint(point,in:frame)
                return HandoffDestination(mi_desk_route(Int32(side.rawValue),p.x,p.y))
            }
            let protect = { (frame:NSRect) in self.topCheck(point,in:frame,at:time,allowDrift:true) }
            if plan.chordEdge != .off && (mapped || side == plan.chordEdge),
               chordGates[index].sample(point,at:time,edge:side,screens:screenList,selected:selection,
                   excluded:nil,dwell:HandoffGate.heldDwell,mapped:mapped,resolve:resolve,topCheck:protect,
                   busy:(plan.chord.key == nil && rawFlags.contains(.function)) ||
                       !chordHeld(buttons,modifiers)) {
                guard let frame = HandoffGate.eligibleFrame(point,edge:side,screens:screenList,
                                                            selected:selection,excluded:nil,mapped:mapped) else { return }
                guard let destination = chordGates[index].destination, destination.slot >= 0 else { resetGestures(); missingTarget(side); return }
                let held = plan.extraChord.flatMap { $0.modifiers == modifiers ? $0 : nil } ?? plan.chord
                feedbackFrame = nil
                pending = HandoffRelease(binding:held,began:time,edgeFrame:frame,side:side,target:destination)
                return
            }
            if plan.edge != .off && (mapped || side == plan.edge),
               gates[index].sample(point,at:time,edge:side,screens:screenList,selected:selection,excluded:nil,
                   dwell:plan.delay,mapped:mapped,resolve:resolve,topCheck:protect,
                   busy:buttons != 0 || !modifiers.isEmpty || rawFlags.contains(.function) ||
                       typing || (plan.chordEdge != .off && chordKeyDown())) {
                run(test:false,side:side,point:point,expected:gates[index].destination,automatic:true)
                return
            }
            #if !HUB_PREVIEW
            if gates[index].canPrepare, let began = gates[index].since, let target = gates[index].destination,
               preparation == nil, target.slot >= 0 {
                let pointer = mi_handoff_pointer()
                let model = mi_handoff_model(pointer.product)
                if pointer.product == 0 || model == 0 || model == target.mouse {
                    let job = HandoffPreparation(side:side,began:began,target:target,pointer:pointer)
                    preparation = job
                    io.async { job.discover() }
                }
            }
            #endif
        }
        edgeFeedback(point,at:time)
    }

    private func route(side:HandoffEdge,point:NSPoint) -> MIDeskRoute {
        guard side != .off,
              let frame = HandoffGate.eligibleFrame(point,edge:side,screens:screenList,
                                                     selected:selection,excluded:nil,mapped:mapped) else {
            return mi_desk_route(Int32(side.rawValue),Int32(floor(point.x)),Int32(floor(-point.y)))
        }
        let desktop = HandoffGate.desktopPoint(point,in:frame)
        return mi_desk_route(Int32(side.rawValue),desktop.x,desktop.y)
    }

    private func shortcutReleased(alias:Bool) {
        guard running, !recording, (alias ? alternate : shortcut).registered,
              let binding = alias ? plan.extraDirect : plan.direct, binding.key != nil,
              !busy, pending == nil, now >= nextSwitch, NSApp.modalWindow == nil,
              NSEvent.pressedMouseButtons == 0 else { return }
        latchShortcut(binding,layout:mi_desk_layout() != 0)
        // Carbon already reported key-up. If its modifiers are also up,
        // dispatch now instead of adding a full pointer polling interval.
        check()
        if pending != nil { startTimer() }
    }

    private func latchShortcut(_ binding:HandoffBinding,layout:Bool) {
        // Carbon can wake an idle, keyboard-only configuration before the
        // first pointer poll. Discard the old layout's gestures *before*
        // arming the release, then wait for its modifiers to come up.
        observeLayout(layout)
        cancelPreparation()
        pending = HandoffRelease(binding:binding,began:now,target:HandoffDestination(mi_desk_route(0,0,0)))
    }

    #if HUB_PREVIEW
    // Exercise the Carbon-to-timer boundary without registering a shortcut
    // or sampling the user's actual keyboard.
    func previewShortcut(layout:Bool,firstPoll:Bool) -> HandoffRelease? {
        latchShortcut(.defaultDirect,layout:layout)
        observeLayout(firstPoll)
        return pending
    }
    #endif

    private func missingTarget(_ side:HandoffEdge) {
        feedbackFrame = nil
        explain(Int32(MI_EDGE_NO_TARGET),at:NSEvent.mouseLocation)
        let reason = mi_desk_self() < 0 ? "等待载入共享配置。" :
            side.label + "没有相邻电脑，请检查「设备与屏幕」中的排列。"
        guard status != reason else { return }
        status = reason
        onChange?()
    }
    func probe() { run(test:true) }
    static func preservesProbe(_ code:Int32, side:HandoffEdge) -> Bool {
        side != .off && (code == Int32(MI_HANDOFF_OTHER_MOUSE) || code == Int32(MI_HANDOFF_CANCELLED))
    }
    private func run(test:Bool,side:HandoffEdge = .off,point:NSPoint = .zero,
                     expected:HandoffDestination? = nil,automatic:Bool = false) {
        guard running, !busy, !recording, test || options.enabled else { return }
        let hudPoint = side == .off ? NSEvent.mouseLocation : point
        feedbackFrame = nil
        let route = test ? mi_desk_probe_route() : self.route(side:side,point:point)
        let visit = side == .top ? topVisit : nil
        let early = automatic ? preparation : nil
        if early != nil { preparation = nil }
        // An early return, route edit or different pointer must release the
        // waiting worker without granting it a write. resolve is one-shot.
        defer { early?.resolve(nil) }
        resetGestures()
        guard side != .top || visit != nil else { explain(Int32(MI_EDGE_UNVERIFIED),at:hudPoint); return }
        if side == .off { cancelPendingProbe(); probed = nil }
        if let expected, expected != HandoffDestination(route) {
            if !test { explain(Int32(MI_EDGE_CHANGED),at:hudPoint) }
            return
        }
        guard route.slot >= 0,
              let mouse = HandoffMouse(rawValue:route.mouse),
              let keyboard = HandoffKeyboard(rawValue:route.keyboard) else {
            if side == .off {
                if mi_desk_self() < 0 { status = "请先在「设备与同步」载入配置。" }
                else if mi_desk_role() == Int32(MI_DESK_HOST) && mi_desk_member(1) == 0 {
                    status = "请先让另一台电脑加入同步。"
                } else { status = "请检查设置来源和屏幕排列。" }
                onChange?()
                if !test { ClipboardHUD.shared.showHandoff(status,warning:true) }
            } else { missingTarget(side) }
            return
        }
        let local = HandoffChannels(mouse:route.ml,keyboard:route.kl)
        let target = HandoffChannels(mouse:route.mt,keyboard:route.kt)
        #if !HUB_PREVIEW
        // Snapshot on the same run loop that observed the approach. A direct
        // shortcut or Detect must work independently of the last pointer.
        let pointer = side == .off ? MIHandoffPointer() : mi_handoff_pointer()
        if pointer.product != 0 {
            let model = mi_handoff_model(pointer.product)
            if model != 0 && model != mouse.rawValue { explain(Int32(MI_EDGE_POINTER),at:hudPoint); return }
        }
        cancellation = Int32(MI_EDGE_CANCELLED)
        let edgeJob:HandoffPreparation?
        if side != .off {
            guard let frame = HandoffGate.eligibleFrame(point,edge:side,screens:screenList,
                    selected:selection,excluded:nil,mapped:mapped) else {
                explain(Int32(MI_EDGE_CHANGED),at:hudPoint)
                return
            }
            let start = now, destination = HandoffDestination(route)
            let check = { [weak self] in
                self?.validEdge(side,frame:frame,target:destination,pointer:pointer,since:start) == true
            }
            if let visit {
                topVisit = visit
                visit.validate = { [weak self, weak visit] in
                    guard let self, let visit, self.topVisit === visit, check(),
                          let spot = HandoffMenuSpot.current(NSEvent.mouseLocation,in:frame),
                          visit.spot.matches(spot) else { return nil }
                    return spot
                }
            }
            guard visit != nil ? visit?.validate?() != nil : check() else {
                topVisit = nil
                explain(cancellation,at:hudPoint)
                return
            }
            let confirmation = HandoffConfirmation(visit:visit,check:check)
            let job:HandoffPreparation
            if let early, early.matches(side,destination,pointer) {
                job = early
            } else {
                job = HandoffPreparation(side:side,began:start,target:destination,pointer:pointer)
                io.async { job.discover() }
            }
            job.resolve { confirmation.confirm() }
            edgeJob = job
        } else { edgeJob = nil }
        #endif
        busy = true
        watchKeyboard()
        // An unrecognized receiver may still belong to another mouse. Keep
        // the previous manual result intact until the route is verified.
        if side == .off { status = test ? "正在检测键鼠…" : "正在切换 · \(target.label)" }
        onChange?()
        io.async { [weak self] in
            #if HUB_PREVIEW
            let result = MIHandoffResult(code:Int32(MI_HANDOFF_NONE),mouse_host:0,keyboard_host:0)
            #else
            let operation = test ? MI_HANDOFF_PROBE :
                (keyboard == .k380 ? MI_HANDOFF_SEND_WITH_FALLBACK : MI_HANDOFF_SEND)
            // A prepared edge already ran once on this queue. Never repeat
            // the scan or an ambiguous write, even on a transport failure.
            let result = edgeJob?.result ?? mi_handoff_route(local.mouse,local.keyboard,target.mouse,target.keyboard,
                                                             mouse.rawValue,keyboard.rawValue,Int32(operation))
            #endif
            DispatchQueue.main.async { [weak self] in
                guard let self else { return }
                self.topVisit = nil
                self.busy = false
                guard self.running else { return }
                self.watchKeyboard()
                if Self.preservesProbe(result.code,side:side) {
                    // Preserve the last Detect result, but explain a rejected gesture.
                    let reason = result.code == MI_HANDOFF_OTHER_MOUSE ? Int32(MI_EDGE_POINTER) :
                        (visit?.rejection ?? self.cancellation)
                    self.explain(reason,at:hudPoint)
                    self.onChange?()
                    return
                }
                self.cancelPendingProbe()
                self.probed = nil
                self.nextSwitch = self.now + TimeInterval(MI_EDGE_COOLDOWN_MS)/1000
                if test {
                    let tested = HandoffDestination(route)
                    guard tested == HandoffDestination(mi_desk_probe_route()) else {
                        self.status = Self.unchecked
                        self.onChange?()
                        return
                    }
                    self.probed = tested
                }
                let location = result.code == MI_HANDOFF_MOUSE_ONLY ? mi_desk_k380_location(route.slot) : 0
                let summary = Self.message(result,local:local,target:target,sending:!test,
                                           mouse:mouse,keyboard:keyboard,location:location)
                switch result.code {
                case Int32(MI_HANDOFF_WRONG_HOST): self.status = test ? "\(summary)。通道不符，请核对上方设置。" : summary
                case Int32(MI_HANDOFF_NO_KEYBOARD), Int32(MI_HANDOFF_KEYBOARD_BUSY),
                     Int32(MI_HANDOFF_KEYBOARD_INTERFACE), Int32(MI_HANDOFF_KEYBOARD_WRITE),
                     Int32(MI_HANDOFF_KEYBOARD_REPLY):
                    self.status = Self.keyboardDetail(result, summary:summary)
                case Int32(MI_HANDOFF_PERMISSION):
                    let access = Permissions.inputAccess
                    self.status = Self.accessDetail(summary:summary,access:access)
                    if access.policy != .granted {
                        if test && expected == nil {
                            self.probeRetry.record(HandoffDestination(route))
                            self.awaitingProbe = true
                        }
                        Permissions.inputAccessDenied(summary,testing:test)
                    }
                default: self.status = summary
                }
                if test && expected != nil { Permissions.probeFinished(summary) }
                self.onChange?()
                if !test {
                    ClipboardHUD.shared.showHandoff(summary,warning:mi_handoff_warn(result.code,location) != 0,at:hudPoint)
                }
            }
        }
    }
    // Keep the floating pill short. Leave the verified mouse channel and
    // the recovery step next to the Detect button in Settings.
    static func accessDetail(summary:String,access:Permissions.InputAccess) -> String {
        switch access.policy {
        case .denied: return summary + "。请在「权限检查」点「重启复查」。\n已开输入监控且重启后仍受限，再点「重新授权」。"
        case .unknown: return summary + "。请在「权限检查」打开输入监控设置。"
        case .granted:
            if !access.canListen { return summary + "。输入监控已授权，请点「重启复查」。" }
            return summary + "。输入监控已授权。\n请离开密码框，退出其他键鼠工具后再检测。"
        }
    }
    static func keyboardDetail(_ result:MIHandoffResult,summary:String) -> String {
        let hint:String
        switch result.code {
        case Int32(MI_HANDOFF_NO_KEYBOARD): hint = "请确认键盘已连接这台 Mac。"
        case Int32(MI_HANDOFF_KEYBOARD_BUSY): hint = "请退出其他键鼠工具后重试。"
        case Int32(MI_HANDOFF_KEYBOARD_REPLY): hint = "请轻按键盘上的 Shift 后再检测。"
        default: hint = "请重新连接键盘蓝牙后再检测。"
        }
        let mouse = result.mouse_host > 0 ? "鼠标 \(result.mouse_host) · " : ""
        return mouse + summary + "。\n" + hint
    }
    static func message(_ result:MIHandoffResult,local:HandoffChannels,target:HandoffChannels,
                        sending:Bool,mouse:HandoffMouse,keyboard:HandoffKeyboard,location:Int32 = 0) -> String {
        let route = MIDeskRoute(mouse:mouse.rawValue,keyboard:keyboard.rawValue,ml:local.mouse,kl:local.keyboard,
                                mt:target.mouse,kt:target.keyboard,slot:-1)
        var output = [CChar](repeating:0,count:192)
        mi_handoff_text(&output,192,result,route,sending ? 1 : 0,location)
        return String(cString:output)
    }
}
