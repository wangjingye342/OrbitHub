import Cocoa
import QuartzCore

// The only text shown by the overlay comes from these fixed labels. No
// clipboard data, file names or peer addresses cross the UI callback.
struct ClipboardNotice {
    enum Icon { case progress, success, warning, confirmation }
    let message: String
    let icon: Icon
    let percent: Int

    init(handoff message:String, warning:Bool) {
        self.message = message
        icon = warning ? .warning : .success
        percent = -1
    }

    static func fileFailure(_ code: Int32) -> String? {
        switch Int(code) {
        case Int(MI_CLIP_FILE_PERMISSION): return "文件读取权限不足"
        case Int(MI_CLIP_FILE_OFFLINE): return "文件尚未下载"
        case Int(MI_CLIP_FILE_MISSING): return "文件已移动或删除"
        case Int(MI_CLIP_FILE_CHANGED): return "文件已更改，请重新拷贝"
        case Int(MI_CLIP_FILE_KIND): return "仅支持本地普通文件"
        case Int(MI_CLIP_FILE_REFERENCE): return "未取得文件，请先另存"
        case Int(MI_CLIP_FILE_UNAVAILABLE): return "文件读取失败，请重试"
        default: return nil
        }
    }

    init(count: UInt32, bytes: UInt64) {
        // Round up so a single extra byte never appears as "50 MB".
        let mb: UInt64 = 1024 * 1024
        let tenths = (bytes * 10 + mb - 1) / mb
        let fraction = tenths % 10 == 0 ? "" : ".\(tenths % 10)"
        message = "\(count) 个文件 · \(tenths / 10)\(fraction) MB"
        icon = .confirmation
        percent = -1
    }

    init?(phase: Int32, kind: Int32, percent: Int32, result: Int32) {
        guard let type = ClipboardKind(rawValue: kind) else { return nil }
        let name: String
        switch type {
        case .image: name = "图片"
        case .files: name = "文件"
        case .text: name = "文本"
        }
        let transfer = phase == Int32(MI_CLIP_SENDING) || phase == Int32(MI_CLIP_RECEIVING)
        self.percent = transfer && (0...100).contains(percent) ? Int(percent) : -1
        let suffix = self.percent < 0 ? "" : " \(self.percent)%"
        switch Int(phase) {
        case Int(MI_CLIP_PREPARING): message = "正在处理\(name)"
        case Int(MI_CLIP_SENDING): message = "正在发送\(name)\(suffix)"
        case Int(MI_CLIP_RECEIVING): message = "正在接收\(name)\(suffix)"
        case Int(MI_CLIP_APPLYING): message = "正在写入剪贴板"
        case Int(MI_CLIP_WAITING): message = "等待对端接收"
        case Int(MI_CLIP_DONE):
            switch Int(result) {
            case Int(MI_CLIP_SENT), Int(MI_CLIP_SENT_FILES), Int(MI_CLIP_SENT_TEXT):
                message = "\(name)已送达"; icon = .success; return
            case Int(MI_CLIP_RECEIVED), Int(MI_CLIP_RECEIVED_FILES), Int(MI_CLIP_RECEIVED_TEXT):
                message = "\(name)可粘贴"; icon = .success; return
            case Int(MI_CLIP_RECOVERED):
                message = "已恢复为可粘贴的图片"; icon = .success; return
            case Int(MI_CLIP_REPLACED): message = "接收后剪贴板已被替换"
            case Int(MI_CLIP_LIMIT): message = "超出大小上限"
            case Int(MI_CLIP_UNREACHABLE): message = "请检查对端的同步设置"
            case Int(MI_CLIP_DECLINED): message = "对端未开启此类型"
            case Int(MI_CLIP_UNSUPPORTED): message = "不支持此内容"
            case Int(MI_CLIP_PORT): message = "同步端口不可用"
            case Int(MI_CLIP_SKIPPED): message = "已跳过本次同步"
            case Int(MI_CLIP_CANCELLED): message = "已取消文件发送"
            case Int(MI_CLIP_NO_SPACE): message = "接收端暂存空间不足"
            case Int(MI_CLIP_UPDATE_REQUIRED): message = "请更新对端软件"
            case Int(MI_CLIP_BATCH_LIMIT): message = "单次最多 32 个文件、2 GB"
            default:
                guard let issue = Self.fileFailure(result) else { return nil }
                message = issue
            }
            icon = .warning
            return
        default: return nil
        }
        icon = .progress
    }
}

