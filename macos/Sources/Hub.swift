import Cocoa
import Carbon
import ApplicationServices
import QuartzCore
import UniformTypeIdentifiers

// MARK: - How the tools are reached

enum HubShortcut: Int, CaseIterable {
    // Shared values are stable even when the Mac menu order changes.
    case space, d, h, off, shiftSpace
    static let menu: [Self] = [.space, .shiftSpace, .h, .d, .off]
    var binding: HandoffBinding? {
        key.map { HandoffBinding(key:UInt16($0),modifiers:self == .shiftSpace ? [.control,.shift] : [.control,.option]) }
    }
    var label: String {
        switch self {
        case .space: return "⌃⌥ 空格"
        case .shiftSpace: return "⌃⇧ 空格"
        case .d: return "⌃⌥ D"
        case .h: return "⌃⌥ H"
        case .off: return "关闭"
        }
    }
    var key: UInt32? {
        switch self {
        case .space,.shiftSpace: return UInt32(kVK_Space)
        case .d: return UInt32(kVK_ANSI_D)
        case .h: return UInt32(kVK_ANSI_H)
        case .off: return nil
        }
    }
}

enum HubHover: Int, CaseIterable {
    case automatic, notch, off
    var label: String {
        switch self {
        case .automatic: return "刘海或屏幕顶部中央"
        case .notch: return "仅刘海"
        case .off: return "关闭"
        }
    }
}

enum HubTriggerSize: Int, CaseIterable {
    case small, standard, large, extraLarge
    var label: String { ["小", "标准", "大", "超大"][rawValue] }
    var size: NSSize {
        switch self {
        case .small: return NSSize(width:132, height:3)
        case .standard: return NSSize(width:240, height:7)
        case .large: return NSSize(width:360, height:12)
        case .extraLarge: return NSSize(width:520, height:18)
        }
    }
}

// IDs and layout geometry are shared with Win32. Only the enabled items
// are stored, in visual order. An intentionally empty layout stays empty.
enum HubModule: Int32, CaseIterable {
    case shelf = 1, display, clipboard, device, capacity, voice
    var hasBoard: Bool { self == .display || self == .clipboard || self == .voice }
    var label: String {
        switch self {
        case .shelf: return "暂存区"
        case .display: return "显示器"
        case .clipboard: return "剪贴板"
        case .device: return "设备"
        case .capacity: return "暂存容量"
        case .voice: return "语音播报"
        }
    }
    var symbol: String? {
        switch self {
        case .shelf: return "tray"
        case .display: return "display"
        case .clipboard: return "doc.on.clipboard"
        case .device: return "laptopcomputer"
        case .capacity: return "internaldrive"
        case .voice: return nil
        }
    }
}

// Draw the same vector on the rail, in the compact layout preview, and
// as a template in the editor row. Keep clear space around the 16 pt image.
enum HubVoiceGlyph {
    static let editorScale: CGFloat = 0.75
    static let template: NSImage = {
        let image = NSImage(size:NSSize(width:16,height:16),flipped:true) { _ in
            HubVoiceGlyph.draw(at:CGPoint(x:8,y:8),scale:HubVoiceGlyph.editorScale,level:1,ink:.black)
            return true
        }
        image.isTemplate = true
        return image
    }()

    static func draw(at center: CGPoint, scale: CGFloat, level: CGFloat, ink: NSColor) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.saveGState()
        defer { ctx.restoreGState() }
        ctx.translateBy(x:center.x,y:center.y)
        ctx.scaleBy(x:scale,y:scale)
        ctx.setStrokeColor(ink.cgColor)
        ctx.setFillColor(ink.cgColor)
        ctx.setLineJoin(.round)
        ctx.setLineCap(.round)
        ctx.setLineWidth(1.85)
        let face = CGRect(x:-9,y:-5.65,width:18,height:13)
        ctx.addPath(CGPath(roundedRect:face,cornerWidth:4.6,cornerHeight:4.6,transform:nil))
        ctx.move(to:CGPoint(x:0,y:-5.65))
        ctx.addLine(to:CGPoint(x:0,y:-8.5))
        ctx.strokePath()
        ctx.fillEllipse(in:CGRect(x:-1.55,y:-10,width:3.1,height:3.1))

        // Only the eyes open and close. The shell and antenna stay fixed.
        let width = 4.1 - 1.85*level, height = 1.85 + 2.45*level
        let radius = min(width,height)/2
        for x: CGFloat in [-3.25,3.25] {
            let eye = CGRect(x:x-width/2,y:1-height/2,width:width,height:height)
            ctx.addPath(CGPath(roundedRect:eye,cornerWidth:radius,cornerHeight:radius,transform:nil))
        }
        ctx.fillPath()
    }
}

struct HubModules: Equatable {
    var order: UInt32 = UInt32(MI_HUB_DEFAULT_ORDER)
    var shelfUnits: Int32 = 2
    var visible: [HubModule] {
        (0..<mi_hub_count(order)).compactMap { HubModule(rawValue: mi_hub_id(order, $0)) }
    }
    func geometry(available: CGFloat, inputCount: Int = 4) -> MIHubLayout {
        mi_hub_layout_for_inputs(order, shelfUnits, Double(available), Int32(inputCount))
    }
}

struct HubPreferences {
    let defaults: UserDefaults
    init(_ defaults: UserDefaults = .standard) { self.defaults = defaults }

    var hover: HubHover {
        get { HubHover(rawValue: defaults.integer(forKey: "Hub.Hover")) ?? .automatic }
        nonmutating set { defaults.set(newValue.rawValue, forKey: "Hub.Hover") }
    }
    var triggerSize: HubTriggerSize {
        get {
            guard let value = defaults.object(forKey:"Hub.TriggerSize") as? Int else { return .standard }
            return HubTriggerSize(rawValue:value) ?? .standard
        }
        nonmutating set { defaults.set(newValue.rawValue, forKey:"Hub.TriggerSize") }
    }
    // An empty selection follows every screen, including newly attached ones.
    // Labels are for the offline menu only. Never match by name or index.
    var triggerScreens: [String:String] {
        get { defaults.dictionary(forKey:"Hub.TriggerScreens") as? [String:String] ?? [:] }
        nonmutating set { defaults.set(newValue, forKey:"Hub.TriggerScreens") }
    }
    func toggleTrigger(key:String, title:String) {
        var selected = triggerScreens
        // An empty selection explicitly means all displays, including future ones.
        if selected.count == 1 && selected[key] != nil { return }
        if selected.removeValue(forKey:key) == nil { selected[key] = title }
        triggerScreens = selected
    }
    var shortcut: HubShortcut {
        get { HubShortcut(rawValue: defaults.integer(forKey: "Hub.Shortcut")) ?? .space }
        nonmutating set { defaults.set(newValue.rawValue, forKey: "Hub.Shortcut") }
    }
    var showMenu: Bool {
        get { !defaults.bool(forKey: "Hub.MenuHidden") }
        nonmutating set { defaults.set(!newValue, forKey: "Hub.MenuHidden") }
    }
    var modules: HubModules {
        get {
            let stored = defaults.object(forKey: "Hub.ModuleOrder") as? NSNumber
            let order = stored.flatMap { UInt32(exactly: $0.int64Value) } ?? UInt32(MI_HUB_DEFAULT_ORDER)
            let units = defaults.integer(forKey: "Hub.ShelfUnits")
            let migrated = defaults.bool(forKey: "Hub.VoiceLayoutMigrated")
            return HubModules(order: mi_hub_upgrade_order(order, migrated ? 1 : 0), shelfUnits: (1...3).contains(units) ? Int32(units) : 2)
        }
        nonmutating set {
            defaults.set(Int(newValue.order), forKey: "Hub.ModuleOrder")
            defaults.set(true, forKey: "Hub.VoiceLayoutMigrated")
            defaults.set(Int(newValue.shelfUnits), forKey: "Hub.ShelfUnits")
        }
    }

    // A hidden menu icon is safe only while there is another working entry.
    func needsIcon(hotKeyAvailable: Bool, hasTrigger: Bool) -> Bool {
        if showMenu { return true }
        if shortcut != .off && !hotKeyAvailable { return true }
        return !hotKeyAvailable && (hover == .off || !hasTrigger)
    }
}

// Register only the selected shortcut, without observing other apps' keys.
final class HubHotKey {
    private var slot: EventHotKeyRef?
    private var handler: EventHandlerRef?
    private var identity: UInt32 = 0
    var action: (() -> Void)?
    var registered: Bool { slot != nil }

    func stop() {
        if let slot { UnregisterEventHotKey(slot) }
        slot = nil
        if let handler { RemoveEventHandler(handler) }
        handler = nil
    }
    deinit { stop() }

    func apply(_ shortcut: HubShortcut) {
        stop()
        guard let binding = shortcut.binding else { return }
        register(binding, identity:1, kind:UInt32(kEventHotKeyPressed))
    }
    func applyHandoff(_ binding:HandoffBinding, identity:UInt32 = 2) {
        stop()
        register(binding,identity:identity,kind:UInt32(kEventHotKeyReleased))
    }
    private func register(_ binding:HandoffBinding,identity:UInt32,kind:UInt32) {
        guard binding.validDirect, let key = binding.key else { return }
        var flags: UInt32 = 0
        if binding.modifiers.contains(.control) { flags |= UInt32(controlKey) }
        if binding.modifiers.contains(.option) { flags |= UInt32(optionKey) }
        if binding.modifiers.contains(.command) { flags |= UInt32(cmdKey) }
        if binding.modifiers.contains(.shift) { flags |= UInt32(shiftKey) }

        self.identity = identity
        let id = EventHotKeyID(signature: 0x4d494855, id: identity)
        var spec = EventTypeSpec(eventClass: OSType(kEventClassKeyboard),
                                 eventKind: kind)
        let installed = InstallEventHandler(GetApplicationEventTarget(), { _, event, context in
            guard let event, let context else { return OSStatus(eventNotHandledErr) }
            var pressed = EventHotKeyID()
            guard GetEventParameter(event, EventParamName(kEventParamDirectObject),
                                    EventParamType(typeEventHotKeyID), nil,
                                    numericCast(MemoryLayout<EventHotKeyID>.size), nil, &pressed) == noErr,
                  pressed.signature == 0x4d494855 else { return OSStatus(eventNotHandledErr) }
            let owner = Unmanaged<HubHotKey>.fromOpaque(context).takeUnretainedValue()
            guard owner.identity == pressed.id else { return OSStatus(eventNotHandledErr) }
            DispatchQueue.main.async { [weak owner] in owner?.action?() }
            return noErr
        }, 1, &spec, Unmanaged.passUnretained(self).toOpaque(), &handler)
        guard installed == noErr,
              RegisterEventHotKey(UInt32(key), flags, id, GetApplicationEventTarget(), 0, &slot) == noErr
        else { stop(); return }
    }
}

// Geometry uses global AppKit points, including negative display origins.
// The physical camera gap is taken from the two usable menu-bar segments.
struct HubAnchor {
    let frame: NSRect
    let camera: NSRect?
    private let enlarged: Bool
    private(set) var layout: MIHubLayout
    func configured(_ modules: HubModules, inputCount: Int = 4) -> HubAnchor {
        var copy = self
        copy.layout = modules.geometry(available: frame.width / (enlarged ? 1.08 : 1), inputCount:inputCount)
        return copy
    }
    fileprivate func sized(_ displayWidth: Double) -> HubAnchor {
        var copy = self
        let available = Double(frame.width / (enlarged ? 1.08 : 1))
        copy.layout = mi_hub_layout_sized(layout.order,layout.shelfUnits,available,layout.inputs,displayWidth)
        return copy
    }
    var center: CGFloat { camera?.midX ?? frame.midX }
    // Reserve the real camera strip, including on scaled desktops. The
    // interaction rail is always entirely below that strip.
    var moduleInset: CGFloat {
        guard let camera else { return 0 }
        return ceil(camera.height * max(1,canvasWidth/frame.width))
    }
    // The shoulders curve out into the menu bar. Give them their own space
    // outside the shared body so they never eat into the visible margins.
    private var canvasWidth: CGFloat { CGFloat(layout.width) + 2*HubRail.shoulder }
    var canvas: NSRect {
        NSRect(x: 0, y: 0, width: canvasWidth, height: HubSurface.height + moduleInset)
    }
    var window: NSRect {
        // Scale the entire logical canvas, including drag and hit geometry.
        let scale = min(enlarged ? 1.08 : 1,frame.width/canvasWidth)
        let size = NSSize(width: (canvas.width*scale/2).rounded()*2,
                          height: (canvas.height*scale).rounded())
        let x = min(max(frame.minX, center - size.width/2), frame.maxX - size.width)
        return NSRect(x: x.rounded(), y: frame.maxY-size.height, width: size.width, height: size.height)
    }
    func hit(_ point: NSPoint, mode: HubHover, size: HubTriggerSize = .standard) -> Bool {
        guard mode != .off, point.x >= frame.minX, point.x < frame.maxX,
              point.y > frame.minY, point.y <= frame.maxY+0.5 else { return false }
        if mode == .notch && camera == nil { return false }
        // The physical notch remains usable even on the smallest setting.
        // Widen only the strip at the top so menu items below stay reachable.
        if let camera, camera.insetBy(dx:-7, dy:-3).contains(point) { return true }
        let extent = size.size
        let span = min(extent.width, frame.width)
        let start = min(max(frame.minX, center - span/2), frame.maxX - span)
        return point.x >= start && point.x < start+span && point.y >= frame.maxY-extent.height
    }
    static func screen(at point: NSPoint) -> NSScreen? {
        // At the very top AppKit can report y == maxY, which the usual
        // half-open CGRect.contains excludes. Include that final pixel.
        NSScreen.screens.first {
            point.x >= $0.frame.minX && point.x < $0.frame.maxX &&
            point.y > $0.frame.minY && point.y <= $0.frame.maxY
        }
    }
    init(frame: NSRect, camera: NSRect?, backingScale: CGFloat = 1) {
        self.frame = frame
        self.camera = camera
        enlarged = camera == nil && PopupSizing.compactUltrawide(frame.size, backingScale: backingScale)
        layout = HubModules().geometry(available: frame.width / (enlarged ? 1.08 : 1))
    }
    init(_ screen: NSScreen) {
        let frame = screen.frame
        let depth = screen.safeAreaInsets.top
        if depth > 0, let left = screen.auxiliaryTopLeftArea, let right = screen.auxiliaryTopRightArea,
           right.minX > left.maxX {
            let width = right.minX-left.maxX
            // Depending on screen arrangement, auxiliary rects can be
            // offset from the desktop origin. Preserve the actual gap.
            let x = left.maxX
            let relative = abs(x+width/2-frame.width/2) < abs(x+width/2-frame.midX)
            self.init(frame: frame, camera: NSRect(x: relative ? x+frame.minX : x,
                      y: frame.maxY-depth, width: width, height: depth), backingScale: screen.backingScaleFactor)
        } else { self.init(frame: frame, camera: nil, backingScale: screen.backingScaleFactor) }
    }
}

// Resolve persistent identities only on configuration or topology changes.
// CGDirectDisplayID is session-local. The display UUID survives reordering.
struct HubTriggerScreen {
    let id: CGDirectDisplayID?
    let key: String?
    let name: String
    let anchor: HubAnchor

    static func connected() -> [HubTriggerScreen] {
        let screens = NSScreen.screens
        let ids = screens.map { ($0.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value }
        let keys = ids.map { number -> String? in
            guard let number else { return nil }
            if let uuid = CGDisplayCreateUUIDFromDisplayID(number)?.takeRetainedValue(),
               let text = CFUUIDCreateString(nil, uuid) { return text as String }
            if CGDisplayIsBuiltin(number) != 0 { return "builtin" }
            guard CGDisplaySerialNumber(number) != 0 else { return nil }
            return "serial-\(CGDisplayVendorNumber(number))-\(CGDisplayModelNumber(number))-\(CGDisplaySerialNumber(number))"
        }
        return screens.enumerated().map { index,screen in
            let name = screen.localizedName
            let duplicate = screens.indices.contains { $0 != index && screens[$0].localizedName == name }
            let unique = !keys.indices.contains { $0 != index && keys[$0] == keys[index] }
            return HubTriggerScreen(id:ids[index], key:unique ? keys[index] : nil,
                                    name:duplicate ? "\(index+1) · " + name : name,
                                    anchor:HubAnchor(screen))
        }
    }
    func matches(_ selected:[String:String], mode:HubHover) -> Bool {
        guard mode != .off && (mode != .notch || anchor.camera != nil) else { return false }
        return selected.isEmpty || key.map { selected[$0] != nil } == true
    }
}

// Masks use the same top-left order as the desktop map. The native
// preferences remain keyed by display UUID, including offline selections.
struct DeviceScreens {
    let screens: [HubTriggerScreen]
    let context: String
    init(_ available: [HubTriggerScreen]) {
        func position(_ screen:HubTriggerScreen) -> (Int,Int,Int,Int) {
            let r = screen.anchor.frame
            return (Int(r.minX),Int(-r.maxY),Int(r.width),Int(r.height))
        }
        let ordered = available.sorted { position($0) < position($1) }
        let keys = ordered.compactMap { $0.key }
        guard (1...16).contains(ordered.count), keys.count == ordered.count,
              Set(keys).count == keys.count, !keys.contains(""),
              !zip(ordered,ordered.dropFirst()).contains(where:{ position($0.0) == position($0.1) })
        else { screens = []; context = ""; return }
        screens = ordered
        context = keys.map { String($0.utf8.count) + ":" + $0 }.joined(separator:"|")
    }
    func mask(_ selection:[String:String]) -> Int32 {
        guard !screens.isEmpty else { return -1 }
        if selection.isEmpty { return 0 }
        var mask:Int32 = 0
        for (i,screen) in screens.enumerated() {
            if let key = screen.key, selection[key] != nil { mask |= 1 << i }
        }
        // Preserving the user's unplugged screens is more important than
        // manufacturing a misleading "all displays" setting for another app.
        return mask.nonzeroBitCount == selection.count ? mask : -1
    }
    func selection(_ mask:Int32) -> [String:String]? {
        guard !screens.isEmpty, mask >= 0, mask < 1 << screens.count else { return nil }
        var selected = [String:String]()
        for (i,screen) in screens.enumerated() where mask & (1 << i) != 0 {
            if let key = screen.key { selected[key] = screen.name }
        }
        return selected
    }
}

// Persist an incoming value and acknowledge only what the platform
// actually read back. Never echo an unavailable display as an empty mask.
@discardableResult
func syncDeviceField(_ field:Int32, context:String = "", read:() -> Int32, write:(Int32) -> Void) -> Bool {
    let local = read()
    let value = mi_device_sync(field,local,context)
    guard local >= 0, value >= 0, local != value else { return false }
    write(value)
    let saved = read()
    if saved == value { mi_device_sync(field,saved,context) }
    return saved != local
}

// MARK: - Shelf and group consent

struct HubFile: Equatable {
    let id: String
    let name: String
    let path: String
    let size: UInt64
    var url: URL { URL(fileURLWithPath: path, isDirectory: false) }
    var sizeLabel: String {
        switch size {
        case 0..<1024: return "\(size) B"
        case 1024..<1048576: return String(format:"%.0f KB",Double(size)/1024)
        case 1048576..<1073741824: return String(format:"%.1f MB",Double(size)/1048576)
        default: return String(format:"%.1f GB",Double(size)/1073741824)
        }
    }
}

// The local copy retains its filename. Ask Finder for its real document
// icon, with a type-only fallback for missing and synthetic preview files.
// This cache is process-local, bounded and never part of the wire format.
enum HubFileIcons {
    private static let cache: NSCache<NSString, NSImage> = {
        let cache = NSCache<NSString, NSImage>()
        cache.countLimit = 128
        return cache
    }()
    // Sample the visible body once per cache entry. Keep the original
    // multi-resolution image for AppKit to draw on each destination screen.
    static func normalized(_ image: NSImage) -> NSImage {
        let side = CGFloat(MI_HUB_ICON_CANVAS)
        let pixels = Int(MI_HUB_ICON_CANVAS) * 2
        guard image.isValid, image.size.width > 0, image.size.height > 0,
              let context = CGContext(data:nil,width:pixels,height:pixels,bitsPerComponent:8,
                                      bytesPerRow:pixels*4,space:CGColorSpaceCreateDeviceRGB(),
                                      bitmapInfo:CGBitmapInfo.byteOrder32Big.rawValue | CGImageAlphaInfo.premultipliedLast.rawValue),
              let data = context.data else { return image }
        let scale = side / max(image.size.width,image.size.height)
        let w = image.size.width*scale, h = image.size.height*scale
        let source = NSRect(x:(side-w)/2,y:(side-h)/2,width:w,height:h)
        context.clear(CGRect(x:0,y:0,width:CGFloat(pixels),height:CGFloat(pixels)))
        // Top-left origin, just like the shelf and the shared alpha scan.
        context.translateBy(x:0,y:CGFloat(pixels))
        context.scaleBy(x:2,y:-2)
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext:context,flipped:true)
        image.draw(in:source,from:.zero,operation:.sourceOver,fraction:1,respectFlipped:true,hints:nil)
        NSGraphicsContext.restoreGraphicsState()
        context.flush()
        let alpha = data.assumingMemoryBound(to:UInt8.self).advanced(by:3)
        let fit = mi_hub_icon_fit(alpha, Int32(pixels), Int32(pixels), Int32(context.bytesPerRow), 4)
        let size = CGFloat(fit.side)
        let target = NSRect(x:CGFloat(fit.x)*side+source.minX*size, y:CGFloat(fit.y)*side+source.minY*size,
                            width:w*size,height:h*size)
        return NSImage(size:NSSize(width:side,height:side),flipped:true) { bounds in
            NSBezierPath(rect:bounds).addClip()
            image.draw(in:target,from:.zero,operation:.sourceOver,fraction:1,respectFlipped:true,hints:nil)
            return true
        }
    }
    static func image(_ file: HubFile) -> NSImage {
        let key = file.path as NSString
        if let cached = cache.object(forKey: key) { return cached }
        let url = file.url.standardizedFileURL
        let image: NSImage
        if url.path.hasPrefix(HubShelf.directory.path + "/"), url.lastPathComponent == file.name,
           let info = try? url.resourceValues(forKeys: [.isRegularFileKey,.isSymbolicLinkKey,.isAliasFileKey]),
           info.isRegularFile == true, info.isSymbolicLink != true, info.isAliasFile != true {
            image = NSWorkspace.shared.icon(forFile: url.path)
        } else {
            let type = UTType(filenameExtension: (file.name as NSString).pathExtension) ?? .data
            image = NSWorkspace.shared.icon(for: type)
        }
        let icon = normalized(image)
        cache.setObject(icon, forKey: key)
        return icon
    }
}

