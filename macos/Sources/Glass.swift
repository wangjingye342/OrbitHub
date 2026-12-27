import Cocoa
import QuartzCore

// Use the actual display, never the work area reduced by the Dock or menu bar.
// Retina and already scaled desktops keep the normal layout.
enum PopupSizing {
    static func compactUltrawide(_ size: NSSize, backingScale: CGFloat) -> Bool {
        backingScale == 1 && (900...1200).contains(size.height) && size.width >= 2 * size.height
    }
    static func compactUltrawide(_ screen: NSScreen?) -> Bool {
        guard let screen else { return false }
        return compactUltrawide(screen.frame.size, backingScale: screen.backingScaleFactor)
    }
    // The transparent border holds the complete shadow, including the area
    // between the bottom corners and the clipboard pill window.
    static let gutter: CGFloat = 12
}

// The menu item, settings and Hub tint the same transparent 4x silhouette.
// AppKit previews run unbundled from the repo or a temporary build directory.
enum OrbitMark {
    private static let mask: NSImage? = {
        #if HUB_PREVIEW
        let asset = "shared/art/orbit-arc.png"
        let url = FileManager.default.fileExists(atPath: asset)
          ? URL(fileURLWithPath: asset)
          : URL(fileURLWithPath: CommandLine.arguments[0]).deletingLastPathComponent().appendingPathComponent(asset)
        guard let image = NSImage(contentsOf: url) else { preconditionFailure("Missing " + asset) }
        return image
        #else
        guard let url = Bundle.main.url(forResource: "orbit-arc", withExtension: "png") else {
            return NSImage(systemSymbolName: "globe", accessibilityDescription: "OrbitHub")
        }
        return NSImage(contentsOf: url)
        #endif
    }()

    static func draw(in rect: NSRect, color: NSColor) {
        guard let mask, let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.saveGState()
        ctx.beginTransparencyLayer(auxiliaryInfo: nil)
        ctx.interpolationQuality = .high
        mask.draw(in: rect, from: .zero, operation: .sourceOver, fraction: 1,
                  respectFlipped: true, hints: nil)
        ctx.setBlendMode(.sourceIn)
        ctx.setFillColor(color.cgColor)
        ctx.fill(rect)
        ctx.endTransparencyLayer()
        ctx.restoreGState()
    }
}

