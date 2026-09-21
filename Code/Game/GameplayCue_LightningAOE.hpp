#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

//-----------------------------------------------------------------------------------------------
class Actor;

//-----------------------------------------------------------------------------------------------
class GameplayCue_LightningAOE : public GameplayCueNotify_Static
{
public:
    GameplayCue_LightningAOE() = default;
    ~GameplayCue_LightningAOE() = default;

    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};