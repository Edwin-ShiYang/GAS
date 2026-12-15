#pragma once

#include "Game/ParticleEffectInstance.hpp"
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Game/BreathState.hpp"

class Game;

class GameplayCue_Breath : public GameplayCueNotify_Actor
{
public:
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void Update() override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
    void Stop();
    bool ReadInputs( Actor const& owner, ParticleEffectInputs& inputs ) const;
    bool TryReadBreathState( BreathState& outState ) const;

    AttachedParticleRecipe m_effect;
    Actor const*           m_target    = nullptr;
    Game const*            m_game      = nullptr;
    ActorHandle            m_handle    = ActorHandle::INVALID;
    ParticleSystem*        m_particles = nullptr;
    std::string            m_error;
    bool                   m_active    = false;
};
