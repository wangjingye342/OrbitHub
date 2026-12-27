import Foundation
import Darwin
import AVFoundation

// Only explicit metadata is forwarded. In particular the incoming hook can
// include a full prompt, a transcript path and the previous assistant message.
// Never log those fields, read the transcript or use the message as the title.
struct AgentVoiceEvent: Codable, Equatable {
    enum Agent: String, Codable {
        case codex, gemini, antigravity, claude, dsh
        var name: String {
            switch self {
            case .codex: return "Codex"
            case .gemini: return "Gemini"
            case .antigravity: return "Antigravity"
            case .claude: return "Claude"
            case .dsh: return "DSH"
            }
        }
    }
    enum Kind: String, Codable {
        case complete, attention, failed
        var message: String {
            switch self {
            case .complete: return "任务已完成"
            case .attention: return "需要你确认"
            case .failed: return "任务失败"
            }
        }
    }
    let agent: Agent
    let event: Kind
    private(set) var title: String
    let id: String

    init?(agent: String, event: String, title: String = "", id: String = "") {
        guard let name = Agent(rawValue: agent.lowercased()), let kind = Kind(rawValue: event) else { return nil }
        self.agent = name
        self.event = kind
        // Plain text only. Never pass SSML or control sequences to the voice.
        let clean = title.split(whereSeparator: \.isWhitespace).joined(separator: " ")
        let unsafe = title.unicodeScalars.contains { CharacterSet.controlCharacters.contains($0) }
            || clean.contains("<") || clean.contains(">") || clean.contains("://")
        self.title = unsafe || clean.utf8.count > 512 ? "" : String(clean.prefix(48))
        self.id = id.utf8.count <= 160 && !id.unicodeScalars.contains(where: CharacterSet.controlCharacters.contains) ? id : ""
    }

    func phrase(titles: Bool) -> String {
        let parts = titles && !title.isEmpty ? [agent.name, title, event.message] : [agent.name, event.message]
        return parts.joined(separator: "，")
    }

    func withoutTitle() -> Self {
        var copy = self
        copy.title = ""
        return copy
    }

    static let hookLimit = 1024 * 1024
    static func hook(_ agent: String, data: Data, label: String = "", titles: Bool) -> Self? {
        guard data.count <= hookLimit,
              let fields = try? JSONSerialization.jsonObject(with: data) as? [String:Any] else { return nil }
        func first(_ keys: String...) -> String {
            for key in keys {
                if let value = fields[key] as? String, !value.isEmpty { return value }
            }
            return ""
        }
        let name = first("hook_event_name","hookEventName")
        let conversation = first("conversationId","conversation_id","session_id")
        let root = first("rootConversationId","root_conversation_id")
        guard root.isEmpty || root == conversation,
              first("agent_id","subagent_id","parent_agent_id","agent_transcript_path").isEmpty,
              fields["is_subagent"] as? Bool != true, fields["stop_hook_active"] as? Bool != true,
              fields["fullyIdle"] as? Bool != false, fields["fully_idle"] as? Bool != false else { return nil }
        let reason = first("terminationReason","termination_reason").uppercased()
        guard !["USER_CANCELED","USER_CANCELLED","CANCELED","CANCELLED","INTERRUPTED"].contains(reason) else { return nil }
        let kind: Kind
        switch name {
        case "StopFailure": kind = .failed
        case "PermissionRequest": kind = .attention
        case "Notification" where ["permission_prompt","ToolPermission"].contains(first("notification_type","notificationType")):
            kind = .attention
        case "Stop","AfterAgent":
            if ["ERROR","MAX_INVOCATIONS","MAX_FORCED_INVOCATIONS","MAX_TOKEN_BUDGET_EXCEEDED"].contains(reason) {
                kind = .failed
            } else {
                let status = first("status").lowercased()
                guard ["","success","ok","completed","complete"].contains(status),
                      fields["is_error"] as? Bool != true, fields["success"] as? Bool != false,
                      fields["error"] == nil || fields["error"] is NSNull ||
                          (agent.lowercased() == "antigravity" && fields["error"] as? String == ""),
                      ["","NO_TOOL_CALL","TERMINAL_STEP_TYPE","TERMINAL_CUSTOM_HOOK","INJECTED_RESPONSE"].contains(reason)
                else { return nil }
                kind = .complete
            }
        default: return nil
        }
        let title = !titles ? "" : (!label.isEmpty ? label : first(
            "conversation_title","thread_title","session_title","conversationTitle","threadTitle","sessionTitle"))
        var id = kind == .attention ? first("tool_use_id","toolUseId","event_id","eventId") :
            first("turn_id","turnId","prompt_id","event_id","eventId")
        let step = fields["lastUserInputStepIndex"] ?? fields["last_user_input_step_index"]
        if id.isEmpty, let index = step as? Int, (0..<Int(Int32.max)).contains(index), !conversation.isEmpty {
            id = "\(conversation):\(index)"
        }
        // A session may contain many distinct turns. A session-only key has
        // a short coalescing window, never the full event id retention time.
        if id.isEmpty && !conversation.isEmpty { id = "session:" + conversation + ":" + first("timestamp") }
        return Self(agent: agent, event: kind.rawValue, title: title, id: id)
    }
}