enum HubSharing: String { case local, pair, group }

final class HubShelf {
    private let defaults: UserDefaults
    static let directory = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("cn.monitorinput.switcher/Shelf", isDirectory: true)
    private let root: String
    private var key = ""
    private let computerName = ProcessInfo.processInfo.hostName
    private var revision: UInt64?
    private(set) var items: [HubFile] = []
    private(set) var mode = HubSharing.local
    private var started = false
    private var reportedAccess = false
    private var grantedURLs = [URL]()
    private var importMessage: String?
    private var messageDeadline: TimeInterval = 0
    private var importStarting = false
    private var watchingImports = false
    var keyAvailable: Bool { !key.isEmpty }

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        root = Self.directory.path
    }

    fileprivate var storedMode: HubSharing {
        HubSharing(rawValue: defaults.string(forKey: "Shelf.Mode") ?? "") ?? .local
    }
    private static func copy(_ p: UnsafePointer<CChar>?) -> String {
        guard let p else { return "" }
        return String(validatingUTF8: p) ?? ""
    }
    private static var binding: String { ClipboardSync.binding }
    static func cleanKey(_ value: String) -> String? {
        let text = value.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        guard text.utf8.count == 32, !text.utf8.contains(0), mi_shelf_valid_key(text) != 0 else { return nil }
        return text
    }
    private func select(_ mode: HubSharing, secret: String? = nil) {
        defaults.set(mode.rawValue, forKey: "Shelf.Mode")
        defaults.set(mode == .pair ? Self.binding : nil, forKey: "Shelf.PairBinding")
        defaults.set(mode == .group ? secret : nil, forKey: "Shelf.Group")
        update()
    }

    func update() {
        let requested = storedMode
        var nextKey = "", next = HubSharing.local, hint = ""
        switch requested {
        case .local: break
        case .pair:
            let binding = Self.binding
            if binding.isEmpty || binding != defaults.string(forKey: "Shelf.PairBinding") {
                // Never transfer a previous user's consent to a replacement peer.
                defaults.removeObject(forKey: "Shelf.PairBinding")
                defaults.removeObject(forKey: "Shelf.Mode")
            } else if Store.linkEnabled,
                      let pair = Self.cleanKey(Self.copy(mi_shelf_pair_key(Store.code))) {
                next = .pair
                nextKey = pair
                if Link.online { hint = Link.peerIp }
            }
        case .group:
            if let group = Self.cleanKey(defaults.string(forKey: "Shelf.Group") ?? "") {
                nextKey = group
                next = .group
            }
        }
        if !started || key != nextKey || mode != next {
            revision = nil
            items = []
            reportedAccess = false
            watchingImports = false
            importMessage = nil
            key = nextKey
            mode = next
            started = true
        }
        mi_shelf_configure(root, key, hint)
        #if !HUB_PREVIEW
        // Profiles use a separate scope. Never start sharing files as a side
        // effect of choosing a profile role.
        var secret = mode == .group ? key : ""
        if secret.isEmpty && Store.linkEnabled && !Self.binding.isEmpty {
            secret = Self.cleanKey(Self.copy(mi_shelf_pair_key(Store.code))) ?? ""
        }
        let options = HandoffOptions()
        let legacy = options.channels
        mi_desk_configure(root,secret,mode == .group || !Link.online ? "" : Link.peerIp,
                          computerName,options.mouse.rawValue,legacy.mouse,legacy.keyboard,Self.binding)
        #endif
        if mi_shelf_pending_imports() == 0 {
            releaseGrants()
            if watchingImports {
                watchingImports = false
                let now = ProcessInfo.processInfo.systemUptime
                if importStarting || importMessage == nil || now >= messageDeadline {
                    showImportMessage(Self.copy(mi_shelf_status()), duration: 2.5)
                }
            }
        }
        if mi_shelf_needs_access() != 0 {
            if !reportedAccess { Permissions.fileAccessDenied(); reportedAccess = true }
        } else { reportedAccess = false }
    }

    private func releaseGrants() {
        for url in grantedURLs { url.stopAccessingSecurityScopedResource() }
        grantedURLs.removeAll()
    }
    func stop() {
        if started {
            mi_desk_stop()
            mi_shelf_stop()
            started = false
        }
        releaseGrants()
        watchingImports = false
    }
    deinit { releaseGrants() }

    func refresh() {
        let before = mi_shelf_revision()
        guard revision != before else { return }
        var snapshot = [HubFile]()
        for i in 0..<max(0, mi_shelf_count()) {
            let id = Self.copy(mi_shelf_id(i))
            let name = Self.copy(mi_shelf_name(i))
            let path = Self.copy(mi_shelf_path(i))
            let size = mi_shelf_size(i)
            guard !id.isEmpty, !name.isEmpty, path.hasPrefix("/"),
                  Self.copy(mi_shelf_id(i)) == id else { return }
            snapshot.append(HubFile(id: id, name: name, path: path, size: size))
        }
        guard before == mi_shelf_revision() else { return }
        revision = before
        items = snapshot
    }

    var headline: String {
        switch mode {
        case .local: return "仅本机"
        case .pair: return "配对暂存区 · \(mi_shelf_peers()+1) 台在线"
        case .group: return "群组暂存区 · \(mi_shelf_peers()+1) 台在线"
        }
    }
    private func showImportMessage(_ text: String, duration: TimeInterval = 4, starting: Bool = false) {
        importStarting = starting
        importMessage = text
        messageDeadline = ProcessInfo.processInfo.systemUptime + duration
    }
    var importNotice: String? {
        if ProcessInfo.processInfo.systemUptime < messageDeadline, let importMessage {
            return importMessage
        }
        return watchingImports ? Self.copy(mi_shelf_status()) : nil
    }
    var status: String {
        if let notice = importNotice, !notice.isEmpty { return notice }
        if storedMode == .pair && !Store.linkEnabled { return "联动已停用，当前仅本机" }
        let message = Self.copy(mi_shelf_status())
        return message.isEmpty ? "保留 7 天 · 单个文件 ≤ 2 GB" : message
    }

    // No general pasteboard access. Only explicit drops and Open Panel
    // selections reach the native importer. The shelf keeps private copies.
    func add(_ urls: [URL]) -> Bool {
        guard urls.count <= 32 else {
            showImportMessage("一次最多暂存 32 个文件")
            return false
        }
        guard !urls.isEmpty, urls.allSatisfy({ $0.isFileURL && $0.path.hasPrefix("/") &&
              !$0.path.utf8.contains(0) && $0.query == nil && $0.fragment == nil &&
              ($0.host == nil || $0.host == "" || $0.host == "localhost") }) else {
            showImportMessage("请选择本机文件")
            return false
        }
        let available = max(0,Int(mi_shelf_available()))
        guard urls.count <= available else {
            showImportMessage(available == 0 ? "暂存区已满，请先移除文件" : "暂存区仅剩 \(available) 个位置")
            return false
        }
        var accepted = 0
        for url in urls {
            // The worker opens the path asynchronously. Keep the exact URL
            // from AppKit until every submitted read has drained. Ordinary
            // local files may be readable without a security scope.
            let granted = url.startAccessingSecurityScopedResource()
            guard mi_shelf_add(url.path) != 0 else {
                if granted { url.stopAccessingSecurityScopedResource() }
                break
            }
            if granted { grantedURLs.append(url) }
            accepted += 1
        }
        if accepted > 0 { watchingImports = true }
        if accepted == urls.count {
            showImportMessage("正在暂存 \(accepted) 个文件", duration: 0.65, starting: true)
        } else if accepted == 0 {
            showImportMessage("暂存失败，请稍后重试")
        } else {
            showImportMessage("仅 \(accepted)/\(urls.count) 项进入暂存队列")
        }
        return accepted > 0
    }
    func remove(_ selection: [HubFile]) {
        let files = selection.filter { items.contains($0) }
        guard !files.isEmpty else { return }
        let originalKey = key
        let alert = SettingsTheme.alert()
        alert.messageText = "移除 \(files.count) 个暂存副本？"
        let names = files.prefix(3).map(\.name).joined(separator: "、")
        let scope = mode == .local ? "原始文件会保留。" : "其他设备的暂存副本也将移除。原始文件和已拖出的文件会保留。"
        alert.informativeText = names + (files.count > 3 ? " 等" : "") + "\n" + scope
        alert.addButton(withTitle: "移除")
        alert.addButton(withTitle: "取消")
        alert.buttons.last?.keyEquivalent = "\u{1b}"
        NSApp.activate(ignoringOtherApps: true)
        guard alert.runModal() == .alertFirstButtonReturn, key == originalKey else { return }
        refresh()
        let current = files.filter { items.contains($0) }
        var queued = 0
        for file in current where mi_shelf_remove(file.id) != 0 { queued += 1 }
        if queued < current.count { showImportMessage("仅 \(queued)/\(current.count) 项进入移除队列") }
    }

    private func invite() {
        guard keyAvailable else { return }
        let alert = SettingsTheme.alert()
        alert.messageText = "邀请设备加入暂存区"
        alert.informativeText = "在另一台电脑点工具台左侧的星环，选择「工具台 → 管理共享 → 加入共享组」，输入下面的邀请密钥。持有密钥的同网设备能接收和移除组内所有暂存文件，请勿公开。"
        let code = NSTextField(labelWithString: key)
        code.font = .monospacedSystemFont(ofSize: 15, weight: .semibold)
        code.sizeToFit()
        alert.accessoryView = code
        alert.addButton(withTitle: "完成")
        alert.runModal()
    }

    private func join() {
        let alert = SettingsTheme.alert()
        alert.messageText = "加入共享组"
        alert.informativeText = "输入另一台电脑显示的 32 位邀请密钥。仅加入自己的可信设备组。切换后，原暂存区的文件会留在原处。"
        let code = NSSecureTextField(frame: NSRect(x: 0, y: 0, width: 338, height: 26))
        code.placeholderString = "邀请密钥"
        alert.accessoryView = code
        alert.window.initialFirstResponder = code
        alert.addButton(withTitle: "加入并同步")
        alert.addButton(withTitle: "取消")
        guard alert.runModal() == .alertFirstButtonReturn else { return }
        guard let group = Self.cleanKey(code.stringValue) else {
            let invalid = SettingsTheme.alert()
            invalid.messageText = "邀请密钥格式不正确"
            invalid.informativeText = "请核对另一台电脑上的 32 位密钥。"
            invalid.runModal()
            return
        }
        select(.group, secret: group)
    }

    func manage() {
        NSApp.activate(ignoringOtherApps: true)
        enum Choice: String {
            case pair = "与配对电脑同步", invite = "邀请其他设备", create = "创建新共享组"
            case join = "加入共享组", local = "仅本机暂存"
        }
        var choices = [Choice]()
        if keyAvailable { choices.append(.invite) }
        let binding = Self.binding
        if mode != .pair && Store.linkEnabled && !binding.isEmpty { choices.append(.pair) }
        choices.append(contentsOf: [.create, .join])
        if storedMode != .local { choices.append(.local) }
        let alert = SettingsTheme.alert()
        alert.messageText = "暂存区同步设置"
        alert.informativeText = "当前\(headline)。拖入后直接共享给同组设备，移除也会同步。仅与可信设备共享。暂存副本保留 7 天，切换分组不会转移原文件。\(mode == .group ? "切换前请记下本组密钥。" : "")"
        let menu = NSPopUpButton(frame: NSRect(x: 0, y: 0, width: 308, height: 26))
        menu.addItems(withTitles: choices.map { $0.rawValue })
        menu.menu?.appearance = SettingsTheme.appearance
        alert.accessoryView = menu
        alert.addButton(withTitle: "继续")
        alert.addButton(withTitle: "取消")
        guard alert.runModal() == .alertFirstButtonReturn, choices.indices.contains(menu.indexOfSelectedItem)
        else { return }
        switch choices[menu.indexOfSelectedItem] {
        case .local: select(.local)
        case .pair:
            if binding == Self.binding && Store.linkEnabled { select(.pair) }
        case .create:
            if let group = Self.cleanKey(Self.copy(mi_shelf_new_key())) {
                select(.group, secret: group)
                invite()
            }
        case .invite: invite()
        case .join: join()
        }
    }
}

// MARK: - Tools and presentation state

private extension ClipboardKind {
    var hubLabel: String {
        switch self {
        case .image: return "图片"
        case .text: return "文本"
        case .files: return "文件"
        }
    }
}

struct HubDisplayModel {
    var inputs: [InputSource] = []
    var currentCode: UInt16?
    var currentLabel: String = "未响应"
    var monitors: [String] = []
    var monitorIDs: [String] = []
    var selectedKey: String = ""
    var monIndex: Int = 0

    func sameDisplay(as other:HubDisplayModel) -> Bool {
        monIndex == other.monIndex && monitorIDs == other.monitorIDs && monitors == other.monitors &&
            selectedKey == other.selectedKey && inputs.map(\.code) == other.inputs.map(\.code)
    }
    // Presentation only. A unique match can label the shared display in
    // a picker without relaxing the one-monitor DDC routing guard.
    var sharedMonitorIndex: Int?
    /// 本机插在哪一路
    var selfCode: UInt16?
    /// 配对的那台电脑插在哪一路
    var peerCode: UInt16?
    /// 是否同时存在内建屏与外接屏（可收拢/扩展）
    var canMirror: Bool = false
    /// 外接屏当前是否已镜像到内建屏
    var isMirrored: Bool = false

    var headerTitle: String {
        if monitors.indices.contains(monIndex) { return monitors[monIndex] }
        return "显示器输入"
    }

    var selectedSeg: Int? {
        guard let c = currentCode else { return nil }
        return inputs.firstIndex { $0.code == c }
    }

    var shared = false
}

struct HubSnapshot {
    var model = HubDisplayModel()
    var online = false
    var peerAddress = ""
    var peerBinding = ""
    var files = [HubFile]()
    var sharing = "仅本机"
    var shelfStatus = ""
    var importNotice: String?
    var clipStatus = ""
    var currentClip: ClipboardKind?
    var canEnable = false
    var enabled: Int32 = 0
    var voiceEnabled = false
    var voiceVolume = 100

    // The local type belongs in the header hint only. It must never
    // influence the appearance or availability of a sync preference.
    var clipHeaderHint: String {
        guard let kind = currentClip else { return clipStatus }
        return kind.hubLabel + (clipStatus.isEmpty ? "" : " · " + clipStatus)
    }
    // Link.online is based on fresh authenticated HELLO messages. The
    // last advertised VCP value can persist, so require a unique physical
    // display identity and a matching visible input before lighting it.
    var onlinePeerCode: UInt16? {
        guard online, model.shared, model.monitors.indices.contains(model.monIndex),
              model.monitors.count == 1 || model.sharedMonitorIndex == model.monIndex,
              let code = model.peerCode, code != 0, model.inputs.contains(where:{ $0.code == code }) else { return nil }
        return code
    }
    var clipWarning: Bool {
        !canEnable || ["权限","允许","失败","无法","检查","不可用","不足","不支持","上限","未开启","请更新","最多"]
            .contains { clipStatus.contains($0) }
    }
}

enum HubAction: Equatable {
    case settings, connection, editLayout, dismiss
    case preferences(SettingsSection)
    case add, clear([HubFile]), export(HubFile), browse(Int), capacity
    case monitor(Int), source(UInt16), mirror, inputs(Int), toggle(ClipboardKind), voice
}

// Compact geometry shared by connector selectors and independent switches.
// All icon keys share a pitch. The board grows or shrinks by one key.
enum HubRail {
    static let height = CGFloat(MI_HUB_BAR_HEIGHT)
    static let radius = CGFloat(MI_HUB_BAR_RADIUS)
    static let keyHeight = CGFloat(MI_HUB_KEY_HEIGHT)
    static let keyRadius = CGFloat(MI_HUB_KEY_RADIUS)
    static let inset = CGFloat(MI_HUB_KEY_INSET)
    static let pitch = CGFloat(MI_HUB_PITCH)
    static let unit = CGFloat(MI_HUB_UNIT)
    static let lampInset = CGFloat(MI_HUB_LAMP_INSET)
    static let lampWidth = CGFloat(MI_HUB_LAMP_WIDTH)
    static let leading = CGFloat(MI_HUB_LEADING)
    static let trailing = CGFloat(MI_HUB_TRAILING)
    static let margin = CGFloat(MI_HUB_MARGIN)
    static let shoulder: CGFloat = 6
    static let center = height/2
    static let moduleTop = margin/2
    static let moduleHeight = height-2*moduleTop
    static let trackTop = height-margin/2-1
    static let markSize = CGFloat(MI_HUB_MARK_SIZE)
    static let clipScale = CGFloat(MI_HUB_CLIP_SCALE)
    static let clipTint = CGFloat(MI_HUB_CLIP_TINT)
    static let badgeOffset = CGPoint(x:9,y:-8.15)
    // Only the glyph defines its centre; lamps and numbering are overlays.
    static func glyphCenter(_ key: NSRect) -> CGPoint { CGPoint(x:key.midX,y:key.midY) }
    static func board(_ slot:NSRect) -> NSRect {
        NSRect(x:slot.minX+inset,y:slot.midY-keyHeight/2,width:slot.width-2*inset,height:keyHeight)
    }
    static func key(_ slot:NSRect, index:Int, count:Int) -> NSRect {
        let row = board(slot)
        guard index >= 0, index < count else { return .zero }
        return NSRect(x:row.minX+CGFloat(index)*pitch,y:row.minY,width:pitch,height:row.height)
    }
    static func pageSize(_ count: Int) -> Int { count > 4 ? 3 : 4 }

    // A wheel notch visits the adjacent boundary, including a one-port
    // module and the shorter stop at the end of an overflowing strip.
    static func wheelStop(_ layout: MIHubLayout, from offset: Double, forward: Bool) -> Double {
        var previous = 0.0
        for cell in 1...max(1,layout.units) {
            let next = mi_hub_clamp(layout,mi_hub_prefix(layout,cell))
            if forward && next > offset { return next }
            if !forward && next >= offset { return previous }
            previous = next
        }
        return forward ? layout.maxScroll : previous
    }
}

