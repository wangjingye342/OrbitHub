// Settings.swift — 现代 macOS 分页卡片式设置窗口
//
// 工具台、显示器、互联与同步、通用，按设置对象分组。

import Cocoa
import QuartzCore

private final class SettingsBackdrop: NSView {
    override var isFlipped: Bool { true }
    override func viewDidChangeEffectiveAppearance() {
        super.viewDidChangeEffectiveAppearance()
        needsDisplay = true
    }
    override func draw(_ dirtyRect: NSRect) {
        let g = Glass(dark: effectiveAppearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua)
        g.background(bounds, 0)
        g.brand(NSRect(x: 15, y: 12, width: 32, height: 32))
        ("OrbitHub 设置" as NSString).draw(at: NSPoint(x: 50, y: 17), withAttributes: [
            .font: NSFont.systemFont(ofSize: 16, weight: .semibold), .foregroundColor: g.ink])
    }
}

// MARK: - 通用 UI 组件

final class FlippedView: NSView {
    override var isFlipped: Bool { true }
}

/// 分组圆角卡片容器（贴近 macOS 系统设置风格）
final class CardView: NSView {
    private let stack = NSStackView()

    override init(frame frameRect: NSRect) {
        super.init(frame: frameRect)
        wantsLayer = true
        layer?.cornerRadius = 12
        layer?.cornerCurve = .continuous
        layer?.borderWidth = 1

        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 0
        stack.translatesAutoresizingMaskIntoConstraints = false
        addSubview(stack)

        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: topAnchor, constant: 2),
            stack.bottomAnchor.constraint(equalTo: bottomAnchor, constant: -2),
            stack.leadingAnchor.constraint(equalTo: leadingAnchor),
            stack.trailingAnchor.constraint(equalTo: trailingAnchor)
        ])
        updateColors()
    }

    required init?(coder: NSCoder) { fatalError() }

    override func viewDidChangeEffectiveAppearance() {
        super.viewDidChangeEffectiveAppearance()
        updateColors()
    }

    private func updateColors() {
        let dark = effectiveAppearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua
        layer?.backgroundColor = NSColor(white: 1, alpha: dark ? 0.06 : 0.88).cgColor
        layer?.borderColor = NSColor(white: dark ? 1 : 0, alpha: 0.06).cgColor
    }

    func addRow(_ row: NSView, divider: Bool = true) {
        if divider && !stack.arrangedSubviews.isEmpty {
            let sep = NSBox()
            sep.boxType = .separator
            sep.translatesAutoresizingMaskIntoConstraints = false
            stack.addArrangedSubview(sep)
            NSLayoutConstraint.activate([
                sep.leadingAnchor.constraint(equalTo: stack.leadingAnchor, constant: 14),
                sep.trailingAnchor.constraint(equalTo: stack.trailingAnchor, constant: -14)
            ])
        }
        row.translatesAutoresizingMaskIntoConstraints = false
        stack.addArrangedSubview(row)
        row.widthAnchor.constraint(equalTo: stack.widthAnchor).isActive = true
    }
}

final class ClosureField: NSTextField, NSTextFieldDelegate {
    var onCommit: ((String) -> Void)?

    override init(frame frameRect: NSRect) {
        super.init(frame: frameRect)
        delegate = self
        isBezeled = true
        bezelStyle = .roundedBezel
        font = NSFont.systemFont(ofSize: 12.5)
        usesSingleLineMode = true
        setContentHuggingPriority(.defaultLow, for: .horizontal)
        setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    }

    required init?(coder: NSCoder) {
        super.init(coder: coder)
        delegate = self
    }

    func controlTextDidEndEditing(_ obj: Notification) {
        onCommit?(stringValue)
    }
}

/// 原生 macOS 拨动开关（NSSwitch）
final class ClosureToggle: NSSwitch {
    var onToggle: ((Bool) -> Void)?

    init(on: Bool) {
        super.init(frame: .zero)
        controlSize = .small
        state = on ? .on : .off
        target = self
        action = #selector(fired)
    }

    required init?(coder: NSCoder) { super.init(coder: coder) }

    @objc private func fired() { onToggle?(state == .on) }
}

final class ClosurePopUp: NSPopUpButton {
    var onSelect: ((Int) -> Void)?

    init(items: [String], selected: Int) {
        super.init(frame: .zero, pullsDown: false)
        font = NSFont.systemFont(ofSize: 12.5)
        controlSize = .regular
        addItems(withTitles: items)
        if selected >= 0 && selected < numberOfItems { selectItem(at: selected) }
        target = self
        action = #selector(fired)
    }

    required init?(coder: NSCoder) { super.init(coder: coder) }

    @objc private func fired() { onSelect?(indexOfSelectedItem) }
}

/// 状态小圆点（绿 = 正常/已连接，琥珀 = 镜像中，灰 = 未连接）
final class StatusDotView: NSView {
    var color: NSColor { didSet { needsDisplay = true } }

    init(color: NSColor) {
        self.color = color
        super.init(frame: NSRect(x: 0, y: 0, width: 8, height: 8))
        translatesAutoresizingMaskIntoConstraints = false
        NSLayoutConstraint.activate([
            widthAnchor.constraint(equalToConstant: 8),
            heightAnchor.constraint(equalToConstant: 8)
        ])
    }

    required init?(coder: NSCoder) { fatalError() }

    override func draw(_ dirtyRect: NSRect) {
        color.setFill()
        NSBezierPath(ovalIn: bounds).fill()
    }
}

// MARK: - 工具台模块布局

private final class HubLayoutPreview: NSView {
    var modules = HubModules() { didSet { needsDisplay = true } }
    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        let g = Glass(dark: true)
        let layout = modules.geometry(available: 1920)
        let cells = CGFloat(max(3, layout.units))
        let step = (bounds.width-18)/cells
        let count = layout.count + max(0,3-layout.units)
        g.flat(bounds,15,g.color(0x141519))
        for i in 0..<count {
            let item = HubModule(rawValue: mi_hub_id(layout.order,i))
            let x = (CGFloat(mi_hub_x(layout,i,0))-26)/172
            let width = CGFloat(mi_hub_width(layout,i))/172
            let area = NSRect(x: 9+x*step,y: 7,width: step*width,height: bounds.height-14)
            if i > 0 {
                g.color(0xffffff,0.14).setFill()
                NSRect(x:area.minX,y:14,width:1,height:bounds.height-28).fill()
            }
            g.symbol(item?.symbol ?? "plus", NSRect(x:area.midX-9,y:11,width:18,height:18),g.accent)
            let style = NSMutableParagraphStyle()
            style.alignment = .center
            let title = (item?.label ?? "添加") as NSString
            title.draw(in: NSRect(x:area.minX,y:33,width:area.width,height:20), withAttributes: [
                .font: NSFont.systemFont(ofSize:11,weight:.medium), .paragraphStyle:style,
                .foregroundColor: item == nil ? g.sub : g.ink])
        }
    }
}

