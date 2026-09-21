#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

//-----------------------------------------------------------------------------------------------
class Actor;

//-----------------------------------------------------------------------------------------------
class GameplayCue_PoisonAOE : public GameplayCueNotify_Static
{
public:
    GameplayCue_PoisonAOE();
    ~GameplayCue_PoisonAOE() = default;

    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};