// Resolve the physical socket from its configured title before falling
// back to VCP codes. Some panels expose USB-C on the usual DP channel.
struct HubPort: Equatable {
    enum Family: Hashable { case dp, hdmi, usbC, dvi, vga, other }
    let family: Family
    var number: Int?
    private static let pattern = try! NSRegularExpression(
        pattern:#"(?i)(?<![a-z])(display[\s_‑–-]*port|dp|hdmi|usb[\s_‑–-]*c|type[\s_‑–-]*c|dvi|vga)(?![a-z])(?:[\s_#(‑–-]*([1-9])(?!\d|\.\d))?"#)
    private static func type(of input: InputSource, titan: Bool) -> (Family,Int?) {
        var named: Family?
        for text in [input.title,input.short] {
            let name = text as NSString
            guard let match = pattern.firstMatch(in:text,range:NSRange(location:0,length:name.length)) else { continue }
            let numbered = match.range(at:2).location != NSNotFound
            let token = name.substring(with:match.range(at:1)).uppercased()
            let family: Family
            switch token {
            case "VGA": family = .vga
            case "DVI": family = .dvi
            case "HDMI": family = .hdmi
            case "DP": family = .dp
            default: family = token.hasPrefix("DISPLAY") ? .dp : .usbC
            }
            if let named, named != family { break }
            named = family
            if numbered { return (family,Int(name.substring(with:match.range(at:2)))) }
        }
        if let named { return (named,nil) }
        switch input.code {
        case 1,2: return (.vga,nil)
        case 3,4: return (.dvi,nil)
        case 15 where titan: return (.usbC,nil)
        case 15,16: return (.dp,nil)
        case 17,18: return (.hdmi,nil)
        case 0x100: return (.usbC,nil)
        default: return (.other,nil)
        }
    }
    // Share the rendered socket family so a USB-C monitor reporting a DP
    // code is labelled correctly on a second computer. Keep the code intact.
    static func deviceCodes(_ inputs:[InputSource],monitorKey:String) -> [Int32] {
        guard (1...16).contains(inputs.count) else { return [] }
        var model = HubDisplayModel()
        model.inputs = inputs
        let ports = resolve(model,monitorKey:monitorKey)
        return zip(inputs,ports).map { item,port in
            let family:Int32
            switch port.family {
            case .dp: family = 1
            case .hdmi: family = 2
            case .usbC: family = 3
            default: family = 0
            }
            let ordinal = family == 0 ? 0 : Int32(port.number ?? 0)
            return Int32(item.code) | (family << 8) | (ordinal << 16)
        }
    }
    static func resolve(_ model: HubDisplayModel, monitorKey: String = "") -> [HubPort] {
        let title = model.headerTitle.uppercased()
        let titan = monitorKey.uppercased() == "LHC907D" || title.contains("LHC907D") || title.contains("泰坦军团")
        let sockets = model.inputs.map { type(of:$0,titan:titan) }
        var result = sockets.map { HubPort(family:$0.0,number:nil) }
        // Group across every page. Named HDMI 2 retains its physical
        // number even if HDMI 1 is listed second or on another page.
        let groups = Dictionary(grouping:sockets.indices,by:{ sockets[$0].0 })
        for group in groups.values where group.count > 1 {
            let counts = Dictionary(grouping:group.compactMap { sockets[$0].1 },by:{ $0 })
            var used = Set<Int>()
            for i in group {
                if let number = sockets[i].1, counts[number]?.count == 1 {
                    result[i].number = number
                    used.insert(number)
                }
            }
            var next = 1
            for i in group where result[i].number == nil {
                while used.contains(next) { next += 1 }
                result[i].number = next
                used.insert(next)
            }
        }
        return result
    }
}

// One driver per visible surface. Retain the link via a cancellation
// closure so macOS 12/13 never need to instantiate a macOS 14-only type.
// A relay lets the clock tear down even if its client closes mid-frame.
final class HubFrameClock: NSObject {
    private final class Relay: NSObject {
        let draw: (CFTimeInterval) -> Void
        private var previous: CFTimeInterval = 0
        init(_ draw: @escaping (CFTimeInterval) -> Void) { self.draw = draw }
        @objc func tick(_ sender: AnyObject) {
            if #available(macOS 14.0, *), let link = sender as? CADisplayLink {
                frame(link.targetTimestamp)
            } else { frame(CACurrentMediaTime()) }
        }
        func frame(_ target: CFTimeInterval) {
            previous = HubFrameClock.frameTime(now:CACurrentMediaTime(), target:target, previous:previous)
            draw(previous)
        }
    }

    // On mixed-refresh desktops AppKit can pace the main run loop's
    // display link at 60 Hz even for a 160 Hz external screen. Observe
    // only the display timestamps off-main. Keep at most one pending draw.
    @available(macOS 14.0, *)
    private final class FastFrames: NSObject, @unchecked Sendable {
        private let lock = NSLock()
        private var loop: CFRunLoop?
        private var stopped = false
        private var pending: CFTimeInterval?
        // The view and relay are accessed only from main. The link is
        // configured before thread startup and invalidated on its own loop.
        private weak var view: NSView?
        private let relay: Relay
        private var link: CADisplayLink!

        init(_ view: NSView, _ relay: Relay, range: CAFrameRateRange) {
            self.view = view
            self.relay = relay
            super.init()
            link = view.displayLink(target:self,selector:#selector(tick(_:)))
            link.preferredFrameRateRange = range
        }
        func start() {
            let thread = Thread { [self] in
                autoreleasepool {
                    lock.lock()
                    loop = CFRunLoopGetCurrent()
                    let cancelled = stopped
                    lock.unlock()
                    if !cancelled {
                        link.add(to:.current,forMode:.default)
                        CFRunLoopRun()
                    }
                    link.invalidate()
                    link = nil
                    lock.lock()
                    loop = nil
                    lock.unlock()
                }
            }
            thread.name = "OrbitHub.frames"
            thread.qualityOfService = .userInteractive
            thread.start()
        }
        func stop() {
            lock.lock()
            stopped = true
            let running = loop
            lock.unlock()
            if let running {
                // Works even if cancellation races the first run-loop entry.
                CFRunLoopPerformBlock(running,CFRunLoopMode.defaultMode.rawValue) {
                    CFRunLoopStop(CFRunLoopGetCurrent())
                }
                CFRunLoopWakeUp(running)
            }
        }
        @objc private func tick(_ link: CADisplayLink) {
            lock.lock()
            let submit = pending == nil && !stopped
            pending = link.targetTimestamp
            lock.unlock()
            if submit { DispatchQueue.main.async { [weak self] in self?.deliver() } }
        }
        private func deliver() {
            lock.lock()
            let time = stopped ? nil : pending
            pending = nil
            lock.unlock()
            guard let time, let view else { return }
            relay.frame(time)
            // A layer-backed child can have pending work even when its
            // enclosing window reports no damage. Flush only this view.
            if view.window?.isVisible == true { view.displayIfNeeded() }
        }
    }

    private var invalidate: (() -> Void)?
    var isRunning: Bool { invalidate != nil }
    static func interval(for rate: Int) -> TimeInterval {
        1.0 / Double(rate > 0 ? rate : 60)
    }
    // A frame callback may arrive early, late or twice for the same refresh.
    // Use presentation time, with a monotonic fallback for stale timestamps.
    static func frameTime(now: CFTimeInterval, target: CFTimeInterval, previous: CFTimeInterval) -> CFTimeInterval {
        max(previous, target.isFinite && target >= now && target - now < 0.1 ? target : now)
    }
    func start(on view: NSView, _ draw: @escaping (CFTimeInterval) -> Void) {
        guard !isRunning else { return }
        let relay = Relay(draw)
        let rate = view.window?.screen?.maximumFramesPerSecond ?? 0
        if #available(macOS 14.0, *) {
            if rate > 60, view.window?.isVisible == true, !ProcessInfo.processInfo.isLowPowerModeEnabled,
               ProcessInfo.processInfo.thermalState.rawValue < ProcessInfo.ThermalState.serious.rawValue {
                let peak = Float(rate)
                let frames = FastFrames(view,relay,range:CAFrameRateRange(minimum:60,maximum:peak,preferred:peak))
                invalidate = { frames.stop() }
                frames.start()
                return
            }
            let link = view.displayLink(target: relay, selector: #selector(Relay.tick(_:)))
            // Prefer the host screen's full cadence for these short transitions.
            // Leave room for variable refresh and the system's power policy.
            if rate > 0 {
                let peak = Float(rate)
                link.preferredFrameRateRange = CAFrameRateRange(minimum: min(60,peak), maximum: peak, preferred: peak)
            }
            invalidate = { link.invalidate() }
            link.add(to: .main, forMode: .common)
        } else {
            let timer = Timer(timeInterval: Self.interval(for:rate), target:relay,
                              selector:#selector(Relay.tick(_:)), userInfo:nil, repeats:true)
            invalidate = { timer.invalidate() }
            RunLoop.main.add(timer, forMode:.common)
        }
    }
    func stop() { invalidate?(); invalidate = nil }
    deinit { invalidate?() }
}

// The entire configured strip belongs to the toolbar, including the
// outermost pixel. Movement within one strip never restarts the delay.
struct HubTriggerDwell {
    enum Action { case open, schedule, wait }
    private(set) var frame: NSRect?
    mutating func sample(in screen:NSRect, dragging:Bool, dwelled:Bool) -> Action {
        if dragging { return .open }
        let start = frame != screen
        frame = screen
        if start { return .schedule }
        return dwelled ? .open : .wait
    }
}

// The wings precede the drop. Text arrives after the cutout has cleared
// it. Exit uses the same curves in reverse, so a mid-motion click is safe.
enum HubMotion {
    static let hoverDelay: TimeInterval = 0.065
    static let leaveDelay = TimeInterval(MI_HUB_LEAVE_MS) / 1000
    static let interactive: CGFloat = 0.95
    static let openDuration: TimeInterval = 0.245
    static let closeDuration: TimeInterval = 0.165
    static let resizeDuration: TimeInterval = 0.165
    static func boardWidth(from start: Double, to end: Double, at t: CGFloat) -> Double {
        // Even widths keep the centre fixed and the sockets pixel-aligned.
        let width = start + (end-start)*Double(phase(t,from:0,to:1))
        return (width/2).rounded()*2
    }

    // Reversals start exactly where the silhouette is now. Its remaining
    // travel time scales with distance, including a very short aborted reveal.
    static func duration(from start: CGFloat, to end: CGFloat) -> TimeInterval {
        Double(abs(end-start)) * (end > start ? openDuration : closeDuration)
    }
    static func fraction(elapsed: TimeInterval, duration: TimeInterval) -> CGFloat {
        guard duration > 0 else { return 1 }
        return CGFloat(min(1,max(0,elapsed/duration)))
    }
    static func travel(_ t: CGFloat, opening: Bool = true) -> CGFloat {
        // Spread already eases out at full width. On the way back, spend
        // more frames on the last few centimetres and land at zero speed.
        if !opening {
            let remaining = 1-t
            return 1-remaining*remaining*(1+0.4*t)
        }
        return t + (phase(t,from:0,to:1)-t)*0.35
    }
    static func easeOut(_ t: CGFloat) -> CGFloat {
        let p = 1-t
        return 1-p*p*p
    }
    static func phase(_ t: CGFloat, from: CGFloat, to: CGFloat) -> CGFloat {
        let p = min(1, max(0, (t-from)/(to-from)))
        return p*p*(3-2*p)
    }
    static func spread(_ t: CGFloat) -> CGFloat {
        // Let the wings pick up speed over the first few refreshes. A
        // plain cubic ease-out covered 7% of their travel on the first tick.
        let p = min(1,max(0,t/0.83)), q = 1-p
        return 1-q*q*q*q*(1+4*p)
    }
    static func settle(_ t: CGFloat) -> CGFloat {
        let p = min(1, max(0,t))-1
        return 1 + p*p*(1.42*p+0.42)
    }
    static func depth(_ t: CGFloat) -> CGFloat {
        // Ease into the downward motion after the horizontal lead, retaining
        // a small settling movement at the bottom.
        let p = min(1,max(0, (t-0.09)/0.91)), q = 1-p
        return 1-q*q*q*q*(1+4*p-11*p*p)
    }
    static func lift(_ t: CGFloat) -> CGFloat {
        phase(t, from:0, to:0.36) * (1-phase(t, from:0.36, to:1))
    }
}

// The level and the two travelling waves keep their momentum between wheel
// events. Solve in elapsed time so a trackpad can update faster than the screen.
struct HubVolumeMotion {
    static let duration: TimeInterval = 0.70

    private struct Spring {
        var value: CGFloat = 0
        var velocity: CGFloat = 0

        // Exact critically damped step, including a nonzero initial velocity.
        mutating func advance(_ dt: CGFloat, toward target: CGFloat, rate: CGFloat) {
            let gap = value - target
            let travel = (velocity + rate * gap) * dt
            let decay = exp(-rate * dt)
            value = target + (gap + travel) * decay
            velocity = (velocity - rate * travel) * decay
        }
    }

    private var level: Spring
    private var rising = Spring(), falling = Spring()
    private var target: CGFloat
    private var time: TimeInterval = 0
    private var end: TimeInterval = 0
    private var phase: CGFloat = 0

    init(_ fill: CGFloat) {
        level = Spring(value:fill)
        target = fill
    }

    var fill: CGFloat { level.value }
    var isFlat: Bool { rising.value + falling.value <= 0.08 }

    mutating func move(to next: CGFloat, at now: TimeInterval) {
        advance(to:now)
        let delta = next - target
        guard delta != 0 else { return }
        // Only add velocity. Reversing leaves both the waterline and its
        // previous wake intact while the new wave builds in the other direction.
        let impulse = min(90,abs(delta)*840)
        if delta > 0 { rising.velocity = min(120,rising.velocity + impulse) }
        else { falling.velocity = min(120,falling.velocity + impulse) }
        target = next
        end = now + Self.duration
    }

    mutating func advance(to now: TimeInterval) {
        // The display link can have sampled a little ahead of an input event.
        guard now > time else { return }
        if now >= end {
            self = Self(target)
        } else {
            let dt = CGFloat(now - time)
            level.advance(dt,toward:target,rate:36)
            rising.advance(dt,toward:0,rate:11)
            falling.advance(dt,toward:0,rate:11)
            phase += 12.5 * dt
        }
        time = now
    }

    // Each spatial component has zero mean. Scale the whole profile near
    // empty/full so neither edge is chopped off or changes the perceived level.
    func offset(at x: CGFloat, height: CGFloat, behind: Bool = false) -> CGFloat {
        let total = rising.value + falling.value
        guard !isFlat else { return 0 }
        let depth = min(fill,1-fill) * height
        // A late notch must not bring a nearly faded ripple back to life.
        let fade = HubMotion.phase(total,from:0.08,to:0.24)
        let amplitude = min(3.3,depth * 0.68) * tanh(total/3.3) * fade
        let angle = 2 * CGFloat.pi * x
        let p = phase - (behind ? 1.1 : 0)
        func wave(_ t:CGFloat) -> CGFloat {
            sin(angle - t) + 0.24 * cos(2*angle + 1.55*t)
        }
        let tilt = 0.18 * (rising.value - falling.value) * cos(angle/2)
        let profile = rising.value * wave(p) + falling.value * wave(-p) + tilt
        return amplitude * (behind ? 0.72 : 1) * profile / total
    }
}

final class HubPanel: NSPanel {
    private let material = NSVisualEffectView()
    private var hintPanel: NSPanel?
    private var lastHint: String?
    override var canBecomeMain: Bool { false }
    override var canBecomeKey: Bool { true }
    override func constrainFrameRect(_ frameRect: NSRect, to screen: NSScreen?) -> NSRect { frameRect }

    convenience init(surface: HubSurface, frame: NSRect) {
        self.init(contentRect: frame, styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
        isOpaque = false
        backgroundColor = .clear
        isReleasedWhenClosed = false
        hidesOnDeactivate = false
        isFloatingPanel = true
        hasShadow = false
        acceptsMouseMovedEvents = true
        animationBehavior = .none
        level = NSWindow.Level(rawValue: NSWindow.Level.statusBar.rawValue + 1)
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .ignoresCycle]
        appearance = NSAppearance(named: .darkAqua)
        // Only blur the silhouette. Keep the visual effect below the
        // controls so the mask never cuts off the external shadow.
        let host = NSView(frame: surface.frame)
        host.wantsLayer = true
        material.frame = host.bounds
        material.material = .hudWindow
        material.blendingMode = .behindWindow
        material.state = .active
        host.addSubview(material)
        contentView = host
        setFrame(frame, display: false)
        mount(surface)
    }

    // Reuse only the empty window and blur view. A fresh surface owns
    // all file references, targets, shortcuts and hover state on each show.
    func mount(_ surface: HubSurface) {
        material.frame = surface.frame
        contentView?.addSubview(surface)
        surface.backdrop = material
    }
    func detach(_ surface:HubSurface) {
        surface.stopAnimations()
        orderOut(nil)
        makeFirstResponder(nil)
        initialFirstResponder = nil
        updateHint(nil)
        hintPanel?.close()
        hintPanel = nil
        surface.removeFromSuperview()
        material.maskImage = nil
        material.isHidden = true
    }

    // Prime AppKit's window, symbol and text caches without ordering a
    // window on screen or touching the clipboard, shelf or event monitors.
    static func prepared(for anchor:HubAnchor, model:HubDisplayModel) -> HubPanel {
        let blank = HubSurface(anchor:anchor)
        blank.progress = 0
        let panel = HubPanel(surface:blank,frame:anchor.window)
        blank.snapshot = HubSnapshot(model:model)
        blank.prepareReveal()
        panel.detach(blank)
        return panel
    }

    // On a display without a notch there is no blank camera row for hints.
    // A separate, click-through label must not enlarge the hover target.
    func updateHint(_ text: String?) {
        guard lastHint != text else { return }
        lastHint = text
        guard let text, !text.isEmpty else {
            hintPanel?.orderOut(nil)
            return
        }
        let panel = hintPanel ?? NSPanel(contentRect: .zero, styleMask: [.borderless,.nonactivatingPanel],
                                         backing: .buffered, defer: false)
        if hintPanel == nil {
            panel.isReleasedWhenClosed = false
            panel.backgroundColor = .clear
            panel.isOpaque = false
            panel.hasShadow = false
            panel.hidesOnDeactivate = false
            panel.ignoresMouseEvents = true
            panel.animationBehavior = .none
            panel.level = level
            panel.collectionBehavior = [.canJoinAllSpaces,.fullScreenAuxiliary,.ignoresCycle]
            panel.contentView = NSView()
            panel.contentView?.wantsLayer = true
            panel.contentView?.layer?.cornerRadius = 14
            panel.contentView?.layer?.backgroundColor = NSColor(srgbRed:0.08,green:0.12,blue:0.17,alpha:0.97).cgColor
            hintPanel = panel
        }
        let label = NSTextField(labelWithString:text)
        label.font = .systemFont(ofSize:12,weight:.medium)
        label.textColor = .white
        label.alignment = .center
        label.lineBreakMode = .byTruncatingMiddle
        label.maximumNumberOfLines = 1
        label.sizeToFit()
        let width = min(frame.width,ceil(label.frame.width)+26)
        panel.setFrame(NSRect(x:floor(frame.midX-width/2),y:frame.minY-28,width:width,height:28),display:false)
        label.frame = NSRect(x:10,y:floor((28-label.frame.height)/2),width:width-20,height:label.frame.height)
        panel.contentView?.subviews = [label]
        panel.orderFrontRegardless()
    }

