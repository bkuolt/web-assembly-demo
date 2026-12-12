#!/usr/bin/env node
/**
 * @file compile_shaders_spirv.mjs
 * @brief Preprocesses modular WGSL shaders (#include / #pragma once), compiles them to SPIR-V (.spv)
 *        using naga-wasm with coordinate-space adjustment for Vulkan 1.3, and validates each binary
 *        with spirv-val.
 */

import { execFileSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const repoRoot = path.resolve(__dirname, "..");

async function loadNaga() {
    const candidates = [
        process.env.NAGA_WASM_PATH,
        "naga-wasm",
        path.join(repoRoot, "node_modules/naga-wasm/dist/node.js"),
    ].filter(Boolean);

    for (const candidate of candidates) {
        try {
            const spec = candidate.startsWith("/") ? pathToFileURL(candidate).href : candidate;
            return await import(spec);
        } catch {
            // Try next candidate
        }
    }
    throw new Error("Could not load 'naga-wasm'. Set NAGA_WASM_PATH or install naga-wasm.");
}

function preprocessWgsl(entryRelPath, shaderRootDir) {
    const pragmaOnceSet = new Set();
    const activeStack = [];
    const outputLines = [];

    function processFile(relPath) {
        const normPath = path.posix.normalize(relPath.replace(/\\/g, "/"));
        if (activeStack.includes(normPath)) {
            throw new Error(`Circular WGSL #include detected: ${normPath}`);
        }
        if (pragmaOnceSet.has(normPath)) {
            return;
        }

        const fullPath = path.resolve(shaderRootDir, normPath);
        if (!fs.existsSync(fullPath)) {
            throw new Error(`WGSL include not found: ${fullPath}`);
        }
        const content = fs.readFileSync(fullPath, "utf8");
        activeStack.push(normPath);

        for (const rawLine of content.split(/\r?\n/)) {
            const trimmed = rawLine.trim();
            if (trimmed === "#pragma once") {
                pragmaOnceSet.add(normPath);
                continue;
            }
            if (trimmed.startsWith("#include")) {
                const match = trimmed.match(/^#include\s+"([^"]+)"$/);
                if (!match) {
                    throw new Error(`Malformed #include in ${normPath}: ${trimmed}`);
                }
                const target = match[1];
                const baseDir = path.posix.dirname(normPath);
                let resolved = path.posix.normalize(target);
                if (baseDir !== "." && !resolved.startsWith(baseDir + "/")) {
                    const relCandidate = path.posix.normalize(`${baseDir}/${target}`);
                    if (fs.existsSync(path.resolve(shaderRootDir, relCandidate))) {
                        resolved = relCandidate;
                    }
                }
                processFile(resolved);
                outputLines.push("");
                continue;
            }
            outputLines.push(rawLine);
        }

        activeStack.pop();
    }

    processFile(entryRelPath);
    return outputLines.join("\n") + "\n";
}

/**
 * Strips OpDecorate ArrayStride (and OpMemberDecorate Offset) from types that are only used
 * in non-explicit-layout storage classes (e.g. Workgroup / Private / Function) to satisfy
 * Vulkan 1.3 VUID-StandaloneSpirv-None-10684 in spirv-val.
 */
function sanitizeSpirvExplicitLayouts(words) {
    const OP_DECORATE = 71;
    const OP_TYPE_ARRAY = 28;
    const OP_TYPE_RUNTIME_ARRAY = 29;
    const OP_TYPE_STRUCT = 30;
    const OP_TYPE_POINTER = 32;
    const DEC_BLOCK = 2;
    const DEC_BUFFER_BLOCK = 3;
    const DEC_ARRAY_STRIDE = 6;

    const blockStructs = new Set();
    const structMembers = new Map();
    const arrayElemTypes = new Map();
    const explicitPtrTargets = new Set();

    // First pass: collect Block structs, struct members, array element types, and explicit-layout pointer targets
    for (let i = 5; i < words.length; ) {
        const w0 = words[i];
        const count = w0 >>> 16;
        const op = w0 & 0xffff;
        if (count === 0) break;

        if (op === OP_DECORATE && count >= 3) {
            const target = words[i + 1];
            const dec = words[i + 2];
            if (dec === DEC_BLOCK || dec === DEC_BUFFER_BLOCK) {
                blockStructs.add(target);
            }
        } else if (op === OP_TYPE_STRUCT && count >= 2) {
            const id = words[i + 1];
            const members = [];
            for (let m = 2; m < count; m++) {
                members.push(words[i + m]);
            }
            structMembers.set(id, members);
        } else if ((op === OP_TYPE_ARRAY && count >= 4) || (op === OP_TYPE_RUNTIME_ARRAY && count >= 3)) {
            arrayElemTypes.set(words[i + 1], words[i + 2]);
        } else if (op === OP_TYPE_POINTER && count >= 4) {
            const storageClass = words[i + 2];
            const typeId = words[i + 3];
            // Storage classes requiring explicit layout: Uniform(2), PushConstant(9), StorageBuffer(12), PhysicalStorageBuffer(5349)
            if (storageClass === 2 || storageClass === 9 || storageClass === 12 || storageClass === 5349) {
                explicitPtrTargets.add(typeId);
            }
        }
        i += count;
    }

    // Transitively mark all types reachable from Block structs or explicit-layout pointers
    const requiresExplicitLayout = new Set([...blockStructs, ...explicitPtrTargets]);
    const queue = [...requiresExplicitLayout];
    while (queue.length > 0) {
        const curr = queue.pop();
        if (structMembers.has(curr)) {
            for (const m of structMembers.get(curr)) {
                if (!requiresExplicitLayout.has(m)) {
                    requiresExplicitLayout.add(m);
                    queue.push(m);
                }
            }
        }
        if (arrayElemTypes.has(curr)) {
            const elem = arrayElemTypes.get(curr);
            if (!requiresExplicitLayout.has(elem)) {
                requiresExplicitLayout.add(elem);
                queue.push(elem);
            }
        }
    }

    // Second pass: filter out OpDecorate ArrayStride on types not in requiresExplicitLayout
    const out = [words[0], words[1], words[2], words[3], words[4]];
    for (let i = 5; i < words.length; ) {
        const w0 = words[i];
        const count = w0 >>> 16;
        const op = w0 & 0xffff;
        if (count === 0) break;

        let skip = false;
        if (op === OP_DECORATE && count >= 3) {
            const target = words[i + 1];
            const dec = words[i + 2];
            if (dec === DEC_ARRAY_STRIDE && !requiresExplicitLayout.has(target)) {
                skip = true;
            }
        }

        if (!skip) {
            for (let k = 0; k < count; k++) {
                out.push(words[i + k]);
            }
        }
        i += count;
    }

    return new Uint32Array(out);
}

async function main() {
    const checkOnly = process.argv.includes("--check");
    const naga = await loadNaga();
    const gpuShaderRoot = path.join(repoRoot, "src/gpu/shaders");
    const gpuSpirvOutDir = path.join(gpuShaderRoot, "spirv");
    fs.mkdirSync(gpuSpirvOutDir, { recursive: true });

    const gpuEntries = fs
        .readdirSync(gpuShaderRoot, { withFileTypes: true })
        .filter((d) => d.isFile() && d.name.endsWith(".wgsl"))
        .map((d) => d.name)
        .sort();

    const jobs = [];
    for (const fileName of gpuEntries) {
        const stem = fileName.replace(/\.wgsl$/, "");
        jobs.push({
            label: `gpu/${fileName}`,
            entryRelPath: fileName,
            shaderRoot: gpuShaderRoot,
            outPath: path.join(gpuSpirvOutDir, `${stem}.spv`),
        });
    }

    jobs.push({
        label: "ui/ui.wgsl",
        entryRelPath: "ui.wgsl",
        shaderRoot: path.join(repoRoot, "src/ui/shaders"),
        outPath: path.join(repoRoot, "src/ui/shaders/ui.spv"),
    });

    const hasSpirvVal = fs.existsSync("/usr/bin/spirv-val");
    let compiledCount = 0;

    for (const job of jobs) {
        let wgslSource = preprocessWgsl(job.entryRelPath, job.shaderRoot);
        if (wgslSource.includes("binding_array<") && !wgslSource.includes("enable wgpu_binding_array;")) {
            wgslSource = "enable wgpu_binding_array;\n" + wgslSource;
        }
        let spvWords;
        try {
            spvWords = naga.translate({
                from: "wgsl",
                source: wgslSource,
                to: "spirv",
                options: {
                    flags: {
                        adjustCoordinateSpace: true,
                        labelVaryings: true,
                        clampFragDepth: true,
                    },
                },
            });
        } catch (err) {
            console.error(`Failed to compile ${job.label}:`, err.formatted || err.message || err);
            process.exit(1);
        }

        spvWords = sanitizeSpirvExplicitLayouts(spvWords);
        const byteBuf = Buffer.from(spvWords.buffer, spvWords.byteOffset, spvWords.byteLength);

        if (checkOnly) {
            if (!fs.existsSync(job.outPath)) {
                console.error(`SPIR-V drift: missing compiled shader ${job.outPath}`);
                process.exit(1);
            }
            const existing = fs.readFileSync(job.outPath);
            if (!existing.equals(byteBuf)) {
                console.error(`SPIR-V drift detected for ${job.label} (${job.outPath}); run compile_shaders_spirv.mjs`);
                process.exit(1);
            }
            if (hasSpirvVal) {
                try {
                    execFileSync("/usr/bin/spirv-val", ["--target-env", "vulkan1.3", job.outPath], {
                        stdio: "pipe",
                    });
                } catch (err) {
                    const stderr = err.stderr ? err.stderr.toString("utf8") : err.message;
                    console.error(`spirv-val failed for ${job.label} (${job.outPath}):\n${stderr}`);
                    process.exit(1);
                }
            }
            compiledCount++;
            continue;
        }

        fs.writeFileSync(job.outPath, byteBuf);

        if (hasSpirvVal) {
            try {
                execFileSync("/usr/bin/spirv-val", ["--target-env", "vulkan1.3", job.outPath], {
                    stdio: "pipe",
                });
            } catch (err) {
                const stderr = err.stderr ? err.stderr.toString("utf8") : err.message;
                console.error(`spirv-val failed for ${job.label} (${job.outPath}):\n${stderr}`);
                process.exit(1);
            }
        }
        compiledCount++;
    }

    console.log(
        `Successfully compiled and validated ${compiledCount} WGSL shaders to SPIR-V (${hasSpirvVal ? "spirv-val vulkan1.3 OK" : "no spirv-val"}).`
    );
}

main().catch((err) => {
    console.error(err);
    process.exit(1);
});
