#include "Game/AbilityTuningSession.hpp"

#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include <cmath>
#include <set>

namespace
{
	bool FindTagName( GameplayTagNode const* node, int tagId, std::string const& prefix, std::string& name )
	{
		if ( !node )
		{
			return false;
		}
		for ( GameplayTagNode const* child : node->m_children )
		{
			if ( !child )
			{
				continue;
			}
			std::string const path = prefix.empty() ? child->m_tag : prefix + "." + child->m_tag;
			if ( child->m_id == tagId )
			{
				name = path;
				return true;
			}
			if ( FindTagName( child, tagId, path, name ) )
			{
				return true;
			}
		}
		return false;
	}

	bool TryGetRegisteredTagName( GameplayTag const& tag, std::string& name )
	{
		name.clear();
		GameplayTagManager& tags = GameplayTagManager::Get();
		// IsValid alone does not prove that an ID is registered; GetTagName asserts.
		return tag.IsValid() && FindTagName( tags.GetRootNode(), tag.m_id, "", name ) && tags.RequestTag( name ) == tag;
	}

	GameplayAbilityDefinition* FindTuningDefinition( std::string const& tag )
	{
		GameplayTag const requested = GameplayTagManager::Get().RequestTag( tag );
		if ( !requested.IsValid() )
		{
			return nullptr;
		}
		for ( GameplayAbilityDefinition* definition : GameplayAbilityDefinition::s_definitions )
		{
			if ( definition && definition->m_tag == requested )
			{
				return definition;
			}
		}
		return nullptr;
	}

	bool ValidateCancellationRules( AbilityTuningValues const& values, GameplayAbilityDefinition const& definition, std::string& error )
	{
		std::set<GameplayTag> targets;
		for ( GameplayTag const& tag : values.m_cancelAbilitiesWithTags )
		{
			std::string name;
			if ( !TryGetRegisteredTagName( tag, name ) || name.compare( 0, 8, "Ability." ) != 0 || !FindTuningDefinition( name ) )
			{
				error = "Cancellation targets must be registered, loaded Ability.* tags. New abilities require a restart.";
				return false;
			}
			if ( tag == definition.m_tag )
			{
				error = "An ability cannot cancel itself: " + name;
				return false;
			}
			if ( !targets.insert( tag ).second )
			{
				error = "Duplicate cancellation target: " + name;
				return false;
			}
		}
		return true;
	}

	GameplayEffectDefinition* FindTuningEffect( std::string const& id )
	{
		for ( GameplayEffectDefinition* effect : GameplayEffectDefinition::s_definitions )
		{
			if ( effect && effect->m_id == id )
			{
				return effect;
			}
		}
		return nullptr;
	}

	bool ValidateConfiguredActions( std::vector< AbilityActionDefinition > const& actions, std::string& error )
	{
		if ( !ConfiguredAbilityDefinition::ValidateActions( actions, error ) )
		{
			return false;
		}
		for ( size_t index = 0; index < actions.size(); ++index )
		{
			if ( !actions [ index ].m_definition->ValidateResources( error ) )
			{
				if ( error.empty() )
				{
					error = "Behavior resource validation failed.";
				}
				error = "Action #" + std::to_string( index + 1 ) + ": " + error;
				return false;
			}
		}
		return true;
	}

	bool UsesDefinition( GameplayAbilitySpec const& spec, GameplayAbilityDefinition const& definition )
	{
		return spec.m_definition == &definition || ( spec.m_instance && spec.m_instance->m_definition == &definition );
	}

	bool ValidateConfiguredHolders( GameplayAbilityDefinition const& definition, ConfiguredAbilityDefinition const& candidate, std::vector<Actor*> const& actors, std::string& error )
	{
		bool hasHolder = false;
		for ( Actor* actor : actors )
		{
			AbilitySystemComponent const* asc = actor ? actor->GetComponentByClass<AbilitySystemComponent>() : nullptr;
			if ( !asc )
			{
				continue;
			}
			bool usesDefinition = false;
			for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
			{
				if ( UsesDefinition( spec, definition ) )
				{
					usesDefinition = true;
					break;
				}
			}
			if ( !usesDefinition )
			{
				continue;
			}
			hasHolder = true;
			SkeletalMeshComponent const* mesh = actor->GetComponentByClass<SkeletalMeshComponent>();
			if ( !mesh || !mesh->m_animator )
			{
				error = "Every current holder of this Configured skill needs an Animator before applying.";
				return false;
			}
			std::string animationError;
			if ( !ConfiguredAbilityAnimation::ValidateDefinition( *mesh->m_animator, candidate, animationError ) )
			{
				error = "Configured skill is incompatible with a current holder: " + animationError;
				return false;
			}
			for ( size_t index = 0; index < candidate.m_actions.size(); ++index )
			{
				std::string sourceError;
				if ( !candidate.m_actions [ index ].m_definition->ValidateSource( *actor, sourceError ) )
				{
					if ( sourceError.empty() )
					{
						sourceError = "Behavior source validation failed.";
					}
					error = "Configured skill is incompatible with a current holder: Action #" + std::to_string( index + 1 ) + ": " + sourceError;
					return false;
				}
			}
		}
		if ( !hasHolder )
		{
			error = "Grant this loaded Configured skill to an actor before applying so its animation can be validated.";
			return false;
		}
		return true;
	}