    override func close() {
        hintPanel?.close()
        hintPanel = nil
        super.close()
    }
}

final class HubSurface: NSView, NSDraggingSource {
    static let height: CGFloat = HubRail.height + 10 // lower shadow
    private let g = Glass(dark: true)
    private var ink: NSColor { g.color(0xf6f7fa) }
    private var muted: NSColor { g.color(0xc9d5e2) }
    private var accent: NSColor { g.color(0x78bdff) }
    private var mint: NSColor { g.color(0x62d9b1) }
    private var anchor: HubAnchor
    func containsTrigger(_ point: NSPoint, mode: HubHover, size: HubTriggerSize) -> Bool {
        anchor.hit(point, mode:mode, size:size)
    }
    private let camera: NSRect?
    private var inset: CGFloat { anchor.moduleInset }
    private var targets = [(NSRect, HubAction)]()
    private var tracking: NSTrackingArea?
    private var pointer: NSPoint?
    private var pressed: (action: HubAction, point: NSPoint)?
    private(set) var shelfStart: Int?
    private var inputStart = 0
    private var temporaryShelf = false
    private(set) var hoverHint: String?
    private var keyboardAction: HubAction?
    private var shelfIndex: Int32 {
        mi_hub_index(geometry.order, temporaryShelf ? HubModule.capacity.rawValue : HubModule.shelf.rawValue)
    }
    private var draggingIn = false
    private var dragWarningUntil: TimeInterval = 0
    private var draggingOut = false
    private var coolingAction: HubAction?
    private var coolingAmount: CGFloat = 0
    private var hotAction: HubAction?
    private var hotAmount: CGFloat = 0
    private var hovered: Int32?
    private var keyboardIndex: Int32?
    private var lastPageTurn: TimeInterval = 0
    private var snapTimer: Timer?
    private var destination: Double = 0
    private(set) var offset: Double = 0
    private var targetClip: NSRect?
    private var geometry: MIHubLayout { anchor.layout }
    private var slotCount: Int32 { geometry.count + max(0, geometry.visible - geometry.units) }
    private var viewport: NSRect {
        box(HubRail.shoulder+HubRail.leading, HubRail.moduleTop,
            CGFloat(geometry.width)-HubRail.leading-HubRail.trailing, HubRail.moduleHeight)
    }
    private var markRect: NSRect {
        box(HubRail.shoulder+(HubRail.leading-HubRail.keyHeight)/2,HubRail.margin,HubRail.keyHeight,HubRail.keyHeight)
    }
    private(set) var floatingHint: String?
    fileprivate weak var backdrop: NSVisualEffectView? { didSet { updateMask() } }
    private var overOrbit = false
    private var orbitHeat: CGFloat = 0
    private var warmth = [Int32: CGFloat]()
    private var selectedFiles = Set<String>()
    var isDragging: Bool { draggingIn || draggingOut }
    var showsClipboard: Bool { shows(.clipboard) }
    private func shows(_ module: HubModule) -> Bool {
        let index = mi_hub_index(geometry.order, module.rawValue)
        return index >= 0 && !section(index).intersection(viewport).isEmpty
    }
    private var releasingKey: HubAction?
    private var pressure: CGFloat = 0
    private var keyLevels = [ClipboardKind: CGFloat]()
    private var voiceLevel: CGFloat?
    private var volumeTimer: Timer?
    private var volumeGesture: Bool?
    private var volumeRemainder: CGFloat = 0
    private var volumeMotion: HubVolumeMotion?
    var volumeFill: CGFloat? { volumeMotion?.fill }
    var onVoiceVolume: ((Int) -> Void)?
    private var ports = [HubPort]()
    private var monitorKey = ""
    private var sourceLevels = [UInt16:CGFloat]()
    private var pageTravel: CGFloat = 0
    private(set) var trackingMenu = false
    var snapshot = HubSnapshot() {
        didSet {
            let old = oldValue.model, model = snapshot.model
            if old.inputs.count != model.inputs.count || old.inputs.isEmpty {
                fitInputs(model.inputs.count)
            }
            let changed = !old.sameDisplay(as:model)
            let limit = HubRail.pageSize(model.inputs.count)
            let portsChanged = changed || monitorKey != Store.selectedKey ||
                old.inputs.map(\.title) != model.inputs.map(\.title) || old.inputs.map(\.short) != model.inputs.map(\.short)
            if portsChanged {
                monitorKey = Store.selectedKey
                ports = HubPort.resolve(model,monitorKey:monitorKey)
            }
            if old.currentCode != model.currentCode || changed {
                let page = ((model.selectedSeg ?? 0)/limit)*limit
                if changed || page != inputStart || model.selectedSeg == nil { stopSourceMotion() }
                else if let selected = model.selectedSeg, let previous = old.selectedSeg {
                    animateSource(from:old.inputs[previous].code,to:model.inputs[selected].code)
                }
                inputStart = page
            }
            if changed { targets.removeAll(keepingCapacity:true) }
            if changed || oldValue.peerAddress != snapshot.peerAddress || oldValue.peerBinding != snapshot.peerBinding ||
                oldValue.canEnable != snapshot.canEnable {
                pressed = nil
                keyboardAction = nil
            }
            if let first = shelfStart, first >= snapshot.files.count {
                let step = shelfIndex < 0 ? 1 : shelfStep(in:section(shelfIndex).intersection(viewport))
                shelfStart = max(0,snapshot.files.count-1)/step*step
            }
            if !selectedFiles.isEmpty { selectedFiles.formIntersection(snapshot.files.map(\.id)) }
            if oldValue.enabled != snapshot.enabled { animateKeyLevels(from: oldValue.enabled) }
            let voiceChanged = oldValue.voiceEnabled != snapshot.voiceEnabled
            if voiceChanged {
                hideVolume()
                if pressed?.action == .voice { pressed = nil }
                animateVoice(from: oldValue.voiceEnabled)
            }
            if oldValue.voiceVolume != snapshot.voiceVolume {
                // A settings slider and the wheel can update the same value.
                // Keep a visible level in sync without opening it from Settings.
                if volumeMotion != nil {
                    let start = CACurrentMediaTime()
                    let duration = HubVolumeMotion.duration
                    volumeMotion?.move(to:CGFloat(snapshot.voiceVolume)/100,at:start)
                    animate(.volume,for:duration) { [weak self] t in
                        self?.volumeMotion?.advance(to:start + Double(t) * duration)
                    }
                }
                needsDisplay = true
            }
            // The model poll is independent of the frame clock. Refreshing
            // an unchanged snapshot must not repaint a stationary toolbar.
            let warningExpired = dragWarningUntil > 0 && ProcessInfo.processInfo.systemUptime >= dragWarningUntil
            if warningExpired { dragWarningUntil = 0 }
            let sourcesChanged = portsChanged || old.currentCode != model.currentCode ||
                old.currentLabel != model.currentLabel || old.selfCode != model.selfCode ||
                oldValue.onlinePeerCode != snapshot.onlinePeerCode
            let shelfChanged = oldValue.files != snapshot.files || oldValue.sharing != snapshot.sharing ||
                oldValue.importNotice != snapshot.importNotice || oldValue.shelfStatus != snapshot.shelfStatus
            let linkChanged = oldValue.online != snapshot.online || oldValue.peerAddress != snapshot.peerAddress ||
                oldValue.enabled != snapshot.enabled || oldValue.canEnable != snapshot.canEnable ||
                oldValue.clipStatus != snapshot.clipStatus || oldValue.currentClip != snapshot.currentClip
            if sourcesChanged || shelfChanged || linkChanged || voiceChanged || warningExpired ||
                reducedTransparency != NSWorkspace.shared.accessibilityDisplayShouldReduceTransparency {
                discardReveal()
                needsDisplay = true
            }
        }
    }
    var onAction: ((HubAction) -> Void)?
    var onDrop: (([URL]) -> Bool)?
    fileprivate var onReentry: (() -> Void)?
    var message: String? {
        didSet {
            if message != oldValue {
                discardReveal()
                needsDisplay = true
            }
        }
    }
    var progress: CGFloat = 1 {
        didSet {
            guard oldValue != progress else { return }
            outline = nil
            let interactive = progress >= HubMotion.interactive
            if interactive != (oldValue >= HubMotion.interactive) {
                if !interactive { hideVolume() }
                if interactive || revealStage == nil {
                    discardReveal()
                    updateMask()
                }
            }
            if revealStage == nil { needsDisplay = true }
        }
    }
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    init(anchor: HubAnchor) {
        self.anchor = anchor
        camera = anchor.camera
        super.init(frame: NSRect(origin: .zero, size: anchor.window.size))
        bounds = anchor.canvas
        registerForDraggedTypes([.fileURL])
    }
    required init?(coder: NSCoder) { fatalError() }

    // A change of display may add or remove ports. Resize the board and
    // window around the same anchor, keeping every icon at its native size.
    private var resizing: Bool { transitions[.resize] != nil }
    private func fitInputs(_ count: Int) {
        let old = geometry
        guard old.inputs != Int32(count) else { return }
        transitions[.resize] = nil
        let modules = HubModules(order:old.order,shelfUnits:old.shelfUnits)
        let index = mi_hub_index(old.order,HubModule.display.rawValue)
        let visible = index >= 0 && viewport.contains(section(index))
        let goal = anchor.configured(modules,inputCount:count)
        let layout = goal.layout
        guard index >= 0, old.displayWidth != layout.displayWidth else {
            anchor = goal
            return
        }
        snapTimer?.invalidate()
        snapTimer = nil
        transitions[.scroll] = nil
        let keepRight = old.maxScroll > 0 && offset == old.maxScroll
        var next = keepRight ? layout.maxScroll : mi_hub_snap(layout,offset)
        if visible { next = mi_hub_reveal(layout,index,next) }
        offset = next
        destination = next
        pressed = nil
        keyboardAction = nil
        targets.removeAll(keepingCapacity:true)
        hotAction = nil
        coolingAction = nil
        toolTip = nil
        (window as? HubPanel)?.updateHint(nil)
        guard old.maxScroll == 0, layout.maxScroll == 0, progress == 1,
              window?.isVisible == true, !isDragging, g.motion else {
            applyGeometry(goal)
            return
        }
        anchor = goal.sized(old.displayWidth)
        animate(.resize, for:HubMotion.resizeDuration) { [weak self] t in
            guard let self else { return }
            let width = HubMotion.boardWidth(from:old.displayWidth,to:layout.displayWidth,at:t)
            if t >= 1 { self.applyGeometry(goal) }
            else if self.geometry.displayWidth != width { self.applyGeometry(goal.sized(width)) }
        }
    }

    private func applyGeometry(_ newAnchor: HubAnchor) {
        hideVolume()
        anchor = newAnchor
        let area = anchor.window
        if let panel = window as? HubPanel {
            if panel.frame != area { panel.setFrame(area,display:false) }
        } else if let window, window.contentView === self {
            window.setContentSize(area.size)
        }
        frame = NSRect(origin:.zero,size:area.size)
        bounds = anchor.canvas
        backdrop?.frame = frame
        backdrop?.maskImage = nil
        discardReveal()
        outline = nil
        updateMask()
        if pointer != nil, let window, window.isVisible {
            pointer = convert(window.mouseLocationOutsideOfEventStream,from:nil)
        }
        needsDisplay = true
    }

    // All simultaneous transitions share one frame, one clock read and one
    // invalidation. A new target replaces the pending track in-place.
    private enum Track: CaseIterable { case reveal, resize, scroll, hover, release, source, levels, voice, volume, page }
    private struct Transition {
        let began: CFTimeInterval
        let duration: TimeInterval
        let update: (CGFloat) -> Void
    }
    private let clock = HubFrameClock()
    private var transitions = [Track:Transition]()

    private func animate(_ track: Track, for duration: TimeInterval, _ update: @escaping (CGFloat) -> Void) {
        guard window?.isVisible == true, g.motion, duration > 0 else {
            transitions[track] = nil
            update(1)
            needsDisplay = true
            if transitions.isEmpty { clock.stop() }
            return
        }
        transitions[track] = Transition(began:CACurrentMediaTime(),duration:duration,update:update)
        clock.start(on:self) { [weak self] time in self?.advance(at:time) }
    }
    private func advance(at now: CFTimeInterval) {
        let motion = g.motion
        for track in Track.allCases {
            guard let step = transitions[track] else { continue }
            let t = motion ? HubMotion.fraction(elapsed:now-step.began,duration:step.duration) : 1
            if t >= 1 { transitions[track] = nil }
            step.update(t)
        }
        if revealStage == nil { needsDisplay = true }
        if transitions.isEmpty { clock.stop() }
    }
    fileprivate func stopAnimations() {
        snapTimer?.invalidate()
        snapTimer = nil
        hideVolume()
        transitions.removeAll()
        discardReveal()
        clock.stop()
    }
    fileprivate func reveal(_ open: Bool, finished: @escaping () -> Void) {
        let start = progress, end: CGFloat = open ? 1 : 0
        let duration = HubMotion.duration(from:start,to:end)
        if #available(macOS 14, *), window?.isVisible == true, g.motion, duration > 0,
           !isDragging, !resizing {
            compositeReveal(from:start,to:end,duration:duration)
        }
        animate(.reveal, for:duration) { [weak self] fraction in
            guard let self else { return }
            self.progress = fraction >= 1 ? end : start+(end-start)*HubMotion.travel(fraction,opening:open)
            if fraction >= 1 {
                self.discardReveal()
                self.updateMask()
                finished()
            }
        }
    }

    // Reduce Motion keeps the change in contrast but skips the physical motion.
    private func releaseKey(_ action: HubAction) {
        switch action {
        case .source, .export, .toggle, .voice, .add, .browse, .inputs, .settings: break
        default: return
        }
        releasingKey = action
        pressure = 1
        animate(.release, for:0.14) { [weak self] t in
            self?.pressure = 1-HubMotion.settle(t)
            if t >= 1 { self?.releasingKey = nil }
        }
    }

    private func stopSourceMotion() {
        transitions[.source] = nil
        sourceLevels.removeAll()
    }
    private func animateSource(from previous: UInt16, to selected: UInt16) {
        let initial = sourceLevels.isEmpty ? [previous:CGFloat(1)] : sourceLevels
        stopSourceMotion()
        guard progress == 1 else { return }
        sourceLevels = initial
        sourceLevels[selected] = initial[selected] ?? 0
        animate(.source, for:0.18) { [weak self] fraction in
            guard let self else { return }
            let t = HubMotion.phase(fraction,from:0,to:1)
            // Only fade between actual sources. Crossing an intervening
            // socket never lights it up.
            for (code,level) in initial { self.sourceLevels[code] = level*(1-t) }
            self.sourceLevels[selected] = t+(initial[selected] ?? 0)*(1-t)
            if t >= 1 { self.sourceLevels.removeAll() }
        }
    }
    private func turnShelf(to first:Int) {
        let shift: CGFloat = first > (shelfStart ?? 0) ? 5 : -5
        shelfStart = first
        pageTravel = shift
        animate(.page, for:0.15) { [weak self] t in
            self?.pageTravel = shift*(1-HubMotion.easeOut(t))
        }
    }

    private func animateVoice(from previous: Bool) {
        guard progress == 1, shows(.voice) else {
            transitions[.voice] = nil
            voiceLevel = nil
            return
        }
        let origin = voiceLevel ?? (previous ? 1 : 0)
        let target: CGFloat = snapshot.voiceEnabled ? 1 : 0
        voiceLevel = origin
        animate(.voice, for:0.18) { [weak self] fraction in
            let t = HubMotion.phase(fraction,from:0,to:1)
            self?.voiceLevel = t >= 1 ? nil : origin+(target-origin)*t
        }
    }
    private func animateKeyLevels(from oldMask: Int32) {
        guard progress == 1, showsClipboard else {
            transitions[.levels] = nil
            keyLevels.removeAll()
            return
        }
        // A second click reverses the fade from the currently visible shade.
        for kind in ClipboardKind.allCases where keyLevels[kind] == nil {
            keyLevels[kind] = oldMask & kind.rawValue != 0 ? 1 : 0
        }
        let origins = keyLevels
        animate(.levels, for:0.18) { [weak self] fraction in
            guard let self else { return }
            let t = HubMotion.phase(fraction,from:0,to:1)
            for kind in ClipboardKind.allCases {
                let target: CGFloat = self.snapshot.enabled & kind.rawValue != 0 ? 1 : 0
                let origin = origins[kind] ?? target
                self.keyLevels[kind] = origin+(target-origin)*t
            }
            if t >= 1 { self.keyLevels.removeAll() }
        }
    }

    private func updateHover() {
        guard progress >= HubMotion.interactive else { return }
        let next = hit(viewport) ? (0..<slotCount).first { hit(section($0)) } : nil
        let orbit = hit(markRect)
        let action = pointer.flatMap { self.action(at: $0) }
        if action != .voice { hideVolume() }
        let changed = action != hotAction
        guard next != hovered || orbit != overOrbit || changed else { return }
        needsDisplay = true
        if changed {
            let initial = action == coolingAction ? coolingAmount : 0
            coolingAction = hotAction
            coolingAmount = hotAmount
            hotAction = action
            hotAmount = initial
            if case .export(let file)? = action { toolTip = file.name }
            else { toolTip = nil }
        }
        hovered = next
        overOrbit = orbit
        let heat = hotAmount, cool = coolingAmount, mark = orbitHeat, start = warmth
        animate(.hover, for:0.145) { [weak self] fraction in
            guard let self else { return }
            let t = HubMotion.easeOut(fraction)
            self.hotAmount = heat+(1-heat)*t
            self.coolingAmount = cool*(1-t)
            if fraction >= 1 { self.coolingAction = nil }
            for item in 0..<self.slotCount {
                let goal: CGFloat = item == next ? 1 : 0
                let old = start[item] ?? 0
                self.warmth[item] = old+(goal-old)*t
            }
            self.orbitHeat = mark+((orbit ? 1 : 0)-mark)*t
        }
    }
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(rect: .zero, options: [.activeAlways, .inVisibleRect, .mouseMoved,
                                                       .mouseEnteredAndExited], owner: self, userInfo: nil)
        addTrackingArea(area)
        tracking = area
    }
    override func mouseEntered(with event: NSEvent) {
        onReentry?()
        mouseMoved(with: event)
    }
    override func mouseMoved(with event: NSEvent) {
        if pointer == nil && keyboardAction != nil { needsDisplay = true }
        pointer = convert(event.locationInWindow, from: nil)
        updateHover()
    }
    override func mouseExited(with event: NSEvent) { pointer = nil; updateHover(); needsDisplay = true }
    private func hit(_ box: NSRect) -> Bool {
        guard let pointer, targetClip?.contains(pointer) != false else { return false }
        return box.contains(pointer)
    }
    private func highlight(_ action: HubAction, in rect: NSRect, radius: CGFloat) {
        guard hit(rect) else { return }
        let fraction = hotAction == action ? hotAmount : 1
        g.flat(rect,radius,g.color(0xffffff,0.07*fraction))
    }
    private func target(_ rect: NSRect, _ action: HubAction, hint: String? = nil) {
        guard !resizing else { return }
        let clipped = targetClip.map { rect.intersection($0) } ?? rect
        guard !clipped.isEmpty else { return }
        targets.append((clipped, action))
        if hit(clipped) || (keyboardAction == action && pointer == nil) { hoverHint = hint }
    }
    func action(at point: NSPoint) -> HubAction? {
        guard !resizing, progress >= HubMotion.interactive else { return nil }
        return targets.last { $0.0.contains(point) }?.1
    }
    override func mouseDown(with event: NSEvent) {
        guard !resizing else { return }
        hideVolume()
        if event.modifierFlags.contains(.control) { rightMouseDown(with:event); return }
        let p = convert(event.locationInWindow, from: nil)
        keyboardIndex = nil
        keyboardAction = nil
        pressed = action(at: p).map { ($0, p) }
        if pressed == nil { selectedFiles.removeAll() }
        needsDisplay = true
    }
    override func mouseUp(with event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        defer { pressed = nil; needsDisplay = true }
        guard let pressed, action(at: p) == pressed.action else { return }
        activate(pressed.action, extending: event.modifierFlags.contains(.command), doubleClick: event.clickCount > 1)
    }
    private var selection: [HubFile] { snapshot.files.filter { selectedFiles.contains($0.id) } }
    private func activate(_ action: HubAction, extending: Bool = false, doubleClick: Bool = false) {
        releaseKey(action)
        switch action {
        case .browse(let first):
            turnShelf(to:first)
            keyboardAction = nil
        case .inputs(let first):
            stopSourceMotion()
            inputStart = first
            keyboardAction = nil
        case .capacity:
            if temporaryShelf {
                temporaryShelf = false
                selectedFiles.removeAll()
                shelfStart = nil
                keyboardAction = nil
            } else { showShelf(animated: true, first: shelfStart) }
        case .export(let file):
            guard snapshot.files.contains(file) else { return }
            if extending {
                if !selectedFiles.insert(file.id).inserted { selectedFiles.remove(file.id) }
            } else if doubleClick {
                NSWorkspace.shared.activateFileViewerSelecting([file.url])
            } else { selectedFiles = [file.id] }
        default: onAction?(action)
        }
        needsDisplay = true
    }
    var monitorActions: [(title:String,action:HubAction)] {
        let model = snapshot.model
        guard model.monitors.count > 1 else { return [] }
        return model.monitors.enumerated().map { n,name in
            let duplicate = model.monitors.indices.contains { $0 != n && model.monitors[$0] == name }
            let title = name.isEmpty ? "显示器 \(n+1)" : (duplicate ? "\(n+1)  " + name : name)
            let suffix = n == model.sharedMonitorIndex ? " · 共享" : ""
            return (title + suffix,HubAction.monitor(n))
        }
    }

