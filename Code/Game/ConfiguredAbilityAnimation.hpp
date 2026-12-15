#pragma once

#include "Game/AbilityBehavior.hpp"

#include <map>
#include <string>
#include <vector>

class Animator;
class ConfiguredAbilityDefinition;
struct AnimLayerPlaybackRequest;
struct MovementCastAnimationSettings;

struct ConfiguredAnimationPlan
{
	double m_animationDurationSeconds = 0.0;
	double m_executionEndSeconds = 0.0;
	int m_stateIndex = -1;
	bool m_independentPlayback = false;
	std::string m_trigger;
	std::string m_sequenceId;
	std::map< std::string, float > m_eventTimes;
	std::vector< std::vector< AbilityBehaviorTimedEvent > > m_behaviorTimelines;
};

namespace ConfiguredAbilityAnimation
{
	bool ValidateDefinition( Animator const& animator, ConfiguredAbilityDefinition const& definition, std::string& error );
	bool BuildPreviewPlan( Animator const& animator, ConfiguredAbilityDefinition const& definition, ConfiguredAnimationPlan& plan, std::string& error );
	bool BuildPlan( Animator& animator, ConfiguredAbilityDefinition const& definition, ConfiguredAnimationPlan& plan, std::string& error );
	bool BuildPlan( Animator& animator, ConfiguredAbilityDefinition const& definition, MovementCastAnimationSettings const& movement, ConfiguredAnimationPlan& plan, std::string& error );
	bool CanPlayIndependent( Animator const& animator, MovementCastAnimationSettings const& movement );
	AnimLayerPlaybackRequest MakeLayerPlaybackRequest( Animator const& animator, MovementCastAnimationSettings const& movement, ConfiguredAnimationPlan const& plan );
	bool CanEnterState( Animator& animator, ConfiguredAnimationPlan const& plan );
}
