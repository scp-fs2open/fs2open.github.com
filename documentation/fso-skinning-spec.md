# FreeSpace Open POF skinning (23.02)

Skinning lets vertices on an existing POF mesh follow several animated POF submodels at once. The model's normal submodel animation drives the bones. The SKIN format itself does not add an animation timeline, an importer, or a separate bone hierarchy.

## Asset format

Author the base model as POF version 2302 with its usual geometry, submodel IDs, parents, and bind offsets. Positions and offsets still use normal POF model coordinates; the `SKIN` payload adds no positions, transforms, or units. Its weights are dimensionless.

Add a top-level chunk with literal bytes `SKIN` and the normal signed 32-bit POF payload length (excludes the eight-byte chunk header). All numbers below are little-endian:

| Scope | Data |
| --- | --- |
| Payload header | `u32` skin format version (1), `u32` section count |
| Each section | `i32` mesh submodel ID, `u32` vertex count |
| Each vertex | Four `u32` bone submodel IDs, followed by four IEEE-754 `f32` weights (32 bytes total) |

- Mesh and bone IDs are zero-based indices into the same POF submodel table, not names, parent-relative numbers, or indices into a separate bone list. Each mesh can be listed only once across the model's skin chunks, and every bone ID must be in range, including slots with weight zero.
- Write exactly one record per source point in the mesh's BSP `DEFPOINTS` order, not per triangle corner or renderer vertex. Render vertices split at UV or normal seams inherit the same source point's weights. Each section must contain at least one point.
- Weights must be finite and non-negative, with a positive total per record. The loader normalizes them. To bind a point entirely to one bone, use that bone in slot 0, weights `1,0,0,0`, and valid IDs in unused slots. To leave the point following its mesh rigidly, use the mesh's own submodel ID as the sole influence. Omit a section to leave an entire submodel rigid.
- For a minimal version 1 chunk use exactly `8 + Σ(8 + 32 × vertex_count)` payload bytes. The reader allows trailing extension bytes. Place the chunk after the normal model chunks so a corrupt chunk envelope cannot stop the reader before it has loaded essential geometry.

## Rendering and fallback

The loader discards all skin sections, rather than attaching partial data, if a section is invalid (for example, a bad count, duplicate mesh ID, invalid influence, or cyclic bind chain). A missing/empty chunk leaves an ordinary rigid model. A usable base model also renders rigid when the active renderer cannot support the skinning layout/shaders or the model exceeds its transform-buffer limit. The load-time limit allows for up to 12 transform-buffer texels per submodel (three four-texel matrices at peak). The per-frame arena is shared, so model admission does not guarantee space for every simultaneous draw. An invalid chunk length that extends beyond the file has no trustworthy next chunk boundary: reading stops there, so this cannot rescue a POF whose essential chunks are missing or corrupt.

The main draw uses the current skin palette. Vulkan motion-vector draws can additionally use the previous palette to account for animation within the mesh, not just camera/object motion. Without previous pose data they use the current pose for the previous projection. Raster shadow maps use the current pose. Skinned models are excluded from Vulkan ray-tracing acceleration structures; do not expect ray-traced skinned shadows. If the per-frame transform buffer fills up, the main draw uses a rigid instance fallback; the shadow pass skips the affected caster rather than reading outside the buffer.

## Renderer acceptance test

1. Use one known-good POF with a contiguous strip or simple mesh, one root, and one animated child submodel rotating about a visible joint. Bind one end to the root, the other to the child, and at least one intermediate point 50/50. Put the model over a lit receiver so its shadow is visible. Keep the ship and camera still while the joint moves. Make two otherwise identical copies: one with no `SKIN` chunk, and one with the single 50/50 point's first bone ID changed to the number of submodels (one past the end), leaving the chunk length valid.
2. Run the same mission with `-opengl -shadow_quality 2` and `-vulkan -shadow_quality 2` separately. Confirm the actual backend in the log and select raster shadow maps rather than Raytraced in the shadow method option. Capture the rest pose and a bent pose in each renderer: the strip must match the rigid copy at rest, bend continuously at the joint in motion, and cast a matching bent raster shadow. Check that the rigid and malformed copies do not bend, that the malformed copy reports invalid skinning, and that there are no shader compile/link or validation errors.
3. On Vulkan, repeat with motion vectors active (for example `-vulkan -fsr 1` on supported hardware, and confirm motion vectors are active). With camera and object fixed, capture successive frames or inspect the motion-vector attachment. Moving vertices should generate motion; the stationary root and an unskinned control should not. Also check fresh spawn/first frame for a false motion streak.
4. Separately force skinning capability off or lower the reported texture-buffer limit in a local diagnostic build, then load the valid asset: it must fall back to rigid with the reason logged. For frame-capacity coverage, set a temporary low per-frame matrix limit in a local diagnostic build and spawn enough copies to exceed it: later color draws should remain rigid and the affected shadow casters should be skipped without a crash, buffer overrun, or stale transforms.

The parser and CPU pose tests do not prove any renderer result above. Record the build/commit, renderer, GPU/driver, exact fixture, logs, and frame captures before calling either renderer verified.
