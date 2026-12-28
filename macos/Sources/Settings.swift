// Settings.swift — 现代 macOS 分页卡片式设置窗口
//
// 按设备、键鼠、显示器、剪贴板、工具台与通用设置分组。

import Cocoa
import Carbon
import QuartzCore

private final class SettingsBackdrop: NSView {
    static let railWidth: CGFloat = 164
    var sidebar = false
    override var isFlipped: Bool { true }
    override var isOpaque: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        SettingsTheme.background.setFill()
        bounds.fill()
        if sidebar {
            SettingsTheme.sidebar.setFill()
            NSRect(x:0,y:0,width:Self.railWidth,height:bounds.height).fill()
            SettingsTheme.border.setFill()
            NSRect(x:Self.railWidth-1,y:0,width:1,height:bounds.height).fill()
        }
        SettingsTheme.glass.wordmark(at:NSPoint(x:28,y:28),suffix:sidebar ? "" : " 设置")
    }
}

// MARK: - 通用 UI 组件

// A device-specific value can be editable remotely. The marker describes
// which computer a change affects, not how the preference is transported.
private enum DeviceSetting {
    case perDevice, local

    static let legend = "按设备单独设置"
    static let explanation = "带电脑图标的项目按设备单独设置。加入同一配置后，其他通用设置可同步。"
    var help: String {
        switch self {
        case .perDevice: return "每台电脑分别设置。也可以在「设备与同步」中选择要调整的电脑。"
        case .local: return "每台电脑分别设置，需在对应的电脑上操作。"
        }
    }

