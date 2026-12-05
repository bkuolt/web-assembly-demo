# ADR 0001: Generational 64-Bit RHI Handles & RAII Ownership

- **Status:** Accepted
- **Context:** Raw backend pointers (`WGPUBuffer`, `VkImage`) cause use-after-free bugs when resources are destroyed out of order or referenced across async callbacks.
- **Decision:** `bgl::rhi::Handle<Tag>` packs `{uint32_t index, uint32_t generation}` into a 64-bit trivially-copyable non-owning value handle. Ownership is expressed exclusively via `bgl::rhi::Unique<H>` (`bgl::gpu::Owned*`).
- **Consequences:** Stale handle lookups are rejected in `O(1)` via generation mismatch; async callbacks (`MapReadAsync`) must retain an explicit backend reference (`wgpuBufferAddRef`) until unmapped.
