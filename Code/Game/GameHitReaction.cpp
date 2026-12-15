#include "Game/GameHitReaction.hpp"

#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/Game.hpp"
#include "Game/GameDamageRules.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/Animation/AnimationSequence.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
	constexpr double MAX_ANIMATION_STALL_SECONDS = 0.5;

	struct ReactionTarget
	{
		Game* m_game;
		Character* m_owner;
		AbilitySystemComponent* m_asc;
		ActorHandle m_handle;

		bool IsRegistered() const
		{
			return m_game && m_game->GetActorByHandle( m_handle ) == m_owner;
		}

		bool IsBound() const
		{
			return IsRegistered() && m_owner->m_game == m_game && m_asc && m_owner->GetAbilitySystemComponent() == m_asc && m_asc->GetOwner() == m_owner;
		}

		bool IsLiving() const
		{
			if ( !IsBound() || m_owner->IsDead() || m_owner->HasStartedDeath() )
			{
				return false;
			}
			float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
			GameplayTagManager& tags = GameplayTagManager::Get();
			if ( !std::isfinite( health ) || health <= 0.f || m_asc->HasTag( tags.RequestTag( "State.Dead" ) ) )
			{
				return false;
			}
			GameplayTag const death = tags.RequestTag( "Ability.Death" );
			for ( GameplayAbilitySpec const& spec : m_asc->m_grantedAbilitySpecs )
			{
				if ( spec.m_instance && spec.m_instance->m_isActive && spec.m_instance->m_tag == death )
				{
					return false;
				}
			}
			return true;
		}

		bool CanContinue( GameHitReaction* reaction ) const
		{
			if ( IsLiving() )
			{
				return true;
			}
			if ( IsRegistered() )
			{
				reaction->StopForDeath();
			}
			return false;
		}
	};

	bool AllowsInterruption( AbilitySystemComponent const& asc, HitReactionInterruptPolicy policy )
	{
		for ( GameplayAbilitySpec const& spec : asc.m_grantedAbilitySpecs )
		{
			if ( !spec.m_instance || !spec.m_instance->m_isActive )
			{
				continue;
			}
			if ( policy == HitReactionInterruptPolicy::Never || !spec.m_definition || spec.m_instance->m_definition != spec.m_definition || spec.m_instance->m_ownerASC != &asc )
			{
				return false;
			}
			if ( policy == HitReactionInterruptPolicy::Cancelable && !spec.m_definition->m_canBeCanceled )
			{
				return false;
			}
		}
		return true;
	}

	bool IsGrantedAndActive( AbilitySystemComponent const& asc, GameplayAbility const* ability )
	{
		for ( GameplayAbilitySpec const& spec : asc.m_grantedAbilitySpecs )
		{
			if ( spec.m_instance == ability )
			{
				return spec.m_instance->m_isActive;
			}
		}
		return false;
	}

	bool InterruptCasts( ReactionTarget const& target, HitReactionInterruptPolicy policy )
	{
		std::vector< GameplayAbility* > active;
		for ( GameplayAbilitySpec const& spec : target.m_asc->m_grantedAbilitySpecs )
		{
			if ( spec.m_instance && spec.m_instance->m_isActive )
			{
				active.push_back( spec.m_instance );
			}
		}
		bool canceled = false;
		for ( GameplayAbility* ability : active )
		{
			if ( !AllowsInterruption( *target.m_asc, policy ) )
			{
				break;
			}
			if ( IsGrantedAndActive( *target.m_asc, ability ) )
			{
				ability->CancelAbility();
				if ( !target.IsLiving() )
				{
					return false;
				}
				canceled = canceled || !IsGrantedAndActive( *target.m_asc, ability );
			}
		}
		return canceled;
	}

	Animator* GetAnimator( Character const& owner )
	{
		SkeletalMeshComponent* mesh = owner.GetComponentByClass< SkeletalMeshComponent >();
		return mesh ? mesh->m_animator : nullptr;
	}

	AnimationParameter* FindParameter( std::vector< AnimationParameter >& parameters, std::string const& name, AnimationParameterType type )
	{
		for ( AnimationParameter& parameter : parameters )
		{
			if ( parameter.m_name == name )
			{
				return parameter.m_type == type ? &parameter : nullptr;
			}
		}
		return nullptr;
	}

	AnimationSequence const* FindStateClip( Animator const& animator, int index )
	{
		AnimationGraphDefinition const* graph = animator.m_animationGraphDef;
		if ( !graph || !animator.m_animationSetDef || index < 0 || index >= static_cast< int >( graph->m_animationStateDefs.size() ) )
		{
			return nullptr;
		}
		std::string const& state = graph->m_animationStateDefs [ index ].m_id;
		auto const clip = animator.m_sequences.find( state );
		if ( clip == animator.m_sequences.end() || !clip->second || !std::isfinite( clip->second->m_durationSeconds ) || clip->second->m_durationSeconds <= 0.f )
		{
			return nullptr;
		}
		for ( AnimationSequenceDefinition const& sequence : animator.m_animationSetDef->m_sequenceDefs )
		{
			if ( sequence.m_id == state )
			{
				return clip->second;
			}
		}
		return nullptr;
	}

	bool HasSafeTransitions( Animator const& animator, AnimationStateDefinition const& state )
	{
		for ( AnimationTransitionDefinition const& transition : state.m_animationTransitionDefs )
		{
			int const destination = animator.m_animationGraphDef->GetAnimationStateDefinitionIndexById( transition.m_to );
			if ( !FindStateClip( animator, destination ) || !std::isfinite( transition.m_blendDuration ) || transition.m_blendDuration < 0.f || ( transition.m_hasExitTime && !std::isfinite( transition.m_exitTime ) ) )
			{
				return false;
			}
		}
		return true;
	}

	int FindTriggeredState( AnimationStateMachine preview, std::vector< AnimationParameter > parameters, std::string const& trigger, float currentDuration )
	{
		AnimationGraphDefinition const* graph = preview.m_graphDef;
		AnimationParameterDefinition const* definition = graph->GetParameterDefinitionByName( trigger );
		if ( !definition || definition->m_type != AnimationParameterType::Trigger )
		{
			return -1;
		}
		AnimationParameter* parameter = FindParameter( parameters, trigger, AnimationParameterType::Trigger );
		if ( !parameter || parameter->m_value.m_boolValue )
		{
			return -1;
		}
		parameter->m_value.m_boolValue = true;
		AnimationStateDefinition const& state = graph->m_animationStateDefs [ preview.m_currentStateIndex ];
		AnimationStateMachine afterAdvance = preview;
		afterAdvance.m_currentStateTime = std::numeric_limits< float >::infinity();
		int triggerDestination = -1;
		bool foundImmediateEntry = false;
		for ( AnimationTransitionDefinition const& transition : state.m_animationTransitionDefs )
		{
			bool usesTrigger = false;
			for ( AnimationConditionDefinition const& condition : transition.m_animationConditionDefs )
			{
				if ( condition.m_param == trigger )
				{
					if ( condition.m_op != AnimationConditionOperator::Triggered )
					{
						return -1;
					}
					usesTrigger = true;
				}
			}
			if ( usesTrigger )
			{
				int const destination = graph->GetAnimationStateDefinitionIndexById( transition.m_to );
				if ( destination < 0 || destination == preview.m_currentStateIndex || ( triggerDestination >= 0 && destination != triggerDestination ) )
				{
					return -1;
				}
				triggerDestination = destination;
			}
			if ( !foundImmediateEntry && transition.m_to != state.m_id && afterAdvance.CanTransition( transition, parameters, currentDuration ) )
			{
				if ( !usesTrigger || !preview.CanTransition( transition, parameters, currentDuration ) )
				{
					return -1;
				}
				foundImmediateEntry = true;
			}
		}
		return foundImmediateEntry ? triggerDestination : -1;
	}

	struct ReactionAnimation
	{
		int m_state = -1;
		int m_recoveryState = -1;
		float m_duration = 0.f;
		bool m_setSpeed = false;
	};

	ReactionAnimation FindReactionAnimation( Animator const& animator, std::string const& trigger )
	{
		AnimationStateMachine preview = animator.m_stateMachine;
		AnimationGraphDefinition const* graph = preview.m_graphDef;
		int const current = preview.m_currentStateIndex;
		AnimationSequence const* sourceClip = FindStateClip( animator, current );
		if ( !graph || graph != animator.m_animationGraphDef || !sourceClip || !FindStateClip( animator, preview.m_previousStateIndex ) || trigger == "DeathTrigger" )
		{
			return {};
		}
		AnimationStateDefinition const& source = graph->m_animationStateDefs [ current ];
		if ( source.m_id == "Death" || !HasSafeTransitions( animator, source ) )
		{
			return {};
		}
		std::vector< AnimationParameter > parameters = animator.m_parameters;
		AnimationParameterDefinition const* speedDefinition = graph->GetParameterDefinitionByName( "Speed" );
		if ( speedDefinition )
		{
			AnimationParameter* speed = FindParameter( parameters, "Speed", AnimationParameterType::Float );
			if ( !speed || speedDefinition->m_type != AnimationParameterType::Float )
			{
				return {};
			}
			speed->m_value.m_floatValue = 0.f;
		}
		int const next = FindTriggeredState( preview, parameters, trigger, sourceClip->m_durationSeconds );
		AnimationSequence const* clip = FindStateClip( animator, next );
		if ( !clip )
		{
			return {};
		}
		AnimationStateDefinition const& state = graph->m_animationStateDefs [ next ];
		if ( state.m_id == "Death" || state.m_isLoop || !HasSafeTransitions( animator, state ) )
		{
			return {};
		}
		preview.m_currentStateIndex = next;
		preview.m_currentStateTime = 0.f;
		if ( graph->GetParameterDefinitionByName( "DeathTrigger" ) )
		{
			int const death = FindTriggeredState( preview, parameters, "DeathTrigger", clip->m_durationSeconds );
			if ( death < 0 || graph->m_animationStateDefs [ death ].m_id != "Death" )
			{
				return {};
			}
		}
		for ( AnimationParameter& parameter : parameters )
		{
			if ( parameter.m_type == AnimationParameterType::Trigger )
			{
				parameter.m_value.m_boolValue = false;
			}
		}
		preview.m_currentStateTime = clip->m_durationSeconds;
		int recovery = -1;
		for ( AnimationTransitionDefinition const& transition : state.m_animationTransitionDefs )
		{
			if ( transition.m_to == state.m_id )
			{
				continue;
			}
			if ( transition.m_to != "Death" && ( !transition.m_hasExitTime || transition.m_exitTime < 1.f ) )
			{
				return {};
			}
			if ( recovery < 0 && preview.CanTransition( transition, parameters, clip->m_durationSeconds ) )
			{
				if ( transition.m_to == "Death" )
				{
					return {};
				}
				recovery = graph->GetAnimationStateDefinitionIndexById( transition.m_to );
			}
		}
		if ( recovery < 0 )
		{
			return {};
		}
		return { next, recovery, clip->m_durationSeconds, speedDefinition != nullptr };
	}

	void StopMovement( Character& owner )
	{
		if ( MovementComponent* movement = owner.GetComponentByClass< MovementComponent >() )
		{
			movement->SetVelocity( Vec3::ZERO );
		}
	}
}

