#pragma once

#include <glm/glm.hpp>

/* Colors are linear, with Rec. 709 / sRGB primaries (as the textures once decoded, the HDR maps and the shaders) */

/** Luminance of a linear Rec. 709 color (the same weights as LUMA in the shaders) */
inline float luminance(const glm::vec3 &c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }
