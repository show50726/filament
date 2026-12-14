# Filament Release Notes log

**If you are merging a PR into main**: please add the release note below, under the *Release notes

**If you are cherry-picking a commit into an rc/ branch**: add the release note under the
appropriate header in [RELEASE_NOTES.md](./RELEASE_NOTES.md).

## Release notes for next branch cut
- filamat: convert SKN (skinning and morphing) variant into a specialization constant. [⚠️ **Recompile Materials**]
- materials: `variantFilter: [skinning]` now removes the skinning and morphing code instead of
  shaders. Skinned or morphed renderables using such a material are drawn without animation
  instead of failing with a missing variant
- materials: `MATERIAL_HAS_SKINNING_OR_MORPHING` replaces `VARIANT_HAS_SKINNING_OR_MORPHING`.
  The old macro is no longer defined. Inside the new guard, use
  `if (RUNTIME_CONFIG_HAS_SKINNING_OR_MORPHING)` to check the current program.
- filamat: completely remove the SRE variant bit [⚠️ **New Material Version**]
- engine: align `View`'s `BufferPoolAllocator` to `alignof(PerRenderableData)` (16 bytes), fixing
  misaligned `PerRenderableData` staging buffers on platforms where `alignof(std::max_align_t)` is
  8 (such as 32-bit Android x86 and Apple ARM64) (#10922)