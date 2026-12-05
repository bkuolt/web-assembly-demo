# ADR 0002: Linear HDR Working Space & sRGB Surface Parity

- **Status:** Accepted
- **Context:** Swapchain surfaces can be either `BGRA8Unorm` (manual sRGB encode) or `BGRA8UnormSrgb` (hardware sRGB encode). Applying grading or 8-bit dithering before the sRGB switch causes 12x quantization mismatch.
- **Decision:** All lighting, post-processing, and grading run in linear `RGBA16Float`. Final 8-bit triangular dithering runs on sRGB-encoded values, and for `isSrgbSurface == 1u` converts back to linear before hardware sRGB encode.
- **Consequences:** Bit-identical output (<= 1 LSB) across `Unorm` and `UnormSrgb` surfaces.
