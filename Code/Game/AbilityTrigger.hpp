#pragma once

#include "Game/AbilityBehavior.hpp"

struct ConfiguredAnimationPlan;

enum class AbilityTriggerMode { AnimationEvent, AnimationTime };
enum class AbilityTriggerOrder { Before, BeforeOrEqual };

struct AbilityTrigger
{
	AbilityTriggerMode m_mode = AbilityTriggerMode::AnimationEvent;
	std::string m_event = "Activate";
	float m_time = 0.f;
	bool operator==( AbilityTrigger const& other ) const;
	bool operator!=( AbilityTrigger const& other ) const;
};

struct AbilityTriggerSlot
{
	char const* m_prefix;
	char const* m_label;
	AbilityTriggerMode m_defaultMode;
	char const* m_defaultEvent;
	float m_defaultTime;
};

namespace AbilityTriggers
{
	constexpr double MAX_EXECUTION_SECONDS = 3600.0;
	bool Read( tinyxml2::XMLElement const& element, AbilityTriggerSlot const& slot, AbilityTrigger& trigger, std::string& error );
	bool ValidateKnownOrder( AbilityTrigger const& first, AbilityTrigger const& second, AbilityTriggerOrder order, char const* errorMessage, std::string& error );
	void AppendFields( std::vector< AbilityBehaviorField >& fields, AbilityTriggerSlot const& slot );
	AbilityBehaviorTimelineMarker DescribeMarker( AbilityTriggerSlot const& slot, AbilityTrigger const& trigger, std::uint32_t token );
	void CollectEvents( AbilityTrigger const& trigger, std::vector< std::string >& events );
	bool ResolveTime( AbilityTrigger const& trigger, ConfiguredAnimationPlan const& animation, double& seconds, std::string& error );
	bool AppendPoint( AbilityTrigger const& trigger, ConfiguredAnimationPlan const& animation, std::uint32_t token, std::vector< AbilityBehaviorTimedEvent >& points, double& seconds, std::string& error );
	bool IsPrepare( AbilityBehaviorSignal const& signal, std::uint32_t token );
	bool IsExecute( AbilityBehaviorSignal const& signal, std::uint32_t token );
}
