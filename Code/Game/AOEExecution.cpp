#include "Game/AOEExecution.hpp"

#include "Game/Character.hpp"
#include "Game/Game.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/Core/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace
{

	bool IsFinite( Vec3 const& position )
	{
		return std::isfinite( position.x ) && std::isfinite( position.y ) && std::isfinite( position.z );
	}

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

	bool IsLoadedEffect( GameplayEffectDefinition const* effect )
	{
		return effect && std::find( GameplayEffectDefinition::s_definitions.begin(), GameplayEffectDefinition::s_definitions.end(), effect ) != GameplayEffectDefinition::s_definitions.end();
	}

	bool ValidateCueTag( GameplayTag const& cueTag, bool requireCue, std::string& error )
	{
		if ( !cueTag.IsValid() && !requireCue )
		{
			return true;
		}
		std::string name;
		GameplayTagManager& tags = GameplayTagManager::Get();
		if ( !cueTag.IsValid() || !FindTagName( tags.GetRootNode(), cueTag.m_id, "", name ) || name.compare( 0, 12, "GameplayCue." ) != 0 || tags.RequestTag( name ) != cueTag )
		{
			error = "AOE cue must use a registered GameplayCue.* tag.";
			return false;
		}
		return true;
	}

	bool ValidateCueResources( GameplayTag const& cueTag, std::string& error )
	{
		if ( !cueTag.IsValid() )
		{
			return true;
		}
		if ( !g_engine || !g_engine->m_vfxSystem || !g_engine->m_render || !g_engine->m_particleSystem )
		{
			error = "AOE visuals require the VFX, renderer and particle systems.";
			return false;
		}
		GameplayCueManager const& cues = GameplayCueManager::Get();
		auto const staticCue = cues.m_staticCues.find( cueTag );
		if ( staticCue != cues.m_staticCues.end() )
		{
			if ( !staticCue->second )
			{
				error = "AOE cue has an empty static cue entry.";
				return false;
			}
			return true;
		}
		auto const actorCue = cues.m_actorCueFactories.find( cueTag );
		if ( actorCue == cues.m_actorCueFactories.end() || !actorCue->second )
		{
			error = "AOE cue requires a registered static cue or actor factory.";
			return false;
		}
		return true;
	}

	bool HasRegisteredASC( Game& game, Character const& source )
	{
		AbilitySystemComponent* asc = source.GetAbilitySystemComponent();
		return source.m_game == &game && source.m_handle.IsValid() && game.GetActorByHandle( source.m_handle ) == &source && asc && asc->GetOwner() == &source;
	}

	Character* ResolveLivingEnemy( Game& game, Character const& source, ActorHandle const& handle )
	{
		Character* target = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
		AbilitySystemComponent* asc = target ? target->GetAbilitySystemComponent() : nullptr;
		if ( !target || target->m_game != &game || target->m_handle != handle || !asc || asc->GetOwner() != target || target->IsDead() || !GameTargeting::AreEnemies( source, *target ) )
		{
			return nullptr;
		}
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f ? target : nullptr;
	}

	bool ResolveSource( Game& game, AOESourceResolver const& resolver, Character*& source, std::string& error )
	{
		source = nullptr;
		if ( !resolver || !resolver( source, error ) )
		{
			if ( error.empty() )
			{
				error = "AOE requires a valid source resolver.";
			}
			return false;
		}
		if ( source && !HasRegisteredASC( game, *source ) )
		{
			error = "AOE source no longer owns a registered Actor and ASC.";
			return false;
		}
		return true;
	}
}

bool AOEExecution::ValidatePayload( float radius, std::vector< GameplayEffectDefinition const* > const& effects, GameplayTag const& cueTag, bool requireCue, std::string& error )
{
	error.clear();
	if ( !std::isfinite( radius ) || radius <= 0.f || effects.empty() )
	{
		error = "AOE requires a finite positive radius and at least one hit effect.";
		return false;
	}
	for ( std::size_t index = 0; index < effects.size(); ++index )
	{
		if ( !IsLoadedEffect( effects [ index ] ) )
		{
			error = "AOE.OnHit.ApplyEffect[" + std::to_string( index + 1 ) + "] references an effect that is no longer loaded.";
			return false;
		}
	}
	return ValidateCueTag( cueTag, requireCue, error );
}