struct Glass {
    // The notch can soften its surface as it opens. Settings use the same
    // paint at full opacity, independent of the desktop behind them.
    static let panelRGB = 0x222429
    static let moduleRGB = 0x292c32
    let dark: Bool
    var ink: NSColor { color(dark ? 0xf3f3f5 : 0x202125) }
    var sub: NSColor { color(dark ? 0xb1b3bb : 0x646870) }
    var accent: NSColor { color(dark ? 0x86baff : 0x145cb6) }
    var motion: Bool { !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion }
    func color(_ hex: Int,_ alpha: CGFloat = 1) -> NSColor {
        NSColor(srgbRed: CGFloat(hex >> 16)/255,green: CGFloat((hex >> 8)&255)/255,
                blue: CGFloat(hex&255)/255,alpha: alpha)
    }
    func flat(_ rect:NSRect,_ radius:CGFloat,_ fill:NSColor,_ stroke:NSColor? = nil) {
        let path = NSBezierPath(roundedRect:rect,xRadius:radius,yRadius:radius)
        fill.setFill()
        path.fill()
        if let stroke { stroke.setStroke(); path.stroke() }
    }
    func highlight(_ r:NSRect) { flat(r,8,color(dark ? 0xffffff : 0x101014,0.055)) }
    // One path for the fill, outline and shadow. A separate window backdrop
    // or system shadow can otherwise leave a square seam at the corners.
    func floatingSurface(_ rect: NSRect, radius: CGFloat, fill: NSColor, edge: NSColor) {
        let path = NSBezierPath(roundedRect: rect.insetBy(dx: 0.5, dy: 0.5),
                                xRadius: radius - 0.5, yRadius: radius - 0.5)
        NSGraphicsContext.saveGraphicsState()
        let shadow = NSShadow()
        shadow.shadowOffset = NSSize(width: 0, height: -2)
        shadow.shadowBlurRadius = 7
        shadow.shadowColor = NSColor.black.withAlphaComponent(dark ? 0.29 : 0.18)
        shadow.set()
        fill.setFill()
        path.fill()
        NSGraphicsContext.restoreGraphicsState()
        edge.setStroke()
        path.stroke()
    }
    func symbol(_ name: String,_ rect: NSRect,_ tint: NSColor) {
        guard let image = NSImage(systemSymbolName:name,accessibilityDescription:nil) else { return }
        let scale = min(rect.width/image.size.width,rect.height/image.size.height)
        let size = NSSize(width:image.size.width*scale,height:image.size.height*scale)
        let frame = NSRect(x:rect.midX-size.width/2,y:rect.midY-size.height/2,width:size.width,height:size.height)
        NSGraphicsContext.saveGraphicsState()
        if let ctx = NSGraphicsContext.current?.cgContext {
            ctx.beginTransparencyLayer(auxiliaryInfo:nil)
            image.draw(in:frame,from:.zero,operation:.sourceOver,fraction:1,respectFlipped:true,hints:nil)
            ctx.setBlendMode(.sourceIn)
            ctx.setFillColor(tint.cgColor)
            ctx.fill(frame)
            ctx.endTransparencyLayer()
        }
        NSGraphicsContext.restoreGraphicsState()
    }
    func wordmark(at center: NSPoint, suffix: String = "") {
        OrbitMark.draw(in: NSRect(x: center.x - 11.5, y: center.y - 11.5,
                                 width: 23, height: 23), color: ink)
        let text = ("OrbitHub" + suffix) as NSString
        let attrs: [NSAttributedString.Key: Any] = [
            .font:NSFont.systemFont(ofSize:14.5,weight:.bold), .foregroundColor:ink]
        let y = (center.y - text.size(withAttributes:attrs).height/2).rounded()
        text.draw(at:NSPoint(x:center.x+17,y:y),withAttributes:attrs)
    }
}

// Scope the fixed palette to OrbitHub’s own settings surfaces. The status
// item and system panels must still follow the user's chosen appearance.
enum SettingsTheme {
    static let glass = Glass(dark: true)
    static let background = glass.color(Glass.panelRGB)
    static let card = glass.color(Glass.moduleRGB)
    static let sidebar = glass.color(0x191b20)
    static let selection = glass.color(0x29384e)
    static let accent = glass.color(0x8ec6ff)
    static var increaseContrast: Bool { NSWorkspace.shared.accessibilityDisplayShouldIncreaseContrast }
    static var border: NSColor { glass.color(0xffffff, increaseContrast ? 0.36 : 0.08) }
    static var appearance: NSAppearance? {
        NSAppearance(named: increaseContrast ? .accessibilityHighContrastDarkAqua : .darkAqua)
    }

    // Apply before first display, including when the panel is opened directly.
    static func apply(to window: NSWindow) {
        window.appearance = appearance
        window.backgroundColor = background
    }
    static func alert() -> NSAlert {
        let alert = NSAlert()
        apply(to: alert.window)
        return alert
    }
    static func menu() -> NSMenu {
        let menu = NSMenu()
        menu.appearance = appearance
        return menu
    }
}

// The sidebar and the compact tab strip use the same page IDs, buttons,
// animated selection position and keyboard navigation.
enum SettingsSection: Int, CaseIterable {
    case link, handoff, display, files, hub, general
    static let dividerIndex = 4
    var short: String { ["设备","键鼠","显示器","剪贴板","工具台","通用"][rawValue] }

    var title: String {
        switch self {
        case .hub: return "工具台"
        case .display: return "显示器"
        case .link: return "设备与同步"
        case .handoff: return "键鼠切换"
        case .files: return "剪贴板与文件"
        case .general: return "通用"
        }
    }
    var symbol: String {
        switch self {
        case .hub: return "rectangle.split.2x1"
        case .display: return "display"
        case .link: return "network"
        case .handoff: return "keyboard"
        case .files: return "doc.on.clipboard"
        case .general: return "gearshape"
        }
    }
}

