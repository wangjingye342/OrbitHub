import Cocoa
import ApplicationServices
import IOKit.hidsystem

// Local checklist history and manual notes never grant access to a resource.
enum Permissions {
    enum Pane: String, CaseIterable {
        case network = "Privacy_LocalNetwork"
        case clipboard = "Privacy_Pasteboard"
        case files = "Privacy_FilesAndFolders"
        case input = "Privacy_ListenEvent"
        case accessibility = "Privacy_Accessibility"
        case disk = "Privacy_AllFiles"

        var isOptional: Bool { self == .accessibility || self == .disk }

        var title: String {
            switch self {
            case .network: return "本地网络"
            case .clipboard: return "从其他 App 粘贴"
            case .files: return "文件与文件夹"
            case .input: return "输入监控"
            case .accessibility: return "辅助功能"
            case .disk: return "完全磁盘访问权限"
            }
        }

        var symbol: String {
            switch self {
            case .network: return "network"
            case .clipboard: return "doc.on.clipboard"
            case .files: return "folder"
            case .input: return "keyboard"
            case .accessibility: return "accessibility"
            case .disk: return "internaldrive"
            }
        }

        var detail: String {
            switch self {
            case .network: return "发现其他电脑，联动显示器并同步内容。"
            case .clipboard: return "同步你已开启的图片、文本或文件。"
            case .files: return "暂存或发送文件时，允许访问所在文件夹。"
            case .input: return "按住普通键触边，或访问受保护的键鼠接口。"
            case .accessibility: return "可选。顶边悬停时避开菜单项和状态栏图标。"
            case .disk: return "手动核对后勾选，只记录，不更改系统权限。"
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

        // macOS 27.3 retired the old security?Privacy_AllFiles link.
        static var legacyDiskLink: Bool {
            if #available(macOS 27.3, *) { return false }
            return true
        }

        func open(modern: Bool = Pane.modern, legacyDisk: Bool = Pane.legacyDiskLink,
                  using launch: (URL) -> Bool) -> Bool {
            let current = "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension"
            let old = "x-apple.systempreferences:com.apple.preference.security"
            var addresses = modern ? [current + "?" + rawValue] : []
            if self != .disk || legacyDisk { addresses.append(old + "?" + rawValue) }
            if modern { addresses.append(current + "?Privacy") }
            addresses.append(old)
            for address in addresses + ["x-apple.systempreferences:"] {
                if let url = URL(string: address), launch(url) { return true }
            }
            return false
        }
    }

    enum Status: String {
        case connected = "已连接", review = "手动核对", restricted = "访问受限"
        case allowed = "已允许", denied = "已拒绝", system = "系统默认", ask = "每次询问"
        case unavailable = "无需设置", perFolder = "按文件夹", systemOnly = "系统中查看"
        case optionalOff = "未开启"
        case confirmed = "已确认", covered = "已覆盖"
        case partial = "部分可用", pending = "待复查", unknown = "未确认"

        var color: NSColor {
            switch self {
            case .connected, .allowed: return .systemGreen
            case .confirmed, .covered: return SettingsTheme.accent
            case .partial, .pending: return .systemOrange
            case .restricted, .denied: return .systemRed
            default: return .secondaryLabelColor
            }
        }
    }

    // The settings list can contain an earlier build. Report what this process
    // can do separately from the authorization reported for its identity.
    struct InputAccess: Equatable {
        enum Policy: Equatable { case granted, denied, unknown }
        let policy: Policy
        let canListen: Bool

        var state: Status {
            if canListen { return policy == .granted ? .allowed : .partial }
            switch policy {
            case .granted: return .pending
            case .denied: return .restricted
            case .unknown: return .unknown
            }
        }

        var detail: String {
            let hid: String
            switch policy {
            case .granted: hid = "通过"
            case .denied: hid = "受限"
            case .unknown: hid = "未确认"
            }
            let keys = canListen ? "可用" : "未就绪"
            return "当前副本 · 按键监听\(keys) · 键鼠权限预检\(hid)"
        }

        // An alternative way to check a key does not grant access to a HID interface.
        // Register the running app with the same HID service even when an
        // older entry is denied. This action alone never clears a decision.
        var shouldRequest: Bool { policy != .granted }
        var canRepair: Bool { policy == .denied }

        func guidance(relaunched: Bool, deviceDenied: Bool = false) -> String {
            if policy == .granted {
                if canListen {
                    return "要核对键鼠和通道，请在「键鼠切换」中点「检测设备」。"
                }
                return "输入监控已授权。请离开密码框，等待普通键监听恢复。\n自动触边无需普通键监听。可在「键鼠切换」中点「检测设备」。"
            }
            let first = deviceDenied ? "上次访问键鼠受限。" : ""
            let settings = first + "点「打开设置」允许输入监控，返回后会自动复查。"
            if canRepair {
                let action = relaunched ? "仍受限时，用「在访达中显示」核对副本，再点「重新授权」。"
                                        : "若开关已打开仍受限，可点「重新授权」。仅在系统提示时重开应用。"
                return settings + "\n" + action
            }
            return settings + "\n若列表中没有应用，点「在访达中显示」，将当前副本拖入列表。"
        }
    }

    #if HUB_PREVIEW
    static var previewAccess = InputAccess(policy: .granted, canListen: false)
    static var previewAccessibility = false
    static var previewInstalled = true
    #endif

    // Menu hit-testing is optional and independent of Input Monitoring.
    // Only check this process's current trust. Never ask for consent here.
    static var accessibilityTrusted: Bool {
        #if HUB_PREVIEW
        return previewAccessibility
        #else
        return AXIsProcessTrusted()
        #endif
    }

    static var inputAccess: InputAccess {
        #if HUB_PREVIEW
        return previewAccess
        #else
        // Both checks are non-interactive. Don't create event taps or query
        // any key states, input devices or the privacy database to test access.
        let access = IOHIDCheckAccess(kIOHIDRequestTypeListenEvent)
        let policy: InputAccess.Policy
        if access == kIOHIDAccessTypeGranted { policy = .granted }
        else if access == kIOHIDAccessTypeDenied { policy = .denied }
        else { policy = .unknown }
        return InputAccess(policy: policy, canListen: CGPreflightListenEventAccess())
        #endif
    }

    struct History {
        let defaults: UserDefaults
        private let firstRunKey = "OrbitHub.PermissionCheck.presented"
        private let diskKey = "OrbitHub.PermissionCheck.manualDiskConfirmation"

        enum DiskNote { case none, previous, confirmed }

        // Keep the manual note across compatible updates. An old version/path
        // pair doesn't prove signing continuity. Don't discard it on launch or
        // let opening another copy turn it into a system authorization.
        func diskNote(identity: String? = Update.currentIdentity,
                      path: String = Bundle.main.bundlePath) -> DiskNote {
            guard let saved = defaults.stringArray(forKey: diskKey),
                  saved.count >= 2, saved[1] == path else { return .none }
            guard let identity, !identity.isEmpty, saved == ["dr1",path,identity] else { return .previous }
            return .confirmed
        }

        func setDiskConfirmed(_ value: Bool, identity: String? = Update.currentIdentity,
                              path: String = Bundle.main.bundlePath) {
            if value { defaults.set(["dr1",path,identity ?? ""], forKey: diskKey) }
            else { defaults.removeObject(forKey: diskKey) }
        }

        private var inputKey: String { "PermissionGuide." + Pane.input.rawValue + ".denied" }

        func observeInput(_ access: InputAccess) {
            if access.policy == .granted && defaults.object(forKey:inputKey) != nil {
                defaults.removeObject(forKey:inputKey)
            }
        }

        // Pre-checklist installations also see the unified page exactly once.
        func takeWelcome(installed: Bool) -> Bool {
            guard installed, !defaults.bool(forKey: firstRunKey) else { return false }
            defaults.set(true, forKey: firstRunKey)
            return true
        }

        func takeFailure(_ pane: Pane) -> Bool {
            let key = "PermissionGuide." + pane.rawValue + ".denied"
            if pane == .input {
                // Both legacy booleans and previous release strings mean
                // the guide was already shown for this unresolved denial.
                guard defaults.object(forKey:key) == nil else { return false }
                defaults.set(true,forKey:key)
                return true
            }
            guard !defaults.bool(forKey: key) else { return false }
            defaults.set(true, forKey: key)
            return true
        }
    }

    static func networkStatus(online: Bool, restricted: Bool, supported: Bool) -> Status {
        guard supported else { return .unavailable }
        return online ? .connected : (restricted ? .restricted : .review)
    }

    static func fileStatus(restricted: Bool, diskConfirmed: Bool) -> Status {
        restricted ? .restricted : (diskConfirmed ? .covered : .perFolder)
    }

    static func status(_ pane: Pane, online: Bool, input: InputAccess, clipboard: Status,
                       restricted: Bool, supported: Bool, diskConfirmed: Bool = false) -> Status {
        guard supported else { return .unavailable }
        switch pane {
        case .network: return networkStatus(online: online, restricted: restricted, supported: supported)
        case .clipboard: return clipboard
        // Earlier device failures belong in the hint, not in a fresh preflight.
        case .input: return input.state
        case .accessibility: return accessibilityTrusted ? .allowed : .optionalOff
        case .files: return fileStatus(restricted: restricted, diskConfirmed: diskConfirmed)
        // No public grant query for ordinary apps. Never probe someone
        // else's private files or infer a grant from a successful copy.
        case .disk: return diskConfirmed ? .confirmed : .systemOnly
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
    #if HUB_PREVIEW
    static var diskNote = History.DiskNote.none
    #else
    private static var diskNote: History.DiskNote {
        get { history.diskNote() }
        set { history.setDiskConfirmed(newValue == .confirmed) }
    }
    #endif
    private static let panel = GuidePanel(contentRect: .zero, styleMask: [.titled, .closable],
                                          backing: .buffered, defer: false)
    static var inputChecked: ((InputAccess) -> Void)?

    static let recheckArgument = "--orbit-check-permissions"
    private static let requestArgument = "--orbit-request-input"
    private static let resetFailedArgument = "--orbit-input-reset-failed"
    private static var relaunched = false
    private static var resetFailed = false

    static func installedCopy(_ path: URL, legacy: Bool) -> Bool {
        path.pathExtension == "app" && !legacy && !path.path.hasPrefix("/Volumes/")
            && !path.pathComponents.contains("AppTranslocation")
    }

    private static var installed: Bool {
        installedCopy(Bundle.main.bundleURL,
                      legacy: Bundle.main.object(forInfoDictionaryKey: "OrbitHubLegacyUpdate") != nil)
    }

    // A second copy may have replaced the bundle while a permission prompt
    // or a restart confirmation was open. In that case keep this app running.
    struct RunningFile: Equatable {
        let url: URL
        let volume, inode: UInt64

        init?(_ executable: URL?) {
            let fm = FileManager.default
            guard let executable, fm.isExecutableFile(atPath: executable.path),
                  let info = try? fm.attributesOfItem(atPath: executable.path),
                  let volume = info[.systemNumber] as? NSNumber,
                  let inode = info[.systemFileNumber] as? NSNumber else { return nil }
            self.url = executable
            self.volume = volume.uint64Value
            self.inode = inode.uint64Value
        }
    }
    private static var launchFile: RunningFile?

    static func firstLaunch(resumingProbe: Bool = false, installed: Bool = installed,
                            arguments args: [String] = CommandLine.arguments) {
        launchFile = RunningFile(Bundle.main.executableURL)
        relaunched = args.contains(recheckArgument)
        // Returning from System Settings may already have activated the
        // grant. Only a previously requested, read-only probe may resume.
        if installed && (relaunched || resumingProbe) {
            let access = checkInput()
            if access.policy == .granted {
                inputChecked?(access)
                return
            }
            // A pending Detect can outlive several ordinary launches.
            // Only an explicit restart from the panel should reopen it.
            guard relaunched else { return }
            resetFailed = args.contains(resetFailedArgument)
            showGuide()
            #if !HUB_PREVIEW
            // These flags can only request the macOS consent UI. Resetting a grant
            // always requires a separate, local confirmation in the running app.
            if !resetFailed && args.contains(requestArgument) {
                DispatchQueue.main.async {
                    guard panel.isVisible else { return }
                    panel.requestInputIfNeeded(afterReset:true)
                }
            }
            #endif
        } else {
            presentWelcome(installed: installed, using: history)
        }
    }

    // Launch Services must reopen this exact bundle after our single instance
    // is gone. The shell is constant, with the path passed as one argument.
    static func relaunchTask(app: URL, pid: Int32, opener: String = "/usr/bin/open",
                             resetTool: String? = nil) -> Process {
        let task = Process()
        task.executableURL = URL(fileURLWithPath: "/bin/sh")
        let waitForExit = """
        n=0
        while kill -0 "$1" 2>/dev/null; do
            n=$((n + 1))
            [ "$n" -lt 200 ] || exit 1
            /bin/sleep 0.1
        done
        if [ -n "$5" ]; then
            # Only this user's ListenEvent record for the installed OrbitHub.
            if "$5" reset ListenEvent cn.monitorinput.switcher; then
                exec "$2" "$3" --args "$4" "$6"
            else
                exec "$2" "$3" --args "$4" "$7"
            fi
        fi
        exec "$2" "$3" --args "$4"
        """
        task.arguments = ["-c", waitForExit, "OrbitHub", String(pid), opener, app.path, recheckArgument,
                          resetTool ?? "", requestArgument, resetFailedArgument]
        return task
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

    static func refreshIfVisible() -> Bool {
        guard panel.isVisible else { return false }
        panel.refresh(recheck: true)
        return true
    }

    static func networkChanged() {
        if panel.isVisible { panel.refreshNetwork() }
    }

    static func networkAccessDenied() { report(.network) }
    static func clipboardAccessDenied() { report(.clipboard) }
    static func fileAccessDenied() { report(.files) }
    // A grant can take effect while the guide is closed. Clear the old
    // reminder on the next ordinary handoff check, too.
    static func checkInput() -> InputAccess {
        let access = inputAccess
        #if !HUB_PREVIEW
        history.observeInput(access)
        #endif
        return access
    }

    static func inputAccessDenied(_ summary:String, testing:Bool, using log:History = history) {
        // An automatic gesture already has a brief HUD. Don't open a second
        // window or consume the first manual Detect reminder in the background.
        if testing { report(.input, using:log) }
        else if panel.isVisible { panel.show(activate:false,blocked:.input) }
        if panel.isVisible {
            panel.setCaption((testing ? "设备检测 · " : "未切换 · ") + summary)
        }
    }
    static func probeFinished(_ message: String) {
        if panel.isVisible { panel.setCaption("键鼠复测 · " + message) }
    }

    static func report(_ pane: Pane, using log: History = history) {
        // A background failure may update the open page but never take focus
        // from a paste target, or stack dialogs on top of System Settings.
        let first = log.takeFailure(pane)
        guard first || panel.isVisible else {
            if pane == .files { panel.rememberFileDenial() }
            return
        }
        panel.show(activate: false, blocked: pane)
    }

    private final class GuidePanel: NSPanel {
        private var labels = [Pane: NSTextField]()
        private var details = [Pane: NSTextField]()
        private let diskCheck = NSButton(checkboxWithTitle: "我已开启", target: nil, action: nil)
        private var blocked = Set<Pane>()
        private let hint = NSTextField(wrappingLabelWithString: "")
        private var path: String {
            Pane.modern ? "系统设置 → 隐私与安全性" : "系统偏好设置 → 安全性与隐私 → 隐私"
        }

        func show(activate: Bool, blocked pane: Pane? = nil) {
            if labels.isEmpty { build() }
            if let pane, !blocked.insert(pane).inserted && isVisible {
                if pane == .input && lastChecks?.input != Permissions.inputAccess { refresh() }
                return
            }
            if !isVisible { center() }
            refresh()
            if activate {
                NSApp.activate(ignoringOtherApps: true)
                makeKeyAndOrderFront(nil)
            } else if !isVisible {
                orderFrontRegardless()
            }
            watchPermissions()
        }

        override func becomeKey() {
            super.becomeKey()
            if !labels.isEmpty { refresh(recheck: true) }
        }

        override func close() {
            // A later manual repair remains possible. Closing the window
            // doesn't undo a restart already performed by this session.
            Permissions.resetFailed = false
            // Opening settings or dismissing the panel cannot prove that a
            // refused file became readable. Keep that fact for this run.
            blocked.formIntersection([.files])
            stopWatchingPermissions()
            waitingForConsent = false
            caption.stringValue = "返回 OrbitHub 时会自动复查可检测的权限。"
            super.close()
        }

        func refreshNetwork() {
            if Link.online { blocked.remove(.network) }
            set(.network, Permissions.networkStatus(online: Link.online, restricted: blocked.contains(.network),
                                                    supported: Pane.network.hasSettings))
        }

        func rememberFileDenial() { blocked.insert(.files) }

        @objc private func confirmDisk(_ sender: NSButton) {
            Permissions.diskNote = sender.state == .on ? .confirmed : .none
            refreshFiles()
            if let files = labels[.files] {
                NSAccessibility.post(element: files, notification: .valueChanged)
            }
        }

        private func refreshFiles() {
            let note = Permissions.diskNote
            let confirmed = note == .confirmed
            diskCheck.state = confirmed ? .on : .off
            diskCheck.title = confirmed ? Status.confirmed.rawValue : "我已开启"
            diskCheck.setAccessibilityLabel(confirmed ? "完全磁盘访问权限已手动确认，取消勾选可撤销记录"
                                                      : "我已在系统设置中核对并开启完全磁盘访问权限")
            switch note {
            case .none: details[.disk]?.stringValue = Pane.disk.detail
            case .previous: details[.disk]?.stringValue = "曾手动确认。请核对当前副本的系统开关。"
            case .confirmed: details[.disk]?.stringValue = "已手动确认。取消勾选只清除本机记录。"
            }
            let denied = blocked.contains(.files)
            let state = Permissions.fileStatus(restricted: denied, diskConfirmed: confirmed)
            set(.files, state)
            switch state {
            case .covered: details[.files]?.stringValue = "完全磁盘访问权限已覆盖此项（手动确认）。"
            case .restricted: details[.files]?.stringValue = "上次访问文件被拒，请核对该文件的读写权限。"
            default: details[.files]?.stringValue = Pane.files.detail
            }
        }

        private func set(_ pane: Pane, _ state: Status) {
            guard let label = labels[pane], label.stringValue != state.rawValue else { return }
            label.stringValue = state.rawValue
            label.textColor = state.color
            label.setAccessibilityLabel(pane.title + "，" + state.rawValue)
        }

        // The user can grant several permissions without leaving Settings.
        // Observe only public authorization states, never events, devices,
        // pasteboard contents or private files.
        private struct Checks: Equatable {
            let input = Permissions.checkInput()
            let accessibility = Permissions.accessibilityTrusted
            let clipboard = Permissions.clipboardStatus
        }
        private var lastChecks: Checks?
        private var permissionWatch: Timer?
        private func stopWatchingPermissions() {
            permissionWatch?.invalidate()
            permissionWatch = nil
        }
        private func watchPermissions() {
            stopWatchingPermissions()
            let end = ProcessInfo.processInfo.systemUptime + 120
            let timer = Timer(timeInterval:1, repeats:true) { [weak self] timer in
                guard let self, self.isVisible, ProcessInfo.processInfo.systemUptime < end else {
                    timer.invalidate()
                    return
                }
                let checks = Checks()
                if checks != self.lastChecks { self.refresh(checks, recheck:false) }
            }
            timer.tolerance = 0.15
            permissionWatch = timer
            RunLoop.main.add(timer,forMode:.common)
        }
        private var waitingForConsent = false
        func setCaption(_ text:String) {
            caption.stringValue = text
            NSAccessibility.post(element: caption, notification: .valueChanged)
        }

        private let caption = NSTextField(labelWithString: "返回 OrbitHub 时会自动复查可检测的权限。")
        private let restart = NSButton(title: "重启复查…", target: nil, action: nil)
        private let repair = NSButton(title: "重新授权…", target: nil, action: nil)

        func refresh(recheck: Bool = false) {
            refresh(Checks(), recheck:recheck)
        }
        private func refresh(_ checks: Checks, recheck: Bool) {
            let input = checks.input
            lastChecks = checks
            // A declined prompt can leave the panel waiting indefinitely.
            // Returning from System Settings and explicit rechecks may
            // reveal the repair action. A background poll must not assume
            // a pending prompt was dismissed. Neither path requests access.
            if recheck && input.canRepair { waitingForConsent = false }
            if input.policy == .granted {
                Permissions.resetFailed = false
                waitingForConsent = false
                if blocked.remove(.input) != nil {
                    setCaption("输入监控已授权，请复查键鼠通道。")
                }
            }
            Permissions.inputChecked?(input)
            details[.input]?.stringValue = input.detail
            refreshFiles()
            set(.accessibility, checks.accessibility ? .allowed : .optionalOff)
            for pane in Pane.allCases where pane != .files && pane != .disk && pane != .accessibility {
                set(pane, Permissions.status(pane, online: Link.online, input: input, clipboard: checks.clipboard,
                    restricted: blocked.contains(pane), supported: pane.hasSettings))
            }
            #if HUB_PREVIEW
            let installed = Permissions.previewInstalled
            #else
            let installed = Permissions.installed
            #endif
            restart.isHidden = !installed || !input.shouldRequest || Permissions.relaunched || waitingForConsent
            repair.isHidden = !installed || !input.canRepair || Permissions.resetFailed || waitingForConsent
            if !installed {
                hint.stringValue = "请将 OrbitHub 拖入「应用程序」，退出当前副本后再从那里打开。"
            } else if Permissions.resetFailed {
                hint.stringValue = "无法重置输入监控。点「在访达中显示」，在系统设置中仅移除 OrbitHub，\n再添加当前副本，按系统提示重新打开。"
            } else if waitingForConsent {
                hint.stringValue = "请在「输入监控」允许 OrbitHub，仅在系统提示时重开应用。\n若列表中没有应用，点「在访达中显示」，将当前副本拖入列表。"
            } else {
                hint.stringValue = input.guidance(relaunched: Permissions.relaunched,
                                                  deviceDenied: blocked.contains(.input))
            }
        }

        @objc private func recheck() {
            refresh(recheck: true)
            let time = DateFormatter.localizedString(from: Date(), dateStyle: .none, timeStyle: .medium)
            setCaption("已于 \(time) 复查可检测的权限。")
        }

        @objc private func locateApp() {
            #if !HUB_PREVIEW
            NSWorkspace.shared.activateFileViewerSelecting([Bundle.main.bundleURL])
            #endif
        }

        @objc private func restartApp() { confirmRestart(repairInput: false) }
        @objc private func repairInputAccess() { confirmRestart(repairInput: true) }

        private func confirmRestart(repairInput: Bool) {
            #if !HUB_PREVIEW
            guard Permissions.installed, attachedSheet == nil else { return }
            // The user might have granted access in System Settings just
            // before clicking, or while the confirmation sheet was up.
            refresh()
            guard !(repairInput ? repair.isHidden : restart.isHidden) else { return }
            let alert = SettingsTheme.alert()
            if repairInput {
                alert.messageText = "重新申请 OrbitHub 的输入监控权限？"
                alert.informativeText = "请等文件传输完成再继续。OrbitHub 将退出，只重置本账户下它的输入监控记录（含同标识的旧版），随后重新打开。其他权限和设置不变。\n\n重开后，请在系统中允许输入监控。"
                alert.addButton(withTitle: "取消")
                alert.addButton(withTitle: "重置并重开")
                alert.buttons[0].keyEquivalent = "\u{1b}"
                alert.buttons[1].keyEquivalent = ""
            } else {
                alert.messageText = "重启 OrbitHub 并检查权限？"
                alert.informativeText = "正在进行的传输可能中断。请等传输完成后再重启。应用会自动回到此页。"
                alert.addButton(withTitle: "重启 OrbitHub")
                alert.addButton(withTitle: "取消")
            }
            alert.beginSheetModal(for: self) { [weak self] response in
                guard response == (repairInput ? .alertSecondButtonReturn : .alertFirstButtonReturn),
                      let self else { return }
                self.refresh()
                guard !(repairInput ? self.repair.isHidden : self.restart.isHidden) else { return }
                guard Bundle.main.bundleIdentifier == "cn.monitorinput.switcher",
                      let original = Permissions.launchFile,
                      original == Permissions.RunningFile(Bundle.main.executableURL) else {
                    self.hint.stringValue = "无法核对应用位置，已取消重启。请在访达中确认 OrbitHub 的位置。"
                    return
                }
                do {
                    let task = Permissions.relaunchTask(app: Bundle.main.bundleURL,
                        pid: ProcessInfo.processInfo.processIdentifier,
                        resetTool: repairInput ? "/usr/bin/tccutil" : nil)
                    try task.run()
                    NSApp.terminate(nil)
                } catch {
                    self.hint.stringValue = "无法自动重启。请在「通用」中退出 OrbitHub，再从「应用程序」打开。"
                }
            }
            #endif
        }

        func requestInputIfNeeded(afterReset: Bool = false) {
            let initial = Permissions.inputAccess
            guard initial.shouldRequest else { refresh(); return }
            // Request on the installed app itself. System Settings owns consent.
            // An old denial should not hide the explicit reauthorization action.
            waitingForConsent = afterReset || initial.policy == .unknown
            #if !HUB_PREVIEW
            _ = IOHIDRequestAccess(kIOHIDRequestTypeListenEvent)
            #endif
            refresh()
            #if !HUB_PREVIEW
            if Permissions.inputAccess.policy != .granted { showSystemSettings(.input) }
            #endif
        }

        @objc private func openPane(_ sender: NSButton) {
            guard let id = sender.identifier, let pane = Pane(rawValue: id.rawValue), pane.hasSettings else { return }
            if pane == .input && Permissions.inputAccess.shouldRequest {
                requestInputIfNeeded()
            } else {
                showSystemSettings(pane)
            }
        }

        func showSystemSettings(_ pane: Pane) {
            if pane.open(using: { NSWorkspace.shared.open($0) }) {
                if pane != .input && pane != .files { blocked.remove(pane) }
                watchPermissions()
            } else {
                hint.stringValue = "请手动打开「\(path) → \(pane.title)」，找到 OrbitHub。"
            }
        }

        @objc private func dismissGuide() { close() }

        private func build() {
            SettingsTheme.apply(to:self)
            title = "OrbitHub · 权限检查"
            titleVisibility = .hidden
            titlebarAppearsTransparent = true
            hidesOnDeactivate = false
            isReleasedWhenClosed = false
            let width: CGFloat = 510
            let stack = NSStackView()
            stack.wantsLayer = true
            stack.layer?.backgroundColor = SettingsTheme.background.cgColor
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
            caption.font = .systemFont(ofSize: 12)
            caption.textColor = .secondaryLabelColor
            let header = NSStackView(views: [emblem, Self.column(heading, caption), NSView()])
            header.alignment = .centerY
            header.spacing = 12
            add(header)
            stack.setCustomSpacing(18, after: header)

            let standard = CardView()
            for pane in Pane.allCases where !pane.isOptional { standard.addRow(row(pane)) }
            add(standard)
            let advanced = CardView()
            for pane in Pane.allCases where pane.isOptional { advanced.addRow(row(pane)) }
            add(advanced)

            hint.font = .systemFont(ofSize: 11.5)
            hint.textColor = .secondaryLabelColor
            hint.preferredMaxLayoutWidth = width
            hint.heightAnchor.constraint(equalToConstant: 36).isActive = true
            hint.maximumNumberOfLines = 2
            add(hint)
            let update = NSButton(title: "重新检查", target: self, action: #selector(recheck))
            update.bezelStyle = .rounded
            update.image = NSImage(systemSymbolName: "arrow.clockwise", accessibilityDescription: nil)
            update.imagePosition = .imageLeading
            let done = NSButton(title: "完成", target: self, action: #selector(dismissGuide))
            done.bezelStyle = .rounded
            done.keyEquivalent = "\r"
            done.widthAnchor.constraint(greaterThanOrEqualToConstant: 78).isActive = true
            let locate = NSButton(title: "在访达中显示", target: self, action: #selector(locateApp))
            locate.toolTip = "定位当前运行的 OrbitHub，方便核对系统设置中的应用"
            restart.target = self
            restart.action = #selector(restartApp)
            restart.toolTip = "退出并重新打开当前的 OrbitHub，再次检查输入监控"
            repair.target = self
            repair.action = #selector(repairInputAccess)
            repair.toolTip = "确认后只重置 OrbitHub 的输入监控记录，再由你授权"
            let actions = NSStackView(views: [update, restart, repair, locate, NSView(), done])
            actions.spacing = 8
            add(actions)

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
            icon.contentTintColor = pane.isOptional ? .secondaryLabelColor : SettingsTheme.accent
            let title = NSTextField(labelWithString: pane.title)
            title.font = .systemFont(ofSize: 13, weight: .medium)
            let detail = NSTextField(labelWithString: pane.detail)
            details[pane] = detail
            if pane == .input {
                detail.toolTip = pane.detail + "\n" + Bundle.main.bundlePath
            }
            detail.font = .systemFont(ofSize: 11.5)
            detail.textColor = .secondaryLabelColor
            let column = Self.column(title, detail)
            let state: NSView
            if pane == .disk {
                diskCheck.identifier = NSUserInterfaceItemIdentifier("diskConfirmation")
                diskCheck.controlSize = .small
                diskCheck.target = self
                diskCheck.action = #selector(confirmDisk(_:))
                diskCheck.toolTip = "只在本机记录你已核对当前版本和路径的完全磁盘访问权限，不更改系统权限。取消勾选可撤销记录。"
                diskCheck.setAccessibilityHelp(diskCheck.toolTip)
                state = diskCheck
            } else {
                let label = NSTextField(labelWithString: "")
                label.font = .systemFont(ofSize: 11.5, weight: .medium)
                label.alignment = .right
                labels[pane] = label
                state = label
            }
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
                state.widthAnchor.constraint(equalToConstant: pane == .disk ? 80 : 64),
                state.trailingAnchor.constraint(equalTo: control.leadingAnchor, constant: -12),
                control.widthAnchor.constraint(equalToConstant: 76),
                control.trailingAnchor.constraint(equalTo: container.trailingAnchor, constant: -12)
            ])
            return container
        }
    }
}
