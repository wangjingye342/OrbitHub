#include "shelf_store.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../windows/clipitems.h"
#else
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#endif

namespace shelf {
namespace {
using std::string;

constexpr uint64_t lifetime = 7 * 86400;
constexpr uint64_t maxSize = 2ull << 30, budget = 4ull << 30, reserve = 512ull << 20;
constexpr size_t maxRemoved = 256, chunk = 64 * 1024;
constexpr char temporary[] = ".shelf-part";
uint64_t now() { return static_cast<uint64_t>(std::time(nullptr)); }
bool current(uint64_t stamp, uint64_t t) {
    return stamp && (stamp > t ? stamp - t <= 300 : t - stamp < lifetime);
}
bool validId(const string &id) {
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == string::npos;
}

// Accept Unicode scalar values, without control codes, overlong encodings
// or directional overrides which can disguise the extension of a download.
bool cleanUTF8(const string &s) {
    for (size_t i = 0; i < s.size();) {
        unsigned c = static_cast<unsigned char>(s[i++]);
        if (c < 32 || c == 127) return false;
        if (c < 128) continue;
        if (c < 0xc2 || c >= 0xf5) return false;
        unsigned count = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        unsigned scalar = c & (0x3f >> count);
        if (s.size() - i < count) return false;
        for (unsigned j = 0; j < count; ++j) {
            c = static_cast<unsigned char>(s[i++]);
            if ((c & 0xc0) != 0x80) return false;
            scalar = (scalar << 6) | (c & 63);
        }
        if (scalar < 160 || (count == 2 && scalar < 0x800) ||
            (count == 3 && scalar < 0x10000) || scalar > 0x10ffff ||
            (scalar >= 0xd800 && scalar <= 0xdfff) ||
            (scalar >= 0x202a && scalar <= 0x202e) ||
            (scalar >= 0x2066 && scalar <= 0x2069)) return false;
    }
    return true;
}

// Local ownership records live on the private object directory, never in
// the file that a user drags out. Each record is written once. No paths,
// roots, user identifiers or file identities are accepted from the wire.
struct Stamp {
    uint64_t device, inode, size, modified, fraction;
    bool sameFile(const Stamp &rhs) const {
        return device == rhs.device && inode == rhs.inode;
    }
    bool unchanged(const Stamp &rhs) const {
        return sameFile(rhs) && size == rhs.size &&
               modified == rhs.modified && fraction == rhs.fraction;
    }
};
struct Record {
    Stamp file;
    uint64_t created;
    char id[32], version[8], name[241];
};
enum Slot { staging, ready, gone };
constexpr char version[] = "MSHELF1";

#ifdef _WIN32
using clipitems::Handle;
using clipitems::Parents;
using std::wstring;
wstring wide(const string &s) {
    if (s.size() > 131072 || s.find('\0') != string::npos) return {};
    return clipitems::wide(reinterpret_cast<const BYTE *>(s.data()), s.size());
}
constexpr char separator = '\\';
string normalized(const string &path) {
    string p = path;
    std::replace(p.begin(), p.end(), '/', '\\');
    return p;
}

struct Directory {
    Parents parents;
    Handle dir;
    wstring path;
    bool root(const string &input, bool create = true) {
        path = wide(input);
        if (!clipitems::localPath(path)) return false;
        for (size_t pos = 3;; ++pos) {
            pos = path.find(L'\\', pos);
            wstring part = path.substr(0, pos);
            if (!parents.lock(part)) {
                DWORD error = GetLastError();
                if (!create || (error != ERROR_PATH_NOT_FOUND && error != ERROR_FILE_NOT_FOUND))
                    return false;
                if (!CreateDirectoryW((L"\\\\?\\" + part).c_str(), nullptr) &&
                    GetLastError() != ERROR_ALREADY_EXISTS) return false;
                if (!parents.lock(part)) return false;
            }
            if (pos == wstring::npos) break;
        }
        return true;
    }
    bool object(const Directory &parent, const string &id, bool create, bool deleting = false,
                bool group = false) {
        if (!validId(id) && !(group && id == "local")) return false;
        path = parent.path + L"\\" + wide(id);
        if (create && !CreateDirectoryW((L"\\\\?\\" + path).c_str(), nullptr)) return false;
        BY_HANDLE_FILE_INFORMATION info;
        return dir.open(path, FILE_READ_ATTRIBUTES | ((create || deleting) ? DELETE : 0),
                        FILE_SHARE_READ | FILE_SHARE_WRITE) && dir.inspect(info, true);
    }
    bool record(Slot slot, Record &record, bool write) const {
        Handle stream;
        wstring target = path + L":MonitorInput.Shelf.v1." + std::to_wstring(slot);
        if (!stream.open(target, write ? GENERIC_WRITE : GENERIC_READ,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         write ? CREATE_NEW : OPEN_EXISTING)) return false;
        if (write) return stream.write(&record, sizeof record) && FlushFileBuffers(stream.h);
        LARGE_INTEGER size;
        return GetFileSizeEx(stream.h, &size) && size.QuadPart == sizeof record &&
               stream.read(&record, sizeof record);
    }
    bool publish(const string &name) {
        auto prefix = L"\\\\?\\" + path + L"\\";
        return MoveFileExW((prefix + wide(temporary)).c_str(), (prefix + wide(name)).c_str(),
                           MOVEFILE_WRITE_THROUGH) != FALSE;
    }
    bool space(uint64_t bytes) const {
        ULARGE_INTEGER free;
        return GetDiskFreeSpaceExW((L"\\\\?\\" + path).c_str(), &free, nullptr, nullptr) &&
               free.QuadPart >= reserve + bytes;
    }
    bool scan(std::vector<string> *ids, uint64_t &remaining, bool groups = false) const {
        WIN32_FIND_DATAW entry;
        clipitems::Search search{FindFirstFileW((L"\\\\?\\" + path + L"\\*").c_str(), &entry)};
        if (search.h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
        do {
            if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (ids && !(entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    auto name = clipitems::utf8(entry.cFileName);
                    if (validId(name) || (groups && name == "local")) ids->push_back(std::move(name));
                }
            } else if (!ids) {
                if (entry.nFileSizeHigh || entry.nFileSizeLow > remaining) return false;
                remaining -= entry.nFileSizeLow;
            }
        } while (FindNextFileW(search.h, &entry));
        return GetLastError() == ERROR_NO_MORE_FILES;
    }
    void discard() { dir.discard(); } // Empty directory only.
};

struct File {
    Handle handle;
    bool inspect(Stamp &s, bool source = false) const {
        BY_HANDLE_FILE_INFORMATION i;
        if (!handle.inspect(i, false, source)) return false;
        s = {i.dwVolumeSerialNumber, (uint64_t(i.nFileIndexHigh) << 32) | i.nFileIndexLow,
             (uint64_t(i.nFileSizeHigh) << 32) | i.nFileSizeLow,
             i.ftLastWriteTime.dwHighDateTime, i.ftLastWriteTime.dwLowDateTime};
        return true;
    }
    bool source(const string &input) {
        clipitems::Source file;
        file.path = wide(input);
        BY_HANDLE_FILE_INFORMATION info;
        size_t reason = 0;
        return file.open(handle, info, false, reason);
    }
    bool open(const Directory &d, const string &name, bool deleting = false) {
        return handle.open(d.path + L"\\" + wide(name),
                           deleting ? FILE_READ_ATTRIBUTES | DELETE : GENERIC_READ,
                           deleting ? 0 : FILE_SHARE_READ);
    }
    bool create(const Directory &d) {
        auto temp = d.path + L"\\" + wide(temporary);
        if (!handle.open(temp, GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES, 0, CREATE_NEW))
            return false;
        // Keep provenance even after a drag to another NTFS directory.
        Handle zone;
        constexpr char mark[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
        if (!zone.open(temp + L":Zone.Identifier", GENERIC_WRITE, FILE_SHARE_DELETE, CREATE_NEW) ||
            !zone.write(mark, sizeof mark - 1)) {
            handle.discard();
            return false;
        }
        return true;
    }
    bool write(const uint8_t *p, size_t n) { return handle.write(p, DWORD(n)); }
    bool read(uint8_t *p, size_t n) { return handle.read(p, DWORD(n)); }
    bool flush() { return FlushFileBuffers(handle.h) != FALSE; }
    void close() { handle.close(); }
    void discard(const Directory &, const string &) { handle.discard(); }
};
#else

constexpr char separator = '/';
string normalized(const string &path) {
    // NSFileManager can abbreviate these system aliases. Do not resolve
    // arbitrary symlinks or volume aliases supplied by a pasteboard.
    return path.find("/var/") == 0 || path.find("/tmp/") == 0 ? "/private" + path : path;
}
bool absolute(const string &path) {
    return path.size() > 1 && path.front() == '/' && path.back() != '/' &&
           path.find("//") == string::npos && path.find('\0') == string::npos &&
           path.find("/../") == string::npos && path.find("/./") == string::npos &&
           path.substr(path.size() - 2) != "/." &&
           (path.size() < 3 || path.substr(path.size() - 3) != "/..") &&
           path.find("/net/") != 0 && path.find("/Network/") != 0 && path.find("/dev/") != 0;
}
struct FD {
    int fd = -1;
    FD() = default;
    FD(const FD &) = delete;
    FD &operator=(const FD &) = delete;
    ~FD() { close(); }
    void close() {
        int saved = errno;
        if (fd >= 0) ::close(fd);
        fd = -1;
        errno = saved;
    }
    bool local() const {
        struct statfs v{};
        return fd >= 0 && fstatfs(fd, &v) == 0 && (v.f_flags & MNT_LOCAL);
    }
};

struct Directory : FD {
    string id;
    int parent = -1;
    static bool privateDirectory(const struct stat &s) {
        return S_ISDIR(s.st_mode) && s.st_uid == geteuid() && !(s.st_mode & 0077);
    }
    bool owned() const {
        struct stat s{};
        return local() && fstat(fd, &s) == 0 && privateDirectory(s);
    }
    bool root(const string &path, bool create = true) {
        if (!absolute(path)) return false;
        constexpr int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
        fd = ::open("/", flags);
        if (fd < 0) return false;
        for (size_t i = 1; i < path.size();) {
            auto end = path.find('/', i);
            string part = path.substr(i, end - i);
            int child = openat(fd, part.c_str(), flags);
            if (child < 0 && create && errno == ENOENT) {
                if (mkdirat(fd, part.c_str(), 0700) != 0 && errno != EEXIST) return false;
                child = openat(fd, part.c_str(), flags);
            }
            if (child < 0) return false;
            close();
            fd = child;
            if (end == string::npos) break;
            i = end + 1;
        }
        return owned();
    }
    bool object(const Directory &base, const string &key, bool create, bool = false,
                bool group = false) {
        if (!validId(key) && !(group && key == "local")) return false;
        if (create && mkdirat(base.fd, key.c_str(), 0700) != 0) return false;
        id = key;
        parent = base.fd;
        fd = openat(parent, id.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        return owned();
    }
    bool record(Slot slot, Record &record, bool write) const {
        string attr = "cn.monitorinput.shelf.v1." + std::to_string(slot);
        if (write) return fsetxattr(fd, attr.c_str(), &record, sizeof record, 0, XATTR_CREATE) == 0;
        return fgetxattr(fd, attr.c_str(), &record, sizeof record, 0, 0) == sizeof record;
    }
    bool publish(const string &name) {
        return renameatx_np(fd, temporary, fd, name.c_str(), RENAME_EXCL) == 0;
    }
    bool space(uint64_t bytes) const {
        struct statfs v{};
        return fstatfs(fd, &v) == 0 && v.f_bsize > 0 &&
               uint64_t(v.f_bavail) >= (bytes + reserve + v.f_bsize - 1) / v.f_bsize;
    }
    bool scan(std::vector<string> *ids, uint64_t &remaining, bool groups = false) const {
        int copy = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (copy < 0) return false;
        DIR *raw = fdopendir(copy);
        if (!raw) { ::close(copy); return false; }
        struct Stream { DIR *d; ~Stream() { closedir(d); } } stream{raw};
        for (;;) {
            errno = 0;
            auto *entry = readdir(raw);
            if (!entry) return errno == 0;
            string name = entry->d_name;
            if (ids) {
                if (validId(name) || (groups && name == "local")) {
                    struct stat s{};
                    // An unrelated directory can have an ID-shaped name. Never
                    // descend into it or let it block writes to the entire shelf.
                    // object() rechecks ownership after opening the directory.
                    if (!fstatat(fd, name.c_str(), &s, AT_SYMLINK_NOFOLLOW) && privateDirectory(s))
                        ids->push_back(std::move(name));
                }
            } else {
                struct stat s{};
                if (fstatat(fd, name.c_str(), &s, AT_SYMLINK_NOFOLLOW) != 0) return false;
                if (!S_ISREG(s.st_mode)) continue;
                if (s.st_size < 0 || uint64_t(s.st_size) > remaining) return false;
                remaining -= uint64_t(s.st_size);
            }
        }
    }
    void discard() {
        struct stat held{}, found{};
        if (parent >= 0 && fstat(fd, &held) == 0 &&
            fstatat(parent, id.c_str(), &found, AT_SYMLINK_NOFOLLOW) == 0 &&
            held.st_dev == found.st_dev && held.st_ino == found.st_ino)
            unlinkat(parent, id.c_str(), AT_REMOVEDIR);
    }
};

struct File : FD {
    bool inspect(Stamp &s, bool source = false) const {
        struct stat i{};
        if (fd < 0 || fstat(fd, &i) != 0 || !S_ISREG(i.st_mode) ||
            i.st_size < 0 || (i.st_flags & SF_DATALESS) ||
            (i.st_nlink != 1 && !(source && i.st_nlink > 1 && i.st_uid == geteuid())) ||
            (!source && (i.st_uid != geteuid() || (i.st_mode & 0077)))) return false;
        s = {static_cast<uint64_t>(i.st_dev), i.st_ino, uint64_t(i.st_size),
             uint64_t(i.st_mtimespec.tv_sec), uint64_t(i.st_mtimespec.tv_nsec)};
        return true;
    }
    bool source(const string &input) {
        if (!absolute(input)) return false;
        struct stat attrs{};
        struct statfs volume{};
        if (lstat(input.c_str(), &attrs) || !S_ISREG(attrs.st_mode) ||
            (attrs.st_flags & SF_DATALESS) || statfs(input.c_str(), &volume) ||
            !(volume.f_flags & MNT_LOCAL)) return false;
        fd = ::open(input.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW_ANY);
        if (!local()) return false;
        // A Finder alias can be a plain file even after its extension changes.
        uint8_t info[32]{};
        auto n = fgetxattr(fd, "com.apple.FinderInfo", info, sizeof info, 0, 0);
        return n < 0 ? errno == ENOATTR || errno == ENOTSUP : n >= 10 && !(info[8] & 0x80);
    }
    bool open(const Directory &d, const string &name, bool = false) {
        fd = openat(d.fd, name.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        return fd >= 0;
    }
    bool create(const Directory &d) {
        fd = openat(d.fd, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        char stamp[32]{};
        std::snprintf(stamp, sizeof stamp, "%llx", (unsigned long long)now());
        string marker = string("0081;") + stamp + ";MonitorInput;" + d.id;
        if (fsetxattr(fd, "com.apple.quarantine", marker.data(), marker.size(), 0, XATTR_CREATE)) {
            discard(d, temporary);
            return false;
        }
        return true;
    }
    bool transfer(uint8_t *p, size_t n, bool output) {
        while (n) {
            ssize_t done = output ? ::write(fd, p, n) : ::read(fd, p, n);
            if (done < 0 && errno == EINTR) continue;
            if (done <= 0) return false;
            p += done;
            n -= size_t(done);
        }
        return true;
    }
    bool write(uint8_t *p, size_t n) { return transfer(p, n, true); }
    bool read(uint8_t *p, size_t n) { return transfer(p, n, false); }
    bool flush() { return fsync(fd) == 0; }
    void discard(const Directory &d, const string &name) {
        struct stat held{}, found{};
        if (fstat(fd, &held) == 0 && fstatat(d.fd, name.c_str(), &found, AT_SYMLINK_NOFOLLOW) == 0 &&
            held.st_dev == found.st_dev && held.st_ino == found.st_ino && held.st_nlink == 1)
            unlinkat(d.fd, name.c_str(), 0);
    }
};
#endif

bool readRecord(const Directory &d, Slot slot, const string &id, Record &r) {
    if (!d.record(slot, r, false) || std::memcmp(r.version, version, sizeof version) ||
        std::memcmp(r.id, id.data(), sizeof r.id) || !r.created) return false;
    return slot == gone || (!r.name[240] && validName(r.name) && r.file.size <= maxSize);
}

bool saveRecord(const Directory &d, Slot slot, const Item &item, const Stamp &stamp = {}) {
    Record r{};
    r.file = stamp;
    r.created = item.created;
    std::memcpy(r.version, version, sizeof version);
    std::memcpy(r.id, item.id.data(), sizeof r.id);
    if (slot != gone) std::memcpy(r.name, item.name.data(), item.name.size());
    return d.record(slot, r, true);
}

void eraseOwned(const Directory &d, const string &name, const Stamp &expected, bool incomplete) {
    File file;
    Stamp actual;
    if (file.open(d, name, true) && file.inspect(actual) &&
        (incomplete ? expected.sameFile(actual) : expected.unchanged(actual)))
        file.discard(d, name);
}

// Count even abandoned transfers and edited files that cleanup must preserve.
// A missing or malformed manifest never grants permission to delete a path.
bool capacity(const Directory &root, uint64_t incoming, bool tombstone) {
    if (!tombstone && (incoming > maxSize || !root.space(incoming))) return false;
    uint64_t remaining = budget - incoming;
    std::vector<string> ids;
    if (!root.scan(&ids, remaining)) return false;
    size_t active = 0, removed = 0;
    auto t = now();
    for (const auto &id : ids) {
        Directory d;
        if (!d.object(root, id, false)) return false;
        Record r;
        if (readRecord(d, gone, id, r)) {
            if (current(r.created, t)) ++removed;
        } else if (readRecord(d, ready, id, r) && current(r.created, t)) ++active;
        if (!tombstone && !d.scan(nullptr, remaining)) return false;
    }
    return tombstone ? removed < maxRemoved : active < maxActive;
}

bool put(const string &base, const Item &item, const std::function<bool(uint8_t *, size_t)> &fill,
         const std::function<bool()> &authorized = {}) {
    if (item.removed || !validId(item.id) || !validName(item.name) ||
        !current(item.created, now()) || item.size > maxSize || (!fill && item.size)) return false;
    Directory root, dir;
    if (!root.root(base) || !capacity(root, item.size, false) || !dir.object(root, item.id, true))
        return false;

    // Expose nothing until both the content and ownership metadata are
    // durable. The final operation is a non-replacing, same-directory rename.
    struct Transaction {
        Directory &dir;
        File output;
        Stamp initial{};
        bool committed = false;
        explicit Transaction(Directory &d) : dir(d) {}
        ~Transaction() {
            if (committed) return;
            output.close();
            eraseOwned(dir, temporary, initial, true);
            dir.discard();
        }
    } tx(dir);
    if (!tx.output.create(dir) || !tx.output.inspect(tx.initial) ||
        !saveRecord(dir, staging, item, tx.initial)) return false;
    std::array<uint8_t, chunk> block;
    for (uint64_t remaining = item.size; remaining;) {
        size_t n = static_cast<size_t>(std::min<uint64_t>(remaining, chunk));
        if ((authorized && !authorized()) || !fill(block.data(), n) ||
            !tx.output.write(block.data(), n)) return false;
        remaining -= n;
    }
    if (!tx.output.flush()) return false;
    tx.output.close();
    File finished;
    Stamp actual;
    if (!finished.open(dir, temporary) || !finished.inspect(actual) ||
        !tx.initial.sameFile(actual) || actual.size != item.size ||
        !saveRecord(dir, ready, item, actual)) return false;
    finished.close();
    if (authorized && !authorized()) return false;
    tx.committed = dir.publish(item.name);
    return tx.committed;
}

bool retire(const string &base, const string &id, uint64_t created, bool peer) {
    if (!validId(id) || !current(created, now())) return false;
    Directory root;
    if (!root.root(base)) return false;
    Record record;
    {
        Directory d;
        if (d.object(root, id, false)) {
            if (readRecord(d, gone, id, record)) return peer;
            if (!readRecord(d, ready, id, record)) return false;
        } else if (!peer) return false;
    }
    if (!capacity(root, 0, true)) return false;
    Directory d;
    bool exists = d.object(root, id, false);
    if (exists) {
        if (!readRecord(d, ready, id, record)) return false;
    } else if (!peer || !d.object(root, id, true)) return false;
    if (!saveRecord(d, gone, Item{id, {}, {}, 0, created, true})) {
        if (!exists) d.discard();
        return false;
    }
    // Persist the tombstone before discarding an unchanged local copy.
    // If another application has it open the periodic sweep tries again.
    if (exists) eraseOwned(d, record.name, record.file, false);
    return true;
}
} // namespace

bool validName(const std::string &name) {
    if (name.empty() || name.size() > 240 || name.back() == ' ' || name.back() == '.' ||
        name.find_first_of("\\/:*?\"<>|") != string::npos || !cleanUTF8(name)) return false;
    string folded = name;
    for (char &ch : folded)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
    if (folded == temporary || folded == "desktop.ini" || folded == ".ds_store") return false;
    auto stem = folded.substr(0, folded.find('.'));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    for (auto device : {"con","prn","aux","nul","conin$","conout$","clock$"})
        if (stem == device) return false;
    if (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) {
        auto number = stem.substr(3);
        if ((number.size() == 1 && number[0] >= '0' && number[0] <= '9') ||
            number == "\xc2\xb9" || number == "\xc2\xb2" || number == "\xc2\xb3") return false;
    }
    auto dot = folded.rfind('.');
    if (dot != string::npos) {
        auto ext = folded.substr(dot);
        for (auto link : {".lnk",".url",".webloc",".inetloc",".website",".scf",".desktop",
                          ".library-ms",".search-ms",".alias"})
            if (ext == link) return false;
    }
    return true;
}

Store::Store(const std::string &root) : root_(normalized(root)) {
    while (root_.size() > 1 && root_.back() == separator) root_.pop_back();
}

std::vector<Item> Store::list() {
    Directory root;
    std::vector<Item> result;
    std::vector<string> ids;
    uint64_t ignored = 0, t = now();
    if (!root.root(root_) || !root.scan(&ids, ignored)) return {};
    for (const auto &id : ids) {
        Directory d;
        Record r;
        if (!d.object(root, id, false)) continue;
        if (readRecord(d, gone, id, r)) {
            if (current(r.created, t)) result.push_back(Item{id, {}, {}, 0, r.created, true});
            continue;
        }
        if (!readRecord(d, ready, id, r) || !current(r.created, t)) continue;
        File f;
        Stamp s;
        if (!f.open(d, r.name) || !f.inspect(s) || !s.unchanged(r.file)) continue;
        auto path = root_ + separator + id + separator + r.name;
        result.push_back(Item{id, r.name, std::move(path), s.size, r.created, false});
    }
    std::sort(result.begin(), result.end(), [](const Item &a, const Item &b) {
        if (a.removed != b.removed) return !a.removed;
        return a.created != b.created ? a.created > b.created : a.id > b.id;
    });
    return result;
}

bool Store::ingest(const std::string &id, const std::string &path, std::function<bool()> authorized) {
    errno = 0;
    if (!validId(id) || (authorized && !authorized())) return false;
    auto input = normalized(path);
    auto name = input.substr(input.rfind(separator) + 1);
    if (!validName(name)) return false;
    File source;
    Stamp snapshot;
    if (!source.source(input) || !source.inspect(snapshot, true)) return false;
    auto remaining = snapshot.size;
    return put(root_, Item{id, name, {}, snapshot.size, now(), false}, [&](uint8_t *p, size_t n) {
        if (n > remaining || !source.read(p, n)) return false;
        remaining -= n;
        Stamp after;
        return remaining || (source.inspect(after, true) && snapshot.unchanged(after));
    }, authorized);
}

bool Store::receive(const Item &item, std::function<bool(uint8_t *, size_t)> fill) {
    return put(root_, item, fill);
}

bool Store::send(const std::string &id, std::function<bool(const uint8_t *, size_t)> emit) {
    if (!validId(id)) return false;
    Directory root, d;
    Record saved;
    File f;
    Stamp s;
    if (!root.root(root_) || !d.object(root, id, false) || readRecord(d, gone, id, saved) ||
        !readRecord(d, ready, id, saved) || !current(saved.created, now()) ||
        !f.open(d, saved.name) || !f.inspect(s) || !saved.file.unchanged(s)) return false;
    std::array<uint8_t, chunk> block;
    for (uint64_t remaining = s.size; remaining;) {
        size_t n = static_cast<size_t>(std::min<uint64_t>(remaining, chunk));
        if (!f.read(block.data(), n) || !f.inspect(s) || !saved.file.unchanged(s) ||
            !emit || !emit(block.data(), n)) return false;
        remaining -= n;
    }
    return true;
}

bool Store::remove(const std::string &id) { return retire(root_, id, now(), false); }
bool Store::tombstone(const std::string &id, uint64_t created) { return retire(root_, id, created, true); }

namespace {
void sweep(const Directory &root, bool expiredOnly) {
    std::vector<string> ids;
    uint64_t ignored = 0, t = now();
    if (!root.scan(&ids, ignored)) return;
    for (const auto &id : ids) {
        Directory d;
        if (!d.object(root, id, false, true)) continue;
        Record r, deletion;
        bool removed = readRecord(d, gone, id, deletion);
        bool finished = readRecord(d, ready, id, r);
        bool payload = finished || readRecord(d, staging, id, r);
        if (!removed && !payload) continue;
        uint64_t stamp = removed ? deletion.created : r.created;
        bool expired = stamp <= t && t - stamp >= lifetime;
        if (expiredOnly && !expired) continue;

        // A crash can leave a private partial even after the final marker
        // has been written but before publication by rename.
        if (payload) {
            eraseOwned(d, temporary, r.file, !finished);
            if (finished && (removed || expired))
                eraseOwned(d, r.name, r.file, false);
        }
        if (!removed || expired) d.discard();
    }
}
} // namespace

void Store::cleanup() {
    Directory root;
    if (root.root(root_, false)) sweep(root, false);
}

void Store::cleanupAll(const std::string &shelvesParent) {
    Directory parent;
    std::vector<string> groups;
    uint64_t ignored = 0;
    if (!parent.root(normalized(shelvesParent), false) ||
        !parent.scan(&groups, ignored, true)) return;
    for (const auto &group : groups) {
        Directory folder;
        if (folder.object(parent, group, false, false, true)) sweep(folder, true);
    }
}
} // namespace shelf
