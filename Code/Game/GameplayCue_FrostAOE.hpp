#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

//-----------------------------------------------------------------------------------------------
class Actor;

//-----------------------------------------------------------------------------------------------
class GameplayCue_FrostAOE : public GameplayCueNotify_Static
{
public:
    GameplayCue_FrostAOE() = default;
    ~GameplayCue_FrostAOE() = default;

    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};