#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

//-----------------------------------------------------------------------------------------------
class Actor;

//-----------------------------------------------------------------------------------------------
class GameplayCue_FireAOE : public GameplayCueNotify_Static
{
public:
    GameplayCue_FireAOE() = default;
    ~GameplayCue_FireAOE() = default;

    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};