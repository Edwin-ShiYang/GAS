#include "Game/GameHitResponse.hpp"

#include "Game/Character.hpp"
#include "Game/Game.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string_view>
#include <utility>

static constexpr char KNOCKBACK_DISTANCE[] = "knockbackDistance";
static constexpr char KNOCKBACK_DURATION[] = "knockbackDuration";
static constexpr char KNOCKBACK_INTERRUPT_ABILITIES[] = "knockbackInterruptAbilities";
static constexpr char KNOCKBACK_TRIGGER_POLICY[] = "knockbackTriggerPolicy";

static bool IsFiniteHitPosition( Vec3 const& position )
{
	return std::isfinite( position.x ) && std::isfinite( position.y ) && std::isfinite( position.z );
}

static bool ReadHitResponseNumber( char const* text, char const* attribute, float& value, std::string& error )
{
	char* end = nullptr;
	errno = 0;
	float const number = std::strtof( text, &end );
	if ( end == text || ( errno == ERANGE && number == 0.f ) || !std::isfinite( number ) || number < 0.f || std::string_view( end ).find_first_not_of( " \t\r\n\v\f" ) != std::string_view::npos )
	{
		error = std::string( attribute ) + " must be a finite nonnegative number in the float range.";
		return false;
	}
	value = number;
	return true;
}

static Character* ResolveHitResponseCharacter( Game& game, ActorHandle const& handle )
{
	Character* character = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
	if ( !character || character->m_game != &game || character->m_handle != handle || character->IsDead() || character->HasStartedDeath() || !IsFiniteHitPosition( character->m_position ) )
	{
		return nullptr;
	}
	AbilitySystemComponent* asc = character->GetAbilitySystemComponent();
	if ( !asc || character->GetComponentByClass< AbilitySystemComponent >() != asc || asc->GetOwner() != character || !asc->m_attributeSet )
	{
		return nullptr;
	}
	GameplayTag const dead = GameplayTagManager::Get().RequestTag( "State.Dead" );
	if ( dead.IsValid() && asc->HasTag( dead ) )
	{
		return nullptr;
	}
	float const health = asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) && health > 0.f ? character : nullptr;
}

static Vec3 NormalizeHitResponseDirection( double x, double y )
{
	double const length = std::hypot( x, y );
	if ( !std::isfinite( length ) || length <= 0.0 )
	{
		return Vec3::ZERO;
	}
	return Vec3( static_cast< float >( x / length ), static_cast< float >( y / length ), 0.f );
}

static Vec3 GetHitResponseDirection( GameHitResponseContext const& context, Character const& source, Character const& target )
{
	Vec3 direction = context.m_directional
		? NormalizeHitResponseDirection( context.m_direction.x, context.m_direction.y )
		: NormalizeHitResponseDirection( static_cast< double >( target.m_position.x ) - context.m_origin.x, static_cast< double >( target.m_position.y ) - context.m_origin.y );
	if ( direction == Vec3::ZERO )
	{
		direction = NormalizeHitResponseDirection( context.m_direction.x, context.m_direction.y );
	}
	if ( direction == Vec3::ZERO )
	{
		Vec3 const forward = source.m_orientation.GetForwardDir_IFwd_JLeft_KUp();
		direction = NormalizeHitResponseDirection( forward.x, forward.y );
	}
	return direction == Vec3::ZERO ? Vec3( 1.f, 0.f, 0.f ) : direction;
}

bool KnockbackSettings::operator==( KnockbackSettings const& other ) const
{
	return m_distance == other.m_distance && m_durationSeconds == other.m_durationSeconds && m_interruptAbilities == other.m_interruptAbilities && m_triggerPolicy == other.m_triggerPolicy;
}

bool GameHitResponse::ReadKnockbackSettings( tinyxml2::XMLElement const& element, KnockbackSettings& settings, std::string& error )
{
	KnockbackSettings candidate;
	char const* distance = element.Attribute( KNOCKBACK_DISTANCE );
	char const* duration = element.Attribute( KNOCKBACK_DURATION );
	if ( ( distance == nullptr ) != ( duration == nullptr ) )
	{
		error = "Knockback requires knockbackDistance and knockbackDuration together.";
		return false;
	}
	if ( distance && ( !ReadHitResponseNumber( distance, KNOCKBACK_DISTANCE, candidate.m_distance, error ) || !ReadHitResponseNumber( duration, KNOCKBACK_DURATION, candidate.m_durationSeconds, error ) ) )
	{
		return false;
	}
	if ( char const* interrupt = element.Attribute( KNOCKBACK_INTERRUPT_ABILITIES ) )
	{
		std::string_view const value( interrupt );
		if ( value != "true" && value != "false" && value != "1" && value != "0" )
		{
			error = "knockbackInterruptAbilities must be exactly true, false, 1 or 0.";
			return false;
		}
		candidate.m_interruptAbilities = value == "true" || value == "1";
	}
	if ( char const* policy = element.Attribute( KNOCKBACK_TRIGGER_POLICY ) )
	{
		std::string_view const value( policy );
		if ( value == "EveryHit" )
		{
			candidate.m_triggerPolicy = KnockbackTriggerPolicy::EveryHit;
		}
		else if ( value != "FirstHit" )
		{
			error = "knockbackTriggerPolicy must be FirstHit or EveryHit.";
			return false;
		}
	}
	if ( !ValidateKnockbackSettings( candidate, error ) )
	{
		return false;
	}
	settings = candidate;
	return true;
}

