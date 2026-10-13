# Ability Cooldown Ownership Design

## Goal

Make `GameplayAbilityDefinition` the single source of truth for an ability's cooldown duration so abilities selected or granted at runtime do not require duplicate cooldown data.

## Data Ownership

- Add `float m_cooldownDuration = 0.f` to `GameplayAbilityDefinition`.
- Read `cooldownDuration` from each `GameplayAbilityDefinition` XML element.
- Remove `m_cooldownDuration` from `GrantedAbilityDefinition`.
- Remove `cooldownDuration` parsing from `AbilitySystemComponentDefinition`.
- Remove `cooldownDuration` attributes from every `GrantedAbility` XML element.
- Add `cooldownDuration` to every gameplay ability definition that uses a cooldown.

## Runtime Flow

1. An ASC grants an ability using its `GameplayAbilityDefinition`.
2. `AbilitySystemComponent::GrantAbility` copies `abilityDef->m_cooldownDuration` into the resulting `GameplayAbilitySpec`.
3. Cooldown application continues reading `GameplayAbilitySpec::m_cooldownDuration`, so the existing activation path remains unchanged.
4. Runtime upgrade selection resolves the selected tag with `GameplayAbilityDefinition::GetDefinitionByTag` and grants that definition.

## Interface

Keep the existing `GrantAbility(GrantedAbilityDefinition const&)` interface for the initial migration. `GrantedAbilityDefinition` contains only `m_abilityDef`. Runtime selection constructs that small value and calls the same function.

## Validation

- Every cooldown-bearing ability has one `cooldownDuration` in `GameplayAbilityDefinitions.xml`.
- No ASC XML contains `cooldownDuration`.
- Default abilities retain their previous cooldown values.
- Selecting Heavy Attack, Projectile Cast, or AOE Cast grants only the selected ability with the correct cooldown.
- Duplicate grants remain prevented by `HasGrantedAbilitySpec`.
