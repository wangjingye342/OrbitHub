// swiftc macos/Sources/Update.swift tests/mac-update.swift -o update-test
// No installation or extraction. --online checks the normal route, --live forces the fallback.
import Foundation
import CryptoKit
import Security

@main
struct UpdateTests {
    static let info = Update.Info(tag: "v3.0.0-beta.10")!
    static let metadata = Data((info.tag + "\n").utf8)
    static let cdnRoot = "https://release-assets.githubusercontent.com/github-production-release-asset/"
    static let cdnPath = "1510269644/ab17805a-85a2-4c8f-abfb-223cb7494bdb"

    static func reply(_ request: URLRequest, _ status: Int, _ data: Data = Data(),
                      _ headers: [String: String] = [:]) -> Update.Reply {
        (data, HTTPURLResponse(url: request.url!, statusCode: status, httpVersion: "HTTP/1.1",
                               headerFields: headers)!)
    }

    static func mustFail(_ work: () async throws -> Void) async {
        do {
            try await work()
            fatalError("Unexpected successful update request")
        } catch {}
    }

    static func testVersions() throws {
        let stable31 = Update.Info(tag: "v3.1.0")!
        precondition(stable31.newer(than:"3.0.2") && stable31.newer(than:"3.1.0-beta.1"))
        precondition(!stable31.newer(than:"3.1.0") && stable31.filename == "OrbitHub-3.1.0-macOS.zip")
        let stable = Update.Info(tag: "v3.0.0")!
        precondition(stable.newer(than: info.version))
        precondition(!info.newer(than: stable.version))
        precondition(info.newer(than: "3.0.0-beta.2"))
        precondition(!info.newer(than: "3.0.0-beta.100"))
        precondition(!info.newer(than: "3.0.0-beta.10"))
        precondition(!info.newer(than: "3.0.1-beta.1"))
        precondition(info.newer(than: "2.99.99"))
        precondition(!info.newer(than: "3.0"))
        for suffix in ["","\n","\r\n"] {
            precondition(Update.Info(channel: Data((info.tag + suffix).utf8))?.version == info.version)
        }
        for bad in ["", "3.0.0", "v3.0", "v3.0.1.2", "v3.00.1", "v03.0.0", "v3.０.0",
                    "v3.0.0-beta.0", "v3.0.0-beta.01", "v3.0.0-beta.-1", "v3.0.0-beta.",
                    "v3.0.0-beta.1000000000", "v3.0.0-rc.1", "v3.0.0-beta.1-beta.2", "v3.0.0+build",
                    "v3.0.0/", "v3.0.0?x", "v3.0.0#y", "v3.0.0\0", "v3.0.0\nv3.0.1",
                    "v3.0.0\n\n", " v3.0.0", "v3.0.0 ", "https://example.org/v3.0.0"] {
            precondition(Update.Info(channel: Data(bad.utf8)) == nil)
        }
        var fields = ["CFBundleIdentifier":"cn.monitorinput.switcher", "CFBundleExecutable":"OrbitHub",
                      "CFBundleName":"OrbitHub", "CFBundleDisplayName":"OrbitHub",
                      "CFBundleShortVersionString":"3.0.0", "CFBundleVersion":"3.0.0b10",
                      "OrbitHubReleaseVersion":info.version]
        precondition(info.matches(bundle:fields) && !stable.matches(bundle:fields))
        for key in fields.keys {
            var altered = fields
            altered[key] = "unknown"
            precondition(!info.matches(bundle:altered))
        }
        fields["CFBundleVersion"] = "3.0.0"
        fields["OrbitHubReleaseVersion"] = "3.0.0"
        precondition(stable.matches(bundle:fields))
        let team = ["OrbitHubSigningTeam": "ABCDEF1234"]
        let local = try Update.signingRequirement(current: [:], incoming: [:])
        precondition(local == nil)
        for current in [[:], team] {
            let rule = try Update.signingRequirement(current: current, incoming: team)!
            precondition(rule.contains("cn.monitorinput.switcher") && rule.contains("anchor apple generic")
                         && rule.contains("100.6.1.13") && rule.contains("ABCDEF1234"))
        }
        // Exercise the actual Security.framework functions on signed OS
        // tools. Never install anything or request an app privacy grant.
        let known = URL(fileURLWithPath:"/usr/bin/true")
        let other = URL(fileURLWithPath:"/usr/bin/false")
        let missing = known.appendingPathComponent("not-a-bundle")
        let token = Update.identityToken(at:known)
        precondition(token != nil && token == Update.identityToken(at:known))
        precondition(token != Update.identityToken(at:other) && Update.identityToken(at:missing) == nil)
        let baseRule = "anchor apple"
        let transition = try Update.preservingIdentity(baseRule,source:missing,signed:false)
        precondition(transition == baseRule)
        for (url, rule) in [(missing,Optional(baseRule)),(known,nil)] {
            do {
                _ = try Update.preservingIdentity(rule,source:url,signed:true)
                fatalError("Lost the installed identity during an upgrade")
            } catch is Update.Failed {}
        }
        let combined = try Update.preservingIdentity(baseRule,source:known,signed:true)!
        var requirement: SecRequirement?
        precondition(SecRequirementCreateWithString(combined as CFString,[],&requirement) == errSecSuccess)
        func accepts(_ url:URL) -> Bool {
            var code: SecStaticCode?
            return SecStaticCodeCreateWithPath(url as CFURL,[],&code) == errSecSuccess &&
                SecStaticCodeCheckValidity(code!,[],requirement) == errSecSuccess
        }
        precondition(accepts(known) && !accepts(other))
        for invalid in ["", "ABCDEF123X", "ABCDEF1234\n", "ABCDEF12'4", "ABCDEF123", "abcdef1234"] {
            do {
                let incoming = invalid.isEmpty ? [:] : ["OrbitHubSigningTeam": invalid]
                _ = try Update.signingRequirement(current: team, incoming: incoming)
                fatalError("Accepted a change of signing identity")
            } catch is Update.Failed {}
        }
        // Run from the repository root in CI. The standalone test also
        // remains usable after distributing the executable on its own.
        let source = URL(fileURLWithPath:"macos/Info.plist")
        if FileManager.default.fileExists(atPath:source.path) {
            let data = try Data(contentsOf:source)
            let plist = try PropertyListSerialization.propertyList(from:data, options:[], format:nil) as! [String:Any]
            let version = plist["OrbitHubReleaseVersion"] as! String
            precondition(Update.Info(tag:"v" + version)?.matches(bundle:plist) == true)
        }
    }

