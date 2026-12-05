# WGSL Shader Binding & Layout Contracts

Dieses Dokument definiert die verbindlichen `@group` / `@binding`-Verträge, Alignment-Regeln und Farbraum-Konventionen für alle WGSL-Shader in `src/gpu/shaders/` und `src/ui/shaders/`.

## 1. Globale Alignment- & ABI-Regeln
- Alle Uniform-Structs (`common/uniforms.wgsl`) sind **16-Byte-aligned** und in C++ (`src/gpu/Uniforms.hpp`) via `static_assert(sizeof(T) % 16 == 0)` abgesichert.
- `PerDrawUniforms` und `MaterialUniforms` haben exakt **256 Bytes** Stride (`minUniformBufferOffsetAlignment`).
- `maxSampledTexturesPerShaderStage` darf im Standard-WebGPU-Pfad **16** über alle gebundenen `@group`s eines Shaders zusammen nicht überschreiten.

## 2. BindGroup-Layouts (`pbr.wgsl`)
| `@group` | Zweck | Typische Bindings |
| :--- | :--- | :--- |
| `@group(0)` | **Scene / Frame** | `SceneLightingUniforms` (UBO), IBL Cubemap + Irradiance + BRDF LUT, ShadowMap + Comparison Sampler, AO-Map |
| `@group(1)` | **Material** | `MaterialUniforms` (UBO), BaseColor (sRGB), MetallicRoughness (Linear), Normal (Linear), Occlusion (Linear), Emissive (sRGB), Extension-Maps, Material-Sampler |
| `@group(2)` | **Per-Draw** | `PerDrawUniforms` (Dynamic UBO, `hasDynamicOffset = true`) |

## 3. Farbraum- & Depth-Konventionen
- **Arbeitsraum (HDR):** `RGBA16Float` linear.
- **Albedo / Emissive / SheenColor / SpecularColor:** `RGBA8UnormSrgb` (Hardware-Decode nach Linear).
- **Normal / MetallicRoughness / AO / Thickness:** `RGBA8Unorm` (strikt Linear).
- **Tonemap & UI Output:** Dithering erfolgt im sRGB-Raum; bei `isSrgbSurface == 1u` wird vor Hardware-Encode sauber zurückkonvertiert (`[WGSL-02]`).