struct AgentVoicePreferences: Equatable {
    var enabled = false
    var titles = true
    var attention = true
    var automatic = false
    // Preserve the old AVSpeechUtterance default on the first run after an update.
    static let volumeKey = "AgentVoice.Volume"
    var volume = 100
    var speechVolume: Float { Float(min(100,max(0,volume))) / 100 }
    init() {}
    init(defaults: UserDefaults) {
        enabled = defaults.bool(forKey: "AgentVoice.Enabled")
        titles = !defaults.bool(forKey: "AgentVoice.HideTitles")
        attention = !defaults.bool(forKey: "AgentVoice.SkipAttention")
        automatic = defaults.bool(forKey: "AgentVoice.Automatic")
        volume = min(100,max(0,defaults.object(forKey:Self.volumeKey) as? Int ?? 100))
    }
    func save(_ defaults: UserDefaults) {
        defaults.set(enabled, forKey: "AgentVoice.Enabled")
        defaults.set(!titles, forKey: "AgentVoice.HideTitles")
        defaults.set(!attention, forKey: "AgentVoice.SkipAttention")
        defaults.set(automatic, forKey: "AgentVoice.Automatic")
        defaults.set(volume, forKey:Self.volumeKey)
    }
    func accepts(_ item: AgentVoiceEvent) -> Bool {
        enabled && (attention || item.event != .attention)
    }
}

struct AgentVoiceRecent {
    private struct Entry {
        var item: AgentVoiceEvent
        let time: TimeInterval
        var paired = false
    }
    private var seen: [Entry] = []

    mutating func hideTitles() {
        for i in seen.indices { seen[i].item = seen[i].item.withoutTitle() }
    }

    mutating func accept(_ item: AgentVoiceEvent, now: TimeInterval) -> Bool {
        seen.removeAll { now < $0.time || now - $0.time > 120 }
        var partner: Int?
        for i in seen.indices.reversed() {
            let other = seen[i].item
            guard other.agent == item.agent, other.event == item.event else { continue }
            let age = now - seen[i].time
            let weakID = item.id.hasPrefix("session:")
            let otherWeak = other.id.hasPrefix("session:")
            if item.id.isEmpty || other.id.isEmpty {
                guard item.title == other.title && age < 2.2 else { continue }
                if item.id.isEmpty && other.id.isEmpty { return false }
                // One anonymous callback can account for at most one
                // identified turn. Remember its ID even when coalescing.
                if !seen[i].paired && partner == nil { partner = i }
            } else if item.id == other.id {
                if !weakID || age < 2.2 { return false }
            } else if weakID != otherWeak && age < 5 && !seen[i].paired && partner == nil {
                // One session-only hook may match ONE database event. Never
                // let it suppress the next turn of that same conversation.
                let weakKey = weakID ? item.id : other.id
                let turn = weakID ? other.id : item.id
                if let session = weakKey.dropFirst(8).split(separator:":").first,
                   turn.hasPrefix(String(session) + ":") { partner = i }
            }
        }
        if let partner { seen[partner].paired = true }
        if seen.count == 128 { seen.removeFirst() }
        seen.append(Entry(item:item, time:now, paired:partner != nil))
        return partner == nil
    }
}

// Report compatible metadata per client. Ignore two transient read
// failures (for example an exclusive write) before changing a live label.
struct AgentVoiceSources {
    private var misses = [3,3,3,3,3]
    mutating func update(_ sources: Int32, clients: Int32 = 0) -> String {
        let mask = (sources & 3) | ((clients & 7) << 2)
        for i in misses.indices {
            misses[i] = (mask & (1 << i)) != 0 ? 0 : min(3,misses[i]+1)
        }
        let codex = misses[0] < 3 ? "可用" : "未检测到"
        let names = ["App", "IDE", "CLI"]
        let readable = names.indices.filter { misses[$0+2] < 3 }.map { names[$0] }
        let gravity = readable.isEmpty ? (misses[1] < 3 ? "可用" : "未检测到")
                                       : readable.joined(separator:"/") + " 可读"
        return "Codex \(codex) · Antigravity \(gravity)"
    }
}

// Per-user inbox. Producers use a nonblocking lock check so a hook cannot
// start OrbitHub, wait on the GUI or queue old notices while the app is off.
final class AgentVoiceInbox {
    static let maxBytes = 4096
    private let directory: Int32
    private let listener: Int32

    init?(receiver: Bool, support: URL = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]) {
        let flags = O_DIRECTORY | O_NOFOLLOW_ANY | O_CLOEXEC | O_RDONLY
        var parent = open(ClipboardContent.localPath(support.path), flags)
        guard parent >= 0 else { return nil }
        for name in ["OrbitHub","AgentEvents"] {
            if receiver { _ = mkdirat(parent, name, 0o700) }
            let child = openat(parent, name, flags)
            close(parent)
            guard child >= 0 else { return nil }
            var info = stat(), volume = statfs()
            guard fstat(child,&info) == 0, info.st_uid == geteuid(),
                  fstatfs(child,&volume) == 0, volume.f_flags & UInt32(MNT_LOCAL) != 0,
                  info.st_mode & (name == "AgentEvents" ? 0o077 : 0o022) == 0 else {
                close(child)
                return nil
            }
            parent = child
        }
        directory = parent
        let lock = O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC
        if receiver {
            let fd = openat(parent, ".receiver", lock | O_RDWR | O_CREAT | O_EXLOCK, 0o600)
            var info = stat()
            guard fd >= 0, fstat(fd,&info) == 0, Self.privateFile(info) else {
                if fd >= 0 { close(fd) }
                close(parent)
                return nil
            }
            listener = fd
        } else {
            let probe = openat(parent, ".receiver", lock | O_RDONLY | O_SHLOCK)
            let active = probe < 0 && errno == EWOULDBLOCK
            if probe >= 0 { close(probe) }
            guard active else { close(parent); return nil }
            listener = -1
        }
    }
    deinit {
        if listener >= 0 { close(listener) }
        close(directory)
    }

    private static func privateFile(_ info: stat) -> Bool {
        info.st_uid == geteuid() && info.st_nlink == 1 && info.st_mode & 0o077 == 0 &&
            (info.st_mode & mode_t(S_IFMT)) == mode_t(S_IFREG)
    }

    func watch(queue: DispatchQueue, receive: @escaping () -> Void) -> DispatchSourceFileSystemObject? {
        let fd = dup(directory)
        guard fd >= 0 else { return nil }
        let source = DispatchSource.makeFileSystemObjectSource(fileDescriptor:fd, eventMask:.write, queue:queue)
        source.setEventHandler(handler:receive)
        source.setCancelHandler { _ = close(fd) }
        source.resume()
        return source
    }

    func send(_ item: AgentVoiceEvent) -> Bool {
        guard let data = try? JSONEncoder().encode(item), data.count <= Self.maxBytes else { return false }
        let uuid = UUID().uuidString, temp = uuid + ".tmp"
        let fd = openat(directory, temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0o600)
        guard fd >= 0 else { return false }
        defer { close(fd); _ = unlinkat(directory,temp,0) }
        let copied = data.withUnsafeBytes { (buffer: UnsafeRawBufferPointer) -> Bool in
            guard let base = buffer.baseAddress else { return false }
            var offset = 0
            while offset < buffer.count {
                let count = Darwin.write(fd, base.advanced(by: offset), buffer.count-offset)
                if count < 0 && errno == EINTR { continue }
                guard count > 0 else { return false }
                offset += count
            }
            return true
        }
        return copied && renameat(directory,temp,directory,uuid+".json") == 0
    }

    func take(now: Date = Date(), discard: Bool = false) -> [AgentVoiceEvent] {
        guard listener >= 0 else { return [] }
        let fd = openat(directory, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC)
        guard fd >= 0 else { return [] }
        guard let stream = fdopendir(fd) else { close(fd); return [] }
        defer { closedir(stream) }
        var output = [(TimeInterval,AgentVoiceEvent)]()
        var count = 0
        while count < 100, let item = readdir(stream) {
            let name = withUnsafeBytes(of: &item.pointee.d_name) {
                String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self)
            }
            let temp = name.hasSuffix(".tmp")
            guard temp || name.hasSuffix(".json"), UUID(uuidString: String(name.dropLast(temp ? 4 : 5))) != nil else { continue }
            let file = openat(directory, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)
            guard file >= 0 else { continue }
            defer { close(file) }
            var info = stat(), current = stat()
            guard fstat(file,&info) == 0, Self.privateFile(info) else { continue }
            let modified = Double(info.st_mtimespec.tv_sec) + Double(info.st_mtimespec.tv_nsec) / 1e9
            let age = now.timeIntervalSince1970 - modified
            if temp && age < 120 { continue }
            guard fstatat(directory,name,&current,AT_SYMLINK_NOFOLLOW) == 0,
                  info.st_dev == current.st_dev, info.st_ino == current.st_ino, unlinkat(directory,name,0) == 0 else { continue }
            count += 1
            guard !discard, !temp, age >= -5, age < 120, info.st_size > 0, info.st_size <= Self.maxBytes else { continue }
            let handle = FileHandle(fileDescriptor: file, closeOnDealloc: false)
            guard let data = try? handle.read(upToCount: Self.maxBytes+1), data.count == Int(info.st_size),
                  let raw = try? JSONDecoder().decode(AgentVoiceEvent.self,from:data),
                  let event = AgentVoiceEvent(agent:raw.agent.rawValue,event:raw.event.rawValue,title:raw.title,id:raw.id) else { continue }
            output.append((modified,event))
        }
        return output.sorted { $0.0 < $1.0 }.map { $0.1 }
    }
}

