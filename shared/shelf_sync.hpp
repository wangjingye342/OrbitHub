#pragma once
#include "shelf_store.hpp"
#include <memory>
#include <utility>

namespace shelf {
std::string randomId();
std::string derive(const std::string& secret, const char* purpose);
bool hexId(const std::string& id);

// One worker owns all file and network I/O in a session. Native code
// only reads the most recent snapshot and queues local actions.
struct Events {
    std::function<bool()> current;
    std::function<void()> changed;
    std::function<void(const std::string&)> status;
};
// A separate, file-free protocol on a dedicated port. Both callbacks run on
// the worker during tick(). Return a stable binary snapshot (1–8192 bytes)
// or an empty string for receive-only mode. A heartbeat repeats snapshots.
struct Profile {
    std::function<std::string()> provide;
    std::function<void(const std::string&)> receive;
    // Opt in to the 16 KiB desktop extension. The first line is a complete
    // 3.1 snapshot and is all that is sent to a peer without this capability.
    bool extended=false;
    // A third line may carry transient sender state. A peer supporting
    // only the device/label extension must receive exactly the first two.
    bool presence=false;
};
struct Network {
    uint16_t port = 47824;
#ifdef MI_SHELF_TEST
    // Private test processes use different ports, no real LAN traffic.
    std::vector<uint16_t> loopback;
#endif
};
class Sync {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Sync(const std::string& key, Store& store, Events events, Network net = {});
    Sync(const std::string& key, Profile profile, Events events, Network net);
    ~Sync();
    void tick(const std::string& hint);
    void refresh(const std::vector<Item>& items);
    int peers() const;
    bool ready() const;
};
}
