import Cocoa

// This guide records presentation only. It never stores a presumed macOS grant.
enum Permissions {
    enum Pane: String, CaseIterable {
        case network = "Privacy_LocalNetwork"
        case clipboard = "Privacy_Pasteboard"
        case files = "Privacy_FilesAndFolders"
        case input = "Privacy_ListenEvent"
        case disk = "Privacy_AllFiles"

        var title: String {
            switch self {
            case .network: return "本地网络"
            case .clipboard: return "从其他 App 粘贴"
            case .files: return "文件与文件夹"
            case .input: return "输入监控"
            case .disk: return "完全磁盘访问权限"
            }
        }

        var symbol: String {
            switch self {
            case .network: return "network"
            case .clipboard: return "doc.on.clipboard"
            case .files: return "folder"
            case .input: return "keyboard"
            case .disk: return "internaldrive"
            }
        }

        var detail: String {
            switch self {
            case .network: return "发现其他电脑，联动显示器并同步内容。"
            case .clipboard: return "同步你已开启的图片、文本或文件。"
            case .files: return "暂存或发送文件时，允许访问所在文件夹。"
            case .input: return "按住普通键触边切换，或检测受限的键鼠。"
            case .disk: return "可读取其他 App 的私密数据。普通文件无需开启。"
            }
        }

        var hasSettings: Bool {
            switch self {
            case .network:
                if #available(macOS 15, *) { return true }
            case .clipboard:
                if #available(macOS 15.4, *) { return true }
            default: return true
            }
            return false
        }

        static var modern: Bool {
            if #available(macOS 13, *) { return true }
            return false
        }

        func open(modern: Bool = Pane.modern, using launch: (URL) -> Bool) -> Bool {
            let current = "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension"
            let old = "x-apple.systempreferences:com.apple.preference.security"
            let addresses = modern ? [current + "?" + rawValue, old + "?" + rawValue, current + "?Privacy", old]
                                   : [old + "?" + rawValue, old]
            for address in addresses + ["x-apple.systempreferences:"] {
                if let url = URL(string: address), launch(url) { return true }
            }
            return false
        }
    }

    enum Status: String {
        case connected = "已连接", review = "手动核对", restricted = "访问受限"
        case allowed = "已允许", denied = "已拒绝", system = "系统默认", ask = "每次询问"
        case unavailable = "无需设置", perFolder = "按文件夹", off = "未开启", optional = "可选"

        var color: NSColor {
            switch self {
            case .connected, .allowed: return .systemGreen
            case .restricted, .denied: return .systemRed
            default: return .secondaryLabelColor
            }
        }
    }

    struct History {
        let defaults: UserDefaults
        private let firstRunKey = "OrbitHub.PermissionCheck.presented"

        // Pre-checklist installations also see the unified page exactly once.
        func takeWelcome(installed: Bool) -> Bool {
            guard installed, !defaults.bool(forKey: firstRunKey) else { return false }
            defaults.set(true, forKey: firstRunKey)
            return true
        }

        func takeFailure(_ pane: Pane) -> Bool {
            let key = "PermissionGuide." + pane.rawValue + ".denied"
            guard !defaults.bool(forKey: key) else { return false }
            defaults.set(true, forKey: key)
            return true
        }
    }

    static func status(_ pane: Pane, online: Bool, listening: Bool, clipboard: Status,
                       restricted: Bool, supported: Bool) -> Status {
        guard supported else { return .unavailable }
        switch pane {
        case .network: return online ? .connected : (restricted ? .restricted : .review)
        case .clipboard: return clipboard
        case .input: return listening ? .allowed : .off
        case .files: return restricted ? .restricted : .perFolder
        case .disk: return .optional
        }
    }