    // Secondary actions stay available without stealing space from the
    // four one-click inputs. The menu also works on keyboards via Shift-F10.
    func contextActions(at p: NSPoint) -> [(title:String, action:HubAction)] {
        guard viewport.contains(p), let i = (0..<slotCount).first(where:{ section($0).contains(p) }) else { return [] }
        var results = [(title:String,action:HubAction)]()
        switch module(at:i) {
        case .display:
            let model = snapshot.model
            results.append(contentsOf:monitorActions)
            if model.canMirror {
                results.append((model.isMirrored ? "恢复扩展桌面" : "镜像到内建屏",.mirror))
            }
            results.append(("显示器设置",.preferences(.display)))
        case .shelf:
            if case .export(let file)? = action(at:p) {
                let items = selectedFiles.contains(file.id) ? selection : [file]
                results.append(("移除 \(items.count) 个暂存副本",.clear(items)))
            }
            results.append(("添加文件",.add))
            if temporaryShelf { results.append(("返回暂存容量",.capacity)) }
            results.append(("暂存区设置",.preferences(.files)))
        case .clipboard: results.append(("剪贴板与文件",.preferences(.files)))
        case .voice: results.append(("语音播报设置",.preferences(.general)))
        case .device:
            results.append(("设备与同步",.connection))
            results.append(("键鼠切换",.preferences(.handoff)))
        default: break
        }
        results.append(("编辑模块布局",.editLayout))
        results.append(("工具台设置",.preferences(.hub)))
        return results
    }
    private var chosenCommand: Int?
    @objc private func chooseCommand(_ item: NSMenuItem) { chosenCommand = item.tag }
    private func showMenu(at point:NSPoint) {
        guard !trackingMenu, !isDragging, !resizing, progress >= HubMotion.interactive else { return }
        let commands = contextActions(at:point)
        guard !commands.isEmpty else { return }
        hideVolume()
        let menu = SettingsTheme.menu()
        menu.font = NSFont.menuFont(ofSize:12)
        let originalDisplay = snapshot.model
        for (index,command) in commands.enumerated() {
            if index > 0, index == originalDisplay.monitors.count, case .monitor = commands[0].action {
                menu.addItem(.separator())
            }
            let item = menu.addItem(withTitle:command.title,action:#selector(chooseCommand(_:)),keyEquivalent:"")
            if case .monitor(let selected) = command.action, snapshot.model.monIndex == selected { item.state = .on }
            item.target = self
            item.tag = index
        }
        pressed = nil
        chosenCommand = nil
        trackingMenu = true
        menu.popUp(positioning:nil,at:point,in:self)
        trackingMenu = false
        if let index = chosenCommand, commands.indices.contains(index), window?.isVisible == true {
            if case .monitor(let indexValue) = commands[index].action {
                guard originalDisplay.sameDisplay(as:snapshot.model), indexValue != snapshot.model.monIndex else { return }
            }
            activate(commands[index].action)
        }
    }
    override func rightMouseDown(with event: NSEvent) {
        showMenu(at:convert(event.locationInWindow,from:nil))
    }
    // When the shelf is absent, an explicit click on capacity borrows just
    // that slot for this session. Never change the saved module layout.
    func showShelf(animated: Bool, first: Int? = nil) {
        if shelfIndex < 0 && mi_hub_index(geometry.order, HubModule.capacity.rawValue) >= 0 {
            temporaryShelf = true
        }
        guard shelfIndex >= 0 else { return }
        shelfStart = first
        focus(shelfIndex, animated: animated)
    }
    override func cancelOperation(_ sender: Any?) { onAction?(.dismiss) }
    private func module(at index: Int32) -> HubModule? {
        if temporaryShelf && index == shelfIndex { return .shelf }
        return HubModule(rawValue: mi_hub_id(geometry.order, index))
    }
    private func setOffset(_ value: Double) {
        guard value != offset else { return }
        hideVolume()
        offset = value
        pressed = nil
        updateHover()
        needsDisplay = true
    }
    private func scroll(to goal: Double, animated: Bool) {
        snapTimer?.invalidate()
        snapTimer = nil
        destination = mi_hub_clamp(geometry, goal)
        let start = offset
        guard animated, destination != start else {
            transitions[.scroll] = nil
            setOffset(destination)
            return
        }
        animate(.scroll, for:0.17) { [weak self] t in
            guard let self else { return }
            let eased = Double(HubMotion.easeOut(t))
            self.setOffset(t >= 1 ? self.destination : start+(self.destination-start)*eased)
        }
    }
    func scroll(horizontal: CGFloat, vertical: CGFloat, precise: Bool) {
        let delta = abs(horizontal) > abs(vertical) ? horizontal : vertical
        guard delta != 0, geometry.maxScroll > 0, !isDragging else { return }
        keyboardIndex = nil
        keyboardAction = nil
        if !precise {
            scroll(to:HubRail.wheelStop(geometry,from:destination,forward:delta < 0),animated:true)
            return
        }
        scroll(to:offset-Double(delta),animated:false)
        let timer = Timer(timeInterval: 0.155, repeats: false) { [weak self] _ in
            self?.settleScroll(animated: true)
        }
        snapTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    // Outside the voice key the strip owns both axes. Once every module
    // fits, the same gesture pages through the visible file shelf.
    func scrollShelf(delta: CGFloat, timestamp: TimeInterval) {
        guard geometry.maxScroll == 0, shelfIndex >= 0, !isDragging,
              delta != 0, timestamp-lastPageTurn > 0.32 else { return }
        let step = shelfStep(in:section(shelfIndex))
        let next = max(0,(shelfStart ?? 0) + (delta > 0 ? -step : step))
        guard next != (shelfStart ?? 0), next < snapshot.files.count else { return }
        pressed = nil
        activate(.browse(next))
        lastPageTurn = timestamp
    }
    func settleScroll(animated: Bool) {
        snapTimer?.invalidate()
        snapTimer = nil
        let goal = mi_hub_snap(geometry,destination)
        if goal != destination || !animated { scroll(to: goal, animated: animated) }
        needsDisplay = true
    }
    override func scrollWheel(with event: NSEvent) {
        wheel(at:convert(event.locationInWindow,from:nil),x:event.scrollingDeltaX,y:event.scrollingDeltaY,
              precise:event.hasPreciseScrollingDeltas,phase:event.phase,momentum:event.momentumPhase,
              inverted:event.isDirectionInvertedFromDevice,timestamp:event.timestamp)
    }

    func wheel(at point:NSPoint, x:CGFloat, y:CGFloat, precise:Bool, phase:NSEvent.Phase = [],
               momentum:NSEvent.Phase = [], inverted:Bool = false, timestamp:TimeInterval) {
        guard !resizing, !isDragging, !trackingMenu, progress >= HubMotion.interactive else { return }
        // Lock a trackpad gesture to its first moving axis and target. A
        // strip scrolling underneath the pointer cannot become a volume dial.
        let overVoice = action(at:point) == .voice && pressed == nil && transitions[.scroll] == nil && snapTimer == nil
        if momentum.isEmpty {
            if phase.contains(.began) || phase.contains(.mayBegin) {
                volumeGesture = nil
                volumeRemainder = 0
            }
            if phase.contains(.cancelled) || phase.contains(.ended) { return }
            guard x != 0 || y != 0 else { return }
            if phase.isEmpty || volumeGesture == nil { volumeGesture = overVoice && abs(y) > abs(x) }
            if volumeGesture == true {
                guard overVoice else { hideVolume(); return }
                guard abs(y) > abs(x) else { return }
                pointer = point
                let delta = inverted ? -y : y
                // A physical notch is one step regardless of wheel acceleration.
                // High-resolution devices accumulate fractions of a percentage.
                if precise { volumeRemainder += delta/3 }
                else { volumeRemainder = delta > 0 ? 5 : -5 }
                let step = Int(max(-100,min(100,volumeRemainder)))
                volumeRemainder -= CGFloat(step)
                adjustVolume(by:step)
                return
            }
            hideVolume()
        } else if volumeGesture == true { return }
        if geometry.maxScroll == 0 {
            guard momentum.isEmpty else { return }
            scrollShelf(delta:abs(x)>abs(y) ? x : y, timestamp:timestamp)
            return
        }
        scroll(horizontal:x, vertical:y, precise:precise)
    }

    private func adjustVolume(by step:Int) {
        let old = snapshot.voiceVolume
        let next = max(0,min(100,old + step))
        if (next == 0 && volumeRemainder < 0) || (next == 100 && volumeRemainder > 0) {
            volumeRemainder = 0
        }
        if volumeMotion == nil { volumeMotion = HubVolumeMotion(CGFloat(old)/100); needsDisplay = true }
        if old != next {
            snapshot.voiceVolume = next
            onVoiceVolume?(next)
        }
        volumeTimer?.invalidate()
        let timer = Timer(timeInterval:1.2,repeats:false) { [weak self] _ in self?.hideVolume() }
        volumeTimer = timer
        RunLoop.main.add(timer,forMode:.common)
    }

    private func hideVolume() {
        guard volumeMotion != nil else { return }
        volumeTimer?.invalidate()
        volumeTimer = nil
        volumeMotion = nil
        volumeRemainder = 0
        transitions[.volume] = nil
        if transitions.isEmpty { clock.stop() }
        needsDisplay = true
    }

    #if HUB_PREVIEW
    func expirePreviewVolume() { volumeTimer?.fire() }
    #endif
    private func focus(_ index: Int32, animated: Bool = true) {
        keyboardIndex = index
        keyboardAction = index == -1 ? .settings : nil
        if index >= 0 { scroll(to:mi_hub_reveal(geometry,index,offset),animated:animated) }
        needsDisplay = true
    }
    // Left/right and Tab visit modules, up/down cycle the actual live
    // controls in that module. Never activate a stale control after a refresh.
    private var focusedActions: [HubAction] {
        guard let index = keyboardIndex else { return [] }
        if index == -1 { return [.settings] }
        let area = section(index)
        var result = [HubAction]()
        for (rect, action) in targets where area.contains(NSPoint(x:rect.midX,y:rect.midY)) {
            if !result.contains(action) { result.append(action) }
        }
        return result
    }
    override func keyDown(with event: NSEvent) {
        guard !isDragging, (!resizing && progress >= HubMotion.interactive) || event.keyCode == UInt16(kVK_Escape) else { return }
        switch event.keyCode {
        case UInt16(kVK_F10) where event.modifierFlags.contains(.shift):
            let area = targets.first(where:{ $0.1 == keyboardAction })?.0 ?? section(keyboardIndex ?? 0)
            showMenu(at:NSPoint(x:area.midX,y:area.midY))
        case UInt16(kVK_ANSI_Comma) where event.modifierFlags.contains(.command): onAction?(.settings)
        case UInt16(kVK_Escape): onAction?(.dismiss)
        case UInt16(kVK_Delete), UInt16(kVK_ForwardDelete):
            if !selectedFiles.isEmpty, !event.isARepeat { onAction?(.clear(selection)) }
        case UInt16(kVK_Return), UInt16(kVK_Space):
            guard !event.isARepeat, offset == destination else { return }
            if let action = keyboardAction, focusedActions.contains(action) {
                activate(action, extending: event.modifierFlags.contains(.command))
            } else if keyboardIndex == nil { focus(0) }
            else { keyboardAction = focusedActions.first; needsDisplay = true }
        case UInt16(kVK_DownArrow), UInt16(kVK_UpArrow):
            if keyboardIndex == nil { focus(0) }
            let actions = focusedActions
            guard !actions.isEmpty else { return }
            let back = event.keyCode == UInt16(kVK_UpArrow)
            let previous = keyboardAction.flatMap { actions.firstIndex(of: $0) } ?? (back ? 0 : -1)
            keyboardAction = actions[(previous+actions.count+(back ? -1 : 1)) % actions.count]
            needsDisplay = true
        case UInt16(kVK_LeftArrow), UInt16(kVK_RightArrow), UInt16(kVK_Tab):
            let back = event.keyCode == UInt16(kVK_LeftArrow) ||
                (event.keyCode == UInt16(kVK_Tab) && event.modifierFlags.contains(.shift))
            let index = keyboardIndex ?? (back ? 0 : -1)
            // -1 is the fixed Orbit settings control and never scrolls.
            let next = index + (back ? -1 : 1)
            focus(next < -1 ? slotCount-1 : next >= slotCount ? -1 : next)
        default: super.keyDown(with: event)
        }
    }

    // A hidden and potentially shared shelf never accepts implicit drops.
    var allowsDrop: Bool { shelfIndex >= 0 }
    private func accept(_ info: NSDraggingInfo) -> NSDragOperation {
        guard !draggingOut, info.draggingSourceOperationMask.contains(.copy),
              info.draggingPasteboard.types?.contains(.fileURL) == true else { return [] }
        guard allowsDrop else {
            dragWarningUntil = ProcessInfo.processInfo.systemUptime+1.5
            needsDisplay = true
            return []
        }
        if !draggingIn {
            settleScroll(animated: false)
            scroll(to: mi_hub_reveal(geometry, shelfIndex, offset), animated: false)
        }
        draggingIn = true
        needsDisplay = true
        return .copy
    }
    override func draggingEntered(_ sender: NSDraggingInfo) -> NSDragOperation { accept(sender) }
    override func draggingUpdated(_ sender: NSDraggingInfo) -> NSDragOperation { accept(sender) }
    override func draggingExited(_ sender: NSDraggingInfo?) { draggingIn = false; needsDisplay = true }
    override func draggingEnded(_ sender: NSDraggingInfo) { draggingIn = false; needsDisplay = true }
    override func performDragOperation(_ sender: NSDraggingInfo) -> Bool {
        defer { draggingIn = false; needsDisplay = true }
        guard !draggingOut, allowsDrop, sender.draggingSourceOperationMask.contains(.copy),
              let files = sender.draggingPasteboard.readObjects(forClasses: [NSURL.self],
                           options: [.urlReadingFileURLsOnly: true]) as? [URL], !files.isEmpty else { return false }
        let accepted = onDrop?(files) ?? false
        if accepted { shelfStart = 0; selectedFiles.removeAll() }
        return accepted
    }
    override func mouseDragged(with event: NSEvent) {
        guard let pressed, case .export(let item) = pressed.action, snapshot.files.contains(item) else { return }
        let point = convert(event.locationInWindow, from: nil)
        guard hypot(point.x-pressed.point.x, point.y-pressed.point.y) > 3 else { return }
        self.pressed = nil
        let files = selectedFiles.contains(item.id) ? selection : [item]
        let drags = files.enumerated().map { index, file -> NSDraggingItem in
            let drag = NSDraggingItem(pasteboardWriter: file.url as NSURL)
            let icon = HubFileIcons.image(file)
            let offset = CGFloat(min(index, 3))*4
            drag.setDraggingFrame(NSRect(x: point.x-20+offset, y: point.y-20+offset, width: 40, height: 40),
                                  contents: icon)
            return drag
        }
        draggingOut = true
        beginDraggingSession(with: drags, event: event, source: self)
    }
    func draggingSession(_ session: NSDraggingSession, sourceOperationMaskFor context: NSDraggingContext) -> NSDragOperation { .copy }
    func draggingSession(_ session: NSDraggingSession, endedAt screenPoint: NSPoint, operation: NSDragOperation) {
        draggingOut = false
        onAction?(.dismiss)
    }


    // MARK: Drawing

    private func box(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat) -> NSRect {
        NSRect(x: x, y: inset+y, width: w, height: h)
    }
    private func label(_ text: String, in rect: NSRect, size: CGFloat = 13, weight: NSFont.Weight = .regular,
                       color: NSColor, alignment: NSTextAlignment = .left, filename: Bool = false) {
        let style = NSMutableParagraphStyle()
        style.alignment = alignment
        style.lineBreakMode = filename ? .byTruncatingMiddle : .byTruncatingTail
        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: size, weight: weight), .foregroundColor: color, .paragraphStyle: style]
        let height = ceil(("A中" as NSString).size(withAttributes: attrs).height)
        (text as NSString).draw(in: NSRect(x: rect.minX, y: (rect.midY-height/2).rounded(),
                                         width: rect.width, height: height+2), withAttributes: attrs)
    }
    private func icon(_ name: String, _ rect: NSRect, _ action: HubAction, hint: String,
                      tint: NSColor? = nil) {
        target(rect, action, hint: hint)
        highlight(action,in:rect,radius:6)
        let (face,_,_) = controlFace(rect,action)
        let size: CGFloat = name == "plus" ? 15 : 13
        let dim = size*face.width/rect.width
        g.symbol(name,NSRect(x:face.midX-dim/2,y:face.midY-dim/2,width:dim,height:dim),hit(rect) ? ink : tint ?? muted)
    }

    // The material mask and foreground must always share the same outline.
    private var outline: NSBezierPath?
    private func silhouette() -> NSBezierPath {
        if let outline { return outline }
        let path = silhouette(at:progress)
        outline = path
        return path
    }
    private func silhouette(at progress:CGFloat) -> NSBezierPath {
        let w = min(bounds.width, (camera?.width ?? 145)+20)
        let h = camera?.height ?? 5
        let open = progress >= HubMotion.interactive ? 1 : progress
        let width = w+(bounds.width-w)*HubMotion.spread(open)
        let bottom = h+(bounds.height-h-10)*HubMotion.depth(open)
        let left = (bounds.width-width)/2
        let right = bounds.width-left
        let radius = min(HubRail.radius, bottom/3)
        let shoulder = min(HubRail.shoulder, bottom/3)
        let path = NSBezierPath()
        path.move(to: NSPoint(x: left, y: 0))
        path.curve(to: NSPoint(x: left+shoulder, y: shoulder),
                   controlPoint1: NSPoint(x: left+0.64*shoulder, y: 0),
                   controlPoint2: NSPoint(x: left+shoulder, y: 0.36*shoulder))
        path.line(to: NSPoint(x: left+shoulder, y: bottom-radius))
        path.curve(to: NSPoint(x: left+shoulder+radius, y: bottom),
                   controlPoint1: NSPoint(x: left+shoulder, y: bottom-radius*0.36),
                   controlPoint2: NSPoint(x: left+shoulder+radius*0.36, y: bottom))
        path.line(to: NSPoint(x: right-shoulder-radius, y: bottom))
        path.curve(to: NSPoint(x: right-shoulder, y: bottom-radius),
                   controlPoint1: NSPoint(x: right-shoulder-radius*0.36, y: bottom),
                   controlPoint2: NSPoint(x: right-shoulder, y: bottom-radius*0.36))
        path.line(to: NSPoint(x: right-shoulder, y: shoulder))
        path.curve(to: NSPoint(x: right, y: 0),
                   controlPoint1: NSPoint(x: right-shoulder, y: 0.36*shoulder),
                   controlPoint2: NSPoint(x: right-0.64*shoulder, y: 0))
        path.close()
        return path
    }

    private func updateMask() {
        guard let backdrop else { return }
        // Replacing a behind-window blur mask every 6.25 ms entails a
        // WindowServer update for each frame. Reveal a solid shell first,
        // then blend in the stationary material under the same final path.
        let hidden = progress < HubMotion.interactive || NSWorkspace.shared.accessibilityDisplayShouldReduceTransparency
        if backdrop.isHidden != hidden { backdrop.isHidden = hidden }
        guard !hidden, backdrop.maskImage == nil else { return }
        let path = silhouette()
        let mask = NSImage(size: bounds.size, flipped:true) { _ in
            NSColor.black.setFill()
            path.fill()
            return true
        }
        mask.resizingMode = .stretch
        backdrop.maskImage = mask
    }

    private var reducedTransparency = false
    override func draw(_ dirtyRect: NSRect) {
        targets.removeAll(keepingCapacity:true)
        hoverHint = nil
        floatingHint = nil
        NSGraphicsContext.saveGraphicsState()
        defer { NSGraphicsContext.restoreGraphicsState() }
        let reduce = NSWorkspace.shared.accessibilityDisplayShouldReduceTransparency
        if reducedTransparency != reduce {
            reducedTransparency = reduce
            updateMask()
        }
        NSGraphicsContext.current?.cgContext.clear(bounds)
        if revealStage != nil { return }
        let path = silhouette()
        let open = progress, bottom = path.bounds.maxY
        NSGraphicsContext.saveGraphicsState()
        let shadow = NSShadow()
        shadow.shadowOffset = NSSize(width: 0, height: -2)
        shadow.shadowColor = g.color(0, 0.20)
        shadow.shadowBlurRadius = 7
        shadow.set()
        // The material only softens the desktop behind this matte surface.
        let blend = reduce ? 0 : HubMotion.phase(open, from:HubMotion.interactive, to:1)
        g.color(Glass.panelRGB, 1 - 0.05 * blend).setFill()
        path.fill()
        NSGraphicsContext.restoreGraphicsState()
        path.addClip()
        // Preserve an opaque black lip around the physical camera.
        if let camera {
            NSGradient(starting:g.color(0x030405),ending:g.color(0x030405,0))?.draw(
                from:NSPoint(x:0,y:camera.height-4),to:NSPoint(x:0,y:min(bottom+16,camera.height+42)),
                options:.drawsBeforeStartingLocation)
        }

        // Keep the connection label out of the moving left corner.
        let chrome = HubMotion.phase(open, from: 0.50, to: 0.84)
        let body = HubMotion.phase(open, from: 0.30, to: 0.92)
        drawGroup(.body, alpha: body, shift: -9*(1-body)) { drawOverview() }
        drawGroup(.header, alpha: chrome, shift: -3*(1-chrome)) { drawHeader() }
        // The file or module under a stationary pointer can change after a
        // wheel gesture, a page turn or a synchronisation update.
        if pointer != nil && progress >= HubMotion.interactive { updateHover() }
    }

    private enum RevealGroup { case header, body }
    private var revealImages: [RevealGroup:NSImage] = [:]
    private var revealStage: CALayer?
    private func discardReveal() {
        revealImages.removeAll()
        if let stage = revealStage {
            stage.removeFromSuperlayer()
            revealStage = nil
            needsDisplay = true
        }
    }

    // The two bitmaps stay at native resolution. Let the compositor
    // interpolate the cutout, shadow and translations between samples,
    // independently of AppKit's drawing cadence on mixed-refresh desktops.
    @available(macOS 14, *)
    private func compositeReveal(from start:CGFloat, to end:CGFloat, duration:TimeInterval) {
        guard window is HubPanel, let host = superview, !host.isFlipped,
              let parent = host.layer, bounds.size.width > 0 else { return }
        if revealImages[.body] == nil { revealImages[.body] = snapshotGroup(.body) { drawOverview() } }
        if revealImages[.header] == nil { revealImages[.header] = snapshotGroup(.header) { drawHeader() } }
        guard let body = revealImages[.body], let header = revealImages[.header],
              let bodyImage = (body.representations.first as? NSBitmapImageRep)?.cgImage,
              let headerImage = (header.representations.first as? NSBitmapImageRep)?.cgImage else { return }

        let count = max(2,Int(ceil(duration*180)))
        let samples = (0...count).map { i in
            start + (end-start)*HubMotion.travel(CGFloat(i)/CGFloat(count),opening:end > start)
        }
        let paths = samples.map { silhouette(at:$0).cgPath }
        let rate = Float(window?.screen?.maximumFramesPerSecond ?? 0)
        func keyframes(_ layer:CALayer, _ key:String, _ values:[Any]) {
            let animation = CAKeyframeAnimation(keyPath:key)
            animation.values = values
            animation.duration = duration
            animation.fillMode = .both
            animation.isRemovedOnCompletion = false
            if rate > 60 && !ProcessInfo.processInfo.isLowPowerModeEnabled &&
                ProcessInfo.processInfo.thermalState.rawValue < ProcessInfo.ThermalState.serious.rawValue {
                animation.preferredFrameRateRange = CAFrameRateRange(minimum:60,maximum:rate,preferred:rate)
            }
            layer.add(animation,forKey:key)
        }
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        defer { CATransaction.commit() }
        let stage = CALayer()
        stage.isGeometryFlipped = true
        stage.frame = frame
        stage.bounds = bounds
        let shell = CAShapeLayer()
        shell.frame = bounds
        shell.fillColor = g.color(Glass.panelRGB).cgColor
        shell.shadowColor = NSColor.black.cgColor
        shell.shadowOpacity = 0.20
        shell.shadowRadius = 3.5
        shell.shadowOffset = CGSize(width:0,height:2)
        stage.addSublayer(shell)
        keyframes(shell,"path",paths)
        keyframes(shell,"shadowPath",paths)
        let clipped = CALayer()
        clipped.frame = bounds
        let mask = CAShapeLayer()
        mask.frame = bounds
        clipped.mask = mask
        stage.addSublayer(clipped)
        keyframes(mask,"path",paths)
        if let camera {
            let lip = CAGradientLayer()
            lip.frame = bounds
            lip.colors = [g.color(0x030405).cgColor,g.color(0x030405,0).cgColor]
            lip.startPoint = CGPoint(x:0.5,y:(camera.height-4)/bounds.height)
            lip.endPoint = CGPoint(x:0.5,y:(camera.height+42)/bounds.height)
            clipped.addSublayer(lip)
        }
        func place(_ image:CGImage, size:CGSize, begin:CGFloat, finish:CGFloat, lift:CGFloat) {
            let strip = CALayer()
            strip.frame = CGRect(origin:.zero,size:size)
            strip.contents = image
            clipped.addSublayer(strip)
            let alpha = samples.map { HubMotion.phase($0,from:begin,to:finish) }
            keyframes(strip,"opacity",alpha)
            keyframes(strip,"position.y",alpha.map { size.height/2-lift*(1-$0) })
        }
        place(bodyImage,size:body.size,begin:0.30,finish:0.92,lift:9)
        place(headerImage,size:header.size,begin:0.50,finish:0.84,lift:3)
        revealStage?.removeFromSuperlayer()
        revealStage = stage
        parent.addSublayer(stage)
        backdrop?.isHidden = true
        needsDisplay = true
    }