GameHitReaction::GameHitReaction( Character& owner ) : m_owner( owner ), m_game( owner.m_game ), m_asc( owner.GetAbilitySystemComponent() )
{
}

GameHitReaction::~GameHitReaction()
{
	Stop();
}

void GameHitReaction::QueueDamage( GameDamageResult const& result )
{
	HitReactionSettings const& settings = m_owner.m_definition.m_hitReaction;
	if ( !settings.m_enabled || ( result.m_isPeriodic && !settings.m_reactToPeriodicDamage ) || !std::isfinite( result.m_actualDamage ) || result.m_actualDamage <= 0.f )
	{
		return;
	}
	ReactionTarget const target { m_game, &m_owner, m_asc, result.m_targetActorHandle };
	bool const lethalImpact = !result.m_isPeriodic && std::isfinite( result.m_healthAfter ) && result.m_healthAfter <= 0.f;
	if ( !( lethalImpact ? target.IsBound() : target.IsLiving() ) || !m_game->m_clock || m_game->m_clock->GetDeltaSeconds() <= 0.0 || ( m_targetHandle.IsValid() && m_targetHandle != result.m_targetActorHandle ) )
	{
		return;
	}
	if ( lethalImpact )
	{
		m_targetHandle = result.m_targetActorHandle;
		m_pendingInstigator = result.m_instigatorActorHandle;
		m_pendingDamage = result.m_actualDamage;
		m_pendingCritical = result.m_isCritical;
		m_pendingLethalImpact = true;
		m_pendingCanInterrupt = false;
		return;
	}
	Clock const& clock = *m_game->m_clock;
	if ( m_pendingLethalImpact || clock.GetFrameCount() == m_lastFeedbackFrame || clock.GetTotalSeconds() < m_nextFeedbackTime )
	{
		return;
	}
	m_targetHandle = result.m_targetActorHandle;
	bool const preferCritical = result.m_isCritical && !m_pendingCritical;
	bool const preferDamage = result.m_isCritical == m_pendingCritical && result.m_actualDamage > m_pendingDamage;
	if ( preferCritical || preferDamage )
	{
		m_pendingDamage = result.m_actualDamage;
		m_pendingInstigator = result.m_instigatorActorHandle;
		m_pendingCritical = result.m_isCritical;
	}
	m_pendingCanInterrupt = m_pendingCanInterrupt || ( !m_ownedStun.IsValid() && AllowsInterruption( *m_asc, settings.m_interruptPolicy ) );
}

