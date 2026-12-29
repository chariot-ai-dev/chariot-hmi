// JPEG encoding of a picture for a browser (libjpeg-turbo through the libjpeg API), with a cheap nearest-neighbour
// downscale to `out_width` first.
#pragma once

#include <cstdint>
#include <string>

namespace chariot_hmi {

enum class PixelOrder { RGB, BGR, BGRA, GRAY };

// Encodes `w` x `h` pixels (rows of `stride` bytes) into `out`. out_width 0 = keep the width. Returns false
// on a bad frame (no pixels, a short stride, or larger than JPEG allows). Writes the encoded size into *ow / *oh.
bool encode_jpeg(const uint8_t* px, uint32_t w, uint32_t h, uint32_t stride, PixelOrder order,
                 uint32_t out_width, int quality, std::string& out, uint32_t* ow, uint32_t* oh);

}  // namespace chariot_hmi
