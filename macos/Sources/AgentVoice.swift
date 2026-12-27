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
    let title: String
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
              fields["fullyIdle"] as? Bool != false else { return nil }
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
                      fields["error"] == nil || fields["error"] is NSNull,
                      ["","NO_TOOL_CALL","TERMINAL_STEP_TYPE","INJECTED_RESPONSE"].contains(reason)
                else { return nil }
                kind = .complete
            }
        default: return nil
        }
        let title = !titles ? "" : (!label.isEmpty ? label : first(
            "conversation_title","thread_title","session_title","conversationTitle","threadTitle","sessionTitle"))
        var id = kind == .attention ? first("tool_use_id","toolUseId","event_id","eventId") :
            first("turn_id","turnId","prompt_id","event_id","eventId")
        if id.isEmpty, let index = fields["lastUserInputStepIndex"] as? Int, (0..<Int(Int32.max)).contains(index), !conversation.isEmpty {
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
    init() {}
    init(defaults: UserDefaults) {
        enabled = defaults.bool(forKey: "AgentVoice.Enabled")
        titles = !defaults.bool(forKey: "AgentVoice.HideTitles")
        attention = !defaults.bool(forKey: "AgentVoice.SkipAttention")
        automatic = defaults.bool(forKey: "AgentVoice.Automatic")
    }
    func save(_ defaults: UserDefaults) {
        defaults.set(enabled, forKey: "AgentVoice.Enabled")
        defaults.set(!titles, forKey: "AgentVoice.HideTitles")
        defaults.set(!attention, forKey: "AgentVoice.SkipAttention")
        defaults.set(automatic, forKey: "AgentVoice.Automatic")
    }
    func accepts(_ item: AgentVoiceEvent) -> Bool {
        enabled && (attention || item.event != .attention)
    }
}

