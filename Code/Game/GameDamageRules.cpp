#include "Game/GameDamageRules.hpp"

#include "Game/Character.hpp"
#include "Game/Game.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilitySystemUtils.hpp"
#include "Engine/AbilitySystem/AttributeSet.hpp"
#include "Engine/AbilitySystem/GameplayAttribute.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayModifierDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/GameFramework/Actor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <utility>

namespace
{
	constexpr float NEUTRAL_ATTACK_POWER = 100.f;
	constexpr double HALF_DAMAGE_ARMOR = 100.0;
	constexpr std::uint32_t FLOAT_SIGN_BIT = 0x80000000u;

	float GetSourceAttribute( AbilitySystemComponent const* source, GameplayAttribute const& attribute, float fallback )
	{
		if ( !source || !source->m_attributeSet )
		{
			return fallback;
		}

		auto const& attributes = source->m_attributeSet->m_attributes;
		auto const value = attributes.find( attribute );
		return value == attributes.end() ? fallback : value->second.m_currentValue;
	}

	float GetCriticalMultiplier( AbilitySystemComponent const* source, std::minstd_rand& random, bool& isCritical )
	{
		static GameplayAttribute const chanceAttribute( "CriticalChance" );
		float const chance = GetSourceAttribute( source, chanceAttribute, 0.f );
		if ( !std::isfinite( chance ) || chance <= 0.f )
		{
			return 1.f;
		}

		static GameplayAttribute const multiplierAttribute( "CriticalMultiplier" );
		float const multiplier = GetSourceAttribute( source, multiplierAttribute, 1.5f );
		if ( !std::isfinite( multiplier ) )
		{
			return 1.f;
		}

		isCritical = std::bernoulli_distribution( std::clamp( chance, 0.f, 1.f ) )( random );
		return isCritical && multiplier > 1.f ? multiplier : 1.f;
	}

	bool PreExecuteDamage( GameplayEffectExecutionContext const& context, float& newBaseValue, GameplayAttribute const& healthAttribute, GameplayTag damageTag, GameplayTag deadTag, GameplayTag canCritTag, std::minstd_rand& random, bool& pendingCritical )
	{
		pendingCritical = false;
		GameplayEffectDefinition const* definition = context.m_effect.m_definition;

		if ( !definition || !definition->HasEffectTag( damageTag ) || context.m_modifier.m_attribute != healthAttribute )
		{
			return true;
		}

		if ( context.m_modifier.m_operation != GameplayModifierOperation::Add || context.m_modifier.m_magnitude >= 0.f )
		{
			return false;
		}

		if ( !std::isfinite( context.m_modifier.m_magnitude ) || !std::isfinite( context.m_oldBaseValue ) || !std::isfinite( context.m_oldCurrentValue ) )
		{
			return false;
		}

		Actor const* owner = context.m_targetASC.GetOwner();

		if ( ( owner && owner->m_isDead ) || context.m_targetASC.HasTag( deadTag ) || context.m_oldCurrentValue <= 0.f )
		{
			return false;
		}

		bool isCritical = false;
		if ( definition->m_durationPolicy == GameplayEffectDurationPolicy::Instant )
		{
			static GameplayAttribute const attackPowerAttribute( "AttackPower" );
			static GameplayAttribute const armorAttribute( "Armor" );
			float const attackPower = GetSourceAttribute( context.m_effect.m_sourceASC, attackPowerAttribute, NEUTRAL_ATTACK_POWER );
			float const armor = context.m_targetASC.GetNumericAttribute( armorAttribute );
			if ( !std::isfinite( attackPower ) || attackPower <= 0.f || !std::isfinite( armor ) )
			{
				return false;
			}

			float const criticalMultiplier = definition->m_periodSeconds <= 0.f && definition->HasEffectTag( canCritTag )
				? GetCriticalMultiplier( context.m_effect.m_sourceASC, random, isCritical ) : 1.f;
			float const effectiveArmor = armor > 0.f ? armor : 0.f;
			if ( attackPower != NEUTRAL_ATTACK_POWER || effectiveArmor > 0.f || criticalMultiplier != 1.f )
			{
				double const baseDamage = -static_cast< double >( context.m_modifier.m_magnitude ) * context.m_stackCount;
				double const attackMultiplier = static_cast< double >( attackPower ) / NEUTRAL_ATTACK_POWER;
				double const armorMultiplier = HALF_DAMAGE_ARMOR / ( HALF_DAMAGE_ARMOR + effectiveArmor );
				double const scaledBaseValue = context.m_oldBaseValue - baseDamage * attackMultiplier * armorMultiplier * criticalMultiplier;
				if ( !std::isfinite( scaledBaseValue ) )
				{
					return false;
				}
				newBaseValue = scaledBaseValue > 0.0 ? static_cast< float >( scaledBaseValue ) : 0.f;
			}
		}

		if ( !std::isfinite( newBaseValue ) )
		{
			return false;
		}

		if ( newBaseValue < 0.f )
		{
			newBaseValue = 0.f;
		}

		pendingCritical = isCritical;
		return true;
	}

