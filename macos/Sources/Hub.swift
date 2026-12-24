import Cocoa
import Carbon
import QuartzCore
import UniformTypeIdentifiers

// MARK: - How the tools are reached

enum HubShortcut: Int, CaseIterable {
    case space, d, h, off
    var label: String {
        switch self {
        case .space: return "⌃⌥ 空格"
        case .d: return "⌃⌥ D"
        case .h: return "⌃⌥ H"
        case .off: return "关闭"
        }
    }
    var key: UInt32? {
        switch self {
        case .space: return UInt32(kVK_Space)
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

// IDs and layout geometry are shared with Win32. Only the enabled items
// are stored, in visual order. An intentionally empty layout stays empty.
enum HubModule: Int32, CaseIterable {
    case shelf = 1, display, clipboard, device, capacity
    var page: HubPage? {
        switch self {
        case .shelf, .capacity: return .shelf
        case .display: return .display
        case .clipboard: return .clipboard
        case .device: return nil
        }
    }
    var label: String {
        switch self {
        case .device: return "设备"
        case .capacity: return "暂存容量"
        default: return page?.label ?? ""
        }
    }
    var symbol: String {
        switch self {
        case .device: return "laptopcomputer"
        case .capacity: return "internaldrive"
        default: return page?.symbol ?? "square"
        }
    }
    var action: HubAction { page.map(HubAction.page) ?? .connection }
}

struct HubModules: Equatable {
    var order: UInt32 = UInt32(MI_HUB_DEFAULT_ORDER)
    var shelfUnits: Int32 = 2
    var visible: [HubModule] {
        (0..<mi_hub_count(order)).compactMap { HubModule(rawValue: mi_hub_id(order, $0)) }
    }
    func geometry(available: CGFloat) -> MIHubLayout {
        mi_hub_layout(order, shelfUnits, Double(available))
    }
}

struct HubPreferences {
    let defaults: UserDefaults
    init(_ defaults: UserDefaults = .standard) { self.defaults = defaults }

    var hover: HubHover {
        get { HubHover(rawValue: defaults.integer(forKey: "Hub.Hover")) ?? .automatic }
        nonmutating set { defaults.set(newValue.rawValue, forKey: "Hub.Hover") }
    }
    var shortcut: HubShortcut {
        get { HubShortcut(rawValue: defaults.integer(forKey: "Hub.Shortcut")) ?? .space }
        nonmutating set { defaults.set(newValue.rawValue, forKey: "Hub.Shortcut") }
    }
    var showMenu: Bool {
        get { !defaults.bool(forKey: "Hub.MenuHidden") }
        nonmutating set { defaults.set(!newValue, forKey: "Hub.MenuHidden") }
    }
    var page: HubPage {
        get { HubPage(rawValue: defaults.string(forKey: "Hub.Page") ?? "") ?? .shelf }
        nonmutating set { defaults.set(newValue.rawValue, forKey: "Hub.Page") }
    }

    var modules: HubModules {
        get {
            let stored = defaults.object(forKey: "Hub.ModuleOrder") as? NSNumber
            let order = stored.flatMap { UInt32(exactly: $0.int64Value) } ?? UInt32(MI_HUB_DEFAULT_ORDER)
            let units = defaults.integer(forKey: "Hub.ShelfUnits")
            return HubModules(order: mi_hub_clean(order), shelfUnits: (1...3).contains(units) ? Int32(units) : 2)
        }
        nonmutating set {
            defaults.set(Int(newValue.order), forKey: "Hub.ModuleOrder")
            defaults.set(Int(newValue.shelfUnits), forKey: "Hub.ShelfUnits")
        }
    }

    // A hidden menu icon is safe only while there is another working entry.
    func needsIcon(hotKeyAvailable: Bool, hasNotch: Bool) -> Bool {
        if showMenu { return true }
        if shortcut != .off && !hotKeyAvailable { return true }
        return !hotKeyAvailable && (hover == .off || (hover == .notch && !hasNotch))
    }
}

// Register just one shortcut, without observing other apps' keystrokes.
private final class HubHotKey {
    private var slot: EventHotKeyRef?
    private var handler: EventHandlerRef?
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
        guard let key = shortcut.key else { return }
        let id = EventHotKeyID(signature: 0x4d494855, id: 1)
        var spec = EventTypeSpec(eventClass: OSType(kEventClassKeyboard),
                                 eventKind: UInt32(kEventHotKeyPressed))
        let installed = InstallEventHandler(GetApplicationEventTarget(), { _, event, context in
            guard let event, let context else { return OSStatus(eventNotHandledErr) }
            var pressed = EventHotKeyID()
            guard GetEventParameter(event, EventParamName(kEventParamDirectObject),
                                    EventParamType(typeEventHotKeyID), nil,
                                    numericCast(MemoryLayout<EventHotKeyID>.size), nil, &pressed) == noErr,
                  pressed.signature == 0x4d494855, pressed.id == 1 else { return OSStatus(eventNotHandledErr) }
            let owner = Unmanaged<HubHotKey>.fromOpaque(context).takeUnretainedValue()
            DispatchQueue.main.async { [weak owner] in owner?.action?() }
            return noErr
        }, 1, &spec, Unmanaged.passUnretained(self).toOpaque(), &handler)
        guard installed == noErr,
              RegisterEventHotKey(key, UInt32(controlKey | optionKey), id, GetApplicationEventTarget(), 0, &slot) == noErr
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
    func configured(_ modules: HubModules) -> HubAnchor {
        var copy = self
        copy.layout = modules.geometry(available: frame.width / (enlarged ? 1.08 : 1))
        return copy
    }
    var center: CGFloat { camera?.midX ?? frame.midX }
    var topPadding: CGFloat {
        guard let camera else { return 0 }
        // The two wings leave the whole central strip clear on a MacBook.
        // Put the title below the cutout on compact scaled desktops.
        if camera.width > canvasWidth - 320 || frame.width < canvasWidth {
            return ceil(camera.height * max(1, canvasWidth/frame.width))
        }
        // The first symbols start at y=45. Normal 32–38pt cutouts fit
        // between the two wings without adding an extra menu bar height.
        return max(0, camera.height-40)
    }
    private var canvasWidth: CGFloat { CGFloat(layout.width) }
    var canvas: NSRect { logicalFrame(0) }
    var window: NSRect { panelFrame(0) }
    func logicalFrame(_ expanded: CGFloat) -> NSRect {
        NSRect(x: 0, y: 0, width: canvasWidth,
               height: HubSurface.height + topPadding + expanded * HubSurface.detailHeight)
    }
    func panelFrame(_ expanded: CGFloat) -> NSRect {
        // Scale the entire logical canvas, including drag and hit geometry.
        let scale = min(enlarged ? 1.08 : 1,frame.width/canvasWidth)
        let size = NSSize(width: (canvas.width*scale/2).rounded()*2,
                          height: (logicalFrame(expanded).height*scale).rounded())
        let x = min(max(frame.minX, center - size.width/2), frame.maxX - size.width)
        return NSRect(x: x.rounded(), y: frame.maxY-size.height, width: size.width, height: size.height)
    }
    func hit(_ point: NSPoint, mode: HubHover) -> Bool {
        guard mode != .off, point.x >= frame.minX, point.x < frame.maxX,
              point.y >= frame.minY, point.y <= frame.maxY else { return false }
        if let camera { return camera.insetBy(dx: -7, dy: -3).contains(point) }
        return mode == .automatic && abs(point.x-center) <= 68 && point.y >= frame.maxY-6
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

// MARK: - Shelf and group consent

struct HubFile: Equatable {
    let id: String
    let name: String
    let path: String
    let size: UInt64
    var url: URL { URL(fileURLWithPath: path, isDirectory: false) }
}

// The local copy retains its filename. Ask Finder for its real document
// icon, with a type-only fallback for missing and synthetic preview files.
// This cache is process-local, bounded and never part of the wire format.
private enum HubFileIcons {
    static let cache: NSCache<NSString, NSImage> = {
        let cache = NSCache<NSString, NSImage>()
        cache.countLimit = 128
        return cache
    }()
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
        cache.setObject(image, forKey: key)
        return image
    }
}

enum HubSharing: String { case local, pair, group }

final class HubShelf {
    private let defaults: UserDefaults
    static let directory = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("cn.monitorinput.switcher/Shelf", isDirectory: true)
    private let root: String
    private var key = ""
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

    private var storedMode: HubSharing {
        HubSharing(rawValue: defaults.string(forKey: "Shelf.Mode") ?? "") ?? .local
    }
    private static func copy(_ p: UnsafePointer<CChar>?) -> String {
        guard let p else { return "" }
        return String(validatingUTF8: p) ?? ""
    }
    private static var binding: String {
        var value = [CChar](repeating: 0, count: 33)
        mi_clip_binding(&value, Store.peerPin, Store.code)
        return String(cString: value)
    }
    static func cleanKey(_ value: String) -> String? {
        let text = value.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        guard text.utf8.count == 32, !text.utf8.contains(0), mi_shelf_valid_key(text) != 0 else { return nil }
        return text
    }
    private func select(_ mode: HubSharing, secret: String? = nil) {
        if mode != .local { Permissions.introduceNetwork() }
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
        if started { mi_shelf_stop(); started = false }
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
    func remove(_ item: HubFile) {
        guard items.contains(item) else { return }
        let alert = NSAlert()
        alert.messageText = "移除暂存副本？"
        alert.informativeText = mode == .local ? "原始文件会保留。" : "其他设备的暂存副本也将移除。原始文件和已拖出的文件会保留。"
        alert.addButton(withTitle: "移除")
        alert.addButton(withTitle: "取消")
        alert.buttons.last?.keyEquivalent = "\u{1b}"
        NSApp.activate(ignoringOtherApps: true)
        if alert.runModal() == .alertFirstButtonReturn && items.contains(item) {
            _ = mi_shelf_remove(item.id)
        }
    }


    private func invite() {
        guard keyAvailable else { return }
        let alert = NSAlert()
        alert.messageText = "邀请设备加入暂存区"
        alert.informativeText = "在另一台电脑点齿轮，选择「工具台 → 管理共享 → 加入共享组」，输入下面的邀请密钥。持有密钥的同网设备能接收和移除组内所有暂存文件，请勿公开。"
        let code = NSTextField(labelWithString: key)
        code.font = .monospacedSystemFont(ofSize: 15, weight: .semibold)
        code.sizeToFit()
        alert.accessoryView = code
        alert.addButton(withTitle: "完成")
        alert.runModal()
    }

    private func join() {
        let alert = NSAlert()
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
            let invalid = NSAlert()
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
        let alert = NSAlert()
        alert.messageText = "暂存区同步设置"
        alert.informativeText = "当前\(headline)。拖入后直接共享给同组设备，移除也会同步。仅与可信设备共享。暂存副本保留 7 天，切换分组不会转移原文件。\(mode == .group ? "切换前请记下本组密钥。" : "")"
        let menu = NSPopUpButton(frame: NSRect(x: 0, y: 0, width: 308, height: 26))
        menu.addItems(withTitles: choices.map { $0.rawValue })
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

enum HubPage: String, CaseIterable {
    case shelf, display, clipboard
    var label: String {
        switch self {
        case .shelf: return "暂存区"
        case .display: return "显示器"
        case .clipboard: return "剪贴板"
        }
    }
    var symbol: String {
        switch self {
        case .shelf: return "tray"
        case .display: return "display"
        case .clipboard: return "doc.on.clipboard"
        }
    }
}

struct HubSnapshot {
    var model = PanelModel()
    var online = false
    var peerAddress = ""
    var files = [HubFile]()
    var sharing = "仅本机"
    var shelfStatus = ""
    var importNotice: String?
    var clipStatus = ""
    var canEnable = false
    var enabled: Int32 = 0
}

enum HubAction: Equatable {
    case settings, connection, editLayout, dismiss, collapse, resume, add, clear(HubFile), export(HubFile)
    case page(HubPage), monitor(Int), source(UInt16), mirror, toggle(ClipboardKind), browse(Int)
}

// The wings precede the drop. Text arrives after the cutout has cleared
// it. Exit uses the same curves in reverse, so a mid-motion click is safe.
enum HubMotion {
    static func phase(_ t: CGFloat, from: CGFloat, to: CGFloat) -> CGFloat {
        let p = min(1, max(0, (t-from)/(to-from)))
        return p*p*(3-2*p)
    }
    static func spread(_ t: CGFloat) -> CGFloat {
        let p = 1-min(1,max(0,t/0.83))
        return 1-p*p*p
    }
    static func settle(_ t: CGFloat) -> CGFloat {
        let p = min(1, max(0,t))-1
        return 1 + p*p*(1.42*p+0.42)
    }
    static func depth(_ t: CGFloat) -> CGFloat { settle((t-0.09)/0.91) }
}

private final class HubPanel: NSPanel {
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
        contentView = surface
        setFrame(frame, display: false)
    }
}

final class HubSurface: NSView, NSDraggingSource {
    static let height: CGFloat = 144 // 134pt body and 10pt shadow
    static let detailHeight: CGFloat = 188
    private let g = Glass(dark: true)
    private var ink: NSColor { g.color(0xf6f7fa) }
    private var muted: NSColor { g.color(0xa7acb8) }
    private var accent: NSColor { g.color(0x78bdff) }
    private var mint: NSColor { g.color(0x62d9b1) }
    private let anchor: HubAnchor
    private let camera: NSRect?
    private let inset: CGFloat
    private var targets = [(NSRect, HubAction)]()
    private var tracking: NSTrackingArea?
    private var pointer: NSPoint?
    private var pressed: (action: HubAction, point: NSPoint)?
    private var pageStart = 0
    private var draggingIn = false
    private var dragWarningUntil: TimeInterval = 0
    private var draggingOut = false
    private var expanded: CGFloat = 0
    private var reveal: CGFloat = 0
    private var detailTimer: Timer?
    private var hoverTimer: Timer?
    private var hovered: Int32?
    private var keyboardIndex: Int32?
    private var lastPageTurn: TimeInterval = 0
    private var scrollTimer: Timer?
    private var snapTimer: Timer?
    private var destination: Double = 0
    private(set) var offset: Double = 0
    private var targetClip: NSRect?
    private var geometry: MIHubLayout { anchor.layout }
    private var slotCount: Int32 { geometry.count + max(0, geometry.visible - geometry.units) }
    private var viewport: NSRect { box(26,36,bounds.width-52,83) }
    private var gearRect: NSRect { box(bounds.width-54,3,28,28) }
    private var detailWidth: CGFloat { min(676, bounds.width-64) }
    private var detailLeft: CGFloat { (bounds.width-detailWidth)/2 }
    private var detailRight: CGFloat { detailLeft+detailWidth }
    private var overGear = false
    private var gearHeat: CGFloat = 0
    private var warmth = [Int32: CGFloat]()
    private var selectedFiles = Set<String>()
    var isDragging: Bool { draggingIn || draggingOut }
    private var switchTimer: Timer?
    private var switchPositions = [ClipboardKind: CGFloat]()
    var snapshot = HubSnapshot() {
        didSet {
            if oldValue.enabled != snapshot.enabled { animateSwitches(from: oldValue.enabled) }
        }
    }
    var onAction: ((HubAction) -> Void)?
    var onDrop: (([URL]) -> Bool)?
    var message: String?
    var progress: CGFloat = 1 { didSet { needsDisplay = true } }
    private(set) var page: HubPage?
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    init(anchor: HubAnchor) {
        self.anchor = anchor
        camera = anchor.camera
        inset = anchor.topPadding
        super.init(frame: NSRect(origin: .zero, size: anchor.window.size))
        bounds = anchor.canvas
        registerForDraggedTypes([.fileURL])
    }
    required init?(coder: NSCoder) { fatalError() }

    private func animateSwitches(from oldMask: Int32) {
        switchTimer?.invalidate()
        guard page == .clipboard, g.motion else {
            switchPositions.removeAll()
            needsDisplay = true
            return
        }
        // A rapid second click reverses the thumb at its current position.
        var start = switchPositions
        for kind in ClipboardKind.allCases where start[kind] == nil {
            start[kind] = oldMask & kind.rawValue != 0 ? 1 : 0
        }
        switchPositions = start
        let origins = start
        let began = ProcessInfo.processInfo.systemUptime
        let timer = Timer(timeInterval: 1.0/60, repeats: true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            let elapsed = CGFloat(ProcessInfo.processInfo.systemUptime-began)
            let t = HubMotion.phase(elapsed, from: 0, to: 0.18)
            for kind in ClipboardKind.allCases {
                let target: CGFloat = self.snapshot.enabled & kind.rawValue != 0 ? 1 : 0
                let origin = origins[kind] ?? target
                self.switchPositions[kind] = origin+(target-origin)*t
            }
            if t >= 1 || self.page != .clipboard {
                self.switchPositions.removeAll()
                timer.invalidate()
            }
            self.needsDisplay = true
        }
        switchTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    private func resize(_ amount: CGFloat) {
        guard expanded != amount else { return }
        expanded = amount
        let frame = anchor.panelFrame(amount)
        if let window { window.setFrame(frame, display: false) }
        else { setFrameSize(frame.size) }
        bounds = anchor.logicalFrame(amount)
    }

    func select(_ next: HubPage?, animated: Bool) {
        detailTimer?.invalidate()
        detailTimer = nil
        let start = expanded
        let target: CGFloat = next == nil ? 0 : 1
        let switchPage = page != nil && page != next && next != nil
        if let next { page = next }
        let startReveal = switchPage ? 0 : reveal
        needsDisplay = true
        guard animated, g.motion else {
            page = next
            reveal = target
            resize(target)
            return
        }
        let began = ProcessInfo.processInfo.systemUptime
        let timer = Timer(timeInterval: 1.0/60, repeats: true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            let elapsed = ProcessInfo.processInfo.systemUptime-began
            let t = CGFloat(min(1, elapsed/(switchPage ? 0.16 : next == nil ? 0.19 : 0.29)))
            let eased = next == nil ? HubMotion.phase(t, from: 0, to: 1) : HubMotion.settle(t)
            self.resize(start+(target-start)*eased)
            let fade = HubMotion.phase(t, from: next == nil || switchPage ? 0 : 0.18, to: next == nil ? 0.72 : 1)
            self.reveal = startReveal+(target-startReveal)*fade
            if t >= 1 {
                self.page = next
                self.resize(target)
                timer.invalidate()
            }
            self.needsDisplay = true
        }
        detailTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    private func updateHover() {
        let next = hit(viewport) ? (0..<slotCount).first { hit(section($0)) } : nil
        let gear = hit(gearRect)
        guard next != hovered || gear != overGear else { return }
        hovered = next
        overGear = gear
        hoverTimer?.invalidate()
        if !g.motion {
            for page in 0..<slotCount { warmth[page] = page == next ? 1 : 0 }
            return
        }
        let timer = Timer(timeInterval: 1.0/60, repeats: true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            var active = false
            for item in 0..<self.slotCount {
                let goal: CGFloat = item == next ? 1 : 0
                let old = self.warmth[item] ?? 0
                let distance = goal-old
                if abs(distance) > 0.015 {
                    self.warmth[item] = old + distance*0.3
                    active = true
                } else { self.warmth[item] = goal }
            }
            let angleTarget: CGFloat = gear ? 1 : 0
            let distance = angleTarget-self.gearHeat
            if abs(distance) > 0.015 {
                self.gearHeat += distance*0.28
                active = true
            } else { self.gearHeat = angleTarget }
            self.needsDisplay = true
            if !active { timer.invalidate() }
        }
        hoverTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(rect: .zero, options: [.activeAlways, .inVisibleRect, .mouseMoved,
                                                       .mouseEnteredAndExited], owner: self, userInfo: nil)
        addTrackingArea(area)
        tracking = area
    }
    override func mouseEntered(with event: NSEvent) { mouseMoved(with: event) }
    override func mouseMoved(with event: NSEvent) {
        pointer = convert(event.locationInWindow, from: nil)
        updateHover()
        needsDisplay = true
    }
    override func mouseExited(with event: NSEvent) { pointer = nil; updateHover(); needsDisplay = true }
    private func hit(_ box: NSRect) -> Bool {
        guard let pointer, targetClip?.contains(pointer) != false else { return false }
        return box.contains(pointer)
    }
    private func target(_ rect: NSRect, _ action: HubAction) {
        let clipped = targetClip.map { rect.intersection($0) } ?? rect
        if !clipped.isEmpty { targets.append((clipped, action)) }
    }
    func action(at point: NSPoint) -> HubAction? {
        targets.last { $0.0.contains(point) }?.1
    }
    override func mouseDown(with event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        keyboardIndex = nil
        pressed = action(at: p).map { ($0, p) }
    }
    override func mouseUp(with event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        defer { pressed = nil }
        guard let pressed, action(at: p) == pressed.action else { return }
        switch pressed.action {
        case .browse(let next):
            pageStart = next
            needsDisplay = true
        case .export(let file):
            if event.modifierFlags.contains(.command) {
                if !selectedFiles.insert(file.id).inserted { selectedFiles.remove(file.id) }
                needsDisplay = true
            } else if page != .shelf {
                selectedFiles.removeAll()
                onAction?(.page(.shelf))
            } else if event.clickCount > 1 {
                NSWorkspace.shared.activateFileViewerSelecting([file.url])
            } else {
                selectedFiles = [file.id]
                needsDisplay = true
            }
        default: onAction?(pressed.action)
        }
    }
    override func cancelOperation(_ sender: Any?) { onAction?(.dismiss) }
    private func module(at index: Int32) -> HubModule? {
        HubModule(rawValue: mi_hub_id(geometry.order, index))
    }
    private func setOffset(_ value: Double) {
        guard value != offset else { return }
        offset = value
        pressed = nil
        updateHover()
        needsDisplay = true
    }
    private func scroll(to goal: Double, animated: Bool) {
        snapTimer?.invalidate()
        destination = mi_hub_clamp(geometry, goal)
        scrollTimer?.invalidate()
        guard animated, g.motion, destination != offset else {
            setOffset(destination)
            return
        }
        let start = offset
        let began = ProcessInfo.processInfo.systemUptime
        let timer = Timer(timeInterval: 1.0/60, repeats: true) { [weak self] timer in
            guard let self else { timer.invalidate(); return }
            let t = min(1, (ProcessInfo.processInfo.systemUptime - began) / 0.19)
            let fraction = 1 - pow(1-t, 3)
            self.setOffset(start + (self.destination - start) * fraction)
            if t >= 1 { timer.invalidate() }
        }
        scrollTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    func scroll(horizontal: CGFloat, vertical: CGFloat, precise: Bool) {
        let delta = abs(horizontal) > abs(vertical) ? horizontal : vertical
        guard delta != 0, geometry.maxScroll > 0, !isDragging else { return }
        keyboardIndex = nil
        let value = precise ? Double(delta) : (delta > 0 ? Double(MI_HUB_UNIT) : -Double(MI_HUB_UNIT))
        scroll(to: (precise ? offset : destination) - value, animated: !precise)
        let timer = Timer(timeInterval: 0.155, repeats: false) { [weak self] _ in
            self?.settleScroll(animated: true)
        }
        snapTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    func settleScroll(animated: Bool) {
        let unit = Double(MI_HUB_UNIT)
        let goal = (destination/unit).rounded()*unit
        if goal != destination || !animated { scroll(to: goal, animated: animated) }
    }
    override func scrollWheel(with event: NSEvent) {
        let y = convert(event.locationInWindow, from: nil).y
        if page == .shelf, y >= inset+134, abs(event.scrollingDeltaY) > abs(event.scrollingDeltaX) {
            guard !isDragging, event.momentumPhase.isEmpty, event.timestamp-lastPageTurn > 0.32 else { return }
            let limit = detailWidth < 600 ? 6 : 8
            let next = pageStart + (event.scrollingDeltaY > 0 ? -limit : limit)
            if next >= 0, next < snapshot.files.count {
                pageStart = next
                lastPageTurn = event.timestamp
                needsDisplay = true
            }
            return
        }
        scroll(horizontal: event.scrollingDeltaX, vertical: event.scrollingDeltaY,
               precise: event.hasPreciseScrollingDeltas)
    }
    private func focus(_ index: Int32) {
        keyboardIndex = index
        scroll(to: mi_hub_reveal(geometry, index, offset), animated: true)
        needsDisplay = true
    }
    func resume(_ preferred: HubPage) {
        let slots = 0..<slotCount
        let index = slots.first { module(at: $0)?.page == preferred } ?? 0
        focus(index)
        onAction?(module(at: index)?.action ?? .editLayout)
    }
    override func keyDown(with event: NSEvent) {
        switch event.keyCode {
        case UInt16(kVK_Escape): onAction?(.dismiss)
        case UInt16(kVK_Return), UInt16(kVK_Space), UInt16(kVK_DownArrow):
            if let index = keyboardIndex {
                onAction?(module(at: index)?.action ?? .editLayout)
            } else if page == nil { onAction?(.resume) }
        case UInt16(kVK_UpArrow): onAction?(.collapse)
        case UInt16(kVK_LeftArrow), UInt16(kVK_RightArrow), UInt16(kVK_Tab):
            let back = event.keyCode == UInt16(kVK_LeftArrow) ||
                (event.keyCode == UInt16(kVK_Tab) && event.modifierFlags.contains(.shift))
            let active = keyboardIndex ?? (0..<slotCount).first { page != nil && module(at: $0)?.page == page }
            let i: Int32 = active.map { ($0+slotCount+(back ? -1 : 1)) % slotCount } ?? (back ? slotCount-1 : 0)
            focus(i)
            if let detail = module(at: i)?.page, page != nil && page != detail { onAction?(.page(detail)) }
        default: super.keyDown(with: event)
        }
    }

    // When the shelf is hidden only an explicitly opened shelf detail can
    // accept a drop. Never import into an invisible (possibly shared) area.
    var allowsDrop: Bool {
        mi_hub_index(geometry.order, HubModule.shelf.rawValue) >= 0 || (page == .shelf && reveal == 1)
    }
    private func accept(_ info: NSDraggingInfo) -> NSDragOperation {
        guard !draggingOut, info.draggingSourceOperationMask.contains(.copy),
              info.draggingPasteboard.types?.contains(.fileURL) == true else { return [] }
        guard allowsDrop else {
            dragWarningUntil = ProcessInfo.processInfo.systemUptime+1.5
            needsDisplay = true
            return []
        }
        if !draggingIn {
            let shelf = mi_hub_index(geometry.order, HubModule.shelf.rawValue)
            settleScroll(animated: false)
            scroll(to: mi_hub_reveal(geometry, shelf, offset), animated: false)
            if page != nil && page != .shelf { select(.shelf, animated: true) }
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
        if accepted { pageStart = 0 }
        return accepted
    }
    override func mouseDragged(with event: NSEvent) {
        guard let pressed, case .export(let item) = pressed.action, snapshot.files.contains(item) else { return }
        let point = convert(event.locationInWindow, from: nil)
        guard hypot(point.x-pressed.point.x, point.y-pressed.point.y) > 3 else { return }
        self.pressed = nil
        let files = selectedFiles.contains(item.id) ? snapshot.files.filter { selectedFiles.contains($0.id) } : [item]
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
    private func icon(_ name: String, _ rect: NSRect, _ action: HubAction, tint: NSColor? = nil) {
        target(rect, action)
        if hit(rect) { g.flat(rect, 7, g.color(0xffffff, 0.09)) }
        let diameter = min(16, rect.height-6)
        g.symbol(name, NSRect(x: rect.midX-diameter/2, y: rect.midY-diameter/2,
                              width: diameter, height: diameter), hit(rect) ? ink : tint ?? muted)
    }
    private func link(_ title: String, _ rect: NSRect, _ action: HubAction, emphasis: Bool = false) {
        target(rect, action)
        if hit(rect) { g.flat(rect, 7, g.color(0xffffff, 0.08)) }
        label(title, in: rect, size: 12, weight: .medium, color: hit(rect) ? ink : emphasis ? accent : muted,
              alignment: .center)
    }

    override func draw(_ dirtyRect: NSRect) {
        targets.removeAll()
        NSGraphicsContext.saveGraphicsState()
        defer { NSGraphicsContext.restoreGraphicsState() }
        let w = min(bounds.width, (camera?.width ?? 145)+20)
        let h = camera?.height ?? 5
        let open = progress
        let width = w+(bounds.width-w)*HubMotion.spread(open)
        let bottom = h+(bounds.height-h-10)*HubMotion.depth(open)
        let left = (bounds.width-width)/2
        let right = bounds.width-left
        let radius = min(26, bottom/3)
        let shoulder = min(10, bottom/3)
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
        NSGraphicsContext.saveGraphicsState()
        let shadow = NSShadow()
        shadow.shadowOffset = NSSize(width: 0, height: -2)
        shadow.shadowColor = g.color(0, 0.36)
        shadow.shadowBlurRadius = 6
        shadow.set()
        NSColor.black.setFill()
        path.fill()
        NSGraphicsContext.restoreGraphicsState()
        path.addClip()
        NSGradient(starting: g.color(0x030304), ending: g.color(0x151619))?.draw(
            in: NSRect(x: 0, y: 0, width: bounds.width, height: 130+inset), angle: 90)
        g.color(0x151619).setFill()
        box(0,130,bounds.width,bounds.height).fill()
        g.color(0xffffff,0.08).setStroke()
        path.lineWidth = 1
        path.stroke()

        let chrome = HubMotion.phase(open, from: 0.30, to: 0.77)
        let body = HubMotion.phase(open, from: 0.42, to: 1)
        drawGroup(alpha: chrome, shift: -3*(1-chrome)) { drawHeader() }
        drawGroup(alpha: body, shift: -9*(1-body)) { drawOverview() }
        guard let page, reveal > 0 else { return }
        drawGroup(alpha: reveal * body, shift: -8*(1-reveal)) {
            g.color(0xffffff, 0.085).setFill()
            box(detailLeft,130,detailWidth,1).fill()
            icon("chevron.up", box(detailRight-29,142,29,28), .collapse)
            switch page {
            case .shelf: drawShelf()
            case .display: drawDisplay()
            case .clipboard: drawClipboard()
            }
        }
    }

    private func drawGroup(alpha: CGFloat, shift: CGFloat, content: () -> Void) {
        guard alpha > 0, let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.saveGState()
        ctx.setAlpha(alpha)
        ctx.translateBy(x: 0, y: shift)
        ctx.beginTransparencyLayer(auxiliaryInfo: nil)
        content()
        ctx.endTransparencyLayer()
        ctx.restoreGState()
    }
    private func section(_ index: Int32) -> NSRect {
        box(CGFloat(mi_hub_x(geometry, index, offset)), 36, CGFloat(mi_hub_width(geometry, index)), 83)
    }

    private func drawHeader() {
        if let ctx = NSGraphicsContext.current?.cgContext {
            ctx.saveGState()
            ctx.translateBy(x: 35, y: inset+17)
            ctx.scaleBy(x: 0.80, y: 0.80)
            ctx.rotate(by: -.pi/5)
            ctx.setLineWidth(1.55)
            ctx.setStrokeColor(accent.cgColor)
            ctx.strokeEllipse(in: NSRect(x: -11, y: -5.8, width: 22, height: 11.6))
            ctx.setFillColor(accent.cgColor)
            ctx.fillEllipse(in: NSRect(x: -3.2, y: -3.2, width: 6.4, height: 6.4))
            ctx.setFillColor(g.color(0xd5ecff).cgColor)
            ctx.fillEllipse(in: NSRect(x: 6.1, y: -5.7, width: 4, height: 4))
            ctx.restoreGState()
        }
        label("OrbitHub", in: box(49,3,92,28), size: 13, weight: .semibold, color: ink)
        let right = bounds.width - 62
        let blocked = ProcessInfo.processInfo.systemUptime < dragWarningUntil
        let brief = blocked ? "请先添加暂存区" : message ?? snapshot.importNotice
        if let brief {
            let start = (camera?.height ?? 0) > inset ? bounds.midX + (camera?.width ?? 0)/2 + 6 : 158
            label(brief, in: box(start,3,right-start,28), size: 11, color: accent, alignment: .right)
        } else {
            (snapshot.online ? mint : muted).setFill()
            NSBezierPath(ovalIn: box(right-55,14,6,6)).fill()
            label(snapshot.online ? "已连接" : "离线", in: box(right-42,3,42,28), size: 11, color: muted)
        }
        let gear = gearRect
        target(gear,.settings)
        if let ctx = NSGraphicsContext.current?.cgContext {
            ctx.saveGState()
            ctx.translateBy(x: gear.midX, y: gear.midY)
            ctx.rotate(by: gearHeat * 0.45)
            g.symbol("gearshape",NSRect(x:-8,y:-8,width:16,height:16),overGear ? accent : muted)
            ctx.restoreGState()
        }
    }

    private func drawOverview() {
        let area = viewport
        NSGraphicsContext.saveGraphicsState()
        NSBezierPath(rect: area).addClip()
        targetClip = area
        for index in 0..<slotCount {
            let slot = section(index)
            guard slot.intersects(area) else { continue }
            let module = module(at: index)
            // The shelf can straddle the viewport after scrolling by one
            // unit. Reflow its header, add button and complete file tiles
            // within the visible columns; never leave half a drag target.
            let rect = module == .shelf ? slot.intersection(area) : slot
            guard rect.width >= 146 else { continue }
            target(rect, module?.action ?? .editLayout)
            let active = page != nil && module?.page == page
            let heat = max(active ? 0.65 : 0, warmth[index] ?? 0)
            let focus = keyboardIndex == index
            if heat > 0 || focus {
                g.flat(rect.insetBy(dx: 2, dy: 1), 12, g.color(0xffffff, heat*0.055),
                       focus ? accent.withAlphaComponent(0.70) : nil)
            }
            if rect.minX > area.minX {
                g.color(0xffffff, 0.105).setFill()
                box(rect.minX, 45, 1, 64).fill()
            }
            guard let module else {
                let r = rect.insetBy(dx: 9, dy: 9)
                let edge = NSBezierPath(roundedRect: r, xRadius: 10, yRadius: 10)
                edge.setLineDash([4,4],count:2,phase:0)
                g.color(0xffffff, 0.15).setStroke()
                edge.stroke()
                g.symbol("plus", box(r.midX-41,70,15,15), accent)
                label("添加模块", in: box(r.midX-19,62,66,31), size: 13, weight: .medium, color: muted)
                continue
            }
            let tint = active ? accent : muted
            let x = rect.minX
            g.symbol(module.symbol, box(x+9,45,16,16), tint)
            let title = module == .display && !snapshot.model.monitors.isEmpty ? snapshot.model.headerTitle : module.label
            label(title, in: box(x+30,38,rect.width-41,29), size: 13, weight: .medium, color: tint)
            if module == .shelf {
                let hidden = Int(((rect.minX - slot.minX) / CGFloat(MI_HUB_UNIT)).rounded())
                drawShelfOverview(rect, tint: tint, hiddenUnits: hidden)
                continue
            }
            let value: String
            switch module {
            case .display:
                let model = snapshot.model
                value = model.selectedSeg.map { model.inputs[$0].short } ?? model.currentLabel
            case .clipboard: value = clipboardSummary
            case .device:
                value = snapshot.online ? (snapshot.peerAddress.isEmpty ? "已连接" : snapshot.peerAddress) : "离线"
            case .capacity:
                let used = snapshot.files.reduce(UInt64(0)) { $0 + $1.size }
                value = used == 0 ? "0 MB" : ByteCountFormatter.string(fromByteCount: Int64(clamping: used),
                                                                       countStyle: .binary)
            case .shelf: continue
            }
            let arrow = module == .device ? "chevron.right" : (active ? "chevron.up" : "chevron.down")
            let size: CGFloat = value.count > 12 ? 14 : value.count > 8 ? 16 : 19
            label(value, in: box(x+8,69,131,42), size: size, weight: .semibold, color: ink)
            g.symbol(arrow, box(rect.maxX-26,82,13,16), tint)
        }
        targetClip = nil
        NSGraphicsContext.restoreGraphicsState()
        if geometry.maxScroll > 0 {
            let track = box(bounds.midX-42,123,84,3)
            let width = track.width * CGFloat(geometry.visible) / CGFloat(geometry.units)
            let x = track.minX + (track.width-width)*CGFloat(offset/geometry.maxScroll)
            g.flat(track,1.5,g.color(0xffffff,0.1))
            g.flat(box(x,123,width,3),1.5,g.color(0xffffff,0.54))
        }
    }

    private func drawShelfOverview(_ rect: NSRect, tint: NSColor, hiddenUnits: Int) {
        let x = rect.minX
        let count = String(snapshot.files.count)
        label(count,in: box(x+76,38,30,29),size:12,color:tint)
        let arrow = x+82+CGFloat(count.count)*8
        g.symbol(page == .shelf ? "chevron.up" : "chevron.down",box(arrow,46,12,14), tint)
        icon("plus", box(rect.maxX-34,39,28,28), .add, tint: accent)
        let inner = box(x+9,70,rect.width-18,40)
        if draggingIn || snapshot.files.isEmpty {
            target(inner,.add)
            g.flat(inner,10,g.color(0x78bdff, draggingIn ? 0.14 : hit(inner) ? 0.08 : 0.03))
            let outline = NSBezierPath(roundedRect:inner, xRadius:10, yRadius:10)
            outline.setLineDash([4,4],count:2,phase:0)
            outline.lineWidth = 1
            (draggingIn ? accent : g.color(0x424852)).setStroke()
            outline.stroke()
            g.symbol("arrow.down.to.line",box(inner.midX-55,82,16,16),accent)
            label(draggingIn ? "松开以暂存" : "拖入或添加文件",in: box(inner.midX-31,70,102,40),size:13,
                  weight:.medium,color:draggingIn ? ink : muted)
        } else {
            let slots = max(1,Int((rect.width/CGFloat(MI_HUB_UNIT)).rounded())*2-1)
            let step = (inner.width+8)/CGFloat(slots)
            // Match the Windows preview. A left-clipped cell advances the
            // sample by two files, keeping the visible tail in place.
            let first = max(0, min(2*hiddenUnits, snapshot.files.count-slots))
            for (i,file) in snapshot.files.dropFirst(first).prefix(slots).enumerated() {
                fileTile(file, box(inner.minX+CGFloat(i)*step,70,step-8,40), compact: true)
            }
        }
    }
    private var clipboardSummary: String {
        let value: String
        if !snapshot.canEnable { value = snapshot.enabled == 0 ? "未连接" : "等待连接" }
        else if snapshot.enabled == 0 { value = "已关闭" }
        else if ["权限","允许","失败","无法","检查","不可用","不足"].contains(where: { snapshot.clipStatus.contains($0) }) {
            value = "同步异常"
        } else {
            switch snapshot.enabled {
            case ClipboardKind.image.rawValue: value = "仅图片"
            case ClipboardKind.text.rawValue: value = "仅文本"
            case ClipboardKind.files.rawValue: value = "仅文件"
            case 7: value = "全部同步"
            default: value = "部分同步"
            }
        }
        return value
    }

    private func fileTile(_ file: HubFile, _ rect: NSRect, compact: Bool) {
        let hover = hit(rect), selected = selectedFiles.contains(file.id)
        target(rect,.export(file))
        g.flat(rect,11,g.color(selected ? 0x223a51 : hover ? 0x30343b : 0x222328),
               selected ? accent.withAlphaComponent(0.65) : nil)
        let x = rect.minX
        let size: CGFloat = compact ? 26 : 32
        let frame = NSRect(x: x+6, y: rect.midY-size/2, width: size, height: size)
        let image = HubFileIcons.image(file)
        if image.isValid {
            image.draw(in: frame, from: .zero, operation: .sourceOver, fraction: 1,
                       respectFlipped: true, hints: nil)
        } else { g.symbol("doc", frame.insetBy(dx: 3, dy: 3), accent) }
        let textX = frame.maxX + 4
        let name = NSRect(x:textX,y:rect.midY-(compact ? 11 : 20),
                          width:rect.maxX-textX-(hover && !compact ? 26 : 6),height:22)
        let stem = (file.name as NSString).deletingPathExtension
        label(compact && !stem.isEmpty ? stem : file.name, in:name, size:compact ? 12 : 13,
              weight:.medium, color:ink, filename:true)
        if !compact {
            let size = ByteCountFormatter.string(fromByteCount: Int64(clamping:file.size), countStyle:.file)
            label(size, in:NSRect(x:textX,y:rect.midY,width:rect.maxX-textX-6,height:20),size:11,color:muted)
            if hover {
                icon("xmark",NSRect(x:rect.maxX-25,y:rect.minY+5,width:21,height:22),.clear(file))
            }
        }
    }

    private func drawShelf() {
        let count = snapshot.files.count
        let cols = detailWidth < 600 ? 3 : 4
        let limit = 2*cols
        pageStart = min(pageStart, max(0, (count-1)/limit*limit))
        let left = detailLeft, right = detailRight
        let shares = min(196, detailWidth*0.33)
        let end = right - (count > limit ? 201 : 89)
        label(snapshot.sharing, in:box(left,141,shares,30),size:13,weight:.medium,color:ink)
        label(snapshot.importNotice ?? snapshot.shelfStatus, in:box(left+shares+6,141,end-left-shares-6,30),
              size:12,color:muted)
        icon("plus", box(right-71,142,28,28), .add, tint: accent)
        if count > limit {
            if pageStart > 0 { icon("chevron.left",box(right-195,144,24,24),.browse(pageStart-limit)) }
            label("\(pageStart/limit+1) / \((count+limit-1)/limit)",in:box(right-169,141,56,30),size:12,
                  color:muted,alignment:.center)
            if pageStart+limit < count { icon("chevron.right",box(right-111,144,24,24),.browse(pageStart+limit)) }
        }
        if count == 0 || draggingIn {
            let empty = box(left,183,detailWidth,119)
            target(empty,.add)
            g.flat(empty,14,g.color(0x78bdff, draggingIn ? 0.14 : hit(empty) ? 0.09 : 0.045))
            g.symbol("tray.and.arrow.down",box(bounds.midX-14,207,28,28),accent)
            label(draggingIn ? "松开以暂存" : "拖入文件或点击添加",
                  in:box(left,243,detailWidth,26),size:14,color:ink,alignment:.center)
            return
        }
        let step = (detailWidth+8)/CGFloat(cols)
        for (i,file) in snapshot.files.dropFirst(pageStart).prefix(limit).enumerated() {
            fileTile(file,box(left+CGFloat(i%cols)*step,181+CGFloat(i/cols)*66,step-8,58),compact:false)
        }
    }
    private func drawDisplay() {
        let model = snapshot.model
        let left = detailLeft, right = detailRight
        let titleWidth = min(222,detailWidth*0.35)
        label(model.headerTitle,in:box(left,141,titleWidth,30),size:13,weight:.medium,color:ink)
        label(model.currentLabel,in:box(left+titleWidth+7,141,detailWidth-titleWidth-188,30),size:12,color:muted)
        if model.monitors.count > 1 {
            link("切换显示器",box(right-164,142,100,28),.monitor((model.monIndex+1)%model.monitors.count),emphasis:true)
        } else if model.canMirror {
            link(model.isMirrored ? "恢复扩展" : "镜像到内建屏",box(right-175,142,120,28),.mirror,emphasis:true)
        }
        let cols = min(4,max(1,model.inputs.count))
        let width = (detailWidth+8)/CGFloat(cols)-8
        let height: CGFloat = model.inputs.count > 4 ? 58 : 123
        for (i,input) in model.inputs.prefix(8).enumerated() {
            let x = left+CGFloat(i%cols)*(width+8)
            let y = 181+CGFloat(i/cols)*66
            let rect = box(x,y,width,height)
            let chosen = input.code == model.currentCode
            target(rect,.source(input.code))
            g.flat(rect,11,g.color(chosen ? 0x20364b : hit(rect) ? 0x33363b : 0x232428),
                   chosen ? accent.withAlphaComponent(0.6) : nil)
            let sub = input.code == model.selfCode ? "本机" : input.code == model.peerCode ? "对端" : ""
            let cy = y+height/2
            label(input.short, in: box(x+14,cy-23,width-28,26), size:15,weight:.semibold,
                  color:chosen ? accent : ink, alignment:.center)
            label(sub.isEmpty ? (chosen ? "当前输入" : "切换") : sub,in:box(x+14,cy+4,width-28,18),
                  size:12,color:chosen ? accent : muted,alignment:.center)
            if chosen { g.symbol("checkmark",box(x+width-27,y+9,15,15),accent) }
        }
        if model.inputs.isEmpty {
            label("未检测到显示器",in:box(left,181,detailWidth,124),size:14,color:muted,alignment:.center)
        }
    }
    private func drawClipboard() {
        label("剪贴板同步",in:box(detailLeft,141,100,30),size:13,weight:.medium,color:ink)
        label(snapshot.clipStatus,in:box(detailLeft+106,141,detailWidth-161,30),size:12,color:muted)
        let kinds: [(ClipboardKind,String,String,String)] = [
            (.image,"photo","图片","截图和单张静态图片"),
            (.text,"text.alignleft","文本","可能含口令和验证码"),
            (.files,"doc","文件","超过 50 MB 时确认发送")
        ]
        for (i,entry) in kinds.enumerated() {
            let (kind,symbol,name,detail) = entry
            let step = (detailWidth+8)/3
            let x = detailLeft+CGFloat(i)*step
            let rect = box(x,181,step-8,123)
            let on = snapshot.enabled & kind.rawValue != 0
            let allowed = on || snapshot.canEnable
            if allowed { target(rect,.toggle(kind)) }
            g.flat(rect,13,g.color(allowed && hit(rect) ? 0x32343a : 0x232428))
            g.symbol(symbol,box(x+15,199,22,22),on ? accent : muted)
            label(name,in:box(x+15,233,rect.width-30,24),size:15,weight:.semibold,color:ink)
            label(detail,in:box(x+15,259,rect.width-24,24),size:rect.width < 180 ? 11 : 12,color:muted)
            let amount = switchPositions[kind] ?? (on ? 1 : 0)
            let track = box(rect.maxX-54,200,38,20)
            g.flat(track,10,g.color(0x51535a))
            if amount > 0 { g.flat(track,10,mint.withAlphaComponent(amount)) }
            let thumb = box(rect.maxX-52+18*amount,202,16,16)
            g.flat(thumb,8,allowed ? ink : muted)
            if amount > 0 { g.flat(thumb,8,g.color(0x14332b,amount)) }
        }
    }
}

// MARK: - Lifetime and activation

final class DesktopHub {
    let preferences = HubPreferences()
    let shelf = HubShelf()
    var display: () -> PanelModel = { PanelModel() }
    var perform: (HubAction) -> Void = { _ in }
    var onPresent: () -> Void = {}
    var onMenuVisibility: (Bool) -> Void = { _ in }
    var menuWindow: () -> NSWindow? = { nil }
    var unavailableDisplay: (() -> CGDirectDisplayID?)?
    private let hotKey = HubHotKey()
    private var pulse: Timer?
    private var motion: Timer?
    private var panel: HubPanel?
    private var surface: HubSurface?
    private var globalEvent: Any?
    private var localEvent: Any?
    private var hoverActivated = false
    private var lastTrigger: NSRect?
    private var enteredAt: TimeInterval = 0
    private var exitedAt: TimeInterval?
    private var suppressUntilLeave = false
    private var closing = false
    private var modal = false
    private var nextSample: TimeInterval = 0
    private var feedbackUntil: TimeInterval = 0
    private var temporary = false
    private var shortcutConfigured = false
    var hotKeyActive: Bool { hotKey.registered }
    var shortcutConflict: Bool { shortcutConfigured && preferences.shortcut != .off && !hotKeyActive }
    var visible: Bool { panel != nil && !closing }
    var mustKeepMenu: Bool {
        !hotKeyActive && (shortcutConflict || preferences.hover == .off ||
            (preferences.hover == .notch && !NSScreen.screens.contains { HubAnchor($0).camera != nil }))
    }

    func start() {
        hotKey.action = { [weak self] in self?.toggle() }
        shelf.update()
        applyPreferences()
        let timer = Timer(timeInterval: 0.055, repeats: true) { [weak self] _ in self?.sample() }
        timer.tolerance = 0.009
        pulse = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    func stop() {
        closeImmediately()
        pulse?.invalidate()
        pulse = nil
        hotKey.stop()
        shelf.stop()
    }
    func applyPreferences() {
        hotKey.apply(preferences.shortcut)
        shortcutConfigured = true
        updateIcon()
        if hoverActivated && preferences.hover == .off { dismiss() }
    }
    func screensChanged() {
        closeImmediately()
        updateIcon()
    }
    func updateIcon() {
        let hasNotch = NSScreen.screens.contains { HubAnchor($0).camera != nil }
        onMenuVisibility(preferences.needsIcon(hotKeyAvailable: hotKeyActive, hasNotch: hasNotch))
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
        surface?.needsDisplay = true
    }

    private func sample() {
        let now = ProcessInfo.processInfo.systemUptime
        guard !modal && NSApp.modalWindow == nil else { return }
        if panel == nil && preferences.hover == .off { return }
        let point = NSEvent.mouseLocation
        if let panel, let surface {
            guard !closing else { return }
            if now >= nextSample {
                if now > feedbackUntil {
                    if temporary && !surface.isDragging { dismiss(); return }
                    surface.message = nil
                }
                refresh()
            }
            guard hoverActivated, !surface.isDragging, NSEvent.pressedMouseButtons == 0 else { return }
            if panel.frame.insetBy(dx: -3, dy: -3).contains(point) { exitedAt = nil }
            else if let began = exitedAt {
                if now-began > 0.20 { dismiss() }
            } else { exitedAt = now }
            return
        }
        let trigger = preferences.hover
        guard trigger != .off else { return }
        guard let screen = HubAnchor.screen(at: point),
              HubAnchor(screen).hit(point, mode: trigger), usable(screen) else {
            lastTrigger = nil
            suppressUntilLeave = false
            return
        }
        guard !suppressUntilLeave else { return }
        if lastTrigger != screen.frame {
            enteredAt = now
            lastTrigger = screen.frame
        }
        // A drag to the notch should feel immediate. Ordinary menu travel
        // must pause briefly before it opens the tools.
        let dragging = NSEvent.pressedMouseButtons & 1 != 0
        if now-enteredAt >= (dragging ? 0.05 : 0.17) {
            show(on: HubAnchor(screen), hover: true)
        }
    }

    private func show(on screenAnchor: HubAnchor, hover: Bool) {
        let anchor = screenAnchor.configured(preferences.modules)
        guard !modal && NSApp.modalWindow == nil && surface?.isDragging != true else { return }
        closeImmediately()
        onPresent()
        let surface = HubSurface(anchor: anchor)
        surface.onAction = { [weak self] action in self?.invoke(action) }
        surface.onDrop = { [weak self] files in
            guard let self else { return false }
            self.temporary = false
            let added = self.shelf.add(files)
            self.refresh()
            return added
        }
        let panel = HubPanel(surface: surface, frame: anchor.window)
        surface.bounds = anchor.canvas
        self.panel = panel
        self.surface = surface
        self.hoverActivated = hover
        self.temporary = false
        self.exitedAt = nil
        self.lastTrigger = nil
        self.closing = false
        surface.progress = 0
        refresh()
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
        guard !modal, let surface, !surface.isDragging else { return }
        dismiss()
    }
    private func refresh() {
        guard let surface else { return }
        nextSample = ProcessInfo.processInfo.systemUptime + 0.32
        shelf.refresh()
        var data = HubSnapshot()
        data.model = display()
        data.online = Link.online
        data.peerAddress = Link.peerIp
        data.files = shelf.items
        data.sharing = shelf.headline
        data.shelfStatus = shelf.status
        data.importNotice = shelf.importNotice
        data.canEnable = ClipboardSync.canEnable
        data.clipStatus = ClipboardSync.status
        for kind in ClipboardKind.allCases where ClipboardSync.isEnabled(kind) { data.enabled |= kind.rawValue }
        surface.snapshot = data
        surface.needsDisplay = true
    }

    private func animate(open: Bool) {
        motion?.invalidate()
        guard let surface else { return }
        let start = surface.progress, end: CGFloat = open ? 1 : 0
        if NSWorkspace.shared.accessibilityDisplayShouldReduceMotion || start == end {
            surface.progress = end
            if !open { closeImmediately() }
            return
        }
        let began = ProcessInfo.processInfo.systemUptime
        let timer = Timer(timeInterval: 1.0/60, repeats: true) { [weak self, weak surface] timer in
            guard let self, let surface else { timer.invalidate(); return }
            let elapsed = ProcessInfo.processInfo.systemUptime-began
            let t = CGFloat(min(1, elapsed/(open ? 0.32 : 0.21)))
            surface.progress = start+(end-start)*t
            if t >= 1 {
                timer.invalidate()
                if !open { self.closeImmediately() }
            }
        }
        motion = timer
        RunLoop.main.add(timer, forMode: .common)
    }
    func dismiss() {
        guard !closing, panel != nil, surface?.isDragging != true else { return }
        suppressUntilLeave = true
        closing = true
        animate(open: false)
    }
    func closeImmediately() {
        if let globalEvent { NSEvent.removeMonitor(globalEvent) }
        if let localEvent { NSEvent.removeMonitor(localEvent) }
        globalEvent = nil
        localEvent = nil
        motion?.invalidate()
        motion = nil
        panel?.orderOut(nil)
        panel?.close()
        panel = nil
        surface = nil
        closing = false
    }
    func editLayout() {
        guard !modal, surface?.isDragging != true else { return }
        modal = true
        closeImmediately()
        NSApp.activate(ignoringOtherApps: true)
        let editor = HubLayoutEditor(preferences.modules)
        if let modules = editor.run() { preferences.modules = modules }
        modal = false
    }
    private func invoke(_ action: HubAction) {
        temporary = false
        switch action {
        case .page(let page):
            preferences.page = page
            surface?.select(surface?.page == page ? nil : page, animated: true)
        case .collapse: surface?.select(nil, animated: true)
        case .resume: surface?.resume(preferences.page)
        case .dismiss: dismiss()
        case .monitor, .mirror:
            perform(action)
        case .toggle(let kind):
            let enable = !ClipboardSync.isEnabled(kind)
            guard !enable || ClipboardSync.canEnable else { return }
            ClipboardSync.enable(enable, for: kind)
            perform(action)
        case .add, .clear:
            modal = true
            let screen = panel?.screen
            closeImmediately()
            switch action {
            case .clear(let file): shelf.remove(file)
            default:
                let chooser = NSOpenPanel()
                chooser.canChooseFiles = true
                chooser.canChooseDirectories = false
                chooser.resolvesAliases = false
                chooser.allowsMultipleSelection = true
                chooser.prompt = "暂存"
                NSApp.activate(ignoringOtherApps: true)
                if chooser.runModal() == .OK { _ = shelf.add(chooser.urls) }
            }
            modal = false
            if let screen {
                show(on: HubAnchor(screen), hover: false)
                surface?.select(.shelf, animated: false)
            }
        case .editLayout:
            let screen = panel?.screen
            editLayout()
            if let screen { show(on: HubAnchor(screen), hover: false) }
        case .settings, .connection, .source:
            suppressUntilLeave = true
            closeImmediately()
            perform(action)
        case .browse, .export: break
        }
        refresh()
    }
}
