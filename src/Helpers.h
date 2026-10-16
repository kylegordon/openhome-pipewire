#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

inline std::string NodeName(const std::string& aUdn)
{
    std::string s = "openhome.";
    for (char c : aUdn) {
        s += (std::isalnum(static_cast<unsigned char>(c)) ? c : '_');
    }
    return s;
}

inline std::string Sanitise(const std::string& aUdn)
{
    std::string s;
    for (char c : aUdn) {
        s += (std::isalnum(static_cast<unsigned char>(c)) ? c : '-');
    }
    return s;
}

// Index of the Songcast receiver in a Product source list of (type, name)
// pairs, or -1. Visible is ignored: hiding Songcast in Konfig sets
// Visible=false but the source still exists, and the user has picked this
// device's sink. Type "Receiver" wins over a name containing "songcast".
inline int SelectReceiverIndex(const std::vector<std::pair<std::string, std::string>>& aTypeNames)
{
    auto lower = [](std::string aStr) {
        for (auto& c : aStr) c = std::tolower(static_cast<unsigned char>(c));
        return aStr;
    };
    for (size_t i = 0; i < aTypeNames.size(); i++) {
        if (lower(aTypeNames[i].first) == "receiver") {
            return static_cast<int>(i);
        }
    }
    for (size_t i = 0; i < aTypeNames.size(); i++) {
        if (lower(aTypeNames[i].second).find("songcast") != std::string::npos) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

inline std::string DottedQuad(uint32_t aAddr)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
             aAddr & 0xff, (aAddr >> 8) & 0xff,
             (aAddr >> 16) & 0xff, (aAddr >> 24) & 0xff);
    return buf;
}