	bool ProjectLifeStealHealth( AbilitySystemComponent const& source, GameplayAttribute const& healthAttribute, float& currentHealth, double* healthScale = nullptr )
	{
		for ( GameplayEffect const& effect : source.GetActiveGameplayEffects() )
		{
			if ( !effect.m_definition )
			{
				return false;
			}
			if ( effect.m_definition->m_periodSeconds > 0.f || effect.m_stackCount <= 0 )
			{
				continue;
			}

			for ( GameplayModifierDefinition const* modifier : effect.m_definition->m_modifiers )
			{
				if ( !modifier || modifier->m_attribute != healthAttribute )
				{
					continue;
				}

				float const magnitude = modifier->m_magnitude;
				GameplayModifierOperation const operation = modifier->m_operation;
				bool const scalesHealth = operation == GameplayModifierOperation::Multiply || operation == GameplayModifierOperation::Divide;
				if ( !std::isfinite( magnitude ) || ( operation != GameplayModifierOperation::Add && ( !scalesHealth || magnitude <= 0.f ) ) )
				{
					return false;
				}

				for ( int stackIndex = 0; stackIndex < effect.m_stackCount; ++stackIndex )
				{
					if ( healthScale && scalesHealth )
					{
						*healthScale = operation == GameplayModifierOperation::Multiply ? *healthScale * magnitude : *healthScale / magnitude;
					}
					currentHealth = AbilitySystemUtils::ExecuteModifierOnBaseValue( currentHealth, magnitude, operation );
					if ( !std::isfinite( currentHealth ) )
					{
						return false;
					}
				}
			}
		}
		return !healthScale || ( std::isfinite( *healthScale ) && *healthScale > 0.0 );
	}

	std::uint32_t GetOrderedFloatBits( float value )
	{
		static_assert( std::numeric_limits< float >::is_iec559 && sizeof( float ) == sizeof( std::uint32_t ) );
		std::uint32_t bits = 0;
		std::memcpy( &bits, &value, sizeof( bits ) );
		return ( bits & FLOAT_SIGN_BIT ) ? ~bits : bits ^ FLOAT_SIGN_BIT;
	}

	float GetFloatFromOrderedBits( std::uint32_t orderedBits )
	{
		std::uint32_t const bits = ( orderedBits & FLOAT_SIGN_BIT ) ? orderedBits ^ FLOAT_SIGN_BIT : ~orderedBits;
		float value = 0.f;
		std::memcpy( &value, &bits, sizeof( value ) );
		return value;
	}