// These controls exist only during consent. Use standard NSButton tracking
// to require a complete click on one button without activating the app.
private final class ClipboardChoice: NSButton {
    var answer: (() -> Void)?
    private var tracking: NSTrackingArea?
    private var hovered = false

    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking) }
        let area = NSTrackingArea(rect: .zero, options: [.mouseEnteredAndExited, .activeAlways, .inVisibleRect],
                                  owner: self, userInfo: nil)
        addTrackingArea(area)
        tracking = area
    }
    override func mouseEntered(with event: NSEvent) { hovered = true; needsDisplay = true }
    override func mouseExited(with event: NSEvent) { hovered = false; needsDisplay = true }

    @objc func choose() { answer?() }

    override func draw(_ dirtyRect: NSRect) {
        let glass = Glass(dark: true)
        let color = tag == 1 ? glass.color(isHighlighted ? 0x195cb6 : hovered ? 0x3080eb : 0x246fd4)
                             : glass.color(0xffffff, isHighlighted ? 0.06 : hovered ? 0.17 : 0.10)
        color.setFill()
        NSBezierPath(roundedRect: bounds, xRadius: bounds.midY, yRadius: bounds.midY).fill()
        let attrs: [NSAttributedString.Key:Any] = [
            .font: NSFont.systemFont(ofSize: bounds.height > 30 ? 15 : 13, weight: .medium),
            .foregroundColor: NSColor.white
        ]
        let label = title as NSString
        let size = label.size(withAttributes: attrs)
        label.draw(at: NSPoint(x: (bounds.midX - size.width / 2).rounded(),
                               y: (bounds.midY - size.height / 2).rounded()), withAttributes: attrs)
    }
}

// The progress ring is drawn in the existing panel. Width changes never
// move the panel's center, and only an indeterminate ring needs animation.
final class ClipboardPill: NSView {
    static func canvasSize(enlarged: Bool, confirming: Bool = false) -> NSSize {
        let padding = 2 * PopupSizing.gutter
        if confirming {
            return NSSize(width: (enlarged ? 340 : 304) + padding,
                          height: (enlarged ? 46 : 42) + padding)
        }
        return NSSize(width: (enlarged ? 238 : 214) + padding,
                      height: (enlarged ? 42 : 38) + padding)
    }
    // The channel summary, keyboard reachability and actionable failures
    // can all be wider than the fixed-size clipboard progress canvas.
    static func handoffSize(_ text:String, enlarged:Bool) -> NSSize {
        let font = NSFont.monospacedDigitSystemFont(ofSize:enlarged ? 15 : 13,weight:.medium)
        let label = (text as NSString).size(withAttributes:[.font:font])
        let group = ceil(label.width) + (enlarged ? 28 : 25)
        var size = canvasSize(enlarged:enlarged)
        size.width = statusWidth(group:group,enlarged:enlarged) + 2*PopupSizing.gutter
        return size
    }
    private static func statusWidth(group:CGFloat, enlarged:Bool) -> CGFloat {
        max(enlarged ? 166 : 150, ceil((group + 34) / 2) * 2)
    }
    static let size = canvasSize(enlarged: false)
    override var isOpaque: Bool { false }
    var notice: ClipboardNotice? {
        didSet {
            if notice?.icon != .progress || notice?.percent != -1 {
                spinner?.removeFromSuperlayer()
                spinner = nil
            }
            needsDisplay = true
        }
    }
    private var spinner: CAShapeLayer?
    var angle: CGFloat = 0 {
        didSet {
            guard let spinner, oldValue != angle else { return }
            // Rotate only the arc. The text, bevel and blurred shadow never
            // need to be measured or rasterised again on a progress tick.
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            spinner.setAffineTransform(CGAffineTransform(rotationAngle:-angle * .pi / 180))
            CATransaction.commit()
        }
    }

