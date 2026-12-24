
// Appended to the existing offscreen AppKit test. No system-wide shortcut,
// network session, user's files, or general pasteboard are used here.
do {
    let suite = "OrbitHub.Tests." + UUID().uuidString
    let ephemeral = UserDefaults(suiteName: suite)!
    defer { ephemeral.removePersistentDomain(forName: suite) }
    let prefs = HubPreferences(ephemeral)
    precondition(prefs.page == .shelf && prefs.hover == .automatic && prefs.shortcut == .space && prefs.showMenu)
    precondition(prefs.modules == HubModules() && prefs.modules.visible == [.shelf,.display,.clipboard])
    let custom = HubModules(order:0x54321,shelfUnits:3)
    prefs.modules = custom
    precondition(HubPreferences(UserDefaults(suiteName:suite)!).modules == custom)
    prefs.modules = HubModules(order:0,shelfUnits:1)
    precondition(prefs.modules.visible.isEmpty && prefs.modules.shelfUnits == 1)
    ephemeral.set(0x33,forKey:"Hub.ModuleOrder")
    ephemeral.set(9,forKey:"Hub.ShelfUnits")
    precondition(prefs.modules == HubModules())
    let editor = HubLayoutEditor(prefs.modules)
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
    try editorPNG.representation(using:.png,properties:[:])!.write(to:URL(fileURLWithPath:"mac-hub-editor.png"))
    prefs.showMenu = false
    precondition(!prefs.needsIcon(hotKeyAvailable: true, hasNotch: true))
    precondition(prefs.needsIcon(hotKeyAvailable: false, hasNotch: true))
    prefs.page = .clipboard
    prefs.hover = .notch
    prefs.shortcut = .off
    let saved = HubPreferences(UserDefaults(suiteName: suite)!)
    precondition(!saved.showMenu && saved.hover == .notch && saved.page == .clipboard && saved.shortcut == .off)
    precondition(saved.needsIcon(hotKeyAvailable: false, hasNotch: false))
    precondition(!saved.needsIcon(hotKeyAvailable: false, hasNotch: true))
    prefs.hover = .off
    precondition(prefs.needsIcon(hotKeyAvailable: false, hasNotch: true))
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
    precondition(external.window.midX == -1280 && external.window.maxY == 970)
    precondition(external.window.width == 800 && external.canvas.width == 740)
    let retina = HubAnchor(frame: external.frame, camera: nil, backingScale: 2)
    precondition(retina.window.width == 740 && builtIn.window.width == 740)
    let tallCamera = HubAnchor(frame: builtIn.frame, camera:NSRect(x:662,y:944,width:188,height:38))
    precondition(tallCamera.topPadding == 0 && tallCamera.window.height == 144)
    let wideCutout = HubAnchor(frame: builtIn.frame, camera: NSRect(x: 537,y: 948,width: 438,height: 34))
    precondition(wideCutout.topPadding == 34 && wideCutout.window.height == 178)
    let small = HubAnchor(frame: NSRect(x: 0,y: 0,width: 640,height: 480),camera: nil)
    precondition(small.window.width == 568 && small.window.minX == 36 && small.layout.maxScroll == 172)
    let tiny = HubAnchor(frame: NSRect(x:0,y:0,width:500,height:450),camera:nil)
    precondition(tiny.window.width == 500 && tiny.canvas.width == 568)
    precondition(builtIn.window.height == 144 && builtIn.panelFrame(1).height == 332)
    precondition(HubMotion.spread(0.28) > HubMotion.depth(0.28))
    precondition(HubMotion.spread(1) == 1 && HubMotion.depth(1) == 1)
    for step in 0...100 {
        let t = CGFloat(step)/100
        let frame = builtIn.panelFrame(t)
        precondition(frame.maxY == builtIn.frame.maxY && frame.midX == builtIn.window.midX)
        precondition(HubMotion.spread(t) >= 0 && HubMotion.spread(t) <= 1)
        precondition(HubMotion.depth(t) >= -0.001 && HubMotion.depth(t) < 1.02)
    }
    let wideView = HubSurface(anchor: external)
    precondition(abs(wideView.bounds.width - builtIn.window.width) < 0.01 && wideView.frame.size == external.window.size)
    precondition(external.hit(NSPoint(x: -1280,y: 969), mode: .automatic))
    precondition(external.hit(NSPoint(x: -1280,y: 970), mode: .automatic))
    precondition(!external.hit(NSPoint(x: -1280,y: 969), mode: .notch))
    precondition(!external.hit(NSPoint(x: -110,y: 969), mode: .automatic))

    let hubView = HubSurface(anchor: builtIn)
    var data = HubSnapshot()
    data.online = true
    data.peerAddress = "192.0.2.5"
    data.sharing = "群组暂存区 · 3 台在线"
    data.shelfStatus = "文件已同步"
    data.model = sample
    data.model.currentCode = 15
    data.clipStatus = "等待复制内容"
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
    screen.appearance = NSAppearance(named: .darkAqua)
    func renderHub(_ state: String) throws {
        hubView.layoutSubtreeIfNeeded()
        let capture = hubView.bitmapImageRepForCachingDisplay(in: hubView.bounds)!
        hubView.cacheDisplay(in: hubView.bounds, to: capture)
        try capture.representation(using: .png, properties: [:])!.write(
            to: URL(fileURLWithPath: "mac-hub-" + state + ".png"))
    }
    try renderHub("overview")
    precondition(hubView.page == nil && hubView.bounds.height == 144)
    precondition(hubView.action(at: NSPoint(x: 370,y: 23)) == nil)
    precondition(hubView.action(at: NSPoint(x: 696,y: 24)) == .settings)
    precondition(hubView.action(at: NSPoint(x: 451,y: 94)) == .page(.display))
    precondition(hubView.action(at: NSPoint(x: 620,y: 94)) == .page(.clipboard))
    precondition(hubView.action(at: NSPoint(x: 76,y: 51)) == .page(.shelf))
    precondition(hubView.action(at: NSPoint(x: 349,y: 52)) == .add)
    precondition(hubView.action(at: NSPoint(x: 51,y: 109)) == .export(data.files[0]))
    hubView.progress = 0.41
    try renderHub("expanding")
    hubView.progress = 1
    for tool in HubPage.allCases {
        hubView.select(tool, animated: false)
        try renderHub(tool.rawValue)
        precondition(hubView.bounds.height == 332 && hubView.page == tool)
        precondition(hubView.action(at: NSPoint(x: 692,y: 156)) == .collapse)
        switch tool {
        case .shelf:
            precondition(hubView.action(at: NSPoint(x: 52,y: 220)) == .export(data.files[0]))
            precondition(hubView.action(at: NSPoint(x: 610,y: 155)) == .browse(8))
        case .display:
            precondition(hubView.action(at: NSPoint(x: 50,y: 210)) == .source(16))
        case .clipboard:
            precondition(hubView.action(at: NSPoint(x: 168,y: 224)) == .toggle(.image))
            precondition(hubView.action(at: NSPoint(x: 431,y: 224)) == .toggle(.text))
            precondition(hubView.action(at: NSPoint(x: 664,y: 224)) == .toggle(.files))
        }
    }
    hubView.select(nil, animated: false)
    hubView.snapshot.files = []
    try renderHub("empty")
    precondition(hubView.bounds.height == 144 && hubView.page == nil)
    precondition(hubView.action(at: NSPoint(x: 93,y: 99)) == .add)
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
            try bitmap.representation(using:.png,properties:[:])!.write(
                to:URL(fileURLWithPath:"mac-hub-" + suffix + ".png"))
        }
    }
    let narrow = builtIn.configured(HubModules(order:0x321,shelfUnits:1))
    precondition(narrow.window.width == 568 && narrow.topPadding == 0)
    try inspect(narrow) { view, render in
        try render("compact")
        precondition(view.allowsDrop && view.action(at:NSPoint(x:107,y:89)) == .export(data.files[0]))
        precondition(view.action(at:NSPoint(x:214,y:89)) == .page(.display))
        view.select(.clipboard,animated:false)
        try render("compact-clipboard")
        precondition(view.action(at:NSPoint(x:512,y:206)) == .toggle(.files))
        view.select(.shelf,animated:false)
        try render("compact-shelf")
        precondition(view.action(at:NSPoint(x:438,y:156)) == .browse(6))
        precondition(view.action(at:NSPoint(x:474,y:156)) == .add)
    }
    try inspect(builtIn.configured(HubModules(order:0,shelfUnits:2))) { view, render in
        try render("add")
        precondition(!view.allowsDrop)
        precondition(view.action(at:NSPoint(x:100,y:70)) == .editLayout)
        precondition(view.action(at:NSPoint(x:290,y:70)) == .editLayout)
        precondition(view.action(at:NSPoint(x:481,y:70)) == .editLayout)
        precondition(view.action(at:NSPoint(x:528,y:17)) == .settings)
    }
    try inspect(builtIn.configured(HubModules(order:0x54,shelfUnits:3))) { view, render in
        try render("custom")
        precondition(!view.allowsDrop && view.action(at:NSPoint(x:80,y:76)) == .connection)
        precondition(view.action(at:NSPoint(x:255,y:76)) == .page(.shelf))
        view.select(.shelf,animated:false)
        precondition(view.allowsDrop)
    }
    let overflowing = builtIn.configured(custom)
    precondition(overflowing.window.width == 1084 && overflowing.layout.maxScroll == 172)
    try inspect(overflowing) { view, render in
        try render("wide")
        precondition(view.action(at:NSPoint(x:499,y:88)) == .export(data.files[4]))
        precondition(view.action(at:NSPoint(x:958,y:88)) == .connection)
        view.scroll(horizontal:0,vertical:-90,precise:true)
        try render("scroll")
        precondition(view.offset == 90)
        precondition(view.action(at:NSPoint(x:25,y:88)) == nil)
        precondition(view.action(at:NSPoint(x:1060,y:88)) == nil)
        precondition(view.action(at:NSPoint(x:1021,y:88)) == .page(.shelf))
        view.settleScroll(animated:false)
        precondition(view.offset == 172)
        try render("snapped")
        precondition(view.action(at:NSPoint(x:40,y:52)) == .page(.shelf))
        precondition(view.action(at:NSPoint(x:349,y:52)) == .add)
        precondition(view.action(at:NSPoint(x:50,y:88)) == .export(data.files[2]))
        precondition(view.action(at:NSPoint(x:335,y:88)) == .export(data.files[4]))
        view.scroll(horizontal:-155,vertical:2,precise:true)
        precondition(view.offset == 172)
        view.scroll(horizontal:300,vertical:-2,precise:true)
        precondition(view.offset == 0)
        view.select(.clipboard,animated:false)
        try render("wide-clipboard")
        precondition(view.action(at:NSPoint(x:240,y:206)) == .toggle(.image))
    }
}
print("OrbitHub geometry, notch animation, hidden icon recovery, layout editing, scrolling, preferences and overview/detail hit tests passed.")
