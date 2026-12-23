// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/webp.hpp"

#include <webp/encode.h>

namespace lundukepaint {

bool encode_webp_memory(const std::uint8_t* rgba, int width, int height, int stride, bool lossless,
                        int quality, std::vector<std::uint8_t>& out, std::string& error) {
  out.clear();
  if (rgba == nullptr || width < 1 || height < 1) {
    error = "Nothing to save";
    return false;
  }
  if (width > 16383 || height > 16383) {
    error = "WebP images cannot be larger than 16383 pixels on a side";
    return false;
  }
  if (quality < 1) {
    quality = 1;
  }
  if (quality > 100) {
    quality = 100;
  }
  std::uint8_t* encoded = nullptr;
  std::size_t size = 0;
  if (lossless) {
    size = WebPEncodeLosslessRGBA(rgba, width, height, stride, &encoded);
  } else {
    size = WebPEncodeRGBA(rgba, width, height, stride, static_cast<float>(quality), &encoded);
  }
  if (encoded == nullptr || size < 1) {
    error = "Could not encode WebP";
    return false;
  }
  out.assign(encoded, encoded + size);
  WebPFree(encoded);
  return true;
}

}  // namespace lundukepaint