    #if HUB_PREVIEW
    var previewRevealImages: [NSImage] { [RevealGroup.body,.header].compactMap { revealImages[$0] } }
    @available(macOS 14, *)
    func previewComposite(to end:CGFloat) -> CALayer? {
        compositeReveal(from:progress,to:end,duration:HubMotion.duration(from:progress,to:end))
        return revealStage
    }
    #endif

    // Warm file icons and text before starting the clock. Resolving even
    // one uncached Finder icon midway through a reveal can miss several
    // refreshes on a 160 Hz display.
    func prepareReveal() {
        guard progress == 0, g.motion, !isDragging else { return }
        revealImages[.body] = snapshotGroup(.body) { drawOverview() }
        revealImages[.header] = snapshotGroup(.header) { drawHeader() }
        targets.removeAll(keepingCapacity:true)
        hoverHint = nil
        floatingHint = nil
    }

    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        discardReveal()
        needsDisplay = true
    }

    // Only the clip, opacity and vertical offset change during the reveal.
    // Render each group once at the actual backing resolution, then discard
    // it before hit testing becomes live. No cached file or label survives
    // a model change, resize or window closure.
    private func snapshotGroup(_ group: RevealGroup, _ content: () -> Void) -> NSImage? {
        guard bounds.width > 0, bounds.height > 0 else { return nil }
        let scale = window?.backingScaleFactor ?? 1
        let fullWidth = ceil(frame.width * scale)
        guard fullWidth > 0 else { return nil }
        // Without a camera, the header ends at the Orbit divider. Keep
        // its original pixel pitch even on a scaled or narrow desktop.
        let pitch = fullWidth/bounds.width
        let crop = group == .header && camera == nil
        let width = Int(crop ? min(fullWidth,ceil((viewport.minX+1)*pitch)) : fullWidth)
        let height = Int(ceil(frame.height * scale))
        let size = NSSize(width:crop ? CGFloat(width)/pitch : bounds.width,height:bounds.height)
        // Match the window once, avoiding per-frame colour conversion.
        let space = window?.colorSpace?.cgColorSpace
        guard width > 0, height > 0, let rgb = space?.model == .rgb ? space : CGColorSpace(name:CGColorSpace.sRGB),
              let bitmap = CGContext(data:nil, width:width, height:height, bitsPerComponent:8,
                                     bytesPerRow:0, space:rgb,
                                     bitmapInfo:CGBitmapInfo.byteOrder32Little.rawValue |
                                         CGImageAlphaInfo.premultipliedFirst.rawValue) else { return nil }
        bitmap.translateBy(x:0,y:CGFloat(height))
        bitmap.scaleBy(x:pitch,y:-CGFloat(height)/bounds.height)
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext:bitmap,flipped:true)
        content()
        NSGraphicsContext.restoreGraphicsState()
        guard let image = bitmap.makeImage() else { return nil }
        // NSImage(cgImage:size:) can round a fractional crop to a new
        // point-sized raster. Preserve the original backing pixels.
        let pixels = NSBitmapImageRep(cgImage:image)
        pixels.size = size
        let result = NSImage(size:size)
        result.addRepresentation(pixels)
        return result
    }

    private func drawGroup(_ group: RevealGroup, alpha: CGFloat, shift: CGFloat, content: () -> Void) {
        guard alpha > 0, let ctx = NSGraphicsContext.current?.cgContext else { return }
        if progress < HubMotion.interactive && !isDragging && !resizing {
            if revealImages[group] == nil { revealImages[group] = snapshotGroup(group,content) }
            if let image = revealImages[group] {
                image.draw(in:NSRect(x:0,y:shift,width:image.size.width,height:image.size.height),from:.zero,operation:.sourceOver,
                           fraction:alpha,respectFlipped:true,hints:nil)
                return
            }
        }
        ctx.saveGState()
        ctx.setAlpha(alpha)
        ctx.translateBy(x: 0, y: shift)
        if alpha < 1 { ctx.beginTransparencyLayer(auxiliaryInfo: nil) }
        content()
        if alpha < 1 { ctx.endTransparencyLayer() }
        ctx.restoreGState()
    }
    private func section(_ index: Int32) -> NSRect {
        box(HubRail.shoulder+CGFloat(mi_hub_x(geometry, index, offset)), HubRail.moduleTop,
            CGFloat(mi_hub_width(geometry, index)), HubRail.moduleHeight)
    }

    private func drawHeader() {
        let mark = markRect
        let (_,depth,_) = controlFace(mark,.settings)
        let size = HubRail.markSize - (g.motion ? 1.25*depth : 0)
        let tint = snapshot.online ? ink : muted
        let heat = g.motion ? orbitHeat : (overOrbit ? CGFloat(1) : 0)
        OrbitMark.draw(in:NSRect(x:mark.midX-size/2,y:mark.midY-size/2,width:size,height:size),
                       color:tint.blended(withFraction:heat,of:accent) ?? tint)
        g.color(0xffffff,0.13).setFill()
        box(viewport.minX-1,HubRail.center-17,1,34).fill()
        if keyboardIndex == -1 { g.flat(mark.insetBy(dx:2,dy:2),8,.clear,accent) }
        let status = snapshot.online ? "已连接" : "离线"
        target(mark,.settings,hint:"OrbitHub · 设置 · " + status)
        let blocked = ProcessInfo.processInfo.systemUptime < dragWarningUntil
        let notice = blocked ? "请先添加暂存区" : message ?? snapshot.importNotice
        let selected = selectedFiles.isEmpty ? nil : "已选 \(selectedFiles.count) 项"
        let brief = hoverHint ?? notice ?? selected
        if let camera {
            // Text stays clear of the camera. Long hints fit in the
            // click-through label below the bar instead of over a key.
            let gap = camera.width*max(1,bounds.width/anchor.frame.width)
            let left:CGFloat = 22
            let right = bounds.midX+gap/2+8
            if bounds.midX-gap/2-left > 56 {
                label(status,in:NSRect(x:left,y:0,width:54,height:inset),size:11,weight:.medium,color:muted)
            }
            if let brief {
                let width = bounds.width-right-22
                let length = (brief as NSString).size(withAttributes:[.font:NSFont.systemFont(ofSize:11.5)]).width
                if length < width {
                    label(brief,in:NSRect(x:right,y:0,width:width,height:inset),size:11.5,
                          color:hoverHint == nil && notice != nil ? accent : muted,alignment:.right,filename:true)
                } else if progress >= HubMotion.interactive { floatingHint = brief }
            }
        } else if progress >= HubMotion.interactive { floatingHint = brief }
    }

    private func drawOverview() {
        let area = viewport
        NSGraphicsContext.saveGraphicsState()
        // The clipboard warning lives above the keys. Expand the vertical
        // clip only, so it remains interactive without entering the Orbit cell.
        let clip = area.insetBy(dx:0,dy:-HubRail.moduleTop)
        NSBezierPath(rect: clip).addClip()
        // The fixed leading strip never scrolls or accepts module hits.
        targetClip = clip
        for index in 0..<slotCount {
            let slot = section(index)
            guard slot.intersects(area) else { continue }
            let module = module(at: index)
            // The shelf can straddle the viewport after scrolling by one
            // unit. Reflow its add button and complete file tiles
            // within the visible columns; never leave half a drag target.
            var rect = slot
            if module == .shelf && offset == destination && snapTimer == nil {
                let visible = slot.intersection(area)
                let units = floor(visible.width/HubRail.unit)
                guard units >= 1 else { continue }
                rect = visible
                rect.size.width = units*HubRail.unit
                if slot.minX < area.minX { rect.origin.x = visible.maxX-rect.width }
            }
            let heat = warmth[index] ?? 0
            let focus = keyboardIndex == index && keyboardAction == nil
            if focus {
                g.flat(rect.insetBy(dx: 2, dy: 1),10,.clear,accent.withAlphaComponent(0.70))
            } else if heat > 0 && (module == .device || module == .capacity || module == nil) {
                g.flat(rect.insetBy(dx:2,dy:1),10,g.color(0xffffff,heat*0.046))
            }
            let prior = index > 0 ? self.module(at:index-1) : nil
            let adjacentBoards = module?.hasBoard == true && prior?.hasBoard == true
            if rect.minX > area.minX && !adjacentBoards {
                let seam = box(rect.minX-0.5,HubRail.center-17,1,34)
                g.color(0xffffff,0.12).setFill()
                seam.fill()
            }
            guard let module else {
                target(rect, .editLayout, hint: "编辑模块布局")
                let r = HubRail.board(rect)
                let edge = NSBezierPath(roundedRect: r, xRadius: 10, yRadius: 10)
                edge.setLineDash([4,4],count:2,phase:0)
                g.color(0xffffff, 0.15).setStroke()
                edge.stroke()
                g.symbol("plus",box(r.midX-41,HubRail.center-7.5,15,15),accent)
                label("添加模块",in:box(r.midX-19,HubRail.center-15.5,66,31),size:13,weight:.medium,color:muted)
                continue
            }
            switch module {
            case .shelf:
                let hidden = Int(((rect.minX - slot.minX) / CGFloat(MI_HUB_UNIT)).rounded())
                drawShelf(rect, hiddenUnits: hidden)
            case .display: drawDisplay(rect)
            case .clipboard: drawClipboard(rect)
            case .voice: drawVoice(rect)
            case .device, .capacity: drawSummary(module, rect)
            }
        }
        if let keyboardAction, let keyboardIndex, keyboardIndex >= 0 {
            let slot = section(keyboardIndex)
            for (rect, action) in targets where action == keyboardAction && rect.intersects(slot) {
                g.flat(rect.insetBy(dx:0.5,dy:0.5),6,.clear,accent)
                break
            }
        }
        targetClip = nil
        NSGraphicsContext.restoreGraphicsState()
        if geometry.maxScroll > 0 {
            let track = box(area.midX-70,HubRail.trackTop,140,2)
            let width = track.width * area.width / (area.width + CGFloat(geometry.maxScroll))
            let x = track.minX + (track.width-width)*CGFloat(offset/geometry.maxScroll)
            g.flat(track,1,g.color(0xffffff,0.1))
            g.flat(box(x,HubRail.trackTop,width,2),1,g.color(0xffffff,0.54))
        }
    }

    private func drawSummary(_ module: HubModule, _ rect: NSRect) {
        let x = rect.minX
        let y = HubRail.margin
        let iconRect = box(x+12,HubRail.center-11,22,22)
        if let symbol = module.symbol {
            g.symbol(symbol,iconRect,module == .device && snapshot.online ? mint : muted)
        }
        label(module.label,in:box(x+42,y-1,112,19),size:11.5,weight:.medium,color:muted)
        if module == .device {
            let value = snapshot.online ? (snapshot.peerAddress.isEmpty ? "已连接" : snapshot.peerAddress) : "离线"
            target(rect,.connection,hint:"设备与同步 · " + value)
            label(value,in:box(x+42,y+18,rect.width-68,24),size:12.5,weight:.medium,color:ink)
            g.symbol("chevron.right",box(rect.maxX-22,HubRail.center-7,10,14),muted)
        } else {
            target(rect,.capacity,hint:"查看暂存区 · 最多 4 GB")
            let used = snapshot.files.reduce(0.0) { $0 + Double($1.size) }
            let value = used >= 1073741824 ? String(format:"%.1f GB",used/1073741824) :
                used >= 1048576 ? String(format:"%.1f MB",used/1048576) : String(format:"%.0f KB",used/1024)
            let line = rect.width-54
            label(value,in:box(x+42,y+17,line,21),size:14,weight:.semibold,color:ink)
            g.flat(box(x+42,y+HubRail.keyHeight-3,line,3),1.5,g.color(0x393b43))
            if used > 0 {
                let width = min(line,max(3,CGFloat(used/4294967296)*line))
                g.flat(box(x+42,y+HubRail.keyHeight-3,width,3),1.5,mint)
            }
        }
    }

    private func shade(_ off: Int, _ on: Int, _ level: CGFloat) -> NSColor {
        if level <= 0 { return g.color(off) }
        if level >= 1 { return g.color(on) }
        return g.color(off).blended(withFraction:level,of:g.color(on)) ?? g.color(off)
    }

    // Movement affects the artwork only, never its pointer or keyboard target.
    private func controlFace(_ rect: NSRect, _ action: HubAction) -> (NSRect,CGFloat,CGFloat) {
        let isPressed = pressed.map { $0.action == action && rect.contains($0.point) } ?? false
        let down: CGFloat = isPressed ? 1 : releasingKey == action ? pressure : 0
        let hover: CGFloat = hotAction == action && hit(rect) ? hotAmount : (coolingAction == action ? coolingAmount : 0)
        let amount: CGFloat = g.motion ? down*0.02 : 0
        let face = rect.insetBy(dx:rect.width*amount,dy:rect.height*amount)
        return (face,down,hover)
    }

    // A whole module has one surface. Hits stay separate but even a
    // hovered, selected or pressed key never receives its own backplate.
    private var boardColor: NSColor { g.color(Glass.moduleRGB) }
    private func drawBoard(_ rect:NSRect) {
        let board = HubRail.board(rect)
        let outline = NSBezierPath(roundedRect:board,xRadius:HubRail.keyRadius,yRadius:HubRail.keyRadius)
        boardColor.setFill()
        outline.fill()
        outline.lineWidth = 0.8
        g.color(0xffffff,0.08).setStroke()
        outline.stroke()
    }

    private func glyphFrame(_ tile:NSRect, _ action:HubAction) -> NSRect {
        let (_,pressure,heat) = controlFace(tile,action)
        guard g.motion else { return tile }
        let inset = HubRail.keyHeight*(pressure*0.11-heat*0.05)/2
        // No position change from selection, peer status or numbering.
        return tile.insetBy(dx:inset,dy:inset).offsetBy(dx:0,dy:pressure*0.65)
    }

    private func lamp(_ tile:NSRect, _ color:NSColor, level:CGFloat, width:CGFloat = HubRail.lampWidth) {
        guard level > 0 else { return }
        let led = NSRect(x:tile.midX-width/2,y:tile.maxY-HubRail.lampInset-1,width:width,height:2)
        g.flat(led.insetBy(dx:-1.8,dy:-2.24),3.24,color.withAlphaComponent(0.062*level))
        g.flat(led.insetBy(dx:-0.9,dy:-1.12),2.12,color.withAlphaComponent(0.14*level))
        let core = color.blended(withFraction:0.15,of:.white) ?? color
        g.flat(led,1,core.withAlphaComponent(level))
    }

    private func drawDisplay(_ rect: NSRect) {
        let model = snapshot.model
        let count = model.inputs.count
        let step = HubRail.pageSize(count)
        let paged = count > 4
        let columns = paged ? 4 : count
        let next = inputStart+step
        if hit(rect) { hoverHint = model.headerTitle + " · " + model.currentLabel + " · 右键管理" }
        drawBoard(rect)
        let clip = resizing
        if clip {
            NSGraphicsContext.saveGraphicsState()
            NSBezierPath(roundedRect:HubRail.board(rect),xRadius:HubRail.keyRadius,yRadius:HubRail.keyRadius).addClip()
        }
        defer { if clip { NSGraphicsContext.restoreGraphicsState() } }
        if count == 0 {
            label(model.monitors.isEmpty ? "未连接显示器" : "暂无输入源",in:HubRail.board(rect),
                  size:12,color:muted,alignment:.center)
            return
        }
        let page = model.inputs.dropFirst(inputStart).prefix(step)
        let active = model.selectedSeg.map { $0-inputStart }
        let peerCode = snapshot.onlinePeerCode
        let blue = g.color(0xa5d7ff)
        for (index,input) in page.enumerated() {
            let tile = HubRail.key(rect,index:index,count:columns)
            let action = HubAction.source(input.code)
            let peer = input.code == peerCode
            var hint = model.headerTitle + " · " + input.title
            if input.code == model.selfCode { hint += " · 本机" }
            if peer { hint += " · 对端在线" }
            if active == index { hint += " · 当前输入" }
            target(tile,action,hint:hint + " · 右键管理")
            let level = sourceLevels[input.code] ?? (active == index ? 1 : 0)
            let tint = hit(tile) ? ink : g.color(0xd5dbe4)
            drawPort(ports[inputStart+index],in:glyphFrame(tile,action),ink:tint,fill:boardColor)
            // One fixed indicator per socket, including intermediate animation frames.
            let color = peer ? shade(0x74dfb8,0xffca86,level) : blue
            lamp(tile,color,level:peer ? 1 : level)
        }
        if paged {
            let first = next < count ? next : 0
            let tile = HubRail.key(rect,index:3,count:4)
            let action = HubAction.inputs(first)
            target(tile,action,hint:first == 0 ? "返回首组输入源" : "下一组输入源")
            let face = glyphFrame(tile,action)
            let size = 13*face.height/HubRail.keyHeight
            g.symbol(first == 0 ? "chevron.left" : "chevron.right",
                     NSRect(x:face.midX-size/2,y:face.midY-size/2,width:size,height:size),hit(tile) ? ink : muted)
        }
    }

    // Geometry mirrors windows/hub_key_art.h, including the small number
    // disk. Draw paths in logical units so 1×, ultrawide and Retina all
    // get native strokes, with no font or SF Symbol substitutions.
    private func drawPort(_ port: HubPort, in face:NSRect, ink:NSColor, fill:NSColor) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.saveGState()
        defer { ctx.restoreGState() }
        // Never nudge the socket to make room for its corner number.
        let center = HubRail.glyphCenter(face)
        ctx.translateBy(x:center.x,y:center.y)
        ctx.scaleBy(x:face.height/HubRail.keyHeight,y:face.height/HubRail.keyHeight)
        ctx.setLineWidth(1.72)
        ctx.setLineJoin(.round)
        ctx.setLineCap(.round)
        ctx.setStrokeColor(ink.cgColor)
        ctx.setFillColor(ink.cgColor)
        func move(_ x:CGFloat,_ y:CGFloat) { ctx.move(to:CGPoint(x:x,y:y)) }
        func line(_ x:CGFloat,_ y:CGFloat) { ctx.addLine(to:CGPoint(x:x,y:y)) }
        func shell(_ width:CGFloat,_ height:CGFloat,_ radius:CGFloat,_ y:CGFloat=0) {
            let r = CGRect(x:-width/2,y:y-height/2,width:width,height:height)
            ctx.addPath(CGPath(roundedRect:r,cornerWidth:radius,cornerHeight:radius,transform:nil))
        }
        switch port.family {
        case .dp:
            move(-8.3,-5.85); line(4.95,-5.85); line(9.8,-1); line(9.8,4.35)
            ctx.addQuadCurve(to:CGPoint(x:8.3,y:5.85),control:CGPoint(x:9.8,y:5.85))
            line(-8.3,5.85)
            ctx.addQuadCurve(to:CGPoint(x:-9.8,y:4.35),control:CGPoint(x:-9.8,y:5.85))
            line(-9.8,-4.35)
            ctx.addQuadCurve(to:CGPoint(x:-8.3,y:-5.85),control:CGPoint(x:-9.8,y:-5.85))
            ctx.closePath()
            move(-5.35,0.8); line(5.35,0.8)
        case .hdmi:
            move(-8.9,-5.3); line(8.9,-5.3)
            ctx.addQuadCurve(to:CGPoint(x:10,y:-4.2),control:CGPoint(x:10,y:-5.3))
            line(10,1.1); line(5.8,5.3); line(-5.8,5.3); line(-10,1.1); line(-10,-4.2)
            ctx.addQuadCurve(to:CGPoint(x:-8.9,y:-5.3),control:CGPoint(x:-10,y:-5.3))
            ctx.closePath()
            move(-5.25,-0.45); line(5.25,-0.45)
        case .usbC:
            shell(20,10.6,5.3); move(-4.75,0); line(4.75,0)
        case .vga:
            for row in [-1.85,1.85] {
                for i in -1...1 {
                    ctx.fillEllipse(in:CGRect(x:CGFloat(i*4)-0.96,y:CGFloat(row)-0.96,width:1.92,height:1.92))
                }
            }
            move(-10,-5.8); line(10,-5.8); line(7.3,5.8); line(-7.3,5.8); ctx.closePath()
        case .dvi:
            shell(20,11.6,2.1); move(-6.4,0); line(-3.2,0)
            for i in 0...2 { move(CGFloat(3*i),-1.7); line(CGFloat(3*i),1.7) }
        case .other:
            shell(19,12,2.1,-1); move(0,5); line(0,8); move(-3.5,8); line(3.5,8)
        }
        ctx.strokePath()
        guard let number = port.number else { return }
        ctx.translateBy(x:HubRail.badgeOffset.x,y:HubRail.badgeOffset.y)
        // Roman strokes, hand-hinted at 1×, match the connector artwork
        // on Windows. VII and VIII need a slightly wider background.
        let roman = ["","I","II","III","IV","V","VI","VII","VIII","IX"]
        guard (1..<roman.count).contains(number) else { return }
        let half: CGFloat = number == 8 ? 6.25 : number == 7 ? 5.55 : 4.7
        let disk = NSRect(x:-half,y:-4.7,width:2*half,height:9.4)
        g.flat(disk.insetBy(dx:-0.85,dy:-0.85),5.55,fill)
        g.flat(disk,4.7,ink.withAlphaComponent(0.72))
        let digits = roman[number]
        let pitch:CGFloat = 2.08
        let width:CGFloat = digits.reduce(-pitch) { $0 + pitch + ($1 == "I" ? 0 : 3) }
        let h:CGFloat = number <= 3 ? 1.94 : 1.8
        ctx.setStrokeColor(fill.cgColor)
        ctx.setLineWidth(number <= 2 ? 1.35 : 1.12)
        var left = -width/2
        let scale = abs(ctx.ctm.a)
        if (0.85...1.22).contains(scale), number != 5 {
            let stem = left + ((6...8).contains(number) ? 3+pitch : 0)
            let x = ctx.ctm.tx + scale*stem
            left += (floor(x)+0.5-x)/scale
        }
        for digit in digits {
            move(left,-h)
            if digit == "I" { line(left,h) }
            else if digit == "V" { line(left+1.5,h); line(left+3,-h) }
            else { line(left+3,h); move(left+3,-h); line(left,h) }
            left += pitch + (digit == "I" ? 0 : 3)
        }
        ctx.strokePath()
    }

    private func drawClipArt(_ kind:ClipboardKind, in face:NSRect, level:CGFloat, ink:NSColor, fill:NSColor) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.saveGState()
        defer { ctx.restoreGState() }
        let center = HubRail.glyphCenter(face)
        ctx.translateBy(x:center.x,y:center.y)
        let scale = face.height/HubRail.keyHeight * HubRail.clipScale
        ctx.scaleBy(x:scale,y:scale)
        ctx.setStrokeColor(ink.cgColor)
        ctx.setFillColor(ink.cgColor)
        ctx.setLineJoin(.round)
        ctx.setLineCap(.round)
        ctx.setLineWidth(1.72)
        func move(_ x:CGFloat,_ y:CGFloat) { ctx.move(to:CGPoint(x:x,y:y)) }
        func line(_ x:CGFloat,_ y:CGFloat) { ctx.addLine(to:CGPoint(x:x,y:y)) }
        func curve(_ x1:CGFloat,_ y1:CGFloat,_ x2:CGFloat,_ y2:CGFloat,_ x:CGFloat,_ y:CGFloat) {
            ctx.addCurve(to:CGPoint(x:x,y:y),control1:CGPoint(x:x1,y:y1),control2:CGPoint(x:x2,y:y2))
        }
        switch kind {
        case .image:
            // fillEllipse clears the current path. Fill the sun before
            // constructing the frame and mountains for the common stroke.
            ctx.fillEllipse(in:CGRect(x:-5.7,y:-4.5,width:3.4,height:3.4))
            let photo = CGRect(x:-9.6,y:-8.2,width:19.2,height:16.4)
            ctx.addPath(CGPath(roundedRect:photo,cornerWidth:3.1,cornerHeight:3.1,transform:nil))
            move(-9,5.9); line(-3.9,0.9); line(-0.6,4.1); line(4.3,-1.3); line(9.4,4)
        case .text:
            move(-10.35,6.65); line(-5.4,-6.65); line(-4.85,-6.65); line(0.1,6.65)
            move(-8.6,2); line(-1.6,2)
            move(3.4,-1.3); curve(3.9,-2.8,5.6,-3.4,7,-3.2); curve(8.9,-3.1,10,-2.1,10,-0.2)
            line(10,6.7); move(10,0.9); line(6.1,1.4); curve(3.8,1.7,3.1,2.8,3.1,4.2)
            curve(3.1,6,4.8,7,6.5,6.8); curve(8.1,6.7,9.5,5.4,10,4.2)
        case .files:
            move(-9.9,-4.8); curve(-9.9,-6.5,-8.8,-7.6,-7.1,-7.6)
            line(-3.6,-7.6); curve(-1.7,-7.6,-1.7,-6.6,-0.1,-5.2)
            line(7.1,-5.2); curve(8.8,-5.2,9.9,-4.1,9.9,-2.4)
            line(9.9,5); curve(9.9,6.7,8.8,7.8,7.1,7.8)
            line(-7.1,7.8); curve(-8.8,7.8,-9.9,6.7,-9.9,5)
            ctx.closePath()
            move(-9.7,-2); line(9.7,-2)
        }
        ctx.strokePath()
        if level < 1 {
            let span = 9.6*(1-level)
            ctx.setStrokeColor(fill.cgColor)
            ctx.setLineWidth(4.4)
            move(-span,span); line(span,-span); ctx.strokePath()
            ctx.setStrokeColor(ink.cgColor)
            ctx.setLineWidth(1.72)
            move(-span,span); line(span,-span); ctx.strokePath()
        }
    }

    private func drawVoice(_ rect: NSRect) {
        drawBoard(rect)
        let tile = HubRail.key(rect,index:0,count:1)
        let on = snapshot.voiceEnabled
        if let motion = volumeMotion {
            target(tile,.voice,hint:on ? "播报音量" : "播报音量 · 播报已关闭")
            drawVolume(tile,motion:motion)
            return
        }
        let action = (on ? "关闭" : "开启") + "智能体语音播报"
        let levelHint = snapshot.voiceVolume == 0 ? "已静音" : "音量 \(snapshot.voiceVolume)%"
        target(tile,.voice,hint:pointer == nil ? action : action + " · " + levelHint + " · 滚轮调节")
        let level = voiceLevel ?? (on ? 1 : 0)
        let color = 0x59d8b1
        let active = shade(0xd5dbe4,color,HubRail.clipTint)
        let inactive = g.color(0x929eaf)
        let ink = inactive.blended(withFraction:level,of:active) ?? (on ? active : inactive)
        let face = glyphFrame(tile,.voice)
        HubVoiceGlyph.draw(at:HubRail.glyphCenter(face),scale:face.height/HubRail.keyHeight,level:level,ink:ink)
        lamp(tile,g.color(color),level:level,width:HubRail.lampWidth*0.5*(1+level))
    }

    private func drawVolume(_ tile:NSRect, motion:HubVolumeMotion) {
        NSGraphicsContext.saveGraphicsState()
        defer { NSGraphicsContext.restoreGraphicsState() }
        let tank = tile.insetBy(dx:0.5,dy:0.5)
        NSBezierPath(roundedRect:tank,xRadius:HubRail.keyRadius-0.5,yRadius:HubRail.keyRadius-0.5).addClip()
        let text = "\(snapshot.voiceVolume)%" as NSString
        let font = NSFont.monospacedDigitSystemFont(ofSize:13,weight:.semibold)
        let size = text.size(withAttributes:[.font:font])
        let origin = NSPoint(x:tile.midX-size.width/2,y:tile.midY-size.height/2)
        func number(_ color:NSColor) { text.draw(at:origin,withAttributes:[.font:font,.foregroundColor:color]) }
        let fill = motion.fill
        let y = tank.maxY-tank.height*fill
        func surface(behind:Bool) -> NSBezierPath {
            let path = NSBezierPath()
            path.move(to:NSPoint(x:tank.minX,y:y + motion.offset(at:0,height:tank.height,behind:behind)))
            if motion.isFlat {
                path.line(to:NSPoint(x:tank.maxX,y:y))
            } else {
                for i in 1...32 {
                    let u = CGFloat(i)/32
                    let dy = motion.offset(at:u,height:tank.height,behind:behind)
                    path.line(to:NSPoint(x:tank.minX+tank.width*u,y:y+dy))
                }
            }
            return path
        }
        func water(below edge:NSBezierPath) -> NSBezierPath {
            let path = NSBezierPath()
            path.append(edge)
            path.line(to:NSPoint(x:tank.maxX,y:tank.maxY))
            path.line(to:NSPoint(x:tank.minX,y:tank.maxY))
            path.close()
            return path
        }
        if !motion.isFlat {
            g.color(0x64d8c4,0.27).setFill()
            water(below:surface(behind:true)).fill()
        }
        number(g.color(0xecfff9))
        guard fill > 0 else { return }
        let edge = surface(behind:false)
        water(below:edge).addClip()
        NSGradient(starting:g.color(0x88efd1),ending:g.color(0x36bea9))?.draw(
            from:NSPoint(x:tank.midX,y:y-2),to:NSPoint(x:tank.midX,y:tank.maxY),options:.drawsBeforeStartingLocation)
        if fill < 1 {
            edge.lineWidth = 1.6
            edge.lineJoinStyle = .round
            let rim = min(1,(1-fill)*tank.height)
            g.color(0xe0fff6,0.64 * rim).setStroke()
            edge.stroke()
        }
        // Paint the same glyphs through the water mask for contrast
        // even when the surface passes through the middle of a digit.
        number(g.color(0x0a3732))
    }

    private func drawClipboard(_ rect: NSRect) {
        drawBoard(rect)
        if hit(rect) { hoverHint = snapshot.clipHeaderHint }
        let options: [(ClipboardKind,Int,String)] = [
            (.image,0x91cbff,"截图和单张静态图片"),
            (.text,0xc9b6ff,"可能含口令和验证码"),
            (.files,0xffca86,"超过 50 MB 时确认发送")
        ]
        for (index,option) in options.enumerated() {
            let (kind,color,note) = option
            let tile = HubRail.key(rect,index:index,count:3)
            let on = snapshot.enabled & kind.rawValue != 0
            let allowed = on || snapshot.canEnable
            let action: HubAction = allowed ? .toggle(kind) : .connection
            let hint = allowed ? (on ? "关闭" : "开启") + kind.hubLabel + "同步 · " + note
                               : kind.hubLabel + "同步 · " + snapshot.clipStatus + " · 打开设置"
            target(tile,action,hint:hint)
            let level = keyLevels[kind] ?? (on ? 1 : 0)
            let face = glyphFrame(tile,action)
            let active = shade(0xd5dbe4,color,HubRail.clipTint)
            let inactive = g.color(allowed ? 0x929eaf : 0x778292)
            let tint = inactive.blended(withFraction:level,of:active) ?? (on ? active : inactive)
            drawClipArt(kind,in:face,level:level,ink:tint,fill:boardColor)
            lamp(tile,g.color(color),level:level,width:HubRail.lampWidth*0.5*(1+level))
        }
        if snapshot.clipWarning {
            let warning = box(rect.midX-32,0,64,HubRail.margin)
            target(warning,snapshot.canEnable ? .preferences(.files) : .connection,hint:snapshot.clipHeaderHint)
            g.flat(box(rect.midX-2,HubRail.margin/2-2,4,4),2,snapshot.canEnable ? g.color(0xffbe75) : muted)
        }
    }

    // Three positions per standard unit. Reserve one for adding files,
    // and a second for paging only when the current shelf overflows.
    private func capacity(in rect: NSRect) -> Int {
        rect.isEmpty ? 1 : max(1,Int((rect.width/CGFloat(MI_HUB_UNIT)).rounded())*3-1)
    }
    private func shelfStep(in rect:NSRect) -> Int {
        let count = capacity(in:rect)
        return snapshot.files.count > count ? max(1,count-1) : count
    }
    private func drawShelf(_ rect: NSRect, hiddenUnits:Int) {
        let files = snapshot.files
        let count = files.count
        let slots = shelfStep(in:rect)
        let first = count <= capacity(in:rect) ? 0 :
            min(max(0,count-1),shelfStart ?? max(0,min(3*hiddenUnits,count-slots)))
        let last = min(first+slots,count)
        // Keep one continuous rhythm across the whole shelf. The extra
        // insets of each segment belong on the two outer edges.
        let margin = (rect.width/HubRail.unit).rounded()*HubRail.inset
        let edge = rect.maxX-margin-HubRail.pitch+6
        let auxiliary = temporaryShelf || (!selectedFiles.isEmpty && !draggingIn)
        let add = box(edge,auxiliary ? HubRail.center-24 : HubRail.margin,36,auxiliary ? 23 : HubRail.keyHeight)
        if hit(rect) { hoverHint = "\(count) 项 · " + snapshot.sharing + " · " + snapshot.shelfStatus }
        icon("plus",add,.add,hint:"添加文件 · " + snapshot.sharing,tint:ink)
        if temporaryShelf {
            icon("chevron.left",box(edge,HubRail.center+1,36,23),.capacity,hint:"返回暂存容量")
        } else if auxiliary {
            let chosen = selection
            icon("trash",box(edge,HubRail.center+1,36,23),.clear(chosen),hint:"移除选中的 \(chosen.count) 个暂存副本",tint:g.color(0xffa699))
        }
        if draggingIn || files.isEmpty {
            let drop = box(rect.minX+margin,HubRail.margin,rect.width-2*margin-HubRail.pitch,HubRail.keyHeight)
            target(drop,.add,hint:snapshot.sharing)
            g.flat(drop,8,g.color(0x96ceff,draggingIn ? 0.17 : hit(drop) ? 0.09 : 0.045))
            if draggingIn {
                let outline = NSBezierPath(roundedRect:drop,xRadius:8,yRadius:8)
                outline.setLineDash([4,4],count:2,phase:0)
                accent.setStroke()
                outline.stroke()
            }
            label(draggingIn ? "松开以暂存" : "拖入文件",in:drop,size:12,weight:.medium,
                  color:draggingIn ? ink : muted,alignment:.center)
            return
        }
        if first > 0 || count > slots {
            let range = "\(first+1)–\(last) / \(count)"
            if first > 0 {
                icon("chevron.left",box(edge-53,HubRail.margin,22,HubRail.keyHeight),.browse(max(0,first-slots)),hint:"上一组 · " + range)
            }
            if last < count {
                icon("chevron.right",box(edge-29,HubRail.margin,22,HubRail.keyHeight),.browse(last),hint:"下一组 · " + range)
            }
        }
        for (i,file) in files[first..<last].enumerated() {
            let x = rect.minX + margin + CGFloat(i)*HubRail.pitch
            fileTile(file,box(x+3,HubRail.margin,HubRail.pitch-6,HubRail.keyHeight))
        }
    }
    private func fileTile(_ file: HubFile, _ rect: NSRect) {
        let action = HubAction.export(file)
        let selected = selectedFiles.contains(file.id)
        target(rect,action,hint:file.name + " · " + file.sizeLabel)
        let (face,down,hover) = controlFace(rect,action)
        if selected {
            g.flat(face,8,g.color(0x8cceff,0.16),g.color(0xb8e2ff,0.55))
        } else if hover > 0 || down > 0 {
            g.flat(face,8,g.color(0xffffff,0.07*hover+0.04*down))
        }
        let d = face.height*CGFloat(MI_HUB_ICON_CANVAS)/HubRail.keyHeight
        let lift:CGFloat = g.motion ? 2*hover : 0
        let frame = NSRect(x:face.midX-d/2+pageTravel,y:face.midY-d/2-lift,width:d,height:d)
        let image = HubFileIcons.image(file)
        if image.isValid {
            image.draw(in:frame,from:.zero,operation:.sourceOver,fraction:1,respectFlipped:true,hints:nil)
        } else { g.symbol("doc",frame.insetBy(dx:3,dy:3),muted) }
        if selected {
            let badge = NSRect(x:frame.maxX-10,y:frame.maxY-10,width:12,height:12)
            g.flat(badge,6,g.color(0xc0e8ff))
            g.symbol("checkmark",badge.insetBy(dx:2.5,dy:2.5),g.color(0x102839))
        }
    }
}

