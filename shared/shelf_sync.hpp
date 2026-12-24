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
    ~Sync();
    void tick(const std::string& hint);
    void refresh(const std::vector<Item>& items);
    int peers() const;
    bool ready() const;
};
}
