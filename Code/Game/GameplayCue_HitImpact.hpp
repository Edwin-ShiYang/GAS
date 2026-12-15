#pragma once

#include "Engine/AbilitySystem/GameplayCueNotify_Static.hpp"

class Actor;

class GameplayCue_HitImpact : public GameplayCueNotify_Static
{
public:
	explicit GameplayCue_HitImpact( bool isCritical = false );
	~GameplayCue_HitImpact() = default;
	void OnExecute( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
	bool m_isCritical;
};
