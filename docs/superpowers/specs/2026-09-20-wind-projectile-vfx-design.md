# Wind Projectile VFX Design

## Goal

Create a wind projectile that reads as compressed moving air rather than a colored magic orb, using only the current `ParticleEmitter` feature set and existing textures.

## Selected Direction

Use a compact compressed-wind cluster composed of four continuous emitters:

1. **Compressed vortex core** — overlapping short-lived `7.png` or `twirl` particles that pulse in size and create an implied rotational center.
2. **Air arcs** — translucent `PolygonParticles_HalfCircle.png` particles placed tightly around the core to break up the circular silhouette.
3. **Detached wind trail** — `PolygonParticles_Wind.png` particles with zero speed so they remain briefly along the projectile path as broad, discontinuous air streaks.
4. **Air fragments** — sparse `PolygonParticles_Sparkle.png` particles moving outward from the projectile.

## Visual Language

- Use pale cyan-white with low alpha instead of a saturated green or yellow sphere.
- Favor alpha blending for the main wind volume and additive blending only for small highlights.
- Keep the projectile center partially transparent.
- Use short overlapping lifetimes to imply turbulent rotation without requiring sprite rotation support.
- Keep the trail wider than the core but sufficiently transparent to avoid reading as smoke.

## Motion

- Core and close air arcs inherit measured projectile velocity so they remain attached to the projectile.
- Trail particles use zero velocity and remain at their spawn positions.
- Air fragments retain randomized radial velocity.

## Scope and Constraints

- Provide code for a new `GameplayCue_WindProjectile.hpp` and `.cpp` without modifying the user's source files.
- Preserve the existing GameplayCue lifecycle pattern used by other projectile cues.
- Do not add beam, ribbon, mesh particles, shaders, angular velocity, or new textures.
- Do not depend on per-particle sprite rotation because the current renderer does not support it.

## Verification

- Build the Debug x64 target after the user adds the files to the project.
- Confirm the core remains attached during flight.
- Confirm the trail stays behind rather than moving with the projectile.
- Confirm removal stops all four emitters.
- Confirm the effect remains readable against both dark and bright backgrounds.