enum AgentVoiceCommand {
    static func example(path:String, agent:String) -> String {
        let executable = "'" + path.replacingOccurrences(of:"'",with:"'\\''") + "'"
        let action = agent == "dsh" ? "--agent-event dsh complete" : "--agent-hook \(agent)"
        return executable + " " + action
    }

    // Called before AppKit initialization and before the single-instance guard.
    // An ignored hook always returns neutral JSON so the agent can continue.
    static func run(_ args: [String]) -> Int32? {
        guard args.count >= 2, args[1] == "--agent-event" || args[1] == "--agent-hook" else { return nil }
        let preferences = AgentVoicePreferences(defaults: .standard)
        if args[1] == "--agent-hook" {
            defer { print("{}") }
            guard (3...4).contains(args.count), isatty(STDIN_FILENO) == 0 else { return 0 }
            var data = Data()
            while data.count <= AgentVoiceEvent.hookLimit {
                do {
                    guard let chunk = try FileHandle.standardInput.read(upToCount: 8192), !chunk.isEmpty else { break }
                    data.append(chunk)
                } catch { return 0 }
            }
            guard preferences.enabled, let inbox = AgentVoiceInbox(receiver:false),
                  let item = AgentVoiceEvent.hook(args[2], data:data,label:args.count == 4 ? args[3] : "",titles:preferences.titles),
                  preferences.accepts(item) else { return 0 }
            _ = inbox.send(item)
            return 0
        }
        guard (4...6).contains(args.count),
              let item = AgentVoiceEvent(agent:args[2],event:args[3],
                  title:preferences.titles && args.count >= 5 ? args[4] : "", id:args.count == 6 ? args[5] : "") else { return 64 }
        guard preferences.accepts(item) else { return 0 }
        return AgentVoiceInbox(receiver:false)?.send(item) == true ? 0 : 1
    }
}