    static func testDiscovery(_ defaults: UserDefaults) async throws {
        precondition(Update.channel.absoluteString ==
            "https://raw.githubusercontent.com/wangjingye342/OrbitHub/main/channels/beta.txt")
        precondition(Update.api.absoluteString ==
            "https://api.github.com/repos/wangjingye342/OrbitHub/contents/channels/beta.txt?ref=main")
        let primary = Update.Client(defaults: defaults, transport: { request, limit in
            precondition(request.url == Update.channel && limit == 64)
            precondition(request.value(forHTTPHeaderField:"Cache-Control") == "no-cache")
            return reply(request, 200, metadata)
        })
        let newer = try await primary.check(current: "3.0.0-beta.9")
        precondition(newer?.zip.absoluteString ==
            "https://github.com/wangjingye342/OrbitHub/releases/download/v3.0.0-beta.10/OrbitHub-3.0.0-beta.10-macOS.zip")
        precondition(newer?.checksums.absoluteString ==
            "https://github.com/wangjingye342/OrbitHub/releases/download/v3.0.0-beta.10/SHA256SUMS.txt")
        let same = try await primary.check(current: info.version)
        let older = try await primary.check(current: "3.0.0")
        precondition(same == nil && older == nil)
        await mustFail { _ = try await primary.check(current: "broken") }
        await mustFail { _ = try await primary.verifiedArchive(info, current: info.version) }
        await mustFail { _ = try await primary.verifiedArchive(info, current: "3.0.0") }

        for status in [0, 200, 302, 403, 429, 502] {
            var calls = [URL]()
            let client = Update.Client(defaults: defaults, transport: { request, limit in
                calls.append(request.url!)
                if request.url == Update.channel {
                    if status == 0 { throw URLError(.timedOut) }
                    return reply(request, status, Data("<html>offline</html>".utf8),
                                 ["Location":"https://example.org/tag"])
                }
                precondition(request.url == Update.api && limit == 64)
                precondition(request.value(forHTTPHeaderField:"Accept") == "application/vnd.github.raw+json")
                return reply(request, 200, Data("v3.0.0\r\n".utf8))
            })
            let latest = try await client.check(current: info.version)
            precondition(latest?.version == "3.0.0" && calls == [Update.channel, Update.api])
        }
        for status in [200, 301, 404] {
            let client = Update.Client(defaults: defaults, transport: { request, _ in
                precondition(request.url == Update.channel || request.url == Update.api)
                return reply(request, status, Data("v3.1.1\nv3.1.2".utf8), ["Location":"https://example.org"])
            })
            await mustFail { _ = try await client.check(current: "0.0.0") }
        }
        let offline = Update.Client(defaults: defaults, transport: { _, _ in throw URLError(.notConnectedToInternet) })
        await mustFail { _ = try await offline.check(current: "2.4.0") }
    }

