#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

//-----------------------------------------------------------------------------------------------
class Game;
class Projectile;

//-----------------------------------------------------------------------------------------------
class GameplayCue_FrostProjectile : public GameplayCueNotify_Actor
{
public:
    GameplayCue_FrostProjectile() = default;
    ~GameplayCue_FrostProjectile() override = default;

    void Update() override;
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
    void StopProjectileEffect();

private:
    ParticleEffectAttachment m_effect;
    Projectile const*        m_projectile       = nullptr;
    Game const*              m_projectileGame   = nullptr;
    ActorHandle              m_projectileHandle = ActorHandle::INVALID;
    ParticleSystem*          m_particles        = nullptr;
    bool                     m_isActive         = false;
};
