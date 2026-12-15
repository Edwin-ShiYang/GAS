#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
class Game;
class Projectile;

//-----------------------------------------------------------------------------------------------
class GameplayCue_LightningProjectile : public GameplayCueNotify_Actor
{
public:
    GameplayCue_LightningProjectile() = default;
    ~GameplayCue_LightningProjectile() override = default;

    void Update() override;
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
    bool UpdateEffectInputs( Vec3 const& position );
    void StopProjectileEffect();

private:
    ParticleEffectAttachment m_effect;
    std::string              m_effectError;
    Projectile const*        m_projectile       = nullptr;
    Game const*              m_projectileGame   = nullptr;
    ActorHandle              m_projectileHandle = ActorHandle::INVALID;
    ParticleSystem*          m_particles        = nullptr;
    Vec3                     m_previousPosition = Vec3::ZERO;
    bool                     m_isActive         = false;
};