	GameplayModifierDefinition* ResolveDamageModifier( GameplayEffectDefinition* effect, std::string& error )
	{
		if ( !effect )
		{
			error = "Effect is not loaded. New effects require a restart.";
			return nullptr;
		}
		bool isDamage = false;
		for ( GameplayTag const& tag : effect->m_effectTags )
		{
			isDamage = isDamage || ( tag.IsValid() && GameplayTagManager::Get().GetTagName( tag ) == "Effect.Damage" );
		}
		if ( effect->m_durationPolicy != GameplayEffectDurationPolicy::Instant || !isDamage || effect->m_modifiers.size() != 1 )
		{
			error = "Loaded effect must be instant Effect.Damage with exactly one modifier. DOT, buff and control effects are read-only.";
			return nullptr;
		}
		GameplayModifierDefinition* modifier = effect->m_modifiers.front();
		if ( !modifier || modifier->m_attribute.GetName() != "Health" || modifier->m_operation != GameplayModifierOperation::Add || !std::isfinite( modifier->m_magnitude ) || modifier->m_magnitude > 0.f )
		{
			error = "Loaded damage effect needs one finite non-positive Health/Add modifier.";
			return nullptr;
		}
		error.clear();
		return modifier;
	}

	bool ResolveLoadedDefinition( AbilityTuningValues const& values, GameplayAbilityDefinition*& definition, std::string& error )
	{
		definition = FindTuningDefinition( values.m_tag );
		if ( !definition || definition->m_type != values.m_type )
		{
			error = "Ability is not loaded or its behavior type differs from the source XML. Restart to load structural changes.";
			return false;
		}
		return true;
	}

	bool ConfiguredContentsMatch( ConfiguredAbilityDefinition const& definition, AbilityTuningValues const& values );

	//-----------------------------------------------------------------------------------------------
	bool ResolveTuningValues( AbilityTuningValues const& values, GameplayAbilityDefinition*& definition, ConfiguredAbilityDefinition& configuredCandidate, std::vector<GameplayTag>& cancellationTargets, std::vector<Actor*> const& actors, std::string& error )
	{
		if ( !ResolveLoadedDefinition( values, definition, error ) )
		{
			return false;
		}
		if ( !std::isfinite( values.m_cooldownDuration ) || values.m_cooldownDuration < 0.f || ( values.m_cooldownDuration > 0.f && !definition->m_cooldownTag.IsValid() ) )
		{
			error = "Cooldown must be finite, non-negative, and have a loaded cooldown tag when positive.";
			return false;
		}
		if ( !ValidateCancellationRules( values, *definition, error ) )
		{
			return false;
		}
		cancellationTargets = values.m_cancelAbilitiesWithTags;
		if ( values.m_type == "Configured" )
		{
			auto const* configured = dynamic_cast< ConfiguredAbilityDefinition const* >( definition );
			if ( !configured || values.m_animationTrigger.empty() )
			{
				error = "Configured tuning needs its loaded definition type and one non-empty animation trigger.";
				return false;
			}
			std::string cooldownName;
			if ( values.m_cooldownDuration > 0.f && !TryGetRegisteredTagName( definition->m_cooldownTag, cooldownName ) )
			{
				error = "A positive Configured cooldown requires a loaded cooldown tag.";
				return false;
			}
			if ( !ValidateConfiguredActions( values.m_actions, error ) )
			{
				return false;
			}
			// Build independent storage before validation or any mutation of the shared definition.
			configuredCandidate = *configured;
			configuredCandidate.m_animationTrigger = values.m_animationTrigger;
			configuredCandidate.m_allowMovementWhileCasting = values.m_allowMovementWhileCasting;
			configuredCandidate.m_actions = values.m_actions;
			configuredCandidate.m_cooldownDuration = values.m_cooldownDuration;
			if ( !ConfiguredContentsMatch( *configured, values ) )
			{
				return ValidateConfiguredHolders( *definition, configuredCandidate, actors, error );
			}
		}
		return true;
	}

