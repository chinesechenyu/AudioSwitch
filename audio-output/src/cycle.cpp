#include "core.h"
#include <algorithm>

namespace sds {

static bool equal(const std::wstring& a, const std::wstring& b) {
    return !a.empty() && !b.empty() &&
           CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

int resolve(const DeviceEntry& e, const std::vector<DeviceEntry>& a) {
    for (size_t i = 0; i < a.size(); ++i) {
        if (equal(e.id, a[i].id)) return int(i);
    }
    int match = -1;
    if (!e.containerId.empty()) {
        for (size_t i = 0; i < a.size(); ++i) {
            if (equal(e.containerId, a[i].containerId) && equal(e.name, a[i].name)) {
                if (match >= 0) { match = -2; break; }
                match = int(i);
            }
        }
        if (match >= 0) return match;
        match = -1;
        for (size_t i = 0; i < a.size(); ++i) {
            if (equal(e.containerId, a[i].containerId)) {
                if (match >= 0) { match = -2; break; }
                match = int(i);
            }
        }
        if (match >= 0) return match;
    }
    match = -1;
    for (size_t i = 0; i < a.size(); ++i) {
        if (equal(e.name, a[i].name)) {
            if (match >= 0) return -1;
            match = int(i);
        }
    }
    return match;
}

std::vector<int> resolvedCycle(const Config& c, const std::vector<DeviceEntry>& a) {
    std::vector<int> cycle;
    for (const auto& e : c.devices) {
        int i = resolve(e, a);
        if (i >= 0 && std::find(cycle.begin(), cycle.end(), i) == cycle.end()) {
            cycle.push_back(i);
        }
    }
    return cycle;
}

int nextEndpoint(const Config& c, const std::vector<DeviceEntry>& a, const std::wstring& current) {
    auto cycle = resolvedCycle(c, a);
    if (cycle.size() < 2) return -1;
    for (size_t i = 0; i < cycle.size(); ++i) {
        if (equal(a[cycle[i]].id, current)) return cycle[(i + 1) % cycle.size()];
    }
    return cycle.front();
}

} // namespace sds
