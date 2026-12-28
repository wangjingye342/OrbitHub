// Offscreen AppKit smoke test, appended to the types in main.swift by CI.
// Uses sample devices and never starts the app delegate or DDC service.
let app = NSApplication.shared
precondition(mi_hdr_read(0) == -1 && mi_hdr_write(0, 1) == 0)

// Export only the standard colour profile. A caching bitmap can carry
// calibration and display identity from the developer's physical monitor.
extension NSBitmapImageRep {
    func previewPNG() throws -> Data {
        guard let converted = converting(to:.sRGB,renderingIntent:.default),
              let png = converted.representation(using:.png,properties:[:])
        else { throw CocoaError(.fileWriteUnknown) }
        return png
    }
}

// Synthetic hook metadata only. No real agent, speech, clipboard or user
// preferences are accessed by this target.
do {
    func hook(_ values: [String:Any], _ agent:String = "codex", titles:Bool = true,
              label:String = "") -> AgentVoiceEvent? {
        AgentVoiceEvent.hook(agent, data:try! JSONSerialization.data(withJSONObject:values),
                             label:label, titles:titles)
    }
    let complete:[String:Any] = ["hook_event_name":"Stop","session_id":"s1","turn_id":"t1",
        "thread_title":"OrbitHub", "last_assistant_message":"PRIVATE", "prompt":"PRIVATE"]
    let event = hook(complete)!
    precondition(event.phrase(titles:true) == "Codex，OrbitHub，任务已完成")
    precondition(hook(complete,titles:false)?.title == "")
    precondition(hook(complete,label:"工作区")?.title == "工作区")
    precondition(hook(["hook_event_name":"Stop","agent_id":"child"]) == nil)
    precondition(hook(["hook_event_name":"SubagentStop"]) == nil)
    precondition(hook(["hook_event_name":"Stop","stop_hook_active":true]) == nil)
    precondition(hook(["hook_event_name":"Stop","error":"PRIVATE"]) == nil)
    precondition(hook(["hook_event_name":"AfterAgent","prompt_response":"PRIVATE"],"gemini")?.title == "")
    precondition(hook(["hook_event_name":"Notification","notification_type":"idle_prompt"],"claude") == nil)
    let prompt = hook(["hook_event_name":"Notification","notification_type":"permission_prompt"],"claude")!
    precondition(prompt.phrase(titles:false) == "Claude，需要你确认")
    precondition(hook(["hook_event_name":"PermissionRequest"])?.event == .attention)
    precondition(hook(["hook_event_name":"PermissionRequest","title":"PRIVATE"])?.title == "")
    precondition(hook(["hook_event_name":"Notification","notification_type":"permission_prompt","title":"PRIVATE"],"claude")?.title == "")
    precondition(hook(["hook_event_name":"Notification","notification_type":"ToolPermission"],"gemini")?.event == .attention)
    precondition(hook(["hook_event_name":"AfterAgent","prompt_id":"g2"],"gemini")?.id == "g2")
    precondition(hook(["hook_event_name":"Stop","session_title":"a\nb"])?.title == "")
    precondition(hook(["hook_event_name":"StopFailure"],"claude")?.event == .failed)
    var gravity:[String:Any] = ["hookEventName":"Stop","conversationId":"a","fullyIdle":false]
    precondition(hook(gravity,"antigravity") == nil)
    gravity["fullyIdle"] = true
    gravity["rootConversationId"] = "b"
    precondition(hook(gravity,"antigravity") == nil)
    gravity["rootConversationId"] = "a"
    gravity["terminationReason"] = "USER_CANCELED"
    precondition(hook(gravity,"antigravity") == nil)
    gravity["terminationReason"] = "MAX_INVOCATIONS"
    precondition(hook(gravity,"antigravity")?.event == .failed)
    gravity["terminationReason"] = "NO_TOOL_CALL"
    precondition(hook(gravity,"antigravity")?.event == .complete)
    precondition(AgentVoiceEvent(agent:"dsh",event:"failed",title:"<speak>PRIVATE</speak>")?.phrase(titles:true) == "DSH，任务失败")
    precondition(AgentVoiceEvent(agent:"other",event:"complete") == nil)
    precondition(AgentVoiceEvent(agent:"codex",event:"message") == nil)
    precondition(AgentVoiceEvent.hook("codex",data:Data(count:AgentVoiceEvent.hookLimit+1),titles:true) == nil)
    precondition(AgentVoiceCommand.example(path:"/A' B",agent:"gemini") == "'/A'\\'' B' --agent-hook gemini")
    var recent = AgentVoiceRecent()
    precondition(recent.accept(event,now:0) && !recent.accept(event,now:1))
    precondition(recent.accept(hook(["hook_event_name":"Stop","session_id":"s1","turn_id":"t2"])!,now:1))
    precondition(recent.accept(event,now:125))
    let gravityTurn = hook(gravity,"antigravity")!
    precondition(recent.accept(gravityTurn,now:126))
    precondition(!recent.accept(AgentVoiceEvent(agent:"antigravity",event:"complete",id:"a:3")!,now:127))
    precondition(recent.accept(gravityTurn,now:129))
    var paired = AgentVoiceRecent()
    gravity["error"] = ""
    gravity["continuationActive"] = true
    gravity["terminationReason"] = "TERMINAL_CUSTOM_HOOK"
    precondition(hook(gravity,"antigravity")?.event == .complete)
    precondition(paired.accept(hook(gravity,"antigravity")!,now:0))
    gravity["last_user_input_step_index"] = 3
    let mirrored = hook(gravity,"antigravity")!
    precondition(mirrored.id == "a:3" && !paired.accept(mirrored,now:1))
    gravity["last_user_input_step_index"] = 4
    precondition(paired.accept(hook(gravity,"antigravity")!,now:1.1))
    precondition(!paired.accept(mirrored,now:20))
    // An anonymous completion paired with the side task cannot also consume
    // the main task. Replaying either identified turn must remain silent.
    var anonymous = AgentVoiceRecent()
    let noID = AgentVoiceEvent(agent:"codex",event:"complete")!
    let side = AgentVoiceEvent(agent:"codex",event:"complete",id:"side")!
    let main = AgentVoiceEvent(agent:"codex",event:"complete",id:"main")!
    precondition(anonymous.accept(noID,now:0) && !anonymous.accept(noID,now:0.05))
    precondition(!anonymous.accept(side,now:0.1) && anonymous.accept(main,now:0.2))
    precondition(!anonymous.accept(side,now:8) && !anonymous.accept(main,now:8))
    var reverse = AgentVoiceRecent()
    precondition(reverse.accept(side,now:0) && !reverse.accept(noID,now:0.1))
    precondition(reverse.accept(main,now:0.2) && !reverse.accept(noID,now:0.3))
    gravity["fully_idle"] = false
    precondition(hook(gravity,"antigravity") == nil)
    gravity["fully_idle"] = true
    gravity["error"] = "PRIVATE"
    precondition(hook(gravity,"antigravity") == nil)

    var clients = AgentVoiceSources()
    precondition(clients.update(1) == "Codex 可用 · Antigravity 未检测到")
    precondition(clients.update(3) == "Codex 可用 · Antigravity 可用")
    for _ in 0..<2 { precondition(clients.update(2) == "Codex 可用 · Antigravity 可用") }
    precondition(clients.update(2) == "Codex 未检测到 · Antigravity 可用")
    precondition(clients.update(3) == "Codex 可用 · Antigravity 可用")

    var active = AgentVoiceSources()
    precondition(active.update(3,clients:2) == "Codex 可用 · Antigravity IDE 可读")
    for _ in 0..<2 { precondition(active.update(3,clients:1).contains("App/IDE 可读")) }
    precondition(active.update(3,clients:1) == "Codex 可用 · Antigravity App 可读")
    precondition(active.update(3,clients:7).contains("App/IDE/CLI 可读"))

    // Enqueue repeated turns from one session without speaking. Simulate
    // recovery after the first delegate stalls and reject its late timeout.
    var playback = AgentSpeechQueue()
    var repeated = AgentVoiceRecent()
    for i in 0..<20 {
        var next = complete
        next["turn_id"] = "turn-\(i)"
        let request = hook(next)!
        precondition(repeated.accept(request,now:0))
        precondition(!repeated.accept(request,now:0.1))
        playback.enqueue(request,example:false,now:0)
    }
    for i in 0..<20 {
        let active = playback.start(now:Double(i))
        precondition(active?.event.id == "turn-\(i)")
        precondition(playback.start(now:Double(i)) == nil)
        let number = playback.serial
        precondition(playback.finish(number-1) == nil)
        precondition(playback.finish(number)?.event.id == active?.event.id)
    }
    precondition(playback.start(now:21) == nil)
    playback.enqueue(event,example:false,now:1)
    precondition(playback.start(now:121) == nil)
    playback.enqueue(event,example:false,now:122)
    playback.reset()
    precondition(playback.start(now:123) == nil)

    // Changing what may be spoken must never clear the following main task.
    let named = AgentVoiceEvent(agent:"codex",event:"complete",title:"测试",id:"named")!
    playback.enqueue(named,example:false,now:124)
    playback.enqueue(prompt,example:false,now:124)
    playback.enqueue(main,example:false,now:124)
    playback.enqueue(named,example:true,now:124)
    precondition(playback.start(now:124)?.event == named)
    let superseded = playback.serial
    precondition(playback.restrictContent(titles:false,attention:false))
    precondition(playback.start(now:125)?.event == main)
    precondition(playback.finish(superseded) == nil)
    precondition(!playback.restrictContent(titles:false,attention:false))
    precondition(playback.finish(playback.serial)?.event == main)
    precondition(playback.start(now:126)?.event == named.withoutTitle())
    precondition(playback.finish(playback.serial)?.example == true && playback.start(now:127) == nil)
    playback.enqueue(prompt,example:false,now:128)
    playback.enqueue(named,example:false,now:128)
    precondition(playback.start(now:128)?.event == prompt)
    precondition(playback.restrictContent(titles:true,attention:false))
    precondition(playback.start(now:129)?.event == named)
    var redacted = AgentVoiceRecent()
    precondition(redacted.accept(named,now:0))
    redacted.hideTitles()
    precondition(!redacted.accept(named.withoutTitle(),now:1))
    precondition(!redacted.accept(noID,now:1.1))
    precondition(redacted.accept(main,now:1.2))

    let suite = "OrbitHub.AgentTest." + UUID().uuidString
    let prefs = UserDefaults(suiteName:suite)!
    defer { prefs.removePersistentDomain(forName:suite) }
    var options = AgentVoicePreferences(defaults:prefs)
    precondition(!options.enabled && !options.automatic && options.titles && options.attention)
    precondition(options.volume == 100 && options.speechVolume == 1)
    for (stored,expected) in [(-1,0),(0,0),(42,42),(120,100)] {
        prefs.set(stored,forKey:AgentVoicePreferences.volumeKey)
        precondition(AgentVoicePreferences(defaults:prefs).volume == expected)
    }
    options.volume = 35
    precondition(options.speechVolume == 0.35)
    precondition(!options.accepts(event))
    options.enabled = true
    options.attention = false
    options.titles = false
    options.automatic = true
    options.save(prefs)
    precondition(options.accepts(event) && !options.accepts(prompt))
    precondition(AgentVoicePreferences(defaults:prefs) == options)

    let fm = FileManager.default
    let support = fm.temporaryDirectory.appendingPathComponent(suite,isDirectory:true)
    try fm.createDirectory(at:support,withIntermediateDirectories:false)
    defer { try? fm.removeItem(at:support) }
    precondition(AgentVoiceInbox(receiver:false,support:support) == nil)
    do {
        let inbox = AgentVoiceInbox(receiver:true,support:support)!
        precondition(inbox.send(event))
        let folder = support.appendingPathComponent("OrbitHub/AgentEvents")
        let entries = try fm.contentsOfDirectory(at:folder,includingPropertiesForKeys:nil)
        let file = entries.first { $0.pathExtension == "json" }!
        let info = try fm.attributesOfItem(atPath:file.path)
        precondition((info[.posixPermissions] as? NSNumber)?.intValue == 0o600)
        let encoded = try String(contentsOf:file,encoding:.utf8)
        precondition(!encoded.contains("PRIVATE"))
        precondition(inbox.take() == [event] && inbox.take().isEmpty && !fm.fileExists(atPath:file.path))
        precondition(inbox.send(event) && inbox.take(now:Date(timeIntervalSinceNow:130)).isEmpty)
        precondition(inbox.send(event) && inbox.take(discard:true).isEmpty && inbox.take().isEmpty)
        try fm.createSymbolicLink(at:file,withDestinationURL:folder)
        precondition(inbox.take().isEmpty && fm.fileExists(atPath:file.path))
    }
    precondition(AgentVoiceInbox(receiver:false,support:support) == nil)
}
print("Agent event privacy, hook parsing, persistence, deduplication and private inbox passed.")

