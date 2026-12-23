/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

// Span loops for 64-bit targets without SIMD, where the compiler expands every
// vector operation into scalar code. They process one pixel at a time in a
// 64-bit register, with byte i of the pixel (in memory order) in 16-bit lane i.
// The results are the same as those of the vector code.

SI uint64_t swar_unpack(uint32_t p) {
  uint64_t v = p;
  v = (v | (v << 16)) & 0x0000FFFF0000FFFFULL;
  return (v | (v << 8)) & 0x00FF00FF00FF00FFULL;
}

// All lanes must be in the range 0..255.
SI uint32_t swar_pack(uint64_t v) {
  v = (v | (v >> 8)) & 0x0000FFFF0000FFFFULL;
  return uint32_t(v | (v >> 16));
}

// (x * y + x) >> 8 for each lane of x, see muldiv255.
SI uint64_t swar_muldiv255(uint64_t x, uint32_t y) {
  return ((x * (y + 1)) >> 8) & 0x00FF00FF00FF00FFULL;
}

SI uint32_t swar_alpha(uint32_t p) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
  return p & 0xFF;
#else
  return p >> 24;
#endif
}

SI uint32_t swar_alpha(uint64_t v) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
  return uint32_t(v) & 0xFFFF;
#else
  return uint32_t(v >> 48);
#endif
}

// src + dst - dst * src.a, clamped like pack().
SI uint32_t swar_blend_over(uint32_t dst, uint64_t src) {
  uint64_t d = swar_unpack(dst);
  uint64_t r = src + d - swar_muldiv255(d, swar_alpha(src));
  if (uint64_t over = r & 0x0100010001000100ULL) {
    r = (r | ((over >> 8) * 0xFF)) & 0x00FF00FF00FF00FFULL;
  }
  return swar_pack(r);
}

// Interpolates between a and b with a fraction in the range 0..128. The same as
// a + (((b - a) * frac) >> 7).
SI uint64_t swar_lerp(uint64_t a, uint64_t b, uint32_t frac) {
  return ((a * (128 - frac) + b * frac) >> 7) & 0x00FF00FF00FF00FFULL;
}

SI uint64_t swar_first_pixel(WideRGBA8 c) { return bit_cast<U64>(c).x; }

// Blends a span with the premultiplied pixels returned by src(i). Returns false
// if the blend mode is not supported.
template <typename F>
static ALWAYS_INLINE bool swar_blend_span(uint32_t* buf, int len, F src) {
  switch (blend_key) {
    case BLEND_KEY(GL_ONE, GL_ONE_MINUS_SRC_ALPHA):
      for (int i = 0; i < len; i++) {
        if (uint64_t s = src(i)) {
          buf[i] = swar_alpha(s) == 0xFF ? swar_pack(s)
                                         : swar_blend_over(buf[i], s);
        }
      }
      return true;
    case MASK_BLEND_KEY(GL_ONE, GL_ONE_MINUS_SRC_ALPHA): {
      const uint8_t* mask = get_clip_mask(buf);
      for (int i = 0; i < len; i++) {
        if (mask[i]) {
          if (uint64_t s = swar_muldiv255(src(i), mask[i])) {
            buf[i] = swar_alpha(s) == 0xFF ? swar_pack(s)
                                           : swar_blend_over(buf[i], s);
          }
        }
      }
      return true;
    }
    default:
      return false;
  }
}

// Blends the output of a fragment shader.
static NO_INLINE bool swar_commit_pixels(uint32_t* buf, const vec4& c,
                                         int len) {
  if (blend_key == BLEND_KEY_NONE) {
    for (int i = 0; i < len; i++) {
      const uint64_t src =
          swar_pack_color(vec4_scalar(c.x[i], c.y[i], c.z[i], c.w[i]));
      if (src & ~0x00FF00FF00FF00FFULL) {
        return false;
      }
      buf[i] = swar_pack(src);
    }
    return true;
  }
  return swar_blend_span(buf, len, [&](int i) {
    return swar_pack_color(vec4_scalar(c.x[i], c.y[i], c.z[i], c.w[i]));
  });
}

static bool swar_blend_solid_span(uint32_t* buf, WideRGBA8 color, int len) {
  const uint64_t src = swar_first_pixel(color);
  if (blend_key == BLEND_KEY(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)) {
    // Backgrounds are mostly flat.
    uint32_t dst = 0;
    uint32_t result = swar_blend_over(dst, src);
    for (int i = 0; i < len; i++) {
      if (buf[i] != dst) {
        dst = buf[i];
        result = swar_blend_over(dst, src);
      }
      buf[i] = result;
    }
    return true;
  }
  return swar_blend_span(buf, len, [=](int) { return src; });
}
