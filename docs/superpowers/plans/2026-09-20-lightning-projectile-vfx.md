# Lightning Projectile VFX Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the soft purple-orb presentation with a compact, unstable electrical projectile using the existing four-emitter implementation.

**Architecture:** Keep the existing GameplayCue lifecycle and four private emitter pointers. Reinterpret the emitters as a lightning shell, voltage core, detached afterimage trail, and radial discharge sparks. Only the shell and core inherit measured projectile velocity; trail particles remain where they spawned.

**Tech Stack:** C++17, existing `GameplayCueNotify_Actor`, `ParticleEmitter`, existing VFX textures.

## Global Constraints

- Do not add beam, ribbon, line-rendering, shader, particle-rotation, or new texture systems.
- Preserve `WhileActive`, `Update`, `OnRemove`, and the existing header interface.
- Modify no file other than `Code/Game/GameplayCue_LightningProjectile.cpp`.

---

### Task 1: Replace the lightning projectile emitter configuration

**Files:**
- Modify: `Code/Game/GameplayCue_LightningProjectile.cpp`
- Test: manual gameplay VFX inspection plus Debug x64 build

**Interfaces:**
- Consumes: `ParticleEmitterConfig`, `ParticleEmitter::Spawn`, `GameplayCueNotify_Actor` lifecycle.
- Produces: the unchanged `GameplayCue_LightningProjectile` public interface.

- [ ] **Step 1: Establish the failing visual check**

Run the game and fire the lightning projectile. Confirm the current effect presents a stable soft orb with a broad halo and no detached electrical afterimage.

- [ ] **Step 2: Replace `StartLightningProjectile` emitter values**

Configure the existing pointers as follows:

- `m_haloEmitter`: additive `PurpleLightningParticle.png`, `0.035–0.07s` lifetime, `0.72–1.02` start size, high-frequency flicker.
- `m_coreEmitter`: additive `light_01_a.png`, `0.03–0.055s` lifetime, `0.28–0.38` start size, white-blue color, high emissive intensity.
- `m_flashEmitter`: additive `PurpleLightningParticle.png`, zero speed, `0.10–0.18s` lifetime, shrinking from `0.26–0.42` to `0.04–0.10` to leave detached afterimages.
- `m_sparkEmitter`: additive `spark_02_a.png`, randomized radial direction, `1.4–3.2` speed, `0.06–0.13s` lifetime.

- [ ] **Step 3: Restrict inherited projectile velocity**

In `Update`, update yaw and speed only for `m_haloEmitter` and `m_coreEmitter`. Do not overwrite speed for `m_flashEmitter` or `m_sparkEmitter`, so trail particles remain detached and sparks keep radial motion.

- [ ] **Step 4: Build and visually verify**

Run:

```powershell
& 'C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe' GAS.sln /m /p:Configuration=Debug /p:Platform=x64
```

Expected: build succeeds without new errors. In gameplay, the projectile has a small white-blue center, rapidly flickering irregular shell, broken electrical trail, and sparse radial sparks. `OnRemove` stops all four emitters.