// A label can repeat. Choices must keep their original hardware indexes.
do {
    let inputs = [InputSource(code:17,title:"HDMI"),InputSource(code:15,title:"DP"),
                  InputSource(code:18,title:"HDMI"),InputSource(code:16,title:"自动识别")]
    let titles = InputSource.pickerTitles(inputs,allowAuto:true)
    precondition(titles == ["HDMI · Ⅰ","DP","HDMI · Ⅱ","自动识别 · Ⅰ"])
    precondition(InputSource.pickerTitles(inputs).last == "自动识别")
    let choice = ClosurePopUp(items:titles,selected:2)
    precondition(choice.numberOfItems == 4 && choice.titleOfSelectedItem == "HDMI · Ⅱ")
    let duplicate = ClosurePopUp(items:["相同","相同","末项"],selected:2)
    precondition(duplicate.numberOfItems == 3 && duplicate.titleOfSelectedItem == "末项")
}

// Edits and cached ports follow a model even when it moves to another slot.
do {
    let suite = "OrbitHub.DisplayTest." + UUID().uuidString
    let defaults = UserDefaults(suiteName:suite)!
    defer { defaults.removePersistentDomain(forName:suite) }
    let keys = ["LHC907D","ORB0001"]
    precondition(Store.uniqueIndex(for:keys[0],in:keys) == 0)
    precondition(Store.uniqueIndex(for:keys[0],in:keys.reversed()) == 1)
    precondition(Store.uniqueIndex(for:keys[0],in:keys+keys) == nil)
    precondition(Store.uniqueIndex(for:"",in:[""]) == nil)
    defaults.set(15,forKey:"display.LHC907D.detectedSelf")
    defaults.set(17,forKey:"display.ORB0001.self")
    precondition(Store.savedPort(for:keys[0],defaults:defaults) == 15)
    defaults.set(16,forKey:"display.LHC907D.self")
    precondition(Store.savedPort(for:keys[0],defaults:defaults) == 16)
    precondition(Store.savedPort(for:"offline",defaults:defaults) == 0)
    let original = Store.selectedKey
    precondition(Store.setInput(15,title:"Mac",short:"C",for:keys[0],defaults:defaults))
    precondition(Store.setInput(15,title:"副屏",short:"DP",for:keys[1],defaults:defaults))
    precondition(!Store.setInput(15,title:"坏|名",short:"C",for:keys[0],defaults:defaults))
    precondition(!Store.setInput(15,title:"",short:"C",for:keys[0],defaults:defaults))
    precondition(!Store.setInput(15,title:"输入",short:String(repeating:"x",count:24),for:keys[0],defaults:defaults))
    precondition(Config.inputs(for:keys[0],defaults:defaults).first { $0.code == 15 }?.short == "C")
    precondition(Config.inputs(for:keys[1],defaults:defaults).first { $0.code == 15 }?.short == "DP")
    precondition(Store.selectedKey == original)
    var shown = HubDisplayModel()
    shown.monitors = ["主屏","副屏"]; shown.monitorIDs = keys
    var changed = shown
    precondition(shown.sameDisplay(as:changed))
    changed.monitorIDs.reverse()
    precondition(!shown.sameDisplay(as:changed))
    changed = shown; changed.selectedKey = keys[1]
    precondition(!shown.sameDisplay(as:changed))
}

// Use isolated defaults and injected URL handlers. Never change a privacy
// setting or inspect clipboard contents during the preview.
do {
    let suite = "OrbitHub.PermissionsTest." + UUID().uuidString
    let defaults = UserDefaults(suiteName: suite)!
    defer { defaults.removePersistentDomain(forName: suite) }
    let history = Permissions.History(defaults: defaults)
    defaults.set(true, forKey: "PermissionGuide.Privacy_LocalNetwork")
    precondition(!history.takeWelcome(installed: false))
    precondition(history.takeWelcome(installed: true))
    let restored = Permissions.History(defaults: UserDefaults(suiteName: suite)!)
    precondition(!restored.takeWelcome(installed: true))
    for pane in Permissions.Pane.allCases {
        precondition(history.takeFailure(pane) && !restored.takeFailure(pane))
    }
    for prior in [true, "0.1.0"] as [Any] {
        defaults.set(prior,forKey:"PermissionGuide.Privacy_ListenEvent.denied")
        precondition(!restored.takeFailure(.input))
        history.observeInput(.init(policy:.denied,canListen:true))
        precondition(!restored.takeFailure(.input))
        history.observeInput(.init(policy:.granted,canListen:false))
        precondition(restored.takeFailure(.input) && !history.takeFailure(.input))
    }
    let copyPath = "/Applications/OrbitHub.app"
    precondition(history.diskNote(identity:"team",path:copyPath) == .none)
    defaults.set(["3.3.5",copyPath],forKey:"OrbitHub.PermissionCheck.manualDiskConfirmation")
    precondition(history.diskNote(identity:"team",path:copyPath) == .previous)
    history.setDiskConfirmed(true,identity:"team",path:copyPath)
    precondition(restored.diskNote(identity:"team",path:copyPath) == .confirmed)
    precondition(restored.diskNote(identity:"changed",path:copyPath) == .previous)
    precondition(restored.diskNote(identity:nil,path:copyPath) == .previous)
    precondition(restored.diskNote(identity:"team",path:"/Applications/Other.app") == .none)
    precondition(history.diskNote(identity:"team",path:copyPath) == .confirmed)
    history.setDiskConfirmed(false,identity:"team",path:copyPath)
    precondition(restored.diskNote(identity:"team",path:copyPath) == .none)
    defaults.removePersistentDomain(forName: suite)
    precondition(history.takeWelcome(installed: true) && !history.takeWelcome(installed: true))
    let routes: [Permissions.Pane: String] = [
        .network: "Privacy_LocalNetwork", .clipboard: "Privacy_Pasteboard", .input: "Privacy_ListenEvent",
        .files: "Privacy_FilesAndFolders", .accessibility: "Privacy_Accessibility", .disk: "Privacy_AllFiles"
    ]
    precondition(routes.count == Permissions.Pane.allCases.count)
    let legacy = "x-apple.systempreferences:com.apple.preference.security"
    let current = "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension"
    for (pane, query) in routes {
        var attempts = [String]()
        precondition(pane.open(modern: true, legacyDisk: true) { attempts.append($0.absoluteString); return attempts.count == 2 })
        precondition(attempts == [current + "?" + query, legacy + "?" + query])
        attempts.removeAll()
        precondition(pane.open(modern: false, legacyDisk: true) { attempts.append($0.absoluteString); return true })
        precondition(attempts == [legacy + "?" + query])
        attempts.removeAll()
        precondition(!pane.open(modern: true, legacyDisk: true) { attempts.append($0.absoluteString); return false })
        precondition(attempts.suffix(3) == [current + "?Privacy", legacy, "x-apple.systempreferences:"])
    }
    var diskAttempts = [String]()
    precondition(!Permissions.Pane.disk.open(modern: true, legacyDisk: false) {
        diskAttempts.append($0.absoluteString); return false
    })
    precondition(!diskAttempts.contains(legacy + "?Privacy_AllFiles") && diskAttempts.contains(current + "?Privacy"))
    func status(_ pane: Permissions.Pane, online: Bool = false, allowed: Bool = false,
                clip: Permissions.Status = .system, failed: Bool = false,
                supported: Bool = true, diskConfirmed: Bool = false) -> Permissions.Status {
        Permissions.status(pane, online: online, input: .init(policy: allowed ? .granted : .unknown, canListen: allowed), clipboard: clip,
                           restricted: failed, supported: supported, diskConfirmed: diskConfirmed)
    }
    precondition(status(.network) == .review && status(.network, online: true) == .connected)
    precondition(status(.network, failed: true) == .restricted && status(.network, supported: false) == .unavailable)
    precondition(status(.files) == .perFolder && status(.files, failed: true) == .restricted)
    precondition(status(.files, diskConfirmed:true) == .covered)
    precondition(status(.files, failed:true, diskConfirmed:true) == .restricted)
    precondition(status(.disk, diskConfirmed:true) == .confirmed)
    precondition(status(.disk, allowed: true) == .systemOnly && status(.input, allowed: true) == .allowed)
    precondition(status(.input) == .unknown && status(.clipboard, supported: false) == .unavailable)
    // Accessibility is an independent, optional menu-bar improvement.
    // Neither listening for keys nor checking the disk note grants it.
    precondition(Permissions.Pane.accessibility.isOptional && Permissions.Pane.accessibility.hasSettings)
    precondition(!Permissions.accessibilityTrusted)
    let accessibilityOff = status(.accessibility, allowed:true, failed:true, diskConfirmed:true)
    precondition(accessibilityOff == .optionalOff && accessibilityOff.color == .secondaryLabelColor)
    Permissions.previewAccessibility = true
    precondition(status(.accessibility) == .allowed && status(.input) == .unknown)
    Permissions.previewAccessibility = false
    let states: [(Permissions.InputAccess.Policy, Bool, Permissions.Status)] = [
        (.granted, false, .pending), (.granted, true, .allowed),
        (.denied, false, .restricted), (.denied, true, .partial),
        (.unknown, false, .unknown), (.unknown, true, .partial)
    ]
    let detailFont = NSFont.systemFont(ofSize: 11.5)
    for (policy, usable, expected) in states {
        let probe = Permissions.InputAccess(policy: policy, canListen: usable)
        precondition(probe.state == expected)
        precondition(Permissions.status(.input, online:false, input:probe, clipboard:.ask,
                                        restricted:true, supported:true) == expected)
        if expected == .partial || expected == .pending {
            precondition(expected.color == .systemOrange)
        }
        precondition(probe.detail.contains(usable ? "按键监听可用" : "按键监听未就绪"))
        let hid = policy == .granted ? "通过" : (policy == .denied ? "受限" : "未确认")
        precondition(probe.detail.contains("键鼠权限预检" + hid))
        let hint = probe.guidance(relaunched:false)
        precondition(hint.contains("打开设置") == probe.shouldRequest)
        precondition(hint.contains("自动复查") == probe.shouldRequest)
        precondition(hint.contains("重新授权") == probe.canRepair)
        precondition((probe.detail as NSString).size(withAttributes:[.font:detailFont]).width <= 280)
        precondition(probe.shouldRequest == (policy != .granted))
        precondition(probe.canRepair == (policy == .denied))
        precondition(probe.guidance(relaunched:true).contains("重新授权") == probe.canRepair)
        precondition(probe.guidance(relaunched:true).contains("在访达中显示") == (policy != .granted))
        precondition(!hint.contains("重启复查") && !probe.guidance(relaunched:true).contains("重启复查"))
        precondition(!probe.guidance(relaunched:false).contains("上次访问键鼠受限"))
        for relaunched in [false, true] {
            for failed in [false, true] {
                let lines = probe.guidance(relaunched:relaunched, deviceDenied:failed).components(separatedBy:"\n")
                precondition(lines.count <= 2)
                for line in lines {
                    precondition((line as NSString).size(withAttributes:[.font:detailFont]).width <= 500, line)
                }
            }
        }
    }
    // Exercise the restart helper with a stand-in opener. It must wait for
    // a real child process to exit and preserve the exact application path.
    let bundle = URL(fileURLWithPath: "/Applications/我的 OrbitHub '$HOME'.app")
    precondition(Permissions.installedCopy(bundle, legacy: false))
    precondition(!Permissions.installedCopy(bundle, legacy: true))
    for path in ["/Volumes/Test/OrbitHub.app","/private/x/AppTranslocation/y/OrbitHub.app"] {
        precondition(!Permissions.installedCopy(URL(fileURLWithPath: path), legacy: false))
    }
    let sampleFile = URL(fileURLWithPath: "/bin/echo")
    guard let running = Permissions.RunningFile(sampleFile) else { fatalError("Missing test opener") }
    precondition(running == Permissions.RunningFile(sampleFile))
    precondition(running != Permissions.RunningFile(URL(fileURLWithPath: "/bin/cat")))
    precondition(Permissions.RunningFile(nil) == nil)
    let child = Process()
    child.executableURL = URL(fileURLWithPath: "/bin/cat")
    let gate = Pipe()
    child.standardInput = gate
    try child.run()
    let task = Permissions.relaunchTask(app: bundle, pid: child.processIdentifier, opener: "/bin/echo")
    let output = Pipe()
    task.standardOutput = output
    try task.run()
    Thread.sleep(forTimeInterval: 0.15)
    precondition(task.isRunning)
    gate.fileHandleForWriting.closeFile()
    child.waitUntilExit()
    task.waitUntilExit()
    let result = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
    precondition(task.terminationStatus == 0 && result == bundle.path + " --args --orbit-check-permissions\n")
    // Both programs below are stand-ins. Never modify system privacy records
    // or open an app in the preview process.
    for success in [true,false] {
        let repair = Permissions.relaunchTask(app:bundle, pid:child.processIdentifier, opener:"/bin/echo",
                                              resetTool:success ? "/bin/echo" : "/usr/bin/false")
        let pipe = Pipe()
        repair.standardOutput = pipe
        try repair.run()
        repair.waitUntilExit()
        let log = String(decoding:pipe.fileHandleForReading.readDataToEndOfFile(), as:UTF8.self)
        let reset = success ? "reset ListenEvent cn.monitorinput.switcher\n" : ""
        let argument = success ? "--orbit-request-input" : "--orbit-input-reset-failed"
        precondition(repair.terminationStatus == 0 && log == reset + bundle.path + " --args --orbit-check-permissions " + argument + "\n")
    }
    for policy in [Permissions.Status.ask, .system, .allowed, .denied, .review] {
        precondition(status(.clipboard, clip: policy) == policy)
    }
}
print("First-launch persistence, legacy upgrade, \(Permissions.Pane.allCases.count) settings routes and permission states passed.")