	bool HasCastingUser( GameplayAbilityDefinition const& definition, std::vector<Actor*> const& actors )
	{
		for ( Actor* actor : actors )
		{
			AbilitySystemComponent* asc = actor ? actor->GetComponentByClass<AbilitySystemComponent>() : nullptr;
			if ( !asc )
			{
				continue;
			}
			for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
			{
				if ( spec.m_instance && spec.m_instance->m_isActive && UsesDefinition( spec, definition ) )
				{
					return true;
				}
			}
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	void CommitTuningValues( AbilityTuningValues const& values, GameplayAbilityDefinition& definition, ConfiguredAbilityDefinition& configuredCandidate, std::vector<GameplayTag>& cancellationTargets, std::vector<Actor*> const& actors )
	{
		// All storage and validation are prepared before this point. Keep shared addresses.
		if ( auto* configured = dynamic_cast< ConfiguredAbilityDefinition* >( &definition ); configured && values.m_type == "Configured" )
		{
			if ( !ConfiguredContentsMatch( *configured, values ) )
			{
				configured->m_animationTrigger.swap( configuredCandidate.m_animationTrigger );
				configured->m_actions.swap( configuredCandidate.m_actions );
			}
			configured->m_allowMovementWhileCasting = configuredCandidate.m_allowMovementWhileCasting;
		}
		definition.m_cooldownDuration = values.m_cooldownDuration;
		definition.m_canBeCanceled = values.m_canBeCanceled;
		definition.m_cancelAbilitiesWithTags.swap( cancellationTargets );
		// Active cooldown GameplayEffects keep their existing duration and addresses.
		for ( Actor* actor : actors )
		{
			AbilitySystemComponent* asc = actor ? actor->GetComponentByClass<AbilitySystemComponent>() : nullptr;
			if ( !asc )
			{
				continue;
			}
			for ( GameplayAbilitySpec& spec : asc->m_grantedAbilitySpecs )
			{
				if ( UsesDefinition( spec, definition ) )
				{
					spec.m_cooldownDuration = values.m_cooldownDuration;
				}
			}
		}
	}

	bool ActionsMatch( AbilityActionDefinition const& left, AbilityActionDefinition const& right )
	{
		return left.IsEquivalent( right );
	}

	bool ConfiguredContentsMatch( ConfiguredAbilityDefinition const& definition, AbilityTuningValues const& values )
	{
		if ( definition.m_animationTrigger != values.m_animationTrigger || definition.m_actions.size() != values.m_actions.size() )
		{
			return false;
		}
		for ( size_t index = 0; index < definition.m_actions.size(); ++index )
		{
			if ( !ActionsMatch( definition.m_actions [ index ], values.m_actions [ index ] ) )
			{
				return false;
			}
		}
		return true;
	}
}

//-----------------------------------------------------------------------------------------------
bool AbilityTuningValues::operator==( AbilityTuningValues const& other ) const
{
	if ( m_tag != other.m_tag || m_type != other.m_type || m_cooldownDuration != other.m_cooldownDuration || m_canBeCanceled != other.m_canBeCanceled || m_cancelAbilitiesWithTags != other.m_cancelAbilitiesWithTags )
	{
		return false;
	}
	if ( m_type == "Configured" )
	{
		if ( m_animationTrigger != other.m_animationTrigger ||
			 m_allowMovementWhileCasting != other.m_allowMovementWhileCasting ||
			 m_actions.size() != other.m_actions.size() )
		{
			return false;
		}
		for ( size_t index = 0; index < m_actions.size(); ++index )
		{
			if ( !ActionsMatch( m_actions [ index ], other.m_actions [ index ] ) )
			{
				return false;
			}
		}
		return true;
	}
	return true;
}

bool AbilityTuningSession::RequestApply( AbilityTuningValues const& values, std::vector<Actor*> const& actors, std::string& error )
{
	error.clear();
	GameplayAbilityDefinition* definition = nullptr;
	ConfiguredAbilityDefinition configuredCandidate;
	std::vector<GameplayTag> cancellationTargets;
	if ( !ResolveTuningValues( values, definition, configuredCandidate, cancellationTargets, actors, error ) )
	{
		return false;
	}
	m_errors.erase( values.m_tag );
	if ( HasCastingUser( *definition, actors ) )
	{
		m_pending [ values.m_tag ] = values;
		return true;
	}
	CommitTuningValues( values, *definition, configuredCandidate, cancellationTargets, actors );
	m_pending.erase( values.m_tag );
	return true;
}

void AbilityTuningSession::Update( std::vector<Actor*> const& actors )
{
	for ( auto pending = m_pending.begin(); pending != m_pending.end(); )
	{
		GameplayAbilityDefinition* definition = nullptr;
		std::string error;
		if ( !ResolveLoadedDefinition( pending->second, definition, error ) )
		{
			m_errors [ pending->first ] = error;
			pending = m_pending.erase( pending );
			continue;
		}
		// A paused or long cast needs only this address check each frame.
		if ( HasCastingUser( *definition, actors ) )
		{
			++pending;
			continue;
		}
		ConfiguredAbilityDefinition configuredCandidate;
		std::vector<GameplayTag> cancellationTargets;
		if ( !ResolveTuningValues( pending->second, definition, configuredCandidate, cancellationTargets, actors, error ) )
		{
			m_errors [ pending->first ] = error;
			pending = m_pending.erase( pending );
			continue;
		}
		CommitTuningValues( pending->second, *definition, configuredCandidate, cancellationTargets, actors );
		m_errors.erase( pending->first );
		pending = m_pending.erase( pending );
	}
}

//-----------------------------------------------------------------------------------------------
AbilityTuningStatus AbilityTuningSession::Inspect( AbilityTuningValues const& values, std::vector<Actor*> const& actors ) const
{
	AbilityTuningStatus status;
	auto pending = m_pending.find( values.m_tag );
	status.m_hasPending = pending != m_pending.end();
	status.m_pendingMatchesDraft = status.m_hasPending && pending->second == values;
	auto error = m_errors.find( values.m_tag );
	if ( error != m_errors.end() )
	{
		status.m_error = error->second;
	}
	GameplayAbilityDefinition const* definition = FindTuningDefinition( values.m_tag );
	if ( !definition )
	{
		return status;
	}
	status.m_found = true;
	status.m_liveValues.m_tag = values.m_tag;
	status.m_liveValues.m_type = definition->m_type;
	status.m_liveValues.m_cooldownDuration = definition->m_cooldownDuration;
	status.m_liveValues.m_canBeCanceled = definition->m_canBeCanceled;
	status.m_liveValues.m_cancelAbilitiesWithTags = definition->m_cancelAbilitiesWithTags;
	if ( auto const* configured = dynamic_cast< ConfiguredAbilityDefinition const* >( definition ) )
	{
		status.m_liveValues.m_animationTrigger = configured->m_animationTrigger;
		status.m_liveValues.m_allowMovementWhileCasting = configured->m_allowMovementWhileCasting;
		status.m_liveValues.m_actions = configured->m_actions;
		status.m_requiresHolderValidation = !ConfiguredContentsMatch( *configured, values );
	}
	status.m_effectId = definition->m_effectDef ? definition->m_effectDef->m_id : "";
	status.m_matchesRuntime = status.m_liveValues == values;
	for ( Actor* actor : actors )
	{
		AbilitySystemComponent const* asc = actor ? actor->GetComponentByClass<AbilitySystemComponent>() : nullptr;
		if ( !asc )
		{
			continue;
		}
		for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
		{
			if ( !UsesDefinition( spec, *definition ) )
			{
				continue;
			}
			++status.m_grantedInstances;
			if ( spec.m_instance && spec.m_instance->m_isActive )
			{
				++status.m_activeInstances;
			}
			status.m_matchesRuntime = status.m_matchesRuntime && spec.m_cooldownDuration == values.m_cooldownDuration;
		}
	}
	return status;
}

void AbilityTuningSession::CancelPending( std::string const& tag )
{
	m_pending.erase( tag );
	m_errors.erase( tag );
}

void AbilityTuningSession::CancelAllPending()
{
	m_pending.clear();
	m_errors.clear();
}

size_t AbilityTuningSession::GetPendingCount() const
{
	return m_pending.size();
}

DamageTuningStatus AbilityTuningSession::InspectDamage( std::string const& effectId ) const
{
	DamageTuningStatus status;
	GameplayEffectDefinition* effect = FindTuningEffect( effectId );
	status.m_found = effect != nullptr;
	if ( auto* modifier = ResolveDamageModifier( effect, status.m_error ) )
	{
		status.m_editable = true;
		status.m_liveDamage = -modifier->m_magnitude;
	}
	return status;
}

bool AbilityTuningSession::ApplyDamage( std::string const& effectId, float damage, std::string& error )
{
	error.clear();
	if ( !std::isfinite( damage ) || damage < 0.f )
	{
		error = "Damage must be finite and at least zero.";
		return false;
	}
	GameplayModifierDefinition* modifier = ResolveDamageModifier( FindTuningEffect( effectId ), error );
	if ( !modifier )
	{
		return false;
	}
	modifier->m_magnitude = -damage;
	return true;
}