    private func placeSpinner(on layer: CALayer, center: NSPoint, radius: CGFloat,
                              width: CGFloat, color: NSColor) {
        let arc = spinner ?? CAShapeLayer()
        let path = CGMutablePath()
        path.addArc(center:CGPoint(x:10,y:10), radius:radius, startAngle:.pi/2,
                    endAngle:-CGFloat.pi/12, clockwise:true)
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        arc.bounds = CGRect(x:0,y:0,width:20,height:20)
        arc.position = center
        arc.strokeColor = color.cgColor
        arc.fillColor = nil
        arc.lineWidth = width
        arc.lineCap = .round
        arc.path = path
        arc.contentsScale = window?.backingScaleFactor ?? 1
        arc.setAffineTransform(CGAffineTransform(rotationAngle:-angle * .pi / 180))
        if arc.superlayer !== layer { layer.addSublayer(arc) }
        spinner = arc
        CATransaction.commit()
    }

    func choices(_ answer: ((Bool) -> Void)?) {
        for case let button as ClipboardChoice in subviews {
            button.answer = nil
            button.removeFromSuperview()
        }
        guard let answer else { return }
        let body = bounds.insetBy(dx: PopupSizing.gutter, dy: PopupSizing.gutter)
        let width: CGFloat = body.height > 42 ? 60 : 54
        for (index, title) in ["取消", "发送"].enumerated() {
            let button = ClipboardChoice(title: title, target: nil, action: #selector(ClipboardChoice.choose))
            button.target = button
            button.isBordered = false
            button.tag = index
            button.setAccessibilityLabel(title)
            button.answer = { answer(index == 1) }
            button.frame = NSRect(x: body.maxX - (width + 6) * CGFloat(2 - index), y: body.minY + 6,
                                  width: width, height: body.height - 12)
            addSubview(button)
        }
    }

    override func draw(_ dirtyRect: NSRect) {
        NSGraphicsContext.current?.cgContext.clear(bounds)
        guard let item = notice else { return }
        let body = bounds.insetBy(dx: PopupSizing.gutter, dy: PopupSizing.gutter)
        let confirming = item.icon == .confirmation
        let enlarged = body.height > (confirming ? 42 : 38)
        let glass = Glass(dark: true)
        var attrs: [NSAttributedString.Key:Any] = [
            .font: NSFont.monospacedDigitSystemFont(ofSize: enlarged ? 15 : 13, weight: .medium),
            .foregroundColor: NSColor.white
        ]
        let title = item.message as NSString
        if confirming && title.size(withAttributes: attrs).width > (enlarged ? 156 : 135) {
            attrs[.font] = NSFont.monospacedDigitSystemFont(ofSize: enlarged ? 14 : 12, weight: .medium)
        }
        let label = title.size(withAttributes: attrs)
        // Reserve the same digit field for 0%, 10% and 100% so neither
        // the icon nor the left side of the label jumps during a transfer.
        let reserved = ("正在发送图片 100%" as NSString).size(withAttributes: attrs).width
        let group = ceil(item.percent < 0 ? label.width : reserved) + (enlarged ? 28 : 25)
        let width = confirming ? body.width : min(body.width, Self.statusWidth(group:group,enlarged:enlarged))
        let frame = NSRect(x: body.midX - width / 2, y: body.minY, width: width, height: body.height)
        let alpha: CGFloat = NSWorkspace.shared.accessibilityDisplayShouldReduceTransparency ? 1 : 0.95
        glass.floatingSurface(frame, radius: frame.height / 2, fill: glass.color(0x202329, alpha),
                              edge: glass.color(0xffffff, 0.16))
        let left = confirming ? body.minX + 16 : (body.midX - group / 2).rounded()
        let center = NSPoint(x: left + (enlarged ? 9 : 8), y: body.midY)
        let scale: CGFloat = enlarged ? 1.125 : 1
        let radius: CGFloat = 7.4 * scale
        let circle = NSBezierPath(ovalIn: NSRect(x: center.x - radius, y: center.y - radius,
                                                 width: 2 * radius, height: 2 * radius))
        circle.lineWidth = 1.7 * scale
        let mark = NSBezierPath()
        mark.lineWidth = enlarged ? 2 : 1.8
        mark.lineCapStyle = .round
        mark.lineJoinStyle = .round
        switch item.icon {
        case .confirmation:
            glass.color(0x65b2ff).setStroke()
            circle.stroke()
            mark.move(to: NSPoint(x: center.x - 3, y: center.y))
            mark.line(to: NSPoint(x: center.x, y: center.y + 3.2))
            mark.line(to: NSPoint(x: center.x + 3, y: center.y))
            mark.move(to: NSPoint(x: center.x, y: center.y + 3.2))
            mark.line(to: NSPoint(x: center.x, y: center.y - 3.2))
        case .progress:
            glass.color(0x65b2ff, 0.28).setStroke()
            circle.stroke()
            glass.color(0x65b2ff).setStroke()
            if item.percent < 0, let layer, wantsLayer {
                placeSpinner(on:layer, center:center, radius:radius, width:mark.lineWidth, color:glass.color(0x65b2ff))
            } else {
                let start = item.percent < 0 ? 90 - angle : 90
                let sweep: CGFloat = item.percent < 0 ? 105 : max(1, CGFloat(item.percent) * 3.6)
                mark.appendArc(withCenter:center, radius:radius, startAngle:start, endAngle:start-sweep, clockwise:true)
            }
        case .success:
            glass.color(0x5fde9c).setStroke()
            circle.stroke()
            mark.lineWidth = circle.lineWidth
            mark.move(to: NSPoint(x: center.x - 3.3*scale, y: center.y))
            mark.line(to: NSPoint(x: center.x - 0.85*scale, y: center.y - 2.5*scale))
            mark.line(to: NSPoint(x: center.x + 3.5*scale, y: center.y + 2.3*scale))
        case .warning:
            glass.color(0xffc05e).set()
            circle.stroke()
            mark.lineWidth = circle.lineWidth
            mark.move(to: NSPoint(x: center.x, y: center.y + 3.5*scale))
            mark.line(to: NSPoint(x: center.x, y: center.y - 0.6*scale))
            NSBezierPath(ovalIn:NSRect(x:center.x-scale,y:center.y-4.25*scale,
                                      width:2*scale,height:2*scale)).fill()
        }
        mark.stroke()
        title.draw(at: NSPoint(x: center.x + (enlarged ? 19 : 17), y: (bounds.midY - label.height / 2).rounded()), withAttributes: attrs)
    }
}

// A fixed window reserves the entire travel below the resting position.
// Moving the native window per frame snapped a 12pt rise to 12 steps at 1x,
// regardless of how many refreshes the monitor could show.
final class ClipboardStage: NSView {
    let pill: ClipboardPill

