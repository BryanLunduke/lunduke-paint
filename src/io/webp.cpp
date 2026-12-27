// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/webp.hpp"

#include "io/image_io.hpp"

#include <webp/decode.h>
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

bool webp_header_size(const std::uint8_t* data, std::size_t size, int& width, int& height) {
  width = 0;
  height = 0;
  if (data == nullptr || size < 12) {
    return false;
  }
  int w = 0;
  int h = 0;
  if (WebPGetInfo(data, size, &w, &h) == 0 || w < 1 || h < 1) {
    return false;
  }
  width = w;
  height = h;
  return true;
}

bool decode_webp_memory(const std::uint8_t* data, std::size_t size, std::vector<std::uint8_t>& rgba,
                        int& width, int& height, std::string& error) {
  rgba.clear();
  width = 0;
  height = 0;
  if (data == nullptr || size < 12) {
    error = "Truncated or corrupt WebP";
    return false;
  }
  int w = 0;
  int h = 0;
  if (WebPGetInfo(data, size, &w, &h) == 0 || w < 1 || h < 1) {
    error = "Could not decode WebP";
    return false;
  }
  if (w > kHardMaxSide || h > kHardMaxSide) {
    error = "Image is larger than 16384 on a side";
    return false;
  }
  {
    // WebPDecodeRGBA() rejects animated streams with a generic failure; say why.
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(data, size, &features) == VP8_STATUS_OK && features.has_animation) {
      error = "Animated WebP is not supported";
      return false;
    }
  }
  std::uint8_t* decoded = WebPDecodeRGBA(data, size, &w, &h);
  if (decoded == nullptr || w < 1 || h < 1) {
    if (decoded != nullptr) {
      WebPFree(decoded);
    }
    error = "Could not decode WebP";
    return false;
  }
  if (w > kHardMaxSide || h > kHardMaxSide) {
    WebPFree(decoded);
    error = "Image is larger than 16384 on a side";
    return false;
  }
  const std::size_t bytes =
      static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * static_cast<std::size_t>(4);
  rgba.assign(decoded, decoded + bytes);
  WebPFree(decoded);
  width = w;
  height = h;
  return true;
}

}  // namespace lundukepaint