	float FindLifeStealHealthBase( AbilitySystemComponent const& source, GameplayAttribute const& healthAttribute, AttributeData const& health, double desiredHealth )
	{
		float const oldBase = health.m_baseValue;
		float healthCap = static_cast< float >( desiredHealth );
		if ( healthCap > desiredHealth )
		{
			healthCap = std::nextafter( healthCap, health.m_currentValue );
		}
		if ( healthCap <= health.m_currentValue )
		{
			return oldBase;
		}
		if ( source.GetActiveGameplayEffects().empty() )
		{
			return oldBase == health.m_currentValue ? healthCap : oldBase;
		}

		double healthScale = 1.0;
		float projectedHealth = oldBase;
		if ( !ProjectLifeStealHealth( source, healthAttribute, projectedHealth, &healthScale ) || projectedHealth != health.m_currentValue )
		{
			return oldBase;
		}

		double const desiredBase = oldBase + ( desiredHealth - health.m_currentValue ) / healthScale;
		if ( !std::isfinite( desiredBase ) )
		{
			return oldBase;
		}

		float const maxBase = ( std::numeric_limits< float >::max )();
		float const candidateBase = static_cast< float >( std::min( desiredBase, static_cast< double >( maxBase ) ) );
		std::uint32_t lowerBits = GetOrderedFloatBits( oldBase ) + 1u;
		std::uint32_t upperBits = GetOrderedFloatBits( maxBase );
		std::uint32_t probeBits = std::max( lowerBits, GetOrderedFloatBits( candidateBase ) );
		float bestBase = oldBase;
		float bestHealth = health.m_currentValue;
		bool firstProbe = true;
		while ( lowerBits <= upperBits )
		{
			float const probeBase = GetFloatFromOrderedBits( probeBits );
			projectedHealth = probeBase;
			if ( ProjectLifeStealHealth( source, healthAttribute, projectedHealth ) && projectedHealth <= healthCap )
			{
				if ( projectedHealth > bestHealth )
				{
					bestBase = probeBase;
					bestHealth = projectedHealth;
				}
				if ( projectedHealth == healthCap )
				{
					break;
				}
				lowerBits = probeBits + 1u;
			}
			else
			{
				upperBits = probeBits - 1u;
			}
			if ( lowerBits > upperBits )
			{
				break;
			}

			bool const firstProbeUndershot = firstProbe && probeBits < lowerBits;
			probeBits = firstProbeUndershot ? lowerBits : lowerBits + ( upperBits - lowerBits ) / 2u;
			firstProbe = false;
		}
		return bestBase;
	}

	void ApplyLifeSteal( GameplayEffectExecutionContext const& context, GameplayAttribute const& healthAttribute, GameplayTag deadTag, float actualDamage )
	{
		AbilitySystemComponent* source = context.m_effect.m_sourceASC;
		if ( !source || source == &context.m_targetASC || !source->m_attributeSet || source->m_attributeSet == context.m_targetASC.m_attributeSet )
		{
			return;
		}

		static GameplayAttribute const lifeStealAttribute( "LifeSteal" );
		float const rate = GetSourceAttribute( source, lifeStealAttribute, 0.f );
		if ( !std::isfinite( rate ) || rate <= 0.f )
		{
			return;
		}

		Actor const* owner = source->GetOwner();
		if ( !owner || owner == context.m_targetASC.GetOwner() || owner->m_isDead || source->HasTag( deadTag ) ||
			owner->GetComponentByClass< AbilitySystemComponent >() != source )
		{
			return;
		}

		Character const* character = dynamic_cast< Character const* >( owner );
		if ( character && ( character->GetAbilitySystemComponent() != source || character->HasStartedDeath() ) )
		{
			return;
		}

		auto const& attributes = source->m_attributeSet->m_attributes;
		auto const healthAttributeIt = attributes.find( healthAttribute );
		if ( healthAttributeIt == attributes.end() )
		{
			return;
		}

		static GameplayAttribute const maxHealthAttribute( "MaxHealth" );
		float const maxHealth = GetSourceAttribute( source, maxHealthAttribute, 0.f );
		AttributeData const& health = healthAttributeIt->second;
		if ( !std::isfinite( health.m_baseValue ) || !std::isfinite( health.m_currentValue ) || !std::isfinite( maxHealth ) ||
			health.m_currentValue <= 0.f || health.m_currentValue >= maxHealth )
		{
			return;
		}

		double const healing = static_cast< double >( actualDamage ) * std::min( rate, 1.f );
		double const desiredHealth = std::min( health.m_currentValue + healing, static_cast< double >( maxHealth ) );
		float const newBase = FindLifeStealHealthBase( *source, healthAttribute, health, desiredHealth );
		if ( newBase > health.m_baseValue )
		{
			source->SetNumericAttributeBase( healthAttribute, newBase );
		}
	}

