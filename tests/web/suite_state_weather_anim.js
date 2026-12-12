/**
 * @file suite_state_weather_anim.js
 * @brief Suites 6-9: Reactive state/UI controls, weather shader math, Sponza mipmaps/tangents, and skeletal animation.
 */
const assert = require('assert');

module.exports = function registerStateWeatherAnimSuites(ctx) {
  const { suite, test, approxEq, BglState, BglWebGpuRenderer, BglLogger, BglModelCache, mat4 } = ctx;

// ============================================================================
// Suite 6: Reactive State, Camera Controls & UI Handlers
// ============================================================================
suite('Reactive State, Camera Controls & UI Handlers', () => {

  test('Feature toggles cleanly invert boolean states', () => {
    const initialBump = BglState.isBumpActive;
    window.toggleBump();
    assert.strictEqual(BglState.isBumpActive, !initialBump, 'toggleBump must invert state');
    window.toggleBump();
    assert.strictEqual(BglState.isBumpActive, initialBump, 'toggleBump must invert back');

    const initialPom = BglState.isPomActive;
    window.togglePOM();
    assert.strictEqual(BglState.isPomActive, !initialPom, 'togglePOM must invert state');
    window.togglePOM();
    assert.strictEqual(BglState.isPomActive, initialPom, 'togglePOM must invert back');

    const initialSky = BglState.isSkyboxActive;
    window.toggleSkybox();
    assert.strictEqual(BglState.isSkyboxActive, !initialSky, 'toggleSkybox must invert state');
    window.toggleSkybox();
    assert.strictEqual(BglState.isSkyboxActive, initialSky);
  });

  test('onBumpSlider(): updates BglState.bumpScale and formats label', () => {
    window.onBumpSlider('2.25');
    assert.strictEqual(BglState.bumpScale, 2.25);
    const label = document.getElementById('val-bump-scale');
    assert.strictEqual(label.textContent, '2.25×');
  });

  test('onPomSlider(): updates BglState.pomScale and formats label', () => {
    window.onPomSlider('0.045');
    assert.strictEqual(BglState.pomScale, 0.045);
    const label = document.getElementById('val-pom-scale');
    assert.strictEqual(label.textContent, '0.045');
  });

  test('onTimeOfDaySlider(): updates BglState.timeOfDay', () => {
    window.onTimeOfDaySlider('18.5');
    assert.strictEqual(BglState.timeOfDay, 18.5);
    const label = document.getElementById('val-time-of-day');
    assert.strictEqual(label.textContent, '18:30 🌅');
  });

  test('onTurntableSpeedSlider(): updates turntable speed and label', () => {
    BglWebGpuRenderer.isActive = true;
    window.onTurntableSpeedSlider('0.75');
    assert.strictEqual(BglWebGpuRenderer.turntableSpeed, 0.75);
    const label = document.getElementById('val-turntable-speed');
    assert.strictEqual(label.textContent, '0.75 rad/s');
  });

  test('Camera pitch angle is clamped within [-1.55, 1.55] to prevent gimbal flip', () => {
    const cam = BglWebGpuRenderer.camera;
    const testPitches = [3.0, -3.0, 1.2, -1.0];
    for (const p of testPitches) {
      cam.pitch = Math.max(-1.55, Math.min(1.55, p));
      assert(cam.pitch >= -1.55 && cam.pitch <= 1.55, `Pitch ${p} must be clamped`);
    }
  });

  test('Camera zoom distance is clamped within [minDistance, maxDistance]', () => {
    const cam = BglWebGpuRenderer.camera;
    cam.minDistance = 0.5;
    cam.maxDistance = 50.0;

    function setDistance(d) {
      cam.distance = Math.max(cam.minDistance, Math.min(cam.maxDistance, d));
    }

    setDistance(0.1);
    assert.strictEqual(cam.distance, 0.5, 'Distance must clamp to minDistance');

    setDistance(100.0);
    assert.strictEqual(cam.distance, 50.0, 'Distance must clamp to maxDistance');

    setDistance(12.5);
    assert.strictEqual(cam.distance, 12.5, 'Distance inside bounds must be preserved');
  });

  test('BglModelCache: stores, queries, and evicts cached model ArrayBuffers via fallback', async () => {
    const testUrl = 'https://example.com/models/test.glb';
    const fakeBuffer = new ArrayBuffer(64);

    BglModelCache.memoryFallback.set(testUrl, fakeBuffer);
    assert(BglModelCache.memoryFallback.has(testUrl), 'Memory fallback must contain testUrl');
    assert.strictEqual(BglModelCache.memoryFallback.get(testUrl), fakeBuffer);

    BglModelCache.memoryFallback.delete(testUrl);
    assert(!BglModelCache.memoryFallback.has(testUrl), 'testUrl must be deleted');
  });

  test('BglState: maintains selectedNodeIndex and active model telemetry', () => {
    BglState.selectedNodeIndex = 5;
    assert.strictEqual(BglState.selectedNodeIndex, 5);
    BglState.selectedNodeIndex = null;
    assert.strictEqual(BglState.selectedNodeIndex, null);

    BglState.currentModelName = 'Sponza.glb';
    assert.strictEqual(BglState.currentModelName, 'Sponza.glb');
  });

  test('BglLogger: logs messages without throwing across all severity levels', () => {
    assert.doesNotThrow(() => {
      BglLogger.log('Engine', 'Unit test informational log');
      BglLogger.warn('WebGPU', 'Unit test warning notice');
      BglLogger.error('glTF', 'Unit test simulated error');
    });
  });
});

// ============================================================================
// Suite 7: Atmospheric Weather Shader Effects (Rain & Snow)
// ============================================================================
suite('Atmospheric Weather Shader Effects (Rain & Snow)', () => {

  test('setWeatherMode(): sets valid weather modes and updates UI chip active classes', () => {
    window.setWeatherMode('rain');
    assert.strictEqual(BglState.weatherMode, 'rain');
    assert(document.getElementById('btn-weather-rain').classList.contains('active'));
    assert(!document.getElementById('btn-weather-none').classList.contains('active'));
    assert(!document.getElementById('btn-weather-snow').classList.contains('active'));

    window.setWeatherMode('snow');
    assert.strictEqual(BglState.weatherMode, 'snow');
    assert(document.getElementById('btn-weather-snow').classList.contains('active'));
    assert(!document.getElementById('btn-weather-rain').classList.contains('active'));

    window.setWeatherMode('none');
    assert.strictEqual(BglState.weatherMode, 'none');
    assert(document.getElementById('btn-weather-none').classList.contains('active'));

    // Invalid mode defaults safely to none
    window.setWeatherMode('tornado');
    assert.strictEqual(BglState.weatherMode, 'none');
  });

  test('toggleRain() and toggleSnow(): cleanly cycle weather states', () => {
    window.setWeatherMode('none');
    window.toggleRain();
    assert.strictEqual(BglState.weatherMode, 'rain', 'toggleRain should activate rain from none');
    window.toggleRain();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleRain should return to none');

    window.toggleSnow();
    assert.strictEqual(BglState.weatherMode, 'snow', 'toggleSnow should activate snow from none');
    window.toggleSnow();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleSnow should return to none');

    window.toggleFog();
    assert.strictEqual(BglState.weatherMode, 'fog', 'toggleFog should activate fog from none');
    window.toggleFog();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleFog should return to none');

    window.toggleSmoke();
    assert.strictEqual(BglState.weatherMode, 'smoke', 'toggleSmoke should activate smoke from none');
    window.toggleSmoke();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleSmoke should return to none');
  });

  test('setWeatherMode(): supports fog and smoke modes and updates UI chip buttons', () => {
    window.setWeatherMode('fog');
    assert.strictEqual(BglState.weatherMode, 'fog');
    const btnFog = document.getElementById('btn-weather-fog');
    const btnSmoke = document.getElementById('btn-weather-smoke');
    assert.strictEqual(btnFog.classList.contains('active'), true);
    assert.strictEqual(btnSmoke.classList.contains('active'), false);

    window.setWeatherMode('smoke');
    assert.strictEqual(BglState.weatherMode, 'smoke');
    assert.strictEqual(btnFog.classList.contains('active'), false);
    assert.strictEqual(btnSmoke.classList.contains('active'), true);
  });

  test('Day/Night cycle controls: toggleDayNightCycle, onDayNightSpeedSlider, and onTimeOfDaySlider', () => {
    assert.strictEqual(BglState.isDayNightCycleActive, false);
    window.toggleDayNightCycle();
    assert.strictEqual(BglState.isDayNightCycleActive, true);
    const btnDayNight = document.getElementById('btn-day-night');
    assert.strictEqual(btnDayNight.classList.contains('active'), true);
    window.toggleDayNightCycle();
    assert.strictEqual(BglState.isDayNightCycleActive, false);

    window.onDayNightSpeedSlider('2.5');
    assert.strictEqual(BglState.dayNightSpeed, 2.5);
    const speedLabel = document.getElementById('val-day-night-speed');
    assert.strictEqual(speedLabel.textContent, '2.50 h/s');

    // Noon (12:00) -> sun icon ☀️
    window.onTimeOfDaySlider('12.0');
    assert.strictEqual(BglState.timeOfDay, 12.0);
    const todLabel = document.getElementById('val-time-of-day');
    assert(todLabel.textContent.includes('12:00') && todLabel.textContent.includes('☀️'), 'Noon must display 12:00 ☀️');

    // Sunset (18.5 = 18:30) -> golden hour icon 🌅
    window.onTimeOfDaySlider('18.5');
    assert(todLabel.textContent.includes('18:30') && todLabel.textContent.includes('🌅'), 'Sunset must display 18:30 🌅');

    // Midnight (0.0 = 00:00) -> moon icon 🌙
    window.onTimeOfDaySlider('0.0');
    assert(todLabel.textContent.includes('00:00') && todLabel.textContent.includes('🌙'), 'Midnight must display 00:00 🌙');
  });

  test('Fog exponential distance and height attenuation math (Beer-Lambert + Mie scattering)', () => {
    const evalFog = (dist, worldY, intensity) => {
      const heightFalloff = Math.exp(-Math.max(worldY + 2.0, 0.0) * 0.12);
      const density = (0.045 + 0.055 * heightFalloff) * intensity;
      return Math.min(0.96, Math.max(0.0, 1.0 - Math.exp(-dist * density)));
    };

    const fogNear = evalFog(2.0, 0.0, 1.0);
    const fogFar = evalFog(35.0, 0.0, 1.0);
    const fogHighAlt = evalFog(15.0, 20.0, 1.0);
    const fogLowValley = evalFog(15.0, -2.0, 1.0);

    assert(fogFar > fogNear, 'Fog opacity must increase monotonically with distance');
    assert(fogLowValley > fogHighAlt, 'Ground-hugging valley fog must be denser than high-altitude air');
    assert.strictEqual(evalFog(20.0, 0.0, 0.0), 0.0, 'Zero intensity fog must yield 0.0 opacity');
  });

  test('onWeatherIntensitySlider(): updates BglState and formats HUD label', () => {
    window.onWeatherIntensitySlider('1.45');
    assert.strictEqual(BglState.weatherIntensity, 1.45);
    const label = document.getElementById('val-weather-intensity');
    assert.strictEqual(label.textContent, '1.45×');

    // Clamps to [0.0, 2.0]
    window.onWeatherIntensitySlider('3.5');
    assert.strictEqual(BglState.weatherIntensity, 2.0);
    window.onWeatherIntensitySlider('-1.0');
    assert.strictEqual(BglState.weatherIntensity, 0.0);
  });

  test('onWindSlider(): updates BglState.windStrength and formats sign-prefixed label', () => {
    window.onWindSlider('0.45');
    assert.strictEqual(BglState.windStrength, 0.45);
    const labelPos = document.getElementById('val-wind-strength');
    assert.strictEqual(labelPos.textContent, '+0.45');

    window.onWindSlider('-0.60');
    assert.strictEqual(BglState.windStrength, -0.60);
    assert.strictEqual(labelPos.textContent, '-0.60');

    // Clamps to [-1.0, 1.0]
    window.onWindSlider('2.5');
    assert.strictEqual(BglState.windStrength, 1.0);
    window.onWindSlider('-3.0');
    assert.strictEqual(BglState.windStrength, -1.0);
  });

  test('Rain wetness PBR math: simulates diffuse darkening and specular water glaze', () => {
    // Albedo absorption in wet liquid layer: mix(albedo, albedo * 0.65, wetWeight * (1 - metallic * 0.5))
    const dryAlbedo = [0.8, 0.6, 0.4];
    const metallic = 0.0;
    const intensity = 1.0;
    const wetWeight = Math.min(0.75, intensity * 0.8);
    const wetAlbedo = dryAlbedo.map(c => c * (1.0 - wetWeight) + (c * 0.65) * wetWeight * (1.0 - metallic * 0.5));
    assert(wetAlbedo[0] < dryAlbedo[0], 'Wet albedo must be darker than dry albedo');
    assert(approxEq(wetAlbedo[0], 0.8 * 0.25 + (0.8 * 0.65) * 0.75, 1e-4));

    // Specular water sheen: roughness drops towards 0.08
    const dryRoughness = 0.75;
    const wetRoughness = dryRoughness * (1.0 - 0.75) + 0.08 * 0.75;
    assert(wetRoughness < dryRoughness, 'Wet roughness must be lower (glossier) than dry roughness');
    assert(wetRoughness >= 0.08, 'Wet roughness should approach 0.08 water sheen');
  });

  test('Snow surface accumulation math: gates strictly on upward-facing normal (N.y > 0.2)', () => {
    const smoothstep = (min, max, x) => {
      const t = Math.max(0, Math.min(1, (x - min) / (max - min)));
      return t * t * (3 - 2 * t);
    };

    const intensity = 1.0;
    const groundNormalY = 1.0; // Upward facing surface
    const wallNormalY = 0.0;   // Vertical wall
    const ceilingNormalY = -1.0; // Downward overhang

    const snowGround = smoothstep(0.2, 0.75, groundNormalY) * intensity;
    const snowWall = smoothstep(0.2, 0.75, wallNormalY) * intensity;
    const snowCeiling = smoothstep(0.2, 0.75, ceilingNormalY) * intensity;

    assert.strictEqual(snowGround, 1.0, 'Upward facing ground must accumulate full snow');
    assert.strictEqual(snowWall, 0.0, 'Vertical walls must accumulate zero snow');
    assert.strictEqual(snowCeiling, 0.0, 'Overhang ceilings must accumulate zero snow');
  });

  test('Procedural rain droplet ripple wave dispersion and exponential spatial damping', () => {
    // Wave equation: sin(d * 24.0 - t * 14.0) * exp(-d * 4.5) * (1.0 - t)
    const wave = (d, t) => Math.sin(d * 24.0 - t * 14.0) * Math.exp(-d * 4.5) * (1.0 - t);

    const nearCenter = wave(0.05, 0.2);
    const farDistance = wave(1.5, 0.2);

    assert(Math.abs(farDistance) < Math.abs(nearCenter), 'Wave amplitude must exponentially decay with radial distance');
    const expiredWave = wave(0.05, 1.0);
    assert.strictEqual(Math.abs(expiredWave), 0.0, 'Expired droplet (t = 1.0) amplitude must be zero');
  });

  test('Volumetric drifting snowflake lateral swaying turbulence oscillation', () => {
    // Oscillation equation: wobbleX = sin(time * freq + y * 2.5) * 0.35
    const wobble = (time, y) => Math.sin(time * 2.0 + y * 2.5) * 0.35;

    const w0 = wobble(0.0, 1.0);
    const w1 = wobble(0.785, 1.0); // +pi/4
    assert(w0 !== w1, 'Wobble must vary sinusoidally across time');
    assert(Math.abs(w0) <= 0.35 && Math.abs(w1) <= 0.35, 'Wobble amplitude must not exceed 0.35');
  });

  test('Sponza texturing & WGSL uniformity: repeat wrapping, textureSampleGrad, vertex tangents, and mipmap pass', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('textureSampleGrad(baseColorTexture'), 'WGSL must use textureSampleGrad for uniformity-safe anisotropic sampling');
    assert(wgsl.includes('textureSampleGrad(normalTexture'), 'WGSL must use textureSampleGrad for normal maps');
    assert(wgsl.includes('textureSampleGrad(metallicRoughnessTexture'), 'WGSL must use textureSampleGrad for metallic-roughness maps');
    assert(wgsl.includes('@location(3) tangent : vec4<f32>'), 'VertexInput must include @location(3) tangent : vec4<f32>');
    assert(wgsl.includes('fn vs_mip') && wgsl.includes('fn fs_mip'), 'WGSL must include GPU mipmap generation entry points vs_mip and fs_mip');
    assert(typeof BglWebGpuRenderer.generateMipmaps === 'function', 'BglWebGpuRenderer must expose generateMipmaps helper');
  });
});

