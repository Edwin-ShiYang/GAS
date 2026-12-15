#pragma once

#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

class GameplayCue_LightningArc final : public GameplayCueNotify_Static
{
public:
	void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;
};