// All inbox I/O and local metadata queries stay off the AppKit thread.
// Manual integrations wake on directory changes. Only explicit automatic
// detection creates a polling timer.
private final class AgentVoiceWorker {
    private let queue = DispatchQueue(label:"OrbitHub.agent-voice",qos:.utility)
    private var timer: DispatchSourceTimer?
    private var watcher: DispatchSourceFileSystemObject?
    private var inbox: AgentVoiceInbox?
    private var database: UnsafeMutableRawPointer?
    private var preferences = AgentVoicePreferences()
    private var lastState = ""
    private var sources = AgentVoiceSources()
    private var receive: (([AgentVoiceEvent], String?) -> Void)?

    func update(_ next: AgentVoicePreferences, receive: @escaping ([AgentVoiceEvent], String?) -> Void) {
        queue.async { [self] in
            if !next.enabled { self.reset(); return }
            self.receive = receive
            self.lastState = ""
            if !next.automatic { self.sources = AgentVoiceSources() }
            self.preferences = next
            if self.inbox == nil {
                self.inbox = AgentVoiceInbox(receiver:true)
                _ = self.inbox?.take(discard:true)
                self.watcher = self.inbox?.watch(queue:self.queue) { [weak self] in
                    guard let self else { return }
                    self.deliver(self.inbox?.take() ?? [])
                }
            }
            if !next.automatic, let handle = self.database {
                oh_agents_close(handle)
                self.database = nil
            }
            self.timer?.cancel()
            self.timer = nil
            if next.automatic || (self.watcher == nil && self.inbox != nil) {
                let timer = DispatchSource.makeTimerSource(queue:self.queue)
                timer.schedule(deadline:.now() + .seconds(1),repeating:.seconds(1),leeway:.milliseconds(100))
                timer.setEventHandler { [weak self] in self?.check() }
                self.timer = timer
                timer.resume()
            }
            self.check()
        }
    }

    private func reset() {
        timer?.cancel()
        watcher?.cancel()
        timer = nil
        watcher = nil
        inbox = nil
        if let database { oh_agents_close(database) }
        database = nil
        sources = AgentVoiceSources()
        preferences = AgentVoicePreferences()
        receive = nil
    }
    func stop() { queue.sync { reset() } }

    private func check() {
        var items = inbox?.take() ?? []
        var state = ""
        if preferences.automatic {
            if database == nil { database = oh_agents_open(NSHomeDirectory()) }
            var agent = [CChar](repeating:0,count:32), event = agent
            var title = [CChar](repeating:0,count:512), id = [CChar](repeating:0,count:160)
            for _ in 0..<12 {
                let code = oh_agents_poll(database, preferences.titles ? 1 : 0, &agent, &event, &title, &id)
                guard code == 1 else { break }
                if let item = AgentVoiceEvent(agent:String(cString:agent), event:String(cString:event),
                                              title:String(cString:title), id:String(cString:id)) {
                    items.append(item)
                }
            }
            state = sources.update(oh_agents_sources(database), clients:oh_agents_gravity_sources(database))
        } else if inbox == nil {
            state = "无法打开本机事件目录，请检查访问权限。"
        }
        deliver(items, status:state)
    }

    private func deliver(_ items: [AgentVoiceEvent], status: String? = nil) {
        guard let receive else { return }
        let batch = items.filter { preferences.accepts($0) }
        let change = status == lastState ? nil : status
        if let change { lastState = change }
        guard !batch.isEmpty || change != nil else { return }
        DispatchQueue.main.async { receive(batch,change) }
    }
}

// Give AVFoundation only the current phrase. A missed delegate notification
// must never strand following turns in a synthesizer's private queue.
struct AgentSpeechQueue {
    struct Request {
        var event: AgentVoiceEvent
        let example: Bool
        let time: TimeInterval
    }
    private var waiting: [Request] = []
    private(set) var current: Request?
    private(set) var serial: UInt64 = 0

    mutating func enqueue(_ event: AgentVoiceEvent, example: Bool, now: TimeInterval) {
        // Prefer recent work to a long backlog. Never keep old notices after
        // wake, and never pass an unbounded burst to the system voice.
        if waiting.count == 64 { waiting.removeFirst() }
        waiting.append(Request(event:event,example:example,time:now))
    }

