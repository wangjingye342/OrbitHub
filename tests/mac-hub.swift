
// Appended to the existing offscreen AppKit test. No system-wide shortcut,
// network session, user's files, or general pasteboard are used here.
do {
    let suite = "OrbitHub.Tests." + UUID().uuidString
    let ephemeral = UserDefaults(suiteName: suite)!
    defer { ephemeral.removePersistentDomain(forName: suite) }
    let prefs = HubPreferences(ephemeral)
    // Model the LaunchAgent entirely in memory. No installed plist, login
    // preference or running application is inspected or modified here.
    do {
        let current = "/Applications/OrbitHub.app/Contents/MacOS/OrbitHub"
        let old = "/Applications/MonitorInput.app/Contents/MacOS/MonitorInput"
        let agent: [String: Any] = [
            "Label": "cn.monitorinput.switcher", "ProgramArguments": [old, "--quiet", "my profile"],
            "RunAtLoad": true, "KeepAlive": false, "ProcessType": "Background"
        ]
        precondition(Autostart.usableDestination(current, readOnly: false))
        precondition(!Autostart.usableDestination(current, readOnly: true))
        precondition(!Autostart.usableDestination("/Volumes/OrbitHub" + current, readOnly: false))
        precondition(!Autostart.usableDestination("/private/var/folders/q/Temp/AppTranslocation/id/d" + current, readOnly: false))
        precondition(!Autostart.usableDestination("/Users/test/AppTranslocation/abc" + current, readOnly: false))
        let fixed = Autostart.repaired(agent, executable: current)!
        precondition(fixed["ProgramArguments"] as? [String] == [current, "--quiet", "my profile"])
        precondition(fixed["ProcessType"] as? String == "Background" && fixed["KeepAlive"] as? Bool == false)
        precondition(fixed["Program"] == nil && Autostart.repaired(fixed, executable: current) == nil)
        precondition(Autostart.repaired(agent, executable: "/Volumes/OrbitHub" + current) == nil)
        var custom = agent
        custom["Program"] = old
        precondition(Autostart.repaired(custom, executable: current)?["Program"] as? String == current)
        custom["Program"] = "/bin/echo"
        precondition(Autostart.repaired(custom, executable: current) == nil)
        custom = agent
        custom["ProgramArguments"] = ["/Applications/Other.app/Contents/MacOS/Other"]
        precondition(Autostart.repaired(custom, executable: current) == nil)
        custom["ProgramArguments"] = []
        precondition(Autostart.repaired(custom, executable: current) == nil)
        custom = agent
        custom["Disabled"] = true
        precondition(Autostart.repaired(custom, executable: current) == nil)
        custom = agent
        custom["RunAtLoad"] = false
        precondition(Autostart.repaired(custom, executable: current) == nil)
        custom = agent
        custom["Label"] = "example.other"
        precondition(Autostart.repaired(custom, executable: current) == nil)
    }
    // Both navigation treatments must expose all six pages and map the
    // arrow keys to the visual order without loading any actual settings.
    for sidebar in [true,false] {
        let tabs = SettingsTabs(selected:0,sidebar:sidebar)
        tabs.frame = NSRect(x:0,y:0,width:sidebar ? 142 : 526,height:sidebar ? SettingsTabs.sidebarHeight : 52)
        tabs.needsLayout = true
        tabs.layoutSubtreeIfNeeded()
        let buttons = tabs.subviews.compactMap { $0 as? NSButton }.sorted { $0.tag < $1.tag }
        precondition(buttons.map(\.title) == SettingsSection.allCases.map(\.title))
        let frames = buttons.map(\.frame)
        precondition(frames.allSatisfy { tabs.bounds.contains($0) && $0.height >= 32 })
        for (previous,next) in zip(frames,frames.dropFirst()) {
            precondition(sidebar ? next.minY > previous.minY : next.minX > previous.minX)
        }
        let gap = sidebar ? frames[4].minY-frames[3].maxY : frames[4].minX-frames[3].maxX
        precondition(gap >= 14)
        var chosen = -1
        tabs.onSelect = { [weak tabs] index in
            chosen = index
            tabs?.select(index,animate:false)
        }
        let arrow = NSEvent.keyEvent(with:.keyDown,location:.zero,modifierFlags:[],timestamp:1,
            windowNumber:0,context:nil,characters:"",charactersIgnoringModifiers:"",
            isARepeat:false,keyCode:sidebar ? 125 : 124)!
        tabs.keyDown(with:arrow)
        precondition(chosen == 1 && tabs.selected == 1)
        precondition(tabs.focusRingType == .none && buttons[1].focusRingType == .none)
        precondition(buttons[0].focusRingType != .none)

        // The destination is already selected while both indicator edges
        // travel across the divider. Reversing must start at that same pose.
        tabs.select(4,animate:false)
        precondition(buttons[1].focusRingType != .none && buttons[4].focusRingType == .none)
        func checkIndicator(_ position:CGFloat) {
            let indicator = tabs.marker(at:position)
            precondition(indicator.focus == indicator.fill.insetBy(dx:1,dy:1))
            precondition(tabs.bounds.contains(indicator.fill))
        }
        let start = CGFloat(3)
        let halfway = tabs.selectionPosition(from:start,elapsed:1.0/30)
        precondition(halfway > 3 && halfway < 4)
        precondition(tabs.marker(at:halfway).fill != frames[tabs.selected])
        for hz in [60,120,160] {
            var previous = start
            for tick in 0...hz/4 {
                let current = tabs.selectionPosition(from:start,elapsed:Double(tick)/Double(hz))
                precondition(current >= previous && current <= 4)
                checkIndicator(current)
                previous = current
            }
            precondition(previous == 4 && tabs.marker(at:previous).fill == frames[4])
        }
        tabs.select(2,animate:false)
        precondition(tabs.selectionPosition(from:halfway,elapsed:0) == halfway)
        let reversed = tabs.selectionPosition(from:halfway,elapsed:1.0/60)
        precondition(reversed < halfway && reversed > 2)
        checkIndicator(reversed)
    }
    precondition(prefs.hover == .automatic && prefs.shortcut == .space && prefs.showMenu)
    precondition(HubShortcut(rawValue:4) == .shiftSpace && HubShortcut.menu.last == .off)
    precondition(HubShortcut.shiftSpace.binding == HandoffBinding(key:49,modifiers:[.control,.shift]))
    precondition(prefs.modules == HubModules() && prefs.modules.visible == [.shelf,.display,.clipboard,.voice])
    precondition(HubModule.voice.rawValue == Int32(MI_HUB_VOICE))
    ephemeral.set(0x321,forKey:"Hub.ModuleOrder")
    precondition(prefs.modules == HubModules())
    ephemeral.set(0x123,forKey:"Hub.ModuleOrder")
    precondition(prefs.modules.visible == [.clipboard,.display,.shelf])
    prefs.modules = HubModules(order:0x321,shelfUnits:2)
    precondition(HubPreferences(UserDefaults(suiteName:suite)!).modules.visible == [.shelf,.display,.clipboard])
    let custom = HubModules(order:0x54321,shelfUnits:3)
    prefs.modules = custom
    precondition(HubPreferences(UserDefaults(suiteName:suite)!).modules == custom)
    prefs.modules = HubModules(order:0,shelfUnits:1)
    precondition(prefs.modules.visible.isEmpty && prefs.modules.shelfUnits == 1)
    ephemeral.set(0x33,forKey:"Hub.ModuleOrder")
    ephemeral.set(9,forKey:"Hub.ShelfUnits")
    precondition(prefs.modules == HubModules())
    app.appearance = NSAppearance(named:.aqua)
    let editor = HubLayoutEditor(prefs.modules)
    checkSettingsWindow(editor.panel,cards:false)
    let background = editor.panel.contentView!.subviews.compactMap { $0 as? NSBox }.first!
    checkSettingsColor(background.fillColor,0x292c32)
    app.appearance = NSAppearance(named:.darkAqua)
    checkSettingsWindow(editor.panel,cards:false)
    app.appearance = originalAppearance
    editor.move(HubModule.voice.rawValue,by:-3)
    precondition(editor.draft.visible == [.voice,.shelf,.display,.clipboard])
    editor.toggle(.voice)
    precondition(editor.draft.visible == [.shelf,.display,.clipboard])
    editor.toggle(.device)
    editor.move(HubModule.device.rawValue, by:-1)
    precondition(editor.draft.visible == [.shelf,.display,.device,.clipboard] && prefs.modules == HubModules())
    editor.toggle(.shelf)
    precondition(editor.draft.visible == [.display,.device,.clipboard])
    editor.restore()
    precondition(editor.draft == HubModules())
    let editView = editor.panel.contentView!
    editView.layoutSubtreeIfNeeded()
    let editorPNG = editView.bitmapImageRepForCachingDisplay(in:editView.bounds)!
    editView.cacheDisplay(in:editView.bounds,to:editorPNG)
    try editorPNG.previewPNG().write(to:URL(fileURLWithPath:"mac-hub-editor.png"))
    prefs.showMenu = false
    precondition(!prefs.needsIcon(hotKeyAvailable: true, hasTrigger: true))
    precondition(prefs.needsIcon(hotKeyAvailable: false, hasTrigger: true))
    prefs.hover = .notch
    prefs.shortcut = .off
    let saved = HubPreferences(UserDefaults(suiteName: suite)!)
    precondition(!saved.showMenu && saved.hover == .notch && saved.shortcut == .off)
    precondition(saved.needsIcon(hotKeyAvailable: false, hasTrigger: false))
    precondition(!saved.needsIcon(hotKeyAvailable: false, hasTrigger: true))
    prefs.hover = .off
    precondition(prefs.needsIcon(hotKeyAvailable: false, hasTrigger: true))
    precondition(HubShelf.cleanKey(" 1234567890abcdef1234567890ABCDEF ") == "1234567890abcdef1234567890abcdef")
    precondition(HubShelf.cleanKey("invalid") == nil)
    precondition(HubShelf.cleanKey(String(repeating: "0", count: 32) + "\0") == nil)

    let builtIn = HubAnchor(frame: NSRect(x: 0, y: 0, width: 1512, height: 982),
                            camera: NSRect(x: 662, y: 950, width: 188, height: 32))
    precondition(builtIn.window.midX == 756 && builtIn.window.maxY == 982)
    precondition(builtIn.hit(NSPoint(x: 756,y: 958), mode: .notch))
    precondition(!builtIn.hit(NSPoint(x: 756,y: 942), mode: .automatic))
    precondition(!builtIn.hit(NSPoint(x: 756,y: 958), mode: .off))
    let external = HubAnchor(frame: NSRect(x: -2560,y: -110,width: 2560,height: 1080), camera: nil)
    // No live HID requests, event hooks or hot-key registration in previews.
    do {
        // The preceding toolbar tests deliberately turned off both entry
        // points. Editing handoff options must preserve those choices.
        let priorHover = prefs.hover, priorShortcut = prefs.shortcut
        let priorScreens = prefs.triggerScreens
        precondition(priorHover == .off && priorShortcut == .off && priorScreens.isEmpty)
        let options = HandoffOptions(ephemeral)
        precondition(!options.enabled && options.edge == .off && options.mouse == .vertical)
        precondition(options.chordEdge == .off && options.delay == 180 && options.directEnabled)
        precondition(options.chord == .defaultChord && options.direct == .defaultDirect)
        precondition(options.direct.label == "⌃⌥ K" && options.chord.label == "⌃ Control")
        precondition(HandoffEdge.allCases == [.off,.left,.right,.top,.bottom])
        precondition(HandoffOptions.delays == [100,180,300,500])
        let local = HandoffChannels(mouse:1,keyboard:2)
        precondition(options.channels == local)
        precondition(HandoffKeyboard.allCases.map { $0.label } == ["K380","MX Keys"])
        precondition(HandoffKeyboard.mxKeys.rawValue == 4)
        precondition(!options.allowExchanged && options.direct.usage == 14 && options.direct.modifierCode == 3)
        precondition(HandoffBinding(usage:0x1002,mods:0) == HandoffBinding(button:2))
        precondition(HandoffBinding(usage:0x1001,mods:0) == nil)
        precondition(HandoffBinding(usage:0,mods:1) == .defaultChord)
        precondition(HandoffBinding(usage:14,mods:10) == HandoffBinding.defaultDirect.exchanged)
        precondition(HandoffBinding(usage:69,mods:0)?.label == "F12")
        precondition(HandoffBinding(usage:104,mods:0)?.label == "F13")
        precondition(HandoffBinding(usage:14,mods:16) == nil)
        precondition(ephemeral.object(forKey:"Handoff.Channels") == nil)
        // Preserve both explicit and implicit same-slot settings on upgrade.
        ephemeral.set(true,forKey:"Handoff.Enabled")
        precondition(options.channels == HandoffChannels(mouse:2,keyboard:2))
        ephemeral.set(1,forKey:"Handoff.Local")
        precondition(options.channels == HandoffChannels(mouse:1,keyboard:1))
        options.edge = .right
        precondition(options.channels == HandoffChannels(mouse:1,keyboard:1))
        options.channels = local
        precondition(ephemeral.integer(forKey:"Handoff.Local") == 1 && options.channels == local)
        for key in ["Handoff.Enabled","Handoff.Local","Handoff.Edge","Handoff.Channels"] {
            ephemeral.removeObject(forKey:key)
        }
        options.enabled = true
        options.edge = .left
        options.mouse = .master3
        let reloaded = HandoffOptions(UserDefaults(suiteName:suite)!)
        precondition(reloaded.enabled && reloaded.channels == local)
        for m:Int32 in [1,2,3] {
            for k:Int32 in [1,2,3] {
                let pair = HandoffChannels(mouse:m,keyboard:k)
                options.channels = pair
                precondition(reloaded.channels == pair)
            }
        }
        options.channels = local
        options.channels = HandoffChannels(mouse:4,keyboard:1)
        options.channels = HandoffChannels(mouse:2,keyboard:0)
        precondition(reloaded.channels == local)
        precondition(reloaded.edge == .left && reloaded.mouse == .master3)
        precondition(reloaded.directEnabled && reloaded.chordEdge == .off)
        for delay in HandoffOptions.delays {
            options.delay = delay
            precondition(reloaded.delay == delay)
        }
        options.delay = 0
        precondition(reloaded.delay == 500)
        let normalKey = HandoffBinding(key:0)
        let commandKey = HandoffBinding(key:0,modifiers:.command)
        let side = HandoffBinding(button:3,modifiers:.shift)
        precondition(normalKey.validChord && !normalKey.validDirect)
        precondition(commandKey.validDirect && commandKey.label == "⌘ A")
        precondition(HandoffBinding(key:122).validDirect && HandoffBinding(key:122).label == "F1")
        precondition(HandoffBinding(key:123).validDirect)
        precondition(!HandoffBinding(key:0,modifiers:.shift).validDirect)
        precondition(HandoffBinding.defaultChord.validChord && !HandoffBinding.defaultChord.validDirect)
        precondition(!HandoffBinding().validChord && !HandoffBinding(key:999).validChord)
        precondition(!HandoffBinding(key:0,button:4).validChord)
        for button in [-1,0,1,32] { precondition(!HandoffBinding(button:button).validChord) }
        for button in [2,3,4,5,31] {
            let binding = HandoffBinding(button:button)
            precondition(binding.validChord && binding.validDirect && binding.buttonMask == 1 << button)
        }
        options.chordEdge = .bottom
        options.direct = side
        options.chord = normalKey
        options.direct = normalKey
        precondition(reloaded.chord == normalKey && reloaded.direct == side)
        precondition(reloaded.edge == .left && reloaded.chordEdge == .bottom)
        func plan(_ allowed:Bool = true) -> HandoffPlan {
            HandoffPlan(reloaded,toolbar:.space,canCheckKey:allowed)
        }
        // Mapped enable flags do not replace the pre-existing manual edges.
        let mappedOptions = HandoffOptions(ephemeral,mapped:{ true })
        precondition(mappedOptions.edge == .left && mappedOptions.chordEdge == .bottom)
        mappedOptions.edge = .off
        mappedOptions.chordEdge = .right
        let savedMap = HandoffOptions(UserDefaults(suiteName:suite)!,mapped:{ true })
        precondition(savedMap.edge == .off && savedMap.chordEdge == .right)
        precondition(options.edge == .left && options.chordEdge == .bottom)
        let original = options.portable
        var synced = MIDeskTriggers(edge:4,chordEdge:3,direct:1,chordKey:0,chordMods:1,directKey:14,directMods:3)
        precondition(options.merge(synced,toolbar:.space).isEmpty)
        precondition(reloaded.edge == .bottom && reloaded.direct == .defaultDirect)
        precondition(plan().extraDirect == nil && plan().extraChord == nil)
        options.allowExchanged = true
        precondition(plan().extraDirect == HandoffBinding.defaultDirect.exchanged)
        precondition(plan().extraChord == HandoffBinding(modifiers:.command))
        synced.directKey = 44
        synced.directMods = 10
        precondition(options.merge(synced,toolbar:.space).isEmpty)
        precondition(plan().extraDirect == nil && !plan().warnings.isEmpty)
        synced.directKey = 999
        synced.edge = 2
        precondition(!options.merge(synced,toolbar:.space).isEmpty)
        precondition(reloaded.edge == .right && reloaded.direct.usage == 44)
        options.allowExchanged = false
        precondition(options.merge(original,toolbar:.space).isEmpty)
        precondition(plan().warnings.isEmpty && plan().delay == 0.5 && plan().direct == side)
        precondition(plan(false).chordEdge == .off && !plan(false).warnings.isEmpty)
        precondition(plan(false).warnings.contains { $0.contains("输入监控") })
        precondition(plan(false).edge == .left && plan(false).direct == side)
        options.chord = side
        precondition(plan(false).chordEdge == .bottom && plan().direct == nil && !plan().warnings.isEmpty)
        options.chordEdge = .off
        precondition(plan().direct == side && plan().warnings.isEmpty)
        options.direct = HandoffBinding(key:49,modifiers:[.control,.option])
        precondition(plan().direct == nil && !plan().warnings.isEmpty)
        options.direct = HandoffBinding(key:49,modifiers:[.control,.shift])
        precondition(plan().direct == options.direct)
        precondition(HandoffPlan(options,toolbar:.shiftSpace,canCheckKey:true).direct == nil)
        options.direct = .defaultDirect
        options.chordEdge = .top
        options.chord = .defaultChord
        options.directEnabled = false
        precondition(plan().direct == nil && plan().edge == .left && plan().chordEdge == .top)
        options.enabled = false
        precondition(plan().direct == nil && plan().edge == .off && plan().chordEdge == .off)
        options.enabled = true
        precondition(plan().edge == .left && plan().chordEdge == .top && !reloaded.directEnabled)
        options.directEnabled = true
        precondition(plan(false).direct == HandoffBinding.defaultDirect && plan(false).warnings.isEmpty)
        precondition(reloaded.channels == local && reloaded.mouse == .master3)
        precondition(prefs.hover == priorHover && prefs.shortcut == priorShortcut &&
                     prefs.triggerScreens == priorScreens && !prefs.showMenu)
        let screens = [HubTriggerScreen(id:1,key:"L",name:"Same",anchor:external),
                       HubTriggerScreen(id:2,key:"R",name:"Same",anchor:builtIn)]
        // Both counters can have exactly the same origin on this Mac.
        // A delayed second read must not look like an indefinitely held key.
        func typing(down:Double,up:Double,latency:Double) -> Bool {
            var elapsed = 0.0
            return HubHandoff.typing { type in
                defer { elapsed += latency }
                return (type == .keyUp ? up : down) + elapsed
            }
        }
        for delay in [0.0,0.000002,0.0003,0.012] {
            precondition(!typing(down:30,up:30,latency:delay))
            precondition(!typing(down:3,up:2,latency:delay))
            precondition(typing(down:0.1,up:0.02,latency:delay))
            precondition(typing(down:40,up:50,latency:delay)) // held, repeat off
        }
        let ordered = DeviceScreens(Array(screens.reversed()))
        precondition(ordered.mask(["L":"Same"]) == 1 && ordered.mask(["R":"Same"]) == 2)
        precondition(ordered.mask(["unplugged":"Offline"]) == -1)
        precondition(ordered.selection(0)?.isEmpty == true && ordered.selection(2) == ["R":"Same"])
        precondition(ordered.selection(4) == nil && ordered.selection(-1) == nil)
        precondition(ordered.context == DeviceScreens(screens).context)
        precondition(DeviceScreens([screens[0],screens[0]]).mask([:]) == -1)
        let coded = HubPort.deviceCodes([InputSource(code:0x0F,title:"My Mac"),
                                          InputSource(code:0x10,title:"DisplayPort")],monitorKey:"LHC907D")
        precondition(coded == [0x30F,0x110])
        var gate = HandoffGate()
        func sample(_ x:CGFloat, _ t:TimeInterval, _ y:CGFloat = 500, edge:HandoffEdge = .left,
                    selected:[String:String] = [:], excluded:CGDirectDisplayID? = nil,
                    busy:Bool = false, dwell:TimeInterval = HandoffGate.dwell) -> Bool {
            gate.sample(NSPoint(x:x,y:y),at:t,edge:edge,screens:screens,selected:selected,
                        excluded:excluded,dwell:dwell,busy:busy)
        }
        precondition(!sample(-2560,0) && !sample(-2560,0.5)) // parked at launch
        precondition(!sample(-2400,1) && !sample(-2560,1.1) && !sample(-2560,1.27))
        precondition(sample(-2560,1.29) && !sample(-2560,1.51)) // single transition
        precondition(!sample(-2556,1.6) && !sample(-2560,1.8) && !sample(-2560,2.2))
        precondition(!sample(-2400,3) && !sample(-2560,3.1,busy:true) && !sample(-2560,3.4))
        precondition(!sample(-2400,4) && !sample(-2560,4.1,-109) && !sample(-2560,4.4,-109))
        precondition(!sample(-2400,5) && !sample(-2560,5.1,excluded:1) && !sample(-2560,5.4))
        precondition(!sample(-2400,6) && !sample(-2560,6.1,selected:["R":"Same"]) && !sample(-2560,6.4))
        precondition(!sample(100,7) && !sample(0,7.1,selected:["R":"Same"]) && !sample(0,7.5))
        precondition(!sample(-100,8,edge:.right) && !sample(-1,8.1,edge:.right) && !sample(-1,8.4,edge:.right))
        precondition(!sample(1200,9,edge:.right) && !sample(1511.5,9.1,edge:.right))
        precondition(sample(1511.5,9.3,edge:.right))
        precondition(!sample(1200,10,edge:.off) && !sample(1511,11,edge:.off))
        precondition(!sample(-2400,12) && !sample(-2560,12.1) && !sample(-2560,13.5))
        // AppKit positive Y points up. Reject an exposed ledge on a lower
        // display even when the higher screen is outside the selection.
        precondition(!sample(-100,14,500,edge:.top))
        precondition(!sample(-100,14.1,970,edge:.top,selected:["L":"Same"]))
        precondition(!sample(-100,14.5,970,edge:.top,selected:["L":"Same"]))
        precondition(!sample(100,15,500,edge:.bottom) && !sample(100,15.1,0,edge:.bottom))
        precondition(!sample(100,15.5,0,edge:.bottom))
        precondition(!sample(100,16,500,edge:.top) && !sample(100,16.1,982,edge:.top))
        precondition(!sample(100,16.59,982,edge:.top,dwell:0.5))
        precondition(sample(100,16.61,982,edge:.top,dwell:0.5))
        precondition(!sample(-100,17,500,edge:.bottom) && !sample(-100,17.1,-110,edge:.bottom))
        precondition(!sample(-100,17.14,-110,edge:.bottom,dwell:HandoffGate.heldDwell))
        precondition(sample(-100,17.15,-110,edge:.bottom,dwell:HandoffGate.heldDwell))
        precondition(!sample(-10,18,500,edge:.bottom) && !sample(-10,18.1,-110,edge:.bottom))
        precondition(!sample(-10,18.5,-110,edge:.bottom))
        // Arriving unmodified disarms a held gesture. Pressing Control
        // later while the pointer is parked must never switch hosts.
        precondition(!sample(200,19,500,edge:.top))
        precondition(!sample(200,19.1,982,edge:.top,busy:true,dwell:HandoffGate.heldDwell))
        precondition(!sample(200,19.2,982,edge:.top,dwell:HandoffGate.heldDwell))
        precondition(!sample(200,19.3,982,edge:.top,dwell:HandoffGate.heldDwell))
        precondition(!sample(200,19.4,900,edge:.top))
        precondition(!sample(200,19.5,982,edge:.top,dwell:HandoffGate.heldDwell))
        precondition(sample(200,19.6,982,edge:.top,dwell:HandoffGate.heldDwell))
        // Offset screens have exposed ledges. Only a mapped route may use
        // them. A local screen along the ray still wins even if unselected.
        do {
            let ledge = NSPoint(x:-400,y:970)
            precondition(HandoffGate.eligibleFrame(ledge,edge:.top,screens:screens,
                selected:[:],excluded:nil) == nil)
            precondition(HandoffGate.eligibleFrame(ledge,edge:.top,screens:screens,
                selected:[:],excluded:nil,mapped:true) == external.frame)
            precondition(HandoffGate.eligibleFrame(ledge,edge:.top,screens:screens,
                selected:["R":"Same"],excluded:nil,mapped:true) == nil)
            precondition(HandoffGate.eligibleFrame(NSPoint(x:-0.25,y:585),edge:.right,screens:screens,
                selected:["L":"Same"],excluded:nil,mapped:true) == nil)
            let b = MIDeskRoute(mouse:1,keyboard:2,ml:2,kl:1,mt:1,kt:2,slot:1)
            let c = MIDeskRoute(mouse:1,keyboard:2,ml:2,kl:1,mt:3,kt:3,slot:2)
            var changed = c
            changed.kt = 2
            precondition(HandoffDestination(changed) != HandoffDestination(c))
            // The OS can relaunch the app with no arguments. Only the same
            // read-only probe may resume, once and within five minutes.
            let before = HandoffProbeRetry(defaults:ephemeral)
            let after = HandoffProbeRetry(defaults:UserDefaults(suiteName:suite)!)
            let route = HandoffDestination(c)
            let t = Date(timeIntervalSinceReferenceDate:1200)
            before.record(route,at:t)
            precondition(!after.take(route,granted:false,at:t))
            precondition(after.take(route,granted:true,at:t.addingTimeInterval(10)))
            precondition(!before.take(route,granted:true,at:t.addingTimeInterval(11)))
            for invalid in [HandoffDestination(b),HandoffDestination(changed)] {
                before.record(route,at:t)
                precondition(!after.take(invalid,granted:true,at:t))
                precondition(!after.matches(route,at:t))
            }
            for dt in [-1.0,300,600] {
                before.record(route,at:t)
                precondition(!after.take(route,granted:true,at:t.addingTimeInterval(dt)))
            }
            before.record(route,at:t)
            after.clear()
            precondition(!before.matches(route,at:t))
            var tracked = HandoffGate()
            func hit(_ t:Double, _ r:MIDeskRoute, _ y:CGFloat = 970) -> Bool {
                tracked.sample(NSPoint(x:-400,y:y),at:t,edge:.top,screens:screens,selected:[:],
                    excluded:nil,mapped:true,resolve:{ _ in HandoffDestination(r) },busy:false)
            }
            precondition(!hit(1,b,740) && !hit(1.03,b) && !hit(1.17,c))
            precondition(!hit(1.25,c) && !hit(1.31,changed) && !hit(1.41,changed))
            precondition(hit(1.51,changed) && tracked.destination == HandoffDestination(changed))
            precondition(!hit(2,b,740) && !hit(4,b) && !hit(4.25,b))

            // Long and repeated pushes at an edge with no remote neighbour
            // must not start a dwell, ask AX about a menu or wake hardware.
            var empty = b
            empty.slot = -1
            for delay in [HandoffGate.heldDwell,0.1,0.18,0.3,0.5] {
                var idle = HandoffGate()
                for tick in 0..<300 {
                    let point = NSPoint(x:-400,y:tick % 40 == 0 ? 740 : 970)
                    precondition(!idle.sample(point,at:Double(tick)*0.02,edge:.top,
                        screens:screens,selected:[:],excluded:nil,dwell:delay,mapped:true,
                        resolve:{ _ in HandoffDestination(empty) },
                        topCheck:{ _ in preconditionFailure("unmapped edge queried menu") },busy:false))
                    precondition(!idle.dwelling && !idle.canPrepare)
                }
            }
            // Leaving the mapped segment while a preflight is running
            // invalidates it. A later valid push remains available.
            precondition(!hit(4.3,b,740) && !hit(4.32,b) && !hit(4.38,b) && tracked.canPrepare)
            precondition(!hit(4.4,empty) && !tracked.dwelling && !tracked.canPrepare)
            precondition(!hit(4.42,b,740) && !hit(4.45,b) && hit(4.66,b))

            // Only a stable, mapped and menu-cleared automatic dwell may
            // overlap discovery. The original deadline still owns the send.
            for ms in [100,180,300,500] {
                var g = HandoffGate()
                func sampleAt(_ dt:Int,_ menu:HandoffTopVisit.State = .clear,
                              _ r:MIDeskRoute = b,_ y:CGFloat = 970) -> Bool {
                    g.sample(NSPoint(x:-400,y:y),at:10+Double(dt)/1000,edge:.top,
                             screens:screens,selected:[:],excluded:nil,dwell:Double(ms)/1000,
                             mapped:true,resolve:{ _ in HandoffDestination(r) },topCheck:{ _ in menu },busy:false)
                }
                let lead = Int(mi_edge_prepare_ms(Int32(ms)))
                precondition(lead >= 32 && ms-lead <= 240)
                precondition(!sampleAt(-20,.clear,b,740) && !sampleAt(0))
                precondition(!sampleAt(lead-1) && !g.canPrepare)
                precondition(!sampleAt(lead+1,.checking) && !g.canPrepare)
                precondition(!sampleAt(lead+10) && g.canPrepare)
                precondition(!sampleAt(ms-1) && g.canPrepare)
                precondition(sampleAt(ms+1) && !g.canPrepare)
            }
            let original = MIHandoffPointer(product:0xc52b,location:42)
            let aborted = HandoffPreparation(side:.top,began:0,target:route,pointer:original)
            precondition(aborted.matches(.top,route,original))
            precondition(!aborted.matches(.bottom,route,original))
            precondition(!aborted.matches(.top,HandoffDestination(changed),original))
            precondition(!aborted.matches(.top,route,MIHandoffPointer(product:0xc52b,location:43)))
            aborted.resolve(nil)
            aborted.resolve { preconditionFailure("cancelled approach reused") }
            precondition(!aborted.confirm())
            let fresh = HandoffPreparation(side:.top,began:1,target:route,pointer:original)
            let waiting = DispatchSemaphore(value:0), finished = DispatchSemaphore(value:0)
            DispatchQueue.global().async {
                waiting.signal()
                precondition(fresh.confirm())
                finished.signal()
            }
            precondition(waiting.wait(timeout:.now()+2) == .success)
            precondition(finished.wait(timeout:.now()+0.015) == .timedOut)
            fresh.resolve { true }
            precondition(finished.wait(timeout:.now()+2) == .success)
            precondition(!fresh.confirm())

            // The left display's exposed top is 12pt lower. A diagonal
            // flick can skip the entire interior of the right display.
            func flick(_ x:CGFloat, _ y:CGFloat, _ t:Double, selected:[String:String] = [:],
                       excluded:CGDirectDisplayID? = nil, busy:Bool = false) -> Bool {
                tracked.sample(NSPoint(x:x,y:y),at:t,edge:.top,screens:screens,selected:selected,
                    excluded:excluded,mapped:true,resolve:{ _ in HandoffDestination(b) },busy:busy)
            }
            precondition(!flick(-80,954,5) && !flick(80,981.5,5.02) && !flick(80,982,5.18))
            precondition(flick(80,982,5.23) && tracked.destination == HandoffDestination(b))
            precondition(!flick(80,982,5.45)) // no repeat while parked
            precondition(!flick(-80,954,6) && !flick(80,982,6.17) && !flick(80,982,6.4))
            precondition(!flick(-80,954,7) && !flick(-80,968,7.01) && !flick(80,982,7.02))
            precondition(!flick(80,982,7.25)) // no stale approach after hovering
            precondition(!flick(-80,954,8,selected:["R":"Same"]) && !flick(80,982,8.02) && !flick(80,982,8.25))
            precondition(!flick(-80,954,9,excluded:1) && !flick(80,982,9.02) && !flick(80,982,9.25))
            precondition(!flick(-80,954,10) && !flick(80,982,10.02,busy:true) && !flick(80,982,10.25))
            precondition(!flick(80,900,11) && !flick(-80,970,11.02) && !flick(-80,970,11.25)) // lower edge
        }
        // A 4K external desktop above the built-in display. The toolbar
        // owns its entire strip, at both backing scales.
        for factor:CGFloat in [1,2] {
            let width = 3840/factor, height = 2160/factor
            let desktop = HubAnchor(frame:NSRect(x:756-width/2,y:982,width:width,height:height),
                                    camera:nil,backingScale:factor)
            let stacked = [screens[1],HubTriggerScreen(id:3,key:"T",name:"Titan",anchor:desktop)]
            let edge = desktop.frame.maxY
            let p = NSPoint(x:756,y:edge)
            precondition(desktop.hit(p,mode:.automatic))
            precondition(HandoffGate.outer(.top,screens:stacked).map { $0.name } == ["Titan"])
            precondition(HandoffGate.outer(.bottom,screens:stacked).map { $0.key } == ["R"])
            let before = prefs.triggerScreens
            prefs.triggerScreens = ["R":"Built-in"]
            precondition(options.triggerScreens.isEmpty)
            precondition(HandoffGate.eligibleFrame(p,edge:.top,screens:stacked,
                selected:options.triggerScreens,excluded:nil) == desktop.frame)
            precondition(HandoffGate.eligibleFrame(p,edge:.top,screens:stacked,
                selected:prefs.triggerScreens,excluded:nil) == nil)
            prefs.triggerScreens = before
            var vertical = HandoffGate()
            func top(_ y:CGFloat,_ t:TimeInterval) -> Bool {
                vertical.sample(NSPoint(x:756,y:y),at:t,edge:.top,screens:stacked,
                                selected:[:],excluded:nil,busy:false)
            }
            precondition(!top(edge,1) && !top(edge,1.3)) // wake/arrival
            precondition(!top(500,2) && !top(981.5,2.05) && !top(982,2.3) && !top(982.5,2.6))
            precondition(!top(edge-200,3) && !top(edge-0.5,3.02) && top(edge,3.24))
            precondition(!top(edge,3.55)) // one gesture, one send
            precondition(!top(700,4) && !top(edge,4.02) && top(edge,4.25)) // single-poll flick
            precondition(!top(700,5) && !top(edge,5.7) && !top(edge,5.95)) // stale sample
            precondition(!top(edge-200,6) && !top(edge-2,6.2) && !top(edge-2,6.4)) // hover strip
            precondition(!top(edge+0.25,6.42) && top(edge,6.64))
            // Slow push, fast flick, drag and fractional overshoot.
            var hover = HubTriggerDwell()
            precondition(hover.sample(in:desktop.frame,dragging:false,dwelled:false) == .schedule)
            precondition(hover.sample(in:desktop.frame,dragging:false,dwelled:false) == .wait)
            precondition(hover.sample(in:desktop.frame,dragging:false,dwelled:true) == .open)
            precondition(hover.sample(in:desktop.frame,dragging:true,dwelled:false) == .open)
            precondition(hover.sample(in:screens[1].anchor.frame,dragging:false,dwelled:true) == .schedule)
            precondition(desktop.hit(NSPoint(x:756,y:edge+0.25),mode:.automatic))
            precondition(!desktop.hit(p,mode:.off) && !desktop.hit(p,mode:.notch))

            let bar = CGRect(x:desktop.frame.minX,y:982-edge,width:width,height:30)
            let blankX:CGFloat = 756-360
            let spot = HandoffMenuSpot(frame:desktop.frame,bar:bar,x:blankX,owner:1)
            let changing = HandoffTopVisit(spot)
            changing.received(Int32(MI_EDGE_INACTIVE),started:1,completed:1.005)
            precondition(changing.check(spot,at:1.02) == .checking)
            changing.received(0,started:1.05,completed:1.06)
            precondition(changing.check(spot,at:1.07) == .clear)
            let otherScreen = HandoffTopVisit(spot)
            for step in 0..<3 {
                let t = Double(step)*0.05
                otherScreen.received(Int32(MI_EDGE_INACTIVE),started:t,completed:t+0.001)
            }
            precondition(otherScreen.rejection == Int32(MI_EDGE_INACTIVE))
            let icon = HandoffTopVisit(spot)
            icon.received(Int32(MI_EDGE_MENU),started:1,completed:1.001)
            precondition(icon.rejection == Int32(MI_EDGE_MENU))
            // Synthetic AX hit tests include left menus growing, a new
            // status icon, a 9pt gap, absent access and a stale display.
            var occupied = [ClosedRange<CGFloat>]()
            func clear() -> Bool {
                spot.blank { q in
                    precondition(q.y == 982-edge+15)
                    return occupied.contains(where:{ $0.contains(q.x) }) ? nil : bar
                }
            }
            precondition(clear())
            occupied = [bar.minX...blankX]
            precondition(!clear())
            occupied = [(blankX+9)...(blankX+30)]
            precondition(!clear())
            occupied = [(blankX-20)...(blankX-5)]
            precondition(!clear())
            occupied = []
            precondition(clear() && !spot.blank { _ in nil } && !spot.blank { _ in bar.offsetBy(dx:0,dy:height) })
            precondition(!spot.matches(HandoffMenuSpot(frame:desktop.frame,bar:bar,x:blankX,owner:2)))
            precondition(!spot.matches(HandoffMenuSpot(frame:desktop.frame,bar:bar,x:blankX+8,owner:1)))
            for delay in [HandoffGate.dwell,HandoffGate.heldDwell] {
                var protected = HandoffGate(), reads = 0
                func contact(_ x:CGFloat, _ time:Double, inset:CGFloat = 0,
                             menu:HandoffTopVisit.State = .clear, click:Bool = false) -> Bool {
                    let point = NSPoint(x:x,y:edge-inset)
                    return protected.sample(point,at:time,edge:.top,screens:stacked,selected:[:],excluded:nil,
                        dwell:delay,mapped:true,topCheck:{ _ in
                            if desktop.hit(point,mode:.automatic) { return .blocked }
                            reads += 1
                            return menu
                        },busy:click)
                }
                precondition(!contact(756,7,inset:40) && !contact(756,7.02,inset:-0.25))
                precondition(!contact(756,7.26) && !contact(blankX,7.5) && reads == 0)
                precondition(!contact(blankX,8,inset:40) && !contact(blankX,8.02,menu:.checking))
                precondition(!contact(blankX,8.26,menu:.checking) && contact(blankX,8.3))
                precondition(!contact(blankX,9,inset:40) && !contact(blankX,9.02))
                precondition(!contact(blankX,9.25,menu:.blocked) && !contact(blankX,9.5))
                precondition(!contact(blankX,10,inset:40) && !contact(blankX,10.02,click:true))
                precondition(!contact(blankX,10.28) && !contact(blankX,10.5))
                precondition(!contact(blankX,11,inset:40) && !contact(blankX,11.02))
                precondition(!contact(756,11.25) && !contact(blankX,11.5))
                // A slide along clear space must dwell anew at its landing.
                precondition(!contact(blankX,12,inset:40) && !contact(blankX,12.02))
                precondition(!contact(blankX+12,12.22,menu:.restart) && !contact(blankX+12,12.24))
                precondition(contact(blankX+12,12.44))
            }
            precondition(HubHandoff.preservesProbe(Int32(MI_HANDOFF_CANCELLED),side:.top))
            let overshoot = HandoffGate.desktopPoint(NSPoint(x:756,y:edge+0.25),in:desktop.frame)
            precondition(overshoot.x == 756 && overshoot.y == Int32(-edge))
            var bottomGate = HandoffGate()
            for (i,y) in [edge-80,982.5,982,982,981].enumerated() {
                precondition(!bottomGate.sample(NSPoint(x:756,y:y),at:Double(i)*0.25,
                    edge:.bottom,screens:stacked,selected:[:],excluded:nil,busy:false))
            }
        }
        let matching = HubAnchor(frame:NSRect(x:-1000,y:0,width:1000,height:982),camera:nil)
        let tied = [screens[1], HubTriggerScreen(id:3,key:"T",name:"T",anchor:matching)]
        for x:CGFloat in [-500,500] {
            let point = NSPoint(x:x,y:981)
            precondition(HandoffGate.eligibleFrame(point,edge:.top,screens:tied,
                                                   selected:[:],excluded:nil) != nil)
        }
        let click = HandoffRelease(binding:side,began:1,click:.zero)
        let hold = HandoffRelease(binding:normalKey,began:1,edgeFrame:matching.frame)
        func release(_ action:HandoffRelease, _ t:TimeInterval = 1.1, _ buttons:Int = 0,
                     _ modifiers:NSEvent.ModifierFlags = [], _ key:Bool = false,
                     _ atEdge:Bool = true, movement:CGFloat = 0) -> HandoffRelease.State {
            action.state(at:t,point:NSPoint(x:movement,y:0),buttons:buttons,
                         modifiers:modifiers,mainKeyDown:key,atEdge:atEdge)
        }
        precondition(release(click,1.1,8,.shift) == .waiting && release(click,1.2,0,.shift) == .waiting)
        precondition(release(click) == .ready && release(click,2.5) == .cancelled)
        precondition(release(click,1.1,1) == .cancelled && release(click,1.1,0,.option) == .cancelled)
        precondition(release(click,movement:20) == .cancelled)
        precondition(release(hold,1.1,0,[],true) == .waiting && release(hold) == .ready)
        precondition(release(hold,1.1,0,[],false,false) == .cancelled)
        precondition(hold.state(at:1.2,point:.zero,buttons:0,modifiers:[],mainKeyDown:false,
                                atEdge:true,newKeyPress:true) == .cancelled)
        // With both edges off there is no poll before the first Carbon
        // release. A layout already active at release must not cancel it.
        do {
            let handoff = HubHandoff()
            for layout in [true,false] {
                let first = handoff.previewShortcut(layout:layout,firstPoll:layout)!
                precondition(release(first,first.began+0.02,0,.option) == .waiting)
                precondition(release(first,first.began+0.04) == .ready)
            }
            // An actual layout change while modifiers are held still cancels.
            precondition(handoff.previewShortcut(layout:true,firstPoll:false) == nil)
            precondition(handoff.previewShortcut(layout:false,firstPoll:true) == nil)
        }
        func notice(_ code:Int32, _ send:Bool, _ m:Int32, _ k:Int32, _ location:Int32 = 0) -> String {
            let result = MIHandoffResult(code:code,mouse_host:m,keyboard_host:k)
            return HubHandoff.message(result,local:local,target:HandoffChannels(mouse:2,keyboard:1),
                                      sending:send,mouse:.master3,keyboard:.k380,location:location)
        }
        for side in HandoffEdge.allCases {
            precondition(HubHandoff.preservesProbe(Int32(MI_HANDOFF_OTHER_MOUSE),side:side) == (side != .off))
            for code in [MI_HANDOFF_OK, MI_HANDOFF_PARTIAL, MI_HANDOFF_PERMISSION] {
                precondition(!HubHandoff.preservesProbe(Int32(code),side:side))
            }
        }
        precondition(notice(10,false,0,2).contains("MX Vertical"))
        let receiver = MIHandoffPointer(product:0xc52b,location:0x1234)
        precondition(!HubHandoff.changedPointer(receiver,receiver))
        precondition(!HubHandoff.changedPointer(MIHandoffPointer(),receiver))
        precondition(HubHandoff.changedPointer(receiver,.init(product:0xc52b,location:0x1235)))
        precondition(HubHandoff.changedPointer(receiver,.init(product:0xb023,location:0)))
        precondition(HubHandoff.changedPointer(receiver,.init(product:-1,location:0)))
        precondition(notice(0,false,1,2) == "鼠标 1 · 键盘 2 已就绪")
        precondition(notice(0,true,1,2) == "已发送 · 鼠标 2 · 键盘 1")
        precondition(notice(4,false,2,1) == "实测 鼠标 2 · 键盘 1")
        precondition(notice(4,true,0,1) == "未切换 · 实测鼠标 未知 · 键盘 1，请核对通道")
        let only = Int32(MI_HANDOFF_MOUSE_ONLY)
        precondition(mi_edge_reason(Int32(MI_EDGE_QUIET),1,Int32(MI_EDGE_BUSY),0,0,1,1,0) == MI_EDGE_QUIET)
        precondition(mi_edge_reason(0,1,Int32(MI_EDGE_BUSY),0,0,1,1,0) == MI_EDGE_CORNER)
        precondition(mi_edge_reason(0,0,0,0,0,1,1,0) == MI_EDGE_NEED_KEY)
        precondition(mi_edge_reason(0,0,0,1,1,1,1,1) == MI_EDGE_CLEAR)
        precondition(mi_edge_reason(0,0,0,1,0,0,0,0) == MI_EDGE_POINTER)
        for (whereSeen, detail) in [(MI_K380_LOCATION_UNKNOWN,"K380 位置未知"),(MI_K380_AT_TARGET,"目标端已检测到 K380"),
                                    (MI_K380_ELSEWHERE,"其他电脑检测到 K380"),(MI_K380_ALL_DISCONNECTED,"K380 未连接")] {
            precondition(notice(only,true,1,0,Int32(whereSeen)) == "已发送 · 仅鼠标 2 · " + detail)
            precondition((mi_handoff_warn(only,Int32(whereSeen)) == 0) == (whereSeen == MI_K380_AT_TARGET))
        }
        // The only source of edge notices is a real handoff result.
        do {
            var history = MIHandoffNotices()
            func show(_ code:Int, _ tick:UInt64, edge:Bool = true) -> Bool {
                mi_handoff_should_notify(&history,tick,Int32(code),edge ? 1 : 0) != 0
            }
            for code in [MI_HANDOFF_NONE,MI_HANDOFF_NO_MOUSE,MI_HANDOFF_OTHER_MOUSE,MI_HANDOFF_CANCELLED] {
                precondition(HubHandoff.preservesProbe(Int32(code),side:.top))
                precondition(!show(code,1) && !show(code,40_001))
                precondition(show(code,40_002,edge:false) == (code != MI_HANDOFF_CANCELLED))
            }
            precondition(show(MI_HANDOFF_PERMISSION,50_000))
            precondition(show(MI_HANDOFF_WRONG_HOST,50_100))
            precondition(!show(MI_HANDOFF_PERMISSION,51_000))
            precondition(show(MI_HANDOFF_PERMISSION,51_100,edge:false))
            precondition(!show(MI_HANDOFF_PERMISSION,79_999))
            precondition(show(MI_HANDOFF_PERMISSION,80_000))
            for code in [MI_HANDOFF_OK,MI_HANDOFF_PARTIAL,MI_HANDOFF_MOUSE_ONLY] {
                precondition(show(code,80_001) && show(code,80_002))
                precondition(show(MI_HANDOFF_PERMISSION,80_003))
                precondition(mi_handoff_preflight_failure(Int32(code)) == 0)
            }
            precondition(mi_handoff_preflight_failure(Int32(MI_HANDOFF_WRONG_HOST)) != 0)
            precondition(mi_handoff_preflight_failure(Int32(MI_HANDOFF_FAILED)) == 0)
        }
        precondition(notice(7,true,1,2) == "请手动切回鼠标 1、键盘 2")
        precondition(notice(1,false,0,2).contains("MX Master 3"))
        precondition(notice(2,false,1,0).contains("未找到 K380"))
        precondition(notice(8,false,1,0) == "K380 访问受限")
        precondition(notice(8,false,0,2) == "MX Master 3 访问受限")
        precondition(notice(8,true,1,2) == "键鼠控制受限")
        let denied = HubHandoff.accessDetail(summary:notice(8,false,1,0),access:.init(policy:.denied,canListen:true))
        precondition(denied.contains("K380") && denied.contains("输入监控设置") && denied.contains("重新授权"))
        precondition(!denied.contains("重启"))
        let notListening = HubHandoff.accessDetail(summary:notice(8,false,1,0),access:.init(policy:.granted,canListen:false))
        precondition(notListening.contains("输入监控已授权") && !notListening.contains("重启"))
        let granted = HubHandoff.accessDetail(summary:notice(8,false,1,0),access:.init(policy:.granted,canListen:true))
        precondition(granted.contains("输入监控已授权") && !granted.contains("重新授权"))
        precondition(notice(11,false,1,0).contains("K380 被占用"))
        precondition(notice(12,false,1,0).contains("K380 无切换接口"))
        precondition(notice(13,true,1,0).contains("K380 未返回通道"))
        precondition(notice(14,true,1,0).contains("无法访问 K380"))
        for code in [2,11,12,13,14].map(Int32.init) {
            let summary = notice(code,true,1,0)
            let detail = HubHandoff.keyboardDetail(MIHandoffResult(code:code,mouse_host:1,keyboard_host:0),summary:summary)
            precondition(detail.hasPrefix("鼠标 1 · " + summary) && detail.contains("\n请"))
            for enlarged in [false,true] {
                let font = NSFont.monospacedDigitSystemFont(ofSize:enlarged ? 15 : 13,weight:.medium)
                let w = (summary as NSString).size(withAttributes:[.font:font]).width
                precondition(w <= (enlarged ? 176 : 155))
            }
        }
        let third = HandoffChannels(mouse:3,keyboard:3)
        precondition(HubHandoff.message(MIHandoffResult(code:0,mouse_host:1,keyboard_host:2),
            local:local,target:third,sending:true,mouse:.vertical,keyboard:.mxKeys) == "已发送 · 鼠标 3 · 键盘 3")
        precondition(HubHandoff.message(MIHandoffResult(code:2,mouse_host:1,keyboard_host:0),
            local:local,target:third,sending:false,mouse:.vertical,keyboard:.mxKeys).contains("MX Keys"))
        precondition(options.channels == local) // Diagnostics do not rewrite the user's routing.
        options.enabled = false
    }
    do {
        precondition(prefs.triggerScreens.isEmpty && prefs.triggerSize == .standard)
        ephemeral.set(99, forKey:"Hub.TriggerSize")
        precondition(prefs.triggerSize == .standard)
        let widths: [CGFloat] = [132,240,360,520], depths: [CGFloat] = [3,7,12,18]
        for size in HubTriggerSize.allCases {
            prefs.triggerSize = size
            precondition(saved.triggerSize == size)
            let x = external.center + widths[size.rawValue]/2
            let y = external.frame.maxY - depths[size.rawValue]
            precondition(external.hit(NSPoint(x:x-1,y:y),mode:.automatic,size:size))
            precondition(external.hit(NSPoint(x:x-1,y:970),mode:.automatic,size:size))
            precondition(!external.hit(NSPoint(x:x,y:970),mode:.automatic,size:size))
            precondition(!external.hit(NSPoint(x:x-1,y:y-1),mode:.automatic,size:size))
            precondition(!external.hit(NSPoint(x:x-1,y:y),mode:.notch,size:size))
            precondition(builtIn.hit(NSPoint(x:666,y:951),mode:.notch,size:size))
            precondition(!builtIn.hit(NSPoint(x:756,y:983),mode:.notch,size:size))
        }
        let first = HubTriggerScreen(id:5,key:"A",name:"Same",anchor:builtIn)
        let second = HubTriggerScreen(id:6,key:"B",name:"Same",anchor:external)
        let replugged = HubTriggerScreen(id:42,key:"B",name:"Renamed",anchor:external)
        let inserted = HubTriggerScreen(id:6,key:"C",name:"Same",anchor:external)
        precondition(first.matches([:],mode:.notch) && !second.matches([:],mode:.notch))
        prefs.toggleTrigger(key:"B",title:second.name)
        precondition(replugged.matches(saved.triggerScreens,mode:.automatic))
        precondition(!inserted.matches(saved.triggerScreens,mode:.automatic))
        precondition(!first.matches(saved.triggerScreens,mode:.automatic))
        precondition(!saved.needsIcon(hotKeyAvailable:true,hasTrigger:false))
        prefs.toggleTrigger(key:"A",title:first.name)
        precondition(saved.triggerScreens.count == 2 && first.matches(saved.triggerScreens,mode:.notch))
        prefs.toggleTrigger(key:"B",title:second.name)
        precondition(saved.triggerScreens == ["A":"Same"])
        prefs.toggleTrigger(key:"A",title:first.name)
        precondition(saved.triggerScreens == ["A":"Same"])
        prefs.triggerScreens = [:]
        precondition(saved.triggerScreens.isEmpty && inserted.matches(saved.triggerScreens,mode:.automatic))
        prefs.triggerScreens = ["B":"External"]
        prefs.triggerScreens = [:]
        precondition(saved.triggerScreens.isEmpty)
    }
    precondition(external.window.midX == -1280 && external.window.maxY == 970)
    precondition(external.window.width == 886 && external.canvas.width == 820)
    let retina = HubAnchor(frame: external.frame, camera: nil, backingScale: 2)
    precondition(retina.window.width == 820 && builtIn.window.width == 820)
    let tallCamera = HubAnchor(frame: builtIn.frame, camera:NSRect(x:662,y:944,width:188,height:38))
    precondition(tallCamera.moduleInset == 38 && tallCamera.window.height == 116)
    precondition(tallCamera.moduleInset >= tallCamera.camera!.height)
    precondition(retina.canvas.height == 78 && external.canvas.height == 78)
    let wideCutout = HubAnchor(frame: builtIn.frame, camera: NSRect(x: 537,y: 948,width: 438,height: 34))
    precondition(wideCutout.moduleInset == 34 && wideCutout.window.height == 112)
    let small = HubAnchor(frame: NSRect(x: 0,y: 0,width: 640,height: 480),camera: nil)
    precondition(small.window.width == 596 && small.window.minX == 22 && small.layout.maxScroll == 224)
    let tiny = HubAnchor(frame: NSRect(x:0,y:0,width:500,height:450),camera:nil)
    precondition(tiny.window.width == 500 && tiny.canvas.width == 596)
    precondition(builtIn.window.height == 110 && builtIn.canvas.height == 110)
    // Shrink the body below the menu bar, never lower its top edge.
    for anchor in [builtIn,external,retina,tallCamera,wideCutout,small,tiny] {
        precondition(anchor.window.maxY == anchor.frame.maxY)
        precondition(anchor.canvas.width == CGFloat(anchor.layout.width) + 2*HubRail.shoulder)
        precondition(anchor.moduleInset + HubSurface.height == anchor.canvas.height)
    }
    // Timing follows elapsed time rather than a count of 60 Hz frames.
    // The input hit test must stay closed while the rail is still moving.
    precondition(HubMotion.duration(from:0,to:1) == HubMotion.openDuration)
    precondition(HubMotion.duration(from:1,to:0) == HubMotion.closeDuration)
    precondition(HubMotion.duration(from:1,to:1) == 0)
    precondition(HubMotion.fraction(elapsed:0,duration:0) == 1)
    precondition(HubMotion.hoverDelay == 0.065 && HubMotion.leaveDelay == 0.100)
    precondition(HubMotion.openDuration == 0.245 && HubMotion.closeDuration == 0.165)
    precondition(HubMotion.resizeDuration == 0.165)
    // The waterline travels across the key, preserves its mean level and
    // becomes exactly straight before the 1.2 s icon timeout.
    do {
        func profile(_ m:HubVolumeMotion, behind:Bool = false) -> [CGFloat] {
            (0...32).map { m.offset(at:CGFloat($0)/32,height:43,behind:behind) }
        }
        var m = HubVolumeMotion(0.45)
        m.move(to:0.50,at:10)
        m.advance(to:10.08)
        let early = profile(m)
        precondition(m.fill > 0.45 && m.fill < 0.5 && early.max()! > 0.8)
        precondition(early != profile(m,behind:true))
        m.advance(to:10.18)
        let later = profile(m)
        precondition(early.firstIndex(of:early.max()!) != later.firstIndex(of:later.max()!))
        // A wheel event can arrive before the last sampled presentation time.
        let level = m.fill
        m.move(to:0.40,at:10.177)
        precondition(m.fill == level && profile(m) == later)
        m.advance(to:10.30)
        precondition(m.fill < level && !m.isFlat)
        m.advance(to:10.177 + HubVolumeMotion.duration)
        precondition(m.fill == 0.40 && m.isFlat && profile(m).allSatisfy { $0 == 0 })
        precondition(HubVolumeMotion.duration < 1.2)
        m.move(to:0.52,at:11)
        m.advance(to:11.54)
        let fading = profile(m)
        precondition(!m.isFlat)
        m.move(to:0.57,at:11.54)
        precondition(profile(m) == fading)

        // Reaching the same time via 60, 120 or 160 Hz samples must give
        // the same result, even when several changes arrive between frames.
        var reference = [CGFloat]()
        for rate in [60,120,160] {
            var water = HubVolumeMotion(0)
            water.move(to:1,at:1)
            for frame in 1...rate/2 {
                let time = 1 + Double(frame)/Double(rate)
                if frame == rate/4 {
                    water.move(to:0.96,at:1.246)
                    water.move(to:0.94,at:1.248)
                    water.move(to:0,at:1.25)
                }
                water.advance(to:time)
                for behind in [true,false] {
                    let values = profile(water,behind:behind)
                    let y = (1-water.fill)*43
                    precondition(values.allSatisfy { (0...43).contains(y+$0) })
                    let area = values.reduce(0,+) - (values.first!+values.last!)/2
                    precondition(abs(area) < 1e-8)
                }
                if frame == rate*3/10 {
                    let sample = [water.fill] + profile(water)
                    if reference.isEmpty { reference = sample }
                    precondition(zip(reference,sample).allSatisfy { abs($0-$1) < 1e-8 })
                }
            }
            water.advance(to:2)
            precondition(water.fill == 0 && water.isFlat)
        }
    }
    for start in [64.0,112.0,160.0,208.0] {
        for end in [64.0,112.0,160.0,208.0] {
            var previous = start
            for step in 0...40 {
                let width = HubMotion.boardWidth(from:start,to:end,at:CGFloat(step)/40)
                precondition(width.truncatingRemainder(dividingBy:2) == 0)
                precondition(start < end ? width >= previous && width <= end : width <= previous && width >= end)
                previous = width
            }
            precondition(previous == end)
        }
    }
    precondition(HubFrameClock.interval(for:0) == HubFrameClock.interval(for:60))
    // Early/late display-link delivery should not make the toolbar bob
    // backwards. Simulate a real 160 Hz refresh train with uneven callbacks.
    let interval160 = HubFrameClock.interval(for:160)
    precondition(abs(interval160 - 0.00625) < 1e-10)
    let firstFrame = HubMotion.travel(HubMotion.fraction(elapsed:interval160,duration:HubMotion.openDuration))
    precondition(HubMotion.spread(firstFrame) > 0 && HubMotion.spread(firstFrame) < 0.04)
    precondition(abs(HubMotion.depth(firstFrame)) < 0.000001)
    var shownAt = 1.0
    for i in 1...34 {
        let next = 1 + Double(i) * interval160
        let now = next - (i.isMultiple(of:2) ? 0.001 : 0.005)
        let sample = HubFrameClock.frameTime(now:now,target:next,previous:shownAt)
        precondition(abs(sample - shownAt - interval160) < 1e-10)
        shownAt = sample
    }
    precondition(HubFrameClock.frameTime(now:2,target:.nan,previous:1) == 2)
    precondition(HubFrameClock.frameTime(now:2,target:100,previous:1) == 2)
    precondition(HubFrameClock.frameTime(now:2,target:1.5,previous:1) == 2)
    precondition(HubFrameClock.frameTime(now:2,target:2.003,previous:2.005) == 2.005)
    for rate in [60, 75, 90, 120, 144, 160, 165, 240] {
        let period = HubFrameClock.interval(for:rate)
        precondition(abs(period*Double(rate)-1) < 0.000001)
        for ending in [CGFloat(0),CGFloat(1)] {
            let start = 1-ending
            let duration = HubMotion.duration(from:start,to:ending)
            var last: CGFloat = start
            let count = Int(ceil(duration/period))
            for frame in 0...count {
                let t = HubMotion.fraction(elapsed:Double(frame)*period,duration:duration)
                let position = start+(ending-start)*HubMotion.travel(t,opening:ending == 1)
                precondition((0...1).contains(position))
                precondition(ending == 1 ? last <= position : last >= position)
                last = position
            }
            precondition(last == ending)
        }
    }
    // The collapsing wings decelerate into the notch.
    let nearEnd = 1-HubMotion.travel(0.98,opening:false)
    precondition(nearEnd > 0 && nearEnd < 0.001)
    let partial = HubMotion.travel(0.42)
    let reverse = HubMotion.duration(from:partial,to:0)
    precondition(reverse > 0 && reverse < HubMotion.closeDuration)
    precondition(abs(reverse/HubMotion.closeDuration-Double(partial)) < 0.000001)
    precondition(HubMotion.travel(0) == 0 && HubMotion.travel(1) == 1)
    precondition(HubMotion.spread(0.28) > HubMotion.depth(0.28))
    precondition(HubMotion.spread(1) == 1 && HubMotion.depth(1) == 1)
    precondition(HubMotion.lift(0) == 0 && HubMotion.lift(0.36) == 1 && HubMotion.lift(1) == 0)
    for step in 0...100 {
        let t = CGFloat(step)/100
        precondition(HubMotion.spread(t) >= 0 && HubMotion.spread(t) <= 1)
        precondition(HubMotion.depth(t) >= -0.001 && HubMotion.depth(t) < 1.02)
        precondition((0...1).contains(HubMotion.lift(t)))
    }
    let wideView = HubSurface(anchor: external)
    let narrowAnchor = external.configured(HubModules(order:0x2,shelfUnits:1),inputCount:1)
    let triggerEdge = NSPoint(x:external.center + 255, y:external.frame.maxY - 1)
    precondition(!narrowAnchor.window.contains(triggerEdge))
    let narrowView = HubSurface(anchor:narrowAnchor)
    precondition(narrowView.containsTrigger(triggerEdge,mode:.automatic,size:.extraLarge))
    precondition(!narrowView.containsTrigger(triggerEdge,mode:.automatic,size:.standard))
    precondition(abs(wideView.bounds.width - builtIn.window.width) < 0.01 && wideView.frame.size == external.window.size)
    if !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
        // Only the Orbit mark and divider occupy the header on a flat
        // screen. The cropped bitmap must retain the full canvas scale.
        for anchor in [external,retina,tiny,builtIn] {
            let view = HubSurface(anchor:anchor)
            view.progress = 0
            view.prepareReveal()
            let images = view.previewRevealImages
            precondition(images.count == 2 && images[0].size == view.bounds.size)
            precondition(images[0].representations.first!.pixelsWide == Int(ceil(view.frame.width)))
            let header = images[1]
            if anchor.camera == nil {
                let divider = HubRail.shoulder + HubRail.leading
                precondition(header.size.width >= divider && header.size.width < divider+3)
                let pixels = header.representations.first!.pixelsWide
                let pitch = CGFloat(images[0].representations.first!.pixelsWide)/view.bounds.width
                precondition(abs(CGFloat(pixels)/header.size.width-pitch) < 0.000001)
            } else { precondition(header.size == view.bounds.size) }
            view.progress = 1
            precondition(view.previewRevealImages.isEmpty)
        }
        if #available(macOS 14, *) {
            // A prepared window never becomes visible or owns the previous
            // toolbar's files. Check cutout, mask, reversal and live handoff.
            let panel = HubPanel.prepared(for:retina,model:HubDisplayModel())
            defer { panel.close() }
            for anchor in [retina,builtIn,tiny] {
                let view = HubSurface(anchor:anchor)
                view.progress = 0
                panel.setFrame(anchor.window,display:false)
                panel.mount(view)
                view.bounds = anchor.canvas
                view.prepareReveal()
                precondition(!panel.isVisible && view.window === panel)
                let stage = view.previewComposite(to:1)!
                precondition(stage.isGeometryFlipped && stage.bounds == anchor.canvas)
                let shell = stage.sublayers!.first!
                let mask = stage.sublayers!.last!.mask!
                let paths = (shell.animation(forKey:"path") as! CAKeyframeAnimation).values as! [CGPath]
                let clip = (mask.animation(forKey:"path") as! CAKeyframeAnimation).values as! [CGPath]
                precondition(paths.count > 32 && paths == clip)
                precondition(paths.first!.boundingBox.width < paths.last!.boundingBox.width)
                precondition(paths.last!.boundingBox.height == anchor.canvas.height-10)
                view.progress = 0.6
                let reverse = view.previewComposite(to:0)!
                precondition(stage.superlayer == nil && reverse.superlayer != nil)
                view.progress = 1
                precondition(reverse.superlayer == nil && view.previewRevealImages.isEmpty)
                panel.detach(view)
                precondition(view.window == nil && !panel.isVisible)
            }
        }
    }
    precondition(external.hit(NSPoint(x: -1280,y: 969), mode: .automatic))
    precondition(external.hit(NSPoint(x: -1280,y: 970), mode: .automatic))
    precondition(!external.hit(NSPoint(x: -1280,y: 969), mode: .notch))
    precondition(!external.hit(NSPoint(x: -110,y: 969), mode: .automatic))

    // A single icon takes the same 48 points in either module. Only the
    // number of sockets changes the width, never the count of monitors.
    precondition(HubRail.leading == 52 && HubRail.trailing == 4 && HubRail.keyRadius == 10)
    precondition(HubRail.unit == 160 && HubRail.pitch == 48)
    precondition(HubRail.margin == 12 && HubRail.markSize == 32.5 && HubRail.leading/2 - 14 == HubRail.margin)
    precondition(HubRail.height == 68 && HubRail.moduleTop == 6 && HubRail.moduleHeight == 56)
    precondition(HubRail.trackTop == 61 && HubRail.trackTop > HubRail.margin+HubRail.keyHeight)
    precondition(builtIn.layout.width == 808 && HubRail.shoulder == 6)
    precondition(HubRail.clipScale == 0.90 && HubRail.clipTint == 0.22)
    for count in 0...8 {
        let sized = builtIn.configured(HubModules(),inputCount:count)
        let columns = count == 0 ? 3 : min(count,4)
        let width = 16 + 48*columns
        precondition(sized.window.width == CGFloat(612+width))
        precondition(sized.window.midX == builtIn.window.midX && sized.window.maxY == builtIn.window.maxY)
        precondition(mi_hub_width(sized.layout,1) == Double(width))
        precondition(mi_hub_width(sized.layout,2) == 160)
        precondition(mi_hub_x(sized.layout,2,0) == Double(372+width))
        precondition(mi_hub_width(sized.layout,3) == 64)
        precondition(mi_hub_x(sized.layout,3,0) == Double(532+width))
        let lastSlot = NSRect(x:HubRail.shoulder+CGFloat(mi_hub_x(sized.layout,3,0)),y:HubRail.moduleTop,width:64,height:HubRail.moduleHeight)
        let lastBoard = HubRail.board(lastSlot)
        precondition(lastBoard.size == NSSize(width:48,height:44) && lastBoard.midY == HubRail.center)
        precondition(lastBoard.minY == HubRail.margin && HubRail.height-lastBoard.maxY == HubRail.margin)
        precondition(sized.canvas.maxX-HubRail.shoulder-lastBoard.maxX == HubRail.margin)
        let unit = NSRect(x:0,y:0,width:CGFloat(width),height:HubRail.height)
        precondition(HubRail.board(unit) == NSRect(x:8,y:12,width:CGFloat(48*columns),height:44))
        let keys = (0..<columns).map { HubRail.key(unit,index:$0,count:columns) }
        precondition(keys.allSatisfy { $0.height == 44 && $0.midY == 34 && $0.width == 48 })
        for key in keys {
            let glyph = HubRail.glyphCenter(key)
            precondition(glyph.x == key.midX && glyph.y == key.midY)
            let offset = HubRail.badgeOffset
            precondition(offset == CGPoint(x:9,y:-8.15))
            let badge = NSRect(x:glyph.x+offset.x-5.6,y:glyph.y+offset.y-5.6,width:11.2,height:11.2)
            precondition(key.contains(badge) && key.maxY-HubRail.lampInset == 50)
        }
        precondition(keys.first!.minX == 8 && keys.last!.maxX == unit.maxX-8)
        for (a,b) in zip(keys,keys.dropFirst()) { precondition(abs(b.minX-a.maxX) < 0.01) }
    }
    precondition(HubRail.lampInset == 6 && HubRail.lampWidth == 12)
    precondition(HubRail.pageSize(4) == 4 && HubRail.pageSize(5) == 3)
    var labels = sample
    precondition(HubPort.resolve(labels).map(\.number) == [nil,1,2,nil])
    labels.inputs = [
        InputSource(code: 17,title:"HDMI 2"),InputSource(code:18,title:"HDMI 1"),
        InputSource(code: 3,title:"DP"),InputSource(code:4,title:"DisplayPort 2"),
        InputSource(code: 16,title:"Mac · USB-C 2"),InputSource(code:15,title:"Type C")
    ]
    let mixed = HubPort.resolve(labels)
    precondition(mixed.map(\.family) == [.hdmi,.hdmi,.dp,.dp,.usbC,.usbC])
    precondition(mixed.map(\.number) == [2,1,1,2,2,1])
    labels.inputs = [InputSource(code:15,title:"我的电脑"),InputSource(code:16,title:"另一台电脑")]
    precondition(HubPort.resolve(labels).map(\.number) == [1,2])
    precondition(HubPort.resolve(labels,monitorKey:"LHC907D").map(\.family) == [.usbC,.dp])
    labels.inputs = [InputSource(code:17,title:"HDMI 2.1"),InputSource(code:18,title:"HDMI")]
    precondition(HubPort.resolve(labels).map(\.number) == [1,2])
    labels.inputs = [InputSource(code:17,title:"HDMI 2")]
    precondition(HubPort.resolve(labels).first?.number == nil)
    labels.inputs = [InputSource(code:15,title:"MacBook",short:"DP 2"),
                     InputSource(code:16,title:"DP"),InputSource(code:17,title:"HDMI 1")]
    precondition(HubPort.resolve(labels).map(\.number) == [2,1,nil])

    // A heavily padded document and an asymmetric square must be centred
    // independently of the native canvas or the backing scale. An incorrect
    // vertical flip loses the off-centre body of the test image entirely.
    do {
        let tests: [(NSSize, NSRect, CGFloat, CGFloat)] = [
            (NSSize(width:32,height:32),NSRect(x:1,y:3,width:14,height:14),26,26),
            (NSSize(width:32,height:64),NSRect(x:8,y:6,width:16,height:32),13.5,27)
        ]
        for (size,ink,w,h) in tests {
            let icon = HubFileIcons.normalized(NSImage(size:size,flipped:true) { _ in
                NSColor.white.setFill()
                ink.fill()
                return true
            })
            precondition(icon.size == NSSize(width:32,height:32))
            for scale in [1,2] {
                let n = 32*scale
                let pixels = NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:n,pixelsHigh:n,bitsPerSample:8,
                    samplesPerPixel:4,hasAlpha:true,isPlanar:false,colorSpaceName:.deviceRGB,
                    bytesPerRow:0,bitsPerPixel:0)!
                pixels.size = icon.size
                NSGraphicsContext.saveGraphicsState()
                NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep:pixels)!
                icon.draw(in:NSRect(origin:.zero,size:icon.size),from:.zero,operation:.copy,fraction:1)
                NSGraphicsContext.restoreGraphicsState()
                var body = NSRect.null
                for y in 0..<n {
                    for x in 0..<n where pixels.colorAt(x:x,y:y)!.alphaComponent > 0.5 {
                        body = body.union(NSRect(x:CGFloat(x),y:CGFloat(y),width:1,height:1))
                    }
                }
                let s = CGFloat(scale)
                precondition(!body.isNull && abs(body.midX/s-16) <= 1 && abs(body.midY/s-16) <= 1)
                precondition(abs(body.width/s-w) <= 1 && abs(body.height/s-h) <= 1)
            }
        }
    }
    // Check the compact template independently from the toolbar lamp.
    // A template drawn under either display scale must retain a clear outer
    // edge and a centred silhouette, including the antenna.
    do {
        let icon = HubVoiceGlyph.template
        precondition(icon.isTemplate && icon.size == NSSize(width:16,height:16))
        for scale in [1,2] {
            let n = 16*scale
            let bitmap = NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:n,pixelsHigh:n,bitsPerSample:8,
                samplesPerPixel:4,hasAlpha:true,isPlanar:false,colorSpaceName:.deviceRGB,
                bytesPerRow:0,bitsPerPixel:0)!
            bitmap.size = icon.size
            NSGraphicsContext.saveGraphicsState()
            NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep:bitmap)!
            icon.draw(in:NSRect(origin:.zero,size:icon.size),from:.zero,operation:.copy,fraction:1)
            NSGraphicsContext.restoreGraphicsState()
            var ink = NSRect.null
            for y in 0..<n {
                for x in 0..<n where bitmap.colorAt(x:x,y:y)!.alphaComponent > 0.5 {
                    ink = ink.union(NSRect(x:CGFloat(x),y:CGFloat(y),width:1,height:1))
                }
            }
            let s = CGFloat(scale)
            precondition(!ink.isNull && ink.width >= 11*s && ink.height >= 9*s)
            precondition(abs(ink.midX/s-8) <= 1 && abs(ink.midY/s-8) <= 1)
            precondition(ink.minX >= 1 && ink.minY >= 1 && ink.maxX < CGFloat(n) && ink.maxY < CGFloat(n))
        }
    }
    let hubView = HubSurface(anchor: builtIn)
    var data = HubSnapshot()
    data.online = true
    data.peerAddress = "192.0.2.5"
    data.sharing = "群组暂存区 · 3 台在线"
    data.shelfStatus = "文件已同步"
    data.model = sample
    data.model.currentCode = 15
    data.clipStatus = "等待复制内容"
    data.currentClip = .image
    data.enabled = 5
    data.canEnable = true
    data.files = ["设计稿.pdf","参考照片.jpg","草稿.txt","示例文件.zip","短片.mov","长文件名测试 — 副本.docx","照片.png","notes.txt","下页.png"]
        .enumerated().map { index, name in
            HubFile(id: "\(index)", name: name, path: "/tmp/" + name, size: 125000)
        }
    hubView.snapshot = data
    let screen = NSPanel(contentRect: hubView.bounds, styleMask: [.borderless],
                         backing: .buffered, defer: false)
    screen.isReleasedWhenClosed = false
    screen.contentView = hubView
    let clock = HubFrameClock()
    precondition(!clock.isRunning)
    clock.start(on:hubView) { _ in }
    clock.start(on:hubView) { _ in }
    precondition(clock.isRunning)
    clock.stop()
    clock.stop()
    precondition(!clock.isRunning)
    screen.appearance = NSAppearance(named: .darkAqua)
    var keyColors = [NSColor]()
    var keyShades: [CGFloat] { keyColors.map { $0.greenComponent } }
    var lamps = [NSColor]()
    let keyY = builtIn.moduleInset + HubRail.center
    let keyTop = builtIn.moduleInset + HubRail.margin
    let orbitX = HubRail.shoulder + HubRail.leading/2
    let displayStart = Int(HubRail.shoulder + HubRail.leading + 2*HubRail.unit + HubRail.inset)
    let clipStart = displayStart + 4*48 + 16
    let displayCenters = (0..<4).map { displayStart + 24 + 48*$0 }
    let clipCenters = (0..<3).map { clipStart + 24 + 48*$0 }
    let keyCenters = displayCenters + clipCenters
    let voiceCenter = clipStart + 3*48 + 16 + 24
    let samples = keyCenters + [displayCenters[3]-4,displayCenters[3]+4,displayCenters[0]+4,voiceCenter]
    func renderHub(_ state: String) throws {
        hubView.layoutSubtreeIfNeeded()
        let capture = hubView.bitmapImageRepForCachingDisplay(in: hubView.bounds)!
        hubView.cacheDisplay(in: hubView.bounds, to: capture)
        if state == "voice-volume-62" {
            // Sample away from the digits and rounded corners on both sides.
            // This also catches a static offset accidentally added by drawVolume.
            let sx = CGFloat(capture.pixelsWide)/builtIn.canvas.width
            let sy = CGFloat(capture.pixelsHigh)/builtIn.canvas.height
            let expected = Int((keyTop + 0.5 + (HubRail.keyHeight-1)*0.38)*sy)
            func waterline(_ dx:Int, flipped:Bool) -> Int? {
                let x = Int(CGFloat(voiceCenter+dx)*sx)
                return (expected-4...expected+4).first { row in
                    let y = flipped ? capture.pixelsHigh-1-row : row
                    return capture.colorAt(x:x,y:y)!.usingColorSpace(.sRGB)!.greenComponent > 0.6
                }
            }
            precondition([false,true].contains { flipped in
                guard let left = waterline(-18,flipped:flipped), abs(left-expected) <= 1 else { return false }
                return waterline(18,flipped:flipped) == left
            }, "Resting volume surface must be flat")
        }
        if state == "overview" {
            // Both vertical sides of the photo frame must survive the sun
            // fill. Check glyph pixels, away from the status LED and slash.
            let sx = CGFloat(capture.pixelsWide) / builtIn.canvas.width
            let sy = CGFloat(capture.pixelsHigh) / builtIn.canvas.height
            let cy = Int((keyTop + HubRail.keyHeight/2)*sy)
            for side in [-1, 1] {
                let x0 = Int(CGFloat(clipCenters[0] + side*7)*sx)
                let x1 = Int(CGFloat(clipCenters[0] + side*11)*sx)
                var frameSeen = false
                for x in min(x0,x1)...max(x0,x1) {
                    for y in [cy,capture.pixelsHigh-1-cy] {
                        let color = capture.colorAt(x:x,y:y)!.usingColorSpace(.sRGB)!
                        if color.blueComponent > 0.5 { frameSeen = true }
                    }
                }
                precondition(frameSeen, "Missing photo icon outline")
            }
        }
        // Sample both modules away from their icons. Even a pressed or
        // active key must not acquire a lighter/darker individual tile.
        keyColors = keyCenters.map { x in
            let pixel = (x-18) * capture.pixelsWide / Int(builtIn.canvas.width)
            let color = capture.colorAt(x:pixel,y:capture.pixelsHigh/2)!
            return color.usingColorSpace(.sRGB)!
        }
        // Sample the LED core, accounting for both bitmap orientations.
        lamps = samples.map { x in
            let pixel = x * capture.pixelsWide / Int(builtIn.canvas.width)
            let y = Int(keyTop + HubRail.keyHeight - HubRail.lampInset) * capture.pixelsHigh / Int(builtIn.canvas.height)
            let colors = [y,capture.pixelsHigh-1-y].map { row in
                capture.colorAt(x:pixel,y:row)!.usingColorSpace(.sRGB)!
            }
            return colors.max { $0.greenComponent < $1.greenComponent }!
        }
        try capture.previewPNG().write(
            to: URL(fileURLWithPath: "mac-hub-" + state + ".png"))
    }
    func mouseButton(_ view: HubSurface, _ type: NSEvent.EventType, _ x: CGFloat, _ y: CGFloat,
                     _ modifiers: NSEvent.ModifierFlags = []) {
        let location = view.convert(NSPoint(x:x,y:y),to:nil)
        let event = NSEvent.mouseEvent(with:type,location:location,modifierFlags:modifiers,timestamp:1,
            windowNumber:view.window!.windowNumber,context:nil,eventNumber:1,clickCount:1,pressure:1)!
        if type == .leftMouseDown { view.mouseDown(with:event) } else { view.mouseUp(with:event) }
    }
    func click(_ view: HubSurface, _ x: CGFloat, _ y: CGFloat, modifiers: NSEvent.ModifierFlags = []) {
        let size = view.bounds.size
        mouseButton(view,.leftMouseDown,x,y,modifiers)
        mouseButton(view,.leftMouseUp,x,y,modifiers)
        precondition(view.bounds.size == size)
    }
    func key(_ view: HubSurface, _ code: UInt16) {
        let event = NSEvent.keyEvent(with:.keyDown,location:.zero,modifierFlags:[],timestamp:1,
            windowNumber:view.window!.windowNumber,context:nil,characters:"",charactersIgnoringModifiers:"",
            isARepeat:false,keyCode:code)!
        view.keyDown(with:event)
    }
    func hover(_ view: HubSurface, _ x: CGFloat, _ y: CGFloat) {
        let location = view.convert(NSPoint(x:x,y:y),to:nil)
        let event = NSEvent.mouseEvent(with:.mouseMoved,location:location,modifierFlags:[],timestamp:1,
            windowNumber:view.window!.windowNumber,context:nil,eventNumber:1,clickCount:0,pressure:0)!
        view.mouseMoved(with:event)
    }
    var picked = [HubAction]()
    hubView.onAction = { picked.append($0) }
    try renderHub("overview")
    precondition(hubView.showsClipboard && !hubView.snapshot.clipWarning && hubView.hoverHint == nil)
    let initialShades = keyShades
    precondition(initialShades.max()! - initialShades.min()! < 0.02)
    precondition(hubView.bounds.height == builtIn.canvas.height)
    precondition(hubView.action(at:NSPoint(x:378,y:23)) == nil)
    precondition(hubView.action(at:NSPoint(x:orbitX,y:keyY)) == .settings)
    precondition(hubView.action(at:NSPoint(x:9,y:keyY)) == nil)
    precondition(hubView.action(at:NSPoint(x:10,y:keyY)) == .settings)
    precondition(hubView.action(at:NSPoint(x:53,y:keyY)) == .settings)
    precondition(hubView.action(at:NSPoint(x:54,y:keyY)) == nil)
    precondition(hubView.action(at:NSPoint(x:737,y:keyY)) == .toggle(.files))
    precondition(hubView.action(at:NSPoint(x:738,y:keyY)) == nil)
    precondition(hubView.contextActions(at:NSPoint(x:810,y:keyY)).isEmpty)
    precondition(hubView.contextActions(at:NSPoint(x:778,y:keyY)).contains { $0.action == .preferences(.general) })
    precondition(hubView.action(at:NSPoint(x:753,y:keyY)) == nil)
    precondition(hubView.action(at:NSPoint(x:754,y:keyY)) == .voice)
    precondition(hubView.action(at:NSPoint(x:801,y:keyY)) == .voice)
    precondition(hubView.action(at:NSPoint(x:802,y:keyY)) == nil)
    precondition(hubView.action(at:NSPoint(x:702,y:24)) == nil)
    precondition(hubView.action(at:NSPoint(x:338,y:keyY)) == .add)
    precondition(hubView.action(at:NSPoint(x:83,y:keyY)) == .export(data.files[0]))
    precondition(hubView.action(at:NSPoint(x:385,y:keyY)) == nil)
    precondition(hubView.action(at:NSPoint(x:449,y:keyY)) == .source(17))
    precondition(hubView.action(at:NSPoint(x:686,y:96)) == nil)
    precondition(hubView.snapshot.onlinePeerCode == 16)
    precondition(lamps[0].greenComponent > lamps[0].blueComponent)
    precondition(lamps[3].blueComponent > lamps[3].greenComponent)
    // Both the waiting peer and the active source use the full 12pt lamp.
    precondition(lamps[9].greenComponent > 0.66 && lamps[8].blueComponent > 0.66)
    precondition(lamps[1].greenComponent < 0.4 && lamps[2].greenComponent < 0.4)
    precondition(lamps[4].blueComponent > 0.7 && lamps[5].greenComponent < 0.4 && lamps[6].redComponent > 0.7)
    precondition(lamps[10].greenComponent < 0.4)
    hover(hubView,CGFloat(voiceCenter),keyY)
    try renderHub("voice-off")
    precondition(hubView.hoverHint == "开启智能体语音播报 · 音量 100% · 滚轮调节" && hubView.volumeFill == nil)
    let voicePoint = NSPoint(x:CGFloat(voiceCenter),y:keyY)
    var volumes = [Int]()
    hubView.onVoiceVolume = { volumes.append($0) }
    // Wheel adjustments leave the master switch untouched, even while off.
    hubView.wheel(at:voicePoint,x:0,y:-2,precise:false,timestamp:1)
    precondition(volumes == [95] && !hubView.snapshot.voiceEnabled)
    let voiceClicks = picked.count
    click(hubView,CGFloat(voiceCenter),keyY)
    precondition(picked.count == voiceClicks + 1 && picked.last == .voice && hubView.volumeFill == nil)
    hubView.snapshot.voiceEnabled = true
    try renderHub("voice-on")
    precondition(hubView.hoverHint == "关闭智能体语音播报 · 音量 95% · 滚轮调节")
    precondition(lamps[10].greenComponent > 0.65 && lamps[10].greenComponent > lamps[10].blueComponent)
    precondition(zip(keyShades,initialShades).allSatisfy { abs($0.0-$0.1) < 0.02 })
    hubView.wheel(at:voicePoint,x:0,y:-1,precise:false,inverted:true,timestamp:2)
    hubView.wheel(at:voicePoint,x:0,y:1,precise:false,timestamp:2.1)
    try renderHub("voice-volume-100")
    precondition(volumes == [95,100] && hubView.volumeFill == 1)
    hubView.wheel(at:voicePoint,x:0,y:-1,precise:true,phase:.began,timestamp:3)
    hubView.wheel(at:voicePoint,x:0,y:-2,precise:true,phase:.changed,timestamp:3.1)
    precondition(volumes.last == 99)
    hubView.wheel(at:voicePoint,x:0,y:-111,precise:true,phase:.changed,timestamp:3.2)
    hubView.wheel(at:voicePoint,x:0,y:0,precise:true,phase:.ended,timestamp:3.3)
    hubView.wheel(at:voicePoint,x:0,y:-240,precise:true,momentum:.changed,timestamp:3.4)
    try renderHub("voice-volume-62")
    precondition(volumes == [95,100,99,62] && hubView.volumeFill == 0.62)
    precondition(hubView.snapshot.voiceEnabled && hubView.shelfStart == nil)
    precondition(hubView.action(at:voicePoint) == .voice)
    precondition(hubView.contextActions(at:voicePoint).contains { $0.action == .preferences(.general) })
    hover(hubView,711,keyY)
    precondition(hubView.volumeFill == nil)
    hover(hubView,voicePoint.x,keyY)
    precondition(hubView.volumeFill == nil)
    hubView.wheel(at:voicePoint,x:0,y:-450,precise:true,timestamp:4)
    hubView.wheel(at:voicePoint,x:0,y:-1,precise:false,timestamp:4.1)
    try renderHub("voice-volume-0")
    precondition(volumes == [95,100,99,62,0] && hubView.volumeFill == 0 && hubView.snapshot.voiceEnabled)
    hubView.expirePreviewVolume()
    try renderHub("voice-volume-restored")
    precondition(hubView.volumeFill == nil && hubView.hoverHint == "关闭智能体语音播报 · 已静音 · 滚轮调节")
    precondition(lamps[10].greenComponent > 0.65 && picked.count == voiceClicks + 1)
    mouseButton(hubView,.leftMouseDown,CGFloat(voiceCenter),keyY)
    mouseButton(hubView,.leftMouseUp,711,keyY)
    precondition(picked.count == voiceClicks + 1)
    hover(hubView,22,0)
    mouseButton(hubView,.leftMouseDown,CGFloat(voiceCenter),keyY)
    hubView.snapshot.voiceEnabled = false // Settings changed during the press.
    mouseButton(hubView,.leftMouseUp,CGFloat(voiceCenter),keyY)
    precondition(picked.count == voiceClicks + 1)
    hubView.snapshot.model.peerCode = 15
    try renderHub("peer-current")
    // USB-C must be a continuous amber light, including its centre.
    for i in [7,3,8] {
        let c = lamps[i]
        precondition(c.redComponent > 0.85 && c.redComponent > c.greenComponent && c.greenComponent > c.blueComponent)
    }
    precondition(lamps[0].greenComponent < 0.4)
    hubView.snapshot.online = false
    try renderHub("peer-offline")
    precondition(hubView.snapshot.onlinePeerCode == nil && lamps[8].blueComponent > lamps[8].greenComponent)
    hubView.snapshot = data
    hubView.snapshot.model.shared = false
    try renderHub("peer-different-screen")
    precondition(hubView.snapshot.onlinePeerCode == nil && lamps[0].greenComponent < 0.4)
    hubView.snapshot = data
    hubView.snapshot.model.peerCode = 99
    precondition(hubView.snapshot.onlinePeerCode == nil)
    hubView.snapshot = data
    hover(hubView,430,keyY)
    try renderHub("peer-hint")
    precondition(hubView.hoverHint?.contains("对端在线") == true)
    hover(hubView,22,0)
    click(hubView,orbitX,keyY)
    precondition(picked.last == .settings)
    for (i,input) in sample.inputs.enumerated() {
        let x = CGFloat(displayCenters[i])
        click(hubView,x,keyY)
        precondition(picked.last == .source(input.code))
    }
    let actions = hubView.contextActions(at:NSPoint(x:431,y:keyY)).map { $0.action }
    precondition(actions.contains(.mirror) && !actions.contains(.monitor(1)))
    precondition(actions.contains(.preferences(.display)) && actions.contains(.preferences(.hub)))
    precondition(hubView.contextActions(at:NSPoint(x:660,y:keyY)).contains { $0.action == .preferences(.files) })
    for (i,kind) in ClipboardKind.allCases.enumerated() {
        let x = CGFloat(clipCenters[i])
        precondition(hubView.action(at:NSPoint(x:x-23,y:keyY)) == .toggle(kind))
        precondition(hubView.action(at:NSPoint(x:x+23,y:keyY)) == .toggle(kind))
        for y in [keyTop,keyTop+8,keyY,keyY+16,keyTop+HubRail.keyHeight-1] {
            let previous = picked.count
            click(hubView,x,y)
            precondition(picked.count == previous+1 && picked.last == .toggle(kind))
        }
    }
    let routed = picked.count
    mouseButton(hubView,.leftMouseDown,608,keyY)
    try renderHub("clip-pressed")
    precondition(zip(keyShades,initialShades).allSatisfy { abs($0.0-$0.1) < 0.02 } && picked.count == routed)
    mouseButton(hubView,.leftMouseUp,660,keyY) // release on a different key cancels
    hover(hubView,608,keyY)
    try renderHub("clip-key-hint")
    precondition(hubView.hoverHint == "关闭图片同步 · 截图和单张静态图片" && picked.count == routed)
    hover(hubView,615,41)
    try renderHub("clip-title")
    precondition(hubView.hoverHint == "图片 · 等待复制内容")
    hubView.snapshot.currentClip = .text // the text switch is still off
    try renderHub("clip-text")
    precondition(hubView.hoverHint == "文本 · 等待复制内容")
    hubView.snapshot.currentClip = .files
    try renderHub("clip-files")
    precondition(hubView.hoverHint == "文件 · 等待复制内容")
    hubView.snapshot.currentClip = nil
    try renderHub("clip-unlabelled")
    precondition(hubView.hoverHint == data.clipStatus && picked.count == routed)
    precondition(zip(keyShades,initialShades).allSatisfy { abs($0.0-$0.1) < 0.02 })
    hover(hubView,22,0)
    hubView.snapshot.currentClip = .image
    hubView.snapshot.enabled = 0
    try renderHub("clip-off")
    precondition(hubView.hoverHint == nil && lamps[4...6].allSatisfy { $0.greenComponent < 0.4 })
    precondition(zip(keyShades,initialShades).allSatisfy { abs($0.0-$0.1) < 0.02 })
    hubView.snapshot.enabled = 7
    try renderHub("clip-on")
    precondition(hubView.hoverHint == nil && lamps[4...6].allSatisfy { $0.greenComponent > 0.5 })
    precondition(zip(keyShades,initialShades).allSatisfy { abs($0.0-$0.1) < 0.02 })
    hubView.snapshot.enabled = data.enabled
    precondition(hubView.action(at:NSPoint(x:660,y:89)) == nil)
    hover(hubView,92,keyY)
    try renderHub("filename")
    precondition(hubView.toolTip == data.files[0].name)
    hover(hubView,430,keyY)
    try renderHub("source-hint")
    precondition(hubView.toolTip == nil && hubView.hoverHint?.contains("DisplayPort") == true)
    hover(hubView,22,0)
    hubView.progress = 0
    hubView.prepareReveal()
    hubView.progress = 0.41
    try renderHub("expanding")
    precondition(hubView.action(at:NSPoint(x:430,y:keyY)) == nil)
    hubView.progress = HubMotion.travel(0.68)
    try renderHub("opening-late")
    let openingImages = hubView.previewRevealImages
    precondition(openingImages.count == 2)
    precondition(hubView.action(at:NSPoint(x:430,y:keyY)) == nil)
    hubView.progress *= 1-HubMotion.travel(0.38,opening:false)
    try renderHub("reversing")
    precondition(hubView.action(at:NSPoint(x:430,y:keyY)) == nil)
    precondition(hubView.previewRevealImages.count == 2)
    precondition(zip(openingImages,hubView.previewRevealImages).allSatisfy { $0.0 === $0.1 })
    hubView.progress = 1
    precondition(hubView.previewRevealImages.isEmpty)
    try renderHub("inline")
    click(hubView,92,keyY)
    click(hubView,143,keyY,modifiers:.command)
    try renderHub("selected")
    let pair = [data.files[0],data.files[1]]
    precondition(hubView.action(at:NSPoint(x:338,y:78)) == .clear(pair))
    precondition(hubView.contextActions(at:NSPoint(x:92,y:keyY)).contains { $0.action == .clear(pair) })
    click(hubView,338,78)
    precondition(picked.last == .clear(pair))
    click(hubView,302,keyY)
    try renderHub("next-page")
    precondition(hubView.action(at:NSPoint(x:92,y:keyY)) == .export(data.files[4]))
    precondition(hubView.action(at:NSPoint(x:278,y:keyY)) == .browse(0))
    click(hubView,278,keyY)
    try renderHub("first-page")
    precondition(hubView.action(at:NSPoint(x:92,y:keyY)) == .export(data.files[0]))

    // Attaching a second display keeps all four 48pt targets in place.
    var extended = data
    extended.model.monitors = ["工作室","客厅"]
    hubView.snapshot = extended
    try renderHub("multiple-screens")
    for (index,input) in extended.model.inputs.enumerated() {
        for dx in [0,23,47] {
            let point = NSPoint(x:CGFloat(displayStart+48*index+dx),y:keyY)
            precondition(hubView.action(at:point) == .source(input.code))
        }
    }
    // The entire module, including the margins, exposes the same secondary menu.
    for x in [displayStart-7] + displayCenters + [clipStart-9] {
        for y in [39,66,93] {
            let point = NSPoint(x:CGFloat(x),y:CGFloat(y))
            let commands = hubView.contextActions(at:point).map { $0.action }
            precondition(Array(commands.prefix(2)) == [.monitor(0),.monitor(1)])
        }
    }
    precondition(hubView.monitorActions[0].title == "工作室")
    hubView.snapshot.model.monitors = ["工作室","工作室"]
    precondition(hubView.monitorActions[0].title != hubView.monitorActions[1].title)

    // More than four ports must first reveal the active source. A refresh
    // for the same screen must not undo a subsequent manual page turn.
    extended.model.inputs += [
        InputSource(code:19,title:"HDMI 3"), InputSource(code:20,title:"HDMI 4"),
        InputSource(code:21,title:"USB-C 2"), InputSource(code:22,title:"DP 2")]
    extended.model.currentCode = 21
    hubView.snapshot = extended
    try renderHub("ports")
    let extendedActions = hubView.contextActions(at:NSPoint(x:421,y:keyY)).map { $0.action }
    precondition(extendedActions.contains(.monitor(1)) && extendedActions.contains(.mirror))
    precondition(hubView.snapshot.onlinePeerCode == nil) // ambiguous display, no peer indicator
    extended.model.sharedMonitorIndex = 1
    hubView.snapshot = extended
    precondition(hubView.snapshot.onlinePeerCode == nil)
    precondition(hubView.monitorActions[1].title.contains("共享") && !hubView.monitorActions[0].title.contains("共享"))
    extended.model.sharedMonitorIndex = 0
    hubView.snapshot = extended
    precondition(hubView.snapshot.onlinePeerCode == 16)
    try renderHub("ports-shared")
    precondition(hubView.action(at:NSPoint(x:421,y:keyY)) == .source(21))
    precondition(hubView.action(at:NSPoint(x:433,y:keyY)) == .source(21))
    precondition(hubView.action(at:NSPoint(x:453,y:keyY)) == .source(22))
    precondition(hubView.action(at:NSPoint(x:481,y:keyY)) == .source(22))
    precondition(hubView.action(at:NSPoint(x:517,y:keyY)) == nil)
    precondition(hubView.action(at:NSPoint(x:550,y:keyY)) == .inputs(0))
    click(hubView,550,keyY)
    hubView.snapshot = extended
    try renderHub("ports-first")
    precondition(hubView.action(at:NSPoint(x:517,y:keyY)) == .source(18))
    precondition(hubView.action(at:NSPoint(x:550,y:keyY)) == .inputs(3))
    click(hubView,550,keyY)
    try renderHub("ports-middle")
    precondition(hubView.action(at:NSPoint(x:430,y:keyY)) == .source(15))
    precondition(hubView.action(at:NSPoint(x:550,y:keyY)) == .inputs(6))
    extended.model.inputs = Array(extended.model.inputs.prefix(5))
    extended.model.currentCode = 19
    hubView.snapshot = extended
    try renderHub("ports-five")
    precondition(hubView.action(at:NSPoint(x:458,y:keyY)) == .source(19))
    precondition(hubView.action(at:NSPoint(x:554,y:keyY)) == .inputs(0))
    for count in [3,2,1,0] {
        mouseButton(hubView,.leftMouseDown,410,keyY)
        let prior = picked.count
        extended.model.inputs = Array(extended.model.inputs.prefix(count))
        extended.model.currentCode = extended.model.inputs.last?.code
        hubView.snapshot = extended
        precondition(hubView.action(at:NSPoint(x:410,y:keyY)) == nil)
        let suffix = ["empty","one","two","three"][count]
        try renderHub("ports-" + suffix)
        mouseButton(hubView,.leftMouseUp,410,keyY)
        precondition(picked.count == prior)
        let columns = count == 0 ? 3 : count
        let totalWidth = Int(builtIn.canvas.width) + 48*(columns-4)
        precondition(hubView.bounds.width == CGFloat(totalWidth) && hubView.frame.width == hubView.bounds.width)
        for (i,port) in extended.model.inputs.enumerated() {
            for dx in [0,23,47] {
                let p = NSPoint(x:CGFloat(displayStart+i*48+dx),y:keyY)
                precondition(hubView.action(at:p) == .source(port.code))
            }
        }
        let tail = CGFloat(displayStart + 48*columns)
        precondition(hubView.action(at:NSPoint(x:tail,y:keyY)) == nil)
        precondition(hubView.action(at:NSPoint(x:tail+16,y:keyY)) == .toggle(.image))
        precondition(hubView.action(at:NSPoint(x:CGFloat(totalWidth-104),y:keyY)) == .toggle(.files))
        precondition(hubView.action(at:NSPoint(x:CGFloat(totalWidth-40),y:keyY)) == .voice)
    }
    precondition(hubView.action(at:NSPoint(x:421,y:keyY)) == nil)
    precondition(hubView.contextActions(at:NSPoint(x:421,y:keyY)).contains { $0.action == .monitor(1) })
    precondition(hubView.action(at:NSPoint(x:451,y:keyY)) == nil)
    hubView.snapshot = data
    hubView.snapshot.files = []
    hubView.snapshot.canEnable = false
    hubView.snapshot.clipStatus = "等待对端上线"
    try renderHub("offline")
    precondition(hubView.snapshot.clipWarning && hubView.snapshot.currentClip == .image)
    hover(hubView,660,keyY)
    try renderHub("clip-disabled")
    precondition(hubView.hoverHint == "文本同步 · 等待对端上线 · 打开设置")
    precondition(hubView.action(at:NSPoint(x:99,y:keyY)) == .add)
    precondition(hubView.action(at:NSPoint(x:286,y:41)) == nil)
    precondition(hubView.action(at:NSPoint(x:608,y:keyY)) == .toggle(.image))
    precondition(hubView.action(at:NSPoint(x:660,y:keyY)) == .connection)
    click(hubView,660,keyY)
    precondition(picked.last == .connection)
    hubView.snapshot.canEnable = true
    hubView.snapshot.clipStatus = "同步端口不可用"
    hover(hubView,660,38)
    try renderHub("clip-error")
    precondition(hubView.snapshot.clipWarning && hubView.hoverHint == "图片 · 同步端口不可用")
    click(hubView,660,38)
    precondition(picked.last == .preferences(.files))
    precondition(hubView.action(at:NSPoint(x:660,y:38)) == .preferences(.files))
    precondition(hubView.bounds.height == builtIn.canvas.height)
    screen.close()

    func inspect(_ anchor:HubAnchor, _ body:(HubSurface, (String) throws -> Void) throws -> Void) rethrows {
        let view = HubSurface(anchor:anchor)
        let holder = NSPanel(contentRect:anchor.window,styleMask:[.borderless],backing:.buffered,defer:false)
        holder.isReleasedWhenClosed = false
        holder.contentView = view
        defer { holder.close() }
        view.snapshot = data
        try body(view) { suffix in
            view.layoutSubtreeIfNeeded()
            let bitmap = view.bitmapImageRepForCachingDisplay(in:view.bounds)!
            view.cacheDisplay(in:view.bounds,to:bitmap)
            try bitmap.previewPNG().write(
                to:URL(fileURLWithPath:"mac-hub-" + suffix + ".png"))
        }
    }
    try inspect(small) { view, render in
        precondition(!view.showsClipboard)
        view.scrollShelf(delta:-30,timestamp:1)
        precondition(view.shelfStart == nil) // overflow belongs to the module strip
        view.scroll(horizontal:-160,vertical:0,precise:true)
        view.settleScroll(animated:false)
        try render("small-clipboard")
        precondition(view.showsClipboard)
        precondition(view.action(at:NSPoint(x:541,y:HubRail.center)) == .toggle(.files))
        view.scroll(horizontal:0,vertical:-1,precise:false)
        try render("small-voice")
        precondition(view.offset == 224)
        precondition(view.action(at:NSPoint(x:554,y:HubRail.center)) == .voice)
        let key = NSPoint(x:554,y:HubRail.center)
        view.wheel(at:key,x:0,y:-1,precise:false,timestamp:5)
        precondition(view.snapshot.voiceVolume == 95 && view.offset == 224)
        view.wheel(at:key,x:0,y:30,precise:true,momentum:.changed,timestamp:5.1)
        precondition(view.snapshot.voiceVolume == 95 && view.offset == 224)
        view.snapshot.voiceVolume = 60
        precondition(view.volumeFill == 0.6)
        view.wheel(at:key,x:0,y:-2,precise:true,phase:.began,timestamp:5.2)
        view.wheel(at:key,x:0,y:1,precise:false,timestamp:5.3)
        precondition(view.snapshot.voiceVolume == 65 && view.offset == 224)
        view.snapshot.voiceVolume = 95
        // Horizontal navigation stays with the strip even as the axis changes.
        view.wheel(at:key,x:8,y:-1,precise:true,phase:.began,timestamp:6)
        view.wheel(at:key,x:0,y:8,precise:true,phase:.changed,timestamp:6.1)
        precondition(view.snapshot.voiceVolume == 95 && view.offset == 208 && view.volumeFill == nil)
        view.settleScroll(animated:false)
        view.wheel(at:NSPoint(x:100,y:HubRail.center),x:0,y:1,precise:false,timestamp:7)
        precondition(view.snapshot.voiceVolume == 95 && view.offset < 224)
        // Changing ports while a gesture is settling cancels the old snap
        // timer. A stale reference must not block future wheel adjustments.
        view.scroll(horizontal:-300,vertical:0,precise:true)
        view.snapshot.model.inputs = Array(data.model.inputs.prefix(3))
        try render("small-resized")
        let newKey = (0..<Int(view.bounds.width)).map { NSPoint(x:$0,y:Int(HubRail.center)) }
            .first { view.action(at:$0) == .voice }!
        view.wheel(at:newKey,x:0,y:-1,precise:false,timestamp:8)
        precondition(view.snapshot.voiceVolume == 90)
    }
    // One-port and four-port displays have different wheel stops. At rest
    // a clipped shelf exposes only complete file cells and reachable arrows.
    let varying = small.configured(HubModules(order:0x54312,shelfUnits:3))
    try inspect(varying) { view, render in
        view.snapshot.model.inputs = Array(data.model.inputs.prefix(1))
        try render("one-port-clipped")
        precondition(view.bounds.width == 548 && !view.showsClipboard)
        precondition(view.action(at:NSPoint(x:90,y:HubRail.center)) == .source(16))
        precondition(view.action(at:NSPoint(x:162,y:HubRail.center)) == .export(data.files[0]))
        precondition(view.action(at:NSPoint(x:402,y:HubRail.center)) == .add)
        precondition(view.action(at:NSPoint(x:501,y:HubRail.center)) == nil)
        view.scroll(horizontal:0,vertical:-1,precise:false)
        precondition(view.offset == 64)
        try render("one-port-scrolled")
        precondition(view.action(at:NSPoint(x:90,y:HubRail.center)) == .export(data.files[0]))
        precondition(view.action(at:NSPoint(x:490,y:HubRail.center)) == .add)
        view.scroll(horizontal:1,vertical:0,precise:false)
        precondition(view.offset == 0)
        view.snapshot = data
        precondition(view.bounds.width == 596)
        view.scroll(horizontal:0,vertical:-1,precise:false)
        precondition(view.offset == 208)
    }
    try inspect(builtIn.configured(HubModules(order:0x2,shelfUnits:1))) { view, render in
        view.snapshot.model.inputs = Array(data.model.inputs.prefix(1))
        try render("one-port-placeholders")
        precondition(view.bounds.width == 452)
        precondition(view.action(at:NSPoint(x:90,y:keyY)) == .source(16))
        precondition(view.action(at:NSPoint(x:186,y:keyY)) == .editLayout)
        precondition(view.action(at:NSPoint(x:391,y:keyY)) == .editLayout)
    }
    try inspect(builtIn.configured(HubModules(order:0x6,shelfUnits:1))) { view, render in
        view.snapshot.online = false
        view.snapshot.canEnable = false
        try render("voice-only")
        precondition(view.action(at:NSPoint(x:90,y:keyY)) == .voice)
        precondition(view.action(at:NSPoint(x:154,y:keyY)) == .editLayout)
        var events = [HubAction]()
        view.onAction = { events.append($0) }
        key(view,124)
        key(view,125)
        try render("voice-keyboard-focus")
        precondition(events.isEmpty && view.hoverHint == "开启智能体语音播报")
        key(view,36)
        precondition(events == [.voice])
    }
    try inspect(retina) { view, render in
        try render("external")
        precondition(view.action(at:NSPoint(x:618,y:11)) == nil)
        precondition(view.action(at:NSPoint(x:618,y:12)) == .toggle(.image))
        precondition(view.action(at:NSPoint(x:618,y:55)) == .toggle(.image))
        precondition(view.action(at:NSPoint(x:618,y:56)) == nil)
        precondition(view.action(at:NSPoint(x:orbitX,y:HubRail.center)) == .settings)
        precondition(view.action(at:NSPoint(x:724,y:HubRail.center)) == .toggle(.files))
        precondition(view.action(at:NSPoint(x:430,y:HubRail.center)) == .source(16))
        precondition(view.action(at:NSPoint(x:711,y:HubRail.center)) == .toggle(.files))
        var events = [HubAction]()
        view.onAction = { events.append($0) }
        click(view,430,HubRail.center)
        click(view,orbitX,HubRail.center)
        precondition(events == [.source(16),.settings])
        key(view,123) // Left reaches the fixed Orbit settings button.
        key(view,36)
        precondition(events == [.source(16),.settings,.settings])
        hover(view,608,HubRail.center)
        try render("external-hint")
        precondition(view.floatingHint == "关闭图片同步 · 截图和单张静态图片")
        view.scrollShelf(delta:-20,timestamp:1)
        precondition(view.shelfStart == 4)
        view.scrollShelf(delta:-20,timestamp:1.1)
        precondition(view.shelfStart == 4)
        view.scrollShelf(delta:20,timestamp:1.5)
        precondition(view.shelfStart == 0)
        view.snapshot.files = Array(data.files.prefix(5))
        try render("five-files")
        for index in 0..<5 {
            let center = Int(HubRail.shoulder + HubRail.leading) + 40 + index*48
            for delta in [-21,0,20] {
                precondition(view.action(at:NSPoint(x:CGFloat(center+delta),y:HubRail.center)) == .export(data.files[index]))
            }
            precondition(view.action(at:NSPoint(x:CGFloat(center+22),y:HubRail.center)) == nil)
        }
        precondition(view.action(at:NSPoint(x:338,y:HubRail.center)) == .add)
        precondition(HubFile(id:"0",name:"x",path:"/tmp/x",size:0).sizeLabel == "0 B")
        precondition(HubFile(id:"0",name:"x",path:"/tmp/x",size:2048).sizeLabel == "2 KB")
    }
    let narrow = builtIn.configured(HubModules(order:0x321,shelfUnits:1))
    precondition(narrow.window.width == 596 && narrow.moduleInset == 32)
    try inspect(narrow) { view, render in
        try render("compact")
        precondition(view.allowsDrop && view.action(at:NSPoint(x:95,y:keyY)) == .export(data.files[0]))
        precondition(view.action(at:NSPoint(x:257,y:keyY)) == .source(16))
        precondition(view.action(at:NSPoint(x:541,y:keyY)) == .toggle(.files))
        click(view,150,keyY)
        try render("compact-next")
        precondition(view.action(at:NSPoint(x:95,y:keyY)) == .export(data.files[1]))
        precondition(view.action(at:NSPoint(x:186,y:keyY)) == .add)
        var events = [HubAction]()
        view.onAction = { events.append($0) }
        // Right arrow visits the shelf, display and clipboard in order.
        for _ in 0..<3 { key(view,124) }
        key(view,125) // Down moves focus to the first live toggle.
        precondition(events.isEmpty)
        key(view,36) // Return activates the focused control.
        precondition(events == [.toggle(.image)])
    }
    try inspect(builtIn.configured(HubModules(order:0,shelfUnits:2))) { view, render in
        try render("add")
        precondition(!view.showsClipboard && !view.allowsDrop)
        precondition(view.action(at:NSPoint(x:106,y:keyY)) == .editLayout)
        precondition(view.action(at:NSPoint(x:296,y:keyY)) == .editLayout)
        precondition(view.action(at:NSPoint(x:487,y:keyY)) == .editLayout)
        precondition(view.action(at:NSPoint(x:orbitX,y:keyY)) == .settings)
        precondition(view.action(at:NSPoint(x:9,y:keyY)) == nil)
    }
    try inspect(builtIn.configured(HubModules(order:0x54,shelfUnits:3))) { view, render in
        try render("custom")
        precondition(!view.allowsDrop && view.action(at:NSPoint(x:86,y:72)) == .connection)
        precondition(view.action(at:NSPoint(x:261,y:72)) == .capacity)
        click(view,261,72)
        try render("borrowed")
        precondition(view.allowsDrop && view.action(at:NSPoint(x:261,y:72)) == .export(data.files[0]))
        click(view,346,78)
        try render("returned")
        precondition(!view.allowsDrop && view.action(at:NSPoint(x:261,y:72)) == .capacity)
    }
    let overflowing = builtIn.configured(custom)
    precondition(overflowing.window.width == 1076 && overflowing.layout.maxScroll == 160)
    try inspect(overflowing) { view, render in
        try render("wide")
        precondition(view.action(at:NSPoint(x:394,y:keyY)) == .export(data.files[6]))
        precondition(view.action(at:NSPoint(x:964,y:84)) == .connection)
        view.scroll(horizontal:0,vertical:-90,precise:true)
        try render("scroll")
        precondition(view.offset == 90)
        precondition(view.action(at:NSPoint(x:orbitX,y:84)) == .settings)
        precondition(view.action(at:NSPoint(x:9,y:84)) == nil)
        precondition(view.action(at:NSPoint(x:1065,y:84)) == .capacity)
        precondition(view.action(at:NSPoint(x:1066,y:84)) == nil)
        precondition(view.contextActions(at:NSPoint(x:1066,y:84)).isEmpty)
        precondition(view.action(at:NSPoint(x:1027,y:84)) == .capacity)
        view.settleScroll(animated:false)
        precondition(view.offset == 160)
        try render("snapped")
        precondition(view.action(at:NSPoint(x:orbitX,y:48)) == .settings)
        precondition(view.action(at:NSPoint(x:338,y:48)) == .add)
        precondition(view.action(at:NSPoint(x:92,y:keyY)) == .export(data.files[3]))
        precondition(view.action(at:NSPoint(x:242,y:keyY)) == .export(data.files[6]))
        click(view,278,keyY)
        try render("snapped-first")
        precondition(view.action(at:NSPoint(x:92,y:keyY)) == .export(data.files[0]))
        click(view,302,keyY)
        try render("snapped-next")
        precondition(view.action(at:NSPoint(x:92,y:keyY)) == .export(data.files[4]))
        view.scroll(horizontal:-155,vertical:2,precise:true)
        precondition(view.offset == 160)
        view.scroll(horizontal:300,vertical:-2,precise:true)
        precondition(view.offset == 0)
        try render("wide-clipboard")
        precondition(view.action(at:NSPoint(x:778,y:keyY)) == .toggle(.image))
        precondition(view.bounds.height == builtIn.canvas.height)
    }
}
precondition(settingsColorFailures.isEmpty,settingsColorFailures.sorted().joined(separator:"\n"))
print("OrbitHub 48-point key pitch, display resizing, variable-rate notch animation and reversal, hidden icon recovery, layout editing, scrolling, inline switching, file selection, paging, keyboard, joined backplates, single lamps, local voice switch, monitor menu and fixed Orbit control tests passed.")