struct AgentVoiceRecent {
    private var seen: [(AgentVoiceEvent, TimeInterval)] = []
    mutating func accept(_ item: AgentVoiceEvent, now: TimeInterval) -> Bool {
        seen.removeAll { now - $0.1 > 120 }
        if seen.contains(where: { other, time in
            guard other.agent == item.agent, other.event == item.event else { return false }
            if item.id.hasPrefix("session:") || other.id.hasPrefix("session:") {
                let a = item.id.hasPrefix("session:") ? item.id : other.id
                let b = item.id.hasPrefix("session:") ? other.id : item.id
                if a == b { return now - time < 2.2 }
                guard !b.hasPrefix("session:"), let session = a.dropFirst(8).split(separator:":").first else { return false }
                return now - time < 5 && b.hasPrefix(String(session) + ":")
            }
            if !other.id.isEmpty && !item.id.isEmpty { return item.id == other.id }
            return item.title == other.title && now - time < 2.2
        }) { return false }
        if seen.count == 128 { seen.removeFirst() }
        seen.append((item,now))
        return true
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
    private var recent = AgentVoiceRecent()
    private var receive: (([AgentVoiceEvent], String?) -> Void)?

    func update(_ next: AgentVoicePreferences, receive: @escaping ([AgentVoiceEvent], String?) -> Void) {
        queue.async {
            if !next.enabled { self.reset(); return }
            self.receive = receive
            self.lastState = ""
            if self.preferences.titles && !next.titles { self.recent = AgentVoiceRecent() }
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
                timer.schedule(deadline:.now() + .milliseconds(1500),repeating:.milliseconds(1500),leeway:.milliseconds(150))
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
        recent = AgentVoiceRecent()
        preferences = AgentVoicePreferences()
        receive = nil
    }
    func stop() { queue.sync { reset() } }

    private func check() {
        var items = inbox?.take() ?? []
        var state = "等待本机接入的智能体发送事件。"
        if preferences.automatic {
            if database == nil { database = oh_agents_open(NSHomeDirectory()) }
            var agent = [CChar](repeating:0,count:32), event = agent
            var title = [CChar](repeating:0,count:512), id = [CChar](repeating:0,count:160)
            state = "正在识别本机任务。"
            for _ in 0..<12 {
                let code = oh_agents_poll(database, preferences.titles ? 1 : 0, &agent, &event, &title, &id)
                if code < 0 { state = "未发现兼容应用，可通过命令接入。"; break }
                guard code == 1 else { break }
                if let item = AgentVoiceEvent(agent:String(cString:agent), event:String(cString:event),
                                              title:String(cString:title), id:String(cString:id)) {
                    items.append(item)
                }
            }
        }
        if inbox == nil { state = "无法打开本机事件目录，请检查访问权限。" }
        deliver(items, status:state)
    }

    private func deliver(_ items: [AgentVoiceEvent], status: String? = nil) {
        guard let receive else { return }
        let now = ProcessInfo.processInfo.systemUptime
        var batch = [AgentVoiceEvent]()
        for item in items where preferences.accepts(item) {
            if recent.accept(item,now:now) && batch.count < 12 { batch.append(item) }
        }
        let change = status == lastState ? nil : status
        if let change { lastState = change }
        guard !batch.isEmpty || change != nil else { return }
        let delivery = batch
        DispatchQueue.main.async { receive(delivery,change) }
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
    private var queued = 0
    var onStatus: ((String) -> Void)?
    private(set) var status = "仅在这台 Mac 上使用系统语音。" {
        didSet { onStatus?(status) }
    }

    func start() {
        #if !HUB_PREVIEW
        if preferences.enabled { configure() }
        #endif
    }

    func update(_ change: (inout AgentVoicePreferences) -> Void) {
        var next = preferences
        change(&next)
        guard next != preferences else { return }
        preferences = next
        #if !HUB_PREVIEW
        preferences.save(.standard)
        #endif
        configure()
    }

    private func configure() {
        generation &+= 1
        cancelSpeech()
        status = preferences.enabled ? "等待本机任务。" : "仅在这台 Mac 上使用系统语音。"
        #if !HUB_PREVIEW
        let expected = generation
        worker.update(preferences) { [weak self] items, state in
            guard let self, self.generation == expected, self.preferences.enabled else { return }
            if let state { self.status = state }
            for item in items where self.preferences.accepts(item) {
                self.speak(item.phrase(titles:self.preferences.titles))
            }
        }
        #endif
    }

    func test() {
        guard let example = AgentVoiceEvent(agent:"codex", event:"complete", title:"OrbitHub") else { return }
        speak(example.phrase(titles:preferences.titles))
    }

    private func speak(_ phrase: String) {
        #if HUB_PREVIEW
        previewPhrase = phrase
        #else
        guard queued < 12 else { return }
        guard let voice = AVSpeechSynthesisVoice(language:"zh-CN") else {
            status = "请在系统设置中添加中文朗读声音。"
            return
        }
        if synthesizer == nil {
            synthesizer = AVSpeechSynthesizer()
            synthesizer?.delegate = self
        }
        let utterance = AVSpeechUtterance(string:phrase)
        utterance.voice = voice
        queued += 1
        synthesizer?.speak(utterance)
        #endif
    }

    private func cancelSpeech() {
        synthesizer?.delegate = nil
        _ = synthesizer?.stopSpeaking(at:.immediate)
        synthesizer = nil
        queued = 0
    }

    func stop() {
        generation &+= 1
        cancelSpeech()
        worker.stop()
    }

    private func released(_ source: AVSpeechSynthesizer) {
        DispatchQueue.main.async { [weak self, weak source] in
            guard let self, let source, self.synthesizer === source else { return }
            self.queued = max(0,self.queued - 1)
        }
    }

    func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didFinish utterance: AVSpeechUtterance) {
        released(synthesizer)
    }
    func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didCancel utterance: AVSpeechUtterance) {
        released(synthesizer)
    }
}