    static func size(for pill: NSSize) -> NSSize {
        NSSize(width:pill.width, height:pill.height + ClipboardPose.travel)
    }

    init(_ pill: ClipboardPill) {
        self.pill = pill
        super.init(frame:NSRect(origin:.zero, size:Self.size(for:pill.frame.size)))
        wantsLayer = true
        pill.wantsLayer = true
        pill.layerContentsRedrawPolicy = .onSetNeedsDisplay
        addSubview(pill)
    }
    required init?(coder: NSCoder) { fatalError() }

    func apply(_ pose: ClipboardPose, interactive: Bool) {
        // Move consent buttons in AppKit coordinates so normal hit testing
        // follows the visible controls. Passive pills use subpixel translation.
        let y = interactive ? ClipboardPose.travel - pose.drop : ClipboardPose.travel
        let translation = interactive ? 0 : -pose.drop
        let alpha = max(0.01,pose.opacity)
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        if pill.frame.minY != y { pill.setFrameOrigin(NSPoint(x:0,y:y)) }
        if let layer, layer.sublayerTransform.m42 != translation {
            layer.sublayerTransform = CATransform3DMakeTranslation(0,translation,0)
        }
        if alphaValue != alpha { alphaValue = alpha }
        CATransaction.commit()
    }
}

private final class ClipboardPanel: NSPanel {
    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }
}