private final class TabButton: NSButton {
    override var isFlipped: Bool { true }
    var sidebar = false
    var isCurrent = false
    override func becomeFirstResponder() -> Bool {
        superview?.needsDisplay = true
        return super.becomeFirstResponder()
    }
    override func resignFirstResponder() -> Bool {
        superview?.needsDisplay = true
        return super.resignFirstResponder()
    }
    override func keyDown(with event:NSEvent) {
        if (123...126).contains(event.keyCode), let tabs = superview as? SettingsTabs {
            tabs.keyDown(with:event)
        } else { super.keyDown(with:event) }
    }
    override func draw(_ dirtyRect:NSRect) {
        let g = SettingsTheme.glass
        let tint = isCurrent ? SettingsTheme.accent : (sidebar ? g.ink : g.sub)
        let section = SettingsSection.allCases[tag]
        let attrs: [NSAttributedString.Key:Any] = [
            .font:font ?? NSFont.systemFont(ofSize:13), .foregroundColor:tint]
        let fits = (title as NSString).size(withAttributes:attrs).width <= bounds.width-6
        let text = (sidebar || fits ? title : section.short) as NSString
        let size = text.size(withAttributes:attrs)
        if isHighlighted { g.highlight(bounds) }
        let icon = NSRect(x:sidebar ? 12 : bounds.midX-8,
                          y:sidebar ? bounds.midY-8 : 6,width:16,height:16)
        g.symbol(section.symbol,icon,tint)
        text.draw(at:NSPoint(x:sidebar ? 38 : (bounds.midX-size.width/2).rounded(),
                             y:sidebar ? (bounds.midY-size.height/2).rounded() : 25),withAttributes:attrs)
    }
}

final class SettingsTabs: NSView {
    var onSelect: ((Int) -> Void)?
    private let clock = HubFrameClock()
    private var items: [TabButton] = []
    let sidebar: Bool
    private var position: CGFloat = 0
    private var hover = -1
    private var area: NSTrackingArea?
    private(set) var selected = 0
    override var acceptsFirstResponder: Bool { true }
    override var isFlipped: Bool { true }