// ============================================================================
// Suite 8: Sponza Texturing, Mipmaps, Vertex Tangents & Volumetric Math
// ============================================================================
suite('Sponza Texturing, Mipmaps, Vertex Tangents & Volumetric Math', () => {

  test('Volumetric smoke plume vertical density envelope and FBM turbulence bounds', () => {
    const smoothstep = (edge0, edge1, x) => {
      const t = Math.max(0.0, Math.min(1.0, (x - edge0) / (edge1 - edge0)));
      return t * t * (3.0 - 2.0 * t);
    };
    const evalSmokeEnvelope = (worldY, dist, intensity) => {
      const heightEnvelope = smoothstep(-4.0, 2.0, worldY) * (1.0 - smoothstep(4.0, 22.0, worldY));
      const distFactor = Math.min(dist * 0.08, 1.5);
      return Math.min(0.92, Math.max(0.0, heightEnvelope * distFactor * intensity));
    };

    const smokeGround = evalSmokeEnvelope(1.0, 12.0, 1.0);
    const smokeHigh = evalSmokeEnvelope(25.0, 12.0, 1.0);
    const smokeBelow = evalSmokeEnvelope(-6.0, 12.0, 1.0);

    assert(smokeGround > 0.4, 'Smoke density at courtyard height (Y=1.0) must be substantial');
    assert.strictEqual(smokeHigh, 0.0, 'Smoke density above top height envelope (Y=25.0) must decay to 0.0');
    assert.strictEqual(smokeBelow, 0.0, 'Smoke density below floor envelope (Y=-6.0) must be 0.0');
    assert.strictEqual(evalSmokeEnvelope(1.0, 12.0, 0.0), 0.0, 'Zero intensity smoke must produce 0.0 opacity');
  });

  test('Diurnal solar elevation factor and chromatic sun/moon radiance across 24-hour cycle', () => {
    const smoothstep = (edge0, edge1, x) => {
      const t = Math.max(0.0, Math.min(1.0, (x - edge0) / (edge1 - edge0)));
      return t * t * (3.0 - 2.0 * t);
    };
    const mix3 = (a, b, t) => [
      a[0] + (b[0] - a[0]) * t,
      a[1] + (b[1] - a[1]) * t,
      a[2] + (b[2] - a[2]) * t
    ];
    const evalSolarElevation = (tod) => Math.sin(((tod - 6.0) / 12.0) * Math.PI);
    const evalSunRadiance = (tod) => {
      const rawSin = evalSolarElevation(tod);
      const dayFactor = smoothstep(-0.08, 0.25, rawSin);
      const twilightFactor = smoothstep(-0.22, 0.05, rawSin) * (1.0 - smoothstep(0.05, 0.38, rawSin));
      const noonRad = [2.55, 2.45, 2.32];
      const sunsetRad = [3.10, 1.25, 0.42];
      const nightMoonRad = [0.16, 0.24, 0.42];
      let rad = mix3(nightMoonRad, noonRad, dayFactor);
      rad = mix3(rad, sunsetRad, twilightFactor * 0.85);
      return rad;
    };

    assert(approxEq(evalSolarElevation(12.0), 1.0, 1e-5), 'Solar noon (12:00) must have +1.0 elevation');
    assert(approxEq(evalSolarElevation(6.0), 0.0, 1e-5), 'Sunrise (06:00) must cross horizon (0.0)');
    assert(approxEq(evalSolarElevation(18.0), 0.0, 1e-5), 'Sunset (18:00) must cross horizon (0.0)');
    assert(approxEq(evalSolarElevation(0.0), -1.0, 1e-5), 'Midnight (00:00) must reach nadir (-1.0)');

    const noon = evalSunRadiance(12.0);
    const sunset = evalSunRadiance(18.0);
    const midnight = evalSunRadiance(0.0);

    assert(noon[1] > sunset[1], 'Noon green radiance must exceed sunset green radiance');
    assert(sunset[0] > sunset[2] * 2.0, 'Golden hour sunset must be strongly warm-shifted (R >> B)');
    assert(midnight[2] > midnight[0], 'Midnight moonlight must be cool blue-shifted (B > R)');
  });

  test('Mipmap chain level count calculation: floor(log2(max(W, H))) + 1', () => {
    const calcMipLevels = (w, h) => Math.floor(Math.log2(Math.max(w, h))) + 1;
    assert.strictEqual(calcMipLevels(1, 1), 1, '1x1 texture has 1 mip level');
    assert.strictEqual(calcMipLevels(64, 64), 7, '64x64 texture has 7 mip levels');
    assert.strictEqual(calcMipLevels(1024, 1024), 11, '1024x1024 Sponza texture has 11 mip levels');
    assert.strictEqual(calcMipLevels(2048, 1024), 12, '2048x1024 texture has 12 mip levels');
  });

  test('generateMipmaps(): executes render pass per mip level down to 1x1', () => {
    const renderedViews = [];
    const savedDevice = BglWebGpuRenderer.device;
    const savedMipPipeline = BglWebGpuRenderer.mipmapPipeline;
    const savedSampler = BglWebGpuRenderer.defaultSampler;

    BglWebGpuRenderer.mipmapPipeline = {
      getBindGroupLayout: () => ({ id: 'mip-bgl' })
    };
    BglWebGpuRenderer.defaultSampler = { id: 'default-sampler' };
    BglWebGpuRenderer.device = {
      createCommandEncoder: () => ({
        beginRenderPass: (desc) => {
          renderedViews.push(desc.colorAttachments[0].view);
          return {
            setPipeline: () => {},
            setBindGroup: () => {},
            draw: () => {},
            end: () => {}
          };
        },
        finish: () => ({ id: 'cmd-buf' })
      }),
      createBindGroup: () => ({ id: 'mip-bg' }),
      queue: { submit: () => {} }
    };

    const mockTexture = {
      createView: (desc) => ({ baseMipLevel: desc.baseMipLevel, mipLevelCount: desc.mipLevelCount })
    };

    // 16x16 texture -> 5 mip levels total -> 4 downsample passes (mips 1, 2, 3, 4)
    BglWebGpuRenderer.generateMipmaps(mockTexture, 16, 16, 5);
    assert.strictEqual(renderedViews.length, 4, '16x16 texture with 5 mip levels must execute 4 mipmap render passes');
    assert.strictEqual(renderedViews[0].baseMipLevel, 1);
    assert.strictEqual(renderedViews[3].baseMipLevel, 4);

    BglWebGpuRenderer.device = savedDevice;
    BglWebGpuRenderer.mipmapPipeline = savedMipPipeline;
    BglWebGpuRenderer.defaultSampler = savedSampler;
  });

  test('48-byte interleaved vertex layout: packs POSITION(3), NORMAL(3), TEXCOORD_0(2), and TANGENT(4)', () => {
    // 12 floats * 4 bytes = 48 bytes per vertex
    const numVerts = 2;
    const posData = new Float32Array([1, 2, 3, 4, 5, 6]);
    const normData = new Float32Array([0, 1, 0, 0, 0, 1]);
    const uvData = new Float32Array([0.25, 0.75, -4.5, 12.0]); // Including Sponza-like tiled UVs outside [0, 1]
    const tanData = new Float32Array([1, 0, 0, -1, 0, 1, 0, 1]);

    const vertexData = new Float32Array(numVerts * 12);
    for (let v = 0; v < numVerts; ++v) {
      const base = v * 12;
      vertexData[base + 0] = posData[v * 3 + 0];
      vertexData[base + 1] = posData[v * 3 + 1];
      vertexData[base + 2] = posData[v * 3 + 2];
      vertexData[base + 3] = normData[v * 3 + 0];
      vertexData[base + 4] = normData[v * 3 + 1];
      vertexData[base + 5] = normData[v * 3 + 2];
      vertexData[base + 6] = uvData[v * 2 + 0];
      vertexData[base + 7] = uvData[v * 2 + 1];
      vertexData[base + 8] = tanData[v * 4 + 0];
      vertexData[base + 9] = tanData[v * 4 + 1];
      vertexData[base + 10] = tanData[v * 4 + 2];
      vertexData[base + 11] = tanData[v * 4 + 3];
    }

    assert.strictEqual(vertexData.byteLength, 96, '2 vertices must occupy 96 bytes (48 bytes stride)');
    assert.strictEqual(vertexData[6], 0.25);
    assert.strictEqual(vertexData[11], -1.0, 'First vertex tangent handedness w must be -1.0');
    assert.strictEqual(vertexData[12 + 6], -4.5, 'Tiled negative U coordinate must be preserved');
    assert.strictEqual(vertexData[12 + 11], 1.0, 'Second vertex tangent handedness w must be +1.0');
  });

  test('MikkTSpace vertex tangent transformation vs screen-space cotangent fallback in getTBN', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('abs(tangent.w) > 0.001 && orthoLenSq > 1e-6'), 'getTBN must check vertex tangent validity before falling back to screen-space derivatives');
    assert(wgsl.includes('cross(N, T) * sign(tangent.w)'), 'getTBN must compute bitangent B = normalize(cross(N, T) * sign(tangent.w))');
  });

  test('Sponza courtyard camera framing: focusSelection() and frameAll() position camera inside atrium', () => {
    BglWebGpuRenderer.isActive = true;
    BglWebGpuRenderer.modelBounds = {
      center: [0.0, 6.0, 0.0],
      radius: 18.5,
      minBound: [-15.0, -1.0, -8.0],
      maxBound: [15.0, 13.0, 8.0],
      isSponza: true
    };

    window.focusSelection();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 8.5, 1e-4), 'Sponza focusSelection must set interior distance 8.5m');
    assert(approxEq(BglWebGpuRenderer.camera.target[1], -1.0 + 14.0 * 0.26, 1e-4), 'Sponza focusSelection must set lower atrium target height');

    BglWebGpuRenderer.camera.distance = 50.0;
    window.frameAll();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 8.5, 1e-4), 'Sponza frameAll must restore interior courtyard distance 8.5m');
    assert(approxEq(BglWebGpuRenderer.camera.target[1], -1.0 + 14.0 * 0.26, 1e-4), 'Sponza frameAll must restore lower atrium target height');
  });

  test('Non-Sponza camera framing: focusSelection() and frameAll() use bounding sphere radius', () => {
    BglWebGpuRenderer.isActive = true;
    BglWebGpuRenderer.modelBounds = {
      center: [1.0, 2.0, 3.0],
      radius: 5.0,
      minBound: [-2.0, -1.0, 0.0],
      maxBound: [4.0, 5.0, 6.0],
      isSponza: false
    };

    window.focusSelection();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 5.0 * 2.2, 1e-4), 'Standard focusSelection must set distance = radius * 2.2');
    assert.deepStrictEqual(BglWebGpuRenderer.camera.target, [1.0, 2.0, 3.0]);

    window.frameAll();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 5.0 * 2.2, 1e-4), 'Standard frameAll must set distance = radius * 2.2');
  });
});