struct ClipboardPose {
    static let enter: TimeInterval = 0.160, exit: TimeInterval = 0.130
    var opacity: CGFloat = 0
    static let travel: CGFloat = 12
    var drop: CGFloat = ClipboardPose.travel

    func sample(elapsed: TimeInterval, remaining: TimeInterval, motion: Bool) -> ClipboardPose {
        guard motion else { return ClipboardPose(opacity: 1, drop: 0) }
        let rise = CGFloat(max(0, min(1, 1 - elapsed / Self.enter)))
        let fade = CGFloat(max(0, min(1, 1 - elapsed / 0.115)))
        let out = CGFloat(max(0, min(1, 1 - remaining / Self.exit)))
        let alpha = (1 - (1 - opacity) * fade * fade) * (1 - out * out)
        return ClipboardPose(opacity: alpha, drop: drop * rise * rise * rise + 8 * out * out)
    }
}

final class ClipboardHUD {
    static let shared = ClipboardHUD()
    var unavailableDisplay: (() -> CGDirectDisplayID?)?
    private let transfer = ClipboardOverlay()
    private let handoff = ClipboardOverlay()
    private var latest: UInt64 = 0, retired: UInt64 = 0, answered: UInt64 = 0
    private var firstEvent: TimeInterval = 0
    private var delay: Timer?

    // AppKit can report the outermost pixel as maxY or even a fractional
    // point above it. CGRect.contains alone puts a top-edge result on the
    // first display, often the laptop underneath the external monitor.
    static func displayIndex(_ frames:[NSRect], source:NSPoint?, pointer:NSPoint) -> Int? {
        func index(_ point:NSPoint) -> Int? {
            frames.firstIndex {
                point.x >= $0.minX && point.x < $0.maxX &&
                point.y > $0.minY && point.y <= $0.maxY
            } ?? frames.firstIndex {
                ($0.minX-0.5...$0.maxX+0.5).contains(point.x) &&
                ($0.minY-0.5...$0.maxY+0.5).contains(point.y)
            }
        }
        return source.flatMap(index) ?? index(pointer) ?? frames.indices.first
    }

    private func display(at source:NSPoint? = nil) -> NSScreen? {
        let screens = NSScreen.screens
        let excluded = screens.count > 1 ? unavailableDisplay?() : nil
        let usable = screens.filter { screen in
            guard let excluded else { return true }
            let number = screen.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber
            return number?.uint32Value != excluded
        }
        let index = Self.displayIndex(usable.map { $0.frame },source:source,pointer:NSEvent.mouseLocation)
        return index.map { usable[$0] } ?? NSScreen.main
    }

    // Handoff results have their own click-through surface, timer and
    // animation. A clipboard reset, delayed progress or an approval arriving
    // in either order must not erase the result or cover clickable buttons.
    func showHandoff(_ message:String, warning:Bool, at source:NSPoint? = nil) {
        guard !message.isEmpty, let screen = display(at:source) else { return }
        handoff.present(ClipboardNotice(handoff:message,warning:warning),on:screen,
                        hardware:true,avoiding:transfer.visibleFrame)
    }

    private func present(_ item:ClipboardNotice, answer:((Bool) -> Void)? = nil) {
        guard let screen = display() else { answer?(false); return }
        transfer.present(item,on:screen,answer:answer)
        handoff.avoid(transfer.visibleFrame)
    }

    func clear(through token: UInt64) {
        retired = max(retired, token)
        guard latest <= retired else { return }
        delay?.invalidate()
        delay = nil
        transfer.dismiss()
    }