    static func marker(help:String) -> NSImageView {
        let icon = NSImageView(frame:NSRect(x:0,y:0,width:14,height:14))
        icon.image = NSImage(systemSymbolName:"desktopcomputer",accessibilityDescription:nil)
        icon.contentTintColor = SettingsTheme.accent
        icon.imageScaling = .scaleProportionallyUpOrDown
        icon.toolTip = help
        icon.setAccessibilityElement(false) // The adjacent label also explains the scope.
        icon.identifier = NSUserInterfaceItemIdentifier("deviceScope")
        return icon
    }
}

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
        layer?.borderWidth = SettingsTheme.increaseContrast ? 1 : 0.5
        layer?.backgroundColor = SettingsTheme.card.cgColor
        layer?.borderColor = SettingsTheme.border.cgColor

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
    }

    required init?(coder: NSCoder) { fatalError() }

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
    var onEnd: (() -> Void)?
    private var original: String?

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

    func control(_ control: NSControl, textShouldBeginEditing fieldEditor: NSText) -> Bool {
        original = stringValue
        return true
    }

    func controlTextDidBeginEditing(_ obj: Notification) {
        if original == nil { original = stringValue }
    }

    func control(_ control:NSControl, textView:NSTextView, doCommandBy commandSelector:Selector) -> Bool {
        guard commandSelector == #selector(NSResponder.cancelOperation(_:)) else { return false }
        let restore = original
        original = nil
        abortEditing()
        if let restore { stringValue = restore }
        window?.makeFirstResponder(nil)
        onEnd?()
        return true
    }

    func controlTextDidEndEditing(_ obj: Notification) {
        let previous = original
        original = nil
        if let previous, previous != stringValue { onCommit?(stringValue) }
        onEnd?()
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

extension InputSource {
    // Disambiguation belongs only in the picker. Never store it in the name
    // or transmit it to the other machine as part of a user edit.
    static func pickerTitles(_ inputs:[InputSource], allowAuto:Bool = false) -> [String] {
        let roman = ["Ⅰ","Ⅱ","Ⅲ","Ⅳ","Ⅴ","Ⅵ","Ⅶ","Ⅷ","Ⅸ"]
        let keys = inputs.map { $0.title.lowercased() }
        return inputs.indices.map { i in
            let matches = keys.indices.filter { keys[$0] == keys[i] }
            let title = inputs[i].title
            guard matches.count > 1 || (allowAuto && title == "自动识别") else { return title }
            let n = matches.prefix { $0 < i }.count
            let suffix = n < roman.count ? roman[n] : String(n + 1)
            return "\(title) · \(suffix)"
        }
    }
}

final class ClosurePopUp: NSPopUpButton {
    var onSelect: ((Int) -> Void)?

    init(items: [String], selected: Int) {
        super.init(frame: .zero, pullsDown: false)
        font = NSFont.systemFont(ofSize: 12.5)
        controlSize = .regular
        addItems(withTitles:items)
        menu?.appearance = SettingsTheme.appearance
        // A repeated custom title must never shift the hardware indexes.
        if numberOfItems != items.count {
            removeAllItems()
            for title in items { menu?.addItem(withTitle:title,action:nil,keyEquivalent:"") }
        }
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
    var inputCount = 4
    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        let g = SettingsTheme.glass
        let layout = modules.geometry(available:1920,inputCount:inputCount)
        let count = layout.count + max(0,Int32(MI_HUB_MIN_UNITS)-layout.units)
        let extent = CGFloat(mi_hub_x(layout,count,0))-HubRail.leading
        let scale = (bounds.width-18)/extent
        g.flat(bounds,15,SettingsTheme.sidebar)
        for i in 0..<count {
            let item = HubModule(rawValue: mi_hub_id(layout.order,i))
            let x = CGFloat(mi_hub_x(layout,i,0))-HubRail.leading
            let width = CGFloat(mi_hub_width(layout,i))
            let area = NSRect(x:9+x*scale,y:7,width:scale*width,height:bounds.height-14)
            if i > 0 {
                g.color(0xffffff,0.14).setFill()
                NSRect(x:area.minX,y:14,width:1,height:bounds.height-28).fill()
            }
            if item == .voice {
                HubVoiceGlyph.draw(at:CGPoint(x:area.midX,y:area.midY),scale:HubVoiceGlyph.editorScale,level:1,ink:SettingsTheme.accent)
                continue
            }
            let compact = area.width < 38
            g.symbol(item?.symbol ?? "plus", NSRect(x:area.midX-9,y:compact ? area.midY-9 : 11,width:18,height:18),SettingsTheme.accent)
            if compact { continue }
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
    private let widthChoice = NSSegmentedControl(labels: ["1 倍","2 倍","3 倍"],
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

    init(_ modules: HubModules, inputCount: Int = 4) {
        draft = modules
        let height = 196 + CGFloat(HubModule.allCases.count)*48
        panel = NSPanel(contentRect: NSRect(x:0,y:0,width:468,height:height),
                        styleMask:[.titled,.closable],backing:.buffered,defer:false)
        super.init()
        SettingsTheme.apply(to:panel)
        panel.title = "模块布局"
        preview.inputCount = inputCount
        panel.isReleasedWhenClosed = false
        panel.delegate = self
        guard let content = panel.contentView else { return }
        preview.frame = NSRect(x:18,y:height-82,width:432,height:64)
        content.addSubview(preview)
        let background = NSBox(frame: NSRect(x:18,y:92,width:432,height:height-188))
        background.boxType = .custom
        background.cornerRadius = 12
        background.borderWidth = 0
        background.fillColor = SettingsTheme.card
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
            if module == .voice {
                symbol.image = HubVoiceGlyph.template
                symbol.imageScaling = .scaleNone
            } else if let name = module.symbol {
                symbol.image = NSImage(systemSymbolName:name,accessibilityDescription:nil)
            }
            view.addSubview(symbol)
            let title = NSTextField(labelWithString:module.label)
            title.frame = NSRect(x:43,y:13,width:78,height:21)
            view.addSubview(title)
            if module == .voice {
                let help = "语音播报模块的位置和显示状态只保存在本机。"
                let icon = DeviceSetting.marker(help:help)
                icon.setFrameOrigin(NSPoint(x:title.frame.minX + title.intrinsicContentSize.width + 5,y:17))
                view.addSubview(icon)
                title.toolTip = help
                title.setAccessibilityHelp(help)
            }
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
        let available = panel.screen.map { HubAnchor($0).configured(draft,inputCount:preview.inputCount).layout }
            ?? draft.geometry(available:1920,inputCount:preview.inputCount)
        let guide = available.maxScroll > 0 ? "滚动鼠标或轻扫触控板，查看其余模块。" : "上下移动可调整顺序。隐藏模块会保留功能设置。"
        hint.stringValue = "\(available.count) 个模块     " + guide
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
            row.symbol.contentTintColor = enabled ? SettingsTheme.accent : .secondaryLabelColor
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

// MARK: - 键鼠切换按键

/// Only the active recorder receives events. Nothing is saved until confirmation.
private final class HandoffRecorder: NSObject, NSWindowDelegate {
    private let panel = NSPanel(contentRect:NSRect(x:0,y:0,width:386,height:150),
                                styleMask:[.titled,.closable],backing:.buffered,defer:false)
    private let readout = NSTextField(labelWithString:"请按下按键…")
    private let hint = NSTextField(labelWithString:"")
    private let save = NSButton(title:"保存",target:nil,action:nil)
    private let direct: Bool
    private var candidate: HandoffBinding?
    private var held: NSEvent.ModifierFlags = []
    private var hasMainKey = false

    init(direct:Bool) {
        self.direct = direct
        super.init()
        SettingsTheme.apply(to:panel)
        panel.title = direct ? "录制切换快捷键" : "录制触边按键"
        panel.isReleasedWhenClosed = false
        panel.delegate = self
        guard let content = panel.contentView else { return }
        readout.frame = NSRect(x:16,y:96,width:354,height:30)
        readout.alignment = .center
        readout.font = .systemFont(ofSize:20,weight:.medium)
        readout.textColor = .secondaryLabelColor
        content.addSubview(readout)
        hint.frame = NSRect(x:16,y:65,width:354,height:20)
        hint.alignment = .center
        hint.font = .systemFont(ofSize:12)
        hint.textColor = .secondaryLabelColor
        hint.stringValue = direct ? "按下组合键、功能键，或点按鼠标中键、侧键。"
                                  : "按下单键或组合键，也可点按鼠标中键、侧键。"
        content.addSubview(hint)
        func add(_ button:NSButton, x:CGFloat, width:CGFloat, action:Selector) {
            button.frame = NSRect(x:x,y:14,width:width,height:32)
            button.bezelStyle = .rounded
            button.target = self
            button.action = action
            content.addSubview(button)
        }
        add(NSButton(title:"恢复默认",target:nil,action:nil),x:12,width:90,action:#selector(reset))
        add(NSButton(title:"鼠标中键",target:nil,action:nil),x:103,width:90,action:#selector(useMiddle))
        add(NSButton(title:"取消",target:nil,action:nil),x:204,width:84,action:#selector(cancel))
        add(save,x:290,width:84,action:#selector(accept))
        save.isEnabled = false
        save.keyEquivalent = "\r"
    }

    private func preview(_ binding:HandoffBinding) {
        let valid = direct ? binding.validDirect : binding.validChord
        candidate = valid ? binding : nil
        save.isEnabled = valid
        readout.stringValue = binding.label
        readout.textColor = .labelColor
        if valid {
            hint.stringValue = "按回车保存，按 Esc 取消，或继续录制。"
        } else if direct && binding.key == nil {
            hint.stringValue = "继续按下主键，或点按鼠标中键、侧键。"
        } else {
            hint.stringValue = direct && binding.validChord
                ? "请搭配 ⌃、⌥ 或 ⌘，也可使用功能键或鼠标侧键。" : "无法使用此按键，请换一个。"
        }
    }

    private func capture(_ event:NSEvent) -> NSEvent? {
        guard NSApp.modalWindow === panel, panel.isKeyWindow else { return event }
        let modifiers = event.modifierFlags.intersection(HandoffBinding.supported)
        switch event.type {
        case .flagsChanged:
            // On release, keep the entire combination, including modifier-only chords.
            if !hasMainKey && !modifiers.subtracting(held).isEmpty {
                preview(HandoffBinding(modifiers:modifiers))
            }
            held = modifiers
            if held.isEmpty { hasMainKey = false }
        case .keyDown:
            guard !event.isARepeat else { return nil }
            if event.keyCode == UInt16(kVK_Escape) { cancel(); return nil }
            if event.keyCode == UInt16(kVK_Return) && modifiers.isEmpty && save.isEnabled {
                accept()
                return nil
            }
            hasMainKey = !modifiers.isEmpty
            preview(HandoffBinding(key:event.keyCode,modifiers:modifiers))
        case .otherMouseDown:
            guard event.window === panel, (2...31).contains(event.buttonNumber) else { return event }
            hasMainKey = !modifiers.isEmpty
            preview(HandoffBinding(button:event.buttonNumber,modifiers:modifiers))
        default: break
        }
        return nil
    }

    @objc private func reset() { preview(direct ? .defaultDirect : .defaultChord) }
    @objc private func useMiddle() { preview(HandoffBinding(button:2)) }
    @objc private func cancel() { NSApp.stopModal(withCode:.cancel) }
    @objc private func accept() { NSApp.stopModal(withCode:.OK) }
    func windowShouldClose(_ sender:NSWindow) -> Bool { cancel(); return false }
    func run() -> HandoffBinding? {
        panel.center()
        let monitor = NSEvent.addLocalMonitorForEvents(
            matching:[.keyDown,.keyUp,.flagsChanged,.otherMouseDown,.otherMouseUp]
        ) { [weak self] event in
            guard let self else { return event }
            return self.capture(event)
        }
        defer {
            if let monitor { NSEvent.removeMonitor(monitor) }
            panel.orderOut(nil)
        }
        return NSApp.runModal(for:panel) == .OK ? candidate : nil
    }
}

// MARK: - 设备与屏幕

// The map uses top-left coordinates on both platforms. Individual displays
// retain their OS positions, so only a complete computer can move.
struct DeskComputer {
    let slot: Int32
    let name: String
    let local: Bool
    let online: Bool
    let rect: NSRect
    let screens: [NSRect]
    let channels: HandoffChannels
    var letter: String { ["A","B","C"][Int(slot)] }
    var short: String { local ? letter + " · 本机" : letter }
    var label: String { local ? "本机" : name.isEmpty ? short : name }
    let member: Bool
    var sharing = true

    var tint: NSColor {
        let colors = [SettingsTheme.accent,SettingsTheme.glass.color(0x76e4c5),SettingsTheme.glass.color(0xcab2ff)]
        return colors[Int(slot)]
    }
    func caption(_ index:Int, in frame:NSRect) -> (name:String?,detail:String) {
        let code = screens.count > 1 ? letter + String(index+1) : letter
        guard frame.width >= 58, frame.height >= 40 else { return (nil,code) }
        if !member && !local && sharing { return ("电脑 " + letter,"待加入") }
        let offline = sharing && member && !local && !online
        return (label,offline && frame.width >= 66 ? code + " · 离线" : code)
    }

    static func desktopRect(_ value:MIDeskRect) -> NSRect {
        NSRect(x:CGFloat(value.x),y:CGFloat(value.y),width:CGFloat(value.w),height:CGFloat(value.h))
    }

    static func preview(_ slot:Int32,_ x:Int32,_ y:Int32) -> [NSRect]? {
        var boxes = [MIDeskRect](repeating:MIDeskRect(),count:3)
        let n = mi_desk_preview_layout(slot,x,y,&boxes,3)
        guard n > 0 else { return nil }
        return boxes.prefix(Int(n)).map(desktopRect)
    }

    static func read() -> [DeskComputer] {
        #if HUB_PREVIEW
        return [
            DeskComputer(slot:0,name:"工作室",local:false,online:true,
                rect:NSRect(x:0,y:0,width:4480,height:1080),
                screens:[NSRect(x:0,y:0,width:1920,height:1080),NSRect(x:1920,y:0,width:2560,height:1080)],
                channels:HandoffChannels(mouse:2,keyboard:1),member:true),
            DeskComputer(slot:1,name:"MacBook",local:true,online:true,
                rect:NSRect(x:4480,y:0,width:1728,height:1117),
                screens:[NSRect(x:0,y:0,width:1728,height:1117)],channels:HandoffChannels(mouse:1,keyboard:2),member:true),
            DeskComputer(slot:2,name:"书房",local:false,online:false,
                rect:NSRect(x:4480,y:1117,width:1920,height:1080),
                screens:[NSRect(x:0,y:0,width:1920,height:1080)],channels:HandoffChannels(mouse:3,keyboard:3),member:true)
        ]
        #else
        let own = mi_desk_self()
        let role = mi_desk_role(), count = mi_desk_count()
        let sharing = role == Int32(MI_DESK_HOST) || role == Int32(MI_DESK_FOLLOW)
        return (0..<count).map { slot in
            let desktop = desktopRect(mi_desk_bounds(slot))
            let screens = (0..<mi_desk_screen_count(slot)).map { desktopRect(mi_desk_screen(slot,$0)) }
            let name = !sharing && slot != own && count == 2 ? "对端" : (String(validatingUTF8:mi_desk_name(slot)) ?? "")
            return DeskComputer(slot:slot,name:name,local:slot == own,online:mi_desk_online(slot) != 0,
                rect:desktop,screens:screens,channels:HandoffChannels(
                    mouse:mi_desk_channel(slot,Int32(MI_DESK_MOUSE)),
                    keyboard:mi_desk_channel(slot,Int32(MI_DESK_KEYBOARD))),member:mi_desk_member(slot) != 0,sharing:sharing)
        }
        #endif
    }
}

final class DeskMapView: NSView {
    let computers: [DeskComputer]
    var move: ((Int32,Int32,Int32) -> Void)? {
        didSet { updateHelp() }
    }
    var preview = DeskComputer.preview
    var ended: (() -> Void)?
    var selection: Int32? { didSet { needsDisplay = true } }
    private var origin: NSPoint?
    private var drop: (x:Int32,y:Int32,boxes:[NSRect])?
    var dragging: Bool { origin != nil }
    override var acceptsFirstResponder: Bool { move != nil }
    override var isFlipped: Bool { true }
    private func scale(for desktop:NSRect) -> CGFloat {
        min((bounds.width-48)/max(1,desktop.width),(bounds.height-32)/max(1,desktop.height))
    }

    init(_ computers:[DeskComputer]) {
        self.computers = computers
        super.init(frame:.zero)
        heightAnchor.constraint(equalToConstant:202).isActive = true
        setAccessibilityElement(true)
        setAccessibilityRole(.group)
        updateHelp()
    }
    private func updateHelp() {
        let keys = computers.map { $0.letter }.joined(separator:"、")
        let names = computers.map { device -> String in
            if device.local { return device.short }
            if !device.sharing { return device.letter + " " + device.label }
            if !device.member { return device.letter + " 待加入" }
            let status = device.online ? "在线" : "离线"
            return "\(device.letter) \(device.label)（\(status)）"
        }.joined(separator:"，")
        let help = move == nil ? "等待主设备同步屏幕" : "按 \(keys) 选择电脑，方向键移动，Esc 取消拖动。"
        setAccessibilityLabel("屏幕排列。\(names)。\(help)")
        toolTip = "\(names)\n\(help)"
    }
    required init?(coder:NSCoder) { fatalError() }

    func frame(for computer:DeskComputer,screen:NSRect) -> NSRect {
        // Moving the middle computer can reconnect its neighbour too. Show
        // the entire proposed layout, including placements outside the old bounds.
        let boxes = drop?.boxes ?? computers.map { $0.rect }
        let desktop = boxes.reduce(NSRect.null) { $0.union($1) }
        let box = boxes[Int(computer.slot)]
        let zoom = scale(for:desktop)
        return NSRect(x:bounds.midX+(box.minX+screen.minX-desktop.midX)*zoom,
                      y:bounds.midY+(box.minY+screen.minY-desktop.midY)*zoom,
                      width:screen.width*zoom,height:screen.height*zoom)
    }
    private func monitors(_ computer:DeskComputer) -> [NSRect] {
        let screens = computer.screens.isEmpty ? [NSRect(origin:.zero,size:computer.rect.size)] : computer.screens
        return screens.map { frame(for:computer,screen:$0) }
    }
    override func draw(_ dirtyRect:NSRect) {
        let g = SettingsTheme.glass
        let area = bounds.insetBy(dx:12,dy:4)
        g.flat(area,9,g.ink.withAlphaComponent(0.035))
        NSGraphicsContext.saveGraphicsState()
        defer { NSGraphicsContext.restoreGraphicsState() }
        NSBezierPath(roundedRect:area,xRadius:9,yRadius:9).addClip()
        for computer in computers.sorted(by:{ $0.slot != selection && $1.slot == selection }) {
            let frames = monitors(computer)
            let selected = selection == computer.slot
            let tint = computer.tint
            // Keep the small identifiers readable over their own tinted fills.
            let detail = tint.blended(withFraction:0.10,of:g.ink) ?? tint
            let live = !computer.sharing || computer.local || computer.online
            for (index,frame) in frames.enumerated() where frame.width > 4 && frame.height > 4 {
                let box = frame.insetBy(dx:2,dy:2)
                let radius = min(7,min(box.width,box.height)/3)
                let stroke = selected ? tint : tint.withAlphaComponent(live ? 0.54 : 0.30)
                let fill = tint.withAlphaComponent(selected ? 0.19 : live ? 0.11 : 0.045)
                if selected && drop != nil && radius > 1 {
                    g.floatingSurface(box,radius:radius,fill:fill,edge:stroke)
                } else {
                    g.flat(box,radius,fill,stroke)
                }
                guard frame.width > 20, frame.height > 16 else { continue }
                let style = NSMutableParagraphStyle()
                style.alignment = .center
                style.lineBreakMode = .byTruncatingTail
                let caption = computer.caption(index,in:frame)
                func line(_ text:String,_ font:NSFont,_ color:NSColor,at y:CGFloat) {
                    let attrs:[NSAttributedString.Key:Any] = [
                        .font:font, .foregroundColor:color, .paragraphStyle:style]
                    let h = ceil((text as NSString).size(withAttributes:attrs).height)
                    (text as NSString).draw(in:NSRect(x:frame.minX+4,y:y-h/2,width:frame.width-8,height:h+1),
                                            withAttributes:attrs)
                }
                if let name = caption.name {
                    line(name,.systemFont(ofSize:12.5,weight:.semibold),live || selected ? g.ink : g.sub,at:frame.midY-7.5)
                    line(caption.detail,.systemFont(ofSize:10.5,weight:.medium),detail,at:frame.midY+8)
                } else {
                    line(caption.detail,.systemFont(ofSize:frame.width < 35 ? 10 : 11.5,weight:.semibold),
                         detail,at:frame.midY)
                }
            }
        }
    }
    override func resetCursorRects() {
        guard move != nil else { return }
        for computer in computers {
            for screen in monitors(computer) { addCursorRect(screen,cursor:.openHand) }
        }
    }
    override func mouseDown(with event:NSEvent) {
        guard move != nil else { return }
        let p = convert(event.locationInWindow,from:nil)
        guard let device = computers.first(where:{ monitors($0).contains(where:{ $0.contains(p) }) }) else { return }
        window?.makeFirstResponder(self)
        origin = p
        selection = device.slot
    }
    override func mouseDragged(with event:NSEvent) {
        guard let origin, let computer = computers.first(where:{ $0.slot == selection }) else { return }
        let p = convert(event.locationInWindow,from:nil)
        let dx = p.x-origin.x, dy = p.y-origin.y
        // Keep pointer distance in the original scale, even if the preview refits.
        let zoom = scale(for:computers.reduce(NSRect.null) { $0.union($1.rect) })
        NSCursor.closedHand.set()
        needsDisplay = true
        guard hypot(dx,dy) > 3, zoom > 0,
              let target = position(computer,dx/zoom,dy/zoom),
              let boxes = preview(computer.slot,target.x,target.y), boxes.count == computers.count else {
            drop = nil
            return
        }
        drop = (target.x,target.y,boxes)
    }
    private func finishDrag(commit:Bool) {
        let target = drop
        origin = nil
        drop = nil
        needsDisplay = true
        NSCursor.arrow.set()
        window?.invalidateCursorRects(for:self)
        if commit, let slot = selection, let target { move?(slot,target.x,target.y) }
        ended?()
    }
    override func mouseUp(with event:NSEvent) {
        if dragging { finishDrag(commit:true) }
    }
    override func keyDown(with event:NSEvent) {
        guard move != nil else { return }
        if event.keyCode == 53 {
            selection = nil
            if dragging { finishDrag(commit:false) }
            return
        }
        guard !dragging else { return }
        let key = event.charactersIgnoringModifiers?.uppercased() ?? ""
        if let choice = computers.first(where:{ key == $0.letter || key == String($0.slot+1) }) {
            selection = choice.slot
            needsDisplay = true
            return
        }
        guard let computer = computers.first(where:{ $0.slot == selection }) else { super.keyDown(with:event); return }
        let step = event.modifierFlags.contains(.shift) ? CGFloat(64) : max(computer.rect.width,computer.rect.height)
        switch event.keyCode {
        case 123: submit(computer,-step,0)
        case 124: submit(computer,step,0)
        case 125: submit(computer,0,step)
        case 126: submit(computer,0,-step)
        default: super.keyDown(with:event)
        }
    }
    private func position(_ computer:DeskComputer,_ x:CGFloat,_ y:CGFloat) -> (x:Int32,y:Int32)? {
        let left = computer.rect.minX+x, top = computer.rect.minY+y
        guard abs(left) <= 1_000_000 && abs(top) <= 1_000_000 else { return nil }
        return (Int32(left.rounded()),Int32(top.rounded()))
    }
    private func submit(_ computer:DeskComputer,_ x:CGFloat,_ y:CGFloat) {
        guard let target = position(computer,x,y) else { return }
        move?(computer.slot,target.x,target.y)
    }
}

// MARK: - 设置窗口

// A preference may belong to the currently selected computer even when
// that computer runs a different OS. Hold each value and its edit token
// together for the lifetime of the visible control (including open menus).
private struct DeviceOption {
    let field: Int32
    let value: Int32
    let token: UInt64
}
private struct DevicePage {
    let device: DeskComputer
    let os: Int32
    let pending: Bool
    let screens: Int
    let ports: [Int32]
    let settings: [DeviceOption]

    init(_ device:DeskComputer) {
        self.device = device
        let slot = device.slot
        #if HUB_PREVIEW
        let mac = device.local
        os = mac ? 2 : 1
        pending = !device.online
        screens = device.screens.count
        ports = HubPort.deviceCodes([
            InputSource(code:0x10,title:"DisplayPort"), InputSource(code:0x11,title:"HDMI 1"),
            InputSource(code:0x12,title:"HDMI 2"), InputSource(code:0x0f,title:"USB-C")],monitorKey:"LHC907D")
        let samples: [Int32:Int32] = [
            Int32(MI_DEVICE_HANDOFF):1, Int32(MI_DEVICE_EDGE):3, Int32(MI_DEVICE_CHORD_EDGE):0,
            Int32(MI_DEVICE_HOVER):mac ? 2 : 0, Int32(MI_DEVICE_HUB_SCREENS):0,
            Int32(MI_DEVICE_HANDOFF_SCREENS):1, Int32(MI_DEVICE_MENU):1,
            Int32(MI_DEVICE_SWAP):1, Int32(MI_DEVICE_HDR):1, Int32(MI_DEVICE_MIRROR):0,
            Int32(MI_DEVICE_PORT):mac ? 0x0f : 0x10, Int32(MI_DEVICE_STARTUP):1,
            Int32(MI_DEVICE_LINK):1, Int32(MI_DEVICE_SHELF):2
        ]
        settings = (0..<Int32(MI_DEVICE_FIELDS)).map {
            DeviceOption(field:$0,value:samples[$0] ?? -1,token:0x100 + UInt64(slot))
        }
        #else
        os = mi_device_os(slot)
        pending = mi_device_pending(slot) != 0
        screens = Int(mi_device_screen_count(slot))
        ports = (0..<16).map { mi_device_port_code(slot,Int32($0)) }.filter { $0 > 0 }
        settings = (0..<Int32(MI_DEVICE_FIELDS)).map { field in
            let token = mi_device_token(slot,field)
            let value = mi_device_get(slot,field)
            return DeviceOption(field:field,value:value,
                                token:token == mi_device_token(slot,field) ? token : 0)
        }
        #endif
    }
    subscript(_ field:Int32) -> DeviceOption { settings[Int(field)] }

    var state: String {
        if os == 0 { return "请更新这台设备的 OrbitHub" }
        if device.local { return pending ? "等待应用更改" : "更改仅作用于本机" }
        if !device.online { return pending ? "离线 · 重连后生效" : "离线 · 显示上次设置" }
        return pending ? "等待设备确认" : "已同步"
    }
    var portChoices: [(Int32,String)] {
        var choices:[(Int32,String)] = [(0,"自动识别")]
        for packed in ports {
            let code = packed & 255
            let family = (packed >> 8) & 255
            let ordinal = (packed >> 16) & 255
            let label: String
            switch family {
            case 1: label = "DisplayPort"
            case 2: label = "HDMI"
            case 3: label = "USB-C"
            default: label = String(format:"0x%02X",Int(code))
            }
            choices.append((code, ordinal == 0 ? label : "\(label) \(ordinal)"))
        }
        return choices
    }
}

private struct DeviceEdit {
    let slot: Int32
    let option: DeviceOption
    let value: Int32
}

final class SettingsWindowController: NSObject, NSWindowDelegate {

    weak var hub: DesktopHub?
    var displayCount: () -> Int = { 0 }
    var displayKey: (Int) -> String = { _ in "" }
    var inputList: (String) -> [InputSource] = { Config.inputs(for:$0) }
    private var editingPort: [String:UInt16] = [:]
    private var needsDisplayReload = false
    var onChanged: () -> Void = {}
    var onToggleMirrorNow: (() -> Void)?
    var onAbout: () -> Void = {}

    private var window: NSWindow?
    private var tabControl: SettingsTabs?
    private weak var pageTitle: NSTextField?
    private weak var deviceTitle: NSTextField?
    private weak var localStatus: NSTextField?
    private weak var syncState: NSTextField?
    private weak var forgetPeer: NSButton?
    private var contentHolder: NSView?
    private var selectedTab = SettingsSection.link
    private var deviceSlot: Int32?
    #if HUB_PREVIEW
    private(set) var previewDeviceEdit: (Int32,Int32,Int32,UInt64)?
    #endif

    // 动态刷新引用
    private var peerDot: StatusDotView?
    private var peerLabel: NSTextField?
    private var peerDetailLabel: NSTextField?
    private var clipboardToggles: [ClipboardKind: ClosureToggle] = [:]
    private weak var clipboardStatus: NSTextField?
    private weak var clipboardScope: NSTextField?
    private weak var collapseControl: ClosureToggle?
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
    private var updateCurrentUntil: TimeInterval = 0

    private func refreshUpdateButton() {
        let current = ProcessInfo.processInfo.systemUptime < updateCurrentUntil
        updateButton?.title = updateProgress ?? (current ? "已是最新版本" : "检查更新")
        updateButton?.toolTip = current ? "再次检查更新" : nil
        updateButton?.isEnabled = updateProgress == nil
    }

    func reloadForExternalSync() {
        guard window != nil else { return }
        guard selectedTab == .display else { refreshDynamicLabels(); return }
        needsDisplayReload = true
        finishDisplayEdit()
    }

    // Coalesce topology and remote-name updates. Never remove a live field
    // editor from under the user's cursor, including during IME composition.
    private func finishDisplayEdit() {
        guard needsDisplayReload else { return }
        DispatchQueue.main.async { [weak self] in
            guard let self, let window = self.window, self.selectedTab == .display,
                  self.needsDisplayReload else { return }
            if let editor = window.firstResponder as? NSTextView, editor.isFieldEditor { return }
            self.switchTab(.display)
        }
    }

    private func invalidDisplayEdit(_ message:String = "显示器或端口已变化，请重新选择。") {
        reloadForExternalSync()
        guard let window, window.attachedSheet == nil else { return }
        let alert = SettingsTheme.alert()
        alert.messageText = "未保存更改"
        alert.informativeText = message
        alert.addButton(withTitle:"好")
        alert.beginSheetModal(for:window) { [weak self] _ in self?.finishDisplayEdit() }
    }

    func show(section:SettingsSection? = nil) {
        if let w = window {
            if let section { deviceSlot = nil; switchTab(section) }
            refreshDynamicLabels()
            NSApp.activate(ignoringOtherApps: true)
            w.makeKeyAndOrderFront(nil)
            return
        }

        deviceSlot = nil
        if let section { selectedTab = section }
        let available = NSScreen.main?.visibleFrame.size ?? NSSize(width:1024,height:760)
        let height = min(700, max(400, available.height - 60))
        // Keep the available form width unchanged. Compact displays retain
        // the single-row picker rather than crushing the input-source fields.
        let wideWidth = CGFloat(570) + SettingsBackdrop.railWidth
        let sidebar = available.width >= wideWidth+32
        let width = sidebar ? wideWidth : min(570,max(480,available.width-24))
        let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: width, height: height),
                         styleMask: [.titled, .closable],
                         backing: .buffered,
                         defer: false)
        SettingsTheme.apply(to:w)
        w.title = "OrbitHub 设置"
        w.titlebarAppearsTransparent = true
        w.titleVisibility = .hidden
        w.isReleasedWhenClosed = false
        w.delegate = self
        w.contentView = buildRoot(sidebar:sidebar)
        w.center()
        window = w
        switchTab(selectedTab)
        updateSyncState()
        NSApp.activate(ignoringOtherApps: true)
        w.makeKeyAndOrderFront(nil)
    }

    private func finishActiveField() -> Bool {
        guard selectedTab == .display, let window else { return true }
        guard window.attachedSheet == nil else { return false }
        if let editor = window.firstResponder as? NSTextView, editor.isFieldEditor {
            guard window.makeFirstResponder(nil) else { return false }
        }
        return window.attachedSheet == nil
    }

    func windowShouldClose(_ sender:NSWindow) -> Bool { finishActiveField() }

    func windowWillClose(_ notification: Notification) {
        tabControl?.finishSelectionAnimation()
        window = nil
    }

    func refreshDynamicLabels() {
        if selectedTab == .hub, let hub, pinnedMenu != hub.mustKeepMenu {
            switchTab(.hub)
        }
        updateSyncState()
        updateShelfUI()
        updateMirrorUI()
        updatePeerUI()
        updateClipboardUI()
        verLabel?.stringValue = diagSummaryText()
        diagView?.string = recentLog()
    }

    // MARK: 根布局与自适应导航

    private func buildRoot(sidebar: Bool) -> NSView {
        let root = SettingsBackdrop(frame:.zero)
        root.sidebar = sidebar
        root.autoresizingMask = [.width, .height]

        let seg = SettingsTabs(selected:selectedTab.rawValue,sidebar:sidebar)
        seg.translatesAutoresizingMaskIntoConstraints = false
        seg.onSelect = { [weak self] index in self?.tabChanged(index) }
        tabControl = seg

        let holder = NSView()
        holder.translatesAutoresizingMaskIntoConstraints = false
        holder.wantsLayer = true
        contentHolder = holder
        root.addSubview(seg)
        root.addSubview(holder)
        let title = NSTextField(labelWithString:selectedTab.title)
        title.font = .systemFont(ofSize:sidebar ? 17 : 15,weight:.semibold)
        title.textColor = .labelColor
        title.translatesAutoresizingMaskIntoConstraints = false
        root.addSubview(title)
        pageTitle = title
        // Keep the scope legend (or the selected computer) visible while scrolling.
        let marker = DeviceSetting.marker(help:DeviceSetting.explanation)
        marker.translatesAutoresizingMaskIntoConstraints = false
        root.addSubview(marker)
        let target = NSTextField(labelWithString:"")
        target.translatesAutoresizingMaskIntoConstraints = false
        target.font = .systemFont(ofSize:12, weight:.medium)
        target.textColor = .secondaryLabelColor
        target.lineBreakMode = .byTruncatingTail
        target.maximumNumberOfLines = 1
        target.setContentCompressionResistancePriority(.defaultLow,for:.horizontal)
        target.alignment = .right
        root.addSubview(target)
        deviceTitle = target
        NSLayoutConstraint.activate([
            marker.widthAnchor.constraint(equalToConstant:14),
            marker.heightAnchor.constraint(equalToConstant:14),
            marker.centerYAnchor.constraint(equalTo:target.centerYAnchor),
            marker.trailingAnchor.constraint(equalTo:target.leadingAnchor,constant:-5),
            target.centerYAnchor.constraint(equalTo:title.centerYAnchor),
            target.trailingAnchor.constraint(equalTo:sidebar ? root.trailingAnchor : title.leadingAnchor,
                                             constant:sidebar ? -24 : -16),
            marker.leadingAnchor.constraint(greaterThanOrEqualTo:sidebar ? title.trailingAnchor : root.leadingAnchor,
                                            constant:sidebar ? 20 : 160)
        ])
        if sidebar {
            #if HUB_PREVIEW
            let machine = "MacBook"
            #else
            let machine = ProcessInfo.processInfo.hostName
            #endif
            let name = NSTextField(labelWithString:machine)
            name.setContentCompressionResistancePriority(.defaultLow,for:.horizontal)
            name.font = .systemFont(ofSize:12,weight:.medium)
            name.lineBreakMode = .byTruncatingTail
            name.toolTip = machine
            let state = NSTextField(labelWithString:"本机")
            state.font = .systemFont(ofSize:11)
            state.textColor = .secondaryLabelColor
            localStatus = state
            for field in [name,state] {
                field.translatesAutoresizingMaskIntoConstraints = false
                root.addSubview(field)
            }
            NSLayoutConstraint.activate([
                name.leadingAnchor.constraint(equalTo:root.leadingAnchor,constant:22),
                name.bottomAnchor.constraint(equalTo:state.topAnchor,constant:-3),
                name.widthAnchor.constraint(equalToConstant:SettingsBackdrop.railWidth-40),
                state.leadingAnchor.constraint(equalTo:name.leadingAnchor),
                state.bottomAnchor.constraint(equalTo:root.bottomAnchor,constant:-22),
                seg.leadingAnchor.constraint(equalTo:root.leadingAnchor,constant:11),
                seg.topAnchor.constraint(equalTo:root.topAnchor,constant:54),
                seg.widthAnchor.constraint(equalToConstant:SettingsBackdrop.railWidth-22),
                seg.heightAnchor.constraint(equalToConstant:SettingsTabs.sidebarHeight),
                holder.leadingAnchor.constraint(equalTo:root.leadingAnchor,constant:SettingsBackdrop.railWidth),
                holder.topAnchor.constraint(equalTo:root.topAnchor,constant:43),
                title.leadingAnchor.constraint(equalTo:holder.leadingAnchor,constant:23),
                title.centerYAnchor.constraint(equalTo:root.topAnchor,constant:28)
            ])
        } else {
            NSLayoutConstraint.activate([
                title.trailingAnchor.constraint(equalTo:root.trailingAnchor,constant:-22),
                title.centerYAnchor.constraint(equalTo:root.topAnchor,constant:28),
                seg.heightAnchor.constraint(equalToConstant:52),
                seg.topAnchor.constraint(equalTo:root.topAnchor,constant:56),
                seg.leadingAnchor.constraint(equalTo:root.leadingAnchor,constant:22),
                seg.trailingAnchor.constraint(equalTo:root.trailingAnchor,constant:-22),
                holder.topAnchor.constraint(equalTo:seg.bottomAnchor,constant:4),
                holder.leadingAnchor.constraint(equalTo:root.leadingAnchor)
            ])
        }
        NSLayoutConstraint.activate([
            holder.trailingAnchor.constraint(equalTo: root.trailingAnchor),
            holder.bottomAnchor.constraint(equalTo: root.bottomAnchor)
        ])
        return root
    }

    private func tabChanged(_ raw: Int) {
        guard let index = SettingsSection(rawValue: raw) else { return }
        deviceSlot = nil
        if index != selectedTab && !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            let fade = CATransition()
            fade.type = .fade
            fade.duration = 0.13
            contentHolder?.layer?.add(fade, forKey: "tab")
        }
        switchTab(index)
    }

    private func switchTab(_ index: SettingsSection) {
        guard finishActiveField() else {
            tabControl?.select(selectedTab.rawValue,animate:false)
            return
        }
        let previousScroll = contentHolder?.subviews.first as? NSScrollView
        let offset = selectedTab == index ? previousScroll?.contentView.bounds.origin.y ?? 0 : 0
        selectedTab = index
        needsDisplayReload = false
        #if HUB_PREVIEW
        tabControl?.select(index.rawValue,animate:false)
        #else
        tabControl?.select(index.rawValue)
        #endif
        pageTitle?.stringValue = index.title
        deviceTitle?.stringValue = DeviceSetting.legend
        deviceTitle?.toolTip = DeviceSetting.explanation
        deviceTitle?.setAccessibilityHelp(DeviceSetting.explanation)
        guard let holder = contentHolder else { return }
        holder.subviews.forEach { $0.removeFromSuperview() }

        let page: NSView
        switch index {
        case .handoff: page = buildHandoffTab()
        case .files: page = buildFilesTab()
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

            page.topAnchor.constraint(equalTo: doc.topAnchor, constant: 11),
            page.leadingAnchor.constraint(equalTo: doc.leadingAnchor, constant: 22),
            page.trailingAnchor.constraint(equalTo: doc.trailingAnchor, constant: -22),
            doc.bottomAnchor.constraint(equalTo: page.bottomAnchor, constant: 20)
        ])
        if offset > 0 {
            holder.layoutSubtreeIfNeeded()
            scroll.contentView.scroll(to:NSPoint(x:0,y:min(offset,max(0,doc.frame.height-scroll.contentSize.height))))
            scroll.reflectScrolledClipView(scroll.contentView)
        }
    }

    // MARK: 显示器与输入源

    private func validDisplay(_ index:Int,_ key:String) -> Bool {
        let keys = (0..<max(0,displayCount())).map { displayKey($0) }
        return Store.uniqueIndex(for:key,in:keys) == index
    }

    private func acceptLabel(_ key:String,code:UInt16,title:String,short:String) -> Bool {
        let role = mi_desk_role()
        guard key == Store.shared, role == Int32(MI_DESK_HOST) || role == Int32(MI_DESK_FOLLOW),
              mi_desk_self() >= 0, !Store.peerPin.isEmpty || hub?.shelf.mode == .group else { return true }
        return mi_desk_label_set(key,Int32(code),title,short) != 0
    }

    private func buildDisplayTab() -> NSView {
        let stack = makePageStack()
        let n = max(displayCount(), 0)
        let keys = (0..<n).map { displayKey($0) }
        let selected = n == 1 ? keys[0] : Store.selectedKey
        let editable = Store.uniqueIndex(for:selected,in:keys) != nil
        let inputs = editable ? inputList(selected) : []
        let finished: () -> Void = { [weak self] in self?.finishDisplayEdit() }

        addSectionHeader(stack, "显示器与本机端口")
        let monCard = CardView()
        if n == 0 {
            monCard.addRow(makeInfoRow("当前未检测到外接显示器（切回 Mac 后会自动识别）。"))
        } else {
            for i in 0..<n {
                let key = keys[i]
                guard Store.uniqueIndex(for:key,in:keys) == i else {
                    monCard.addRow(makeInfoRow("显示器 \(i+1) · 型号未知或重复，暂时无法单独设置。"))
                    continue
                }
                let ports = inputList(key)
                let nameField = ClosureField(frame: .zero)
                nameField.stringValue = Store.displayName(i)
                nameField.placeholderString = "显示器 \(i + 1)"
                nameField.translatesAutoresizingMaskIntoConstraints = false
                nameField.widthAnchor.constraint(equalToConstant: 210).isActive = true
                let name = nameField.stringValue
                nameField.onEnd = finished
                nameField.onCommit = { [weak self,weak nameField] v in
                    guard let self else { return }
                    guard self.validDisplay(i,key), name == Store.displayName(i) else {
                        self.invalidDisplayEdit(); return
                    }
                    let trimmed = v.trimmingCharacters(in:.whitespacesAndNewlines)
                    guard trimmed.utf16.count < 64 else {
                        nameField?.stringValue = name
                        self.invalidDisplayEdit("名称过长，请缩短后重试。");return
                    }
                    let title = trimmed.isEmpty ? "显示器 \(i+1)" : trimmed
                    guard self.acceptLabel(key,code:0,title:title,short:"") else {
                        nameField?.stringValue = name
                        self.invalidDisplayEdit("共享名称未保存，请检查同步状态后重试。"); return
                    }
                    Store.setDisplayName(trimmed,i)
                    nameField?.stringValue = Store.displayName(i)
                    if key == Store.shared { Link.sendSyncMon(key:key,name:title) }
                    self.onChanged()
                    self.reloadForExternalSync()
                }
                monCard.addRow(makeSettingRow(title: n > 1 ? "显示器 \(i + 1) 名称" : "显示器名称",
                                              scope:key == Store.shared ? nil : .local,control:nameField))

                let titles = ["自动识别"] + InputSource.pickerTitles(ports,allowAuto:true)
                let manual = Store.selfPort(i)
                let sel = ports.firstIndex(where: { $0.code == manual }).map { $0+1 } ?? 0
                let pop = ClosurePopUp(items:titles,selected:sel)
                pop.translatesAutoresizingMaskIntoConstraints = false
                pop.widthAnchor.constraint(equalToConstant: 210).isActive = true
                pop.onSelect = { [weak self] idx in
                    guard let self else { return }
                    guard self.validDisplay(i,key), (0...ports.count).contains(idx),
                          Store.selfPort(i) == manual,
                          self.inputList(key).map(\.code) == ports.map(\.code) else {
                        self.invalidDisplayEdit(); return
                    }
                    Store.setSelfPort(idx == 0 ? 0 : ports[idx-1].code,i)
                    self.onChanged()
                    self.reloadForExternalSync()
                }
                let detected = Store.effectiveSelfPort(i)
                let detectedHint = manual == 0
                    ? ports.first(where:{ $0.code == detected }).map { "已识别为 \($0.title)" } ?? "等待识别"
                    : "已手动指定"
                monCard.addRow(makeSettingRow(
                    title: n > 1 ? "显示器 \(i + 1) 本机端口" : "本机连接端口",
                    subtitle: detectedHint,
                    scope: key == Store.shared ? .perDevice : .local,
                    control: pop
                ))
            }
        }
        addFullWidth(stack, monCard)

        if !inputs.isEmpty {
            addSectionHeader(stack, "输入源名称")
            let inputCard = CardView()

            let first = inputs.firstIndex(where:{ $0.code == editingPort[selected] }) ?? 0
            let pick = ClosurePopUp(items:InputSource.pickerTitles(inputs),selected:first)
            pick.translatesAutoresizingMaskIntoConstraints = false
            pick.widthAnchor.constraint(equalToConstant: 210).isActive = true

            let nameField = ClosureField(frame: .zero)
            nameField.placeholderString = "如 DisplayPort"
            nameField.stringValue = inputs[first].title
            nameField.translatesAutoresizingMaskIntoConstraints = false
            nameField.widthAnchor.constraint(equalToConstant: 210).isActive = true

            let shortField = ClosureField(frame: .zero)
            shortField.placeholderString = "如 DP"
            shortField.stringValue = inputs[first].short
            shortField.translatesAutoresizingMaskIntoConstraints = false
            shortField.widthAnchor.constraint(equalToConstant: 110).isActive = true
            nameField.onEnd = finished
            shortField.onEnd = finished

            var original = inputs[first]
            pick.onSelect = { [weak self,weak nameField,weak shortField,weak pick] idx in
                guard let self, inputs.indices.contains(idx) else { return }
                guard self.finishActiveField() else {
                    if let previous = inputs.firstIndex(where:{ $0.code == original.code }) {
                        pick?.selectItem(at:previous)
                    }
                    return
                }
                let current = self.inputList(selected)
                guard (n == 1 || selected == Store.selectedKey),
                      let index = Store.uniqueIndex(for:selected,in:keys),self.validDisplay(index,selected),
                      current.map(\.code) == inputs.map(\.code) else {
                    self.invalidDisplayEdit();return
                }
                original = current[idx]
                self.editingPort[selected] = original.code
                nameField?.stringValue = original.title
                shortField?.stringValue = original.short
            }
            let commit: (String) -> Void = { [weak self,weak nameField,weak shortField,weak pick] _ in
                guard let self,let nameField,let shortField else { return }
                let value = nameField.stringValue.trimmingCharacters(in:.whitespacesAndNewlines)
                let abbr = shortField.stringValue.trimmingCharacters(in:.whitespacesAndNewlines)
                let now = self.inputList(selected).first { $0.code == original.code }
                guard (n == 1 || selected == Store.selectedKey),
                      let index = Store.uniqueIndex(for:selected,in:keys), self.validDisplay(index,selected),
                      now?.title == original.title, now?.short == original.short else {
                    nameField.stringValue = original.title
                    shortField.stringValue = original.short
                    self.invalidDisplayEdit();return
                }
                let item = InputSource(code:original.code,title:value,short:abbr.isEmpty ? nil : abbr)
                guard self.acceptLabel(selected,code:item.code,title:item.title,short:item.short),
                      Store.setInput(original.code,title:value,short:abbr,for:selected) else {
                    nameField.stringValue = original.title
                    shortField.stringValue = original.short
                    self.invalidDisplayEdit("请填写名称，避免竖线和换行。全名最多 47 个字符，短名最多 23 个。")
                    return
                }
                original = item
                nameField.stringValue = original.title
                shortField.stringValue = original.short
                for (idx,title) in InputSource.pickerTitles(self.inputList(selected)).enumerated()
                    where idx < (pick?.numberOfItems ?? 0) {
                    pick?.item(at:idx)?.title = title
                }
                if selected == Store.shared {
                    Link.sendSyncInput(code:original.code,title:original.title,short:original.short,key:selected)
                }
                self.onChanged()
                self.reloadForExternalSync()
            }
            nameField.onCommit = commit
            shortField.onCommit = commit

            let scope: DeviceSetting? = selected == Store.shared ? nil : .local
            inputCard.addRow(makeSettingRow(title: "选择端口", control: pick))
            inputCard.addRow(makeSettingRow(title: "完整名称", scope:scope, control: nameField))
            inputCard.addRow(makeSettingRow(title: "简称", subtitle: "用于端口提示", scope:scope, control: shortField))
            addFullWidth(stack, inputCard)
        }

        addSectionHeader(stack, "切换行为")
        let switching = CardView()
        let collapseToggle = ClosureToggle(on: Store.collapseDesktop)
        collapseControl = collapseToggle
        collapseToggle.onToggle = { [weak self] on in
            Store.collapseDesktop = on
            self?.onChanged()
            self?.updateMirrorUI()
        }
        switching.addRow(makeSettingRow(
            title: "切走后自动收拢桌面到内建屏",
            subtitle: "可跨端同步。切回时的布局和 HDR 仍按本机偏好恢复。",
            control: collapseToggle
        ))
        addFullWidth(stack,switching)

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
            mirrorCard.addRow(makeSettingRow(title: "切回 Mac 时", subtitle: "记住本机使用时的屏幕布局。", scope:.perDevice, control: layout))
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
            mirrorCard.addRow(makeSettingRow(title: "切回时开启 HDR", subtitleView: detail, scope:.perDevice, control: hdr))
        }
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
        mirrorCard.addRow(makeSettingRow(title: "当前外接屏状态", scope:.local, control: mirrorActionBox))
        addFullWidth(stack, mirrorCard)
        updateMirrorUI()

        return stack
    }

    // MARK: 设备与同步

    private func permissionButton() -> NSButton {
        let guide = NSButton(title: "权限检查", target: self, action: #selector(showPermissions))
        guide.bezelStyle = .inline
        guide.controlSize = .small
        guide.isBordered = false
        guide.contentTintColor = SettingsTheme.accent
        guide.toolTip = "检查网络、剪贴板、文件和键鼠权限"
        return guide
    }

    private func buildLinkTab() -> NSView {
        let members = DeskComputer.read().filter { $0.local || ($0.sharing && $0.member) }
        if let slot = deviceSlot, let selected = members.first(where:{ $0.slot == slot }) {
            return deviceSettings(selected,members:members)
        }
        deviceSlot = nil
        let stack = makePageStack()
        addSectionHeader(stack, "当前连接", action: permissionButton())
        let card = CardView()

        let dot = StatusDotView(color: .systemGray)
        peerDot = dot

        let pLbl = NSTextField(labelWithString: "")
        pLbl.font = NSFont.monospacedSystemFont(ofSize: 12.5, weight: .medium)
        peerLabel = pLbl

        let peerRight = NSStackView(views: [dot, pLbl])
        peerRight.orientation = .horizontal
        peerRight.spacing = 8
        peerRight.alignment = .centerY

        let detail = NSTextField(wrappingLabelWithString: "")
        detail.preferredMaxLayoutWidth = 250
        detail.font = NSFont.systemFont(ofSize: 11)
        detail.textColor = .secondaryLabelColor
        peerDetailLabel = detail

        card.addRow(makeSettingRow(title: "对端电脑", subtitleView: detail, control: peerRight))

        let enableToggle = ClosureToggle(on: Store.linkEnabled)
        enableToggle.onToggle = { [weak self] on in
            AutoLink.stop()
            Store.linkEnabled = on
            Link.reset()
            self?.onChanged()
            self?.switchTab(.link)
        }
        card.addRow(makeSettingRow(
            title: "启用局域网联动",
            subtitle: "自动发现同一局域网内共用显示器的电脑。",
            scope: .local,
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
        card.addRow(makeSettingRow(title: "共享显示器", scope:.local, control: select))
        addFullWidth(stack,card)

        addSectionHeader(stack,"设置同步")
        let sync = CardView()
        #if HUB_PREVIEW
        let selectedRole = Int(MI_DESK_FOLLOW)
        #else
        let selectedRole = Int(mi_desk_role())
        #endif
        let role = ClosurePopUp(items:["未设置","创建配置","加入并同步","仅本机"],selected:selectedRole)
        role.menu?.autoenablesItems = false
        role.item(at:0)?.isEnabled = false
        role.onSelect = { [weak self] i in
            guard (1...3).contains(i) else { return }
            self?.deskChanged(mi_desk_set_role(Int32(i)))
        }
        sync.addRow(makeSettingRow(title:"设置来源",
            subtitle:"加入同一配置后，通用设置可同步。带电脑图标的项目按设备单独设置。",scope:.local,control:role))
        let state = NSTextField(wrappingLabelWithString:"")
        state.font = .systemFont(ofSize:11)
        state.textColor = .secondaryLabelColor
        state.preferredMaxLayoutWidth = 276
        syncState = state
        sync.addRow(makeSettingRow(title:"同步状态",subtitleView:state,
            control:button("管理共享组",#selector(manageShelf))))
        addFullWidth(stack,sync)
        if !members.isEmpty {
            addSectionHeader(stack,"设备专属设置",scope:"选择要调整的电脑")
            let devices = CardView()
            for device in members { devices.addRow(memberRow(device)) }
            addFullWidth(stack,devices)
        }
        updateSyncState()

        addSectionHeader(stack,"连接诊断")
        let diagnostics = CardView()
        let reset = NSButton(title: "忘记此电脑",target: self,action: #selector(resetCode))
        reset.bezelStyle = .rounded
        reset.controlSize = .small
        forgetPeer = reset

        let addrLbl = NSTextField(labelWithString: "\(localAddress()):\(Link.port)")
        addrLbl.font = NSFont.monospacedSystemFont(ofSize: 12, weight: .regular)
        addrLbl.textColor = .secondaryLabelColor
        addrLbl.isSelectable = true
        diagnostics.addRow(makeSettingRow(
            title: "本机地址与端口",
            control: addrLbl
        ))

        diagnostics.addRow(makeSettingRow(title:"移除配对",
            subtitle:"忘记当前电脑并关闭局域网联动。",scope:.local,control:reset))
        addFullWidth(stack,diagnostics)
        updatePeerUI()
        return stack
    }

    private func memberRow(_ device:DeskComputer) -> NSView {
        let row = NSView()
        let key = NSTextField(labelWithString:device.letter)
        key.font = .monospacedSystemFont(ofSize:11,weight:.semibold)
        key.textColor = device.tint
        let name = NSTextField(labelWithString:device.name)
        name.font = .systemFont(ofSize:12)
        name.lineBreakMode = .byTruncatingTail
        name.toolTip = device.name
        name.setContentCompressionResistancePriority(.defaultLow,for:.horizontal)
        let state = NSTextField(labelWithString:device.local ? "本机" : device.online ? "在线" : "离线")
        state.font = .systemFont(ofSize:11)
        state.textColor = device.online ? .labelColor : .secondaryLabelColor
        let dot = StatusDotView(color:device.online ? .systemGreen : .systemGray)
        let edit = button("设置",#selector(openDeviceSettings(_:)))
        edit.tag = Int(device.slot)
        edit.bezelStyle = .inline
        edit.isBordered = false
        edit.contentTintColor = SettingsTheme.accent
        edit.image = NSImage(systemSymbolName:"chevron.right",accessibilityDescription:nil)
        edit.imagePosition = .imageTrailing
        edit.setAccessibilityLabel("编辑 " + device.letter + " " + device.name + " 的专属设置")
        let items: [NSView] = [key,name,dot,state,edit]
        for item in items {
            item.translatesAutoresizingMaskIntoConstraints = false
            row.addSubview(item)
            item.centerYAnchor.constraint(equalTo:row.centerYAnchor).isActive = true
        }
        NSLayoutConstraint.activate([
            row.heightAnchor.constraint(equalToConstant:38),
            key.leadingAnchor.constraint(equalTo:row.leadingAnchor,constant:15),
            name.leadingAnchor.constraint(equalTo:key.trailingAnchor,constant:12),
            name.trailingAnchor.constraint(lessThanOrEqualTo:dot.leadingAnchor,constant:-12),
            dot.trailingAnchor.constraint(equalTo:state.leadingAnchor,constant:-7),
            state.trailingAnchor.constraint(equalTo:edit.leadingAnchor,constant:-16),
            edit.trailingAnchor.constraint(equalTo:row.trailingAnchor,constant:-14)
        ])
        return row
    }

    @objc private func openDeviceSettings(_ sender:NSButton) {
        guard sender.window === window else { return }
        showDeviceSettings(Int32(sender.tag))
    }
    @objc private func closeDeviceSettings() { showDeviceSettings(nil) }

    private func showDeviceSettings(_ slot:Int32?) {
        deviceSlot = slot
        switchTab(.link)
        if let scroll = contentHolder?.subviews.first as? NSScrollView {
            scroll.contentView.scroll(to:.zero)
            scroll.reflectScrolledClipView(scroll.contentView)
        }
    }
    private func applyDeviceEdit(_ edit:DeviceEdit) {
        guard deviceSlot == edit.slot, selectedTab == .link, edit.option.token != 0 else { return }
        #if HUB_PREVIEW
        previewDeviceEdit = (edit.slot,edit.option.field,edit.value,edit.option.token)
        #else
        guard mi_device_set(edit.slot,edit.option.field,edit.value,edit.option.token) != 0 else {
            ClipboardHUD.shared.showHandoff("设备或选项已变化，未保存，请重试",warning:true)
            refreshDesk()
            return
        }
        hub?.requestDeskSync()
        refreshDesk()
        #endif
    }
    @objc private func selectDeviceScreen(_ item:NSMenuItem) {
        guard let edit = item.representedObject as? DeviceEdit else { return }
        applyDeviceEdit(edit)
    }
    @objc private func showDeviceScreens(_ sender:NSButton) {
        sender.menu?.popUp(positioning:nil,at:NSPoint(x:0,y:sender.bounds.maxY+3),in:sender)
    }

    private func deviceSettings(_ selected:DeskComputer,members:[DeskComputer]) -> NSView {
        let stack = makePageStack()
        let page = DevicePage(selected)
        pageTitle?.stringValue = "设备专属设置"
        deviceTitle?.stringValue = selected.letter + " · " + selected.name
        deviceTitle?.toolTip = selected.name
        addSectionHeader(stack,"当前设备",action:button("返回设备与同步",#selector(closeDeviceSettings)))
        let header = CardView()
        let labels = members.map { $0.letter + " · " + $0.name + ($0.local ? "（本机）" : "") }
        let target = ClosurePopUp(items:labels,selected:members.firstIndex { $0.slot == selected.slot } ?? 0)
        target.widthAnchor.constraint(lessThanOrEqualToConstant:216).isActive = true
        target.identifier = NSUserInterfaceItemIdentifier("deviceTarget")
        target.toolTip = selected.name
        target.isEnabled = members.count > 1
        target.onSelect = { [weak self] index in
            guard members.indices.contains(index) else { return }
            self?.showDeviceSettings(members[index].slot)
        }
        let platform = page.os == 2 ? "macOS" : page.os == 1 ? "Windows" : "等待设备上报"
        header.addRow(makeSettingRow(title:platform,subtitle:page.state,control:target))
        target.setContentCompressionResistancePriority(.defaultLow,for:.horizontal)
        addFullWidth(stack,header)

        func status(_ card:CardView,_ title:String,_ value:String,scope:DeviceSetting = .local) {
            let summary = NSTextField(labelWithString:value)
            summary.font = .systemFont(ofSize:12)
            summary.textColor = .secondaryLabelColor
            card.addRow(makeSettingRow(title:title,scope:scope,control:summary))
        }
        func toggle(_ card:CardView,_ title:String,_ field:Int32,_ detail:String? = nil) {
            let option = page[field]
            guard option.value >= 0 else { status(card,title,"暂不可用",scope:.perDevice); return }
            let control = ClosureToggle(on:option.value == 1)
            control.identifier = NSUserInterfaceItemIdentifier("device-" + String(field))
            control.isEnabled = option.token != 0
            control.onToggle = { [weak self] on in
                self?.applyDeviceEdit(DeviceEdit(slot:selected.slot,option:option,value:on ? 1 : 0))
            }
            card.addRow(makeSettingRow(title:title,subtitle:detail,scope:.perDevice,control:control))
        }
        func menu(_ card:CardView,_ title:String,_ field:Int32,_ choices:[(Int32,String)],_ detail:String? = nil) {
            let option = page[field]
            guard let current = choices.firstIndex(where:{ $0.0 == option.value }) else {
                status(card,title,"暂不可用",scope:.perDevice); return
            }
            let picker = ClosurePopUp(items:choices.map { $0.1 },selected:current)
            picker.identifier = NSUserInterfaceItemIdentifier("device-" + String(field))
            picker.isEnabled = option.token != 0 && choices.count > 1
            picker.onSelect = { [weak self] i in
                guard choices.indices.contains(i) else { return }
                self?.applyDeviceEdit(DeviceEdit(slot:selected.slot,option:option,value:choices[i].0))
            }
            card.addRow(makeSettingRow(title:title,subtitle:detail,scope:.perDevice,control:picker))
        }
        func screens(_ card:CardView,_ title:String,_ field:Int32) {
            let option = page[field]
            let mask = option.value
            guard (1...16).contains(page.screens), mask >= 0, mask < (1 << page.screens) else {
                status(card,title,"请在设备上检查屏幕",scope:.perDevice); return
            }
            let labels = (0..<page.screens).map { selected.letter + String($0+1) }
            let picked = labels.indices.filter { mask & (1 << $0) != 0 }
            let summary = mask == 0 ? "全部屏幕" : picked.count <= 3 ?
                picked.map { labels[$0] }.joined(separator:"、") : "已选 \(picked.count) 块"
            let pick = button(summary,#selector(showDeviceScreens(_:)))
            pick.identifier = NSUserInterfaceItemIdentifier("device-" + String(field))
            pick.isEnabled = option.token != 0
            pick.setAccessibilityLabel(title + " · " + summary)
            let list = SettingsTheme.menu()
            list.autoenablesItems = false
            func add(_ name:String,_ value:Int32,_ selectedNow:Bool) {
                let item = list.addItem(withTitle:name,action:#selector(selectDeviceScreen(_:)),keyEquivalent:"")
                item.target = self
                item.state = selectedNow ? .on : .off
                item.isEnabled = !selectedNow || value != 0
                item.representedObject = DeviceEdit(slot:selected.slot,option:option,value:value)
            }
            add("全部屏幕",0,mask == 0)
            list.addItem(.separator())
            for i in labels.indices {
                let bit:Int32 = 1 << i
                let size: String
                if selected.screens.indices.contains(i) {
                    let frame = selected.screens[i]
                    size = " · \(Int(frame.width)) × \(Int(frame.height))"
                } else { size = "" }
                add(labels[i] + size,mask ^ bit,mask & bit != 0)
            }
            pick.menu = list
            card.addRow(makeSettingRow(title:title,scope:.perDevice,control:pick))
        }
        if page.os != 0 {
            addSectionHeader(stack,"工具台")
            let toolbar = CardView()
            let positions:[(Int32,String)] = page.os == 2
                ? [(0,"刘海或顶部中央"),(2,"仅刘海"),(1,"关闭")]
                : [(0,"顶部居中"),(3,"顶部靠左"),(4,"顶部靠右"),(5,"左侧居中"),(6,"右侧居中"),(7,"底部居中"),(1,"关闭")]
            menu(toolbar,"悬停位置",Int32(MI_DEVICE_HOVER),positions)
            screens(toolbar,"触发屏幕",Int32(MI_DEVICE_HUB_SCREENS))
            if page.os == 2 { toggle(toolbar,"显示菜单栏图标",Int32(MI_DEVICE_MENU),"没有其他可用入口时会保留图标。") }
            addFullWidth(stack,toolbar)

            addSectionHeader(stack,"键鼠切换")
            let handoff = CardView()
            toggle(handoff,"启用键鼠切换",Int32(MI_DEVICE_HANDOFF))
            screens(handoff,"键鼠触边屏幕",Int32(MI_DEVICE_HANDOFF_SCREENS))
            let directions = HandoffEdge.allCases.map { (Int32($0.rawValue),$0.label) }
            let note: String? = mi_desk_layout() == 0 ? nil : "当前按屏幕排列切换，关闭排列后生效。"
            menu(handoff,"自动触边方向",Int32(MI_DEVICE_EDGE),directions,note)
            menu(handoff,"按键触边方向",Int32(MI_DEVICE_CHORD_EDGE),directions,note)
            if page.os == 2 { toggle(handoff,"兼容互换键位",Int32(MI_DEVICE_SWAP),"同时响应 Control 和 Command 互换的组合。") }
            addFullWidth(stack,handoff)

            addSectionHeader(stack,"显示器")
            let monitor = CardView()
            menu(monitor,"共享屏连接端口",Int32(MI_DEVICE_PORT),page.portChoices,"仅记录连接方式，不切换输入源。")
            if page.os == 2 {
                menu(monitor,"切回时的桌面",Int32(MI_DEVICE_MIRROR),[(0,"扩展桌面"),(1,"镜像到内建屏")])
                toggle(monitor,"切回时开启 HDR",Int32(MI_DEVICE_HDR))
            }
            addFullWidth(stack,monitor)
        }
        addSectionHeader(stack,"需在设备上操作")
        let local = CardView()
        func flag(_ field:Int32) -> String {
            switch page[field].value { case 1:return "开启"; case 0:return "关闭"; default:return "未上报" }
        }
        status(local,"开机自动启动",flag(Int32(MI_DEVICE_STARTUP)))
        status(local,"局域网联动",flag(Int32(MI_DEVICE_LINK)))
        let scope = Int(page[Int32(MI_DEVICE_SHELF)].value)
        let scopes = ["仅本机","配对电脑","共享组"]
        status(local,"暂存区同步范围",scopes.indices.contains(scope) ? scopes[scope] : "未上报")
        status(local,"设备与同步","设置来源、配对与共享组")
        status(local,"显示器","选择共享屏、管理其他显示器")
        status(local,"键鼠切换","检测设备")
        if page.os == 2 { status(local,"语音播报","任务识别、音量与播报内容") }
        status(local,"通用",page.os == 2 ? "系统权限、配置文件、更新与日志" : "更新、配置文件与日志")
        addFullWidth(stack,local)
        return stack
    }

    // MARK: 剪贴板与文件

    private func buildFilesTab() -> NSView {
        let stack = makePageStack()
        addSectionHeader(stack, "剪贴板同步",action:permissionButton())
        let clipboard = CardView()
        let choicesByType: [(ClipboardKind, String, String)] = [
            (.image, "同步图片", "发送新复制的截图和图片。"),
            (.text, "同步文本", "纯文本最多 1 MB，可能包含密码和验证码。"),
            (.files, "同步文件", "合计 50 MB 以内自动发送，超出需确认。暂存 24 小时。")
        ]
        for (kind, title, subtitle) in choicesByType {
            let toggle = ClosureToggle(on: ClipboardSync.isEnabled(kind))
            clipboardToggles[kind] = toggle
            toggle.onToggle = { [weak self] on in
                ClipboardSync.enable(on, for: kind)
                self?.updateClipboardUI()
            }
            clipboard.addRow(makeSettingRow(title: title, subtitle: subtitle, control: toggle))
        }
        let sizes = ClipboardPreferences.sizes
        let limit = ClosurePopUp(items: sizes.map { "\($0) MB" },
                                 selected: sizes.firstIndex(of: ClipboardSync.limitMB) ?? 1)
        imageLimit = limit
        limit.onSelect = { [weak self] index in
            guard sizes.indices.contains(index) else { return }
            ClipboardSync.limitMB = sizes[index]
            self?.hub?.requestDeskSync()
            self?.updateClipboardUI()
        }
        clipboard.addRow(makeSettingRow(title: "单张图片上限", control: limit))
        let summary = NSTextField(labelWithString: "")
        summary.font = NSFont.systemFont(ofSize: 12)
        summary.textColor = .secondaryLabelColor
        clipboardStatus = summary
        let scope = NSTextField(wrappingLabelWithString: "")
        scope.font = .systemFont(ofSize: 11)
        scope.textColor = .secondaryLabelColor
        scope.preferredMaxLayoutWidth = 280
        clipboardScope = scope
        clipboard.addRow(makeSettingRow(title: "同步状态", subtitleView: scope, control: summary))
        addFullWidth(stack, clipboard)
        updateClipboardUI()
        guard let hub else { return stack }
        addSectionHeader(stack, "文件暂存区")
        let storage = CardView()
        let shelfState = NSTextField(labelWithString: hub.shelf.headline)
        shelfState.font = .systemFont(ofSize: 11)
        shelfState.textColor = .secondaryLabelColor
        shelfSummary = shelfState
        storage.addRow(makeSettingRow(title: "同步范围", subtitleView: shelfState, scope:.local,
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

        return stack
    }

    @objc private func showPermissions() { Permissions.showGuide() }

    func updateClipboardUI() {
        guard selectedTab == .files else { return }
        showClipboard(mask: ClipboardSync.mask, canEnable: ClipboardSync.canEnable,
                      shared: ClipboardSync.sharesSettings, status: ClipboardSync.status)
    }

    func showClipboard(mask: Int32, canEnable: Bool, shared: Bool, status: String) {
        for (kind, toggle) in clipboardToggles {
            let enabled = mask & kind.rawValue != 0
            toggle.state = enabled ? .on : .off
            toggle.isEnabled = enabled || canEnable
        }
        clipboardStatus?.stringValue = status
        clipboardScope?.stringValue = shared
            ? "三个开关分别同步，可在任一端修改。"
            : "三个开关仅在本机生效。"
    }

    // MARK: 工具台

    private weak var shelfSummary: NSTextField?
    private weak var shelfCapacity: NSTextField?

    func updateShelfUI() {
        guard selectedTab == .files, let hub else { return }
        hub.shelf.refresh()
        shelfSummary?.stringValue = hub.shelf.headline
        let files = hub.shelf.items
        let size = files.reduce(0.0) { $0 + Double($1.size) }
        shelfCapacity?.stringValue = String(format: "%d 项 · %.1f MB / 4 GB", Int32(files.count), size / 1048576)
    }

    private weak var deskMap: DeskMapView?
    private weak var channelButton: NSButton?
    private var channelsExpanded = false
    private weak var imageLimit: ClosurePopUp?
    private var deferredDeskRefresh = false
    func refreshDesk() {
        guard let window else { return }
        if selectedTab == .display {
            collapseControl?.state = Store.collapseDesktop ? .on : .off
            updateMirrorUI()
        }
        if selectedTab == .files, let i = ClipboardPreferences.sizes.firstIndex(of:ClipboardSync.limitMB) {
            imageLimit?.selectItem(at:i)
            updateClipboardUI()
        }
        updateSyncState()
        guard selectedTab == .hub || selectedTab == .handoff || selectedTab == .link else { return }
        // Keep the same page and scroll offset during a remote change. Never
        // tear down the map while it owns a drag.
        if deskMap?.dragging == true { deferredDeskRefresh = true; return }
        deferredDeskRefresh = false
        let old = (contentHolder?.subviews.first as? NSScrollView)?.contentView.bounds.origin ?? .zero
        let focus = deskMap != nil && window.firstResponder === deskMap
        let focusedControl = (window.firstResponder as? NSControl)?.identifier
        let selection = deskMap?.selection
        switchTab(selectedTab)
        if focus, let map = deskMap {
            if map.computers.contains(where:{ $0.slot == selection }) { map.selection = selection }
            window.makeFirstResponder(map)
        }
        if let focusedControl, let holder = contentHolder {
            func matching(_ root:NSView) -> NSControl? {
                if let c = root as? NSControl, c.identifier == focusedControl && c.isEnabled { return c }
                for item in root.subviews {
                    if let c = matching(item) { return c }
                }
                return nil
            }
            if let control = matching(holder) { window.makeFirstResponder(control) }
        }
        window.contentView?.layoutSubtreeIfNeeded()
        if let scroll = contentHolder?.subviews.first as? NSScrollView {
            scroll.contentView.scroll(to:old)
            scroll.reflectScrolledClipView(scroll.contentView)
        }
    }
    private func deskChanged(_ success:Int32) {
        if success == 0, let window, window.attachedSheet == nil {
            let alert = SettingsTheme.alert()
            alert.messageText = "暂时无法更改设置"
            alert.informativeText = String(validatingUTF8:mi_desk_status()) ?? "请检查设备连接，再试一次。"
            alert.beginSheetModal(for:window,completionHandler:nil)
        }
        hub?.handoff.invalidateGesture()
        hub?.requestDeskSync()
        refreshDesk()
    }
    @objc private func resetDesk() { deskChanged(mi_desk_reset_layout()) }

    @objc private func toggleDeskChannels() {
        channelsExpanded.toggle()
        refreshDesk()
        if let channelButton { window?.makeFirstResponder(channelButton) }
    }

    private func deskCard(in stack:NSStackView, computers:[DeskComputer]) -> CardView {
        let card = CardView()
        let count = ClosurePopUp(items:["2 台","3 台"],selected:computers.count-2)
        count.controlSize = .small
        count.setAccessibilityLabel("设备数量")
        count.toolTip = "同步三台电脑时，请先加入同一个共享组。"
        addSectionHeader(stack,"设备与屏幕",action:count)
        count.onSelect = { [weak self] i in
            guard (0...1).contains(i) else { return }
            if mi_desk_set_count(Int32(i+2)) != 0 { self?.deskChanged(1); return }
            self?.refreshDesk()
            let alert = SettingsTheme.alert()
            alert.messageText = "暂时无法调整设备数量"
            alert.informativeText = "请先完成同步。如果第三台电脑已加入，需保留它的通道。"
            if let window = self?.window { alert.beginSheetModal(for:window,completionHandler:nil) }
        }
        let layout = ClosureToggle(on:mi_desk_layout() != 0)
        layout.onToggle = { [weak self] on in self?.deskChanged(mi_desk_set_layout(on ? 1 : 0)) }
        layout.toolTip = "开启后，触边时切换到相邻电脑。"
        card.addRow(makeSettingRow(title:"按屏幕排列切换",control:layout))
        let map = DeskMapView(computers)
        deskMap = map
        if computers.contains(where:{ $0.local }) {
            map.move = { [weak self] slot,x,y in
                guard let self else { return }
                // Don't apply a drag to different devices after a remote update.
                let now = DeskComputer.read()
                guard computers.elementsEqual(now,by:{ old,new in
                    old.slot == new.slot && old.local == new.local && old.name == new.name &&
                    old.rect == new.rect && old.screens == new.screens
                }) else { self.deskChanged(0); return }
                self.deskChanged(mi_desk_move(slot,x,y))
            }
        }
        map.ended = { [weak self] in
            if self?.deferredDeskRefresh == true { self?.refreshDesk() }
        }
        card.addRow(map,divider:false)
        let reset = NSButton(title:"重置排列",target:self,action:#selector(resetDesk))
        reset.bezelStyle = .rounded
        reset.controlSize = .small
        count.isEnabled = map.move != nil
        layout.isEnabled = map.move != nil
        reset.isEnabled = map.move != nil
        let hint: String
        if map.move == nil { hint = "请在第一台电脑的「设备与同步」中创建配置。" }
        else if computers.contains(where:{ $0.sharing && !$0.member && !$0.local }) {
            hint = "在其他电脑的「设备与同步」中选择「加入并同步」。"
        } else { hint = "拖动电脑调整位置，同一台电脑的屏幕一起移动。" }
        let caption = NSTextField(labelWithString:hint)
        caption.font = .systemFont(ofSize:11)
        caption.textColor = .secondaryLabelColor
        caption.lineBreakMode = .byTruncatingTail
        caption.setContentCompressionResistancePriority(.defaultLow,for:.horizontal)
        caption.setContentHuggingPriority(.defaultLow,for:.horizontal)
        reset.setContentHuggingPriority(.required,for:.horizontal)
        let footer = NSStackView(views:[caption,reset])
        footer.orientation = .horizontal
        footer.distribution = .fill
        footer.alignment = .centerY
        footer.edgeInsets = NSEdgeInsets(top:3,left:14,bottom:10,right:14)
        card.addRow(footer,divider:false)

        let toggle = NSButton(title:channelsExpanded ? "收起" : "展开",target:self,action:#selector(toggleDeskChannels))
        toggle.controlSize = .small
        toggle.bezelStyle = .rounded
        toggle.identifier = NSUserInterfaceItemIdentifier("deskChannels")
        toggle.setAccessibilityLabel(toggle.title + "键鼠通道")
        channelButton = toggle
        let local = computers.first { $0.local }
        let summary = local.map { "本机 \($0.letter) · \($0.channels.label)" }
        card.addRow(makeSettingRow(title:"键鼠通道",
            subtitle:channelsExpanded ? "选择已占用的通道时，两台电脑会互换通道。" : summary,control:toggle))
        return card
    }

    private var pinnedMenu = false
    @objc private func chooseTriggerScreens(_ sender:NSButton) {
        guard let hub else { return }
        let handoff = sender.tag == 1
        let selected = handoff ? hub.handoff.options.triggerScreens : hub.preferences.triggerScreens
        let menu = SettingsTheme.menu()
        menu.autoenablesItems = false
        let all = menu.addItem(withTitle:"全部显示器", action:#selector(changeTriggerScreen(_:)), keyEquivalent:"")
        all.target = self
        all.tag = sender.tag
        all.state = selected.isEmpty ? .on : .off
        menu.addItem(.separator())
        func row(_ name:String, key:String?, offline:Bool = false) {
            let item = menu.addItem(withTitle:name + (offline ? " · 未连接" : ""),
                                    action:#selector(changeTriggerScreen(_:)), keyEquivalent:"")
            item.target = self
            item.tag = sender.tag
            item.isEnabled = key != nil
            item.representedObject = key
            if let key, selected[key] != nil {
                item.state = .on
                if selected.count == 1 {
                    item.isEnabled = false
                    item.toolTip = "先勾选另一块屏幕，或选择「全部显示器」。"
                }
            }
            if key == nil { item.toolTip = "无法区分此屏幕，请选择全部显示器。" }
        }
        for screen in hub.triggerScreens { row(screen.name, key:screen.key) }
        let connected = Set(hub.triggerScreens.compactMap { $0.key })
        for key in selected.keys.sorted() where !connected.contains(key) {
            row(selected[key] ?? "显示器", key:key, offline:true)
        }
        menu.popUp(positioning:nil, at:NSPoint(x:0,y:sender.bounds.maxY+3), in:sender)
    }
    @objc private func changeTriggerScreen(_ item:NSMenuItem) {
        guard let hub else { return }
        if item.tag == 1 {
            var selected = hub.handoff.options.triggerScreens
            if let key = item.representedObject as? String {
                if selected.removeValue(forKey:key) == nil { selected[key] = item.title }
            } else { selected.removeAll() }
            hub.handoff.options.triggerScreens = selected
        } else if let key = item.representedObject as? String {
            hub.preferences.toggleTrigger(key:key, title:item.title)
        } else {
            hub.preferences.triggerScreens = [:]
        }
        hub.configureTriggers()
        hub.requestDeskSync()
        refreshDesk()
    }

    @objc private func probeHandoff() { hub?.handoff.probe() }
    @objc private func recordHandoffChord() { recordHandoff(direct:false) }
    @objc private func recordHandoffDirect() { recordHandoff(direct:true) }

    private func recordHandoff(direct:Bool) {
        guard let controller = hub?.handoff, !controller.busy, !controller.recording else { return }
        controller.recording = true
        defer { controller.recording = false; hub?.requestDeskSync() }
        // NSPanel's delegate and the local event monitor both use weak references.
        // Keep the recorder alive until the modal loop has completely unwound.
        let recorder = HandoffRecorder(direct:direct)
        guard let binding = withExtendedLifetime(recorder, { recorder.run() }) else { return }
        if direct { controller.options.direct = binding }
        else { controller.options.chord = binding }
    }

    private func buildHandoffTab() -> NSView {
        let stack = makePageStack()
        guard let hub else { return stack }
        let controller = hub.handoff
        let prefs = controller.options
        let computers = DeskComputer.read()
        let card = CardView()
        addSectionHeader(stack,"本机键鼠", action: permissionButton())
        let enabled = ClosureToggle(on:prefs.enabled)
        card.addRow(makeSettingRow(title:"启用键鼠切换",
            subtitle:"先在每台电脑上配对，必要时可用通道键切回。",scope:.perDevice,control:enabled))
        enabled.onToggle = { [weak controller, weak hub] on in
            prefs.enabled = on
            controller?.configure()
            hub?.requestDeskSync()
        }
        addFullWidth(stack,card)
        addSectionHeader(stack,"联动设备")
        let models = CardView()
        let mouseKind = Int32(MI_DESK_MOUSE), keyboardKind = Int32(MI_DESK_KEYBOARD)
        let mice = HandoffMouse.allCases, keyboards = HandoffKeyboard.allCases
        let currentMouse = HandoffMouse(rawValue:mi_desk_model(mouseKind)) ?? prefs.mouse
        let currentKeyboard = HandoffKeyboard(rawValue:mi_desk_model(keyboardKind)) ?? .k380
        let mouse = ClosurePopUp(items:mice.map { $0.label },selected:mice.firstIndex(of:currentMouse) ?? 0)
        mouse.onSelect = { [weak self] index in
            guard mice.indices.contains(index) else { return }
            self?.deskChanged(mi_desk_set_model(mouseKind,mice[index].rawValue))
        }
        let keyboard = ClosurePopUp(items:keyboards.map { $0.label },
                                    selected:keyboards.firstIndex(of:currentKeyboard) ?? 0)
        keyboard.onSelect = { [weak self] index in
            guard keyboards.indices.contains(index) else { return }
            self?.deskChanged(mi_desk_set_model(keyboardKind,keyboards[index].rawValue))
        }
        models.addRow(makeSettingRow(title:"联动鼠标",control:mouse))
        models.addRow(makeSettingRow(title:"联动键盘",
            subtitle:currentKeyboard == .mxKeys ? "仅支持原版 MX Keys。" : nil,control:keyboard))
        addFullWidth(stack,models)
        let channels = deskCard(in:stack,computers:computers)
        func route(_ kind:Int32) -> NSStackView {
            let row = NSStackView()
            row.orientation = .horizontal
            row.alignment = .centerY
            row.spacing = 10
            for device in computers {
                let label = NSTextField(labelWithString:device.short)
                label.font = .systemFont(ofSize:11,weight:.medium)
                label.textColor = device.tint
                label.toolTip = device.name
                let value = kind == mouseKind ? device.channels.mouse : device.channels.keyboard
                let picker = ClosurePopUp(items:["1","2","3"],selected:Int(value)-1)
                picker.controlSize = .small
                picker.setAccessibilityLabel(device.label + (kind == mouseKind ? "鼠标通道" : "键盘通道"))
                picker.toolTip = device.name + " · 选择已占用的通道会互换通道号"
                picker.onSelect = { [weak self] i in
                    guard (0...2).contains(i) else { return }
                    self?.deskChanged(mi_desk_set_channel(device.slot,kind,Int32(i+1)))
                }
                let cell = NSStackView(views:[label,picker])
                cell.orientation = .horizontal
                cell.alignment = .centerY
                cell.spacing = 4
                row.addArrangedSubview(cell)
            }
            return row
        }
        let mouseRoute = channelsExpanded ? route(mouseKind) : nil
        let keyboardRoute = channelsExpanded ? route(keyboardKind) : nil
        if let mouseRoute, let keyboardRoute {
            channels.addRow(makeSettingRow(title:"鼠标通道",control:mouseRoute))
            channels.addRow(makeSettingRow(title:"键盘通道",control:keyboardRoute))
        }
        let status = NSTextField(wrappingLabelWithString:controller.status)
        status.font = .systemFont(ofSize:11)
        status.textColor = .secondaryLabelColor
        status.preferredMaxLayoutWidth = 280
        let probe = NSButton(title:"检测设备",target:self,action:#selector(probeHandoff))
        probe.controlSize = .small
        probe.bezelStyle = .rounded
        probe.toolTip = "只检测本机通道，不会切换设备"
        channels.addRow(makeSettingRow(title:"设备状态",subtitleView:status,scope:.local,control:probe))
        addFullWidth(stack,channels)

        addSectionHeader(stack,"切换方式")
        let methods = CardView()
        let local = CardView()
        // Map mode shares the two enable flags. Manual edge directions belong to each device.
        let layout = mi_desk_layout() != 0
        let directions = layout ? methods : local
        func direction(_ value:HandoffEdge, set:@escaping (HandoffEdge) -> Void) -> ClosurePopUp {
            let picker = ClosurePopUp(items:layout ? ["关闭","按屏幕排列"] : HandoffEdge.allCases.map { $0.label },
                                      selected:layout && value != .off ? 1 : value.rawValue)
            picker.onSelect = { [weak controller, weak hub] index in
                guard let side = HandoffEdge(rawValue:index) else { return }
                set(layout && side != .off && value != .off ? value : side)
                controller?.configure()
                hub?.requestDeskSync()
            }
            return picker
        }
        let keyHelp = "同一配置中的电脑会同步按键。若收到的按键不受支持或与其他切换按键冲突，会保留本机对应按键。"
        func recorder(_ action:Selector) -> NSButton {
            let button = NSButton(title:"",target:self,action:action)
            button.bezelStyle = .rounded
            button.controlSize = .small
            button.toolTip = "点击录制键盘按键、鼠标中键或侧键。\n" + keyHelp
            button.setAccessibilityHelp(keyHelp)
            return button
        }
        let count = prefs.triggerScreens.count
        let edgeScreens = NSButton(title:count == 0 ? "全部显示器" : "已选 \(count) 块",
                                   target:self,action:#selector(chooseTriggerScreens(_:)))
        edgeScreens.tag = 1
        edgeScreens.bezelStyle = .rounded
        edgeScreens.controlSize = .small
        edgeScreens.setAccessibilityLabel("选择键鼠触边的屏幕")
        edgeScreens.toolTip = count == 0 ? "仅在整个桌面的外沿生效" :
            prefs.triggerScreens.values.sorted().joined(separator:"、")
        let edgeStatus = NSTextField(wrappingLabelWithString:"")
        edgeStatus.font = .systemFont(ofSize:11)
        edgeStatus.textColor = .secondaryLabelColor
        edgeStatus.preferredMaxLayoutWidth = 280
        local.addRow(makeSettingRow(title:"触边屏幕",subtitleView:edgeStatus,scope:.perDevice,control:edgeScreens))
        let edge = direction(prefs.edge) { prefs.edge = $0 }
        let delays = HandoffOptions.delays
        let delay = ClosurePopUp(items:delays.map { "\($0) 毫秒" },selected:delays.firstIndex(of:prefs.delay) ?? 1)
        delay.onSelect = { [weak controller, weak hub] index in
            guard delays.indices.contains(index) else { return }
            prefs.delay = delays[index]
            controller?.configure()
            hub?.requestDeskSync()
        }
        directions.addRow(makeSettingRow(title:"自动触边",
            subtitle:"两种触边仅在桌面最外侧生效，避开四角和屏幕接缝。",scope:layout ? nil : .perDevice,control:edge))
        methods.addRow(makeSettingRow(title:"停留时间",control:delay),divider:false)

        let chordEdge = direction(prefs.chordEdge) { prefs.chordEdge = $0 }
        let chord = recorder(#selector(recordHandoffChord))
        directions.addRow(makeSettingRow(title:"按键触边",
            subtitle:"按住指定按键，将指针移到边缘，松开切换。",scope:layout ? nil : .perDevice,control:chordEdge))
        methods.addRow(makeSettingRow(title:"触边按键",control:chord),divider:false)

        let directEnabled = ClosureToggle(on:prefs.directEnabled)
        directEnabled.toolTip = keyHelp
        directEnabled.setAccessibilityHelp(keyHelp)
        directEnabled.onToggle = { [weak controller, weak hub] on in
            prefs.directEnabled = on
            controller?.configure()
            hub?.requestDeskSync()
        }
        let direct = recorder(#selector(recordHandoffDirect))
        methods.addRow(makeSettingRow(title:"直接快捷键",
            subtitle:"松开后按设备字母顺序循环。",control:directEnabled))
        methods.addRow(makeSettingRow(title:"切换快捷键",control:direct),divider:false)
        let alias = ClosureToggle(on:prefs.allowExchanged)
        alias.onToggle = { [weak controller, weak hub] on in
            prefs.allowExchanged = on
            controller?.configure()
            hub?.requestDeskSync()
        }
        local.addRow(makeSettingRow(title:"兼容互换键位",
            subtitle:"本机同时响应 Control 和 Command 互换的组合。也可录制鼠标中键或单独的功能键。",scope:.perDevice,control:alias))
        addFullWidth(stack,methods)
        addSectionHeader(stack,"触边与键位")
        addFullWidth(stack,local)
        let feedback = NSTextField(wrappingLabelWithString:"")
        feedback.font = .systemFont(ofSize:11)
        feedback.textColor = .secondaryLabelColor
        addFullWidth(stack,feedback)

        controller.onChange = { [weak controller, weak feedback, weak enabled, weak mouse,
                                 weak keyboard, weak alias, weak mouseRoute, weak keyboardRoute, weak edge, weak delay,
                                 weak chordEdge, weak chord, weak directEnabled, weak direct,
                                 weak status, weak probe, weak hub, weak edgeStatus, weak edgeScreens] in
            guard let controller, let hub else { return }
            let usesEdge = prefs.edge != .off || prefs.chordEdge != .off
            let noMethod = prefs.enabled && !usesEdge && !prefs.directEnabled
            let message = controller.conflictText ?? (noMethod ? "请选择至少一种键鼠切换方式。" : hub.profileWarning)
            feedback?.stringValue = message
            feedback?.isHidden = message.isEmpty
            status?.stringValue = controller.status
            let chordLabel = prefs.chord.label, directLabel = prefs.direct.label
            chord?.title = chordLabel + "…"
            direct?.title = directLabel + "…"
            chord?.setAccessibilityLabel("录制触边按键，当前为 " + chordLabel)
            direct?.setAccessibilityLabel("录制切换快捷键，当前为 " + directLabel)
            let editable = !controller.busy && !controller.recording
            let controls: [NSControl?] = [enabled,alias,
                                          edge,chordEdge,chord,directEnabled,direct]
            for control in controls { control?.isEnabled = editable }
            let ready = editable && computers.contains { $0.local }
            mouse?.isEnabled = ready
            keyboard?.isEnabled = ready
            probe?.isEnabled = ready
            for row in [mouseRoute,keyboardRoute] {
                for case let cell as NSStackView in row?.arrangedSubviews ?? [] {
                    for case let input as ClosurePopUp in cell.arrangedSubviews { input.isEnabled = ready }
                }
            }
            delay?.isEnabled = editable && prefs.edge != .off
            edgeScreens?.isEnabled = editable
            let mapped = mi_desk_layout() != 0
            let sides = HandoffEdge.allCases.filter { $0 != .off && ($0 == prefs.edge || $0 == prefs.chordEdge) }
            let names = sides.map { side -> String in
                let active = HandoffGate.outer(side,screens:hub.triggerScreens)
                    .filter { $0.matches(prefs.triggerScreens,mode:.automatic) }.map { $0.name }
                return side.label + " · " + (active.isEmpty ? "请选中最外侧屏幕" : active.joined(separator:"、"))
            }
            var info = mapped && !usesEdge ? "要按排列切换，请开启自动触边或按键触边。"
                : mapped || !usesEdge ? "独立于工具台悬停屏幕，屏幕接缝不会切换。" : names.joined(separator:"\n")
            if usesEdge && (mapped || sides.contains(.top)) {
                info += Permissions.accessibilityTrusted
                    ? "\n工具台优先。仅在菜单栏空白处向上触边切换。"
                    : "\n顶边切换已暂停。请在「权限检查」中开启辅助功能，以避开菜单和图标。"
            }
            edgeStatus?.stringValue = info
        }
        controller.onChange?()
        return stack
    }

    private func button(_ title: String, _ action: Selector) -> NSButton {
        let item = NSButton(title: title, target: self, action: action)
        item.controlSize = .small
        item.bezelStyle = .rounded
        return item
    }

    private func buildHubTab() -> NSView {
        let stack = makePageStack()
        guard let hub else { return stack }
        let prefs = hub.preferences
        pinnedMenu = hub.mustKeepMenu

        addSectionHeader(stack, "模块布局")
        let layout = CardView()
        layout.addRow(makeSettingRow(title: "显示与排序",
            subtitle: "调整模块顺序和暂存区宽度。语音播报模块的位置和显示状态仅保存在本机。", control: button("编辑布局", #selector(editLayout))))
        let hot = ClosurePopUp(items: HubShortcut.menu.map { $0.label }, selected: HubShortcut.menu.firstIndex(of:prefs.shortcut) ?? 0)
        let hotHelp = "同一配置中的电脑会同步所选快捷键。若本机快捷键已被占用，仍可从菜单栏打开工具台。"
        hot.toolTip = hotHelp
        hot.setAccessibilityHelp(hotHelp)
        hot.onSelect = { [weak self, weak hub] index in
            guard HubShortcut.menu.indices.contains(index) else { return }
            prefs.shortcut = HubShortcut.menu[index]
            hub?.applyPreferences()
            hub?.requestDeskSync()
            self?.switchTab(.hub)
        }
        let conflict = hub.shortcutConflict
        layout.addRow(makeSettingRow(title: "全局快捷键", subtitle: conflict ?
            "快捷键已被占用，已保留菜单栏图标。请选择其他组合。" :
            "再次按下、按 Esc 或点按工具台外部即可收起。", control: hot))
        let extent = ClosurePopUp(items:HubTriggerSize.allCases.map { $0.label }, selected:prefs.triggerSize.rawValue)
        extent.onSelect = { [weak hub] index in
            guard let size = HubTriggerSize(rawValue:index) else { return }
            prefs.triggerSize = size
            hub?.configureTriggers()
            hub?.requestDeskSync()
        }
        layout.addRow(makeSettingRow(title:"触发区域", subtitle:"调整顶部区域的宽度和深度，保留完整刘海。", control:extent))
        addFullWidth(stack, layout)

        addSectionHeader(stack, "呼出方式")
        let triggers = CardView()
        let hover = ClosurePopUp(items: HubHover.allCases.map { $0.label }, selected: prefs.hover.rawValue)
        hover.onSelect = { [weak self, weak hub] index in
            guard let mode = HubHover(rawValue: index) else { return }
            prefs.hover = mode
            hub?.configureTriggers()
            hub?.requestDeskSync()
            self?.switchTab(.hub)
        }
        triggers.addRow(makeSettingRow(title: "悬停展开",
            subtitle: "拖动文件靠近顶部可直接展开。", scope:.perDevice, control: hover))

        let count = prefs.triggerScreens.count
        let screens = button(count == 0 ? "全部显示器" : "已选 \(count) 块", #selector(chooseTriggerScreens(_:)))
        screens.setAccessibilityLabel("选择悬停展开的屏幕")
        screens.isEnabled = prefs.hover != .off
        screens.toolTip = count == 0 ? "包括之后连接的显示器" : prefs.triggerScreens.values.sorted().joined(separator:"、")
        triggers.addRow(makeSettingRow(title:"触发屏幕", subtitle:"仅控制工具台悬停，键鼠触边屏幕可单独设置。", scope:.perDevice, control:screens))

        addFullWidth(stack, triggers)

        addSectionHeader(stack, "快捷入口", action: button("打开工具台", #selector(openHub)))
        let menu = CardView()
        let icon = ClosureToggle(on: prefs.showMenu || hub.mustKeepMenu)
        icon.isEnabled = !hub.mustKeepMenu
        icon.onToggle = { [weak hub] on in
            prefs.showMenu = on
            hub?.updateIcon()
            hub?.requestDeskSync()
        }
        menu.addRow(makeSettingRow(title: "显示菜单栏图标", subtitle: hub.mustKeepMenu ?
            "没有其他可用入口，已保留图标。" : "左键打开工具台，右键显示菜单。", scope:.perDevice, control: icon))
        addFullWidth(stack, menu)
        return stack
    }

    // MARK: 通用

    private func addVoiceSettings(_ stack: NSStackView) {
        let service = AgentVoice.shared
        let options = service.preferences
        addSectionHeader(stack, "智能体语音播报")
        let card = CardView()
        let enabled = ClosureToggle(on: options.enabled)
        let detect = ClosureToggle(on: options.automatic)
        let attention = ClosureToggle(on: options.attention)
        let status = NSTextField(wrappingLabelWithString: service.status)
        status.font = .systemFont(ofSize:11)
        status.textColor = .secondaryLabelColor
        status.preferredMaxLayoutWidth = 275
        let sources = NSTextField(wrappingLabelWithString: service.detectionDetail)
        sources.font = .systemFont(ofSize:11)
        sources.textColor = .secondaryLabelColor
        sources.preferredMaxLayoutWidth = 275
        let volume = NSSlider(value:Double(options.volume),minValue:0,maxValue:100,
                              target:self,action:#selector(changeVoiceVolume(_:)))
        volume.setAccessibilityLabel("播报音量")
        volume.widthAnchor.constraint(equalToConstant:120).isActive = true
        volume.isContinuous = true
        let percent = NSTextField(labelWithString:"\(options.volume)%")
        percent.font = .monospacedDigitSystemFont(ofSize:12,weight:.medium)
        percent.alignment = .right
        percent.widthAnchor.constraint(equalToConstant:40).isActive = true
        let volumeControl = NSStackView(views:[volume,percent])
        volumeControl.spacing = 6
        service.onStatus = { [weak status, weak sources, weak enabled, weak detect, weak attention,
                              weak volume, weak percent, weak service] value in
            status?.stringValue = value
            sources?.stringValue = service?.detectionDetail ?? ""
            guard let options = service?.preferences else { return }
            let on = options.enabled
            volume?.integerValue = options.volume
            percent?.stringValue = "\(options.volume)%"
            enabled?.state = on ? .on : .off
            detect?.isEnabled = on
            attention?.isEnabled = on
        }
        enabled.onToggle = { [weak self] on in
            if let hub = self?.hub { hub.setVoiceEnabled(on) }
            else { service.update { $0.enabled = on } }
        }
        card.addRow(makeSettingRow(title:"语音播报", subtitleView:status, scope:.local, control:enabled))
        card.addRow(makeSettingRow(title:"播报音量",subtitle:"也可在工具台的机器人图标上滚动调节。",
                                   scope:.local,control:volumeControl))

        detect.isEnabled = options.enabled
        detect.onToggle = { on in service.update { $0.automatic = on } }
        card.addRow(makeSettingRow(title:"自动识别本机任务",
            subtitleView:sources, scope:.local, control:detect))

        let mode = ClosurePopUp(items:["智能体和对话名","仅智能体"],selected:options.titles ? 0 : 1)
        mode.setAccessibilityLabel("播报内容")
        mode.onSelect = { value in service.update { $0.titles = value == 0 } }
        let test = button("试听", #selector(tryAgentVoice))
        test.toolTip = "使用示例任务试听，不会启动自动识别"
        let choice = NSStackView(views:[mode,test])
        choice.spacing = 8
        card.addRow(makeSettingRow(title:"播报内容",scope:.local,control:choice))
        attention.isEnabled = options.enabled
        attention.onToggle = { on in service.update { $0.attention = on } }
        card.addRow(makeSettingRow(title:"等待确认时提醒",scope:.local,control:attention))
        card.addRow(makeSettingRow(title:"其他接入方式",
            subtitle:"通过事件命令接收智能体的完成、确认或失败通知。",
            scope:.local,
            control:button("接入智能体", #selector(agentVoiceGuide))))
        addFullWidth(stack,card)
    }

    @objc private func tryAgentVoice() { AgentVoice.shared.test() }

    @objc private func changeVoiceVolume(_ slider:NSSlider) {
        AgentVoice.shared.update { $0.volume = Int(slider.doubleValue.rounded()) }
    }

    @objc private func agentVoiceGuide() {
        guard let window, window.attachedSheet == nil, let path = Bundle.main.executableURL?.path else { return }
        let alert = SettingsTheme.alert()
        alert.messageText = "接入智能体"
        alert.informativeText = "在对应应用的事件设置中使用命令。请保持 OrbitHub 运行。已自动识别的应用无需重复接入。"
        let choices: [(String,String,String)] = [
            ("Gemini CLI", "结束时使用 AfterAgent，工具授权使用 Notification。", "gemini"),
            ("Claude Code", "结束时使用 Stop，等待确认时使用 PermissionRequest。", "claude"),
            ("Codex", "结束时使用 Stop，等待确认时使用 PermissionRequest。", "codex"),
            ("Antigravity", "任务结束时使用 Stop，子会话会自动忽略。", "antigravity"),
            ("DSH", "下面是完成事件示例。自动接入请配置 DSH 适配器。", "dsh")
        ]
        let pick = ClosurePopUp(items:choices.map { $0.0 }, selected:0)
        pick.setAccessibilityLabel("接入的智能体")
        let hint = NSTextField(wrappingLabelWithString:"")
        hint.font = .systemFont(ofSize:12)
        let command = NSTextField(wrappingLabelWithString:"")
        command.isSelectable = true
        command.font = .monospacedSystemFont(ofSize:11,weight:.regular)
        command.lineBreakMode = .byCharWrapping
        command.setAccessibilityLabel("本机命令")
        let stack = NSStackView(views:[pick,hint,command])
        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 8
        for field in [hint,command] {
            field.widthAnchor.constraint(equalToConstant:340).isActive = true
            field.preferredMaxLayoutWidth = 340
        }
        pick.onSelect = { index in
            let (_,note,agent) = choices[index]
            hint.stringValue = note
            command.stringValue = AgentVoiceCommand.example(path:path,agent:agent)
        }
        pick.onSelect?(0)
        stack.frame.size = NSSize(width:340,height:max(124,stack.fittingSize.height+24))
        alert.accessoryView = stack
        alert.addButton(withTitle:"完成")
        alert.addButton(withTitle:"复制命令")
        alert.beginSheetModal(for:window) { result in
            guard result == .alertSecondButtonReturn else { return }
            #if !HUB_PREVIEW
            // The executable path can contain a local user name. Don't relay it.
            let item = NSPasteboardItem()
            guard item.setString(command.stringValue,forType:.string),
                  item.setData(Data(),forType:.init("org.nspasteboard.TransientType")) else { return }
            NSPasteboard.general.prepareForNewContents(with:.currentHostOnly)
            NSPasteboard.general.writeObjects([item])
            #endif
        }
    }

    private func buildGeneralTab() -> NSView {
        let stack = makePageStack()

        addSectionHeader(stack, "启动与权限")
        let genCard = CardView()

        #if HUB_PREVIEW
        let autoToggle = ClosureToggle(on:false)
        #else
        let autoToggle = ClosureToggle(on: Autostart.isEnabled)
        #endif
        autoToggle.onToggle = { [weak self, weak autoToggle] on in
            if let reason = Autostart.set(on) {
                autoToggle?.state = Autostart.isEnabled ? .on : .off
                let alert = SettingsTheme.alert()
                alert.messageText = "无法更改自动启动设置"
                alert.informativeText = reason
                alert.addButton(withTitle: "好")
                alert.runModal()
                return
            }
            self?.onChanged()
        }
        genCard.addRow(makeSettingRow(title: "开机自动启动", scope:.local, control: autoToggle))
        genCard.addRow(makeSettingRow(title:"系统权限",subtitle:"查看各项功能的授权状态。",scope:.local,control:permissionButton()))
        addFullWidth(stack,genCard)
        addVoiceSettings(stack)
        let quit = button("退出 OrbitHub", #selector(NSApplication.terminate(_:)))
        quit.target = NSApp
        addSectionHeader(stack, "应用与更新", action: quit)
        let updates = CardView()

        let cfgBtn = NSButton(title: "打开配置目录", target: self, action: #selector(openConfigDir))
        cfgBtn.bezelStyle = .rounded
        cfgBtn.controlSize = .small
        updates.addRow(makeSettingRow(
            title: "配置文件",
            subtitle: "查看显示器配置和诊断日志。",
            scope: .local,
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
        updates.addRow(makeSettingRow(title: "当前版本 v\(Link.version)", scope:.local, control: verRight))

        addFullWidth(stack, updates)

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
        diagCard.addRow(makeSettingRow(title: "状态", subtitleView: summary, scope:.local, control: diagBtns))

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
        diag.string = recentLog()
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

    private func addSectionHeader(_ stack: NSStackView, _ title: String, action: NSButton? = nil, scope:String? = nil) {
        let l = NSTextField(labelWithString: title)
        l.font = NSFont.systemFont(ofSize:12.5,weight:.medium)
        l.textColor = .secondaryLabelColor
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
        } else if let scope {
            let note = NSTextField(labelWithString:scope)
            note.font = .systemFont(ofSize:11)
            note.textColor = .secondaryLabelColor
            note.translatesAutoresizingMaskIntoConstraints = false
            wrap.addSubview(note)
            NSLayoutConstraint.activate([
                note.centerYAnchor.constraint(equalTo:l.centerYAnchor),
                note.trailingAnchor.constraint(equalTo:wrap.trailingAnchor,constant:-4),
                note.leadingAnchor.constraint(greaterThanOrEqualTo:l.trailingAnchor,constant:8)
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

    private func makeSettingRow(title: String, subtitle: String? = nil, subtitleView: NSView? = nil,
                                scope: DeviceSetting? = nil, control: NSView) -> NSView {
        let titleLbl = NSTextField(labelWithString: title)
        titleLbl.font = NSFont.systemFont(ofSize: 13, weight: .regular)
        titleLbl.textColor = .labelColor

        let leftStack = NSStackView()
        leftStack.orientation = .vertical
        leftStack.alignment = .leading
        leftStack.spacing = 2
        leftStack.translatesAutoresizingMaskIntoConstraints = false
        if let scope {
            let icon = DeviceSetting.marker(help:scope.help)
            icon.translatesAutoresizingMaskIntoConstraints = false
            icon.widthAnchor.constraint(equalToConstant:14).isActive = true
            icon.heightAnchor.constraint(equalToConstant:14).isActive = true
            let heading = NSStackView(views:[titleLbl,icon])
            heading.orientation = .horizontal
            heading.alignment = .centerY
            heading.spacing = 5
            titleLbl.toolTip = scope.help
            titleLbl.setAccessibilityLabel(title + "，" + DeviceSetting.legend)
            titleLbl.setContentHuggingPriority(.required,for:.horizontal)
            control.setAccessibilityHelp(scope.help)
            if let group = control as? NSStackView {
                for item in group.arrangedSubviews where item is NSControl {
                    item.setAccessibilityHelp(scope.help)
                }
            }
            leftStack.addArrangedSubview(heading)
        } else {
            leftStack.addArrangedSubview(titleLbl)
        }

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
        if control is NSSwitch || control is NSPopUpButton || control is ClosureField {
            control.setAccessibilityLabel(title)
        }
        control.setContentHuggingPriority(.required, for: .horizontal)
        control.setContentCompressionResistancePriority(.required, for: .horizontal)

        let row = NSView()
        row.addSubview(leftStack)
        row.addSubview(control)

        NSLayoutConstraint.activate([
            leftStack.topAnchor.constraint(equalTo: row.topAnchor, constant: 9),
            leftStack.bottomAnchor.constraint(equalTo: row.bottomAnchor, constant: -9),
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

    private func updateSyncState() {
        #if HUB_PREVIEW
        syncState?.stringValue = "2 台在线 · 任意设备均可编辑"
        localStatus?.stringValue = "2 台在线"
        #else
        let shared = mi_desk_role() == Int32(MI_DESK_HOST) || mi_desk_role() == Int32(MI_DESK_FOLLOW)
        let status = String(validatingUTF8:mi_desk_status()) ?? ""
        syncState?.stringValue = status
        let online = (0..<mi_desk_count()).filter { mi_desk_online($0) != 0 }.count
        localStatus?.stringValue = shared && mi_desk_self() >= 0 ? "\(online) 台在线" : "本机"
        #endif
    }

    private func updatePeerUI() {
        guard selectedTab == .link else { return }
        forgetPeer?.isEnabled = !Store.peerPin.isEmpty || Link.online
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
                peerDetailLabel?.stringValue = "在另一台电脑上打开 OrbitHub。"
            } else {
                peerDetailLabel?.stringValue = "等待对方重新上线"
            }
        } else {
            peerDot?.color = .systemGreen
            peerLabel?.stringValue = Link.peerIp
            peerLabel?.textColor = .labelColor
            var parts: [String] = []
            if Link.peerPort != 0 {
                let name = Config.inputs(for:Store.shared).first { $0.code == Link.peerPort }?.short
                    ?? String(format: "0x%02X", Int(Link.peerPort))
                parts.append("对端端口 \(name)")
            }
            if !Link.lastPeerVersion.isEmpty {
                parts.append("v\(Link.lastPeerVersion)")
            }
            peerDetailLabel?.stringValue = parts.isEmpty ? "已连接" : parts.joined(separator: " · ")
        }
    }

    private func recentLog() -> String {
        #if HUB_PREVIEW
        return "暂无诊断日志。"
        #else
        return Log.tail(32)
        #endif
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
        let a = SettingsTheme.alert()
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
        hub?.requestDeskSync()
        updateShelfUI()
    }

    @objc private func doAbout() {
        onAbout()
    }

    @objc private func doUpdate() {
        guard updateProgress == nil, let origin = window else { return }
        updateCurrentUntil = 0
        NSApp.activate(ignoringOtherApps: true)
        updateProgress = "正在检查…"
        Task { @MainActor [weak self] in
            guard let self else { return }
            defer { self.updateProgress = nil }
            var installing = false
            do {
                let info = try await Update.client.check(current: Update.currentVersion)
                guard self.window === origin else { return }
                guard let info else {
                    self.updateCurrentUntil = ProcessInfo.processInfo.systemUptime + 4.5
                    DispatchQueue.main.asyncAfter(deadline:.now()+4.5) { [weak self] in
                        self?.refreshUpdateButton()
                    }
                    return
                }
                let alert = SettingsTheme.alert()
                alert.messageText = "发现新版本 v\(info.version)"
                alert.informativeText = "当前版本 v\(Update.currentVersion)。下载并校验通过后，OrbitHub 将自动更新并重启。"
                if Bundle.main.object(forInfoDictionaryKey: "OrbitHubSigningTeam") == nil {
                    alert.informativeText += "\n\n当前版本使用临时签名。更新后，macOS 可能要求重新允许输入监控或辅助功能。"
                }
                alert.addButton(withTitle: "下载并安装")
                alert.addButton(withTitle: "以后再说")
                guard alert.runModal() == .alertFirstButtonReturn else { return }
                installing = true
                self.updateProgress = "下载并校验…"
                try await Update.install(info)
                NSApp.terminate(nil)
            } catch {
                guard installing || self.window === origin else { return }
                let alert = SettingsTheme.alert()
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
        let directory = URL(fileURLWithPath: Log.path).deletingLastPathComponent()
        try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        NSWorkspace.shared.open(directory)
    }
}