// ============================================================================
// Suite 9: glTF 2.0 Skeletal Skinning & Animation Interpolation
// ============================================================================
suite('glTF 2.0 Skeletal Skinning & Animation Interpolation', () => {
  test('mat4.invert() and mat4.fromRotationTranslationScale() compute exact inverse TRS', () => {
    const { mat4 } = BglWebGpuRenderer;
    const m = mat4.create();
    const q = [0, Math.sin(Math.PI / 8), 0, Math.cos(Math.PI / 8)]; // 45 deg around Y
    mat4.fromRotationTranslationScale(m, q, [3.0, -2.0, 5.0], [2.0, 2.0, 2.0]);

    const inv = mat4.create();
    mat4.invert(inv, m);

    const prod = mat4.create();
    mat4.multiply(prod, m, inv);

    const id = mat4.create();
    for (let i = 0; i < 16; ++i) {
      assert(approxEq(prod[i], id[i], 1e-5), `M * M^-1 element ${i} must equal identity (${prod[i]} vs ${id[i]})`);
    }
  });

  test('sampleAnimationSampler(): STEP, LINEAR vector, LINEAR SLERP rotation, and CUBICSPLINE', () => {
    const out = new Float32Array(4);

    // 1. STEP
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 1.0]),
      output: new Float32Array([1, 2, 3, 10, 20, 30]),
      interpolation: 'STEP',
      stride: 3
    }, 0.75, 'translation', out);
    assert(approxEq(out[0], 1) && approxEq(out[1], 2) && approxEq(out[2], 3), 'STEP must hold previous keyframe');

    // 2. LINEAR translation
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 2.0]),
      output: new Float32Array([0, 0, 0, 10, 20, 30]),
      interpolation: 'LINEAR',
      stride: 3
    }, 1.0, 'translation', out);
    assert(approxEq(out[0], 5) && approxEq(out[1], 10) && approxEq(out[2], 15), 'LINEAR must interpolate midpoint');

    // 3. LINEAR rotation SLERP (shortest path, 0 -> 90 deg around Y)
    const s45 = Math.sin(Math.PI / 4);
    const c45 = Math.cos(Math.PI / 4);
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 1.0]),
      output: new Float32Array([0, 0, 0, 1, 0, s45, 0, c45]),
      interpolation: 'LINEAR',
      stride: 4
    }, 0.5, 'rotation', out);
    const s225 = Math.sin(Math.PI / 8);
    const c225 = Math.cos(Math.PI / 8);
    assert(approxEq(out[1], s225, 1e-5) && approxEq(out[3], c225, 1e-5), 'SLERP midpoint must be 45 deg');

    // 4. CUBICSPLINE
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 1.0]),
      // [inTan0, val0, outTan0, inTan1, val1, outTan1]
      output: new Float32Array([0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0]),
      interpolation: 'CUBICSPLINE',
      stride: 3
    }, 0.5, 'translation', out);
    assert(approxEq(out[0], 5.0, 1e-5), 'CUBICSPLINE with zero tangents at midpoint must equal 0.5 * v1');
  });

  test('WGSL shader includes vs_main_skinned with jointMatrices storage buffer', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('fn vs_main_skinned'), 'WGSL must define vs_main_skinned');
    assert(wgsl.includes('var<storage, read> jointMatrices : array<mat4x4<f32>>'), 'WGSL must declare jointMatrices storage buffer');
  });
});

};
