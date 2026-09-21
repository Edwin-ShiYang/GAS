#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"

//-----------------------------------------------------------------------------------------------
class ParticleEmitter;

//-----------------------------------------------------------------------------------------------
class GameplayCue_FireProjectile : public GameplayCueNotify_Actor
{
public:
    GameplayCue_FireProjectile()  = default;
    ~GameplayCue_FireProjectile() = default;

    void Update() override;
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
    void StartFireProjectile( GameplayCueParameters const& params );
    void StopFireProjectile();

private:
    Actor*           m_projectile   = nullptr;
    ParticleEmitter* m_coreEmitter  = nullptr;
    ParticleEmitter* m_flameEmitter = nullptr;
    ParticleEmitter* m_sparkEmitter = nullptr;
    ParticleEmitter* m_smokeEmitter = nullptr;
    bool             m_isActive     = false;
};