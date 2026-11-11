#pragma once
// Network adapter selection for the ohNet stack, kept free of ohNet types so
// it can be unit tested. IPv4 addresses use ohNet's TIpAddress::iV4 layout:
// first octet in the low byte.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <initializer_list>
#include <string>
#include <sys/stat.h>
#include <vector>

enum class AdapterKind {
    kPhysical, // backed by a bus device (PCI, USB, SDIO) and link up
    kStacked,  // bridge, bond or VLAN on top of a physical adapter, link up
    kOther,    // virtual (loopback, tunnel, container bridge, ...) or link down
};

struct AdapterCandidate {
    uint32_t iAddress = 0;
    uint32_t iSubnet = 0;
    AdapterKind iKind = AdapterKind::kOther;
};

// Parse a dotted-quad string. Rejects anything but four decimal octets.
inline bool ParseDottedQuad(const char* aStr, uint32_t& aOut)
{
    // sscanf alone would take signs and embedded spaces, and the length cap
    // keeps every octet well inside unsigned range.
    if (aStr == nullptr || strlen(aStr) > 15 || strspn(aStr, "0123456789.") != strlen(aStr)) {
        return false;
    }
    unsigned a, b, c, d;
    char trailing;
    if (sscanf(aStr, "%u.%u.%u.%u%c", &a, &b, &c, &d, &trailing) != 4) {
        return false;
    }
    if (a > 255 || b > 255 || c > 255 || d > 255) {
        return false;
    }
    aOut = static_cast<uint32_t>(a | (b << 8) | (c << 16) | (d << 24));
    return true;
}

namespace adapter_detail {

// True if the interface, or an interface it is stacked on, has the "device"
// symlink that sysfs gives adapters backed by a real bus device.
inline bool HasPhysicalDevice(const std::string& aSysNet, const std::string& aName,
                              bool aCheckSelf, int aDepth)
{
    const std::string base = aSysNet + "/" + aName;
    struct stat st{};
    if (aCheckSelf && lstat((base + "/device").c_str(), &st) == 0) {
        return true;
    }
    if (aDepth <= 0) {
        return false;
    }
    // Stacked interfaces list what they sit on as "lower_<name>" entries.
    DIR* dir = opendir(base.c_str());
    if (dir == nullptr) {
        return false;
    }
    static const std::string kPrefix("lower_");
    bool found = false;
    while (const dirent* entry = readdir(dir)) {
        const std::string entryName(entry->d_name);
        if (entryName.size() > kPrefix.size() &&
            entryName.compare(0, kPrefix.size(), kPrefix) == 0 &&
            HasPhysicalDevice(aSysNet, entryName.substr(kPrefix.size()), true, aDepth - 1)) {
            found = true;
            break;
        }
    }
    closedir(dir);
    return found;
}

// True if sysfs says the link is up. Some drivers never report an operstate
// and leave it "unknown"; for those the carrier flag decides.
inline bool LinkIsUp(const std::string& aBase)
{
    std::ifstream opf(aBase + "/operstate");
    std::string state;
    if (!opf.is_open() || !(opf >> state)) {
        return false;
    }
    if (state == "up") {
        return true;
    }
    if (state != "unknown") {
        return false;
    }
    std::ifstream cf(aBase + "/carrier");
    std::string carrier;
    return cf.is_open() && (cf >> carrier) && carrier == "1";
}

} // namespace adapter_detail

// Classify an interface from sysfs (aSysNet is /sys/class/net outside tests).
// The link has to be up for anything but kOther.
inline AdapterKind ClassifyAdapter(const std::string& aSysNet, const std::string& aName)
{
    // Interface names never contain '/'; refuse anything that would escape.
    if (aName.empty() || aName == "." || aName == ".." ||
        aName.find('/') != std::string::npos) {
        return AdapterKind::kOther;
    }
    const std::string base = aSysNet + "/" + aName;
    if (!adapter_detail::LinkIsUp(base)) {
        return AdapterKind::kOther;
    }
    struct stat st{};
    if (lstat((base + "/device").c_str(), &st) == 0) {
        return AdapterKind::kPhysical;
    }
    // Bridge over bond over VLAN over NIC is as deep as real hosts go.
    if (adapter_detail::HasPhysicalDevice(aSysNet, aName, false, 4)) {
        return AdapterKind::kStacked;
    }
    return AdapterKind::kOther;
}

// Pick the adapter to use. Returns an index into aCandidates, or -1.
//
//  - aPinned (OHP_SUBNET): the first adapter whose subnet or address matches,
//    whatever its kind. Nothing else is considered.
//  - Otherwise keep the adapter on aCurrentSubnet (0 = none yet) while it is
//    still usable, so an unrelated adapter appearing does not move a working
//    setup.
//  - Otherwise the first physical adapter, then the first stacked one (hosts
//    whose address lives on a bridge or bond have no physical candidate).
inline int SelectAdapter(const std::vector<AdapterCandidate>& aCandidates,
                         const uint32_t* aPinned, uint32_t aCurrentSubnet)
{
    const int count = static_cast<int>(aCandidates.size());
    if (aPinned != nullptr) {
        for (int i = 0; i < count; ++i) {
            if (aCandidates[i].iSubnet == *aPinned || aCandidates[i].iAddress == *aPinned) {
                return i;
            }
        }
        return -1;
    }
    if (aCurrentSubnet != 0) {
        for (int i = 0; i < count; ++i) {
            if (aCandidates[i].iSubnet == aCurrentSubnet &&
                aCandidates[i].iKind != AdapterKind::kOther) {
                return i;
            }
        }
    }
    for (AdapterKind kind : {AdapterKind::kPhysical, AdapterKind::kStacked}) {
        for (int i = 0; i < count; ++i) {
            if (aCandidates[i].iKind == kind) {
                return i;
            }
        }
    }
    return -1;
}
