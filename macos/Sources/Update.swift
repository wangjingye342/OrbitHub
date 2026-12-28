// GitHub's latest-release endpoint omits prereleases. Read a single
// validated tag from the update channel, never an arbitrary download URL.
import Foundation
import CryptoKit
import Security
import Darwin

enum Update {
    static let repo = "wangjingye342/OrbitHub"
    static let repositoryID = "1510269644"
    static let channel = URL(string: "https://raw.githubusercontent.com/\(repo)/main/channels/beta.txt")!
    static let api = URL(string: "https://api.github.com/repos/\(repo)/contents/channels/beta.txt?ref=main")!
    static let client = Client()

    struct Failed: LocalizedError {
        let message: String
        var errorDescription: String? { message }
    }

    struct Info {
        let version: String
        let core: String
        let beta: Int?
        private let components: [Int]
        var tag: String { "v" + version }
        var filename: String { "OrbitHub-\(version)-macOS.zip" }
        private var base: String { "https://github.com/\(repo)/releases/download/\(tag)/" }
        var zip: URL { URL(string: base + filename)! }
        var checksums: URL { URL(string: base + "SHA256SUMS.txt")! }

        init?(tag: String) {
            guard tag.first == "v", tag.utf8.count <= 48 else { return nil }
            let value = String(tag.dropFirst())
            let parts = value.components(separatedBy: "-beta.")
            guard parts.count == 1 || parts.count == 2 else { return nil }
            let digits = parts[0].components(separatedBy: ".")
            guard digits.count == 3 else { return nil }
            func number(_ field: String) -> Int? {
                guard (1...9).contains(field.utf8.count),
                      field == "0" || field.first != "0",
                      field.utf8.allSatisfy({ (48...57).contains($0) }) else { return nil }
                return Int(field)
            }
            let xyz = digits.compactMap(number)
            guard xyz.count == 3 else { return nil }
            if parts.count == 2 {
                guard let n = number(parts[1]), n > 0 else { return nil }
                beta = n
            } else { beta = nil }
            components = xyz
            core = parts[0]
            version = value
        }

        init?(channel data: Data) {
            var bytes = data
            if bytes.last == 10 {
                bytes.removeLast()
                if bytes.last == 13 { bytes.removeLast() }
            }
            guard let text = String(data: bytes, encoding: .ascii) else { return nil }
            self.init(tag: text)
        }

        func newer(than current: String) -> Bool {
            guard let old = Info(tag: "v" + current) else { return false }
            if components != old.components { return old.components.lexicographicallyPrecedes(components) }
            // A stable release supersedes every beta of its core version.
            return (beta ?? Int.max) > (old.beta ?? Int.max)
        }

        func matches(bundle metadata: [String: Any]) -> Bool {
            let build = core + (beta.map { "b\($0)" } ?? "")
            return metadata["CFBundleIdentifier"] as? String == "cn.monitorinput.switcher"
                && metadata["CFBundleName"] as? String == "OrbitHub"
                && metadata["CFBundleDisplayName"] as? String == "OrbitHub"
                && metadata["CFBundleExecutable"] as? String == "OrbitHub"
                && metadata["OrbitHubLegacyUpdate"] == nil
                && metadata["CFBundleShortVersionString"] as? String == core
                && metadata["CFBundleVersion"] as? String == build
                && metadata["OrbitHubReleaseVersion"] as? String == version
        }
    }

    static var currentVersion: String {
        let bundle = Bundle.main
        return (bundle.object(forInfoDictionaryKey: "OrbitHubReleaseVersion") as? String)
            ?? (bundle.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String) ?? "0.0.0"
    }

    // Use the same designated requirement macOS evaluates across updates.
    // Only a digest is saved with a user-entered checklist note. It never
    // authorizes access or replaces a signature or system permission check.
    static func requirement(at url: URL) -> SecRequirement? {
        var code: SecStaticCode?
        var requirement: SecRequirement?
        guard SecStaticCodeCreateWithPath(url as CFURL, [], &code) == errSecSuccess,
              let code, SecCodeCopyDesignatedRequirement(code, [], &requirement) == errSecSuccess else { return nil }
        return requirement
    }

