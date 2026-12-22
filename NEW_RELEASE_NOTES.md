# Filament Release Notes log

**If you are merging a PR into main**: please add the release note below, under the *Release notes

**If you are cherry-picking a commit into an rc/ branch**: add the release note under the
appropriate header in [RELEASE_NOTES.md](./RELEASE_NOTES.md).

## Release notes for next branch cut
- filamat: replace the SKN (skinning and morphing) variant bit with a specialization constant.
  Recompile all materials with the matching version of `matc`. [⚠️ **New Material Version**]
- materials: `variantFilter: [skinning]` now removes the skinning and morphing code instead of
  shaders. Skinned or morphed renderables using such a material are drawn without animation
  instead of failing with a missing variant
- materials: attribute-less materials now require `variantFilter: [skinning]`. Add `skinning` to
  any existing filter list and recompile the affected materials.
- materials: `MATERIAL_HAS_SKINNING_OR_MORPHING` replaces `VARIANT_HAS_SKINNING_OR_MORPHING`.
  The old macro is no longer defined. Inside the new guard, use
  `if (RUNTIME_CONFIG_HAS_SKINNING_OR_MORPHING)` to check the current program.
- android: the Filament AARs no longer require apps to compile against API 37 (`minCompileSdk` is
  now 21 in their AAR metadata) (#10929)