void GameHitReaction::Update()
{
	if ( m_pendingDamage <= 0.f && !m_ownedStun.IsValid() )
	{
		return;
	}
	ReactionTarget const target { m_game, &m_owner, m_asc, m_targetHandle };
	HitReactionSettings const& settings = m_owner.m_definition.m_hitReaction;
	if ( !settings.m_enabled || !( m_pendingLethalImpact ? target.IsBound() : target.IsLiving() ) || !m_game->m_clock )
	{
		Stop();
		return;
	}
	Clock const& clock = *m_game->m_clock;
	if ( clock.GetDeltaSeconds() <= 0.0 )
	{
		return;
	}
	double const now = clock.GetTotalSeconds();
	int const frame = clock.GetFrameCount();
	if ( m_pendingLethalImpact )
	{
		PlayPendingLethalImpact( now, frame );
		return;
	}
	UpdateRecovery( now, frame );
	float const damage = m_pendingDamage;
	ActorHandle const instigator = m_pendingInstigator;
	bool const isCritical = m_pendingCritical;
	bool const canInterrupt = m_pendingCanInterrupt;
	m_pendingDamage = 0.f;
	m_pendingInstigator = ActorHandle::INVALID;
	m_pendingCritical = false;
	m_pendingCanInterrupt = false;
	if ( damage <= 0.f || frame == m_lastFeedbackFrame || now < m_nextFeedbackTime )
	{
		return;
	}
	m_lastFeedbackFrame = frame;
	m_nextFeedbackTime = now + settings.m_minIntervalSeconds;
	GameplayTagManager& tags = GameplayTagManager::Get();
	GameplayTag const event = tags.RequestTag( "Event.HitReact" );
	if ( event.IsValid() )
	{
		GameplayEventData data;
		data.m_target = &m_owner;
		data.m_magnitude = damage;
		m_asc->SendGameplayEvent( event, data );
		if ( !target.CanContinue( this ) )
		{
			return;
		}
	}
	if ( ExecuteImpactCue( settings.m_cueTag, damage, instigator, isCritical ) && !target.CanContinue( this ) )
	{
		return;
	}
	if ( !canInterrupt || m_ownedStun.IsValid() || !AllowsInterruption( *m_asc, settings.m_interruptPolicy ) )
	{
		return;
	}
	bool const canceled = InterruptCasts( target, settings.m_interruptPolicy );
	if ( target.CanContinue( this ) && !m_asc->HasActiveAbility() )
	{
		StartRecovery( canceled, now, frame );
	}
}