// MARK: - Lifetime and activation

final class DesktopHub {
    let preferences = HubPreferences()
    let handoff = HubHandoff()
    let shelf = HubShelf()
    var display: () -> HubDisplayModel = { HubDisplayModel() }
    var perform: (HubAction) -> Void = { _ in }
    var onPresent: () -> Void = {}
    var onMenuVisibility: (Bool) -> Void = { _ in }
    var menuWindow: () -> NSWindow? = { nil }
    var unavailableDisplay: (() -> CGDirectDisplayID?)?
    private let hotKey = HubHotKey()
    private var pulse: Timer?
    private var hoverPulse: Timer?, dwell: Timer?
    private var sampledPoint: NSPoint?
    private var movingUntil: TimeInterval = 0
    private var lastBlocked: CGDirectDisplayID?
    private var triggerMode: HubHover = .off
    private var triggerSize: HubTriggerSize = .standard
    private var targets = [HubTriggerScreen]()
    private(set) var triggerScreens = [HubTriggerScreen]()
    private var panel: HubPanel?
    private var sparePanel: HubPanel?
    private var warmup: DispatchWorkItem?
    private var surface: HubSurface?
    private var globalEvent: Any?
    private var localEvent: Any?
    private var hoverActivated = false
    private var hoverDwell = HubTriggerDwell()
    private var exitedAt: TimeInterval?
    private var suppressUntilLeave = false
    private var closing = false
    private var closingDeadline: TimeInterval = 0
    private var modal = false
    private var trackingStatusMenu = false
    private var nextSample: TimeInterval = 0
    private var feedbackUntil: TimeInterval = 0
    private var temporary = false
    private var shortcutConfigured = false
    var hotKeyActive: Bool { hotKey.registered }
    var shortcutConflict: Bool { shortcutConfigured && preferences.shortcut != .off && !hotKeyActive }
    var visible: Bool { panel != nil && !closing }
    private var blockedID: CGDirectDisplayID? { triggerScreens.count > 1 ? unavailableDisplay?() : nil }
    private var canHover: Bool {
        guard let blocked = blockedID else { return !targets.isEmpty }
        return targets.contains { $0.id != blocked }
    }
    var mustKeepMenu: Bool {
        !hotKeyActive && (shortcutConflict || !canHover)
    }

    func start() {
        hotKey.action = { [weak self] in self?.toggle() }
        // Display-input hints are advisory. An old peerActive value must
        // not suppress a real local pointer on an active extended display.
        handoff.panelBusy = { [weak self] in self?.panel != nil || self?.modal == true || self?.trackingStatusMenu == true }
        handoff.toolbarContains = { [weak self] point in self?.hoverTarget(at:point) != nil }
        shelf.update()
        applyPreferences()
        handoff.start()
        let task = DispatchWorkItem { [weak self] in
            guard let self, self.panel == nil, self.sparePanel == nil,
                  self.dwell == nil, !self.modal, !self.trackingStatusMenu,
                  let screen = HubAnchor.screen(at:NSEvent.mouseLocation) ?? NSScreen.main else { return }
            let model = self.display()
            let anchor = HubAnchor(screen).configured(self.preferences.modules,inputCount:model.inputs.count)
            self.sparePanel = HubPanel.prepared(for:anchor,model:model)
        }
        warmup = task
        DispatchQueue.main.asyncAfter(deadline:.now()+1,execute:task)
    }
    // The first connection chooses an initial source. Once joined, edits
    // from any member flow through the shared per-field merge.
    private var profileRevision: UInt64?
    private var profileWatch: Timer?
    private var profileMapped: Bool?
    private(set) var profileWarning = ""
    var profileChanged: (() -> Void)?
    var syncDisplayPreferences: (() -> Void)?
    private var syncQueued = false