    mutating func start(now: TimeInterval) -> Request? {
        guard current == nil else { return nil }
        waiting.removeAll { now < $0.time || now - $0.time >= 120 }
        guard !waiting.isEmpty else { return nil }
        serial &+= 1
        current = waiting.removeFirst()
        return current
    }

    mutating func finish(_ number: UInt64) -> Request? {
        guard serial == number else { return nil }
        defer { current = nil }
        return current
    }

    // Apply a narrower content choice to pending speech without losing
    // unrelated completions. Return true if the current utterance must stop.
    mutating func restrictContent(titles: Bool, attention: Bool) -> Bool {
        if !attention { waiting.removeAll { $0.event.event == .attention } }
        if !titles {
            for i in waiting.indices { waiting[i].event = waiting[i].event.withoutTitle() }
        }
        guard let item = current?.event,
              (!titles && !item.title.isEmpty) || (!attention && item.event == .attention)
        else { return false }
        current = nil
        return true
    }

    mutating func reset() {
        current = nil
        waiting.removeAll()
    }
}

final class AgentVoice: NSObject, AVSpeechSynthesizerDelegate {
    static let shared = AgentVoice()
    #if HUB_PREVIEW
    private(set) var preferences = AgentVoicePreferences()
    private(set) var previewPhrase = ""
    #else
    private(set) var preferences = AgentVoicePreferences(defaults:.standard)
    #endif
    private var generation: UInt64 = 0
    private let worker = AgentVoiceWorker()
    private var synthesizer: AVSpeechSynthesizer?
    private var currentUtterance: AVSpeechUtterance?
    private var watchdog: DispatchWorkItem?
    private var speech = AgentSpeechQueue()
    private var recent = AgentVoiceRecent()
    private var sourceState = ""
    var onStatus: ((String) -> Void)?
    private var playbackStatus = "仅在这台 Mac 上使用系统语音。"
    private(set) var status: String {
        get { preferences.volume == 0 ? "播报已静音。" : playbackStatus }
        set { playbackStatus = newValue; onStatus?(status) }
    }

    var detectionDetail: String {
        let clients = preferences.enabled && preferences.automatic
            ? (sourceState.isEmpty ? "正在检查 Codex 和 Antigravity…" : sourceState)
            : "识别 Codex 和 Antigravity 的任务。"
        return clients + "\n仅查看任务状态和可选对话名，不读取正文。"
    }

    func start() {
        #if !HUB_PREVIEW
        if preferences.enabled { configure() }
        #endif
    }

    func update(_ change: (inout AgentVoicePreferences) -> Void) {
        var next = preferences
        change(&next)
        next.volume = min(100,max(0,next.volume))
        guard next != preferences else { return }
        var volumeOnly = preferences
        volumeOnly.volume = next.volume
        if next.volume == 0 && speech.current != nil {
            cancelSpeech()
            playbackStatus = next.enabled ? "等待本机任务。" : "仅在这台 Mac 上使用系统语音。"
        }
        if next == volumeOnly {
            // Wheel events must not restart polling or discard the current baseline.
            preferences = next
            #if !HUB_PREVIEW
            UserDefaults.standard.set(next.volume,forKey:AgentVoicePreferences.volumeKey)
            #endif
            onStatus?(status)
            return
        }
        var cancelled = false
        if !next.enabled {
            cancelSpeech()
            recent = AgentVoiceRecent()
        } else if (preferences.titles && !next.titles) || (preferences.attention && !next.attention) {
            if !next.titles { recent.hideTitles() }
            cancelled = speech.restrictContent(titles:next.titles,attention:next.attention)
            if cancelled { resetSynthesizer() }
        }
        if preferences.enabled != next.enabled || preferences.automatic != next.automatic {
            generation &+= 1
            sourceState = ""
        }
        preferences = next
        if next.enabled && cancelled { status = "等待本机任务。" }
        #if !HUB_PREVIEW
        preferences.save(.standard)
        #endif
        configure()
        if cancelled { playNext() }
    }

