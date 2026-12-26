import Cocoa
import CoreGraphics
import Carbon

// Local Easy-Switch only. These preferences are independent of screen
// input routing, clipboard authorization and the other computer's identity.
enum HandoffMouse: Int32, CaseIterable {
    case vertical = 1, master3 = 3
    var label: String { self == .vertical ? "MX Vertical" : "MX Master 3" }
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
    var peer: Self { Self(mouse:3-mouse,keyboard:3-keyboard) }
    var label: String {
        func number(_ channel:Int32) -> String { channel > 0 ? String(channel) : "未知" }
        return "鼠标 \(number(mouse)) · 键盘 \(number(keyboard))"
    }
}

struct HandoffOptions {
    let defaults: UserDefaults
    init(_ defaults:UserDefaults = .standard) { self.defaults = defaults }

    // Older installations had a single selector, implicitly 2 on Mac. Keep
    // both directions when upgrading, including an enabled default setup.
    // Read-only checks must never change either channel.
    var channels: HandoffChannels {
        get {
            if let saved = defaults.dictionary(forKey:"Handoff.Channels") as? [String:Int],
               let mouse = saved["mouse"], let keyboard = saved["keyboard"],
               (1...2).contains(mouse), (1...2).contains(keyboard) {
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
            guard (1...2).contains(newValue.mouse), (1...2).contains(newValue.keyboard) else { return }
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
    var edge: HandoffEdge {
        get { HandoffEdge(rawValue:defaults.integer(forKey:"Handoff.Edge")) ?? .off }
        nonmutating set { save(newValue.rawValue,forKey:"Handoff.Edge") }
    }
    var chordEdge: HandoffEdge {
        get { HandoffEdge(rawValue:defaults.integer(forKey:"Handoff.ChordEdge")) ?? .off }
        nonmutating set { save(newValue.rawValue,forKey:"Handoff.ChordEdge") }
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
    var directEnabled: Bool {
        get { defaults.object(forKey:"Handoff.DirectEnabled") as? Bool ?? true }
        nonmutating set { save(newValue,forKey:"Handoff.DirectEnabled") }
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

// A pointer already parked at the edge on wake, arrival or activation
// cannot trigger a switch. First move back inside the selected desktop.
struct HandoffGate {
    static let dwell: TimeInterval = 0.180
    static let heldDwell: TimeInterval = 0.045
    private var armed = false
    private var since: TimeInterval?
    private var frame: NSRect?
    private var side: HandoffEdge = .off

    static func eligibleFrame(_ p:NSPoint, edge:HandoffEdge, screens:[HubTriggerScreen],
                              selected:[String:String], excluded:CGDirectDisplayID?) -> NSRect? {
        guard edge != .off else { return nil }
        let current = screens.first { $0.anchor.frame.contains(p) } ?? screens.first {
            // At the upper edge NSEvent can return maxY itself.
            let f = $0.anchor.frame
            return (f.minX...f.maxX).contains(p.x) && (f.minY...f.maxY).contains(p.y)
        }
        guard let current, current.matches(selected,mode:.automatic),
              excluded == nil || current.id != excluded else { return nil }
        let r = current.anchor.frame
        let limit = edge.limit(r)
        return screens.contains { edge.limit($0.anchor.frame) > limit } ? nil : r
    }

    static func touching(_ p:NSPoint, edge:HandoffEdge, frame:NSRect) -> Bool {
        guard (0...1).contains(edge.distance(p,in:frame)) else { return false }
        if edge == .left || edge == .right {
            return p.y >= frame.minY+30 && p.y <= frame.maxY-30
        }
        return p.x >= frame.minX+30 && p.x <= frame.maxX-30
    }

    mutating func sample(_ p:NSPoint, at now:TimeInterval, edge:HandoffEdge,
                         screens:[HubTriggerScreen], selected:[String:String],
                         excluded:CGDirectDisplayID?, dwell:TimeInterval = HandoffGate.dwell,
                         busy: @autoclosure () -> Bool) -> Bool {
        guard let r = Self.eligibleFrame(p,edge:edge,screens:screens,selected:selected,excluded:excluded)
        else { self = HandoffGate(); return false }
        if frame != r || side != edge { self = HandoffGate(); frame = r; side = edge }
        let distance = edge.distance(p,in:r)
        if distance >= 16 { armed = true; since = nil; return false }
        guard distance <= 1 else { since = nil; return false }
        guard armed, Self.touching(p,edge:edge,frame:r), !busy() else { self = HandoffGate(); return false }
        guard let began = since else { since = now; return false }
        // Ignore stale samples after a stalled run loop or desktop change.
        guard now-began < 0.75 else { self = HandoffGate(); return false }
        guard now-began >= dwell else { return false }
        self = HandoffGate()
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

    func state(at now:TimeInterval, point:NSPoint, buttons:Int, modifiers:NSEvent.ModifierFlags,
               mainKeyDown:Bool, atEdge:Bool, newKeyPress:Bool = false) -> State {
        guard !newKeyPress, now >= began, now-began < 1.2, edgeFrame == nil || atEdge,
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
    var delay = HandoffGate.dwell
    var chord = HandoffBinding.defaultChord
    var direct: HandoffBinding?
    var warnings = [String]()

    init() {}
    init(_ options:HandoffOptions, toolbar:HubShortcut, canCheckKey:Bool) {
        guard options.enabled else { return }
        edge = options.edge
        chordEdge = options.chordEdge
        chord = options.chord
        delay = Double(options.delay)/1000
        let reserved = toolbar.key.map { HandoffBinding(key:UInt16($0),modifiers:[.control,.option]) }
        if chordEdge != .off {
            if chord == reserved {
                chordEdge = .off
                warnings.append("触边按键与工具台快捷键相同。")
            } else if chord.key != nil && !canCheckKey {
                chordEdge = .off
                warnings.append("按键触边需开启「输入监控」，也可改用修饰键或鼠标。")
            }
        }
        guard options.directEnabled else { return }
        if options.direct == reserved {
            warnings.append("直接快捷键与工具台快捷键相同。")
        } else if options.chordEdge != .off, options.direct == chord {
            warnings.append("触边和直接快捷键相同，请更改其中一个。")
        } else {
            direct = options.direct
        }
    }
}

final class HubHandoff {
    let options = HandoffOptions()
    var excludedScreen: () -> CGDirectDisplayID? = { nil }
    var panelBusy: () -> Bool = { false }
    var reservedArea: (NSPoint) -> Bool = { _ in false }
    var onChange: (() -> Void)?
    var recording = false {
        didSet { if oldValue != recording { configure() } }
    }
    private let shortcut = HubHotKey()
    private let io = DispatchQueue(label:"OrbitHub.handoff",qos:.userInitiated)
    private var running = false
    private var toolbar: HubShortcut = .off
    private var plan = HandoffPlan()
    private var inputAccess: Bool?
    private var screenList = [HubTriggerScreen]()
    private var selection = [String:String]()
    private var gate = HandoffGate()
    private var chordGate = HandoffGate()
    private var timer: Timer?
    private var pending: HandoffRelease?
    private var previousButtons: Int?
    private var nextSwitch: TimeInterval = 0
    private(set) var busy = false
    private(set) var status = "仅检测本机键鼠和通道，不会切换。"
    var conflict: Bool { !plan.warnings.isEmpty }
    var conflictText: String? { conflict ? plan.warnings.joined() : nil }
    private var now: TimeInterval { ProcessInfo.processInfo.systemUptime }

    func start() {
        running = true
        shortcut.action = { [weak self] in self?.shortcutReleased() }
        configure()
    }
    func stop() {
        running = false
        shortcut.stop()
        resetTimer()
    }
    func reserveToolbar(_ value:HubShortcut) {
        guard toolbar != value else { return }
        toolbar = value
        configure()
    }
    // Restore the ordinary-key edge gesture when the user returns from
    // System Settings. Leave other shortcuts and HID devices untouched.
    func refreshInputAccess(_ checked: Bool? = nil) {
        guard running, !recording, let previous = inputAccess else { return }
        if (checked ?? CGPreflightListenEventAccess()) != previous { configure() }
    }
    func configure() {
        guard running else { return }
        shortcut.stop()
        if !busy { status = "仅检测本机键鼠和通道，不会切换。" }
        plan = HandoffPlan()
        inputAccess = nil
        #if !HUB_PREVIEW
        if options.enabled && !recording {
            // A status check never opens the system permission prompt.
            if options.chordEdge != .off && options.chord.key != nil {
                inputAccess = CGPreflightListenEventAccess()
            }
            plan = HandoffPlan(options,toolbar:toolbar,canCheckKey:inputAccess ?? true)
            if let binding = plan.direct, binding.key != nil {
                shortcut.applyHandoff(binding)
                if !shortcut.registered { plan.warnings.append("直接快捷键被占用，请换一组按键。") }
            }
        }
        #endif
        resetTimer()
        onChange?()
    }
    func updateScreens(_ screens:[HubTriggerScreen], selected:[String:String]) {
        screenList = screens
        selection = selected
        resetTimer()
    }

    private func resetGestures() {
        gate = HandoffGate()
        chordGate = HandoffGate()
        pending = nil
        previousButtons = nil
    }
    private var needsPolling: Bool {
        plan.direct?.button != nil || (!screenList.isEmpty && (plan.edge != .off || plan.chordEdge != .off))
    }
    private func resetTimer() {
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

    private var typing: Bool {
        // Timing only. We never install a keyboard tap or enumerate keys.
        let down = CGEventSource.secondsSinceLastEventType(.combinedSessionState,eventType:.keyDown)
        let up = CGEventSource.secondsSinceLastEventType(.combinedSessionState,eventType:.keyUp)
        return down < HandoffGate.dwell || down < up
    }
    private func chordKeyDown() -> Bool {
        // Read only the configured key, at the outer edge or while waiting
        // for that same key to be released.
        guard let key = plan.chord.key else { return false }
        return CGEventSource.keyState(.combinedSessionState,key:key)
    }
    private func chordHeld(_ buttons:Int, _ modifiers:NSEvent.ModifierFlags) -> Bool {
        guard buttons == plan.chord.buttonMask, modifiers == plan.chord.modifiers else { return false }
        return plan.chord.key == nil ? !typing : chordKeyDown()
    }

    private func check() {
        let time = now
        guard running, !recording, !busy, time >= nextSwitch, NSApp.modalWindow == nil else {
            resetGestures()
            return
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
                !panelBusy() && !reservedArea(point) &&
                    HandoffGate.eligibleFrame(point,edge:plan.chordEdge,screens:screenList,
                                              selected:selection,excluded:excludedScreen()) == frame &&
                    HandoffGate.touching(point,edge:plan.chordEdge,frame:frame)
            } ?? false
            let lastDown = CGEventSource.secondsSinceLastEventType(.combinedSessionState,eventType:.keyDown)
            let state = pending.state(at:time,point:point,buttons:buttons,modifiers:modifiers,
                                      mainKeyDown:onEdge && chordKeyDown(),atEdge:atEdge,
                                      newKeyPress:lastDown < time-pending.began)
            if state == .waiting { return }
            resetGestures()
            guard state == .ready else { return }
            // A click or modifier-only chord followed by typing is not a switch.
            if pending.binding.key == nil && typing { return }
            run(test:false)
            return
        }
        if pressed, !rawFlags.contains(.function), let binding = plan.direct, binding.buttonMask == buttons,
           binding.modifiers == modifiers, !typing {
            pending = HandoffRelease(binding:binding,began:time,click:point)
            return
        }
        guard plan.edge != .off || plan.chordEdge != .off else { return }
        guard !panelBusy() else { gate = HandoffGate(); chordGate = HandoffGate(); return }
        let blocked = excludedScreen()
        // The central toolbar target keeps its own behavior, including
        // when the selected handoff side is the top of the desktop.
        if plan.chordEdge != .off,
           chordGate.sample(point,at:time,edge:plan.chordEdge,screens:screenList,selected:selection,
                            excluded:blocked,dwell:HandoffGate.heldDwell,
                            busy:reservedArea(point) || (plan.chord.key == nil && rawFlags.contains(.function)) ||
                                !chordHeld(buttons,modifiers)) {
            guard let frame = HandoffGate.eligibleFrame(point,edge:plan.chordEdge,screens:screenList,
                                                        selected:selection,excluded:blocked) else { return }
            pending = HandoffRelease(binding:plan.chord,began:time,edgeFrame:frame)
            return
        }
        if plan.edge != .off,
           gate.sample(point,at:time,edge:plan.edge,screens:screenList,selected:selection,excluded:blocked,
                       dwell:plan.delay,busy:buttons != 0 || !modifiers.isEmpty || rawFlags.contains(.function) ||
                        reservedArea(point) || typing || (plan.chordEdge != .off && chordKeyDown())) {
            run(test:false)
        }
    }

    private func shortcutReleased() {
        guard running, !recording, shortcut.registered, let binding = plan.direct, binding.key != nil,
              !busy, pending == nil, now >= nextSwitch, NSApp.modalWindow == nil,
              NSEvent.pressedMouseButtons == 0 else { return }
        // Carbon signals the main key release. Wait for all modifiers too.
        pending = HandoffRelease(binding:binding,began:now)
        startTimer()
    }

    func probe() { run(test:true) }
    private func run(test:Bool) {
        guard running, !busy, !recording, test || options.enabled else { return }
        let local = options.channels, mouse = options.mouse
        resetGestures()
        busy = true
        status = test ? "正在检测键鼠…" : "正在切换 · \(local.peer.label)"
        onChange?()
        io.async { [weak self] in
            #if HUB_PREVIEW
            let result = MIHandoffResult(code:Int32(MI_HANDOFF_NONE),mouse_host:0,keyboard_host:0)
            #else
            let operation = test ? MI_HANDOFF_PROBE : MI_HANDOFF_SEND
            let result = mi_handoff_run(local.mouse, local.keyboard, mouse.rawValue, Int32(operation))
            #endif
            DispatchQueue.main.async { [weak self] in
                guard let self else { return }
                self.busy = false
                guard self.running else { return }
                self.nextSwitch = self.now + 0.85
                let summary = Self.message(result,local:local,sending:!test,mouse:mouse)
                switch result.code {
                case Int32(MI_HANDOFF_WRONG_HOST): self.status = "\(summary)。通道不符，请核对上方设置。"
                case Int32(MI_HANDOFF_PERMISSION):
                    self.status = "请在「权限检查」中查看输入监控，授权后再检测设备。"
                    Permissions.inputAccessDenied()
                default: self.status = summary
                }
                self.onChange?()
                if !test {
                    ClipboardHUD.shared.showHandoff(summary,warning:result.code != Int32(MI_HANDOFF_OK))
                }
            }
        }
    }
    static func message(_ result:MIHandoffResult,local:HandoffChannels,sending:Bool,mouse:HandoffMouse) -> String {
        let observed = HandoffChannels(mouse:result.mouse_host,keyboard:result.keyboard_host)
        switch result.code {
        case Int32(MI_HANDOFF_OK): return sending ? "已发送 · \(local.peer.label)" : "\(observed.label) 已就绪"
        case Int32(MI_HANDOFF_NO_MOUSE): return "未找到 \(mouse.label)"
        case Int32(MI_HANDOFF_NO_KEYBOARD): return "未找到 K380"
        case Int32(MI_HANDOFF_NONE): return "未找到所选键鼠"
        case Int32(MI_HANDOFF_WRONG_HOST): return "实测 \(observed.label)"
        case Int32(MI_HANDOFF_DUPLICATE): return "请断开多余的同型号设备"
        case Int32(MI_HANDOFF_FAILED): return "键鼠切换指令发送失败"
        case Int32(MI_HANDOFF_PARTIAL): return "请手动切回鼠标 \(local.mouse)、键盘 \(local.keyboard)"
        case Int32(MI_HANDOFF_PERMISSION): return "请检查输入监控权限"
        case Int32(MI_HANDOFF_UNSUPPORTED): return "设备不支持目标通道"
        case Int32(MI_HANDOFF_OTHER_MOUSE): return mouse == .vertical ? "仅发现 MX Master 3，未切换" : "仅发现 MX Vertical，未切换"
        default: return "键鼠暂不可用"
        }
    }
}
