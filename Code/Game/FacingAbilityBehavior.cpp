#include "Game/FacingAbilityBehavior.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/Character.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Game.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilityTypes.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Math/Vec2.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

namespace
{
	constexpr AbilityTriggerSlot START_SLOT { "start", "Start", AbilityTriggerMode::AnimationTime, "Activate", 0.f };
	constexpr std::uint32_t FACING_START_TOKEN = 0;
	constexpr AbilityTriggerSlot LOCK_SLOT { "lock", "Lock", AbilityTriggerMode::AnimationTime, "AnimEnd", 0.2f };

	constexpr std::uint32_t FACING_LOCK_TOKEN = 1;

	struct FacingSettings
	{
		AbilityTrigger m_start { START_SLOT.m_defaultMode, START_SLOT.m_defaultEvent, START_SLOT.m_defaultTime };
		AbilityTrigger m_lock { LOCK_SLOT.m_defaultMode, LOCK_SLOT.m_defaultEvent, LOCK_SLOT.m_defaultTime };
		float m_turnSpeed = 180.f;
		float m_startToleranceDegrees = 30.f;
	};

	AbilityBehaviorField MakeFacingField( char const* id, char const* label, char const* unit, float defaultValue, double minimum, std::optional< double > maximum = std::nullopt )
	{
		AbilityBehaviorField field;
		field.m_id = id;
		field.m_xmlAttribute = id;
		field.m_label = label;
		field.m_unit = unit;
		field.m_type = AbilityBehaviorFieldType::Float;
		field.m_required = false;
		field.m_defaultValue = defaultValue;
		field.m_minValue = minimum;
		field.m_maxValue = maximum;
		return field;
	}

	std::vector< AbilityBehaviorField > BuildFacingFields()
	{
		FacingSettings const defaults;
		std::vector< AbilityBehaviorField > fields;
		AbilityTriggers::AppendFields( fields, START_SLOT );
		AbilityTriggers::AppendFields( fields, LOCK_SLOT );
		fields.push_back( MakeFacingField( "turnSpeed", "Turn speed", "degrees per animation second", defaults.m_turnSpeed, std::numeric_limits< float >::denorm_min() ) );
		fields.push_back( MakeFacingField( "startToleranceDegrees", "Start facing tolerance", "degrees", defaults.m_startToleranceDegrees, 0.0, 180.0 ) );
		return fields;
	}

	bool ReadOptionalFloat( tinyxml2::XMLElement const& element, char const* name, float& value, std::string& error )
	{
		char const* text = element.Attribute( name );
		if ( !text )
		{
			return true;
		}
		std::istringstream input( text );
		input.imbue( std::locale::classic() );
		if ( !( input >> value ) || !std::isfinite( value ) || !( input >> std::ws ).eof() )
		{
			error = std::string( "Facing." ) + name + " must contain one finite number.";
			return false;
		}
		return true;
	}

	bool ReadFacingSettings( tinyxml2::XMLElement const& element, FacingSettings& settings, std::string& error )
	{
		error.clear();
		if ( !element.Name() || std::string_view( element.Name() ) != "Facing" || element.FirstChildElement() )
		{
			error = "Facing requires a Facing element without child elements.";
			return false;
		}
		FacingSettings candidate;
		if ( !AbilityTriggers::Read( element, START_SLOT, candidate.m_start, error ) || !AbilityTriggers::Read( element, LOCK_SLOT, candidate.m_lock, error ) || !ReadOptionalFloat( element, "turnSpeed", candidate.m_turnSpeed, error ) || !ReadOptionalFloat( element, "startToleranceDegrees", candidate.m_startToleranceDegrees, error ) )
		{
			return false;
		}
		if ( !AbilityTriggers::ValidateKnownOrder( candidate.m_start, candidate.m_lock, AbilityTriggerOrder::BeforeOrEqual, "Facing requires start at or before lock.", error ) )
		{
			return false;
		}
		if ( candidate.m_turnSpeed <= 0.f || candidate.m_startToleranceDegrees < 0.f || candidate.m_startToleranceDegrees > 180.f )
		{
			error = "Facing requires turnSpeed > 0 and startToleranceDegrees in [0, 180].";
			return false;
		}
		settings = candidate;
		return true;
	}

