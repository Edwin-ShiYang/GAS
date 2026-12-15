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
	~GameplayCue_WindAOE() override = default;

	void OnExecute( Actor* targetActor, GameplayCueParameters const& parameters ) override;
};