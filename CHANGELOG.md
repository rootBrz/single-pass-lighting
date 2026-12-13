# Changelog

Each release needs a `## <version>` section here matching `VERSION`. The release workflow publishes that section as
the GitHub release notes and fails if it is missing.

## 1.0

First public release.

- Most lit geometry draws in one pass with all its lights (Lighting30) instead of a pass per three lights: up to
  twice the frame rate in lit interiors.
- Turns single-pass lighting off, with a message at the main menu, when Shader Loader or LOD Flicker Fix is
  missing, when another mod replaces its shaders, or when New Vegas Reloaded or a fork is loaded.
- `SinglePassLighting.ini`: `bSinglePass=0` keeps stock lighting.
