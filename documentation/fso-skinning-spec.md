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

## Loader compatibility

The loader discards all skin sections, rather than attaching partial data, if a section is invalid (for example, a bad count, duplicate mesh ID, invalid influence, or cyclic bind chain). A missing/empty chunk leaves an ordinary rigid model. An invalid chunk length that extends beyond the file has no trustworthy next chunk boundary: reading stops there, so this cannot rescue a POF whose essential chunks are missing or corrupt.
