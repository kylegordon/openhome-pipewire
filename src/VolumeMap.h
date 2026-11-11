#pragma once
// Mapping between PipeWire's linear channel volume and the perceptual
// position used for OpenHome volume steps. The two functions must stay strict
// inverses of each other.

#include <cmath>

// Clamps to [0, 1]; NaN maps to 0 so it can never reach an integer cast.
inline float Clamp01(float aValue)
{
    if (!(aValue > 0.0f)) return 0.0f;
    if (aValue > 1.0f) return 1.0f;
    return aValue;
}

// PipeWire channelVolumes are linear gain [0,1], while desktop slider
// percentages are perceived loudness. Use a perceptual curve so ~50% in the
// shell maps close to ~50% of the OpenHome effective range.
inline float LinearToPerceptual(float aLinear)
{
    return std::cbrt(Clamp01(aLinear));
}

// Inverse of the above mapping when reflecting device volume back to PipeWire.
inline float PerceptualToLinear(float aPerceptual)
{
    const float p = Clamp01(aPerceptual);
    return p * p * p;
}
