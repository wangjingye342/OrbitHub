#include "../shared/shelf_store.hpp"
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using shelf::Item;
using shelf::Store;
using std::string;

// One freshly created scratch folder. Never touch a real shelf, the network,
// pasteboard, settings, clock or application data.
struct Scratch {
    fs::path path;
    Scratch() {
        path = fs::temp_directory_path() / ("mi-shelf-test-" + std::to_string(std::random_device{}()));
        if (!fs::create_directory(path)) throw std::runtime_error("Can't create a fresh directory");
    }
    ~Scratch() {
        std::error_code e;
        fs::remove_all(path, e);
    }
};

string id(unsigned n) {
    auto value = std::to_string(n);
    return string(32 - value.size(), '0') + value;
}
string read(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    assert(file);
    return string(std::istreambuf_iterator<char>(file), {});
}
void write(const fs::path &path, const string &bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), std::streamsize(bytes.size()));
    assert(file);
}
uint64_t now() { return uint64_t(std::time(nullptr)); }
constexpr uint64_t week = 7 * 86400;
void checkProvenance(const fs::path &path) {
#ifdef _WIN32
    assert(read(fs::path(path.wstring() + L":Zone.Identifier")).find("ZoneId=3") != string::npos);
#else
    struct stat s{};
    assert(!stat(path.c_str(), &s) && (s.st_mode & 0777) == 0600);
    assert(getxattr(path.c_str(), "com.apple.quarantine", nullptr, 0, 0, 0) > 0);
#endif
}