bool GameHitReaction::ExecuteImpactCue( std::string const& cueTag, float damage, ActorHandle instigator, bool isCritical ) const
{
	if ( cueTag.empty() )
	{
		return false;
	}
	GameplayTagManager& tags = GameplayTagManager::Get();
	GameplayTag cue = tags.RequestTag( cueTag );
	auto const& cues = GameplayCueManager::Get().m_staticCues;
	auto registered = cues.find( cue );
	if ( isCritical && cueTag == "GameplayCue.VFX.HitImpact" )
	{
		GameplayTag const criticalCue = tags.RequestTag( "GameplayCue.VFX.CriticalImpact" );
		auto const registeredCritical = cues.find( criticalCue );
		if ( criticalCue.IsValid() && registeredCritical != cues.end() && registeredCritical->second )
		{
			cue = criticalCue;
			registered = registeredCritical;
		}
	}
	if ( !cue.IsValid() || registered == cues.end() || !registered->second )
	{
		return false;
	}
	GameplayCueParameters parameters;
	parameters.m_location = m_owner.m_position;
	parameters.m_magnitude = damage;
	parameters.m_instigator = m_game->GetActorByHandle( instigator );
	m_asc->ExecuteGameplayCue( cue, parameters );
	return true;
}

void GameHitReaction::PlayPendingLethalImpact( double now, int frame )
{
	HitReactionSettings const& settings = m_owner.m_definition.m_hitReaction;
	float const damage = m_pendingDamage;
	ActorHandle const instigator = m_pendingInstigator;
	bool const isCritical = m_pendingCritical;
	Stop();
	if ( !settings.m_enabled )
	{
		return;
	}
	m_lastFeedbackFrame = frame;
	m_nextFeedbackTime = now + settings.m_minIntervalSeconds;
	ExecuteImpactCue( settings.m_cueTag, damage, instigator, isCritical );
}