// The dialog owns a draft. Switching a row on, reordering, or restoring
// defaults must never alter the live panel before the user chooses 完成.
final class HubLayoutEditor: NSObject, NSWindowDelegate {
    private(set) var draft: HubModules
    let panel: NSPanel
    private let preview = HubLayoutPreview(frame: .zero)
    private let hint = NSTextField(labelWithString: "")
    private let widthChoice = NSSegmentedControl(labels: ["1 格","2 格","3 格"],
                                                 trackingMode: .selectOne, target: nil, action: nil)
    private struct Row {
        let view: NSView
        let toggle: ClosureToggle
        let up: NSButton
        let down: NSButton
        let title: NSTextField
        let symbol: NSImageView
    }
    private var rows = [HubModule: Row]()

    init(_ modules: HubModules) {
        draft = modules
        let height = 196 + CGFloat(HubModule.allCases.count)*48
        panel = NSPanel(contentRect: NSRect(x:0,y:0,width:468,height:height),
                        styleMask:[.titled,.closable],backing:.buffered,defer:false)
        super.init()
        panel.title = "模块布局"
        panel.isReleasedWhenClosed = false
        panel.delegate = self
        guard let content = panel.contentView else { return }
        preview.frame = NSRect(x:18,y:height-82,width:432,height:64)
        content.addSubview(preview)
        let background = NSBox(frame: NSRect(x:18,y:92,width:432,height:height-188))
        background.boxType = .custom
        background.cornerRadius = 12
        background.borderWidth = 0
        background.fillColor = .controlBackgroundColor
        content.addSubview(background)
        hint.font = .systemFont(ofSize:11)
        hint.textColor = .secondaryLabelColor
        hint.frame = NSRect(x:22,y:61,width:424,height:18)
        content.addSubview(hint)

        widthChoice.controlSize = .small
        widthChoice.frame = NSRect(x:126,y:11,width:130,height:26)
        widthChoice.target = self
        widthChoice.action = #selector(changeWidth)
        widthChoice.setAccessibilityLabel("暂存区宽度")
        for module in HubModule.allCases {
            let view = NSView(frame:NSRect(x:18,y:0,width:432,height:48))
            content.addSubview(view)
            let symbol = NSImageView(frame:NSRect(x:15,y:14,width:20,height:20))
            symbol.image = NSImage(systemSymbolName: module.symbol, accessibilityDescription:nil)
            view.addSubview(symbol)
            let title = NSTextField(labelWithString:module.label)
            title.frame = NSRect(x:43,y:13,width:78,height:21)
            view.addSubview(title)
            if module == .shelf { view.addSubview(widthChoice) }
            func arrow(up: Bool) -> NSButton {
                let description = (up ? "上移" : "下移") + module.label
                let button = NSButton(title:"",target:self,action:up ? #selector(moveUp(_:)) : #selector(moveDown(_:)))
                button.frame = NSRect(x:up ? 275 : 310,y:10,width:32,height:28)
                button.image = NSImage(systemSymbolName:up ? "chevron.up" : "chevron.down",
                                       accessibilityDescription:description)
                button.imagePosition = .imageOnly
                button.isBordered = false
                button.setAccessibilityLabel(description)
                button.toolTip = description
                button.tag = Int(module.rawValue)
                view.addSubview(button)
                return button
            }
            let toggle = ClosureToggle(on:false)
            toggle.setAccessibilityLabel("显示" + module.label)
            toggle.sizeToFit()
            toggle.setFrameOrigin(NSPoint(x:404-toggle.frame.width,y:(48-toggle.frame.height)/2))
            toggle.onToggle = { [weak self] _ in self?.toggle(module) }
            view.addSubview(toggle)
            rows[module] = Row(view:view,toggle:toggle,up:arrow(up:true),down:arrow(up:false),title:title,symbol:symbol)
        }
        func button(_ title:String, x:CGFloat, width:CGFloat, key:String, action:Selector) {
            let item = NSButton(title:title,target:self,action:action)
            item.bezelStyle = .rounded
            item.frame = NSRect(x:x,y:15,width:width,height:32)
            item.keyEquivalent = key
            content.addSubview(item)
        }
        button("恢复默认",x:14,width:100,key:"",action:#selector(restore))
        button("取消",x:274,width:84,key:"\u{1b}",action:#selector(cancel))
        button("完成",x:362,width:90,key:"\r",action:#selector(accept))
        update()
    }

    private func update() {
        preview.modules = draft
        let available = panel.screen.map { HubAnchor($0).configured(draft).layout } ?? draft.geometry(available:1920)
        let guide = available.maxScroll > 0 ? "滚动鼠标或轻扫触控板，查看其余模块。" : "上下移动可调整顺序。隐藏模块会保留功能设置。"
        hint.stringValue = "\(available.count) 个模块 · \(available.units) 格     " + guide
        let active = draft.visible
        let ordered = active + HubModule.allCases.filter { !active.contains($0) }
        for (index, module) in ordered.enumerated() {
            guard let row = rows[module] else { continue }
            let enabled = index < active.count
            row.view.setFrameOrigin(NSPoint(x:18,y:96+CGFloat(ordered.count-index-1)*48))
            row.toggle.state = enabled ? .on : .off
            row.up.isEnabled = enabled && index > 0
            row.down.isEnabled = index+1 < active.count
            row.up.isHidden = !enabled
            row.down.isHidden = !enabled
            row.title.textColor = enabled ? .labelColor : .secondaryLabelColor
            row.symbol.contentTintColor = enabled ? .controlAccentColor : .secondaryLabelColor
        }
        widthChoice.selectedSegment = Int(draft.shelfUnits)-1
        widthChoice.isHidden = !active.contains(.shelf)
    }
    func toggle(_ module: HubModule) {
        draft.order = mi_hub_toggle(draft.order,module.rawValue)
        update()
    }
    func move(_ id: Int32, by delta: Int32) {
        draft.order = mi_hub_move(draft.order,id,delta)
        update()
    }
    @objc private func moveUp(_ sender: NSButton) { move(Int32(sender.tag),by:-1) }
    @objc private func moveDown(_ sender: NSButton) { move(Int32(sender.tag),by:1) }
    @objc private func changeWidth() {
        guard (0...2).contains(widthChoice.selectedSegment) else { return }
        draft.shelfUnits = Int32(widthChoice.selectedSegment + 1)
        update()
    }
    @objc func restore() { draft = HubModules(); update() }
    @objc private func cancel() { NSApp.stopModal(withCode:.cancel) }
    @objc private func accept() { NSApp.stopModal(withCode:.OK) }
    func windowShouldClose(_ sender:NSWindow) -> Bool { cancel(); return false }
    func run() -> HubModules? {
        panel.center()
        update()
        defer { panel.orderOut(nil) }
        return NSApp.runModal(for:panel) == .OK ? draft : nil
    }
}

// MARK: - 设置窗口

final class SettingsWindowController: NSObject, NSWindowDelegate {

    weak var hub: DesktopHub?
    var displayCount: () -> Int = { 0 }
    var displayKey: (Int) -> String = { _ in "" }
    var inputList: () -> [InputSource] = { [] }
    var onChanged: () -> Void = {}
    var onToggleMirrorNow: (() -> Void)?
    var onAbout: () -> Void = {}
    var onClassicPanel: () -> Void = {}

    private var window: NSWindow?
    private var tabControl: SettingsTabs?
    private var contentHolder: NSView?
    private var selectedTab = SettingsSection.display

    // 动态刷新引用
    private var peerDot: StatusDotView?
    private var peerLabel: NSTextField?
    private var peerDetailLabel: NSTextField?
    private var clipboardToggles: [ClipboardKind: ClosureToggle] = [:]
    private weak var clipboardStatus: NSTextField?
    private var mirrorStatusLabel: NSTextField?
    private var mirrorBtn: NSButton?
    private weak var preferredLayout: ClosurePopUp?
    private weak var preferredHDR: ClosureToggle?
    private weak var hdrDetail: NSTextField?
    private var hdrDescription = "在支持的显示模式下恢复，记住后续更改。"
    func updateHDRStatus(_ value: Bool?) {
        if let value {
            hdrDescription = value ? "当前 HDR 已开启" : "当前 HDR 已关闭"
        } else {
            hdrDescription = "当前模式无法控制 HDR，已保留偏好。"
        }
        hdrDetail?.stringValue = hdrDescription
    }
    func clearHDRStatus() {
        hdrDescription = "在支持的显示模式下恢复，记住后续更改。"
        hdrDetail?.stringValue = hdrDescription
    }
    private var preferenceKey = ""
    var localAddress: () -> String = Link.localAddress
    func connectionChanged() {
        if window != nil && selectedTab == .link { switchTab(.link) }
    }
    private var diagView: NSTextView?
    private var verLabel: NSTextField?
    private weak var updateButton: NSButton?
    private var updateProgress: String? { didSet { refreshUpdateButton() } }

    private func refreshUpdateButton() {
        updateButton?.title = updateProgress ?? "检查更新"
        updateButton?.isEnabled = updateProgress == nil
    }

    func reloadForExternalSync() {
        guard window != nil else { return }
        if selectedTab == .display {
            switchTab(.display)
        } else {
            refreshDynamicLabels()
        }
    }

    func show(openLink: Bool = false, openHub: Bool = false) {
        if openLink { selectedTab = .link }
        if openHub { selectedTab = .hub }
        if let w = window {
            if openLink || openHub { switchTab(selectedTab) }
            refreshDynamicLabels()
            NSApp.activate(ignoringOtherApps: true)
            w.makeKeyAndOrderFront(nil)
            return
        }

        let available = NSScreen.main?.visibleFrame.height ?? 760
        let height = min(700, max(460, available - 60))
        let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 570, height: height),
                         styleMask: [.titled, .closable],
                         backing: .buffered,
                         defer: false)
        w.title = "OrbitHub 设置"
        w.titlebarAppearsTransparent = true
        w.titleVisibility = .hidden
        w.isReleasedWhenClosed = false
        w.delegate = self
        w.contentView = buildRoot()
        w.center()
        window = w
        switchTab(selectedTab)
        NSApp.activate(ignoringOtherApps: true)
        w.makeKeyAndOrderFront(nil)
    }

    func windowWillClose(_ notification: Notification) {
        window = nil
    }

    func refreshDynamicLabels() {
        updateShelfUI()
        updateMirrorUI()
        updatePeerUI()
        updateClipboardUI()
        verLabel?.stringValue = diagSummaryText()
        diagView?.string = Log.tail(32)
    }

    // MARK: 根布局与顶部分段导航

    private func buildRoot() -> NSView {
        let effect = NSVisualEffectView()
        effect.material = .underWindowBackground
        effect.blendingMode = .behindWindow
        effect.state = .active
        let root = SettingsBackdrop(frame: effect.bounds)
        root.autoresizingMask = [.width, .height]
        effect.addSubview(root)

        let seg = SettingsTabs(selected:selectedTab.rawValue)
        seg.translatesAutoresizingMaskIntoConstraints = false
        seg.heightAnchor.constraint(equalToConstant:42).isActive = true
        seg.onSelect = { [weak self] index in self?.tabChanged(index) }
        tabControl = seg

        let holder = NSView()
        holder.translatesAutoresizingMaskIntoConstraints = false
        holder.wantsLayer = true
        contentHolder = holder
        root.addSubview(seg)
        root.addSubview(holder)
        NSLayoutConstraint.activate([
            seg.topAnchor.constraint(equalTo: root.topAnchor, constant: 56),
            seg.leadingAnchor.constraint(equalTo: root.leadingAnchor, constant: 22),
            seg.trailingAnchor.constraint(equalTo: root.trailingAnchor, constant: -22),
            holder.topAnchor.constraint(equalTo: seg.bottomAnchor, constant: 4),
            holder.leadingAnchor.constraint(equalTo: root.leadingAnchor),
            holder.trailingAnchor.constraint(equalTo: root.trailingAnchor),
            holder.bottomAnchor.constraint(equalTo: root.bottomAnchor)
        ])
        return effect
    }

    private func tabChanged(_ raw: Int) {
        guard let index = SettingsSection(rawValue: raw) else { return }
        if index != selectedTab && !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            let fade = CATransition()
            fade.type = .fade
            fade.duration = 0.13
            contentHolder?.layer?.add(fade, forKey: "tab")
        }
        switchTab(index)
    }

    private func switchTab(_ index: SettingsSection) {
        selectedTab = index
        tabControl?.select(index.rawValue)
        guard let holder = contentHolder else { return }
        holder.subviews.forEach { $0.removeFromSuperview() }

        let page: NSView
        switch index {
        case .hub: page = buildHubTab()
        case .display: page = buildDisplayTab()
        case .link: page = buildLinkTab()
        case .general: page = buildGeneralTab()
        }

        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.autohidesScrollers = true
        scroll.drawsBackground = false
        scroll.translatesAutoresizingMaskIntoConstraints = false

        let doc = FlippedView()
        doc.translatesAutoresizingMaskIntoConstraints = false
        page.translatesAutoresizingMaskIntoConstraints = false
        doc.addSubview(page)
        scroll.documentView = doc

        holder.addSubview(scroll)
        NSLayoutConstraint.activate([
            scroll.topAnchor.constraint(equalTo: holder.topAnchor),
            scroll.bottomAnchor.constraint(equalTo: holder.bottomAnchor),
            scroll.leadingAnchor.constraint(equalTo: holder.leadingAnchor),
            scroll.trailingAnchor.constraint(equalTo: holder.trailingAnchor),

            doc.leadingAnchor.constraint(equalTo: scroll.contentView.leadingAnchor),
            doc.trailingAnchor.constraint(equalTo: scroll.contentView.trailingAnchor),
            doc.topAnchor.constraint(equalTo: scroll.contentView.topAnchor),

            page.topAnchor.constraint(equalTo: doc.topAnchor, constant: 18),
            page.leadingAnchor.constraint(equalTo: doc.leadingAnchor, constant: 22),
            page.trailingAnchor.constraint(equalTo: doc.trailingAnchor, constant: -22),
            doc.bottomAnchor.constraint(equalTo: page.bottomAnchor, constant: 20)
        ])
    }

    // MARK: 显示器与输入源

    private func buildDisplayTab() -> NSView {
        let stack = makePageStack()
        let n = max(displayCount(), 0)
        let inputs = inputList()

        addSectionHeader(stack, "显示器与本机端口")
        let monCard = CardView()
        if n == 0 {
            monCard.addRow(makeInfoRow("当前未检测到外接显示器（切回 Mac 后会自动识别）。"))
        } else {
            for i in 0..<n {
                let nameField = ClosureField(frame: .zero)
                nameField.stringValue = Store.displayName(i)
                nameField.placeholderString = "显示器 \(i + 1)"
                nameField.translatesAutoresizingMaskIntoConstraints = false
                nameField.widthAnchor.constraint(equalToConstant: 210).isActive = true
                nameField.onCommit = { [weak self] v in
                    Store.setDisplayName(v, i)
                    if let self {
                        let k = self.displayKey(i)
                        if !k.isEmpty, !v.trimmingCharacters(in: .whitespaces).isEmpty {
                            Link.sendSyncMon(key: k, name: v)
                        }
                        self.onChanged()
                    }
                }
                monCard.addRow(makeSettingRow(title: n > 1 ? "显示器 \(i + 1) 名称" : "显示器名称", control: nameField))

                var titles = ["自动识别"]
                for s in inputs {
                    titles.append("\(s.title)（\(String(format: "0x%02X", Int(s.code)))）")
                }
                let manual = Store.selfPort(i)
                var sel = 0
                if manual != 0, let idx = inputs.firstIndex(where: { $0.code == manual }) { sel = idx + 1 }
                let pop = ClosurePopUp(items: titles, selected: sel)
                pop.translatesAutoresizingMaskIntoConstraints = false
                pop.widthAnchor.constraint(equalToConstant: 210).isActive = true
                pop.onSelect = { [weak self] idx in
                    Store.setSelfPort(idx == 0 ? 0 : inputs[idx - 1].code, i)
                    Link.selfPort = Store.effectiveSelfPort(i)
                    self?.onChanged()
                }
                let detectedHint = manual == 0 ? "当前识别：\(selfPortText())" : "已手动固定本机所接端口"
                monCard.addRow(makeSettingRow(
                    title: n > 1 ? "显示器 \(i + 1) 本机端口" : "本机连接端口",
                    subtitle: detectedHint,
                    control: pop
                ))
            }
        }
        addFullWidth(stack, monCard)

        if !inputs.isEmpty {
            addSectionHeader(stack, "输入源名称")
            let inputCard = CardView()

            let pick = ClosurePopUp(items: inputs.map {
                "\($0.title)（\(String(format: "0x%02X", Int($0.code)))）"
            }, selected: 0)
            pick.translatesAutoresizingMaskIntoConstraints = false
            pick.widthAnchor.constraint(equalToConstant: 210).isActive = true

            let nameField = ClosureField(frame: .zero)
            nameField.placeholderString = "完整名称（如 DisplayPort）"
            nameField.stringValue = inputs[0].title
            nameField.translatesAutoresizingMaskIntoConstraints = false
            nameField.widthAnchor.constraint(equalToConstant: 210).isActive = true

            let shortField = ClosureField(frame: .zero)
            shortField.placeholderString = "短名（如 DP）"
            shortField.stringValue = inputs[0].short
            shortField.translatesAutoresizingMaskIntoConstraints = false
            shortField.widthAnchor.constraint(equalToConstant: 110).isActive = true

            var selCode = inputs[0].code
            pick.onSelect = { idx in
                guard idx >= 0, idx < inputs.count else { return }
                selCode = inputs[idx].code
                let src = Config.inputs.first { $0.code == selCode }
                nameField.stringValue = src?.title ?? ""
                shortField.stringValue = src?.short ?? ""
            }
            nameField.onCommit = { [weak self, weak shortField] v in
                guard let s = shortField?.stringValue else { return }
                Store.setInput(selCode, title: v, short: s)
                if let self {
                    Link.sendSyncInput(code: selCode, title: v, short: s, key: Store.selectedKey)
                    self.onChanged()
                }
            }
            shortField.onCommit = { [weak self, weak nameField] v in
                guard let t = nameField?.stringValue else { return }
                Store.setInput(selCode, title: t, short: v)
                if let self {
                    Link.sendSyncInput(code: selCode, title: t, short: v, key: Store.selectedKey)
                    self.onChanged()
                }
            }

            inputCard.addRow(makeSettingRow(title: "选择端口", control: pick))
            inputCard.addRow(makeSettingRow(title: "显示全名", subtitle: "显示在当前输入区域", control: nameField))
            inputCard.addRow(makeSettingRow(title: "按钮短名", subtitle: "建议 5 字以内", control: shortField))
            addFullWidth(stack, inputCard)
        }

        addSectionHeader(stack, "桌面与 HDR")
        let mirrorCard = CardView()

        preferenceKey = n == 1 ? displayKey(0) : (n == 0 ? Store.shared : "")
        if !preferenceKey.isEmpty && preferenceKey == Store.shared {
            let model = preferenceKey
            let layout = ClosurePopUp(items: ["扩展桌面", "镜像到内建屏"],
                                      selected: Store.memory.mirror(model) ? 1 : 0)
            layout.onSelect = { [weak self] row in
                Store.memory.prefer(.mirror(row == 1), for: model)
                self?.onChanged()
            }
            preferredLayout = layout
            mirrorCard.addRow(makeSettingRow(title: "切回 Mac 时", subtitle: "记住本机使用时的屏幕布局。", control: layout))
            let hdr = ClosureToggle(on: Store.memory.hdr(model))
            hdr.onToggle = { [weak self] on in
                Store.memory.prefer(.hdr(on), for: model)
                self?.onChanged()
            }
            preferredHDR = hdr
            let detail = NSTextField(labelWithString: hdrDescription)
            detail.font = NSFont.systemFont(ofSize: 11)
            detail.textColor = .secondaryLabelColor
            hdrDetail = detail
            mirrorCard.addRow(makeSettingRow(title: "切回时开启 HDR", subtitleView: detail, control: hdr))
        }
        let collapseToggle = ClosureToggle(on: Store.collapseDesktop)
        collapseToggle.onToggle = { [weak self] on in
            Store.collapseDesktop = on
            self?.onChanged()
            self?.updateMirrorUI()
        }
        mirrorCard.addRow(makeSettingRow(
            title: "切走后自动收拢桌面到内建屏",
            subtitle: "临时镜像不会改变切回 Mac 时的布局。",
            control: collapseToggle
        ))

        let statusLbl = NSTextField(labelWithString: "")
        statusLbl.font = NSFont.systemFont(ofSize: 12)
        statusLbl.textColor = .secondaryLabelColor
        mirrorStatusLabel = statusLbl

        let actionBtn = NSButton(title: "", target: self, action: #selector(doToggleMirror))
        actionBtn.bezelStyle = .rounded
        actionBtn.controlSize = .small
        mirrorBtn = actionBtn

        let mirrorActionBox = NSStackView(views: [statusLbl, actionBtn])
        mirrorActionBox.orientation = .horizontal
        mirrorActionBox.spacing = 10
        mirrorActionBox.alignment = .centerY
        mirrorCard.addRow(makeSettingRow(title: "当前外接屏状态", control: mirrorActionBox))
        addFullWidth(stack, mirrorCard)
        updateMirrorUI()

        return stack
    }

    // MARK: 互联与同步

    private func buildLinkTab() -> NSView {
        let stack = makePageStack()

        let guide = NSButton(title: "权限说明", target: self, action: #selector(showPermissions))
        guide.bezelStyle = .inline
        guide.controlSize = .small
        guide.isBordered = false
        guide.contentTintColor = .linkColor
        guide.toolTip = "查看本地网络、剪贴板和文件的访问权限"
        addSectionHeader(stack, "自动连接", action: guide)
        let card = CardView()

        let enableToggle = ClosureToggle(on: Store.linkEnabled)
        enableToggle.onToggle = { [weak self] on in
            if on { Permissions.introduceNetwork() }
            AutoLink.stop()
            Store.linkEnabled = on
            Link.reset()
            self?.onChanged()
            self?.switchTab(.link)
        }
        card.addRow(makeSettingRow(
            title: "启用局域网联动",
            subtitle: "在可信局域网内自动连接使用同一型号屏幕的电脑。",
            control: enableToggle
        ))

        var keys = (0..<displayCount()).map { self.displayKey($0) }.filter { !$0.isEmpty }
        let all = keys
        keys = keys.filter { k in all.filter { $0 == k }.count == 1 }
        if !Store.shared.isEmpty && !all.contains(Store.shared) { keys.append(Store.shared) }
        let choices = [""] + keys
        let names = choices.map { key -> String in
            if key.isEmpty { return "自动识别" }
            if let i = (0..<displayCount()).first(where: { self.displayKey($0) == key }) {
                return Store.displayName(i) + " · " + key
            }
            return key + "（未连接）"
        }
        let select = ClosurePopUp(items: names, selected: choices.firstIndex(of: Store.shared) ?? 0)
        select.onSelect = { [weak self] i in
            guard choices.indices.contains(i) else { return }
            guard Store.shared != choices[i] else { return }
            AutoLink.stop()
            Store.peerPin = ""
            Store.renewCode()
            Store.shared = choices[i]
            Link.reset()
            self?.onChanged()
            self?.switchTab(.link)
        }
        card.addRow(makeSettingRow(title: "共享显示器", control: select))
        let reset = NSButton(title: "忘记此电脑",target: self,action: #selector(resetCode))
        reset.isEnabled = !Store.peerPin.isEmpty || Link.online

        let dot = StatusDotView(color: .systemGray)
        peerDot = dot

        let pLbl = NSTextField(labelWithString: "")
        pLbl.font = NSFont.monospacedSystemFont(ofSize: 12.5, weight: .medium)
        peerLabel = pLbl

        let peerRight = NSStackView(views: [dot, pLbl, reset])
        peerRight.orientation = .horizontal
        peerRight.spacing = 8
        peerRight.alignment = .centerY

        let detail = NSTextField(labelWithString: "")
        detail.font = NSFont.systemFont(ofSize: 11)
        detail.textColor = .secondaryLabelColor
        peerDetailLabel = detail

        card.addRow(makeSettingRow(title: "对端状态", subtitleView: detail, control: peerRight))

        let addrLbl = NSTextField(labelWithString: "\(localAddress()):\(Link.port)")
        addrLbl.font = NSFont.monospacedSystemFont(ofSize: 12, weight: .regular)
        addrLbl.textColor = .secondaryLabelColor
        addrLbl.isSelectable = true
        card.addRow(makeSettingRow(
            title: "本机地址与端口",
            subtitle: "两台电脑需连接同一局域网。",
            control: addrLbl
        ))

        addFullWidth(stack, card)
        updatePeerUI()

        addSectionHeader(stack, "剪贴板同步")
        let clipboard = CardView()
        let choicesByType: [(ClipboardKind, String, String)] = [
            (.image, "同步图片", "两端都需开启对应类型，仅同步新复制的内容。"),
            (.text, "同步文本", "纯文本最多 1 MB，可能包含密码和验证码。"),
            (.files, "同步文件", "合计 50 MB 以内自动发送，超出需确认。暂存 24 小时。")
        ]
        for (kind, title, subtitle) in choicesByType {
            let toggle = ClosureToggle(on: ClipboardSync.isEnabled(kind))
            clipboardToggles[kind] = toggle
            toggle.onToggle = { [weak self] on in
                ClipboardSync.enable(on, for: kind)
                if on && ClipboardSync.isEnabled(kind) {
                    Permissions.introduceClipboard(files: kind == .files)
                }
                self?.updateClipboardUI()
            }
            clipboard.addRow(makeSettingRow(title: title, subtitle: subtitle, control: toggle))
        }
        let sizes = ClipboardPreferences.sizes
        let limit = ClosurePopUp(items: sizes.map { "\($0) MB" },
                                 selected: sizes.firstIndex(of: ClipboardSync.limitMB) ?? 1)
        limit.onSelect = { [weak self] index in
            guard sizes.indices.contains(index) else { return }
            ClipboardSync.limitMB = sizes[index]
            self?.updateClipboardUI()
        }
        clipboard.addRow(makeSettingRow(title: "单张图片上限", control: limit))
        let summary = NSTextField(labelWithString: "")
        summary.font = NSFont.systemFont(ofSize: 12)
        summary.textColor = .secondaryLabelColor
        clipboardStatus = summary
        clipboard.addRow(makeSettingRow(title: "同步状态", control: summary))
        addFullWidth(stack, clipboard)
        updateClipboardUI()
        return stack
    }

    @objc private func showPermissions() { Permissions.showGuide() }

    func updateClipboardUI() {
        guard selectedTab == .link else { return }
        for (kind, toggle) in clipboardToggles {
            let enabled = ClipboardSync.isEnabled(kind)
            toggle.state = enabled ? .on : .off
            toggle.isEnabled = enabled || ClipboardSync.canEnable
        }
        clipboardStatus?.stringValue = ClipboardSync.status
    }

    // MARK: 工具台

    private weak var shelfSummary: NSTextField?
    private weak var shelfCapacity: NSTextField?

    func updateShelfUI() {
        guard selectedTab == .hub, let hub else { return }
        hub.shelf.refresh()
        shelfSummary?.stringValue = hub.shelf.headline
        let files = hub.shelf.items
        let size = files.reduce(0.0) { $0 + Double($1.size) }
        shelfCapacity?.stringValue = String(format: "%d 项 · %.1f MB / 4 GB", Int32(files.count), size / 1048576)
    }

    private func buildHubTab() -> NSView {
        let stack = makePageStack()
        guard let hub else { return stack }
        let prefs = hub.preferences

        func button(_ title: String, _ action: Selector) -> NSButton {
            let item = NSButton(title: title, target: self, action: action)
            item.controlSize = .small
            item.bezelStyle = .rounded
            return item
        }
        addSectionHeader(stack, "呼出方式")
        let triggers = CardView()
        let hover = ClosurePopUp(items: HubHover.allCases.map { $0.label }, selected: prefs.hover.rawValue)
        hover.onSelect = { [weak self, weak hub] index in
            guard let mode = HubHover(rawValue: index) else { return }
            prefs.hover = mode
            hub?.updateIcon()
            self?.switchTab(.hub)
        }
        triggers.addRow(makeSettingRow(title: "悬停展开",
            subtitle: "可拖着文件靠近刘海。移开鼠标后自动收起。", control: hover))

        let hot = ClosurePopUp(items: HubShortcut.allCases.map { $0.label }, selected: prefs.shortcut.rawValue)
        hot.onSelect = { [weak self, weak hub] index in
            guard let shortcut = HubShortcut(rawValue: index) else { return }
            prefs.shortcut = shortcut
            hub?.applyPreferences()
            self?.switchTab(.hub)
        }
        let conflict = hub.shortcutConflict
        triggers.addRow(makeSettingRow(title: "全局快捷键", subtitle: conflict ?
            "快捷键已被占用，已保留菜单栏图标。请选择其他组合。" :
            "再次按下、按 Esc 或点按工具台外部即可收起。", control: hot))
        addFullWidth(stack, triggers)

        addSectionHeader(stack, "模块布局")
        let layout = CardView()
        layout.addRow(makeSettingRow(title: "显示与排序",
            subtitle: "选择模块，调整顺序和暂存区宽度。", control: button("编辑布局", #selector(editLayout))))
        addFullWidth(stack, layout)

        addSectionHeader(stack, "文件暂存区")
        let storage = CardView()
        let summary = NSTextField(labelWithString: hub.shelf.headline)
        summary.font = .systemFont(ofSize: 11)
        summary.textColor = .secondaryLabelColor
        shelfSummary = summary
        storage.addRow(makeSettingRow(title: "同步范围", subtitleView: summary,
            control: button("管理共享", #selector(manageShelf))))
        let retention = NSTextField(labelWithString: "7 天")
        let capacity = NSTextField(labelWithString: "")
        for field in [retention, capacity] {
            field.font = .monospacedDigitSystemFont(ofSize: 12, weight: .regular)
            field.textColor = .secondaryLabelColor
        }
        shelfCapacity = capacity
        storage.addRow(makeSettingRow(title: "保留时间",
            subtitle: "到期只清理暂存副本，原文件保留。", control: retention))
        storage.addRow(makeSettingRow(title: "暂存容量",
            subtitle: "每个空间最多 128 项，单个文件最多 2 GB。", control: capacity))
        addFullWidth(stack, storage)
        updateShelfUI()

        addSectionHeader(stack, "快捷入口", action: button("打开工具台", #selector(openHub)))
        let menu = CardView()
        let icon = ClosureToggle(on: prefs.showMenu || hub.mustKeepMenu)
        icon.isEnabled = !hub.mustKeepMenu
        icon.onToggle = { [weak hub] on in
            prefs.showMenu = on
            hub?.updateIcon()
        }
        menu.addRow(makeSettingRow(title: "显示菜单栏图标", subtitle: hub.mustKeepMenu ?
            "没有其他可用入口，已保留图标。" : "左键打开工具台，右键切换输入。", control: icon))
        menu.addRow(makeSettingRow(title: "经典显示器面板",
            control: button("打开面板", #selector(openClassic))))
        addFullWidth(stack, menu)
        return stack
    }

    // MARK: 通用

    private func buildGeneralTab() -> NSView {
        let stack = makePageStack()

        addSectionHeader(stack, "应用与更新")
        let genCard = CardView()

        let autoToggle = ClosureToggle(on: Autostart.isEnabled)
        autoToggle.onToggle = { [weak self] on in
            Autostart.set(on)
            self?.onChanged()
        }
        genCard.addRow(makeSettingRow(title: "开机自动启动", control: autoToggle))

        let cfgBtn = NSButton(title: "打开配置目录", target: self, action: #selector(openConfigDir))
        cfgBtn.bezelStyle = .rounded
        cfgBtn.controlSize = .small
        genCard.addRow(makeSettingRow(
            title: "配置文件",
            subtitle: "~/Library/Application Support/MonitorInput",
            control: cfgBtn
        ))

        let updBtn = NSButton(title: "检查更新", target: self, action: #selector(doUpdate))
        updBtn.bezelStyle = .rounded
        updBtn.controlSize = .small
        updateButton = updBtn
        refreshUpdateButton()
        let aboutBtn = NSButton(title: "关于", target: self, action: #selector(doAbout))
        aboutBtn.bezelStyle = .rounded
        aboutBtn.controlSize = .small
        let verRight = NSStackView(views: [updBtn, aboutBtn])
        verRight.orientation = .horizontal
        verRight.spacing = 8
        genCard.addRow(makeSettingRow(title: "当前版本 v\(Link.version)", control: verRight))

        addFullWidth(stack, genCard)

        // ---- 诊断日志 ----
        addSectionHeader(stack, "诊断与日志")
        let diagCard = CardView()

        let summary = NSTextField(labelWithString: diagSummaryText())
        summary.font = NSFont.monospacedSystemFont(ofSize: 11, weight: .regular)
        summary.textColor = .secondaryLabelColor
        verLabel = summary

        let refreshBtn = NSButton(title: "刷新", target: self, action: #selector(doRefreshDiag))
        refreshBtn.bezelStyle = .rounded
        refreshBtn.controlSize = .small
        let openLogBtn = NSButton(title: "打开日志文件", target: self, action: #selector(openLogFile))
        openLogBtn.bezelStyle = .rounded
        openLogBtn.controlSize = .small
        let diagBtns = NSStackView(views: [refreshBtn, openLogBtn])
        diagBtns.orientation = .horizontal
        diagBtns.spacing = 6
        diagCard.addRow(makeSettingRow(title: "状态", subtitleView: summary, control: diagBtns))

        let diag = NSTextView(frame: NSRect(x: 0, y: 0, width: 460, height: 150))
        diag.minSize = NSSize(width: 0, height: 0)
        diag.maxSize = NSSize(width: CGFloat.greatestFiniteMagnitude,
                              height: CGFloat.greatestFiniteMagnitude)
        diag.isVerticallyResizable = true
        diag.isHorizontallyResizable = false
        diag.autoresizingMask = [.width]
        diag.textContainer?.containerSize = NSSize(width: 0, height: CGFloat.greatestFiniteMagnitude)
        diag.textContainer?.widthTracksTextView = true
        diag.isEditable = false
        diag.isSelectable = true
        diag.drawsBackground = false
        diag.font = NSFont.monospacedSystemFont(ofSize: 10.5, weight: .regular)
        diag.textColor = .secondaryLabelColor
        diag.string = Log.tail(32)
        diag.textContainerInset = NSSize(width: 8, height: 6)
        diagView = diag

        let diagScroll = NSScrollView()
        diagScroll.hasVerticalScroller = true
        diagScroll.drawsBackground = false
        diagScroll.borderType = .noBorder
        diagScroll.documentView = diag
        diagScroll.translatesAutoresizingMaskIntoConstraints = false
        diagScroll.heightAnchor.constraint(equalToConstant: 150).isActive = true

        let logWrap = NSView()
        logWrap.addSubview(diagScroll)
        NSLayoutConstraint.activate([
            diagScroll.topAnchor.constraint(equalTo: logWrap.topAnchor, constant: 4),
            diagScroll.bottomAnchor.constraint(equalTo: logWrap.bottomAnchor, constant: -4),
            diagScroll.leadingAnchor.constraint(equalTo: logWrap.leadingAnchor, constant: 8),
            diagScroll.trailingAnchor.constraint(equalTo: logWrap.trailingAnchor, constant: -8)
        ])
        diagCard.addRow(logWrap)

        addFullWidth(stack, diagCard)
        return stack
    }

    // MARK: 布局辅助

    private func makePageStack() -> NSStackView {
        let s = NSStackView()
        s.orientation = .vertical
        s.alignment = .leading
        s.spacing = 8
        return s
    }

    private func addSectionHeader(_ stack: NSStackView, _ title: String, action: NSButton? = nil) {
        let l = NSTextField(labelWithString: title)
        l.font = NSFont.systemFont(ofSize: 13, weight: .semibold)
        l.textColor = .labelColor
        if !stack.arrangedSubviews.isEmpty {
            stack.setCustomSpacing(16, after: stack.arrangedSubviews.last!)
        }
        let wrap = NSView()
        l.translatesAutoresizingMaskIntoConstraints = false
        wrap.addSubview(l)
        NSLayoutConstraint.activate([
            l.topAnchor.constraint(equalTo: wrap.topAnchor),
            l.bottomAnchor.constraint(equalTo: wrap.bottomAnchor),
            l.leadingAnchor.constraint(equalTo: wrap.leadingAnchor, constant: 4)
        ])
        if let action {
            action.translatesAutoresizingMaskIntoConstraints = false
            wrap.addSubview(action)
            NSLayoutConstraint.activate([
                action.centerYAnchor.constraint(equalTo: l.centerYAnchor),
                action.trailingAnchor.constraint(equalTo: wrap.trailingAnchor, constant: -4),
                action.leadingAnchor.constraint(greaterThanOrEqualTo: l.trailingAnchor, constant: 8)
            ])
        } else {
            l.trailingAnchor.constraint(equalTo: wrap.trailingAnchor).isActive = true
        }
        addFullWidth(stack, wrap)
    }

    private func addFullWidth(_ stack: NSStackView, _ v: NSView) {
        v.translatesAutoresizingMaskIntoConstraints = false
        stack.addArrangedSubview(v)
        v.widthAnchor.constraint(equalTo: stack.widthAnchor).isActive = true
    }

    private func makeInfoRow(_ text: String) -> NSView {
        let l = NSTextField(wrappingLabelWithString: text)
        l.font = NSFont.systemFont(ofSize: 12)
        l.textColor = .secondaryLabelColor
        l.translatesAutoresizingMaskIntoConstraints = false
        let wrap = NSView()
        wrap.addSubview(l)
        NSLayoutConstraint.activate([
            l.topAnchor.constraint(equalTo: wrap.topAnchor, constant: 12),
            l.bottomAnchor.constraint(equalTo: wrap.bottomAnchor, constant: -12),
            l.leadingAnchor.constraint(equalTo: wrap.leadingAnchor, constant: 14),
            l.trailingAnchor.constraint(equalTo: wrap.trailingAnchor, constant: -14)
        ])
        return wrap
    }

    private func makeSettingRow(title: String, subtitle: String? = nil,
                                subtitleView: NSView? = nil, control: NSView) -> NSView {
        let titleLbl = NSTextField(labelWithString: title)
        titleLbl.font = NSFont.systemFont(ofSize: 13, weight: .regular)
        titleLbl.textColor = .labelColor

        let leftStack = NSStackView()
        leftStack.orientation = .vertical
        leftStack.alignment = .leading
        leftStack.spacing = 2
        leftStack.translatesAutoresizingMaskIntoConstraints = false
        leftStack.addArrangedSubview(titleLbl)

        if let sub = subtitle, !sub.isEmpty {
            let subLbl = NSTextField(wrappingLabelWithString: sub)
            subLbl.font = NSFont.systemFont(ofSize: 11)
            subLbl.textColor = .secondaryLabelColor
            subLbl.preferredMaxLayoutWidth = 280
            leftStack.addArrangedSubview(subLbl)
        } else if let sv = subtitleView {
            leftStack.addArrangedSubview(sv)
        }

        control.translatesAutoresizingMaskIntoConstraints = false
        control.setContentHuggingPriority(.required, for: .horizontal)
        control.setContentCompressionResistancePriority(.required, for: .horizontal)

        let row = NSView()
        row.addSubview(leftStack)
        row.addSubview(control)

        NSLayoutConstraint.activate([
            leftStack.topAnchor.constraint(equalTo: row.topAnchor, constant: 10),
            leftStack.bottomAnchor.constraint(equalTo: row.bottomAnchor, constant: -10),
            leftStack.leadingAnchor.constraint(equalTo: row.leadingAnchor, constant: 14),
            leftStack.trailingAnchor.constraint(lessThanOrEqualTo: control.leadingAnchor, constant: -14),

            control.trailingAnchor.constraint(equalTo: row.trailingAnchor, constant: -14),
            control.centerYAnchor.constraint(equalTo: row.centerYAnchor),
            control.topAnchor.constraint(greaterThanOrEqualTo: row.topAnchor, constant: 8),
            control.bottomAnchor.constraint(lessThanOrEqualTo: row.bottomAnchor, constant: -8)
        ])
        return row
    }

    // MARK: 动态状态更新

    private func updateMirrorUI() {
        if !preferenceKey.isEmpty {
            preferredLayout?.selectItem(at: Store.memory.mirror(preferenceKey) ? 1 : 0)
            preferredHDR?.state = Store.memory.hdr(preferenceKey) ? .on : .off
        }
        let hasPair = (DisplayMirror.external != nil && DisplayMirror.builtin != nil)
        let mirrored = DisplayMirror.isMirrored
        if !hasPair {
            mirrorStatusLabel?.stringValue = "未检测到外接屏"
            mirrorBtn?.title = "收拢外接屏"
            mirrorBtn?.isEnabled = false
        } else if mirrored {
            mirrorStatusLabel?.stringValue = "已镜像到内建屏"
            mirrorBtn?.title = "恢复扩展桌面"
            mirrorBtn?.isEnabled = true
        } else {
            mirrorStatusLabel?.stringValue = "扩展桌面"
            mirrorBtn?.title = "立即收拢"
            mirrorBtn?.isEnabled = true
        }
    }

    private func updatePeerUI() {
        if !Store.linkEnabled {
            peerDot?.color = .systemGray
            peerLabel?.stringValue = "已关闭"
            peerLabel?.textColor = .secondaryLabelColor
            peerDetailLabel?.stringValue = "开启后可与对端互切"
            return
        }
        if !Link.online {
            peerDot?.color = .systemGray
            peerLabel?.stringValue = "离线"
            peerLabel?.textColor = .secondaryLabelColor
            if AutoLink.conflict {
                peerLabel?.stringValue = "已暂停"
                peerDetailLabel?.stringValue = "匹配到多个设备或屏幕"
            } else if Store.peerPin.isEmpty {
                peerLabel?.stringValue = "正在自动发现"
                peerDetailLabel?.stringValue = "两端需运行 v2.2 或更高版本"
            } else {
                peerDetailLabel?.stringValue = "等待对方重新上线"
            }
        } else {
            peerDot?.color = .systemGreen
            peerLabel?.stringValue = Link.peerIp
            peerLabel?.textColor = .labelColor
            var parts: [String] = []
            if Link.peerPort != 0 {
                let name = Config.inputs.first { $0.code == Link.peerPort }?.short
                    ?? String(format: "0x%02X", Int(Link.peerPort))
                parts.append("对端端口 \(name)")
            }
            if !Link.lastPeerVersion.isEmpty {
                parts.append("v\(Link.lastPeerVersion)")
            }
            peerDetailLabel?.stringValue = parts.isEmpty ? "已连接" : parts.joined(separator: " · ")
        }
    }

    private func diagSummaryText() -> String {
        "本机 v\(Link.version)（\(selfPortText())）· 对端 "
            + (Link.lastPeerVersion.isEmpty ? "未报版本" : "v" + Link.lastPeerVersion)
    }

    private func selfPortText() -> String {
        let p = Link.selfPort
        guard p != 0 else { return "未识别" }
        if let name = Config.inputs.first(where: { $0.code == p })?.title {
            return "\(name) (\(String(format: "0x%02X", Int(p))))"
        }
        return String(format: "0x%02X", Int(p))
    }

    // MARK: 动作

    @objc private func doToggleMirror() {
        onToggleMirrorNow?()
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) { [weak self] in
            self?.updateMirrorUI()
        }
    }

    @objc private func resetCode() {
        let a = NSAlert()
        a.messageText = "忘记此电脑？"
        a.informativeText = "这会同时关闭联动。重新开启后会自动发现附近设备。"
        a.addButton(withTitle: "取消")
        a.addButton(withTitle: "忘记")
        if a.runModal() == .alertSecondButtonReturn {
            AutoLink.stop()
            Store.linkEnabled = false
            Store.peerPin = ""
            Store.renewCode()
            Link.reset()
            onChanged()
            switchTab(.link)
        }
    }

    @objc private func openHub() { hub?.present() }
    @objc private func editLayout() { hub?.editLayout() }
    @objc private func manageShelf() {
        hub?.shelf.manage()
        updateShelfUI()
    }
    @objc private func openClassic() { onClassicPanel() }

    @objc private func doAbout() {
        onAbout()
    }

    @objc private func doUpdate() {
        guard updateProgress == nil else { return }
        NSApp.activate(ignoringOtherApps: true)
        updateProgress = "正在检查…"
        Task { @MainActor [weak self] in
            guard let self else { return }
            defer { self.updateProgress = nil }
            var installing = false
            do {
                let info = try await Update.client.check(current: Update.currentVersion)
                guard self.window != nil else { return }
                let alert = NSAlert()
                guard let info else {
                    alert.messageText = "已是最新版本"
                    alert.informativeText = "当前版本 v\(Update.currentVersion)"
                    alert.addButton(withTitle: "好")
                    alert.runModal()
                    return
                }
                alert.messageText = "发现新版本 v\(info.version)"
                alert.informativeText = "当前版本 v\(Update.currentVersion)。下载并校验通过后，OrbitHub 将自动更新并重启。"
                alert.addButton(withTitle: "下载并安装")
                alert.addButton(withTitle: "以后再说")
                guard alert.runModal() == .alertFirstButtonReturn else { return }
                installing = true
                self.updateProgress = "下载并校验…"
                try await Update.install(info)
                NSApp.terminate(nil)
            } catch {
                guard installing || self.window != nil else { return }
                let alert = NSAlert()
                alert.messageText = installing ? "更新失败" : "无法检查更新"
                alert.informativeText = error.localizedDescription
                alert.addButton(withTitle: "好")
                alert.runModal()
            }
        }
    }

    @objc private func doRefreshDiag() {
        refreshDynamicLabels()
    }

    @objc private func openLogFile() {
        NSWorkspace.shared.open(URL(fileURLWithPath: Log.path))
    }

    @objc private func openConfigDir() {
        let dir = ("~/Library/Application Support/MonitorInput" as NSString).expandingTildeInPath
        try? FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        NSWorkspace.shared.open(URL(fileURLWithPath: dir))
    }
}