    init(selected: Int, sidebar: Bool = false) {
        self.sidebar = sidebar
        super.init(frame:.zero)
        focusRingType = .none
        for (i,section) in SettingsSection.allCases.enumerated() {
            let title = section.title
            let button = TabButton(title:title,target:self,action:#selector(pick(_:)))
            button.isBordered = false
            button.sidebar = sidebar
            button.tag = i
            button.setAccessibilityLabel(title)
            if !sidebar { button.toolTip = title }
            button.setAccessibilityRole(.radioButton)
            items.append(button)
            addSubview(button)
        }
        select(selected,animate:false)
    }
    required init?(coder:NSCoder) { fatalError() }
    override func becomeFirstResponder() -> Bool {
        needsDisplay = true
        return super.becomeFirstResponder()
    }
    override func resignFirstResponder() -> Bool {
        needsDisplay = true
        return super.resignFirstResponder()
    }
    @objc private func pick(_ sender:NSButton) { onSelect?(sender.tag) }
    override func keyDown(with event:NSEvent) {
        if (123...126).contains(event.keyCode) {
            let backwards = event.keyCode == 123 || event.keyCode == 126
            let next = (selected+(backwards ? items.count-1 : 1))%items.count
            onSelect?(next)
            window?.makeFirstResponder(items[selected])
        } else { super.keyDown(with:event) }
    }
    private static let spacing: CGFloat = 14
    static var sidebarHeight: CGFloat { CGFloat(SettingsSection.allCases.count)*39 + spacing }
    private func segment(_ index:CGFloat) -> NSRect {
        let gap = Self.spacing
        let count = CGFloat(max(1,items.count))
        let fraction = max(0,min(1,index-CGFloat(SettingsSection.dividerIndex-1)))
        if sidebar {
            let height = (bounds.height-gap)/count
            return NSRect(x:0,y:height*index+2+gap*fraction,width:bounds.width,height:max(0,height-4))
        }
        let width = max(0,(bounds.width-gap)/count)
        return NSRect(x:width*index+gap*fraction+1,y:2,width:max(0,width-2),height:max(0,bounds.height-4))
    }
    override func layout() {
        super.layout()
        for (i,button) in items.enumerated() { button.frame = segment(CGFloat(i)) }
    }
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let area { removeTrackingArea(area) }
        let a = NSTrackingArea(rect:bounds,options:[.inVisibleRect,.activeAlways,.mouseMoved,.mouseEnteredAndExited],owner:self,userInfo:nil)
        area = a
        addTrackingArea(a)
    }
    override func mouseMoved(with event:NSEvent) {
        let pt = convert(event.locationInWindow,from:nil)
        let next = items.firstIndex { $0.frame.contains(pt) } ?? -1
        if next != hover { hover = next; needsDisplay = true }
    }
    override func mouseExited(with event:NSEvent) { hover = -1; needsDisplay = true }
    func finishSelectionAnimation() {
        clock.stop()
        position = CGFloat(selected)
        needsDisplay = true
    }
    func select(_ index:Int,animate:Bool = true) {
        guard items.indices.contains(index) else { return }
        // Keep keyboard focus with the group when a click or a deep link
        // changes the page while a different button is the first responder.
        if let focused = window?.firstResponder as? TabButton,
           focused.superview === self, focused.tag != index {
            window?.makeFirstResponder(self)
        }
        selected = index
        for (i,button) in items.enumerated() {
            button.font = .systemFont(ofSize:sidebar ? 13 : 11.5,weight:index == i ? .medium : .regular)
            button.isCurrent = index == i
            // The selected button shares the moving indicator. Leave AppKit's
            // own ring in place for tabbing to an unselected button.
            button.focusRingType = button.isCurrent ? .none : .default
            button.setAccessibilityValue(index == i ? 1 : 0)
            button.needsDisplay = true
        }
        clock.stop()
        needsDisplay = true
        guard animate, SettingsTheme.glass.motion, position != CGFloat(index), window?.isVisible == true else {
            position = CGFloat(index)
            return
        }
        let start = position, began = CACurrentMediaTime()
        clock.start(on:self) { [weak self] time in
            guard let self else { return }
            guard SettingsTheme.glass.motion else { self.finishSelectionAnimation(); return }
            self.position = self.selectionPosition(from:start,elapsed:time-began)
            if self.position == CGFloat(self.selected) { self.clock.stop() }
            self.needsDisplay = true
        }
    }
    // Keep the original easing (32% per 60 Hz frame) at any display rate.
    func selectionPosition(from start:CGFloat, elapsed:TimeInterval) -> CGFloat {
        let target = CGFloat(selected)
        let remaining = (start-target) * CGFloat(pow(0.68, max(0,elapsed)*60))
        return abs(remaining)<0.012 ? target : target+remaining
    }
    func marker(at position:CGFloat) -> (fill:NSRect,focus:NSRect) {
        let fill = segment(position)
        return (fill,fill.insetBy(dx:1,dy:1))
    }
    override func draw(_ dirtyRect:NSRect) {
        let g = SettingsTheme.glass
        let before = segment(CGFloat(SettingsSection.dividerIndex-1))
        let after = segment(CGFloat(SettingsSection.dividerIndex))
        let divider = sidebar
            ? NSRect(x:11,y:floor((before.maxY+after.minY)/2),width:max(0,bounds.width-22),height:1)
            : NSRect(x:floor((before.maxX+after.minX)/2),y:10,width:1,height:max(0,bounds.height-20))
        g.ink.withAlphaComponent(0.10).setFill()
        divider.fill()
        if hover>=0 && hover != selected { g.highlight(segment(CGFloat(hover))) }
        // Only the contents and accessibility state jump to the selected page.
        // The fill, contrast stroke and focus ring all follow the same frame.
        let indicator = marker(at:position)
        g.flat(indicator.fill,8,SettingsTheme.selection,SettingsTheme.increaseContrast ? SettingsTheme.accent : nil)
        if window?.firstResponder === self || window?.firstResponder === items[selected] {
            g.flat(indicator.focus,9,.clear,.keyboardFocusIndicatorColor)
        }
    }
}