void GameHitReaction::StartRecovery( bool canceledCast, double now, int frame )
{
	HitReactionSettings const& settings = m_owner.m_definition.m_hitReaction;
	GameplayTag const stun = GameplayTagManager::Get().RequestTag( "State.Stunned" );
	if ( !stun.IsValid() )
	{
		return;
	}
	Animator* animator = GetAnimator( m_owner );
	ReactionAnimation const animation = animator && !settings.m_animationTrigger.empty() ? FindReactionAnimation( *animator, settings.m_animationTrigger ) : ReactionAnimation();
	if ( animation.m_state < 0 && !canceledCast )
	{
		return;
	}
	if ( animation.m_state >= 0 )
	{
		m_animator = animator;
		m_graph = animator->m_stateMachine.m_graphDef;
		m_animationState = animation.m_state;
		m_recoveryState = animation.m_recoveryState;
		m_animationDuration = animation.m_duration;
		m_lastAnimationTime = -1.f;
		m_lastProgressTime = now;
		m_triggerFrame = frame;
		m_ownedTrigger = settings.m_animationTrigger;
		if ( animation.m_setSpeed )
		{
			animator->SetFloat( "Speed", 0.f );
		}
		animator->SetTrigger( m_ownedTrigger );
	}
	m_interruptEndTime = canceledCast ? now + settings.m_recoverySeconds : 0.0;
	m_asc->AddTag( stun );
	m_ownedStun = stun;
	StopMovement( m_owner );
}

