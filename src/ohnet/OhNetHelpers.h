#pragma once

#include <cstdint>
#include <string>

#include <OpenHome/Buffer.h>
#include <OpenHome/OsTypes.h>

#include "Helpers.h"

inline std::string ToStd(const OpenHome::Brx& aBuf)
{
    return std::string(reinterpret_cast<const char*>(aBuf.Ptr()), aBuf.Bytes());
}

inline std::string DottedQuad(const TIpAddress& aAddr)
{
    return DottedQuad(aAddr.iV4);
}
