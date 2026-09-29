# ASC Debug Apply Effect Design

## Goal

Allow a developer to apply any loaded `GameplayEffectDefinition` to a specific character from the existing Ability System Component ImGui panel.

## Interface

Each character section in `Game::DrawGasPanel()` displays an `Effect` combo and an `Apply Effect` button below its attribute table. The combo lists the IDs in `GameplayEffectDefinition::s_definitions`. Each character uses its own ImGui ID scope, while the selected effect index may be shared because this is a lightweight debug control.

## Behavior

Pressing `Apply Effect` validates the selected definition and the character's ASC, creates a temporary `GameplayEffect`, assigns the selected definition, and calls `ApplyGameplayEffectToSelf()`. Runtime application, duration tracking, modifier recalculation, and expiration remain ASC responsibilities.

## Safety and Verification

The UI handles an empty definition list, null definitions, and a missing ASC without dereferencing them. Success is verified by applying `MovementSpeedBuff` and observing Current MovementSpeed increase and then return to Base when the duration expires.