int main() {
    for (auto bad : {"", ".", "..", "trailing.", "trailing ", "a/b", "a\\b", "name:stream",
                     "?", "CON.txt", "lPt1", "com0", "LPT².xls", "link.LNK", "go.url",
                     ".shelf-part", ".DS_Store", "desktop.ini", "\xc0\x80", "\xed\xa0\x80",
                     "\xf4\x90\x80\x80", "file\xe2\x80\xae.txt", "\t"}) assert(!shelf::validName(bad));
    assert(!shelf::validName(string(241, 'x')) && !shelf::validName(string("a\0b", 3)));
    assert(shelf::validName("周报 2026 📘.pdf") && shelf::validName(string(240, 'x')));

    Scratch temp;
    auto base = temp.path / "data" / "shelf";
    auto path = temp.path / fs::u8path("周报 2026 📘.pdf");
    auto root = base / id(0);
    Store first(root.u8string()), second((base / id(1)).u8string());
    assert(first.list().empty() && second.list().empty());
    string bytes(205111, '\0');
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = char(i * 13);
    write(path, bytes);
#ifndef _WIN32
    if (geteuid() != 0) {
        auto denied = temp.path / "denied.txt";
        write(denied, "private");
        assert(chmod(denied.c_str(), 0) == 0);
        assert(!first.ingest(id(1), denied.u8string()));
        assert(errno == EACCES || errno == EPERM);
        assert(chmod(denied.c_str(), 0600) == 0);
    }
    // Reject the Finder alias flag even if the extension looks ordinary.
    auto aliasFile = temp.path / "renamed.txt";
    write(aliasFile, "alias");
    uint8_t finderInfo[32]{};
    finderInfo[8] = 0x80;
    assert(!setxattr(aliasFile.c_str(), "com.apple.FinderInfo", finderInfo, sizeof finderInfo, 0, 0));
    assert(!first.ingest(id(1), aliasFile.u8string()));
#endif
    assert(!first.ingest(id(1), base.u8string()));
    assert(!first.ingest("../oops", path.u8string()));
    assert(!first.ingest(id(1), "relative.txt"));
    int checks = 0;
    assert(!first.ingest(id(1), path.u8string(), [&] { return ++checks < 3; }));
    assert(checks == 3 && first.list().empty() && !fs::exists(root / id(1)));
    assert(first.ingest(id(1), path.u8string()));
    assert(!first.ingest(id(1), path.u8string()));
    assert(first.list().size() == 1);
    auto item = first.list()[0];
    assert(item.size == bytes.size() && item.name == path.filename().u8string());
    assert(read(fs::u8path(item.path)) == bytes);
    write(path, "original");
    assert(read(fs::u8path(item.path)) == bytes);

    string sent;
    assert(first.send(id(1), [&](auto p, size_t n) {
        assert(n && n <= 65536);
        sent.append(reinterpret_cast<const char *>(p), n);
        return true;
    }));
    assert(sent == bytes);
    assert(!first.send(id(1), [](auto, auto) { return false; }));

    // Ignore the remote path field, retain the name, and never expose a
    // partial file. Exceptions or cancellation permit retrying the same ID.
    item.path = path.u8string();
    assert(!second.receive(item, [](auto, auto) { return false; }));
    assert(second.list().empty());
    try {
        second.receive(item, [](auto, auto) -> bool { throw 1; });
        assert(false);
    } catch (int) {}
    assert(second.list().empty());
    size_t offset = 0;
    assert(second.receive(item, [&](auto p, size_t n) {
        assert(n && n <= 65536 && offset + n <= sent.size());
        assert(!fs::exists(base / id(1) / item.id / path.filename()));
        std::memcpy(p, sent.data() + offset, n);
        offset += n;
        return true;
    }));
    assert(offset == bytes.size() && second.list().size() == 1);
    auto copy = fs::u8path(second.list()[0].path);
    assert(copy != path && read(copy) == bytes);
    checkProvenance(copy);
    Store restarted((base / id(1)).u8string());
    restarted.cleanup();
    assert(restarted.list().size() == 1 && read(copy) == bytes);

    // Removal is local to the staged copy, propagates once and wins over
    // delayed deliveries, even where an original was never present.
    assert(!second.remove(id(2)));
    assert(second.remove(id(1)) && !fs::exists(copy));
    assert(read(path) == "original");
    auto tomb = restarted.list()[0];
    assert(tomb.removed && tomb.id == id(1) && tomb.path.empty() && tomb.name.empty());
    assert(!second.receive(item, [](auto, auto) { return true; }));
    assert(second.tombstone(id(1), now() + 100) && restarted.list()[0].created == tomb.created);
    assert(second.tombstone(id(2), now()));
    assert(!second.ingest(id(2), path.u8string()));
    assert(!second.tombstone("bad", now()) && !second.tombstone(id(9), now() + 3600));
    assert(!second.tombstone(id(9), now() - week));
    assert(first.tombstone(tomb.id, tomb.created));
    assert(!fs::exists(root / item.id / path.filename()) && read(path) == "original");

    Item small{id(3), "file.txt", {}, 0, now(), false};
    assert(first.receive(small, {}));
    assert(first.send(small.id, {}));
    assert(first.receive(Item{id(4), small.name, {}, 0, now(), false}, {}));
    assert(first.list().size() == 3);
    assert(!first.receive(Item{id(5), "file.txt", {}, (2ull << 30) + 1, now(), false}, {}));
    assert(!first.receive(Item{id(5), "../escape.txt", {}, 0, now(), false}, {}));
    assert(!first.receive(Item{id(5), "file.txt", {}, 0, now() - week, false}, {}));

    // Neither later changes nor extra hard links authorize cleanup.
    auto edited = root / id(3) / small.name;
    write(edited, "edited");
    assert(!first.send(id(3), [](auto, auto) { return true; }));
    assert(first.remove(id(3)));
    auto linked = root / id(4) / small.name;
    fs::create_hard_link(linked, temp.path / "keep");
    assert(first.remove(id(4)));
    first.cleanup();
    assert(read(edited) == "edited" && fs::exists(linked) && fs::exists(temp.path / "keep"));
    auto foreign = root / id(99);
    fs::create_directory(foreign);
#ifndef _WIN32
    // Exercise a foreign directory even if the host has a restrictive umask.
    assert(chmod(foreign.c_str(), 0755) == 0);
#endif
    write(foreign / ".shelf-part", "other");
    first.cleanup();
    assert(read(foreign / ".shelf-part") == "other");
    assert(!first.ingest(id(99), path.u8string()));
    assert(first.ingest(id(100), path.u8string()));
    assert(first.remove(id(100)) && read(foreign / ".shelf-part") == "other");
    std::error_code ec;
    auto link = temp.path / "symbolic.txt";
    fs::create_symlink(path, link, ec);
    if (!ec) assert(!first.ingest(id(10), link.u8string()));
    auto alias = temp.path / "directory-link";
    fs::create_directory_symlink(root, alias, ec);
    if (!ec) {
        Store unsafe((alias / id(11)).u8string());
        assert(!unsafe.ingest(id(10), path.u8string()));
        assert(!fs::exists(root / id(11)));
    }

    // Expire a single almost-week-old object and tombstone with real time.
    Store local((base / "local").u8string()), unrelated((base / "elsewhere").u8string());
    assert(local.ingest(id(7), path.u8string()));
    small.created = now() - week + 2;
    small.id = id(20);
    assert(first.receive(small, {}));
    assert(local.receive(small, {}) && unrelated.receive(small, {}));
    assert(first.tombstone(id(21), small.created));
    std::this_thread::sleep_for(std::chrono::seconds(2));
    Store::cleanupAll(base.u8string());
    assert(!fs::exists(root / id(20)) && !fs::exists(root / id(21)));
    assert(!fs::exists(base / "local" / small.id));
    assert(fs::exists(base / "elsewhere" / small.id));
    assert(local.list().size() == 1 && local.list().front().id == id(7));
    assert(read(edited) == "edited" && read(path) == "original");

    // Count even empty files toward the item budget. Removing one should
    // immediately free one active slot without losing the deletion record.
    Store bounded((base / id(100)).u8string());
    small.created = now();
    for (unsigned i = 0; i < 128; ++i) {
        small.id = id(i + 1);
        assert(bounded.receive(small, {}));
    }
    small.id = id(129);
    assert(!bounded.receive(small, {}) && bounded.list().size() == 128);
    assert(bounded.remove(id(5)) && bounded.receive(small, {}));
    assert(bounded.list().size() == 129 && bounded.list().back().removed);
    std::cout << "Shelf store: Unicode, private staging, streaming, rollback, isolation, quarantine, "
                 "restarts, tombstones, expiry and modified file protection passed.\n";
}
