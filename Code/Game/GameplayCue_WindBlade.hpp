#pragma once

#include "Game/ParticleEffectInstance.hpp"

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"

class Game;
class Projectile;

class GameplayCue_WindBlade : public GameplayCueNotify_Actor
{
public:
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void Update() override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
    Projectile const* ResolveProjectile() const;

    Game*                  m_game             = nullptr;
    ActorHandle            m_projectileHandle = ActorHandle::INVALID;
    float                  m_radius           = 0.f;
    AttachedParticleRecipe m_effect;
    ParticleSystem*        m_particles        = nullptr;
    std::string            m_error;
    bool                   m_active           = false;
    int                    m_lastFrame        = -1;
};