	ActorHandle FindPeriodicPlayerInstigator( AbilitySystemComponent const* recordedSource, AbilitySystemComponent const& target )
	{
		Character const* victim = dynamic_cast< Character const* >( target.GetOwner() );
		Game const* game = victim ? victim->m_game : nullptr;
		if ( !recordedSource || recordedSource == &target || !game ||
			game->GetActorByHandle( victim->m_handle ) != victim ||
			victim->GetAbilitySystemComponent() != &target || victim->GetComponentByClass< AbilitySystemComponent >() != &target )
		{
			return ActorHandle::INVALID;
		}

		Character const* player = game->m_playerCharacer;
		if ( !player || std::find( game->m_actors.begin(), game->m_actors.end(), player ) == game->m_actors.end() ||
			player->m_game != game || game->GetActorByHandle( player->m_handle ) != player )
		{
			return ActorHandle::INVALID;
		}

		AbilitySystemComponent const* playerASC = player->GetAbilitySystemComponent();
		if ( playerASC != recordedSource || player->GetComponentByClass< AbilitySystemComponent >() != playerASC ||
			playerASC->GetOwner() != player )
		{
			return ActorHandle::INVALID;
		}
		return player->m_handle;
	}

	void PostExecuteDamage( GameplayEffectExecutionContext const& context, GameplayEffectExecutionResult const& result, GameplayAttribute const& healthAttribute, GameplayTag damageTag, GameplayTag deadTag, GameplayTag canLifeStealTag, GameplayTag canTriggerOnHitTag, bool isCritical, GameDamageRules::DamageCallback const& onDamage )
	{
		GameplayEffectDefinition const* definition = context.m_effect.m_definition;

		if ( !definition || !definition->HasEffectTag( damageTag ) || context.m_modifier.m_attribute != healthAttribute )
		{
			return;
		}

		if ( context.m_modifier.m_operation != GameplayModifierOperation::Add || context.m_modifier.m_magnitude >= 0.f )
		{
			return;
		}

		if ( !std::isfinite( context.m_oldCurrentValue ) || !std::isfinite( result.m_newCurrentValue ) )
		{
			return;
		}

		float remainingHealth = result.m_newCurrentValue > 0.f ? result.m_newCurrentValue : 0.f;
		float actualDamage = context.m_oldCurrentValue - remainingHealth;

		if ( !std::isfinite( actualDamage ) || actualDamage <= 0.f )
		{
			return;
		}

		if ( definition->m_durationPolicy == GameplayEffectDurationPolicy::Instant && definition->m_periodSeconds <= 0.f && definition->HasEffectTag( canLifeStealTag ) )
		{
			ApplyLifeSteal( context, healthAttribute, deadTag, actualDamage );
		}

		if ( !onDamage )
		{
			return;
		}

		Actor const* targetActor = context.m_targetASC.GetOwner();

		GameDamageResult damageResult;
		damageResult.m_targetActorHandle = targetActor ? targetActor->m_handle : ActorHandle::INVALID;
		damageResult.m_isPeriodic = definition->m_durationPolicy != GameplayEffectDurationPolicy::Instant && definition->m_periodSeconds > 0.f;
		AbilitySystemComponent const* sourceASC = context.m_effect.m_sourceASC;
		if ( definition->m_durationPolicy == GameplayEffectDurationPolicy::Instant && sourceASC )
		{
			Actor const* instigator = sourceASC->GetOwner();
			if ( instigator && instigator != targetActor )
			{
				damageResult.m_instigatorActorHandle = instigator->m_handle;
			}
			if ( definition->m_periodSeconds <= 0.f && instigator && targetActor &&
				instigator->GetComponentByClass< AbilitySystemComponent >() == sourceASC &&
				targetActor->GetComponentByClass< AbilitySystemComponent >() == &context.m_targetASC )
			{
				Character const* instigatorCharacter = dynamic_cast< Character const* >( instigator );
				Character const* targetCharacter = dynamic_cast< Character const* >( targetActor );
				Game const* game = targetCharacter ? targetCharacter->m_game : nullptr;
				damageResult.m_isDirectHit = ( !instigatorCharacter || instigatorCharacter->GetAbilitySystemComponent() == sourceASC ) &&
					( !targetCharacter || targetCharacter->GetAbilitySystemComponent() == &context.m_targetASC ) &&
					( !game || ( game->GetActorByHandle( instigator->m_handle ) == instigator &&
						game->GetActorByHandle( targetActor->m_handle ) == targetActor ) );
			}
		}
		else if ( damageResult.m_isPeriodic && result.m_newCurrentValue <= 0.f )
		{
			damageResult.m_instigatorActorHandle = FindPeriodicPlayerInstigator( sourceASC, context.m_targetASC );
		}
		damageResult.m_canTriggerOnHitEffects = damageResult.m_isDirectHit && !damageResult.m_isPeriodic && definition->HasEffectTag( canTriggerOnHitTag );
		damageResult.m_effectId = definition->m_id;
		damageResult.m_healthBefore = context.m_oldCurrentValue;
		damageResult.m_healthAfter = result.m_newCurrentValue;
		damageResult.m_actualDamage = actualDamage;
		damageResult.m_isCritical = isCritical;

		onDamage( damageResult );
	}
}

