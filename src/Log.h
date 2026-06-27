#pragma once

#include <cstdarg>
#include <cstdio>

inline void ohp_log(const char* level, const char* fmt, ...)
    __attribute__((format(printf, 2, 3)));

inline void ohp_log(const char* level, const char* fmt, ...)
{
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "[%s] ", level);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf + n, sizeof(buf) - static_cast<size_t>(n), fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", buf);
}

#undef LOG_INFO
#undef LOG_WARN
#undef LOG_ERR
#define LOG_INFO(...)  ohp_log("info", __VA_ARGS__)
#define LOG_WARN(...)  ohp_log("warn", __VA_ARGS__)
#define LOG_ERR(...)   ohp_log("err ", __VA_ARGS__)
