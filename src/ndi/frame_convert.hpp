#pragma once
#include <cstdint>
#include <vector>

namespace hb::ndi {

// FourCC values of NDI video frames (NDIlib_FourCC_type_make(a,b,c,d) = a | b<<8 | c<<16 | d<<24).
constexpr std::uint32_t makeFourCc(char a, char b, char c, char d) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24);
}
constexpr std::uint32_t kFourCcBgra = makeFourCc('B', 'G', 'R', 'A');
constexpr std::uint32_t kFourCcBgrx = makeFourCc('B', 'G', 'R', 'X');
constexpr std::uint32_t kFourCcRgba = makeFourCc('R', 'G', 'B', 'A');
constexpr std::uint32_t kFourCcRgbx = makeFourCc('R', 'G', 'B', 'X');
constexpr std::uint32_t kFourCcUyvy = makeFourCc('U', 'Y', 'V', 'Y');

// Converts one captured NDI video frame to top-down, tightly packed BGRA8 (stride == width*4).
// `out` is RESIZED to width*height*4 here (it used to be written through without being sized, which wrote
// to a null pointer and crashed the app on the first received frame). Returns false - leaving `out`
// untouched - for a frame that is null, empty, absurdly large, has an unsupported FourCC or an
// inconsistent stride, so a caller treats it as "nothing this time" instead of reading out of bounds.
// `strideOrSize` is NDI's line_stride_or_data_size_in_bytes (<= 0: assume a tightly packed row).
bool convertVideoToBgra(int width, int height, std::uint32_t fourCc, const std::uint8_t* data, int strideOrSize,
                        std::vector<std::uint8_t>& out);

}  // namespace hb::ndi