    func confirm(token: UInt64, count: UInt32, bytes: UInt64,
                 answer: @escaping (Bool) -> Void) {
        guard token > retired, token >= latest, token > answered, transfer.prompt != token else { return }
        guard (1...32).contains(count), bytes > UInt64(ClipboardContent.automaticLimit),
              bytes <= UInt64(ClipboardContent.maximumBatch) else { answer(false); return }
        delay?.invalidate()
        delay = nil
        latest = token
        firstEvent = CACurrentMediaTime()
        transfer.prompt = token
        let notice = ClipboardNotice(count: count, bytes: bytes)
        present(notice) { [weak self] allow in
            guard let self, self.transfer.prompt == token, self.latest == token else { return }
            self.answered = token
            self.transfer.dismiss()
            answer(allow)
        }
    }

    func update(token: UInt64, phase: Int32, kind: Int32, percent: Int32, result: Int32) {
        guard token > retired, token >= latest else { return }
        if phase == Int32(MI_CLIP_HIDE) { clear(through: token); return }
        if phase == Int32(MI_CLIP_PREPARING) {
            guard transfer.prompt != token, token > answered else { return }
        } else { answered = max(answered, token) }
        if transfer.prompt != nil { transfer.dismiss() }
        guard let notice = ClipboardNotice(phase: phase, kind: kind, percent: percent, result: result) else { return }
        let now = CACurrentMediaTime()
        if token != latest { latest = token; firstEvent = now }
        delay?.invalidate()
        delay = nil
        // No overlay for a fast text copy. Ignore brief image preparation
        // events too, e.g. when an echo is discarded by the worker.
        let text = kind == Int32(MI_CLIP_TEXT)
        let wait = firstEvent + (text ? 0.35 : 0.05) - now
        if wait > 0 {
            if text && notice.icon == .success { return }
            if notice.icon == .progress {
                let timer = Timer(timeInterval: wait, repeats: false) { [weak self] _ in
                    self?.present(notice)
                }
                timer.fireDate = Date(timeIntervalSinceNow: wait)
                delay = timer
                RunLoop.main.add(timer, forMode: .common)
                return
            }
        }
        present(notice)
    }
}

