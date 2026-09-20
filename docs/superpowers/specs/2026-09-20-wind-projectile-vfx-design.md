# Wind Projectile VFX Design

## Goal

Create a wind projectile that reads as compressed moving air rather than a colored magic orb, using only the current `ParticleEmitter` feature set and existing textures.

## Selected Direction

Use a compact high-speed compressed-wind projectile composed of three continuous emitters:

1. **Compressed vortex core** — tightly overlapping, short-lived `twirl_04_a.png` particles form a readable spiral without becoming a solid glowing disc.
2. **Torn air blades** — sparse `PolygonParticles_Wind.png` particles move outward around the core, breaking up the circular silhouette and replacing the current sparkle dots.
3. **Detached wind trail** — low-alpha `smoke_08_a.png` particles remain at their spawn positions and expand behind the moving projectile.

## Visual Language

- Use a white center, pale cyan outer layer, and nearly transparent blue-gray trail.
- Use restrained additive blending for the vortex and air blades; use alpha blending for the trail.
- Keep the projectile center readable but avoid clipping it into a featureless white disc.
- Use short overlapping lifetimes to imply turbulent rotation without requiring sprite rotation support.
- Keep the trail wider than the core but sufficiently transparent to avoid reading as smoke.

## Motion

- Core particles inherit measured projectile velocity so their short lifetime keeps them attached to the projectile.
- Trail particles use zero velocity and remain at their spawn positions.
- Air blades use randomized outward velocity and very short lifetimes.

## Scope and Constraints

- Provide code for a new `GameplayCue_WindProjectile.hpp` and `.cpp` without modifying the user's source files.
- Preserve the existing GameplayCue lifecycle pattern used by other projectile cues.
- Do not add beam, ribbon, mesh particles, shaders, angular velocity, or new textures.
- Do not depend on per-particle sprite rotation because the current renderer does not support it.

## Verification

- Build the Debug x64 target after the user adds the files to the project.
- Confirm the core remains attached during flight.
- Confirm the trail stays behind rather than moving with the projectile.
- Confirm removal stops all three emitters.
- Confirm the effect remains readable against both dark and bright backgrounds.