void GameHitReaction::UpdateRecovery( double now, int frame )
{
	if ( !m_ownedStun.IsValid() )
	{
		return;
	}
	if ( m_animator )
	{
		bool const sameGraph = GetAnimator( m_owner ) == m_animator && m_animator->m_stateMachine.m_graphDef == m_graph && m_animator->m_animationGraphDef == m_graph;
		if ( sameGraph && !m_ownedTrigger.empty() && frame == m_triggerFrame )
		{
			StopMovement( m_owner );
			return;
		}
		bool ownsState = sameGraph && m_animator->m_stateMachine.m_currentStateIndex == m_animationState;
		if ( ownsState && !m_ownedTrigger.empty() )
		{
			AnimationParameter* trigger = FindParameter( m_animator->m_parameters, m_ownedTrigger, AnimationParameterType::Trigger );
			ownsState = trigger && !trigger->m_value.m_boolValue;
		}
		ReleaseTrigger();
		if ( ownsState )
		{
			m_interruptEndTime = 0.0;
			AnimationStateMachine& machine = m_animator->m_stateMachine;
			float const time = machine.m_currentStateTime;
			if ( std::isfinite( time ) && time >= 0.f && time < m_animationDuration )
			{
				if ( time > m_lastAnimationTime )
				{
					m_lastAnimationTime = time;
					m_lastProgressTime = now;
				}
				if ( now - m_lastProgressTime < MAX_ANIMATION_STALL_SECONDS )
				{
					StopMovement( m_owner );
					return;
				}
			}
			AnimationParameter* death = FindParameter( m_animator->m_parameters, "DeathTrigger", AnimationParameterType::Trigger );
			if ( ( !death || !death->m_value.m_boolValue ) && FindStateClip( *m_animator, m_recoveryState ) )
			{
				machine.ChangeState( m_recoveryState );
				machine.m_blendDuration = 0.f;
			}
		}
		m_animator = nullptr;
	}
	if ( now < m_interruptEndTime )
	{
		StopMovement( m_owner );
		return;
	}
	EndRecovery();
}

void GameHitReaction::ReleaseTrigger() noexcept
{
	if ( !m_ownedTrigger.empty() && m_animator && GetAnimator( m_owner ) == m_animator )
	{
		if ( AnimationParameter* trigger = FindParameter( m_animator->m_parameters, m_ownedTrigger, AnimationParameterType::Trigger ) )
		{
			trigger->m_value.m_boolValue = false;
		}
	}
	m_ownedTrigger.clear();
}

void GameHitReaction::EndRecovery() noexcept
{
	ReleaseTrigger();
	if ( m_ownedStun.IsValid() && m_asc && std::find( m_owner.m_components.begin(), m_owner.m_components.end(), m_asc ) != m_owner.m_components.end() )
	{
		m_asc->RemoveTag( m_ownedStun );
	}
	m_ownedStun = GameplayTag();
	m_interruptEndTime = 0.0;
	m_lastProgressTime = 0.0;
	m_lastAnimationTime = -1.f;
	m_animationDuration = 0.f;
	m_animator = nullptr;
	m_graph = nullptr;
	m_animationState = -1;
	m_recoveryState = -1;
	m_triggerFrame = -1;
}

void GameHitReaction::Stop() noexcept
{
	m_pendingDamage = 0.f;
	m_pendingInstigator = ActorHandle::INVALID;
	m_pendingCritical = false;
	m_pendingLethalImpact = false;
	m_pendingCanInterrupt = false;
	EndRecovery();
}

void GameHitReaction::StopForDeath()
{
	ReactionTarget const target { m_game, &m_owner, m_asc, m_targetHandle };
	if ( m_pendingLethalImpact && target.IsBound() && m_game->m_clock && m_game->m_clock->GetDeltaSeconds() > 0.0 )
	{
		Clock const& clock = *m_game->m_clock;
		PlayPendingLethalImpact( clock.GetTotalSeconds(), clock.GetFrameCount() );
		return;
	}
	Stop();
}