void GameDamageRules::Bind( AbilitySystemComponent& asc, GameplayAttribute const& healthAttribute, DamageCallback onDamage )
{
	GUARANTEE_OR_DIE( healthAttribute.IsValid(), "GameDamageRules requires a valid Health attribute" );

	GameplayTagManager& tags = GameplayTagManager::Get();
	GameplayTag damageTag = tags.RequestTag( "Effect.Damage" );
	GameplayTag deadTag = tags.RequestTag( "State.Dead" );
	GameplayTag canCritTag = tags.RequestTag( "Effect.CanCrit" );
	GameplayTag canLifeStealTag = tags.RequestTag( "Effect.CanLifeSteal" );
	GameplayTag canTriggerOnHitTag = tags.RequestTag( "Effect.CanTriggerOnHit" );

	GUARANTEE_OR_DIE( damageTag.IsValid(), "GameDamageRules requires Effect.Damage to be registered before binding" );
	GUARANTEE_OR_DIE( deadTag.IsValid(), "GameDamageRules requires State.Dead to be registered before binding" );

	auto random = std::make_shared< std::minstd_rand >( std::random_device{}() );
	auto pendingCritical = std::make_shared< bool >( false );
	GameplayEffectPreExecuteCallback preExecute = [ healthAttribute, damageTag, deadTag, canCritTag, random, pendingCritical ] ( GameplayEffectExecutionContext const& context, float& newBaseValue )
		{
			return PreExecuteDamage( context, newBaseValue, healthAttribute, damageTag, deadTag, canCritTag, *random, *pendingCritical );
		};

	GameplayEffectPostExecuteCallback postExecute = [ healthAttribute, damageTag, deadTag, canLifeStealTag, canTriggerOnHitTag, pendingCritical, onDamage = std::move( onDamage ) ] ( GameplayEffectExecutionContext const& context, GameplayEffectExecutionResult const& result )
		{
			bool const isCritical = std::exchange( *pendingCritical, false );
			PostExecuteDamage( context, result, healthAttribute, damageTag, deadTag, canLifeStealTag, canTriggerOnHitTag, isCritical, onDamage );
		};

	asc.SetGameplayEffectExecutionCallbacks( std::move( preExecute ), std::move( postExecute ) );
}
