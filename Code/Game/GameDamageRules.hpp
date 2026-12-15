#pragma once

#include <cstddef>
#include <functional>
#include <string>

#include "Engine/GameFramework/ActorHandle.hpp"

class AbilitySystemComponent;
class GameplayAttribute;

struct GameDamageResult
{
	ActorHandle m_targetActorHandle = ActorHandle::INVALID;
	ActorHandle m_instigatorActorHandle = ActorHandle::INVALID;
	std::string m_effectId;

	float m_healthBefore = 0.f;
	float m_healthAfter = 0.f;
	float m_actualDamage = 0.f;
	bool m_isPeriodic = false;
	bool m_isCritical = false;
	bool m_isDirectHit = false;
	bool m_canTriggerOnHitEffects = false;
};

namespace GameDamageRules
{
	using DamageCallback = std::function< void( GameDamageResult const& ) >;
	void Bind( AbilitySystemComponent& asc, GameplayAttribute const& healthAttribute, DamageCallback onDamage = {} );
}
