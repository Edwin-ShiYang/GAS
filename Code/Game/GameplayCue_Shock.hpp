#pragma once

#include "Game/ParticleEffectInstance.hpp"

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

class Actor;
class Game;

class GameplayCue_Shock : public GameplayCueNotify_Actor
{
public:
    GameplayCue_Shock() = default;
    ~GameplayCue_Shock() override = default;

    void Update() override;

private:
    void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
    void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;
    void StartShock( Actor* targetActor );
    void StopShock();
    Actor* ResolveTarget();

private:
    ParticleEffectAttachment       m_effect;
    ParticleEffectAttachmentInputs m_inputs;
    Actor*                         m_targetActor  = nullptr;
    Game*                          m_targetGame   = nullptr;
    ActorHandle                    m_targetHandle = ActorHandle::INVALID;
    bool                           m_isActive     = false;
};