    static var clipboardStatus: Status {
        #if HUB_PREVIEW
        return .ask
        #else
        #if compiler(>=6.1)
        if #available(macOS 15.4, *) {
            // Query the policy, never the contents or types on the pasteboard.
            switch NSPasteboard.general.accessBehavior {
            case .alwaysAllow: return .allowed
            case .alwaysDeny: return .denied
            case .ask: return .ask
            case .default: return .system
            @unknown default: return .review
            }
        }
        #endif
        return .review
        #endif
    }

    private static let history = History(defaults: .standard)
    private static let panel = GuidePanel(contentRect: .zero, styleMask: [.titled, .closable],
                                          backing: .buffered, defer: false)
    static var inputChecked: ((Bool) -> Void)?

    static func firstLaunch() {
        let path = Bundle.main.bundleURL
        let installed = !path.path.hasPrefix("/Volumes/") && !path.pathComponents.contains("AppTranslocation")
            && Bundle.main.object(forInfoDictionaryKey: "OrbitHubLegacyUpdate") == nil
        presentWelcome(installed: installed, using: history)
    }

    static func presentWelcome(installed: Bool, using history: History) {
        if history.takeWelcome(installed: installed) { showGuide() }
    }

    static var guideVisible: Bool { panel.isVisible }
    static func showGuide() { panel.show(activate: true) }
    static func reopenIfVisible() -> Bool {
        guard panel.isVisible else { return false }
        showGuide()
        return true
    }

    static func networkChanged() {
        if panel.isVisible { panel.refreshNetwork() }
    }

    static func networkAccessDenied() { report(.network) }
    static func clipboardAccessDenied() { report(.clipboard) }
    static func fileAccessDenied() { report(.files) }
    static func inputAccessDenied() { report(.input) }

    static func report(_ pane: Pane, using log: History = history) {
        // A background failure may update the open page but never take focus
        // from a paste target, or stack dialogs on top of System Settings.
        let first = log.takeFailure(pane)
        guard first || panel.isVisible else { return }
        panel.show(activate: false, blocked: pane)
    }

    private final class GuidePanel: NSPanel {
        private var labels = [Pane: NSTextField]()
        private var blocked = Set<Pane>()
        private let hint = NSTextField(wrappingLabelWithString: "")
        private var path: String {
            Pane.modern ? "系统设置 → 隐私与安全性" : "系统偏好设置 → 安全性与隐私 → 隐私"
        }

        func show(activate: Bool, blocked pane: Pane? = nil) {
            if labels.isEmpty { build() }
            if let pane, !blocked.insert(pane).inserted && isVisible { return }
            if !isVisible { center() }
            refresh()
            if activate {
                NSApp.activate(ignoringOtherApps: true)
                makeKeyAndOrderFront(nil)
            } else if !isVisible {
                orderFrontRegardless()
            }
        }

        override func becomeKey() {
            super.becomeKey()
            if !labels.isEmpty { refresh() }
        }

        override func close() {
            blocked.removeAll()
            super.close()
        }

        func refreshNetwork() {
            if Link.online { blocked.remove(.network) }
            set(.network, Permissions.status(.network, online: Link.online, listening: false,
                clipboard: .review, restricted: blocked.contains(.network), supported: Pane.network.hasSettings))
        }

        private func set(_ pane: Pane, _ state: Status) {
            guard let label = labels[pane], label.stringValue != state.rawValue else { return }
            label.stringValue = state.rawValue
            label.textColor = state.color
            label.setAccessibilityLabel(pane.title + "，" + state.rawValue)
        }

        @objc private func refresh() {
            #if HUB_PREVIEW
            let listening = false
            #else
            let listening = CGPreflightListenEventAccess()
            #endif
            Permissions.inputChecked?(listening)
            let policy = Permissions.clipboardStatus
            for pane in Pane.allCases {
                set(pane, Permissions.status(pane, online: Link.online, listening: listening, clipboard: policy,
                    restricted: blocked.contains(pane), supported: pane.hasSettings))
            }
            hint.stringValue = "未直接跳转时，请到「\(path)」查找对应项目。\n列表中没有 OrbitHub 时，请先使用一次对应功能，或点「＋」添加。"
        }

        @objc private func openPane(_ sender: NSButton) {
            guard let id = sender.identifier, let pane = Pane(rawValue: id.rawValue), pane.hasSettings else { return }
            #if !HUB_PREVIEW
            if pane == .input && !CGPreflightListenEventAccess() {
                // Request only in response to the explicit input-monitoring action.
                _ = CGRequestListenEventAccess()
            }
            #endif
            if pane.open(using: { NSWorkspace.shared.open($0) }) {
                blocked.remove(pane)
            } else {
                hint.stringValue = "请手动打开「\(path) → \(pane.title)」，找到 OrbitHub。"
            }
        }

        @objc private func dismissGuide() { close() }

        private func build() {
            title = "OrbitHub · 权限检查"
            titleVisibility = .hidden
            titlebarAppearsTransparent = true
            hidesOnDeactivate = false
            isReleasedWhenClosed = false
            let width: CGFloat = 510
            let stack = NSStackView()
            stack.orientation = .vertical
            stack.alignment = .leading
            stack.edgeInsets = NSEdgeInsets(top: 4, left: 22, bottom: 20, right: 22)
            stack.spacing = 14
            func add(_ view: NSView) {
                view.translatesAutoresizingMaskIntoConstraints = false
                stack.addArrangedSubview(view)
                view.widthAnchor.constraint(equalToConstant: width).isActive = true
            }

            let mark = NSImage(size: NSSize(width: 34, height: 34), flipped: true) { rect in
                OrbitMark.draw(in: rect, color: .black)
                return true
            }
            mark.isTemplate = true
            let emblem = NSImageView(image: mark)
            emblem.contentTintColor = .labelColor
            let heading = NSTextField(labelWithString: "权限检查")
            heading.font = .systemFont(ofSize: 21, weight: .semibold)
            let caption = NSTextField(labelWithString: "按需要开启，返回 OrbitHub 时会自动复查可检测的权限。")
            caption.font = .systemFont(ofSize: 12)
            caption.textColor = .secondaryLabelColor
            let header = NSStackView(views: [emblem, Self.column(heading, caption), NSView()])
            header.alignment = .centerY
            header.spacing = 12
            add(header)
            stack.setCustomSpacing(18, after: header)

            let standard = CardView()
            for pane in Pane.allCases where pane != .disk { standard.addRow(row(pane)) }
            add(standard)
            let advanced = CardView()
            advanced.addRow(row(.disk))
            add(advanced)

            hint.font = .systemFont(ofSize: 11.5)
            hint.textColor = .secondaryLabelColor
            hint.preferredMaxLayoutWidth = width
            hint.heightAnchor.constraint(equalToConstant: 36).isActive = true
            hint.maximumNumberOfLines = 2
            add(hint)
            let update = NSButton(title: "重新检查", target: self, action: #selector(refresh))
            update.bezelStyle = .rounded
            update.image = NSImage(systemSymbolName: "arrow.clockwise", accessibilityDescription: nil)
            update.imagePosition = .imageLeading
            let done = NSButton(title: "完成", target: self, action: #selector(dismissGuide))
            done.bezelStyle = .rounded
            done.keyEquivalent = "\r"
            done.widthAnchor.constraint(greaterThanOrEqualToConstant: 78).isActive = true
            add(NSStackView(views: [update, NSView(), done]))

            let size = stack.fittingSize
            stack.frame.size = size
            contentView = stack
            setContentSize(size)
        }

        private static func column(_ title: NSTextField, _ detail: NSTextField) -> NSStackView {
            let column = NSStackView(views: [title, detail])
            column.orientation = .vertical
            column.alignment = .leading
            column.spacing = 3
            return column
        }

        private func row(_ pane: Pane) -> NSView {
            let icon = NSImageView()
            icon.image = NSImage(systemSymbolName: pane.symbol, accessibilityDescription: nil)
            icon.symbolConfiguration = .init(pointSize: 16, weight: .regular)
            icon.contentTintColor = pane == .disk ? .secondaryLabelColor : .controlAccentColor
            let title = NSTextField(labelWithString: pane.title)
            title.font = .systemFont(ofSize: 13, weight: .medium)
            let detail = NSTextField(labelWithString: pane.detail)
            detail.font = .systemFont(ofSize: 11.5)
            detail.textColor = .secondaryLabelColor
            let column = Self.column(title, detail)
            let state = NSTextField(labelWithString: "")
            state.font = .systemFont(ofSize: 11.5, weight: .medium)
            state.alignment = .right
            labels[pane] = state
            let control = NSButton(title: "打开设置", target: self, action: #selector(openPane(_:)))
            control.bezelStyle = .rounded
            control.controlSize = .small
            control.isHidden = !pane.hasSettings
            control.identifier = NSUserInterfaceItemIdentifier(pane.rawValue)
            control.setAccessibilityLabel("打开" + pane.title + "设置")
            control.toolTip = path + " → " + pane.title
            let container = NSView()
            for view: NSView in [icon, column, state, control] {
                view.translatesAutoresizingMaskIntoConstraints = false
                container.addSubview(view)
                view.centerYAnchor.constraint(equalTo: container.centerYAnchor).isActive = true
            }
            NSLayoutConstraint.activate([
                container.heightAnchor.constraint(equalToConstant: 58),
                icon.leadingAnchor.constraint(equalTo: container.leadingAnchor, constant: 15),
                icon.widthAnchor.constraint(equalToConstant: 24),
                column.leadingAnchor.constraint(equalTo: icon.trailingAnchor, constant: 11),
                column.trailingAnchor.constraint(lessThanOrEqualTo: state.leadingAnchor, constant: -6),
                state.widthAnchor.constraint(equalToConstant: 64),
                state.trailingAnchor.constraint(equalTo: control.leadingAnchor, constant: -12),
                control.widthAnchor.constraint(equalToConstant: 76),
                control.trailingAnchor.constraint(equalTo: container.trailingAnchor, constant: -12)
            ])
            return container
        }
    }
}
