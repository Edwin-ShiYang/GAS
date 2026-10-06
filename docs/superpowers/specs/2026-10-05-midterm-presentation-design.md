# Thesis 2 Midterm Presentation Design

## Purpose

Create a four-slide PowerPoint presentation that introduces the current state of the thesis artifact in two to three minutes, then transitions into a four-to-six-minute live demonstration. The deck must use the official thesis title and faithfully condense the submitted Introduction.

## Required Output

- File name: `ShiYang_Midterm_Presentation.pptx`
- Format: editable PowerPoint presentation
- Total slides: four, including the title slide
- Presentation length: five to ten minutes including the live demonstration
- Visual style: dark technical-academic theme with cyan system accents, amber animation accents, and violet audiovisual-feedback accents
- Typography: large projection-readable titles and concise body copy

## Narrative

The presentation explains the artifact as one connected execution path:

`Player Input -> Gameplay Ability -> Animation -> Animation Notify -> Hit Detection -> Gameplay Effect -> Gameplay Cue`

The live demonstration follows the same order so that the audience sees each concept immediately after learning how it fits into the system.

## Slide 1: Title

Title: `A Modular, Data-Driven Gameplay Ability System for Real-Time Games`

Supporting text:

- Yang Shi
- Thesis 2 Midterm Presentation

The slide uses a dark composition with restrained elemental VFX imagery from the artifact. It avoids body text and decorative interface panels.

## Slide 2: Artifact Overview

Title: `Artifact Overview`

Purpose statement:

`This artifact implements a modular, data-driven Gameplay Ability System for an isometric real-time game.`

Scope:

- Melee, ranged, and area-of-effect abilities
- Instant, duration, and periodic Gameplay Effects
- Buffs, passive effects, and defensive abilities
- Distinct audiovisual feedback through Gameplay Cues

The slide condenses the thesis Introduction without changing its claims. It makes clear that configuration data varies ability behavior while reusable C++ classes provide the underlying runtime logic.

## Slide 3: Animation to Gameplay Effect

Title: `Animation-Driven Ability Execution`

Execution path:

`Player Input -> Gameplay Ability -> Animation -> Animation Notify -> Hit Detection -> Gameplay Effect`

Supporting explanation:

- Animation controls the timing of an attack.
- An Animation Notify identifies the active hit frame.
- Hit detection confirms affected targets.
- A Gameplay Effect modifies the appropriate attributes.

Orange emphasis identifies animation timing. Cyan emphasis identifies Gameplay Ability System execution. The slide prepares the audience for the first half of the live demonstration.

## Slide 4: Gameplay Effects and Visual Feedback

Title: `Gameplay Effects and Visual Feedback`

System layers:

- Gameplay Ability: activation and reusable gameplay behavior
- Gameplay Effect: damage, buffs, debuffs, duration, and periodic execution
- Gameplay Cue: particles, sprite animation, audio, and text feedback

Examples shown in the visual composition:

- Fire and Burning
- Frost and Slow
- Poison and Periodic Damage
- Lightning impact feedback
- Wind projectile trail

Closing line:

`Live Demonstration: animation timing, ability activation, Gameplay Effects, and particle feedback working together in a playable Release build.`

## Live Demonstration Sequence

1. Launch the standalone Release build before presenting.
2. Demonstrate one animation-timed melee attack.
3. Demonstrate ability activation and target confirmation.
4. Apply representative Instant, Duration, and Periodic Gameplay Effects.
5. Show Gameplay Cues and particle feedback for elemental effects.
6. End with a short complete combat encounter.

The demonstration may use a prepared ImGui preset or one-click debug controls. It must not require live compilation, Visual Studio, or searching through debug windows.

## Content Boundaries

- Do not reproduce the complete feature inventory from the thesis document.
- Do not claim unfinished features as complete.
- Do not use third-party Diablo or Path of Exile screenshots in the midterm deck.
- Do not represent generated imagery as footage from the artifact.
- Use project-owned visual assets and clearly labeled system diagrams.

## Acceptance Criteria

- The official thesis title appears exactly as supplied.
- The deck contains exactly four slides.
- Slide text is readable when projected and can be presented in two to three minutes.
- The execution flow from animation through Gameplay Effects and Gameplay Cues is technically accurate.
- The final slide transitions directly into the live demonstration.
- The file opens as an editable `.pptx` and passes visual inspection without clipping or overlap.