    // Run after the current menu or switch action returns. Rebuilding a
    // page in the middle of the action would detach its active control.
    func requestDeskSync() {
        guard !syncQueued else { return }
        syncQueued = true
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.syncQueued = false
            self.syncDesk()
        }
    }

    private func syncDevicePreferences() {
        let options = handoff.options
        let manual = HandoffOptions(options.defaults,mapped:{ false })
        let screens = DeviceScreens(triggerScreens)
        mi_device_screen_count_sync(Int32(screens.screens.count))
        var reconfigure = false
        var refreshScreens = false

        if syncDeviceField(Int32(MI_DEVICE_HANDOFF),read:{ options.enabled ? 1 : 0 },
                           write:{ options.enabled = $0 == 1 }) { reconfigure = true }
        if syncDeviceField(Int32(MI_DEVICE_SWAP),read:{ options.allowExchanged ? 1 : 0 },
                           write:{ options.allowExchanged = $0 == 1 }) { reconfigure = true }
        let mapped = mi_desk_layout() != 0
        for held in [false,true] {
            let field = held ? Int32(MI_DEVICE_CHORD_EDGE) : Int32(MI_DEVICE_EDGE)
            let changed = syncDeviceField(field,read:{
                Int32((held ? manual.chordEdge : manual.edge).rawValue)
            },write:{ value in
                guard let side = HandoffEdge(rawValue:Int(value)) else { return }
                // Materialize a legacy mapped flag before changing its fallback.
                if held {
                    if mapped { let saved = options.chordEdge; options.chordEdge = saved }
                    manual.chordEdge = side
                } else {
                    if mapped { let saved = options.edge; options.edge = saved }
                    manual.edge = side
                }
            })
            if changed && !mapped { reconfigure = true }
        }
        let prefs = preferences
        if syncDeviceField(Int32(MI_DEVICE_HOVER),read:{
            prefs.hover == .notch ? 2 : prefs.hover == .off ? 1 : 0
        },write:{ mode in
            if (0...2).contains(mode) { prefs.hover = mode == 1 ? .off : mode == 2 ? .notch : .automatic }
        }) { refreshScreens = true }
        for keyboard in [false,true] {
            let field = keyboard ? Int32(MI_DEVICE_HANDOFF_SCREENS) : Int32(MI_DEVICE_HUB_SCREENS)
            if syncDeviceField(field,context:screens.context,read:{
                screens.mask(keyboard ? options.triggerScreens : prefs.triggerScreens)
            },write:{ value in
                guard let selection = screens.selection(value) else { return }
                if keyboard { options.triggerScreens = selection }
                else { prefs.triggerScreens = selection }
            }) { refreshScreens = true }
        }
        let iconChanged = syncDeviceField(Int32(MI_DEVICE_MENU),read:{ prefs.showMenu ? 1 : 0 },
                                          write:{ prefs.showMenu = $0 == 1 })
        if refreshScreens { configureTriggers() }
        else if iconChanged { updateIcon() }
        if reconfigure { handoff.configure() }
        mi_device_sync(Int32(MI_DEVICE_STARTUP),Autostart.isEnabled ? 1 : 0,"")
        mi_device_sync(Int32(MI_DEVICE_LINK),Store.linkEnabled ? 1 : 0,"")
        mi_device_sync(Int32(MI_DEVICE_SHELF),shelf.storedMode == .group ? 2 : shelf.storedMode == .pair ? 1 : 0,"")
        syncDisplayPreferences?()
    }
    private func watchSharedProfile() {
        let role = mi_desk_role()
        guard role == Int32(MI_DESK_HOST) || role == Int32(MI_DESK_FOLLOW) else {
            profileWatch?.invalidate()
            profileWatch = nil
            return
        }
        guard profileWatch == nil else { return }
        // No pasteboard reads or network discovery on this fast path.
        // A peer may enable the first type while its listener is stopped.
        let timer = Timer(timeInterval: 0.15, repeats: true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            if self.profileRevision != mi_desk_revision() { self.syncDesk() }
        }
        timer.tolerance = 0.025
        profileWatch = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    func syncDesk(allowPrompt:Bool = false) {
        #if !HUB_PREVIEW
        guard !modal && !trackingStatusMenu && !handoff.recording && !handoff.busy && NSApp.modalWindow == nil else { return }
        if allowPrompt && !Permissions.guideVisible && !visible && mi_desk_prompt() != 0 {
            modal = true
            let prompt = SettingsTheme.alert()
            prompt.messageText = "选择设置来源"
            prompt.informativeText = "首台电脑创建配置，其他电脑加入后均可修改通用设置，也能按设备调整键鼠、工具台和显示器。剪贴板开关会同步，内容只在配对电脑之间传送。请仅与可信电脑共享。"
            prompt.addButton(withTitle:"创建配置")
            prompt.addButton(withTitle:"加入并同步")
            prompt.addButton(withTitle:"仅本机").keyEquivalent = "\u{1b}"
            NSApp.activate(ignoringOtherApps:true)
            let result = prompt.runModal()
            modal = false
            let role = result == .alertFirstButtonReturn ? MI_DESK_HOST :
                       result == .alertSecondButtonReturn ? MI_DESK_FOLLOW : MI_DESK_LOCAL
            if mi_desk_set_role(Int32(role)) == 0 {
                ClipboardHUD.shared.showHandoff("未保存设置来源，请在「设备与同步」重试",warning:true)
            }
        }
        let options = handoff.options
        let modules = preferences.modules
        let delays = HandoffOptions.delays
        func currentPrefs() -> MIDeskPrefs {
            let current = preferences.modules
            return MIDeskPrefs(order:current.order,units:current.shelfUnits,
                               size:Int32(preferences.triggerSize.rawValue),
                               shortcut:Int32(preferences.shortcut.rawValue),
                               dwell:Int32(delays.firstIndex(of:options.delay) ?? 1))
        }
        var shared = currentPrefs()
        var redraw = false, triggersChanged = false, reload = false
        if mi_desk_prefs(&shared) != 0 {
            let updated = HubModules(order:shared.order,shelfUnits:shared.units)
            if updated != modules {
                preferences.modules = updated
                if visible && surface?.isDragging != true { closeImmediately() }
                reload = true
            }
            if let size = HubTriggerSize(rawValue:Int(shared.size)), size != preferences.triggerSize {
                preferences.triggerSize = size
                redraw = true
            }
            if let hot = HubShortcut(rawValue:Int(shared.shortcut)), hot != preferences.shortcut {
                preferences.shortcut = hot
                redraw = true
            }
            let index = Int(shared.dwell)
            if delays.indices.contains(index), options.delay != delays[index] {
                options.delay = delays[index]
                triggersChanged = true
            }
            var actual = currentPrefs()
            mi_desk_ack_prefs(&actual)
        }
        syncDevicePreferences()
        let collapse = mi_desk_collapse(Store.collapseDesktop ? 1 : 0) != 0
        if collapse != Store.collapseDesktop {
            Store.collapseDesktop = collapse
            reload = true
        }
        let limit = Int(mi_desk_limit(Int32(ClipboardSync.limitMB)))
        if ClipboardPreferences.sizes.contains(limit), limit != ClipboardSync.limitMB {
            ClipboardSync.limitMB = limit
            reload = true
        }
        let mapped = mi_desk_layout() != 0
        if mapped != profileMapped {
            profileMapped = mapped
            triggersChanged = true
        }
        var keys = options.portable
        if mi_desk_triggers(&keys) != 0 {
            let prior = profileWarning
            profileWarning = options.merge(keys,toolbar:preferences.shortcut)
            var actual = options.portable
            mi_desk_ack_triggers(&actual)
            triggersChanged = true
            if prior != profileWarning { reload = true }
        }
        let revision = mi_desk_revision()
        if profileRevision != revision {
            profileRevision = revision
            watchSharedProfile()
            ClipboardSync.tick()
            handoff.invalidateGesture()
            reload = true
        }
        if redraw { applyPreferences() }
        if triggersChanged { handoff.configure() }
        if redraw || triggersChanged || reload { profileChanged?() }
        #endif
    }

    private func startPulse() {
        guard pulse == nil else { return }
        // Keep status polling independent of display refresh. Shorten the
        // fallback for leave/reentry detection only on hover-opened panels.
        let timer = Timer(timeInterval: hoverActivated ? 0.020 : 0.055, repeats: true) { [weak self] _ in self?.sample() }
        timer.tolerance = hoverActivated ? 0.002 : 0.009
        pulse = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    func stop() {
        warmup?.cancel()
        warmup = nil
        profileWatch?.invalidate()
        profileWatch = nil
        closeImmediately()
        sparePanel?.close()
        sparePanel = nil
        stopTriggers()
        handoff.stop()
        hotKey.stop()
        shelf.stop()
    }
    func applyPreferences() {
        hotKey.stop()
        handoff.reserveToolbar(preferences.shortcut)
        hotKey.apply(preferences.shortcut)
        shortcutConfigured = true
        configureTriggers()
    }
    func screensChanged() {
        closeImmediately()
        sparePanel?.close()
        sparePanel = nil
        configureTriggers()
    }
    private func cancelDwell() {
        dwell?.invalidate()
        dwell = nil
        hoverDwell = HubTriggerDwell()
    }
    private func stopTriggers() {
        cancelDwell()
        hoverPulse?.invalidate()
        hoverPulse = nil
        sampledPoint = nil
    }
    func configureTriggers() {
        stopTriggers()
        suppressUntilLeave = false
        triggerScreens = HubTriggerScreen.connected()
        triggerMode = preferences.hover
        triggerSize = preferences.triggerSize
        let selected = preferences.triggerScreens
        handoff.updateScreens(triggerScreens, selected:handoff.options.triggerScreens)
        #if !HUB_PREVIEW
        let displays = triggerScreens.map { screen -> MIDeskRect in
            let f = screen.anchor.frame
            return MIDeskRect(x:Int32(f.minX),y:Int32(-f.maxY),w:Int32(f.width),h:Int32(f.height))
        }
        displays.withUnsafeBufferPointer { mi_desk_screens($0.baseAddress,Int32($0.count)) }
        #endif
        targets = triggerScreens.filter { $0.matches(selected, mode:triggerMode) }
        if hoverActivated && visible { dismiss() }
        updateIcon()
        guard !targets.isEmpty else { return }
        // Sample the pointer only. No event tap, input monitoring, or
        // per-tick display enumeration. Stay at low cadence when parked.
        let timer = Timer(timeInterval:0.050, repeats:true) { [weak self] timer in
            guard let self, self.panel == nil else { return }
            if !self.hotKeyActive && self.targets.count == 1 && self.triggerScreens.count > 1 {
                let blocked = self.blockedID
                if blocked != self.lastBlocked { self.updateIcon() }
            }
            let point = NSEvent.mouseLocation
            let now = ProcessInfo.processInfo.systemUptime
            if self.sampledPoint != point {
                self.sampledPoint = point
                self.movingUntil = now + 0.18
            }
            if now < self.movingUntil {
                timer.fireDate = Date(timeIntervalSinceNow:0.008)
                self.checkTrigger()
            }
        }
        timer.tolerance = 0.003
        hoverPulse = timer
        RunLoop.main.add(timer, forMode:.common)
    }
    func updateIcon() {
        lastBlocked = blockedID
        onMenuVisibility(preferences.needsIcon(hotKeyAvailable:hotKeyActive, hasTrigger:canHover))
    }
    func statusMenu() -> NSMenu {
        let menu = SettingsTheme.menu()
        menu.addItem(withTitle: "打开工具台", action: #selector(openFromMenu), keyEquivalent: "").target = self
        menu.addItem(withTitle: "设置…", action: #selector(settingsFromMenu), keyEquivalent: ",").target = self
        menu.addItem(.separator())
        menu.addItem(withTitle: "退出 OrbitHub", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q").target = NSApp
        return menu
    }
    @objc private func openFromMenu() { present() }
    @objc private func settingsFromMenu() { perform(.settings) }

    func showStatusMenu(from button: NSStatusBarButton) {
        guard !modal, !trackingStatusMenu, NSApp.modalWindow == nil, surface?.isDragging != true else { return }
        // Menu tracking spins a nested run loop. Keep the edge trigger and
        // automatic handoff paused until the user has made a selection.
        trackingStatusMenu = true
        defer { trackingStatusMenu = false }
        closeImmediately()
        let origin = NSPoint(x: button.bounds.minX, y: button.isFlipped ? button.bounds.maxY : button.bounds.minY)
        statusMenu().popUp(positioning: nil, at: origin, in: button)
    }

    func toggle() {
        if visible { dismiss() }
        else { present() }
    }
    private func usable(_ screen: NSScreen) -> Bool {
        guard NSScreen.screens.count > 1, let blocked = unavailableDisplay?(),
              let number = screen.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber
        else { return true }
        return number.uint32Value != blocked
    }
    func present() {
        let point = NSEvent.mouseLocation
        let pointerScreen = HubAnchor.screen(at: point)
        guard let screen = pointerScreen.flatMap({ usable($0) ? $0 : nil }) ??
                NSScreen.screens.first(where: usable) ?? NSScreen.main else { return }
        show(on: HubAnchor(screen), hover: false)
    }
    func notify(_ text: String) {
        if !visible { present(); temporary = true }
        feedbackUntil = ProcessInfo.processInfo.systemUptime+3
        surface?.message = text
    }

    private func sample() {
        let now = ProcessInfo.processInfo.systemUptime
        guard !modal && NSApp.modalWindow == nil else { return }
        let point = NSEvent.mouseLocation
        if let panel, let surface {
            // A large trigger can overhang a compact panel on either side.
            let inTrigger = hoverActivated && surface.containsTrigger(point, mode:triggerMode, size:triggerSize)
            if closing {
                // A hidden view can lose display-link callbacks on a Space
                // switch. Do not leave a stale panel or event monitor behind.
                if now >= closingDeadline { closeImmediately() }
                else if hoverActivated && !suppressUntilLeave && (panel.frame.contains(point) || inTrigger) {
                    exitedAt = nil
                    closing = false
                    animate(open:true)
                }
                return
            }
            guard !surface.trackingMenu else { return }
            panel.updateHint(surface.floatingHint)
            if now >= nextSample {
                if now > feedbackUntil {
                    if temporary && !surface.isDragging { dismiss(); return }
                    surface.message = nil
                }
                refresh()
            }
            guard hoverActivated, !surface.isDragging, NSEvent.pressedMouseButtons == 0 else { return }
            if inTrigger || panel.frame.insetBy(dx: -3, dy: -3).contains(point) { exitedAt = nil }
            else if let began = exitedAt {
                if now-began >= HubMotion.leaveDelay { dismiss(allowReentry:true) }
            } else { exitedAt = now }
            return
        }
    }

    // Share the exact hit test with handoff, before either dwell timer
    // fires. Even a just-dismissed strip is reserved until the pointer exits.
    private func hoverTarget(at point:NSPoint) -> HubTriggerScreen? {
        targets.first { $0.anchor.hit(point,mode:triggerMode,size:triggerSize) }
    }

    private func checkTrigger(dwelled:Bool = false) {
        guard panel == nil && !modal && !trackingStatusMenu && NSApp.modalWindow == nil else { cancelDwell(); return }
        let point = NSEvent.mouseLocation
        // A remote input hint can suppress display of the panel, but must
        // never turn its trigger into a hardware switch.
        guard let screen = hoverTarget(at:point), screen.id == nil || screen.id != blockedID else {
            if dwell != nil { cancelDwell() }
            suppressUntilLeave = false
            return
        }
        guard !suppressUntilLeave else { return }
        // Check the live location at the deadline, even if the pointer
        // stopped moving. A drag may enter immediately.
        switch hoverDwell.sample(in:screen.anchor.frame,dragging:NSEvent.pressedMouseButtons & 1 != 0,dwelled:dwelled) {
        case .wait: break
        case .open:
            cancelDwell()
            show(on:screen.anchor, hover:true)
        case .schedule:
            dwell?.invalidate()
            let timer = Timer(fire:Date(timeIntervalSinceNow:HubMotion.hoverDelay), interval:0, repeats:false) {
                [weak self] _ in self?.checkTrigger(dwelled:true)
            }
            dwell = timer
            RunLoop.main.add(timer, forMode:.common)
        }
    }

    private func show(on screenAnchor: HubAnchor, hover: Bool) {
        guard !modal && NSApp.modalWindow == nil && surface?.isDragging != true else { return }
        let model = display()
        let anchor = screenAnchor.configured(preferences.modules,inputCount:model.inputs.count)
        // Toggle twice while retracting: keep the visible material and
        // scroll position, and reverse from the current frame.
        if closing, let panel, let surface, panel.frame == anchor.window {
            closing = false
            hoverActivated = hover
            temporary = false
            exitedAt = nil
            cancelDwell()
            if !hover { panel.makeKeyAndOrderFront(nil); panel.makeFirstResponder(surface) }
            refresh(model)
            animate(open:true)
            return
        }
        closeImmediately()
        onPresent()
        let surface = HubSurface(anchor: anchor)
        surface.onAction = { [weak self] action in self?.invoke(action) }
        surface.onVoiceVolume = { value in AgentVoice.shared.update { $0.volume = value } }
        surface.onReentry = { [weak self] in
            guard let self, self.hoverActivated else { return }
            self.exitedAt = nil
            if self.closing && !self.suppressUntilLeave { self.sample() }
        }
        surface.onDrop = { [weak self] files in
            guard let self else { return false }
            self.temporary = false
            let added = self.shelf.add(files)
            self.refresh()
            return added
        }
        surface.progress = 0
        let panel: HubPanel
        if let sparePanel {
            panel = sparePanel
            if panel.frame != anchor.window { panel.setFrame(anchor.window,display:false) }
            panel.mount(surface)
        } else {
            panel = HubPanel(surface:surface,frame:anchor.window)
        }
        sparePanel = nil
        surface.bounds = anchor.canvas
        self.panel = panel
        self.surface = surface
        self.hoverActivated = hover
        self.temporary = false
        self.exitedAt = nil
        cancelDwell()
        self.closing = false
        refresh(model)
        surface.prepareReveal()
        startPulse()
        if hover { panel.orderFrontRegardless() }
        else { panel.makeKeyAndOrderFront(nil); panel.makeFirstResponder(surface) }
        let clicks: NSEvent.EventTypeMask = [.leftMouseDown,.rightMouseDown,.otherMouseDown]
        globalEvent = NSEvent.addGlobalMonitorForEvents(matching: clicks) { [weak self] _ in self?.outsideClick() }
        localEvent = NSEvent.addLocalMonitorForEvents(matching: clicks) { [weak self] event in
            if let self, event.window !== self.panel, event.window !== self.menuWindow() {
                self.outsideClick()
            }
            return event
        }
        animate(open: true)
    }
    private func outsideClick() {
        guard !modal, let surface, !surface.isDragging, !surface.trackingMenu else { return }
        dismiss()
    }
    private func refresh(_ initial: HubDisplayModel? = nil) {
        guard let surface else { return }
        nextSample = ProcessInfo.processInfo.systemUptime + 0.32
        shelf.refresh()
        var data = HubSnapshot()
        data.model = initial ?? display()
        data.online = Link.online
        data.peerAddress = Link.peerIp
        data.peerBinding = ClipboardSync.binding
        data.files = shelf.items
        data.sharing = shelf.headline
        data.shelfStatus = shelf.status
        data.importNotice = shelf.importNotice
        data.canEnable = ClipboardSync.canEnable
        data.clipStatus = ClipboardSync.status
        if surface.showsClipboard { data.currentClip = ImageClipboard.currentKind(on:.general) }
        data.enabled = ClipboardSync.mask
        data.voiceEnabled = AgentVoice.shared.preferences.enabled
        data.voiceVolume = AgentVoice.shared.preferences.volume
        surface.snapshot = data
    }

    private func animate(open: Bool) {
        surface?.reveal(open) { [weak self] in
            if !open { self?.closeImmediately() }
        }
    }
    func dismiss(allowReentry: Bool = false) {
        guard !closing, panel != nil, surface?.isDragging != true else { return }
        panel?.updateHint(nil)
        suppressUntilLeave = !allowReentry
        closing = true
        closingDeadline = ProcessInfo.processInfo.systemUptime+HubMotion.closeDuration+0.15
        animate(open: false)
    }
    func closeImmediately() {
        cancelDwell()
        sampledPoint = nil
        movingUntil = 0
        pulse?.invalidate()
        pulse = nil
        if let globalEvent { NSEvent.removeMonitor(globalEvent) }
        if let localEvent { NSEvent.removeMonitor(localEvent) }
        globalEvent = nil
        localEvent = nil
        if let panel, let surface {
            panel.detach(surface)
            sparePanel = panel
        }
        panel = nil
        surface = nil
        closing = false
    }
    func editLayout() {
        guard !modal, surface?.isDragging != true else { return }
        modal = true
        closeImmediately()
        NSApp.activate(ignoringOtherApps: true)
        let editor = HubLayoutEditor(preferences.modules,inputCount:Config.inputs.count)
        if let modules = editor.run() { preferences.modules = modules }
        modal = false
        syncDesk()
    }
    // Both entry points switch the same local preference, even when no peer is online.
    func setVoiceEnabled(_ enabled: Bool) {
        AgentVoice.shared.update { $0.enabled = enabled }
        surface?.snapshot.voiceEnabled = AgentVoice.shared.preferences.enabled
    }
    private func invoke(_ action: HubAction) {
        switch action {
        case .source,.monitor,.mirror:
            // Topology can change while a menu is tracking or before the next UI sample.
            guard let shown = surface?.snapshot.model, shown.sameDisplay(as:display()) else {
                refresh()
                return
            }
        default: break
        }
        temporary = false
        switch action {
        case .dismiss: dismiss()
        case .monitor, .mirror:
            perform(action)
        case .voice:
            guard let seen = surface?.snapshot.voiceEnabled, seen == AgentVoice.shared.preferences.enabled else {
                refresh()
                return
            }
            setVoiceEnabled(!seen)
            return
        case .toggle(let kind):
            let enable = !ClipboardSync.isEnabled(kind)
            guard let seen = surface?.snapshot,
                  seen.peerBinding == ClipboardSync.binding,
                  (seen.enabled & kind.rawValue == 0) == enable,
                  !enable || (seen.canEnable && ClipboardSync.canEnable && seen.peerAddress == Link.peerIp)
            else { refresh(); return }
            ClipboardSync.enable(enable, for: kind)
            perform(action)
        case .add, .clear:
            modal = true
            var first = surface?.shelfStart
            let screen = panel?.screen
            closeImmediately()
            switch action {
            case .clear(let files): shelf.remove(files)
            default:
                let chooser = NSOpenPanel()
                chooser.canChooseFiles = true
                chooser.canChooseDirectories = false
                chooser.resolvesAliases = false
                chooser.allowsMultipleSelection = true
                chooser.prompt = "暂存"
                NSApp.activate(ignoringOtherApps: true)
                if chooser.runModal() == .OK && shelf.add(chooser.urls) { first = 0 }
            }
            modal = false
            if let screen {
                show(on: HubAnchor(screen), hover: false)
                surface?.showShelf(animated: false, first: first)
            }
        case .editLayout:
            let screen = panel?.screen
            editLayout()
            if let screen { show(on: HubAnchor(screen), hover: false) }
        case .settings, .connection, .preferences, .source:
            suppressUntilLeave = true
            closeImmediately()
            perform(action)
        case .browse, .inputs, .capacity, .export: break
        }
        refresh()
    }
}
