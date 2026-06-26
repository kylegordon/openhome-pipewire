#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>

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

inline std::string DottedQuad(uint32_t aAddr)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
             aAddr & 0xff, (aAddr >> 8) & 0xff,
             (aAddr >> 16) & 0xff, (aAddr >> 24) & 0xff);
    return buf;
}
