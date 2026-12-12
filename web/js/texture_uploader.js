/**
 * @file js/texture_uploader.js
 * @brief Async glTF PBR texture decoding, deduplication cache, and GPU mipmap queuing.
 */
import { BglLogger } from './logger.js';
import { BglNetwork } from './network.js';
import { ALLOWED_IMAGE_MIMES } from './gltf_accessors.js';

/**
 * Bind and asynchronously upload all PBR textures referenced by `mat` onto `currentPrimRecords`.
 * @param {Object} ctx - { renderer, gltf, mat, currentPrimRecords, getBufferViewData, loadGen }
 */
export function uploadPrimitiveTextures({ renderer, gltf, mat, currentPrimRecords, getBufferViewData, loadGen }) {
  const loadTextureImage = (texInfo, viewSetter, flagBit) => {
    if (!texInfo || texInfo.index === undefined || !gltf.textures || !gltf.textures[texInfo.index]) return;
    const texObj = gltf.textures[texInfo.index];
    if (texObj.source === undefined || !gltf.images || !gltf.images[texObj.source]) return;
    const imgIdx = texObj.source;
    const imgObj = gltf.images[imgIdx];
    const isSrgbSlot = (flagBit === 1 || flagBit === 8);

    const applyView = (view) => {
      for (const pr of currentPrimRecords) {
        viewSetter(pr, view);
        pr.flags |= flagBit;
        pr.updateBindGroup();
      }
    };
    const deleteIfCurrentGen = () => {
      if (renderer._loadGeneration === loadGen) {
        renderer.textureCache.delete(imgIdx);
      }
    };

    if (renderer.textureCache.has(imgIdx)) {
      const cached = renderer.textureCache.get(imgIdx);
      if (flagBit === 4) cached.isNormal = true;
      if (isSrgbSlot) cached.isSrgb = true;
      if (cached.view) applyView(cached.view);
      else if (cached.waiters) cached.waiters.push(applyView);
      return;
    }

    renderer.textureCache.set(imgIdx, {
      texture: null,
      view: null,
      waiters: [applyView],
      isNormal: flagBit === 4,
      isSrgb: isSrgbSlot
    });

    const onImageReady = (bmp) => {
      try {
        if (!renderer.device || renderer._loadGeneration !== loadGen) {
          if (bmp && typeof bmp.close === 'function') bmp.close();
          if (!renderer.device) deleteIfCurrentGen();
          return;
        }
        const maxDim = (renderer.device.limits && renderer.device.limits.maxTextureDimension2D)
          ? renderer.device.limits.maxTextureDimension2D
          : 8192;
        if (!bmp || bmp.width <= 0 || bmp.height <= 0 || bmp.width > maxDim || bmp.height > maxDim) {
          BglLogger.warn('WebGPU', `Rejected texture #${imgIdx} with invalid dimensions ${bmp ? bmp.width : 0}x${bmp ? bmp.height : 0}.`);
          if (bmp && typeof bmp.close === 'function') bmp.close();
          deleteIfCurrentGen();
          return;
        }
        const mipLevelCount = Math.max(1, Math.floor(Math.log2(Math.max(bmp.width, bmp.height))) + 1);
        const gpuTex = renderer.device.createTexture({
          size: [bmp.width, bmp.height, 1],
          mipLevelCount,
          format: 'rgba8unorm',
          usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST | GPUTextureUsage.RENDER_ATTACHMENT
        });
        renderer.device.queue.copyExternalImageToTexture(
          { source: bmp },
          { texture: gpuTex, mipLevel: 0 },
          [bmp.width, bmp.height]
        );
        const prevEntry = renderer.textureCache.get(imgIdx);
        const isNormalMap = (flagBit === 4) || Boolean(prevEntry && prevEntry.isNormal);
        const isSrgbTex = !isNormalMap && (isSrgbSlot || Boolean(prevEntry && prevEntry.isSrgb));
        if (mipLevelCount > 1) {
          const mipMode = isNormalMap ? 'normal' : (isSrgbTex ? 'srgb' : 'linear');
          renderer.queueMipmapGeneration(gpuTex, bmp.width, bmp.height, mipLevelCount, mipMode);
        }
        if (typeof bmp.close === 'function') bmp.close();
        const gpuView = gpuTex.createView();
        const waiters = (prevEntry && prevEntry.waiters) ? prevEntry.waiters : [applyView];
        renderer.textureCache.set(imgIdx, { texture: gpuTex, view: gpuView, waiters: null, isNormal: isNormalMap, isSrgb: isSrgbTex });
        for (const fn of waiters) fn(gpuView);
      } catch (texErr) {
        deleteIfCurrentGen();
        BglLogger.warn('WebGPU', `Failed to upload texture image #${imgIdx}:`, texErr);
      }
    };

    const decodeBitmap = (srcObj) => {
      if (renderer._loadGeneration !== loadGen) return;
      createImageBitmap(srcObj, { colorSpaceConversion: 'none' }).then(onImageReady).catch(() => {
        if (renderer._loadGeneration !== loadGen) return;
        createImageBitmap(srcObj).then(onImageReady).catch((err) => {
          deleteIfCurrentGen();
          BglLogger.warn('WebGPU', `createImageBitmap failed for image #${imgIdx}:`, err);
        });
      });
    };

    if (imgObj.bufferView !== undefined) {
      const imgView = getBufferViewData(imgObj.bufferView);
      if (imgView) {
        const safeMime = (imgObj.mimeType && ALLOWED_IMAGE_MIMES.has(imgObj.mimeType)) ? imgObj.mimeType : 'image/png';
        decodeBitmap(new Blob([new Uint8Array(imgView.buffer, imgView.byteOffset, imgView.byteLength)], { type: safeMime }));
      } else {
        deleteIfCurrentGen();
      }
    } else if (typeof imgObj.uri === 'string') {
      const uriCheck = BglNetwork.validateAssetUrl(imgObj.uri, {
        allowData: true,
        allowCustomHttps: true,
        baseUrl: renderer.baseAssetUrl
      });
      if (!uriCheck.ok) {
        deleteIfCurrentGen();
        BglLogger.warn('WebGPU', `Blocked unsafe external texture URI #${imgIdx}: ${uriCheck.reason || 'Disallowed URI'}`);
      } else {
        const img = new Image();
        img.crossOrigin = 'anonymous';
        img.referrerPolicy = 'no-referrer';
        img.onload = () => decodeBitmap(img);
        img.onerror = () => {
          deleteIfCurrentGen();
          BglLogger.warn('WebGPU', `Failed to load external texture image #${imgIdx}: ${uriCheck.url}`);
        };
        img.src = uriCheck.url;
      }
    } else {
      deleteIfCurrentGen();
    }
  };

  if (mat.pbrMetallicRoughness) {
    if (mat.pbrMetallicRoughness.baseColorTexture) {
      loadTextureImage(mat.pbrMetallicRoughness.baseColorTexture, (pr, v) => { pr.baseColorView = v; }, 1);
    }
    if (mat.pbrMetallicRoughness.metallicRoughnessTexture) {
      loadTextureImage(mat.pbrMetallicRoughness.metallicRoughnessTexture, (pr, v) => { pr.mrView = v; }, 2);
    }
  }
  if (mat.normalTexture) loadTextureImage(mat.normalTexture, (pr, v) => { pr.normalView = v; }, 4);
  if (mat.emissiveTexture) loadTextureImage(mat.emissiveTexture, (pr, v) => { pr.emissiveView = v; }, 8);
  if (mat.occlusionTexture) loadTextureImage(mat.occlusionTexture, (pr, v) => { pr.occlusionView = v; }, 16);
}