	class FacingBehaviorDefinition final : public AbilityBehaviorDefinition
	{
	public:
		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override
		{
			return ReadFacingSettings( element, m_settings, error );
		}

		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override
		{
			FacingSettings settings;
			return ReadFacingSettings( element, settings, error );
		}

		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override
		{
			auto const* facing = dynamic_cast< FacingBehaviorDefinition const* >( &other );
			return facing && m_settings.m_start == facing->m_settings.m_start && m_settings.m_lock == facing->m_settings.m_lock && m_settings.m_turnSpeed == facing->m_settings.m_turnSpeed && m_settings.m_startToleranceDegrees == facing->m_settings.m_startToleranceDegrees;
		}

		void CollectAnimationEvents( std::vector< std::string >& events ) const override
		{
			AbilityTriggers::CollectEvents( m_settings.m_start, events );
			AbilityTriggers::CollectEvents( m_settings.m_lock, events );
		}

		AbilityBehaviorTimelineDescription DescribeTimeline() const override
		{
			AbilityBehaviorTimelineDescription description;
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( START_SLOT, m_settings.m_start, FACING_START_TOKEN ) );
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( LOCK_SLOT, m_settings.m_lock, FACING_LOCK_TOKEN ) );
			description.m_spans.push_back( { "Turning", FACING_START_TOKEN, FACING_LOCK_TOKEN } );
			return description;
		}

		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const override
		{
			error.clear();
			std::vector< AbilityBehaviorTimedEvent > points;
			double start = 0.0;
			double lock = 0.0;
			if ( !AbilityTriggers::AppendPoint( m_settings.m_start, animation, FACING_START_TOKEN, points, start, error ) || !AbilityTriggers::AppendPoint( m_settings.m_lock, animation, FACING_LOCK_TOKEN, points, lock, error ) )
				return false;
			if ( start > lock )
			{
				error = "Facing requires start at or before lock.";
				return false;
			}
			timedEvents.swap( points );
			return true;
		}

		bool RequiresTarget() const noexcept override
		{
			return true;
		}

		std::optional< float > GetStartFacingToleranceDegrees() const noexcept override
		{
			return m_settings.m_startToleranceDegrees;
		}

		std::string_view GetExclusiveGroup() const noexcept override
		{
			return "Facing";
		}

		FacingSettings m_settings;
	};

	Character* ResolveLivingCharacter( Game& game, ActorHandle handle )
	{
		Character* character = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
		if ( !character || character->m_game != &game || character->IsDead() )
		{
			return nullptr;
		}
		AbilitySystemComponent* asc = character->GetAbilitySystemComponent();
		if ( !asc || asc->GetOwner() != character )
		{
			return nullptr;
		}
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f ? character : nullptr;
	}

	Character* ResolveSource( AbilityBehaviorContext const& context )
	{
		Character* source = ResolveLivingCharacter( context.m_game, context.m_source );
		return source && source->GetAbilitySystemComponent() == context.m_ability.m_ownerASC ? source : nullptr;
	}

	Character* ResolveEnemy( Game& game, Character const& source, ActorHandle handle )
	{
		Character* target = ResolveLivingCharacter( game, handle );
		return target && GameTargeting::AreEnemies( source, *target ) ? target : nullptr;
	}

	class FacingBehaviorRuntime final : public AbilityBehaviorRuntime
	{
	public:
		explicit FacingBehaviorRuntime( std::shared_ptr< FacingBehaviorDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) )
		{
		}

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override
		{
			error.clear();
			if ( m_prepared || m_stopped || !context.m_isCurrentCast )
			{
				error = "Facing requires a new runtime and a cast validity callback.";
				return false;
			}
			Character* source = ResolveSource( context );
			if ( !source || !std::isfinite( source->m_orientation.m_yawDegrees ) || !ResolveEnemy( context.m_game, *source, context.m_target ) )
			{
				error = "Facing requires a living source with finite yaw and a selected living enemy.";
				return false;
			}
			std::vector< AbilityBehaviorTimedEvent > timeline;
			if ( !GetDefinition()->BuildTimeline( context.m_animation, timeline, error ) )
			{
				return false;
			}
			m_source = context.m_source;
			m_target = context.m_target;
			m_prepared = true;
			return true;
		}

		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override
		{
			error.clear();
			if ( m_stopped )
			{
				return true;
			}
			if ( !m_prepared || !context.m_isCurrentCast )
			{
				error = "Facing must be prepared with a cast validity callback before dispatch.";
				return false;
			}
			if ( context.m_source != m_source || !context.m_ability.m_isActive || !context.m_isCurrentCast() )
			{
				return true;
			}
			bool const start = AbilityTriggers::IsPrepare( signal, FACING_START_TOKEN );
			bool const timedLock = AbilityTriggers::IsExecute( signal, FACING_LOCK_TOKEN );
			if ( signal.m_type != AbilityBehaviorSignalType::Advance && signal.m_type != AbilityBehaviorSignalType::Update && !timedLock && !start )
			{
				return true;
			}

			if ( signal.m_type == AbilityBehaviorSignalType::Update && !context.m_animationFinished && context.m_animator.m_stateMachine.m_currentStateIndex != context.m_animation.m_stateIndex )
			{
				return true;
			}
			Character* source = ResolveSource( context );
			if ( !source )
			{
				error = "The Facing source is no longer alive or no longer owns this cast.";
				return false;
			}
			if ( start && !m_started )
			{
				if ( !std::isfinite( source->m_orientation.m_yawDegrees ) )
				{
					error = "Facing requires finite source yaw at its start trigger.";
					return false;
				}
				m_started = true;
				m_yawDegrees = source->m_orientation.m_yawDegrees;
				m_lastAnimationSeconds = signal.m_animationSeconds;
			}
			if ( !m_started )
				return true;
			if ( !m_locked )
			{
				Character* target = context.m_target == m_target ? ResolveEnemy( context.m_game, *source, m_target ) : nullptr;
				if ( !target )
				{
					m_locked = true;
				}
				else
				{
					AdvanceFacing( *source, *target, signal.m_animationSeconds );
				}
			}
			if ( timedLock )
				m_locked = true;
			source->m_orientation.m_yawDegrees = m_yawDegrees;
			return true;
		}

		void Stop( AbilityBehaviorStopReason ) noexcept override
		{
			m_stopped = true;
		}

	private:
		FacingSettings const& GetSettings() const
		{
			return static_cast< FacingBehaviorDefinition const& >( *GetDefinition() ).m_settings;
		}

		void AdvanceFacing( Character const& source, Character const& target, double animationSeconds )
		{
			FacingSettings const& settings = GetSettings();
			if ( !std::isfinite( animationSeconds ) || animationSeconds <= m_lastAnimationSeconds )
			{
				return;
			}
			double const elapsed = animationSeconds - m_lastAnimationSeconds;
			Vec2 const offset( target.m_position.x - source.m_position.x, target.m_position.y - source.m_position.y );
			if ( std::isfinite( offset.x ) && std::isfinite( offset.y ) && ( offset.x != 0.f || offset.y != 0.f ) )
			{
				float const maxTurn = static_cast< float >( ( std::min ) ( 180.0, elapsed * settings.m_turnSpeed ) );
				m_yawDegrees = GetTurnedTowardDegrees( std::fmod( m_yawDegrees, 360.f ), offset.GetOrientationDegrees(), maxTurn );
			}
			m_lastAnimationSeconds = animationSeconds;
		}

		ActorHandle m_source = ActorHandle::INVALID;
		ActorHandle m_target = ActorHandle::INVALID;
		double m_lastAnimationSeconds = 0.0;
		float m_yawDegrees = 0.f;
		bool m_prepared = false;
		bool m_started = false;
		bool m_locked = false;
		bool m_stopped = false;
	};
}

bool RegisterFacingAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< FacingBehaviorDefinition, FacingBehaviorRuntime >( "Facing", "Facing", BuildFacingFields(), error );
}