bool AOEExecution::ValidateResources( float radius, std::vector< GameplayEffectDefinition const* > const& effects, GameplayTag const& cueTag, bool requireCue, std::string& error )
{
	return ValidatePayload( radius, effects, cueTag, requireCue, error ) && ValidateCueResources( cueTag, error );
}

std::vector< ActorHandle > AOEExecution::SnapshotTargets( Game& game, Character const& source, Vec3 const& center, float radius )
{
	std::vector< ActorHandle > targets;
	if ( !HasRegisteredASC( game, source ) || !IsFinite( center ) || !std::isfinite( radius ) || radius <= 0.f )
	{
		return targets;
	}
	double const radiusSquared = static_cast< double >( radius ) * radius;
	targets.reserve( game.m_actors.size() );
	for ( Actor* actor : game.m_actors )
	{
		Character* target = actor ? ResolveLivingEnemy( game, source, actor->m_handle ) : nullptr;
		if ( !target || !IsFinite( target->m_position ) )
		{
			continue;
		}
		double const offsetX = static_cast< double >( target->m_position.x ) - center.x;
		double const offsetY = static_cast< double >( target->m_position.y ) - center.y;
		if ( offsetX * offsetX + offsetY * offsetY <= radiusSquared )
		{
			targets.push_back( target->m_handle );
		}
	}
	return targets;
}

bool AOEExecution::Execute( Game& game, Vec3 const& center, float radius, std::vector< GameplayEffectDefinition const* > const& effects, GameplayTag const& cueTag, std::vector< ActorHandle > const& targets, AOESourceResolver const& resolveSource, ActorHandle const& effectCauser, std::string& error, KnockbackSettings const& knockback )
{
	error.clear();
	KnockbackSettings const settings = knockback;
	if ( !IsFinite( center ) )
	{
		error = "AOE center must contain finite coordinates.";
		return false;
	}
	Character* source = nullptr;
	if ( !ResolveSource( game, resolveSource, source, error ) )
	{
		return false;
	}
	if ( !source )
	{
		return true;
	}
	if ( !ValidateResources( radius, effects, cueTag, false, error ) || !GameHitResponse::ValidateKnockbackSettings( settings, error ) )
	{
		return false;
	}
	if ( cueTag.IsValid() )
	{
		GameplayCueParameters parameters;
		parameters.m_instigator = source;
		parameters.m_effectCauser = game.GetActorByHandle( effectCauser );
		parameters.m_location = center;
		parameters.m_magnitude = radius;
		source->GetAbilitySystemComponent()->ExecuteGameplayCue( cueTag, parameters );
		if ( !ResolveSource( game, resolveSource, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
	}
	for ( ActorHandle const& handle : targets )
	{
		for ( std::size_t index = 0; index < effects.size(); ++index )
		{
			if ( !ResolveSource( game, resolveSource, source, error ) )
			{
				return false;
			}
			if ( !source )
			{
				return true;
			}
			Character* target = ResolveLivingEnemy( game, *source, handle );
			if ( !target )
			{
				break;
			}
			GameplayEffectDefinition const* effectDefinition = effects [ index ];
			if ( !IsLoadedEffect( effectDefinition ) )
			{
				error = "AOE.OnHit.ApplyEffect[" + std::to_string( index + 1 ) + "] references an effect removed during execution.";
				return false;
			}
			GameplayEffect effect( *effectDefinition );
			source->GetAbilitySystemComponent()->ApplyGameplayEffectToTarget( effect, target->GetAbilitySystemComponent() );
			if ( !ResolveSource( game, resolveSource, source, error ) )
			{
				return false;
			}
			if ( !source )
			{
				return true;
			}
		}
		if ( settings.m_distance <= 0.f )
		{
			continue;
		}
		GameHitResponseContext response { game };
		response.m_source = source->m_handle;
		response.m_target = handle;
		response.m_origin = center;
		response.m_direction = source->m_orientation.GetForwardDir_IFwd_JLeft_KUp();
		GameHitResponse::TryApplyKnockback( response, settings );
		if ( !ResolveSource( game, resolveSource, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
	}
	return true;
}
