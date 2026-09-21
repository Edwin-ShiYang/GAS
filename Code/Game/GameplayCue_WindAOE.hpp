#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

//-----------------------------------------------------------------------------------------------
class Actor;

//-----------------------------------------------------------------------------------------------
class GameplayCue_WindAOE : public GameplayCueNotify_Static
{
public:
    GameplayCue_WindAOE() = default;
    ~GameplayCue_WindAOE() = default;

    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};