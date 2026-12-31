# Filament Release Notes log

**If you are merging a PR into main**: please add the release note below, under the *Release notes

**If you are cherry-picking a commit into an rc/ branch**: add the release note under the
appropriate header in [RELEASE_NOTES.md](./RELEASE_NOTES.md).

## Release notes for next branch cut
- filament: add opt-in hierarchical depth (Hi-Z) traversal (`hiZ`) and scaled tracing
  (`resolution` rounded to `0.25`, `0.5`, or `1.0`) to `ScreenSpaceReflectionsOptions`, keep the
  reflection mipmap at trace resolution when no visible screen-space refraction is present, and add
  `d.ssr.trace_status` visualization. [⚠️ **Recompile Materials**]
- android: the Filament AARs no longer require apps to compile against API 37 (`minCompileSdk` is
  now 21 in their AAR metadata) (#10929)