// Invoked only by mac-legacy-update.sh against its isolated v3.0.0 upgrade.
// The test build replaces /usr/bin/open and skips waiting for its own PID.
import Foundation

@main
struct MigrationTest {
    static func main() throws {
        let env = ProcessInfo.processInfo.environment
        let dir = URL(fileURLWithPath: env["TEST_DEST"]!).deletingLastPathComponent()
        let current = dir.appendingPathComponent("MonitorInput.app")
        let target = dir.appendingPathComponent("OrbitHub.app")
        let fm = FileManager.default
        let legacy = Bundle(url: current)!
        let other = dir.appendingPathComponent("User's Custom Name.app")
        let customDestination = try Update.destination(for: other)
        precondition(customDestination == other)
        for path in ["/Volumes/OrbitHub/MonitorInput.app", "/tmp/AppTranslocation/Test/MonitorInput.app"] {
            do {
                _ = try Update.destination(for: URL(fileURLWithPath: path))
                fatalError("Unexpected migration from transient install")
            } catch is Update.Failed {}
        }
        // Both a real directory and a dangling symlink reserve the name.
        for link in [false, true] {
            if link {
                try fm.createSymbolicLink(at: target, withDestinationURL: other)
            } else {
                try fm.createDirectory(at: target, withIntermediateDirectories: false)
            }
            do {
                _ = try Update.migrateLegacyUpdate(legacy)
                fatalError("Migration ignored a conflicting name")
            } catch is Update.Failed {}
            try fm.removeItem(at: target)
        }
        let rollback = try Update.migrateLegacyUpdate(legacy)!
        rollback.waitUntilExit()
        precondition(rollback.terminationStatus == 1)
        precondition(fm.isExecutableFile(atPath: current.appendingPathComponent("Contents/MacOS/MonitorInput").path))
        precondition(!fm.fileExists(atPath: target.path))
        let log = URL(fileURLWithPath: env["TEST_OPENED"]!)
        let result = try String(contentsOf: log, encoding: .utf8)
        precondition(result == "recovered\n")
        let migration = try Update.migrateLegacyUpdate(legacy)!
        migration.waitUntilExit()
        precondition(migration.terminationStatus == 0)
        let names = try fm.contentsOfDirectory(atPath: dir.path)
        precondition(names == ["OrbitHub.app"])
        let standard = Bundle(url: target)!
        let retry = try Update.migrateLegacyUpdate(standard)
        precondition(retry == nil)
        let opened = try String(contentsOf: log, encoding: .utf8)
        precondition(opened == "opened\n")
        print("OrbitHub migration passed: protected existing paths, rolled back a failed launch, installed once.")
    }
}
