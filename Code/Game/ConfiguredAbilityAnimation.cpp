#include "Game/ConfiguredAbilityAnimation.hpp"

#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"

#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSequence.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Animation/Animator.hpp"

#include "Game/AbilityTrigger.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	bool BuildTimeline( Animator const& animator, ConfiguredAbilityDefinition const& definition, ConfiguredAnimationPlan& candidate, bool requireFreeNotifyBindings, std::string& error )
	{
		if ( !ConfiguredAbilityDefinition::ValidateActions( definition.m_actions, error ) )
		{
			return false;
		}
		AnimationGraphDefinition const* graph = animator.m_stateMachine.m_graphDef;
		if ( !graph || !animator.m_animationSetDef || candidate.m_stateIndex < 0 || candidate.m_stateIndex >= static_cast< int >( graph->m_animationStateDefs.size() ) )
		{
			error = "The configured animation plan has no valid destination state.";
			return false;
		}
		candidate.m_sequenceId = graph->m_animationStateDefs [ candidate.m_stateIndex ].m_id;
		auto const clip = animator.m_sequences.find( candidate.m_sequenceId );
		if ( clip == animator.m_sequences.end() || !clip->second || !std::isfinite( clip->second->m_durationSeconds ) || clip->second->m_durationSeconds <= 0.f )
		{
			error = "Missing or invalid cast animation clip: " + candidate.m_sequenceId;
			return false;
		}
		AnimationSequenceDefinition const* sequence = nullptr;
		for ( AnimationSequenceDefinition const& entry : animator.m_animationSetDef->m_sequenceDefs )
		{
			if ( entry.m_id == candidate.m_sequenceId )
			{
				sequence = &entry;
				break;
			}
		}
		if ( !sequence )
		{
			error = "Missing animation sequence definition: " + candidate.m_sequenceId;
			return false;
		}
		std::set< std::string > requiredEvents = { "AnimEnd" };
		for ( std::size_t index = 0; index < definition.m_actions.size(); ++index )
		{
			std::vector< std::string > events;
			definition.m_actions [ index ].m_definition->CollectAnimationEvents( events );
			for ( std::string const& event : events )
			{
				if ( event.empty() )
				{
					error = "Action #" + std::to_string( index + 1 ) + " declares an empty animation event name.";
					return false;
				}
				requiredEvents.insert( event );
			}
		}
		float const duration = clip->second->m_durationSeconds;
		candidate.m_animationDurationSeconds = static_cast< double >( duration );
		candidate.m_eventTimes.clear();
		candidate.m_eventTimes.emplace( "Activate", 0.f );
		for ( std::string const& name : requiredEvents )
		{
			if ( name == "Activate" )
			{
				continue;
			}
			int count = 0;
			float time = 0.f;
			for ( AnimationNotifyDefinition const& notify : sequence->m_notifyDefs )
			{
				if ( notify.m_name == name )
				{
					++count;
					time = notify.m_isEnd ? duration : notify.m_time;
				}
			}
			if ( count != 1 || !std::isfinite( time ) || time < 0.f || time > duration )
			{
				error = candidate.m_sequenceId + " needs exactly one '" + name + "' notify at a time in [0, clip duration].";
				return false;
			}
			if ( name == "AnimEnd" && ( time <= 0.f || std::fabs( time - duration ) > 0.001f ) )
			{
				error = "AnimEnd must be at the end of the configured animation.";
				return false;
			}
			if ( requireFreeNotifyBindings && name == "AnimEnd" && animator.m_animNotifyCallbacks.find( name ) != animator.m_animNotifyCallbacks.end() )
			{
				error = "Another animation listener already owns notify: " + name;
				return false;
			}
			candidate.m_eventTimes.emplace( name, time );
		}
		for ( auto const& event : candidate.m_eventTimes )
		{
			if ( event.second > candidate.m_eventTimes.at( "AnimEnd" ) )
			{
				error = "The configured animation contains a requested event after AnimEnd: " + event.first;
				return false;
			}
		}
		candidate.m_behaviorTimelines.clear();
		candidate.m_behaviorTimelines.reserve( definition.m_actions.size() );
		candidate.m_executionEndSeconds = static_cast< double >( candidate.m_eventTimes.at( "AnimEnd" ) );
		for ( std::size_t index = 0; index < definition.m_actions.size(); ++index )
		{
			std::vector< AbilityBehaviorTimedEvent > timeline;
			if ( !definition.m_actions [ index ].m_definition->BuildTimeline( candidate, timeline, error ) )
			{
				error = "Action #" + std::to_string( index + 1 ) + ": " + ( error.empty() ? "Cannot build behavior timeline." : error );
				return false;
			}
			std::set< std::pair< double, std::uint32_t > > points;
			for ( AbilityBehaviorTimedEvent& event : timeline )
			{
				if ( !std::isfinite( event.m_animationSeconds ) || event.m_animationSeconds < 0.0 || event.m_animationSeconds > AbilityTriggers::MAX_EXECUTION_SECONDS )
				{
					error = "Action #" + std::to_string( index + 1 ) + ": timed events must be finite absolute times within the supported execution interval.";
					return false;
				}
				event.m_animationSeconds = static_cast< float >( event.m_animationSeconds );
				candidate.m_executionEndSeconds = std::max( candidate.m_executionEndSeconds, event.m_animationSeconds );
				if ( !points.emplace( event.m_animationSeconds, event.m_token ).second )
				{
					error = "Action #" + std::to_string( index + 1 ) + ": duplicate timed event token at the same time.";
					return false;
				}
			}
			candidate.m_behaviorTimelines.push_back( std::move( timeline ) );
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool IsInPlaceSequence( Animator const& animator, std::string const& sequenceId )
	{
		for ( AnimationSequenceDefinition const& sequence : animator.m_animationSetDef->m_sequenceDefs )
		{
			if ( sequence.m_id == sequenceId )
			{
				return !sequence.m_rootMotion;
			}
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	bool IsLoopingBase( Animator const& animator, int stateIndex )
	{
		AnimationGraphDefinition const& graph = *animator.m_stateMachine.m_graphDef;
		if ( stateIndex < 0 || stateIndex >= static_cast< int >( graph.m_animationStateDefs.size() ) )
		{
			return false;
		}
		AnimationStateDefinition const& state = graph.m_animationStateDefs [ stateIndex ];
		auto const clip = animator.m_sequences.find( state.m_id );
		return state.m_isLoop && clip != animator.m_sequences.end() && clip->second
			&& std::isfinite( clip->second->m_durationSeconds ) && clip->second->m_durationSeconds > 0.f
			&& IsInPlaceSequence( animator, state.m_id );
	}

	//-----------------------------------------------------------------------------------------------
	std::size_t FindUniqueNode( SkeletalModel const& model, std::string const& name )
	{
		std::size_t index = model.m_nodes.size();
		for ( std::size_t candidate = 0; candidate < model.m_nodes.size(); ++candidate )
		{
			if ( model.m_nodes [ candidate ].m_name == name )
			{
				if ( index != model.m_nodes.size() )
				{
					return model.m_nodes.size();
				}
				index = candidate;
			}
		}
		return index;
	}

	//-----------------------------------------------------------------------------------------------
	void ApplyBoneWeightOverrides( AnimLayerPlaybackRequest& request, std::vector< MovementCastBoneWeight > const& overrides )
	{
		for ( MovementCastBoneWeight const& entry : overrides )
		{
			std::size_t index = 0;
			while ( index < request.m_boneWeights.size() && request.m_boneWeights [ index ].m_root != entry.m_bone )
			{
				++index;
			}
			if ( index < request.m_boneWeights.size() )
			{
				request.m_boneWeights [ index ].m_weight = entry.m_weight;
			}
			else
			{
				request.m_boneWeights.push_back( { entry.m_bone, entry.m_weight } );
			}
		}
	}

	//-----------------------------------------------------------------------------------------------
	bool IsMaskInsideUpperBody( SkeletalModel const& model, std::string const& upperBodyRoot, std::vector< AnimLayerBoneWeight > const& boneWeights )
	{
		std::size_t const root = FindUniqueNode( model, upperBodyRoot );
		if ( root == model.m_nodes.size() )
		{
			return false;
		}
		std::vector< bool > withinUpperBody( model.m_nodes.size(), false );
		std::vector< std::size_t > pending = { root };
		while ( !pending.empty() )
		{
			std::size_t const index = pending.back();
			pending.pop_back();
			if ( index >= withinUpperBody.size() || withinUpperBody [ index ] )
			{
				return false;
			}
			withinUpperBody [ index ] = true;
			auto const& children = model.m_nodes [ index ].m_childrenIndices;
			pending.insert( pending.end(), children.begin(), children.end() );
		}
		std::set< std::size_t > overrides;
		for ( AnimLayerBoneWeight const& entry : boneWeights )
		{
			std::size_t const node = FindUniqueNode( model, entry.m_root );
			if ( node == model.m_nodes.size() || !withinUpperBody [ node ] || !overrides.insert( node ).second
				|| !std::isfinite( entry.m_weight ) || entry.m_weight < 0.f || entry.m_weight > 1.f )
			{
				return false;
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool CanUseIndependentRoute( ConfiguredAbilityDefinition const& definition )
	{
		if ( !definition.m_allowMovementWhileCasting || definition.RequiresDyingSource() || definition.ReplacesMovementCommand() )
		{
			return false;
		}
		for ( AbilityActionDefinition const& action : definition.m_actions )
		{
			if ( !action.m_definition )
			{
				return false;
			}
			std::string_view const group = action.m_definition->GetExclusiveGroup();
			if ( group == "Facing" || group == "Breath" )
			{
				return false;
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool IsAvailableTransition( Animator& animator, AnimationTransitionDefinition const& transition, std::string const& trigger )
	{
		bool usesTrigger = false;
		for ( AnimationConditionDefinition const& condition : transition.m_animationConditionDefs )
		{
			if ( condition.m_param == trigger )
			{
				usesTrigger = true;
			}
			else if ( !animator.m_stateMachine.EvaluateCondition( condition, animator.m_parameters ) )
			{
				return false;
			}
		}
		if ( !usesTrigger )
		{
			return false;
		}
		if ( transition.m_hasExitTime )
		{
			AnimationGraphDefinition const* graph = animator.m_stateMachine.m_graphDef;
			int const current = animator.m_stateMachine.m_currentStateIndex;
			if ( !graph || current < 0 || current >= static_cast< int >( graph->m_animationStateDefs.size() ) )
			{
				return false;
			}
			auto const clip = animator.m_sequences.find( graph->m_animationStateDefs [ current ].m_id );
			if ( clip == animator.m_sequences.end() || !clip->second || !std::isfinite( clip->second->m_durationSeconds ) || clip->second->m_durationSeconds <= 0.f || animator.m_stateMachine.m_currentStateTime / clip->second->m_durationSeconds < transition.m_exitTime )
			{
				return false;
			}
		}
		return true;
	}
}

bool ConfiguredAbilityAnimation::ValidateDefinition( Animator const& animator, ConfiguredAbilityDefinition const& definition, std::string& error )
{
	ConfiguredAnimationPlan plan;
	return BuildPreviewPlan( animator, definition, plan, error );
}

bool ConfiguredAbilityAnimation::BuildPreviewPlan( Animator const& animator, ConfiguredAbilityDefinition const& definition, ConfiguredAnimationPlan& plan, std::string& error )
{
	error.clear();
	AnimationGraphDefinition const* graph = animator.m_stateMachine.m_graphDef;
	if ( !graph || !animator.m_animationSetDef )
	{
		error = "The actor does not have an initialized animation graph and animation set.";
		return false;
	}
	bool hasTrigger = false;
	for ( AnimationParameter const& parameter : animator.m_parameters )
	{
		if ( parameter.m_name == definition.m_animationTrigger && parameter.m_type == AnimationParameterType::Trigger )
		{
			hasTrigger = true;
			break;
		}
	}
	if ( !hasTrigger )
	{
		error = "The actor does not support animation trigger: " + definition.m_animationTrigger;
		return false;
	}
	ConfiguredAnimationPlan candidate;
	candidate.m_trigger = definition.m_animationTrigger;
	for ( AnimationStateDefinition const& state : graph->m_animationStateDefs )
	{
		for ( AnimationTransitionDefinition const& transition : state.m_animationTransitionDefs )
		{
			bool usesTrigger = false;
			for ( AnimationConditionDefinition const& condition : transition.m_animationConditionDefs )
			{
				usesTrigger = usesTrigger || condition.m_param == candidate.m_trigger;
			}
			if ( !usesTrigger )
			{
				continue;
			}
			int const destination = graph->GetAnimationStateDefinitionIndexById( transition.m_to );
			if ( destination < 0 || destination >= static_cast< int >( graph->m_animationStateDefs.size() ) )
			{
				error = "The animation trigger references an unknown state: " + transition.m_to;
				return false;
			}
			if ( candidate.m_stateIndex >= 0 && candidate.m_stateIndex != destination )
			{
				error = "This animation trigger has multiple authored destination states. Configure one cast animation.";
				return false;
			}
			candidate.m_stateIndex = destination;
		}
	}
	if ( candidate.m_stateIndex < 0 || graph->m_animationStateDefs [ candidate.m_stateIndex ].m_isLoop )
	{
		error = "The animation trigger must reference one non-looping cast animation.";
		return false;
	}
	if ( !BuildTimeline( animator, definition, candidate, false, error ) )
	{
		return false;
	}
	plan = std::move( candidate );
	return true;
}

bool ConfiguredAbilityAnimation::CanEnterState( Animator& animator, ConfiguredAnimationPlan const& plan )
{
	AnimationGraphDefinition const* graph = animator.m_stateMachine.m_graphDef;
	int const current = animator.m_stateMachine.m_currentStateIndex;
	if ( !graph || current < 0 || current >= static_cast< int >( graph->m_animationStateDefs.size() ) || plan.m_stateIndex < 0 || plan.m_stateIndex >= static_cast< int >( graph->m_animationStateDefs.size() ) )
	{
		return false;
	}
	for ( AnimationTransitionDefinition const& transition : graph->m_animationStateDefs [ current ].m_animationTransitionDefs )
	{
		if ( transition.m_to == graph->m_animationStateDefs [ plan.m_stateIndex ].m_id && IsAvailableTransition( animator, transition, plan.m_trigger ) )
		{
			return true;
		}
	}
	return false;
}

bool ConfiguredAbilityAnimation::BuildPlan( Animator& animator, ConfiguredAbilityDefinition const& definition, ConfiguredAnimationPlan& plan, std::string& error )
{
	error.clear();
	AnimationGraphDefinition const* graph = animator.m_stateMachine.m_graphDef;
	int const current = animator.m_stateMachine.m_currentStateIndex;
	if ( !graph || !animator.m_animationSetDef || current < 0 || current >= static_cast< int >( graph->m_animationStateDefs.size() ) )
	{
		error = "The actor does not have an initialized animation graph and animation set.";
		return false;
	}
	bool hasTrigger = false;
	for ( AnimationParameter const& parameter : animator.m_parameters )
	{
		hasTrigger = hasTrigger || ( parameter.m_name == definition.m_animationTrigger && parameter.m_type == AnimationParameterType::Trigger );
	}
	if ( !hasTrigger )
	{
		error = "The actor does not support animation trigger: " + definition.m_animationTrigger;
		return false;
	}
	ConfiguredAnimationPlan candidate;
	candidate.m_trigger = definition.m_animationTrigger;
	for ( AnimationTransitionDefinition const& transition : graph->m_animationStateDefs [ current ].m_animationTransitionDefs )
	{
		if ( !IsAvailableTransition( animator, transition, candidate.m_trigger ) )
		{
			continue;
		}
		int const destination = graph->GetAnimationStateDefinitionIndexById( transition.m_to );
		if ( destination < 0 || destination >= static_cast< int >( graph->m_animationStateDefs.size() ) )
		{
			error = "The animation trigger references an unknown state: " + transition.m_to;
			return false;
		}
		if ( candidate.m_stateIndex >= 0 && candidate.m_stateIndex != destination )
		{
			error = "This animation trigger has multiple eligible destination states. Configure one cast animation.";
			return false;
		}
		candidate.m_stateIndex = destination;
	}
	if ( candidate.m_stateIndex < 0 || candidate.m_stateIndex == current || graph->m_animationStateDefs [ candidate.m_stateIndex ].m_isLoop )
	{
		error = "The current animation state cannot enter one non-looping cast animation using this trigger.";
		return false;
	}
	if ( !BuildTimeline( animator, definition, candidate, true, error ) )
	{
		return false;
	}
	plan = std::move( candidate );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool ConfiguredAbilityAnimation::CanPlayIndependent( Animator const& animator, MovementCastAnimationSettings const& movement )
{
	AnimationStateMachine const& machine = animator.m_stateMachine;
	if ( !machine.m_graphDef || !animator.m_animationSetDef || !animator.m_skeletalModel
		|| movement.m_idleSequenceId.empty() || movement.m_locomotionSequenceId.empty() || movement.m_idleSequenceId == movement.m_locomotionSequenceId
		|| movement.m_upperBodyRoot.empty() || !std::isfinite( movement.m_referenceSpeed ) || movement.m_referenceSpeed <= 0.f
		|| !std::isfinite( movement.m_blendSeconds ) || movement.m_blendSeconds < 0.f
		|| !std::isfinite( movement.m_blendOutSeconds ) || movement.m_blendOutSeconds < 0.f )
	{
		return false;
	}
	int const idle = machine.m_graphDef->GetAnimationStateDefinitionIndexById( movement.m_idleSequenceId );
	int const walk = machine.m_graphDef->GetAnimationStateDefinitionIndexById( movement.m_locomotionSequenceId );
	if ( ( machine.m_currentStateIndex != idle && machine.m_currentStateIndex != walk )
		|| ( machine.m_isBlending && machine.m_previousStateIndex != idle && machine.m_previousStateIndex != walk )
		|| !IsLoopingBase( animator, idle ) || !IsLoopingBase( animator, walk ) )
	{
		return false;
	}
	for ( MovementCastBoneWeight const& entry : movement.m_boneWeights )
	{
		if ( entry.m_bone.empty() || !std::isfinite( entry.m_weight ) || entry.m_weight < 0.f || entry.m_weight > 1.f )
		{
			return false;
		}
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
bool ConfiguredAbilityAnimation::BuildPlan( Animator& animator, ConfiguredAbilityDefinition const& definition, MovementCastAnimationSettings const& movement, ConfiguredAnimationPlan& plan, std::string& error )
{
	ConfiguredAnimationPlan candidate;
	if ( CanUseIndependentRoute( definition ) && CanPlayIndependent( animator, movement )
		&& BuildPreviewPlan( animator, definition, candidate, error ) && IsInPlaceSequence( animator, candidate.m_sequenceId )
		&& CanEnterState( animator, candidate ) )
	{
		AnimLayerPlaybackRequest request = MakeLayerPlaybackRequest( animator, movement, candidate );
		if ( !IsMaskInsideUpperBody( *animator.m_skeletalModel, movement.m_upperBodyRoot, request.m_boneWeights ) )
		{
			error = "Invalid movement-cast bone weights for sequence: " + candidate.m_sequenceId;
			return false;
		}
		if ( animator.ValidateLayerAnimation( request ) )
		{
			candidate.m_independentPlayback = true;
			plan = std::move( candidate );
			return true;
		}
		if ( !request.m_rotationReferenceSequenceId.empty() )
		{
			request.m_rotationReferenceSequenceId.clear();
			request.m_rotationReferenceBone.clear();
			request.m_rotationReferenceBlendSeconds = 0.f;
			request.m_rotationReferenceWeight = 0.f;
			if ( animator.ValidateLayerAnimation( request ) )
			{
				error = "Invalid movement-cast rotation reference for sequence: " + candidate.m_sequenceId;
				return false;
			}
		}
	}
	return BuildPlan( animator, definition, plan, error );
}

//-----------------------------------------------------------------------------------------------
AnimLayerPlaybackRequest ConfiguredAbilityAnimation::MakeLayerPlaybackRequest( Animator const& animator, MovementCastAnimationSettings const& movement, ConfiguredAnimationPlan const& plan )
{
	AnimLayerPlaybackRequest request;
	AnimationGraphDefinition const* graph = animator.m_stateMachine.m_graphDef;
	if ( !graph )
	{
		return request;
	}
	request.m_sequenceId = plan.m_sequenceId;
	request.m_blendInSeconds = movement.m_blendSeconds;
	request.m_blendOutSeconds = movement.m_blendOutSeconds;
	request.m_allowedBaseStateIndices = {
		graph->GetAnimationStateDefinitionIndexById( movement.m_idleSequenceId ),
		graph->GetAnimationStateDefinitionIndexById( movement.m_locomotionSequenceId )
	};
	request.m_boneWeights.push_back( { movement.m_upperBodyRoot, 1.f } );
	ApplyBoneWeightOverrides( request, movement.m_boneWeights );
	for ( MovementCastRotationReference const& profile : movement.m_rotationReferences )
	{
		if ( profile.m_sequenceId == plan.m_sequenceId )
		{
			request.m_rotationReferenceSequenceId = profile.m_referenceSequenceId;
			request.m_rotationReferenceBone = profile.m_rootBone;
			request.m_rotationReferenceBlendSeconds = profile.m_blendSeconds;
			request.m_rotationReferenceWeight = profile.m_mode == MovementCastRotationReferenceMode::Always ? 1.f : 0.f;
			ApplyBoneWeightOverrides( request, profile.m_boneWeights );
			break;
		}
	}
	return request;
}
