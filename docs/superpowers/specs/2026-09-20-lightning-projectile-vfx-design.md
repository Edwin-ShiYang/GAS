# Lightning Projectile VFX Design

## Goal

Redesign `GameplayCue_LightningProjectile` so the projectile reads immediately as unstable electrical energy rather than a soft purple magic orb. The implementation must remain within the current `ParticleEmitter` feature set and use existing textures.

## Selected Direction

Use an unstable electrical cluster composed of four emitters:

1. **White-blue voltage core** — a small, additive, highly emissive center that stays visually attached to the projectile.
2. **Irregular lightning shell** — rapidly replacing instances of `PurpleLightningParticle.png` with very short lifetimes and varying sizes to create discontinuous electrical flicker.
3. **Detached charge afterimages** — small lightning imprints with zero particle speed so they remain briefly along the projectile path instead of following the projectile.
4. **Discharge sparks** — sparse, short-lived white-to-blue particles emitted radially from the projectile.

The existing large translucent halo is removed. The effect should have a sharp, intermittent silhouette with a compact footprint.

## Motion and Lifetime

- The voltage core receives the measured projectile velocity so newly spawned core particles remain visually attached to the moving projectile.
- The lightning shell uses extremely short lifetimes so its fixed billboard orientation is perceived as flicker rather than a stable decal.
- Charge afterimages use zero speed and remain at their spawn positions to form a broken trail.
- Sparks move independently in randomized directions.

## Color and Rendering

- Core: near-white with a cool cyan-blue edge.
- Shell: saturated electric blue-violet using additive blending.
- Trail: blue-violet fading rapidly to transparent.
- Sparks: white-blue fading toward saturated blue.
- Avoid broad alpha-blended glow layers that make the effect look gaseous or magical.

## Scope

- Modify `GameplayCue_LightningProjectile.cpp` emitter configurations and update behavior.
- Rename private emitter members in the header only where required for clarity.
- Do not add beam, ribbon, line-rendering, shader, particle-rotation, or new texture systems.
- Preserve the existing GameplayCue lifecycle (`WhileActive`, `Update`, and `OnRemove`).

## Verification

- Build the Debug x64 target.
- Confirm all emitters stop emission in `OnRemove`.
- Confirm the projectile remains readable while moving and leaves a short, broken trail rather than a continuous soft glow.
- Confirm no emitter depends on unsupported per-particle sprite rotation.
