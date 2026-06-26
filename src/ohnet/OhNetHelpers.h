#pragma once

#include <string>

#include <OpenHome/Buffer.h>

inline std::string ToStd(const OpenHome::Brx& aBuf)
{
    return std::string(reinterpret_cast<const char*>(aBuf.Ptr()), aBuf.Bytes());
}