// A passive result and an interactive clipboard notice can coexist. Both
// use exactly the same geometry, motion and independent expiry mechanism.
private final class ClipboardOverlay {
    private let pill = ClipboardPill(frame: NSRect(origin: .zero, size: ClipboardPill.size))
    private lazy var stage = ClipboardStage(pill)
    private lazy var panel: NSPanel = {
        let view = ClipboardPanel(contentRect: stage.bounds, styleMask: [.borderless, .nonactivatingPanel],
                                  backing: .buffered, defer: false)
        view.isOpaque = false
        view.backgroundColor = .clear
        view.hasShadow = false
        view.hidesOnDeactivate = false
        view.ignoresMouseEvents = true
        view.isExcludedFromWindowsMenu = true
        view.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .ignoresCycle, .stationary]
        view.level = .statusBar
        view.animationBehavior = .none
        view.contentView = stage
        return view
    }()
    var prompt: UInt64?
    private var shown: TimeInterval = 0, hideAt: TimeInterval = 0
    private var animate = true
    private var displayedAt: CFTimeInterval = 0
    private var wake: Timer?
    private var origin = ClipboardPose()
    private let clock = HubFrameClock()

    var visibleFrame:NSRect? { pill.window?.isVisible == true ? panel.frame : nil }

    func dismiss() {
        clock.stop()
        wake?.invalidate()
        wake = nil
        if pill.window?.isVisible == true { panel.orderOut(nil) }
        if prompt != nil {
            prompt = nil
            pill.choices(nil)
            panel.ignoresMouseEvents = true
        }
        pill.notice = nil
    }

    private static func stacked(_ area:NSRect, above other:NSRect?) -> NSRect {
        guard let other, area.intersects(other) else { return area }
        return NSRect(x:area.minX,y:other.maxY,width:area.width,height:area.height)
    }
    func avoid(_ other:NSRect?) {
        guard let area = visibleFrame else { return }
        let next = Self.stacked(area,above:other)
        if next != area { panel.setFrameOrigin(next.origin) }
    }

    func present(_ item:ClipboardNotice, on screen:NSScreen, hardware:Bool = false,
                 avoiding other:NSRect? = nil, answer:((Bool) -> Void)? = nil) {
        let frame = screen.visibleFrame
        let enlarged = PopupSizing.compactUltrawide(screen)
        let size = hardware ? ClipboardPill.handoffSize(item.message,enlarged:enlarged)
                            : ClipboardPill.canvasSize(enlarged:enlarged,confirming:answer != nil)
        let destination = NSPoint(x:(frame.midX - size.width / 2).rounded(),
            y:(frame.minY + frame.height * 0.10 - PopupSizing.gutter - ClipboardPose.travel).rounded())
        let area = Self.stacked(NSRect(origin:destination,size:ClipboardStage.size(for:size)),above:other)
        if panel.frame != area {
            // A transfer may continue on a second display at a different rate.
            clock.stop()
            panel.setFrame(area,display:false)
        }
        if pill.frame.size != size { pill.setFrameSize(size) }
        if let answer { pill.choices(answer) }
        panel.ignoresMouseEvents = answer == nil
        pill.notice = item
        animate = !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion
        let now = CACurrentMediaTime()
        if !panel.isVisible {
            origin = animate ? ClipboardPose() : ClipboardPose(opacity:1,drop:0)
            displayedAt = now
            stage.apply(origin,interactive:answer != nil)
            panel.orderFrontRegardless()
            shown = CACurrentMediaTime()
        } else if max(now,displayedAt) > hideAt - ClipboardPose.exit {
            // Continue from the last rendered pose, even when a new result
            // arrives between the display-link callback and presentation.
            let resume = max(now,displayedAt)
            origin = origin.sample(elapsed: resume - shown, remaining: hideAt - resume, motion: animate)
            shown = resume
        }
        // Also retire a missing terminal event after the transport timeout.
        hideAt = now + (answer != nil ? 30 : item.icon == .progress ? 45 : item.icon == .success ? 1.05 : 2.1)
        let exit = animate ? hideAt - ClipboardPose.exit : hideAt
        // A display-link can pause just as the pointing device leaves the
        // Mac. Guarantee a fully visible frame before starting the fade.
        let entered = shown + ClipboardPose.enter
        scheduleWake(at:hardware && animate && now < entered ? entered : exit)
        refresh()
    }

    // Keep an independent deadline even if the display link becomes
    // suspended (for example while the panel is covered by another Space).
    private func scheduleWake(at time: TimeInterval) {
        wake?.invalidate()
        let wait = max(0, time - CACurrentMediaTime())
        let timer = Timer(fire: Date(timeIntervalSinceNow: wait), interval: 0, repeats: false) { [weak self] _ in
            guard let self else { return }
            let exit = self.hideAt - ClipboardPose.exit
            if time < self.hideAt { self.scheduleWake(at: time < exit ? exit : self.hideAt) }
            self.refresh()
        }
        wake = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    private func refresh(at target: CFTimeInterval = 0) {
        let now = CACurrentMediaTime()
        guard now < hideAt else { dismiss(); return }
        displayedAt = max(now,max(displayedAt,target))
        let elapsed = displayedAt - shown, remaining = hideAt - displayedAt
        if animate && NSWorkspace.shared.accessibilityDisplayShouldReduceMotion { animate = false }
        let pose = origin.sample(elapsed: elapsed, remaining: remaining, motion: animate)
        stage.apply(pose,interactive:prompt != nil)
        let spin = pill.notice?.icon == .progress && (pill.notice?.percent ?? 0) < 0
        if animate && spin { pill.angle = CGFloat(elapsed * 400) }
        if animate && (spin || elapsed < ClipboardPose.enter || remaining <= ClipboardPose.exit) {
            if !clock.isRunning {
                clock.start(on:pill) { [weak self] time in self?.refresh(at:time) }
            }
        } else {
            clock.stop()
        }
    }
}
