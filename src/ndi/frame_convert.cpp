#include "ndi/frame_convert.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace hb::ndi {

namespace {
constexpr int kMaxDim = 16384;   // 16K; anything larger is a corrupt header, not a video frame
inline std::uint8_t clampByte(int v) { return static_cast<std::uint8_t>(std::clamp(v, 0, 255)); }
}  // namespace

bool convertVideoToBgra(int w, int h, std::uint32_t fourCc, const std::uint8_t* src, int strideOrSize,
                        std::vector<std::uint8_t>& out) {
    if (w <= 0 || h <= 0 || w > kMaxDim || h > kMaxDim || !src) return false;
    const std::size_t outBytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4;

    if (fourCc == kFourCcBgra || fourCc == kFourCcBgrx || fourCc == kFourCcRgba || fourCc == kFourCcRgbx) {
        const int stride = strideOrSize > 0 ? strideOrSize : w * 4;
        if (stride < w * 4) return false;
        out.resize(outBytes);
        const bool swapRb = fourCc == kFourCcRgba || fourCc == kFourCcRgbx;
        const bool opaque = fourCc == kFourCcBgrx || fourCc == kFourCcRgbx;
        for (int y = 0; y < h; ++y) {
            const std::uint8_t* srow = src + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
            std::uint8_t* drow = out.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
            if (!swapRb) {
                std::memcpy(drow, srow, static_cast<std::size_t>(w) * 4);
                if (opaque)
                    for (int x = 0; x < w; ++x) drow[x * 4 + 3] = 255;
            } else {
                for (int x = 0; x < w; ++x) {
                    drow[x * 4 + 0] = srow[x * 4 + 2];
                    drow[x * 4 + 1] = srow[x * 4 + 1];
                    drow[x * 4 + 2] = srow[x * 4 + 0];
                    drow[x * 4 + 3] = opaque ? std::uint8_t{255} : srow[x * 4 + 3];
                }
            }
        }
        return true;
    }

    if (fourCc == kFourCcUyvy) {   // BT.601; defensive fallback: our own receive request never asks for this
        const int stride = strideOrSize > 0 ? strideOrSize : w * 2;
        if (stride < w * 2) return false;
        out.assign(outBytes, 0);   // zero-fills the last column of an odd-width frame
        for (int y = 0; y < h; ++y) {
            const std::uint8_t* srow = src + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
            std::uint8_t* drow = out.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
            for (int x = 0; x + 1 < w; x += 2) {
                const int u = srow[x * 2 + 0], y0 = srow[x * 2 + 1], v = srow[x * 2 + 2], y1 = srow[x * 2 + 3];
                for (int k = 0; k < 2; ++k) {
                    const int yy = (k == 0 ? y0 : y1);
                    const int c = yy - 16, d = u - 128, e = v - 128;
                    std::uint8_t* dp = drow + static_cast<std::size_t>(x + k) * 4;
                    dp[0] = clampByte((298 * c + 516 * d + 128) >> 8);
                    dp[1] = clampByte((298 * c - 100 * d - 208 * e + 128) >> 8);
                    dp[2] = clampByte((298 * c + 409 * e + 128) >> 8);
                    dp[3] = 255;
                }
            }
        }
        return true;
    }
    return false;
}

}  // namespace hb::ndi