    static func identityToken(at url: URL) -> String? {
        var binary: CFData?
        guard let requirement = requirement(at: url),
              SecRequirementCopyData(requirement, [], &binary) == errSecSuccess,
              let binary else { return nil }
        return Data(SHA256.hash(data: binary as Data)).base64EncodedString()
    }

    static let currentIdentity = identityToken(at: Bundle.main.bundleURL)

    // A new release can keep the team but change its signing identifier or
    // requirements. Check the installed app's actual DR as well as the team
    // rule on both the extracted archive and the final staged copy.
    static func preservingIdentity(_ rule: String?, source: URL, signed: Bool) throws -> String? {
        guard signed else { return rule } // A temporary signature is per build.
        var text: CFString?
        guard let rule, let original = requirement(at: source),
              SecRequirementCopyString(original, [], &text) == errSecSuccess,
              let text, CFStringGetLength(text) > 0 else {
            throw Failed(message: "无法核对当前应用的签名身份，已保留当前版本。")
        }
        return "(\(rule)) and (\(text))"
    }

    // Inspect each Location ourselves, including the asset CDN handoff.
    private final class DirectOnly: NSObject, URLSessionTaskDelegate {
        func urlSession(_ session: URLSession, task: URLSessionTask,
                        willPerformHTTPRedirection response: HTTPURLResponse,
                        newRequest request: URLRequest,
                        completionHandler: @escaping (URLRequest?) -> Void) {
            completionHandler(nil)
        }
    }

