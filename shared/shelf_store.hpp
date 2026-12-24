#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace shelf {

inline constexpr size_t maxActive = 128;

// File paths are local UTF-8 paths. Only id, name, size, created (UTC Unix
// seconds) and removed can cross the wire. A tombstone only needs id and time.
struct Item {
    std::string id, name, path;
    uint64_t size = 0, created = 0;
    bool removed = false;
};

bool validName(const std::string &name);

// The caller serializes all operations for one root. Callbacks consume or
// produce exactly the requested length, in blocks no larger than 64 KiB.
class Store {
public:
    explicit Store(const std::string &root);
    std::vector<Item> list();
    bool ingest(const std::string &id, const std::string &path,
                std::function<bool()> current = {});
    bool receive(const Item &, std::function<bool(uint8_t *, size_t)> fill);
    bool send(const std::string &id, std::function<bool(const uint8_t *, size_t)> emit);
    bool remove(const std::string &id);
    bool tombstone(const std::string &id, uint64_t created);
    void cleanup();
    // Called by the same worker. Sweep expired private copies in inactive
    // groups as well, without following links or removing group folders.
    static void cleanupAll(const std::string &shelvesParent);

private:
    std::string root_;
};

}
