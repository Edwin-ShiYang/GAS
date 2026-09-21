# Wind Projectile VFX Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a compressed-air wind projectile built from the current billboard particle system.

**Architecture:** Use one GameplayCue actor with three continuous emitters: attached vortex core, torn air blades, and detached wind trail. Measure projectile displacement every update, apply its velocity only to the attached core, and leave trail particles at their world-space spawn positions.

**Tech Stack:** C++17, `GameplayCueNotify_Actor`, `ParticleEmitter`, existing VFX textures.

## Global Constraints

- Provide code without modifying the user's source files.
- Do not add beam, ribbon, mesh particles, shader work, angular velocity, or new textures.
- Do not depend on unsupported per-particle sprite rotation.
- Preserve the projectile GameplayCue lifecycle used by the existing elemental projectile cues.

---

### Task 1: Add the Wind Projectile GameplayCue

**Files:**
- Create: `Code/Game/GameplayCue_WindProjectile.hpp`
- Create: `Code/Game/GameplayCue_WindProjectile.cpp`
- Test: Debug x64 build and manual gameplay inspection

**Interfaces:**
- Consumes: `GameplayCueNotify_Actor`, `ParticleEmitterConfig`, `Clock::GetSystemClock()`, `Actor::m_position`.
- Produces: `GameplayCue_WindProjectile::WhileActive`, `Update`, and `OnRemove`.

- [ ] **Step 1: Add the cue declaration**

Keep the existing three emitter pointers `m_shellEmitter`, `m_fragmentEmitter`, and `m_trailEmitter`, plus `m_projectile`, `m_previousPosition`, and `m_isActive`. Keep the existing private start and stop methods.

- [ ] **Step 2: Configure the three visual layers**

Use these exact textures and roles:

```text
m_shellEmitter    Data/Textures/VFX/twirl_04_a.png
m_fragmentEmitter Data/Textures/VFX/PolygonParticles_Wind.png
m_trailEmitter    Data/Textures/VFX/smoke_08_a.png
```

The core uses short lifetimes below `0.12s` and restrained additive brightness. Air blades use randomized yaw and pitch with short lifetimes and outward speed. The trail uses zero speed, low alpha, and expands while fading.

- [ ] **Step 3: Implement movement inheritance**

Calculate projectile displacement and speed from `m_previousPosition`. Assign calculated yaw and speed only to the shell emitter. Enable the detached trail only while the projectile is moving. Update all three emitter origins to the current projectile position and store the position for the next frame.

- [ ] **Step 4: Implement cleanup**

Set all three emission durations to zero, clear all pointers, reset the previous position, and clear the active flag.

- [ ] **Step 5: Build and inspect**

Run:

```powershell
& 'C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe' GAS.sln /m /p:Configuration=Debug /p:Platform=x64
```

Expected: no new compilation errors. The projectile shows a compact cyan-white vortex, torn air blades, and a broad detached trail. Removing the cue stops all three emitters.
