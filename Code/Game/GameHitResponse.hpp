#pragma once

#include "Game/AbilityBehavior.hpp"

#include "Engine/GameFramework/ActorHandle.hpp"
#include "Engine/Math/Vec3.hpp"

#include <string>
#include <vector>

class Game;

enum class KnockbackTriggerPolicy
{
	FirstHit,
	EveryHit
};

struct KnockbackSettings
{
	float m_distance = 0.f;
	float m_durationSeconds = 0.f;
	bool m_interruptAbilities = true;
	KnockbackTriggerPolicy m_triggerPolicy = KnockbackTriggerPolicy::FirstHit;

	bool operator==( KnockbackSettings const& other ) const;
};

struct GameHitResponseContext
{
	Game& m_game;
	ActorHandle m_source = ActorHandle::INVALID;
	ActorHandle m_target = ActorHandle::INVALID;
	Vec3 m_origin = Vec3::ZERO;
	Vec3 m_direction = Vec3::ZERO;
	bool m_directional = false;
};

class GameHitResponse
{
public:
	static bool ReadKnockbackSettings( tinyxml2::XMLElement const& element, KnockbackSettings& settings, std::string& error );
	static bool ValidateKnockbackSettings( KnockbackSettings const& settings, std::string& error );
	static void AppendKnockbackFields( std::vector< AbilityBehaviorField >& fields, std::vector< std::string > const& xmlElementPath = {}, std::string const& idPrefix = "", std::string const& group = "Knockback" );
	static bool TryApplyKnockback( GameHitResponseContext const& context, KnockbackSettings const& settings, std::vector< ActorHandle >* respondedTargets = nullptr );
};