var sample = HubDisplayModel()
sample.inputs = [InputSource(code: 16, title: "DisplayPort", short: "DP"),
                 InputSource(code: 17, title: "HDMI 1"),
                 InputSource(code: 18, title: "HDMI 2"),
                 InputSource(code: 15, title: "USB-C")]
sample.currentCode = 15
sample.currentLabel = "USB-C"
sample.monitors = ["工作室"]
sample.shared = true
sample.selfCode = 15
sample.peerCode = 16
sample.canMirror = true
for (width, height, scale, expected) in [(2560,1080,1,true), (3840,1080,1,true),
                                       (1920,1080,1,false), (3440,1440,1,false),
                                       (2560,1080,2,false), (1728,1117,2,false)] {
    precondition(PopupSizing.compactUltrawide(NSSize(width: CGFloat(width), height: CGFloat(height)),
                                              backingScale: CGFloat(scale)) == expected)
}
// Capture every settings page with sample names, addresses and permissions.
UserDefaults.standard.register(defaults:["SharedDisplay":"LHC907D","LinkEnabled":true])
// Local previews render in a fresh output directory. Read the exact bundle
// just built, or use the source plist when running from the repository.
let previewPlist = ProcessInfo.processInfo.environment["ORBITHUB_PREVIEW_PLIST"] ?? "macos/Info.plist"
guard let previewInfo = NSDictionary(contentsOfFile:previewPlist),
      let previewVersion = previewInfo["OrbitHubReleaseVersion"] as? String, !previewVersion.isEmpty else {
    fatalError("Missing OrbitHubReleaseVersion in preview Info.plist")
}
Link.version = previewVersion
// Change the host appearance, never the windows under test. The initial
// open, live changes and independently opened panels must all stay dark.
let originalAppearance = app.appearance
app.appearance = NSAppearance(named:.aqua)
func findControls<T:NSView>(_ view:NSView,_ type:T.Type) -> [T] {
    if let found = view as? T { return [found] }
    return view.subviews.flatMap { findControls($0,type) }
}
func checkDarkAppearance(_ appearance:NSAppearance?) {
    precondition(appearance?.bestMatch(from:[.aqua,.darkAqua]) == .darkAqua)
}
// Keep rendering the remaining pages on a color mismatch. Collect the source
// and measured value so CI preserves screenshots for the failing appearance.
var settingsColorFailures = Set<String>()
func checkSettingsColor(_ color:NSColor?,_ hex:Int,line:Int = #line) {
    guard let rgb = color?.usingColorSpace(.sRGB) else { preconditionFailure("Missing settings color at \(line)") }
    checkSettingsRGB(rgb,hex,line:line)
}
func checkSettingsRGB(_ rgb:NSColor,_ hex:Int,line:Int = #line) {
    let expected = [hex >> 16, (hex >> 8) & 255, hex & 255].map { CGFloat($0) }
    let sample = [rgb.redComponent,rgb.greenComponent,rgb.blueComponent].map { $0*255 }
    if rgb.alphaComponent <= 0.99 || Swift.zip(expected,sample).contains(where:{ abs($0.0-$0.1) >= 3 }) {
        let detail = "Settings line \(line) expected \(expected), got \(sample) alpha \(rgb.alphaComponent)"
        if settingsColorFailures.insert(detail).inserted {
            FileHandle.standardError.write(Data((detail+"\n").utf8))
        }
    }
}
func checkSettingsWindow(_ window:NSWindow, cards:Bool = true) {
    checkDarkAppearance(window.appearance)
    checkSettingsColor(window.backgroundColor,0x222429)
    let content = window.contentView!
    checkDarkAppearance(content.effectiveAppearance)
    if cards {
        let groups = findControls(content,CardView.self)
        precondition(!groups.isEmpty)
        for group in groups {
            checkSettingsColor(NSColor(cgColor:group.layer!.backgroundColor!),0x292c32)
        }
    }
    for field in findControls(content,ClosureField.self) { checkDarkAppearance(field.effectiveAppearance) }
    for picker in findControls(content,ClosurePopUp.self) {
        checkDarkAppearance(picker.effectiveAppearance)
        checkDarkAppearance(picker.menu?.appearance)
    }
}
checkSettingsColor(SettingsTheme.background,0x222429)
checkSettingsColor(SettingsTheme.sidebar,0x191b20)
checkSettingsColor(SettingsTheme.selection,0x29384e)
checkSettingsColor(SettingsTheme.accent,0x8ec6ff)
checkDarkAppearance(SettingsTheme.alert().window.appearance)
let settings = SettingsWindowController()
let previewHub = DesktopHub() // not started, no network listener or hotkey registration
do {
    let menu = previewHub.statusMenu()
    checkDarkAppearance(menu.appearance)
    precondition(menu.items.count == 4 && menu.items[2].action == nil)
    let commands = menu.items.filter { $0.action != nil }
    precondition(commands.map(\.title) == ["打开工具台", "设置…", "退出 OrbitHub"])
    precondition(commands[0].target === previewHub && commands[0].action != nil)
    precondition(commands[1].target === previewHub && commands[1].keyEquivalent == ",")
    precondition(commands[2].target === app && commands[2].action == #selector(NSApplication.terminate(_:)))
    var selected: HubAction?
    previewHub.perform = { selected = $0 }
    menu.performActionForItem(at: 1)
    precondition(selected == .settings)
    previewHub.perform = { _ in }
}
settings.hub = previewHub
settings.displayCount = { 1 }
settings.displayKey = { _ in "LHC907D" }
settings.inputList = { _ in sample.inputs }
settings.localAddress = { "192.0.2.11" }
settings.show()
let window = app.windows.first { $0.title == "OrbitHub 设置" }!
let content = window.contentView!
checkSettingsWindow(window)
precondition(content.isOpaque && app.effectiveAppearance.bestMatch(from:[.aqua,.darkAqua]) == .aqua)
content.layoutSubtreeIfNeeded()
window.displayIfNeeded()
let bitmap = content.bitmapImageRepForCachingDisplay(in: content.bounds)!
// The first settings view should open the device connection page even
// before any user has chosen to synchronize a profile.
precondition(visibleLabels(content).contains("设置来源"))
precondition(!ClipboardSync.enabled && !ClipboardSync.canEnable && ClipboardSync.limitMB == 30)
precondition(!ClipboardSync.sharesSettings && ClipboardSync.mask == 0)
func visibleLabels(_ view: NSView) -> [String] {
    if let field = view as? NSTextField { return [field.stringValue] }
    return view.subviews.flatMap(visibleLabels)
}
// Inspect rendered headings instead of inferring the scope from their section.
func markedSettings(_ view:NSView) -> Set<String> {
    view.layoutSubtreeIfNeeded()
    // Rows, cards and the page itself are all stacks. Walk past the outer
    // stack to reach each nested label and icon pair.
    func titles(_ item:NSView) -> [String] {
        guard let stack = item as? NSStackView,
              let icon = stack.arrangedSubviews.last as? NSImageView,
              icon.identifier?.rawValue == "deviceScope",
              let title = stack.arrangedSubviews.first as? NSTextField else {
            return item.subviews.flatMap(titles)
        }
        precondition(icon.image != nil && icon.frame.width >= 12 && icon.frame.height >= 12 && !icon.isHidden)
        precondition(icon.toolTip?.isEmpty == false && title.accessibilityLabel()?.contains("按设备") == true)
        return [title.stringValue]
    }
    return Set(titles(view))
}
precondition(SettingsSection.allCases.map { $0.title } == ["设备与同步","键鼠切换","显示器","剪贴板与文件","工具台","通用"])
let settingPages: [(SettingsSection,String,[String])] = [
    (.link,"pairing",["当前连接","对端电脑","设置来源","同步状态","连接诊断","移除配对"]),
    (.handoff,"handoff-settings",["本机键鼠","设备与屏幕","按屏幕排列切换","联动键盘","联动鼠标",
                                  "键鼠通道","兼容互换键位","触边屏幕"]),
    (.display,"settings",["显示器与本机端口","桌面与 HDR","切走后自动收拢桌面到内建屏"]),
    (.files,"files-settings",["剪贴板同步","同步图片","同步文本","同步文件","单张图片上限","同步状态",
                               "文件暂存区","同步范围","保留时间","暂存容量"]),
    (.hub,"hub-settings",["呼出方式","全局快捷键","悬停展开","模块布局","显示与排序","快捷入口","显示菜单栏图标"]),
    (.general,"general-settings",["启动与权限","开机自动启动","系统权限","智能体语音播报","语音播报","自动识别本机任务","播报内容","等待确认时提醒","应用与更新","诊断与日志"])
]
precondition(settingPages.map { $0.0 } == SettingsSection.allCases)
for dark in [false,true] {
    app.appearance = NSAppearance(named:dark ? .darkAqua : .aqua)
    for (section,filename,required) in settingPages {
        settings.show(section:section)
        checkSettingsWindow(window)
        content.layoutSubtreeIfNeeded()
        window.displayIfNeeded()
        let labels = visibleLabels(content)
        precondition(required.allSatisfy(labels.contains), "Incomplete settings page \(section.title)")
        precondition(labels.contains("按设备单独设置"))
        let marked = markedSettings(content)
        switch section {
        case .link:
            precondition(marked == ["启用局域网联动","共享显示器","设置来源","移除配对"])
        case .handoff:
            var expected: Set<String> = ["启用键鼠切换","设备状态","触边屏幕","兼容互换键位"]
            if mi_desk_layout() == 0 { expected.formUnion(["自动触边","按键触边"]) }
            precondition(marked == expected)
            for title in ["触边按键","切换快捷键"] {
                let key = allButtons(content).first { $0.accessibilityLabel()?.hasPrefix("录制" + title) == true }
                precondition(key?.toolTip?.contains("同步") == true && key?.toolTip?.contains("保留本机") == true)
            }
        case .display:
            precondition(marked == ["本机连接端口","切回 Mac 时","切回时开启 HDR","当前外接屏状态"])
        case .files:
            precondition(marked == ["同步范围"])
        case .hub:
            precondition(marked == ["悬停展开","触发屏幕","显示菜单栏图标"])
            let key = findControls(content,ClosurePopUp.self).first { $0.accessibilityLabel() == "全局快捷键" }
            precondition(key?.toolTip?.contains("同步") == true && key?.toolTip?.contains("菜单栏") == true)
        case .general:
            precondition(marked.isSuperset(of:["开机自动启动","系统权限","语音播报","播报音量",
                                               "自动识别本机任务","播报内容","等待确认时提醒","其他接入方式"]))
        }
        if section == .files {
            precondition(labels.contains("三个开关仅在本机生效。") && !labels.contains("共享暂停"))
            precondition(!allButtons(content).contains { $0.title == "撤销本机授权" })
            func switches(_ view: NSView) -> [NSSwitch] {
                if let control = view as? NSSwitch { return [control] }
                return view.subviews.flatMap(switches)
            }
            let controls = switches(content)
            precondition(controls.count == 3 && controls.allSatisfy { !$0.isEnabled && $0.state == .off })
            for mask: Int32 in [1, 7, 0, 7] {
                settings.showClipboard(mask: mask, canEnable: true, shared: true, status: "等待对端上线")
                precondition(controls.allSatisfy { $0.isEnabled })
                precondition(controls.filter { $0.state == .on }.count == mask.nonzeroBitCount)
            }
            precondition(visibleLabels(content).contains("三个开关分别同步，可在任一端修改。"))
            content.layoutSubtreeIfNeeded()
            window.displayIfNeeded()
        }
        if section == .hub { precondition(!labels.contains("设备与屏幕") && !labels.contains("剪贴板同步")) }
        if section == .general {
            let buttons = allButtons(content)
            precondition(labels.contains("当前版本 v\(previewVersion)"))
            let test = buttons.first { $0.title == "试听" }!
            let volume = findControls(content,NSSlider.self).first { $0.accessibilityLabel() == "播报音量" }!
            precondition(volume.integerValue == 100)
            volume.integerValue = 38
            precondition(volume.sendAction(volume.action,to:volume.target))
            precondition(AgentVoice.shared.preferences.volume == 38 && visibleLabels(content).contains("38%"))
            AgentVoice.shared.update { $0.volume = -2 }
            precondition(volume.integerValue == 0 && AgentVoice.shared.status == "播报已静音。")
            let previousPhrase = AgentVoice.shared.previewPhrase // retained across host appearances
            test.performClick(nil)
            precondition(AgentVoice.shared.previewPhrase == previousPhrase)
            AgentVoice.shared.update { $0.volume = 105 }
            precondition(volume.integerValue == 100 && visibleLabels(content).contains("100%"))
            precondition(buttons.contains { $0.title == "接入智能体" })
            func voiceControls(_ view:NSView) -> [NSControl] {
                if let item = view as? ClosureToggle { return [item] }
                if let item = view as? ClosurePopUp { return [item] }
                return view.subviews.flatMap(voiceControls)
            }
            let controls = voiceControls(content)
            let master = controls.first { $0.accessibilityLabel() == "语音播报" } as! ClosureToggle
            let automatic = controls.first { $0.accessibilityLabel() == "自动识别本机任务" } as! ClosureToggle
            let attention = controls.first { $0.accessibilityLabel() == "等待确认时提醒" } as! ClosureToggle
            let mode = controls.first { $0.accessibilityLabel() == "播报内容" } as! ClosurePopUp
            precondition(master.state == .off && !automatic.isEnabled && !attention.isEnabled)
            master.onToggle?(true)
            precondition(automatic.isEnabled && attention.isEnabled)
            mode.onSelect?(1)
            test.performClick(nil)
            precondition(AgentVoice.shared.previewPhrase == "Codex，任务已完成")
            automatic.onToggle?(true)
            precondition(AgentVoice.shared.detectionDetail.contains("正在检查"))
            precondition(visibleLabels(content).contains(AgentVoice.shared.detectionDetail))
            var unavailable = AgentVoiceSources()
            let details = AgentVoice.shared.detectionDetail.components(separatedBy:"\n")
            precondition(details.count == 2)
            for line in details + [unavailable.update(0), unavailable.update(2,clients:7), "下午 08:55:21 · 已播报 Antigravity · 需要你确认"] {
                precondition((line as NSString).size(withAttributes:[.font:NSFont.systemFont(ofSize:11)]).width <= 275)
            }
            attention.onToggle?(false)
            previewHub.setVoiceEnabled(false)
            precondition(master.state == .off && !automatic.isEnabled && !attention.isEnabled)
            previewHub.setVoiceEnabled(true)
            precondition(master.state == .on && automatic.isEnabled && attention.isEnabled)
            let retained = AgentVoice.shared.preferences
            precondition(retained.automatic && !retained.titles && !retained.attention)
            automatic.onToggle?(false)
            attention.onToggle?(true)
            mode.onSelect?(0)
            test.performClick(nil)
            precondition(AgentVoice.shared.previewPhrase == "Codex，OrbitHub，任务已完成")
            master.onToggle?(false)
            precondition(!AgentVoice.shared.preferences.enabled && !automatic.isEnabled)
            // Keep a direct way to quit even with the status item hidden.
            let quit = allButtons(content).first { $0.title == "退出 OrbitHub" }
            precondition(quit?.target === app && quit?.action == #selector(NSApplication.terminate(_:)))
        }
        if section == .link { precondition(!labels.contains("文件暂存区") && !labels.contains("启用键鼠切换")) }
        if section == .files || section == .handoff || section == .general || section == .link {
            precondition(permissionButton(content) != nil)
        }
        content.cacheDisplay(in:content.bounds,to:bitmap)
        let rail = findControls(content,SettingsTabs.self).first!
        // Compare the original rendered RGB samples. AppKit can wrap
        // these bytes in a calibrated NSColor. Converting that wrapper to
        // sRGB again turns the sidebar's (25,27,32) into (33,36,43).
        let sidebarPixel = bitmap.colorAt(x:3,y:bitmap.pixelsHigh/2)!
        checkSettingsRGB(sidebarPixel,rail.sidebar ? 0x191b20 : 0x222429)
        checkSettingsRGB(bitmap.colorAt(x:bitmap.pixelsWide-6,y:5)!,0x222429)
        let suffix = dark ? "-dark" : ""
        try bitmap.previewPNG().write(to:URL(fileURLWithPath:"mac-\(filename)\(suffix).png"))
    }
}
// The same name fields become local when editing a different display.
settings.displayKey = { _ in "ORB0001" }
settings.show(section:.display)
precondition(markedSettings(content).isSuperset(of:["显示器名称","本机连接端口","完整名称","简称"]))
settings.displayKey = { _ in "LHC907D" }
// Route native controls through a preview-only edit sink. No HID access,
// personal preferences, system clipboard or installed devices are needed.
do {
    func renderDevice(_ name:String,_ dark:Bool) throws {
        checkSettingsWindow(window)
        content.layoutSubtreeIfNeeded()
        window.displayIfNeeded()
        content.cacheDisplay(in:content.bounds,to:bitmap)
        let suffix = dark ? "-dark" : ""
        try bitmap.previewPNG().write(
            to:URL(fileURLWithPath:"mac-device-\(name)\(suffix).png"))
    }
    for dark in [false,true] {
        app.appearance = NSAppearance(named:dark ? .darkAqua : .aqua)
        settings.show(section:.link)
        content.layoutSubtreeIfNeeded()
        let rows = allButtons(content).filter { $0.title == "设置" }.sorted { $0.tag < $1.tag }
        precondition(rows.map(\.tag) == [0,1,2])
        rows[0].performClick(nil)
        let labels = visibleLabels(content)
        for name in ["设备专属设置","A · 工作室","Windows","已同步","触发屏幕","键鼠触边屏幕","自动触边方向",
                     "共享屏连接端口","需在设备上操作","开机自动启动","暂存区同步范围"] {
            precondition(labels.contains(name),name)
        }
        precondition(!labels.contains("兼容互换键位") && !labels.contains("显示菜单栏图标"))
        precondition(markedSettings(content).isSuperset(of:["触发屏幕","键鼠触边屏幕","自动触边方向","共享屏连接端口","开机自动启动"]))
        let controls = findControls(content,ClosureToggle.self)
        precondition(controls.count == 1)
        controls[0].onToggle?(false)
        precondition(settings.previewDeviceEdit?.0 == 0 && settings.previewDeviceEdit?.1 == Int32(MI_DEVICE_HANDOFF))
        precondition(settings.previewDeviceEdit?.2 == 0 && settings.previewDeviceEdit?.3 == 0x100)
        let pickers = findControls(content,ClosurePopUp.self)
        let ports = pickers.first { $0.itemTitles.contains("USB-C") }!
        precondition(ports.titleOfSelectedItem == "DisplayPort")
        ports.onSelect?(4)
        precondition(settings.previewDeviceEdit?.1 == Int32(MI_DEVICE_PORT) && settings.previewDeviceEdit?.2 == 15)
        let menu = allButtons(content).first { $0.title == "全部屏幕" }!.menu!
        precondition(menu.items.last?.title.hasPrefix("A2") == true)
        menu.performActionForItem(at:menu.numberOfItems-1)
        precondition(settings.previewDeviceEdit?.1 == Int32(MI_DEVICE_HUB_SCREENS) && settings.previewDeviceEdit?.2 == 2)
        try renderDevice("windows",dark)
        let computer = pickers.first { $0.itemTitles.contains(where:{ $0.contains("工作室") }) }!
        computer.onSelect?(1)
        let mac = visibleLabels(content)
        precondition(["B · MacBook","macOS","兼容互换键位","显示菜单栏图标","切回时开启 HDR","切回时的桌面"].allSatisfy(mac.contains))
        precondition(markedSettings(content).isSuperset(of:["兼容互换键位","显示菜单栏图标","切回时开启 HDR","切回时的桌面","语音播报"]))
        // A previously displayed computer's callback must no longer target it.
        controls[0].onToggle?(true)
        precondition(settings.previewDeviceEdit?.1 == Int32(MI_DEVICE_HUB_SCREENS))
        try renderDevice("mac",dark)
        let changed = findControls(content,ClosurePopUp.self).first { $0.itemTitles.contains(where:{ $0.contains("书房") }) }!
        changed.onSelect?(2)
        precondition(visibleLabels(content).contains("离线 · 重连后生效"))
        let offline = findControls(content,ClosureToggle.self).first!
        precondition(offline.isEnabled)
        offline.onToggle?(true)
        precondition(settings.previewDeviceEdit?.0 == 2 && settings.previewDeviceEdit?.3 == 0x102)
        allButtons(content).first { $0.title == "返回设备与同步" }!.performClick(nil)
        precondition(visibleLabels(content).contains("当前连接") && !visibleLabels(content).contains("C · 书房"))
    }
}
settings.show(section:.handoff)
content.layoutSubtreeIfNeeded()
window.displayIfNeeded()
do {
    func findDesk(_ view:NSView) -> DeskMapView? {
        if let map = view as? DeskMapView { return map }
        for child in view.subviews {
            if let map = findDesk(child) { return map }
        }
        return nil
    }
    let map = findDesk(content)!
    precondition(map.computers.count == 3 && map.computers[0].screens.count == 2)
    precondition(map.computers.map { $0.letter } == ["A","B","C"])
    let pair = DeskMapView(Array(map.computers.prefix(2)))
    precondition(pair.toolTip?.contains("等待主设备同步屏幕") == true)
    pair.setFrameSize(NSSize(width:360,height:202))
    let laptop = pair.computers[1]
    let second = pair.frame(for:laptop,screen:laptop.screens[0])
    precondition(pair.bounds.contains(second) && laptop.caption(0,in:second).name == "本机")
    let small = NSRect(x:0,y:0,width:50,height:32)
    precondition(map.computers[0].caption(1,in:small) == (nil,"A2"))
    precondition(map.computers[1].caption(0,in:small) == (nil,"B"))
    func box(_ i:Int,_ j:Int) -> NSRect {
        let device = map.computers[i]
        let r = map.frame(for:device,screen:device.screens[j])
        precondition(map.bounds.contains(r))
        return r
    }
    precondition(map.computers[0].caption(0,in:box(0,0)) == ("工作室","A1"))
    precondition(map.computers[1].caption(0,in:box(1,0)) == ("本机","B"))
    precondition(map.computers[2].caption(0,in:box(2,0)) == ("书房","C · 离线"))
    precondition(abs(box(0,1).maxX-box(1,0).minX) < 0.01)
    precondition(abs(box(1,0).maxY-box(2,0).minY) < 0.01)
    let scroll = map.enclosingScrollView!
    let target = map.convert(map.bounds,to:scroll.documentView)
    scroll.contentView.scroll(to:NSPoint(x:0,y:target.midY-scroll.contentView.bounds.height/2))
    scroll.reflectScrolledClipView(scroll.contentView)
    window.displayIfNeeded()
    content.cacheDisplay(in:content.bounds,to:bitmap)
    try bitmap.previewPNG().write(to:URL(fileURLWithPath:"mac-desk-layout.png"))
    // Drive the real view without writing preferences or sending HID commands.
    var proposals = [[Int32]](), moves = [[Int32]]()
    let original = map.computers.map { $0.rect }
    map.preview = { slot,x,y in
        proposals.append([slot,x,y])
        var snapped = original
        snapped[1].origin = NSPoint(x:0,y:1080)
        snapped[2].origin = NSPoint(x:1728,y:1080)
        return snapped
    }
    map.move = { moves.append([$0,$1,$2]) }
    precondition(map.toolTip?.contains("方向键移动") == true)
    func pointer(_ type:NSEvent.EventType,_ point:NSPoint) {
        let event = NSEvent.mouseEvent(with:type,location:map.convert(point,to:nil),modifierFlags:[],
            timestamp:1,windowNumber:window.windowNumber,context:nil,eventNumber:1,clickCount:1,pressure:1)!
        switch type {
        case .leftMouseDown: map.mouseDown(with:event)
        case .leftMouseDragged: map.mouseDragged(with:event)
        default: map.mouseUp(with:event)
        }
    }
    func deskKey(_ code:UInt16,_ chars:String = "") {
        let event = NSEvent.keyEvent(with:.keyDown,location:.zero,modifierFlags:[],timestamp:1,
            windowNumber:window.windowNumber,context:nil,characters:chars,charactersIgnoringModifiers:chars,
            isARepeat:false,keyCode:code)!
        map.keyDown(with:event)
    }
    let start = NSPoint(x:box(1,0).midX,y:box(1,0).midY)
    let end = NSPoint(x:start.x-80,y:start.y+40)
    pointer(.leftMouseDown,start)
    pointer(.leftMouseDragged,end)
    precondition(moves.isEmpty && proposals.count == 1 && proposals[0][0] == 1)
    precondition(abs(box(1,0).minY-box(0,0).maxY) < 0.01)
    precondition(abs(box(1,0).maxX-box(2,0).minX) < 0.01)
    deskKey(53)
    pointer(.leftMouseUp,end)
    precondition(!map.dragging && moves.isEmpty && abs(box(1,0).midX-start.x) < 0.01)
    pointer(.leftMouseDown,start)
    pointer(.leftMouseDragged,end)
    pointer(.leftMouseUp,end)
    precondition(moves.count == 1 && moves[0] == proposals.last!)
    deskKey(0,"a")
    deskKey(124)
    precondition(moves.count == 2 && moves[1] == [0,4480,0])

    func channelToggle() -> NSButton {
        allButtons(content).first { $0.identifier?.rawValue == "deskChannels" }!
    }
    let collapsed = visibleLabels(content)
    precondition(collapsed.contains("本机 B · 鼠标 1 · 键盘 2"))
    precondition(!collapsed.contains("鼠标通道") && !collapsed.contains("键盘通道"))
    channelToggle().performClick(nil)
    let expanded = visibleLabels(content)
    precondition(expanded.contains("鼠标通道") && expanded.contains("键盘通道"))
    let oldOffset = findDesk(content)!.enclosingScrollView!.contentView.bounds.origin.y
    settings.refreshDesk()
    precondition(visibleLabels(content).contains("键盘通道"))
    channelToggle().performClick(nil)
    precondition(!visibleLabels(content).contains("键盘通道"))
    let updated = findDesk(content)!.enclosingScrollView!
    precondition(abs(oldOffset-updated.contentView.bounds.origin.y) < 1)
    let bottom = max(0,(updated.documentView?.bounds.height ?? 0)-updated.contentView.bounds.height)
    updated.contentView.scroll(to:NSPoint(x:0,y:bottom))
    updated.reflectScrolledClipView(updated.contentView)
    window.displayIfNeeded()
    content.cacheDisplay(in:content.bounds,to:bitmap)
    try bitmap.previewPNG().write(to:URL(fileURLWithPath:"mac-handoff-methods.png"))
    // Simulate the preflight changing while Settings is open. Use only
    // this preview process's volatile arguments, never the saved profile.
    do {
        let defaults = previewHub.handoff.options.defaults
        let domain = UserDefaults.argumentDomain
        let original = defaults.volatileDomain(forName:domain)
        let trusted = Permissions.previewAccessibility
        defer {
            defaults.setVolatileDomain(original,forName:domain)
            Permissions.previewAccessibility = trusted
            settings.refreshDesk()
        }
        var arguments = original
        arguments["Handoff.Enabled"] = true
        arguments["Handoff.Edge"] = HandoffEdge.top.rawValue
        arguments["Handoff.Edge.Mapped"] = HandoffEdge.top.rawValue
        defaults.setVolatileDomain(arguments,forName:domain)
        settings.refreshDesk()
        for allowed in [false,true] {
            Permissions.previewAccessibility = allowed
            previewHub.handoff.onChange?()
            content.layoutSubtreeIfNeeded()
            let scroll = findDesk(content)!.enclosingScrollView!
            let end = max(0,(scroll.documentView?.bounds.height ?? 0)-scroll.contentView.bounds.height)
            scroll.contentView.scroll(to:NSPoint(x:0,y:end))
            scroll.reflectScrolledClipView(scroll.contentView)
            window.displayIfNeeded()
            let hint = allowed ? "菜单栏空白" : "顶边切换已暂停"
            precondition(visibleLabels(content).contains { $0.contains(hint) })
            content.cacheDisplay(in:content.bounds,to:bitmap)
            let name = allowed ? "mac-top-edge" : "mac-top-permission"
            try bitmap.previewPNG().write(to:URL(fileURLWithPath:name+".png"))
        }
    }
    // The diagnostic next to Detect must fit with both controls and the
    // scroll view present. Use a synthetic result without accessing HID.
    func deviceLabel(_ view:NSView) -> NSTextField? {
        if let text = view as? NSTextField, text.stringValue == previewHub.handoff.status { return text }
        for child in view.subviews {
            if let text = deviceLabel(child) { return text }
        }
        return nil
    }
    let details = deviceLabel(content)!
    let observation = MIHandoffResult(code:Int32(MI_HANDOFF_KEYBOARD_REPLY),mouse_host:1,keyboard_host:0)
    let notice = HubHandoff.message(observation,local:HandoffChannels(mouse:1,keyboard:2),
        target:HandoffChannels(mouse:2,keyboard:1),sending:false,mouse:.vertical,keyboard:.k380)
    details.stringValue = HubHandoff.keyboardDetail(observation,summary:notice)
    content.layoutSubtreeIfNeeded()
    details.scrollToVisible(details.bounds.insetBy(dx:0,dy:-36))
    window.displayIfNeeded()
    precondition(details.bounds.height > 20 && !details.visibleRect.isEmpty)
    content.cacheDisplay(in:content.bounds,to:bitmap)
    try bitmap.previewPNG().write(to:URL(fileURLWithPath:"mac-handoff-detection.png"))
}
settings.show(section:.link)
content.layoutSubtreeIfNeeded()
window.displayIfNeeded()
// A deep link from a scrolled handoff page must land at the top, including
// on displays short enough for the connection page to scroll too.
precondition(permissionButton(content)?.enclosingScrollView?.contentView.bounds.origin.y == 0)
// Verify the visible settings button opens the same window as the guide.
func permissionButton(_ view: NSView) -> NSButton? {
    if let button = view as? NSButton, button.title == "权限检查" { return button }
    for child in view.subviews {
        if let button = permissionButton(child) { return button }
    }
    return nil
}
let linkButton = permissionButton(content)!
precondition(!linkButton.visibleRect.isEmpty)
app.appearance = NSAppearance(named:.aqua)
linkButton.performClick(nil)
window.close()
let guide = app.windows.first { $0.title == "OrbitHub · 权限检查" }!
let privacy = guide.contentView!
checkSettingsWindow(guide)
precondition(Permissions.reopenIfVisible())
precondition(guide.contentView === privacy)
func allButtons(_ view: NSView) -> [NSButton] {
    if let button = view as? NSButton { return [button] }
    return view.subviews.flatMap(allButtons)
}
let guideButtons = allButtons(privacy)
precondition(guideButtons.filter { $0.title == "打开设置" }.count == Permissions.Pane.allCases.count)
let recheckButton = guideButtons.first { $0.title == "重新检查" }!
let restartButton = guideButtons.first { $0.title == "重启复查…" }!
precondition(guideButtons.contains { $0.title == "在访达中显示" })
do {
    let action = guideButtons.first { $0.identifier?.rawValue == Permissions.Pane.accessibility.rawValue }!
    let row = action.superview!
    precondition(action.toolTip?.hasSuffix("辅助功能") == true)
    precondition(visibleLabels(row).contains("未开启"))
    Permissions.previewAccessibility = true
    precondition(Permissions.refreshIfVisible() && visibleLabels(row).contains("已允许"))
    Permissions.previewAccessibility = false
    recheckButton.performClick(nil)
    precondition(visibleLabels(row).contains("未开启") && !visibleLabels(row).contains("访问受限"))
}
var observedAccess = [Bool]()
Permissions.inputChecked = { observedAccess.append($0.canListen) }
// A first request followed by a denial must not hide the repair action
// forever. This preview never contacts System Settings or resets a grant.
let inputSettings = guideButtons.first { $0.identifier?.rawValue == Permissions.Pane.input.rawValue }!
Permissions.previewAccess = .init(policy: .unknown, canListen: false)
inputSettings.performClick(nil)
precondition(visibleLabels(privacy).contains { $0.contains("若列表中没有应用") })
Permissions.previewAccess = .init(policy: .denied, canListen: false)
// Reactivating OrbitHub after declining must be enough to leave the
// waiting state. The manual recheck remains independently effective.
precondition(Permissions.refreshIfVisible())
let repairButton = allButtons(privacy).first { $0.title == "重新授权…" }!
precondition(!repairButton.isHidden && visibleLabels(privacy).contains { $0.contains("重新授权") })
Permissions.previewInstalled = false
precondition(Permissions.refreshIfVisible() && repairButton.isHidden && restartButton.isHidden)
precondition(visibleLabels(privacy).contains { $0.contains("拖入「应用程序」") })
Permissions.previewInstalled = true
Permissions.previewAccess = .init(policy: .unknown, canListen: false)
inputSettings.performClick(nil)
precondition(visibleLabels(privacy).contains { $0.contains("若列表中没有应用") })
Permissions.previewAccess = .init(policy: .denied, canListen: false)
recheckButton.performClick(nil)
precondition(observedAccess.last == false && visibleLabels(privacy).contains("访问受限"))
privacy.layoutSubtreeIfNeeded()
precondition(!repairButton.isHidden && visibleLabels(privacy).contains { $0.contains("重新授权") })
precondition(visibleLabels(privacy).contains { $0.contains("复查可检测的权限") && $0.hasPrefix("已于") })
Permissions.previewAccess = .init(policy: .granted, canListen: true)
// Changes are reflected even while System Settings keeps focus. Granting
// input must not stop the observation of the independent Accessibility row.
do {
    func waitForPermissionUpdate(_ satisfied: () -> Bool) {
        let deadline = ProcessInfo.processInfo.systemUptime + 3
        while !satisfied() && ProcessInfo.processInfo.systemUptime < deadline {
            RunLoop.main.run(until:Date(timeIntervalSinceNow:0.05))
        }
        precondition(satisfied())
    }
    waitForPermissionUpdate { observedAccess.last == true }
    precondition(restartButton.isHidden && repairButton.isHidden)
    let count = observedAccess.count
    let axRow = guideButtons.first { $0.identifier?.rawValue == Permissions.Pane.accessibility.rawValue }!.superview!
    Permissions.previewAccessibility = true
    waitForPermissionUpdate { visibleLabels(axRow).contains("已允许") }
    precondition(observedAccess.count > count)
    Permissions.previewAccessibility = false
    recheckButton.performClick(nil)
}
precondition(visibleLabels(privacy).contains("已允许") && visibleLabels(privacy).contains("按文件夹"))
let diskCheck = guideButtons.first { $0.identifier?.rawValue == "diskConfirmation" }!
precondition(diskCheck.state == .off && diskCheck.title == "我已开启")
precondition(diskCheck.toolTip?.contains("不更改系统权限") == true)
Permissions.diskNote = .previous
precondition(Permissions.refreshIfVisible() && diskCheck.state == .off)
precondition(visibleLabels(privacy).contains { $0.contains("曾手动确认") })
precondition(!visibleLabels(privacy).contains("已覆盖"))
let checksBeforeDiskNote = observedAccess.count
diskCheck.performClick(nil)
precondition(observedAccess.count == checksBeforeDiskNote)
precondition(diskCheck.state == .on && diskCheck.title == "已确认")
precondition(Permissions.refreshIfVisible() && visibleLabels(privacy).contains("已覆盖"))
precondition(visibleLabels(privacy).filter { $0.contains("手动确认") }.count >= 2)
privacy.layoutSubtreeIfNeeded()
let diskSettings = guideButtons.first { $0.identifier?.rawValue == Permissions.Pane.disk.rawValue }!
precondition(diskCheck.visibleRect.width >= 60 && diskCheck.visibleRect.height >= 12)
precondition(diskCheck.convert(diskCheck.bounds, to:privacy).maxX <= diskSettings.convert(diskSettings.bounds, to:privacy).minX)
let coveredPreview = privacy.bitmapImageRepForCachingDisplay(in:privacy.bounds)!
privacy.cacheDisplay(in:privacy.bounds,to:coveredPreview)
try coveredPreview.previewPNG().write(to:URL(fileURLWithPath:"mac-permissions-covered.png"))
diskCheck.performClick(nil)
precondition(diskCheck.state == .off && visibleLabels(privacy).contains("按文件夹"))
Permissions.previewAccess = .init(policy: .granted, canListen: false)
recheckButton.performClick(nil)
precondition(observedAccess.last == false && restartButton.isHidden && visibleLabels(privacy).contains("待复查"))
Permissions.probeFinished("鼠标 1 · 键盘 2 已就绪")
precondition(visibleLabels(privacy).contains("键鼠复测 · 鼠标 1 · 键盘 2 已就绪"))
recheckButton.performClick(nil)
Permissions.inputChecked = nil
for (dark, policy, canListen, accessibility, filename) in [
    (false, Permissions.InputAccess.Policy.granted, false, false, "mac-permissions.png"),
    (true, .granted, false, false, "mac-permissions-dark.png"),
    (false, .denied, false, false, "mac-permissions-inactive.png"),
    (true, .denied, true, true, "mac-permissions-listening.png"),
    (true, .granted, true, true, "mac-permissions-allowed.png")
] {
    Permissions.previewAccess = .init(policy: policy, canListen: canListen)
    Permissions.previewAccessibility = accessibility
    precondition(Permissions.refreshIfVisible() && restartButton.isHidden == (policy == .granted))
    app.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
    checkSettingsWindow(guide)
    checkSettingsColor(NSColor(cgColor:privacy.layer!.backgroundColor!),0x222429)
    privacy.layoutSubtreeIfNeeded()
    guide.displayIfNeeded()
    let headings = visibleLabels(privacy)
    precondition(Permissions.Pane.allCases.allSatisfy {
        headings.contains($0.title) && headings.contains($0 == .input ? Permissions.previewAccess.detail : $0.detail)
    })
    precondition(headings.contains(Permissions.previewAccess.state.rawValue))
    precondition(headings.contains(accessibility ? "已允许" : "未开启"))
    precondition(privacy.bounds.width >= 510 && privacy.bounds.height > 380 && privacy.bounds.height < 560)
    for pane in Permissions.Pane.allCases {
        let action = guideButtons.first { $0.identifier?.rawValue == pane.rawValue }!
        precondition(action.isHidden != pane.hasSettings)
        if pane.hasSettings {
            precondition(action.visibleRect.width > 60 && action.visibleRect.height >= 16)
            precondition(privacy.bounds.contains(action.convert(action.bounds, to: privacy)))
        }
    }
    precondition(repairButton.isHidden == (policy != .denied))
    for action in allButtons(privacy) where !action.isHidden && action.identifier == nil {
        precondition(action.visibleRect.width > 36 && action.visibleRect.height >= 16, action.title)
        precondition(privacy.bounds.contains(action.convert(action.bounds, to: privacy)), action.title)
    }
    let guidePreview = privacy.bitmapImageRepForCachingDisplay(in: privacy.bounds)!
    privacy.cacheDisplay(in: privacy.bounds, to: guidePreview)
    try guidePreview.previewPNG().write(to: URL(fileURLWithPath: filename))
}
Permissions.previewAccessibility = false
guideButtons.first { $0.title == "完成" }!.performClick(nil)
precondition(!guide.isVisible && !Permissions.reopenIfVisible() && !Permissions.refreshIfVisible())
do {
    let suite = "OrbitHub.WelcomeTest." + UUID().uuidString
    let defaults = UserDefaults(suiteName: suite)!
    defer { defaults.removePersistentDomain(forName: suite) }
    let history = Permissions.History(defaults: defaults)
    Permissions.presentWelcome(installed: false, using: history)
    Permissions.inputAccessDenied("测试设备访问受限",testing:false,using:history)
    precondition(!guide.isVisible && history.takeFailure(.input))
    app.appearance = NSAppearance(named:.aqua)
    Permissions.presentWelcome(installed: true, using: history)
    checkSettingsWindow(guide)
    precondition(guide.isVisible && guide.contentView === privacy)
    precondition(history.takeFailure(.files))
    diskCheck.performClick(nil)
    precondition(visibleLabels(privacy).contains("已覆盖"))
    Permissions.report(.files, using: history)
    precondition(visibleLabels(privacy).contains("访问受限") && !visibleLabels(privacy).contains("已覆盖"))
    precondition(visibleLabels(privacy).contains { $0.contains("上次访问文件被拒") })
    diskCheck.performClick(nil)
    precondition(visibleLabels(privacy).contains("访问受限"))
    // An actual device denial adds context without masking key-listening
    // changes between two failures or suppressing a non-destructive restart.
    Permissions.previewAccess = .init(policy:.denied, canListen:false)
    Permissions.inputAccessDenied("K380 访问受限", testing:false, using:history)
    precondition(visibleLabels(privacy).contains("未切换 · K380 访问受限"))
    precondition(visibleLabels(privacy).contains { $0.contains("上次访问键鼠受限") })
    privacy.layoutSubtreeIfNeeded()
    let deniedPreview = privacy.bitmapImageRepForCachingDisplay(in:privacy.bounds)!
    privacy.cacheDisplay(in:privacy.bounds,to:deniedPreview)
    try deniedPreview.previewPNG().write(to:URL(fileURLWithPath:"mac-permissions-device.png"))
    Permissions.previewAccess = .init(policy:.denied, canListen:true)
    Permissions.inputAccessDenied("K380 访问受限", testing:true, using:history)
    precondition(visibleLabels(privacy).contains("设备检测 · K380 访问受限"))
    precondition(visibleLabels(privacy).contains("部分可用") && !restartButton.isHidden && !repairButton.isHidden)
    Permissions.previewAccess = .init(policy:.granted, canListen:true)
    precondition(Permissions.refreshIfVisible() && restartButton.isHidden && repairButton.isHidden)
    precondition(visibleLabels(privacy).contains("输入监控已授权，请复查键鼠通道。"))
    precondition(!visibleLabels(privacy).contains { $0.contains("上次访问键鼠受限") })
    guide.close()
    Permissions.presentWelcome(installed: true, using: history)
    Permissions.report(.files, using: history)
    precondition(!guide.isVisible)
    Permissions.showGuide()
    precondition(visibleLabels(privacy).contains { $0.contains("上次访问文件被拒") })
    guide.close()
}
do {
    // A pending Detect is not consent to reopen the same guide at every
    // launch. Only the explicit recheck may reopen it if access is denied.
    let recheck = [Permissions.recheckArgument]
    Permissions.previewAccess = .init(policy:.denied, canListen:false)
    for _ in 0..<2 {
        Permissions.firstLaunch(resumingProbe:true, installed:true, arguments:[])
        precondition(!guide.isVisible)
    }
    Permissions.firstLaunch(resumingProbe:true, installed:true, arguments:recheck)
    precondition(guide.isVisible && restartButton.isHidden && !repairButton.isHidden)
    guide.close()
    Permissions.showGuide()
    precondition(restartButton.isHidden && !repairButton.isHidden)
    guide.close()
    Permissions.previewAccess = .init(policy:.granted, canListen:false)
    var resumed = [Permissions.InputAccess]()
    Permissions.inputChecked = { resumed.append($0) }
    defer { Permissions.inputChecked = nil }
    for arguments in [recheck, []] {
        resumed.removeAll()
        Permissions.firstLaunch(resumingProbe:true, installed:true, arguments:arguments)
        precondition(!guide.isVisible && resumed == [Permissions.previewAccess])
    }
    print("Quiet probe restoration, explicit recheck and already-granted restart passed.")
}
app.appearance = originalAppearance
print("Fixed dark settings and permission panel in both host appearances, refresh, reopen and dismissal passed.")

// Synthetic status events only. Exercise the same non-activating panel used
// by the menu bar app without starting clipboard or network monitoring.
let fileMessages = [MI_CLIP_FILE_PERMISSION, MI_CLIP_FILE_OFFLINE, MI_CLIP_FILE_MISSING,
                    MI_CLIP_FILE_CHANGED, MI_CLIP_FILE_KIND, MI_CLIP_FILE_REFERENCE,
                    MI_CLIP_FILE_UNAVAILABLE].map { code -> String in
    let notice = ClipboardNotice(phase: Int32(MI_CLIP_DONE), kind: ClipboardKind.files.rawValue,
                                 percent: -1, result: Int32(code))!
    precondition(notice.icon == .warning && ClipboardNotice.fileFailure(Int32(code)) == notice.message)
    return notice.message
}
precondition(Set(fileMessages).count == fileMessages.count)
do {
    let origin = ClipboardPose()
    let still = origin.sample(elapsed: 0, remaining: 0.01, motion: false)
    precondition(still.opacity == 1 && still.drop == 0)
    for hz in [60, 120, 144, 160, 240] {
        var last = origin
        for elapsed in stride(from: 0.0, through: ClipboardPose.enter, by: 0.1 / Double(hz)) {
            let p = origin.sample(elapsed: elapsed, remaining: 1, motion: true)
            precondition(p.opacity >= last.opacity && p.opacity <= 1 && p.drop <= last.drop && p.drop >= 0)
            last = p
        }
        last = origin.sample(elapsed: ClipboardPose.enter, remaining: 1, motion: true)
        precondition(last.opacity == 1 && last.drop == 0)
        for elapsed in stride(from: 0.0, through: ClipboardPose.exit, by: 0.1 / Double(hz)) {
            let p = origin.sample(elapsed: 1, remaining: ClipboardPose.exit - elapsed, motion: true)
            precondition(p.opacity <= last.opacity && p.opacity >= 0 && p.drop >= last.drop && p.drop <= 8)
            let resumed = p.sample(elapsed: 0, remaining: 1, motion: true)
            precondition(abs(resumed.opacity - p.opacity) < 0.0001 && resumed.drop == p.drop)
            last = p
        }
    }
}
let hud = ClipboardHUD()
func notifyHUD(_ token: UInt64, _ phase: Int32, _ kind: ClipboardKind, _ result: Int32 = 0) {
    hud.update(token: token, phase: phase, kind: kind.rawValue, percent: -1, result: result)
}
notifyHUD(1, Int32(MI_CLIP_PREPARING), .text)
notifyHUD(1, Int32(MI_CLIP_DONE), .text, Int32(MI_CLIP_SENT_TEXT))
precondition(!app.windows.contains { $0.contentView is ClipboardStage && $0.isVisible })
notifyHUD(2, Int32(MI_CLIP_DONE), .image, Int32(MI_CLIP_RECEIVED))
let hudWindow = app.windows.first { $0.contentView is ClipboardStage }!
let hudStage = hudWindow.contentView as! ClipboardStage
let pill = hudStage.pill
do {
    // At 1x the old rounded window movement could only draw 13 positions.
    // The stage should preserve all 26 samples without moving the panel.
    let base = hudWindow.frame
    var last: CGFloat = -13
    for i in 0..<26 {
        let pose = ClipboardPose().sample(elapsed:Double(i)/160,remaining:1,motion:true)
        hudStage.apply(pose,interactive:false)
        let shift = hudStage.layer!.sublayerTransform.m42
        precondition(shift > last && abs(shift + pose.drop) < 0.00001)
        precondition(hudWindow.frame == base)
        last = shift
    }
    hudStage.apply(ClipboardPose(opacity:1,drop:4),interactive:true)
    precondition(hudStage.layer!.sublayerTransform.m42 == 0 && pill.frame.minY == ClipboardPose.travel - 4)
    hudStage.apply(ClipboardPose(opacity:1,drop:0),interactive:false)
    precondition(hudStage.bounds.contains(pill.frame))
}
precondition(hudWindow.ignoresMouseEvents && !hudWindow.canBecomeMain && !hudWindow.canBecomeKey)
precondition(hudWindow.styleMask.contains(.nonactivatingPanel))
precondition(pill.notice?.message == "图片可粘贴")
notifyHUD(1, Int32(MI_CLIP_HIDE), .text)
precondition(pill.notice?.message == "图片可粘贴")
notifyHUD(2, Int32(MI_CLIP_DONE), .image, Int32(MI_CLIP_RECOVERED))
precondition(pill.notice?.icon == .success)
notifyHUD(3, Int32(MI_CLIP_DONE), .text, Int32(MI_CLIP_DECLINED))
precondition(pill.notice?.icon == .warning)
hud.clear(through: 3)
notifyHUD(3, Int32(MI_CLIP_DONE), .text, Int32(MI_CLIP_UNREACHABLE))
precondition(pill.notice == nil && !hudWindow.isVisible)

let threshold = UInt64(ClipboardContent.automaticLimit)
var answers = [Bool]()
notifyHUD(4, Int32(MI_CLIP_PREPARING), .files)
hud.confirm(token: 4, count: 2, bytes: threshold + 1) { answers.append($0) }
precondition(pill.notice?.message == "2 个文件 · 50.1 MB")
precondition(!hudWindow.ignoresMouseEvents && !hudWindow.canBecomeMain && !hudWindow.canBecomeKey)
let stale = pill.subviews.compactMap { $0 as? NSButton }.first { $0.title == "发送" }!
hud.confirm(token: 5, count: 2, bytes: 63 * 1024 * 1024 + 512 * 1024) { answers.append($0) }
precondition(pill.notice?.message == "2 个文件 · 63.5 MB")
stale.performClick(nil)
precondition(answers.isEmpty && !hudWindow.ignoresMouseEvents)
let buttons = pill.subviews.compactMap { $0 as? NSButton }
precondition(buttons.map { $0.title } == ["取消", "发送"])
let promptBitmap = pill.bitmapImageRepForCachingDisplay(in: pill.bounds)!
pill.cacheDisplay(in: pill.bounds, to: promptBitmap)
try promptBitmap.previewPNG().write(to: URL(fileURLWithPath:"mac-file-confirm.png"))
buttons[0].performClick(nil)
precondition(answers == [false] && hudWindow.ignoresMouseEvents && pill.subviews.isEmpty)
hud.confirm(token: 6, count: 32, bytes: 2 * 1024 * 1024 * 1024) { answers.append($0) }
precondition(pill.notice?.message == "32 个文件 · 2048 MB")
let send = pill.subviews.compactMap { $0 as? NSButton }.first { $0.title == "发送" }!
send.performClick(nil)
precondition(answers == [false, true] && hudWindow.ignoresMouseEvents)
hud.confirm(token: 7, count: 1, bytes: threshold + 1) { answers.append($0) }
notifyHUD(7, Int32(MI_CLIP_DONE), .files, Int32(MI_CLIP_CANCELLED))
precondition(answers == [false, true] && hudWindow.ignoresMouseEvents && pill.notice?.message == "已取消文件发送")
hud.clear(through: 7)

do {
    let laptop = NSRect(x:0,y:0,width:1470,height:956)
    let external = NSRect(x:-296,y:956,width:2048,height:1152)
    let moved = NSPoint(x:30,y:30)
    for overshoot:CGFloat in [0,0.25,0.5] {
        let trigger = NSPoint(x:external.midX,y:external.maxY+overshoot)
        precondition(ClipboardHUD.displayIndex([laptop,external],source:trigger,pointer:moved) == 1)
        precondition(ClipboardHUD.displayIndex([laptop],source:trigger,pointer:moved) == 0)
        precondition(ClipboardHUD.displayIndex([laptop,external],source:nil,pointer:trigger) == 1)
    }
    precondition(ClipboardHUD.displayIndex([],source:nil,pointer:moved) == nil)
    let sent = "已发送 · 鼠标 1 · 键盘 2"
    let waiting = "已发送 · 仅鼠标 1 · 目标端已检测到 K380"
    let warning = "已发送 · 仅鼠标 1 · K380 未连接"
    let examples = [(sent,false), (waiting,false), (warning,true), ("请手动切回鼠标 1、键盘 2",true)]
    for wide in [false,true] {
        let long = ClipboardPill.handoffSize(waiting,enlarged:wide)
        let short = ClipboardPill.handoffSize(sent,enlarged:wide)
        precondition(long.width > short.width && long.height == short.height)
        precondition(long.width > ClipboardPill.canvasSize(enlarged:wide).width)
        let sizes = examples.map { ClipboardPill.handoffSize($0.0,enlarged:wide) }
        let grid = NSSize(width:sizes.map { $0.width }.max()!, height:short.height*CGFloat(sizes.count))
        let scale = wide ? 1 : 2
        let rep = NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:Int(grid.width)*scale,pixelsHigh:Int(grid.height)*scale,
                                   bitsPerSample:8,samplesPerPixel:4,hasAlpha:true,isPlanar:false,
                                   colorSpaceName:.deviceRGB,bytesPerRow:0,bitsPerPixel:0)!
        rep.size = grid
        NSGraphicsContext.saveGraphicsState()
        let ctx = NSGraphicsContext(bitmapImageRep:rep)!
        NSGraphicsContext.current = ctx
        ctx.cgContext.clear(NSRect(origin:.zero,size:grid))
        for (index,example) in examples.enumerated() {
            let tile = ClipboardPill(frame:NSRect(origin:.zero,size:sizes[index]))
            tile.notice = ClipboardNotice(handoff:example.0,warning:example.1)
            ctx.cgContext.saveGState()
            ctx.cgContext.translateBy(x:(grid.width-tile.bounds.width)/2,y:CGFloat(examples.count-1-index)*short.height)
            tile.draw(tile.bounds)
            ctx.cgContext.restoreGState()
        }
        NSGraphicsContext.restoreGraphicsState()
        let filename = wide ? "mac-handoff-pill-wide.png" : "mac-handoff-pill.png"
        try rep.previewPNG().write(to:URL(fileURLWithPath:filename))
    }
    // A pending clipboard event used to swallow this result, and a
    // later reset could close it before a single frame was visible.
    notifyHUD(8, Int32(MI_CLIP_PREPARING), .files)
    hud.showHandoff(sent,warning:false,at:NSEvent.mouseLocation)
    let hardware = app.windows.first { $0 !== hudWindow && $0.isVisible && $0.contentView is ClipboardStage }!
    let result = (hardware.contentView as! ClipboardStage).pill
    precondition(result.notice?.message == sent && result.notice?.icon == .success)
    precondition(hardware.ignoresMouseEvents && !hardware.canBecomeKey && !hardware.canBecomeMain)
    precondition(hardware.styleMask.contains(.nonactivatingPanel))
    precondition(hardware.collectionBehavior.contains(.fullScreenAuxiliary))
    hud.clear(through:8)
    precondition(hardware.isVisible && result.notice?.message == sent)
    // Test both arrival orders. Neither window can take over the consent
    // buttons or terminate the other's timer.
    hud.confirm(token:9,count:1,bytes:threshold+1) { answers.append($0) }
    precondition(hardware.isVisible && hudWindow.isVisible && !hardware.frame.intersects(hudWindow.frame))
    hud.showHandoff(waiting,warning:false)
    precondition(result.notice?.message == waiting && pill.notice?.icon == .confirmation)
    precondition(!hardware.frame.intersects(hudWindow.frame))
    hud.showHandoff(warning,warning:true)
    precondition(result.notice?.icon == .warning && !hardware.frame.intersects(hudWindow.frame))
    precondition(answers == [false,true] && !hudWindow.ignoresMouseEvents && hardware.ignoresMouseEvents)
    pill.subviews.compactMap { $0 as? NSButton }.first { $0.title == "取消" }!.performClick(nil)
    precondition(answers == [false,true,false] && !hudWindow.isVisible && hardware.isVisible)
    notifyHUD(10, Int32(MI_CLIP_SENDING), .files)
    RunLoop.main.run(until:Date(timeIntervalSinceNow:ClipboardPose.enter + 0.08))
    precondition(pill.notice?.icon == .progress && hardware.contentView?.alphaValue == 1)
    hud.showHandoff(sent,warning:false)
    precondition(result.notice?.message == sent && !hardware.frame.intersects(hudWindow.frame))
    hud.clear(through:10)
    precondition(hardware.isVisible && !hudWindow.isVisible)
}
print("Handoff source display, independent passive results, clipboard coexistence and standard/wide previews passed.")

let examples: [(Int32, ClipboardKind, Int32, Int32, String)] = [
    (Int32(MI_CLIP_PREPARING), .image, -1, 0, "正在处理图片"),
    (Int32(MI_CLIP_SENDING), .image, 42, 0, "正在发送图片 42%"),
    (Int32(MI_CLIP_RECEIVING), .files, 78, 0, "正在接收文件 78%"),
    (Int32(MI_CLIP_APPLYING), .image, -1, 0, "正在写入剪贴板"),
    (Int32(MI_CLIP_WAITING), .image, -1, 0, "等待对端接收"),
    (Int32(MI_CLIP_DONE), .image, -1, Int32(MI_CLIP_SENT), "图片已送达"),
    (Int32(MI_CLIP_DONE), .files, -1, Int32(MI_CLIP_RECEIVED_FILES), "文件可粘贴"),
    (Int32(MI_CLIP_DONE), .text, -1, Int32(MI_CLIP_UNREACHABLE), "请检查对端的同步设置")
]
for enlarged in [false,true] {
    let tileSize = ClipboardPill.canvasSize(enlarged: enlarged)
    let hudPreview = ClipboardPill(frame: NSRect(origin: .zero, size: tileSize))
    let grid = NSSize(width: tileSize.width * 2, height: tileSize.height * 4)
    let scale = enlarged ? 1 : 2
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(grid.width)*scale, pixelsHigh: Int(grid.height)*scale,
                               bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                               colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    rep.size = grid
    NSGraphicsContext.saveGraphicsState()
    let ctx = NSGraphicsContext(bitmapImageRep: rep)!
    NSGraphicsContext.current = ctx
    for (index, item) in examples.enumerated() {
        hudPreview.notice = ClipboardNotice(phase: item.0, kind: item.1.rawValue, percent: item.2, result: item.3)
        precondition(hudPreview.notice?.message == item.4)
        ctx.cgContext.saveGState()
        ctx.cgContext.translateBy(x: CGFloat(index % 2)*tileSize.width, y: CGFloat(3-index / 2)*tileSize.height)
        hudPreview.draw(hudPreview.bounds)
        ctx.cgContext.restoreGState()
    }
    NSGraphicsContext.restoreGraphicsState()
    let filename = enlarged ? "mac-clipboard-wide.png" : "mac-clipboard.png"
    try rep.previewPNG().write(to: URL(fileURLWithPath: filename))
}
print("Clipboard HUD phases, progress, quiet text, stale callbacks and non-activating panel passed.")