    private func configure() {
        if !preferences.enabled { status = "仅在这台 Mac 上使用系统语音。" }
        else if speech.current == nil && sourceState.isEmpty { status = "等待本机任务。" }
        else { onStatus?(status) }
        #if !HUB_PREVIEW
        let expected = generation
        worker.update(preferences) { [weak self] items, state in
            guard let self, self.generation == expected, self.preferences.enabled else { return }
            if let state {
                if self.preferences.automatic {
                    self.sourceState = state
                    self.onStatus?(self.status)
                } else if !state.isEmpty { self.status = state }
            }
            let now = Date().timeIntervalSince1970
            for raw in items where self.preferences.accepts(raw) {
                // A read can finish after the user disabled titles.
                let item = self.preferences.titles ? raw : raw.withoutTitle()
                guard self.recent.accept(item,now:now), self.preferences.volume > 0 else { continue }
                self.speech.enqueue(item,example:false,now:now)
            }
            self.playNext()
        }
        #endif
    }

    func test() {
        guard let example = AgentVoiceEvent(agent:"codex", event:"complete", title:"OrbitHub") else { return }
        guard preferences.volume > 0 else { onStatus?(status); return }
        #if HUB_PREVIEW
        previewPhrase = example.phrase(titles:preferences.titles)
        #else
        speech.enqueue(example,example:true,now:Date().timeIntervalSince1970)
        playNext()
        #endif
    }

    private func playNext() {
        guard let request = speech.start(now:Date().timeIntervalSince1970) else { return }
        guard let voice = AVSpeechSynthesisVoice(language:"zh-CN") else {
            speech.reset()
            status = "请在系统设置中添加中文朗读声音。"
            return
        }
        if synthesizer == nil {
            synthesizer = AVSpeechSynthesizer()
            synthesizer?.delegate = self
        }
        let utterance = AVSpeechUtterance(string:request.event.phrase(titles:preferences.titles))
        utterance.voice = voice
        utterance.volume = preferences.speechVolume
        currentUtterance = utterance
        status = request.example ? "正在试听…" : "正在播报 \(request.event.agent.name)…"
        armTimeout(seconds:10)
        synthesizer?.speak(utterance)
    }

    private func armTimeout(seconds: Int) {
        watchdog?.cancel()
        let serial = speech.serial
        let work = DispatchWorkItem { [weak self] in
            guard let self, self.speech.finish(serial) != nil else { return }
            self.resetSynthesizer()
            self.status = "系统语音超时，已重置。"
            self.playNext()
        }
        watchdog = work
        DispatchQueue.main.asyncAfter(deadline:.now() + .seconds(seconds),execute:work)
    }

    private func resetSynthesizer() {
        currentUtterance = nil
        watchdog?.cancel()
        watchdog = nil
        synthesizer?.delegate = nil
        _ = synthesizer?.stopSpeaking(at:.immediate)
        synthesizer = nil
    }

    private func cancelSpeech() {
        resetSynthesizer()
        speech.reset()
    }

    func stop() {
        generation &+= 1
        cancelSpeech()
        worker.stop()
    }

    private func released(_ source: AVSpeechSynthesizer, _ utterance: AVSpeechUtterance, finished: Bool) {
        DispatchQueue.main.async { [weak self, weak source] in
            guard let self, let source, self.synthesizer === source,
                  self.currentUtterance === utterance else { return }
            self.currentUtterance = nil
            let serial = self.speech.serial
            guard let request = self.speech.finish(serial) else { return }
            self.watchdog?.cancel()
            self.watchdog = nil
            if !finished {
                self.resetSynthesizer()
                self.status = "系统语音已中断。"
            } else if request.example {
                self.status = "试听已完成。"
            } else {
                let time = DateFormatter.localizedString(from:Date(),dateStyle:.none,timeStyle:.medium)
                self.status = "\(time) · 已播报 \(request.event.agent.name) · \(request.event.event.message)"
            }
            self.playNext()
        }
    }

    func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didStart utterance: AVSpeechUtterance) {
        DispatchQueue.main.async { [weak self, weak synthesizer] in
            guard let self, let synthesizer, self.synthesizer === synthesizer,
                  self.currentUtterance === utterance, self.speech.current != nil else { return }
            self.armTimeout(seconds:60)
        }
    }
    func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didFinish utterance: AVSpeechUtterance) {
        released(synthesizer,utterance,finished:true)
    }
    func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didCancel utterance: AVSpeechUtterance) {
        released(synthesizer,utterance,finished:false)
    }
}
