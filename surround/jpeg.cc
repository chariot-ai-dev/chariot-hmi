#include "jpeg.hh"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <jpeglib.h>

namespace chariot_hmi {

bool encode_jpeg(const uint8_t* px, uint32_t w, uint32_t h, uint32_t stride, PixelOrder order,
                 uint32_t out_width, int quality, std::string& out, uint32_t* ow, uint32_t* oh) {
    // libjpeg ends the process on a size it does not accept: refuse it here
    if (!px || w == 0 || h == 0 || w > JPEG_MAX_DIMENSION || h > JPEG_MAX_DIMENSION) return false;
    const uint32_t bpp = order == PixelOrder::BGRA ? 4 : order == PixelOrder::GRAY ? 1 : 3;
    if (stride < w * bpp) return false;
    const uint32_t W = (out_width == 0 || out_width >= w) ? w : out_width;
    const uint32_t H = std::max<uint32_t>(1, uint32_t(uint64_t(h) * W / w));
    const bool gray = order == PixelOrder::GRAY;

    // Downscale + reorder into tightly packed RGB (or gray) rows.
    const uint32_t ob = gray ? 1 : 3;
    std::vector<uint8_t> buf(size_t(W) * H * ob);
    for (uint32_t y = 0; y < H; ++y) {
        const uint8_t* row = px + size_t(uint64_t(y) * h / H) * stride;
        uint8_t* dst = buf.data() + size_t(y) * W * ob;
        for (uint32_t x = 0; x < W; ++x) {
            const uint8_t* s = row + size_t(uint64_t(x) * w / W) * bpp;
            switch (order) {
            case PixelOrder::RGB: dst[0] = s[0]; dst[1] = s[1]; dst[2] = s[2]; break;
            case PixelOrder::BGR:
            case PixelOrder::BGRA: dst[0] = s[2]; dst[1] = s[1]; dst[2] = s[0]; break;
            case PixelOrder::GRAY: dst[0] = s[0]; break;
            }
            dst += ob;
        }
    }

    jpeg_compress_struct c{};
    jpeg_error_mgr err{};
    c.err = jpeg_std_error(&err);
    jpeg_create_compress(&c);
    unsigned char* mem = nullptr;
    unsigned long mem_size = 0;
    jpeg_mem_dest(&c, &mem, &mem_size);
    c.image_width = W;
    c.image_height = H;
    c.input_components = int(ob);
    c.in_color_space = gray ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, quality, TRUE);
    c.dct_method = JDCT_IFAST;
    jpeg_start_compress(&c, TRUE);
    while (c.next_scanline < c.image_height) {
        JSAMPROW r = buf.data() + size_t(c.next_scanline) * W * ob;
        jpeg_write_scanlines(&c, &r, 1);
    }
    jpeg_finish_compress(&c);
    out.assign(reinterpret_cast<const char*>(mem), mem_size);
    jpeg_destroy_compress(&c);
    std::free(mem);
    if (ow) *ow = W;
    if (oh) *oh = H;
    return true;
}

}  // namespace chariot_hmi