    static func testRateLimits(_ defaults: UserDefaults) async throws {
        var clock = Date(timeIntervalSince1970: 1_900_000_000)
        for status in [403, 429] {
            let headers = status == 403 ? ["X-RateLimit-Reset": String(Int(clock.timeIntervalSince1970) + 120)]
                                       : ["Retry-After": "120"]
            var calls = [URL]()
            let transport: Update.Fetch = { request, _ in
                calls.append(request.url!)
                if request.url == Update.channel { return reply(request, 503) }
                precondition(request.url == Update.api)
                if calls.count == 2 { return reply(request, status, Data(), headers) }
                return reply(request, 200, metadata)
            }
            for seconds in [0, 119] {
                clock.addTimeInterval(TimeInterval(seconds))
                let client = Update.Client(defaults: defaults, now: { clock }, transport: transport)
                await mustFail { _ = try await client.check(current:"2.9.9") }
            }
            let raw = Update.Client(defaults: defaults, now: { clock }, transport: { request, _ in
                precondition(request.url == Update.channel)
                return reply(request, 200, metadata)
            })
            let stillAvailable = try await raw.check(current:"2.9.9")
            precondition(stillAvailable?.version == info.version)
            clock.addTimeInterval(1)
            let client = Update.Client(defaults: defaults, now: { clock }, transport: transport)
            let afterPause = try await client.check(current:"2.9.9")
            precondition(afterPause?.version == info.version)
            precondition(calls == [Update.channel, Update.api, Update.channel, Update.channel, Update.api])
        }
    }

    static func testDownload(_ defaults: UserDefaults) async throws {
        // A tiny ZIP fixture with a single placeholder entry.
        let zip = Data(base64Encoded: "UEsDBBQAAAAAAIaEmF0N2lBSBQAAAAUAAAAhAAAATW9uaXRvcklucHV0LmFwcC9Db250ZW50cy92ZXJzaW9uMi41LjBQSwECFAAUAAAAAACGhJhdDdpQUgUAAAAFAAAAIQAAAAAAAAAAAAAAgAEAAAAATW9uaXRvcklucHV0LmFwcC9Db250ZW50cy92ZXJzaW9uUEsFBgAAAAABAAEATwAAAEQAAAAAAA==")!
        let digest = SHA256.hash(data: zip).map { String(format: "%02x", $0) }.joined()
        let line = "\(digest)  \(info.filename)\n"
        let sums = Data(line.utf8)
        let cdn = URL(string: cdnRoot + cdnPath + "?token=x%2By")!
        var calls = [URL]()
        let valid = Update.Client(defaults: defaults, transport: { request, _ in
            calls.append(request.url!)
            if request.url == info.checksums { return reply(request, 200, sums) }
            if request.url == info.zip { return reply(request, 302, Data(), ["Location": cdn.absoluteString]) }
            precondition(request.url == cdn)
            return reply(request, 200, zip)
        })
        let bytes = try await valid.verifiedArchive(info, current: "2.4.0")
        precondition(bytes == zip && calls == [info.checksums, info.zip, cdn])
        for malformed in ["", "<html>Error</html>", "\(digest)  other.zip", line + line,
                          "xyz  \(info.filename)", String(repeating: "a", count: 65537)] {
            let client = Update.Client(defaults: defaults, transport: { request, _ in
                precondition(request.url == info.checksums)
                return reply(request, 200, Data(malformed.utf8))
            })
            await mustFail { _ = try await client.verifiedArchive(info, current: "2.4.0") }
        }
        for location in ["https://example.org/file", "http://release-assets.githubusercontent.com/file",
                         "https://release-assets.githubusercontent.com@evil.invalid/file",
                         "https://release-assets.githubusercontent.com.evil.invalid/file",
                         cdnRoot + "other/asset", cdnRoot + cdnPath + "/extra", cdnRoot + cdnPath + "#fragment",
                         cdnRoot + cdnPath.replacingOccurrences(of:"1510269644",with:"1510269645"),
                         cdnRoot + cdnPath.replacingOccurrences(of:"/",with:"%2F"),
                         cdnRoot + cdnPath.replacingOccurrences(of:"ab17805a",with:"invalid0"),
                         cdnRoot.replacingOccurrences(of:".com/",with:".com:8443/") + cdnPath] {
            let client = Update.Client(defaults: defaults, transport: { request, _ in
                precondition(request.url == info.checksums)
                return reply(request, 302, Data(), ["Location": location])
            })
            await mustFail { _ = try await client.verifiedArchive(info, current: "2.4.0") }
        }
        for status in [200, 404] {
            let client = Update.Client(defaults: defaults, transport: { request, _ in
                if request.url == info.checksums { return reply(request, 200, sums) }
                precondition(request.url == info.zip)
                return reply(request, status, status == 200 ? zip + Data([1]) : zip)
            })
            await mustFail { _ = try await client.verifiedArchive(info, current: "2.4.0") }
        }
    }

    // Live checks run on hosted Macs. Identify the failing hop without
    // writing any signed download URLs, query strings or bodies to CI logs.
    static func tracedFetch(_ request: URLRequest, limit: Int) async throws -> Update.Reply {
        let url = request.url!
        let step = url == Update.channel ? "channel" : url == Update.api ? "api"
                 : url.host == "github.com" ? url.lastPathComponent : "release CDN"
        func trace(_ line: String) {
            FileHandle.standardError.write(Data("Update check [\(step)] \(line)\n".utf8))
        }
        let output: Update.Reply
        do { output = try await Update.fetch(request, limit: limit) }
        catch {
            trace("transport error \((error as NSError).domain) code \((error as NSError).code)")
            throw error
        }
        let response = output.response
        trace("HTTP \(response.statusCode), \(output.data.count) bytes, URL matched \(url == response.url)")
        if url == Update.channel || url == Update.api {
            trace("tag \(Update.Info(channel:output.data)?.tag ?? "unavailable")")
        }
        if let location = response.value(forHTTPHeaderField: "Location") {
            let parts = URLComponents(string:location)
            let path = parts?.percentEncodedPath.split(separator:"/") ?? []
            trace("redirect round trip \(parts?.url?.absoluteString == location), repository matched \(path.count == 3 && path[1] == Update.repositoryID)")
        }
        return output
    }

    static func main() async throws {
        let suite = "OrbitHub.UpdateTests." + UUID().uuidString
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }
        let fallback = CommandLine.arguments.contains("--live")
        if fallback || CommandLine.arguments.contains("--online") {
            let client = Update.Client(defaults: defaults, transport: { request, limit in
                if fallback && request.url == Update.channel { return reply(request, 503) }
                return try await tracedFetch(request, limit: limit)
            })
            guard let latest = try await client.check(current: "0.0.0") else { fatalError("No release") }
            if CommandLine.arguments.count > 2 {
                precondition(latest.tag == CommandLine.arguments[2], "Unexpected version on beta channel")
            }
            let bytes = try await client.verifiedArchive(latest, current: "0.0.0")
            print("Verified \(latest.filename) (\(bytes.count) bytes) via \(fallback ? "fallback" : "normal route"). No installation.")
            return
        }
        try testVersions()
        try await testDiscovery(defaults)
        try await testRateLimits(defaults)
        try await testDownload(defaults)
        print("Mac update channel and integrity tests passed")
    }
}
