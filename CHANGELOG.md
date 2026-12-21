# Changelog

Each release needs a `## <version>` section here matching `VERSION`. The release workflow publishes that section as
the GitHub release notes and fails if it is missing.

## 1.7

- Fixed shiny surfaces looking too bright.
- Fixed reflections, hair and actor shadows looking different from vanilla.
- Fixed a likely cause of white flickering, such as at Novac at night.

## 1.6

- Fixed VATS only letting you target the eyes of actors wearing the Raider Wastehound helmet.

## 1.5

- Fixed the red goggles of the NCR Ranger helmet turning white from far away: the distant glow shader now keeps the glow's colour too.
- Fixed the Stealth Boy cloak on Mister Handy and other robots: one cloak pass read the robot's vertex colours as texture coordinates.
- Hair, faces and parallax surfaces lit by more than 3 point lights keep the strongest 3. Their shaders draw only 3, and before this they kept whichever 3 came first.
- Actor shadows no longer depend on a shader constant left behind by whatever was drawn before them.

## 1.4

- Fixed the Stealth Boy and other cloak effects on the player and actors: dark smears across the screen and missing body parts.
- Fixed the reflection in eyes: the eye shader read an eye position nothing set for it, and a nearby lamp or fire lit it at sun brightness.
- Fixed coloured glow turning white, like the red goggles of a dropped NCR Ranger helmet from Physically Based Rangers.

## 1.3

- Fixed robots (like Mister Handy) and some armor and clothing turning black when seen from far away.
- Fixed a related problem that could make actor shadows look wrong on those same robots, armor and clothing.
- Fixed thin black streaks on some rocks.

## 1.2

- Fixed converted surfaces fogging toward white or black with distance (a trailer near Bitter-Springs lit too bright at night, distant objects turning black): Lighting30 took a fog mode from the blend setting of geometry that does not blend. It now takes one only from blended geometry.

## 1.1

- Fixed converted surfaces turning dark or overbright at some view angles (roads and rocks near Goodsprings, animated tents and marquees): Lighting30 kept another shader's alpha and fog constant between draws. It is now set on every draw.
- LOD Flicker Fix is no longer required.
- Ships `SinglePassLighting.pdb` next to the DLL, so crash logs name the plugin's functions.
- Removed `SinglePassLighting.ini`.

## 1.0

First public release.

- Most lit geometry draws in one pass with all its lights (Lighting30) instead of a pass per three lights: up to
  twice the frame rate in lit interiors.
- Turns single-pass lighting off, with a message at the main menu, when Shader Loader or LOD Flicker Fix is
  missing, when another mod replaces its shaders, or when New Vegas Reloaded or a fork is loaded.
- `SinglePassLighting.ini`: `bSinglePass=0` keeps stock lighting.