    private static let session: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.httpShouldSetCookies = false
        config.urlCache = nil
        config.timeoutIntervalForResource = 60
        return URLSession(configuration: config, delegate: DirectOnly(), delegateQueue: nil)
    }()

    typealias Reply = (data: Data, response: HTTPURLResponse)
    typealias Fetch = (URLRequest, Int) async throws -> Reply

    static func fetch(_ request: URLRequest, limit: Int) async throws -> Reply {
        // Read the original status and Location even on a bodyless redirect.
        if request.url?.host == "github.com" || request.url == api || request.url == channel {
            let (stream, response) = try await session.bytes(for: request)
            defer { stream.task.cancel() }
            guard let http = response as? HTTPURLResponse else { throw invalidResponse }
            guard http.statusCode == 200 else { return (Data(), http) }
            var data = Data()
            for try await byte in stream {
                guard data.count < limit else { throw invalidResponse }
                data.append(byte)
            }
            return (data, http)
        }
        // Download CDN assets to disk and bound their size before reading.
        let (file, response) = try await session.download(for: request)
        defer { try? FileManager.default.removeItem(at: file) }
        guard let http = response as? HTTPURLResponse else { throw invalidResponse }
        guard http.statusCode == 200 else { return (Data(), http) }
        let size = try file.resourceValues(forKeys: [.fileSizeKey]).fileSize
        guard let size, size > 0, size <= limit else { throw invalidResponse }
        return (try Data(contentsOf: file), http)
    }

    private static let invalidResponse = Failed(message: "GitHub 返回的更新信息无效，请稍后重试。")
    private static let invalidChecksum = Failed(message: "更新包校验失败，已停止安装。请稍后重试。")

    final class Client {
        private let defaults: UserDefaults
        private let now: () -> Date
        private let transport: Fetch
        private let pausedUntil = "OrbitHub.Update.ContentsRetryDate"
        private let redirects = [301, 302, 303, 307, 308]

        init(defaults: UserDefaults = .standard, now: @escaping () -> Date = Date.init,
             transport: @escaping Fetch = Update.fetch) {
            self.defaults = defaults
            self.now = now
            self.transport = transport
        }

        private func get(_ url: URL, limit: Int) async throws -> Reply {
            var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData,
                                     timeoutInterval: (url == api || url == channel) ? 8 : 20)
            request.setValue("OrbitHub/\(currentVersion)", forHTTPHeaderField: "User-Agent")
            if url == api { request.setValue("application/vnd.github.raw+json", forHTTPHeaderField: "Accept") }
            if url == api || url == channel { request.setValue("no-cache", forHTTPHeaderField: "Cache-Control") }
            let reply = try await transport(request, limit)
            guard reply.response.url == url, reply.data.count <= limit else { throw invalidResponse }
            return reply
        }

        private func pauseAPI(_ response: HTTPURLResponse) {
            let start = now().timeIntervalSince1970
            var until = Double(response.value(forHTTPHeaderField: "X-RateLimit-Reset") ?? "") ?? 0
            if let retry = response.value(forHTTPHeaderField: "Retry-After") {
                if let seconds = Int(retry), seconds >= 0 {
                    until = max(until, start + Double(seconds))
                } else {
                    let format = DateFormatter()
                    format.locale = Locale(identifier: "en_US_POSIX")
                    format.timeZone = TimeZone(secondsFromGMT: 0)
                    format.dateFormat = "EEE, dd MMM yyyy HH:mm:ss zzz"
                    if let date = format.date(from: retry) { until = max(until, date.timeIntervalSince1970) }
                }
            }
            defaults.set(until > start ? min(until, start + 86400) : start + 60, forKey: pausedUntil)
        }

        private func discover() async throws -> Info {
            if let result = try? await get(channel, limit: 64), result.response.statusCode == 200,
               let info = Info(channel: result.data) { return info }
            try Task.checkCancellation()
            guard defaults.double(forKey: pausedUntil) <= now().timeIntervalSince1970 else {
                throw Failed(message: "更新通道暂时不可用，GitHub 备用通道已限流。请稍后重试。")
            }
            let result = try await get(api, limit: 64)
            if [403, 429].contains(result.response.statusCode) { pauseAPI(result.response) }
            guard result.response.statusCode == 200, let info = Info(channel: result.data) else {
                throw invalidResponse
            }
            return info
        }

        // nil is reserved for a successful check with no newer release.
        func check(current: String) async throws -> Info? {
            guard Info(tag: "v" + current) != nil else { throw invalidResponse }
            let info = try await discover()
            return info.newer(than: current) ? info : nil
        }

        private func releaseAsset(_ raw: String) -> URL? {
            let hosts = ["release-assets.githubusercontent.com", "objects.githubusercontent.com",
                         "github-releases.githubusercontent.com"]
            guard let parts = URLComponents(string: raw), parts.scheme == "https",
                  let host = parts.host, hosts.contains(host), raw.hasPrefix("https://" + host + "/"),
                  parts.user == nil, parts.password == nil, parts.port == nil, parts.fragment == nil,
                  let destination = parts.url, destination.absoluteString == raw else { return nil }
            let path = parts.percentEncodedPath.components(separatedBy: "/")
            guard path.count == 4, path[0].isEmpty,
                  ["github-production-release-asset", "github-production-release-asset-2e65be"].contains(path[1]),
                  path[2] == repositoryID, path[3].utf8.count == 36,
                  let uuid = UUID(uuidString: path[3]), uuid.uuidString.lowercased() == path[3].lowercased()
            else { return nil }
            return destination
        }

        private func asset(_ url: URL, limit: Int) async throws -> Data {
            var reply = try await get(url, limit: limit)
            if redirects.contains(reply.response.statusCode) {
                guard let raw = reply.response.value(forHTTPHeaderField: "Location"),
                      let destination = releaseAsset(raw) else { throw invalidResponse }
                reply = try await get(destination, limit: limit)
            }
            guard reply.response.statusCode == 200, !reply.data.isEmpty,
                  reply.response.mimeType != "text/html" else { throw invalidResponse }
            return reply.data
        }

        private func checksum(_ data: Data, filename: String) throws -> String {
            guard let manifest = String(data: data, encoding: .utf8) else { throw invalidChecksum }
            var expected: String?
            for line in manifest.split(whereSeparator: { $0.isNewline }) {
                let fields = line.split(separator: " ")
                guard fields.count == 2, fields[0].utf8.count == 64,
                      fields[0].allSatisfy({ $0.isASCII && $0.isHexDigit }) else { throw invalidChecksum }
                if fields[1] == filename {
                    guard expected == nil else { throw invalidChecksum }
                    expected = fields[0].lowercased()
                }
            }
            guard let expected else { throw invalidChecksum }
            return expected
        }

        func verifiedArchive(_ info: Info, current: String) async throws -> Data {
            guard info.newer(than: current) else { throw Failed(message: "当前版本无需更新。") }
            let sums = try await asset(info.checksums, limit: 65_536)
            let expected = try checksum(sums, filename: info.filename)
            let bytes = try await asset(info.zip, limit: 64 * 1024 * 1024)
            guard bytes.starts(with: [0x50, 0x4b, 3, 4]),
                  bytes.suffix(65_557).range(of: Data([0x50, 0x4b, 5, 6])) != nil,
                  SHA256.hash(data: bytes).map({ String(format: "%02x", $0) }).joined() == expected
            else { throw invalidChecksum }
            return bytes
        }
    }

    // Only the v3.0.0 bridge carries the signed canonical archive. Never
    // scan Applications for old copies, or move any app other than our own.
    static func destination(for source: URL) throws -> URL {
        let path = source.standardizedFileURL.path
        guard !path.hasPrefix("/Volumes/"), !source.pathComponents.contains("AppTranslocation") else {
            throw Failed(message: "请先把 OrbitHub 从磁盘映像拖进「应用程序」再更新。")
        }
        guard source.lastPathComponent == "MonitorInput.app" else { return source }
        let target = source.deletingLastPathComponent().appendingPathComponent("OrbitHub.app", isDirectory: true)
        // lstat also sees dangling symlinks, which must not be replaced.
        var status = stat()
        guard lstat(target.path, &status) != 0, errno == ENOENT else {
            throw Failed(message: "同一目录已有 OrbitHub.app 或无法检查该位置，已保留原文件。请退出后在访达中确认两个应用的位置。")
        }
        return target
    }

    @discardableResult
    static func migrateLegacyUpdate(_ bundle: Bundle = .main) throws -> Process? {
        guard bundle.object(forInfoDictionaryKey: "OrbitHubLegacyUpdate") as? Bool == true,
              bundle.bundleIdentifier == "cn.monitorinput.switcher",
              bundle.object(forInfoDictionaryKey: "CFBundleExecutable") as? String == "MonitorInput",
              bundle.object(forInfoDictionaryKey: "CFBundleName") as? String == "OrbitHub",
              let version = bundle.object(forInfoDictionaryKey: "OrbitHubReleaseVersion") as? String,
              let info = Info(tag: "v" + version)
        else { return nil }
        let target = try destination(for: bundle.bundleURL)
        let archive = bundle.bundleURL.appendingPathComponent("Contents/Resources/OrbitHub.zip")
        return try apply(zip: Data(contentsOf: archive), source: bundle.bundleURL,
                         target: target, info: info)
    }

    // Normal updates run only after confirmation in Settings.
    static func install(_ info: Info) async throws {
        let source = Bundle.main.bundleURL
        let target = try destination(for: source)
        let bytes = try await client.verifiedArchive(info, current: currentVersion)
        _ = try apply(zip: bytes, source: source, target: target, info: info)
    }

    // Once a release has a Developer ID, never install a different team or an
    // ad-hoc build over it. A marker alone is not proof: verify the certificate
    // and identifier on the extracted app and again on the staged copy.
    static func signingRequirement(current: [String: Any], incoming: [String: Any]) throws -> String? {
        let key = "OrbitHubSigningTeam"
        if current[key] == nil && incoming[key] == nil { return nil }
        guard let team = incoming[key] as? String, team.utf8.count == 10,
              team.utf8.allSatisfy({ (48...57).contains($0) || (65...90).contains($0) }),
              current[key] == nil || current[key] as? String == team else {
            throw Failed(message: "更新包的签名团队与当前应用不符，已保留当前版本。")
        }
        return "identifier \"cn.monitorinput.switcher\" and anchor apple generic "
            + "and certificate 1[field.1.2.840.113635.100.6.2.6] exists "
            + "and certificate leaf[field.1.2.840.113635.100.6.1.13] exists "
            + "and certificate leaf[subject.OU] = \"\(team)\""
    }

    private static func apply(zip: Data, source: URL, target: URL, info: Info) throws -> Process {
        let fm = FileManager.default
        let work = fm.temporaryDirectory.appendingPathComponent("mi-update-\(UUID().uuidString)")
        try fm.createDirectory(at: work, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        var launched = false
        defer { if !launched { try? fm.removeItem(at: work) } }
        let local = work.appendingPathComponent("pkg.zip")
        try zip.write(to: local, options: .atomic)

        // ditto 比 unzip 靠谱：能保留符号链接、扩展属性和可执行位
        let ditto = Process()
        ditto.executableURL = URL(fileURLWithPath: "/usr/bin/ditto")
        ditto.arguments = ["-x", "-k", local.path, work.path]
        try ditto.run()
        ditto.waitUntilExit()
        guard ditto.terminationStatus == 0 else { throw simple("解压失败") }

        let newApp = work.appendingPathComponent("OrbitHub.app")
        guard let app = Bundle(url: newApp), let metadata = app.infoDictionary,
              info.matches(bundle: metadata),
              let executable = app.executableURL, fm.isExecutableFile(atPath: executable.path),
              executable.resolvingSymlinksInPath() == work.resolvingSymlinksInPath()
                  .appendingPathComponent("OrbitHub.app/Contents/MacOS/OrbitHub") else {
            throw simple("安装包中的应用或版本不匹配。")
        }
        guard let current = Bundle(url: source)?.infoDictionary else { throw simple("无法核对当前应用。") }
        let teamRule = try signingRequirement(current: current, incoming: metadata)
        let requirement = try preservingIdentity(teamRule, source: source, signed: current["OrbitHubSigningTeam"] != nil)
        let verify = Process()
        verify.executableURL = URL(fileURLWithPath: "/usr/bin/codesign")
        let signingOptions = requirement.map { ["-R", "=" + $0] } ?? []
        verify.arguments = ["--verify", "--deep", "--strict"] + signingOptions + [newApp.path]
        try verify.run()
        verify.waitUntilExit()
        guard verify.terminationStatus == 0 else { throw simple("应用签名校验失败。") }

        // Pass paths as positional arguments, including paths with "$" or
        // quotes. Keep the original bundle until the replacement launches.
        let script = work.appendingPathComponent("install.sh")
        let text = """
        #!/bin/sh
        PID="$1"
        CURRENT="$2"
        SOURCE="$3"
        WORK="$4"
        DEST="$6"
        NEW="$DEST.$5.new.app"
        OLD="$CURRENT.$5.old.app"
        while kill -0 "$PID" 2>/dev/null; do sleep 0.1; done
        occupied() { [ -e "$1" ] || [ -L "$1" ]; }
        move() { ! occupied "$2" && /bin/mv -n "$1" "$2" && ! occupied "$1"; }
        reopen() {
            /usr/bin/open "$1" --args --orbit-recovered
            exit 1
        }
        if occupied "$NEW" || occupied "$OLD"; then reopen "$CURRENT"; fi
        trap 'rm -rf "$NEW" "$WORK"' EXIT
        if [ "$DEST" != "$CURRENT" ] && occupied "$DEST"; then reopen "$CURRENT"; fi
        verify_staged() {
            if [ -n "$1" ]; then
                /usr/bin/codesign --verify --deep --strict -R "=$1" "$NEW"
            else
                /usr/bin/codesign --verify --deep --strict "$NEW"
            fi
        }
        if ! /usr/bin/ditto "$SOURCE" "$NEW" ||
           ! verify_staged "$7" ||
           ! move "$CURRENT" "$OLD"; then
            reopen "$CURRENT"
        fi
        restore() {
            if move "$OLD" "$CURRENT"; then reopen "$CURRENT"; fi
            reopen "$OLD"
        }
        if ! move "$NEW" "$DEST"; then restore; fi
        if ! /usr/bin/open "$DEST"; then
            if move "$DEST" "$NEW"; then restore; fi
            reopen "$OLD"
        fi
        rm -rf "$OLD"
        """
        try text.write(to: script, atomically: true, encoding: .utf8)
        try fm.setAttributes([.posixPermissions: 0o755], ofItemAtPath: script.path)

        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/sh")
        p.arguments = [script.path, String(ProcessInfo.processInfo.processIdentifier),
                       source.path, newApp.path, work.path, UUID().uuidString, target.path, requirement ?? ""]
        try p.run()
        launched = true
        return p
    }

    private static func simple(_ s: String) -> NSError {
        NSError(domain: "OrbitHub", code: 1, userInfo: [NSLocalizedDescriptionKey: s])
    }
}
