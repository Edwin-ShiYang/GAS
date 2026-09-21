#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

//-----------------------------------------------------------------------------------------------
class Actor;

//-----------------------------------------------------------------------------------------------
class GameplayCue_HitImpact : public GameplayCueNotify_Static
{
public:
    GameplayCue_HitImpact()  = default;
    ~GameplayCue_HitImpact() = default;
    void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};