bool GameHitResponse::ValidateKnockbackSettings( KnockbackSettings const& settings, std::string& error )
{
	error.clear();
	if ( settings.m_triggerPolicy != KnockbackTriggerPolicy::FirstHit && settings.m_triggerPolicy != KnockbackTriggerPolicy::EveryHit )
	{
		error = "Knockback trigger policy must be FirstHit or EveryHit.";
		return false;
	}
	if ( settings.m_distance == 0.f && settings.m_durationSeconds == 0.f )
	{
		return true;
	}
	if ( !std::isfinite( settings.m_distance ) || settings.m_distance <= 0.f || !std::isnormal( settings.m_durationSeconds ) || settings.m_durationSeconds <= 0.f )
	{
		error = "Knockback requires positive finite distance and duration, with a duration of at least the smallest normal float. Set both to zero to disable knockback.";
		return false;
	}
	double const peakSpeed = 2.0 * settings.m_distance / settings.m_durationSeconds;
	if ( !std::isfinite( peakSpeed ) || peakSpeed > ( std::numeric_limits< float >::max )( ) || static_cast< float >( peakSpeed ) <= 0.f )
	{
		error = "Knockback peak speed must be positive and representable as a finite float.";
		return false;
	}
	return true;
}

void GameHitResponse::AppendKnockbackFields( std::vector< AbilityBehaviorField >& fields, std::vector< std::string > const& xmlElementPath, std::string const& idPrefix, std::string const& group )
{
	KnockbackSettings const defaults;
	AbilityBehaviorField distance;
	distance.m_id = idPrefix + KNOCKBACK_DISTANCE;
	distance.m_label = "Knockback distance";
	distance.m_type = AbilityBehaviorFieldType::Float;
	distance.m_xmlElementPath = xmlElementPath;
	distance.m_xmlAttribute = KNOCKBACK_DISTANCE;
	distance.m_required = false;
	distance.m_defaultValue = defaults.m_distance;
	distance.m_minValue = 0.0;
	distance.m_unit = "m";
	distance.m_group = group;
	fields.push_back( std::move( distance ) );

	AbilityBehaviorField duration;
	duration.m_id = idPrefix + KNOCKBACK_DURATION;
	duration.m_label = "Knockback duration";
	duration.m_type = AbilityBehaviorFieldType::Float;
	duration.m_xmlElementPath = xmlElementPath;
	duration.m_xmlAttribute = KNOCKBACK_DURATION;
	duration.m_required = false;
	duration.m_defaultValue = defaults.m_durationSeconds;
	duration.m_minValue = 0.0;
	duration.m_unit = "s";
	duration.m_group = group;
	fields.push_back( std::move( duration ) );

	AbilityBehaviorField interrupt;
	interrupt.m_id = idPrefix + KNOCKBACK_INTERRUPT_ABILITIES;
	interrupt.m_label = "Interrupt abilities";
	interrupt.m_type = AbilityBehaviorFieldType::Bool;
	interrupt.m_xmlElementPath = xmlElementPath;
	interrupt.m_xmlAttribute = KNOCKBACK_INTERRUPT_ABILITIES;
	interrupt.m_required = false;
	interrupt.m_defaultValue = defaults.m_interruptAbilities;
	interrupt.m_group = group;
	fields.push_back( std::move( interrupt ) );

	AbilityBehaviorField policy;
	policy.m_id = idPrefix + KNOCKBACK_TRIGGER_POLICY;
	policy.m_label = "Trigger policy";
	policy.m_type = AbilityBehaviorFieldType::Text;
	policy.m_xmlElementPath = xmlElementPath;
	policy.m_xmlAttribute = KNOCKBACK_TRIGGER_POLICY;
	policy.m_required = false;
	policy.m_defaultValue = std::string( "FirstHit" );
	policy.m_choices = { "FirstHit", "EveryHit" };
	policy.m_group = group;
	fields.push_back( std::move( policy ) );
}

bool GameHitResponse::TryApplyKnockback( GameHitResponseContext const& context, KnockbackSettings const& settings, std::vector< ActorHandle >* respondedTargets )
{
	KnockbackSettings const snapshot = settings;
	std::string error;
	if ( !ValidateKnockbackSettings( snapshot, error ) || snapshot.m_distance <= 0.f || !IsFiniteHitPosition( context.m_origin ) )
	{
		return false;
	}
	if ( snapshot.m_triggerPolicy == KnockbackTriggerPolicy::FirstHit && respondedTargets && std::find( respondedTargets->begin(), respondedTargets->end(), context.m_target ) != respondedTargets->end() )
	{
		return false;
	}
	Character* source = ResolveHitResponseCharacter( context.m_game, context.m_source );
	Character* target = ResolveHitResponseCharacter( context.m_game, context.m_target );
	if ( !source || !target || !GameTargeting::AreEnemies( *source, *target ) )
	{
		return false;
	}
	Vec3 const direction = GetHitResponseDirection( context, *source, *target );
	if ( snapshot.m_triggerPolicy == KnockbackTriggerPolicy::FirstHit && respondedTargets )
	{
		respondedTargets->push_back( context.m_target );
	}
	return target->TryApplyKnockback( direction, snapshot.m_distance, snapshot.m_durationSeconds, snapshot.m_interruptAbilities );
}
