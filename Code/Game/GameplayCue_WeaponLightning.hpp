#pragma once

#include "Game/ParticleEffectInstance.hpp"

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

class Actor;
class Character;
class Equipment;
class Game;

class GameplayCue_WeaponLightning : public GameplayCueNotify_Actor
{
public:
    GameplayCue_WeaponLightning() = default;
    ~GameplayCue_WeaponLightning() override = default;

    void Update() override;

private:
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;
    void StopWeaponLightning();

    Character const*        ResolveTarget();
    static Equipment const* FindRightHandWeapon( Character const& character );

private:
    ParticleEffectAttachment m_effect;
    Character const*         m_targetCharacter  = nullptr;
    Game const*              m_targetGame       = nullptr;
    ActorHandle              m_targetHandle     = ActorHandle::INVALID;
    bool                     m_isActive         = false;
    bool                     m_waitingForWeapon = false;
};
