#include "Game/ChargeAbilityBehavior.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/AbilityWarning.hpp"
#include "Game/Character.hpp"
#include "Game/CombatGeometry.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Game.hpp"
#include "Game/GameHitResponse.hpp"
#include "Game/GameTargeting.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/GameFramework/CylinderComponent.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

namespace
{
	constexpr AbilityTriggerSlot startSlot { "start", "Start", AbilityTriggerMode::AnimationEvent, "Activate", 0.f };
	constexpr AbilityTriggerSlot warningSlot { "warning", "Warning", AbilityTriggerMode::AnimationTime, "Activate", 0.f };
	constexpr std::uint32_t warningToken = 0;
	constexpr std::uint32_t startToken = 1;
	constexpr std::uint32_t stopToken = 2;

	AbilityBehaviorField MakeChargeField( char const* id, char const* label, char const* group, AbilityBehaviorFieldType type, AbilityBehaviorValue value )
	{
		AbilityBehaviorField field;
		field.m_id = field.m_xmlAttribute = id;
		field.m_label = label;
		field.m_group = group;
		field.m_type = type;
		field.m_required = false;
		field.m_defaultValue = std::move( value );
		return field;
	}

	AbilityBehaviorField MakeChargeNumber( char const* id, char const* label, char const* group, char const* unit, float value, double minimum )
	{
		auto field = MakeChargeField( id, label, group, AbilityBehaviorFieldType::Float, value );
		field.m_unit = unit;
		field.m_minValue = minimum;
		return field;
	}

	std::vector< AbilityBehaviorField > BuildFields()
	{
		std::vector< AbilityBehaviorField > fields;
		AbilityTriggers::AppendFields( fields, startSlot );
		fields.push_back( MakeChargeNumber( "range", "Range", "Movement", "m", 15.f, 0.0 ) );
		auto duration = MakeChargeNumber( "duration", "Duration", "Movement", "animation s", 0.53f, std::numeric_limits< float >::denorm_min() );
		duration.m_maxValue = AbilityTriggers::MAX_EXECUTION_SECONDS;
		fields.push_back( std::move( duration ) );
		auto profile = MakeChargeField( "motionProfile", "Motion profile", "Movement", AbilityBehaviorFieldType::Text, std::string( "EaseOut" ) );
		profile.m_choices = { "EaseOut", "Linear" };
		fields.push_back( std::move( profile ) );

		fields.push_back( MakeChargeField( "warningEnabled", "Show warning", "Warning", AbilityBehaviorFieldType::Bool, false ) );
		AbilityTriggers::AppendFields( fields, warningSlot );
		fields.push_back( MakeChargeNumber( "warningWidth", "Minimum warning width", "Warning", "m", 1.3f, std::numeric_limits< float >::denorm_min() ) );

		fields.push_back( MakeChargeNumber( "contactRadius", "Contact radius", "Contact", "m", 0.f, 0.0 ) );
		AbilityBehaviorField effect;
		effect.m_id = effect.m_xmlAttribute = "effectId";
		effect.m_label = "Hit effect";
		effect.m_type = AbilityBehaviorFieldType::Text;
		effect.m_choiceSource = AbilityBehaviorChoices::Effects;
		AbilityBehaviorField onHit;
		onHit.m_id = "onHit";
		onHit.m_label = "Hit effects";
		onHit.m_group = "Contact";
		onHit.m_type = AbilityBehaviorFieldType::Collection;
		onHit.m_required = false;
		onHit.m_xmlElementPath = { "OnHit" };
		onHit.m_entryElement = "ApplyEffect";
		onHit.m_entryLabelFieldId = "effectId";
		onHit.m_children.push_back( std::move( effect ) );
		fields.push_back( std::move( onHit ) );
		GameHitResponse::AppendKnockbackFields( fields );
		return fields;
	}

	bool ReadChargeNumber( tinyxml2::XMLElement const& element, char const* name, float& value, std::string& error )
	{
		char const* text = element.Attribute( name );
		if ( !text )
			return true;
		std::istringstream input( text );
		input.imbue( std::locale::classic() );
		if ( !( input >> value ) || !( input >> std::ws ).eof() || !std::isfinite( value ) )
		{
			error = std::string( "Charge." ) + name + " requires a finite number.";
			return false;
		}
		return true;
	}

	bool HasOnlyChargeElements( tinyxml2::XMLElement const& element )
	{
		for ( auto* node = element.FirstChild(); node; node = node->NextSibling() )
		{
			if ( !node->ToElement() && !node->ToComment() && !( node->ToText() && std::string_view( node->Value() ).find_first_not_of( " \r\t\n" ) == std::string_view::npos ) )
				return false;
		}
		return true;
	}

	class ChargeDefinition final : public AbilityBehaviorDefinition
	{
	public:
		AbilityTrigger m_start;
		AbilityTrigger m_warning { warningSlot.m_defaultMode, warningSlot.m_defaultEvent, warningSlot.m_defaultTime };
		float m_range = 15.f;
		float m_duration = 0.53f;
		float m_contactRadius = 0.f;
		float m_warningWidth = 1.3f;
		bool m_linear = false;
		bool m_warningEnabled = false;
		std::vector< std::string > m_effectIds;
		KnockbackSettings m_knockback;

		bool ReplacesMovementCommand() const noexcept override { return true; }
		bool HasContactPayload() const { return !m_effectIds.empty() || m_knockback.m_distance > 0.f; }

		std::optional< AbilityBehaviorApproach > GetApproach() const override
		{
			if ( m_range > 0.f )
				return AbilityBehaviorApproach { m_range, 360.f };
			return std::nullopt;
		}

		bool ReadSettings( tinyxml2::XMLElement const& element, std::string& error )
		{
			if ( !AbilityTriggers::Read( element, startSlot, m_start, error ) || !AbilityTriggers::Read( element, warningSlot, m_warning, error )
				|| !ReadChargeNumber( element, "range", m_range, error ) || !ReadChargeNumber( element, "duration", m_duration, error )
				|| !ReadChargeNumber( element, "contactRadius", m_contactRadius, error ) || !ReadChargeNumber( element, "warningWidth", m_warningWidth, error )
				|| !GameHitResponse::ReadKnockbackSettings( element, m_knockback, error ) )
				return false;

			m_linear = element.Attribute( "motionProfile", "Linear" ) != nullptr;
			m_warningEnabled = element.BoolAttribute( "warningEnabled", false );
			if ( m_warningEnabled && !AbilityTriggers::ValidateKnownOrder( m_warning, m_start, AbilityTriggerOrder::BeforeOrEqual, "Charge warning must begin at or before movement.", error ) )
				return false;

			auto* onHit = element.FirstChildElement();
			if ( !HasOnlyChargeElements( element ) || ( onHit && ( std::string_view( onHit->Name() ) != "OnHit" || onHit->NextSiblingElement()
				|| onHit->FirstAttribute() || !onHit->FirstChildElement() || !HasOnlyChargeElements( *onHit ) ) ) )
			{
				error = "Charge accepts one optional, nonempty OnHit collection.";
				return false;
			}
			for ( auto* entry = onHit ? onHit->FirstChildElement() : nullptr; entry; entry = entry->NextSiblingElement() )
			{
				char const* id = entry->Attribute( "effectId" );
				if ( std::string_view( entry->Name() ) != "ApplyEffect" || !id || std::string_view( id ).find_first_not_of( " \t\r\n" ) == std::string_view::npos
					|| entry->FirstAttribute()->Next() || entry->FirstChildElement() || !HasOnlyChargeElements( *entry ) )
				{
					error = "Charge.OnHit accepts ApplyEffect entries with a single nonempty effectId.";
					return false;
				}
				m_effectIds.emplace_back( id );
			}
			if ( HasContactPayload() && m_contactRadius <= 0.f )
			{
				error = "Charge requires a positive contactRadius for hit effects or knockback.";
				return false;
			}
			return true;
		}

		bool ValidateEffects( std::string& error ) const
		{
			for ( auto const& id : m_effectIds )
			{
				if ( !GameplayEffectDefinition::GetDefinitionByName( id ) )
				{
					error = "Charge.OnHit references an unloaded effect: " + id;
					return false;
				}
			}
			return true;
		}

		bool ValidateResources( std::string& error ) const override
		{
			error.clear();
			return ValidateEffects( error );
		}

		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override
		{
			ChargeDefinition candidate;
			if ( !candidate.ReadSettings( element, error ) || !candidate.ValidateEffects( error ) )
				return false;
			*this = std::move( candidate );
			return true;
		}

		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override
		{
			ChargeDefinition candidate;
			return candidate.ReadSettings( element, error );
		}

		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override
		{
			auto const* row = dynamic_cast< ChargeDefinition const* >( &other );
			return row && row->m_start == m_start && row->m_warning == m_warning && row->m_range == m_range && row->m_duration == m_duration
				&& row->m_linear == m_linear && row->m_contactRadius == m_contactRadius && row->m_effectIds == m_effectIds && row->m_knockback == m_knockback
				&& row->m_warningEnabled == m_warningEnabled && row->m_warningWidth == m_warningWidth;
		}

		void CollectAnimationEvents( std::vector< std::string >& events ) const override
		{
			if ( m_warningEnabled )
				AbilityTriggers::CollectEvents( m_warning, events );
			AbilityTriggers::CollectEvents( m_start, events );
		}

		AbilityBehaviorTimelineDescription DescribeTimeline() const override
		{
			AbilityBehaviorTimelineDescription description;
			if ( m_warningEnabled )
			{
				description.m_markers.push_back( AbilityTriggers::DescribeMarker( warningSlot, m_warning, warningToken ) );
				description.m_spans.push_back( { "Warning", warningToken, startToken } );
			}
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( startSlot, m_start, startToken ) );
			description.m_markers.push_back( { stopToken, "End", "duration", {} } );
			description.m_spans.push_back( { "Movement", startToken, stopToken } );
			return description;
		}

		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& points, std::string& error ) const override
		{
			double start = 0.0;
			double warning = 0.0;
			if ( !AbilityTriggers::ResolveTime( m_start, animation, start, error ) || ( m_warningEnabled && !AbilityTriggers::ResolveTime( m_warning, animation, warning, error ) ) )
				return false;
			if ( warning > start )
			{
				error = "Charge warning resolves after movement starts.";
				return false;
			}
			double const end = static_cast< float >( start + m_duration );
			if ( end <= start || end > AbilityTriggers::MAX_EXECUTION_SECONDS )
			{
				error = "Charge duration must resolve to a later stop within the timeline limit.";
				return false;
			}
			if ( m_warningEnabled )
				points.push_back( { warning, warningToken } );
			points.push_back( { start, startToken } );
			points.push_back( { end, stopToken } );
			return true;
		}
	};

	bool IsFiniteChargePosition( Vec3 const& position )
	{
		return std::isfinite( position.x ) && std::isfinite( position.y ) && std::isfinite( position.z );
	}

	Character* ResolveLivingChargeCharacter( Game& game, ActorHandle handle )
	{
		auto* character = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
		if ( !character || character->m_game != &game || character->IsDead() || character->HasStartedDeath() || !IsFiniteChargePosition( character->m_position ) )
			return nullptr;
		auto* asc = character->GetAbilitySystemComponent();
		if ( !asc || character->GetComponentByClass< AbilitySystemComponent >() != asc || asc->GetOwner() != character || !asc->m_attributeSet )
			return nullptr;
		GameplayTag const dead = GameplayTagManager::Get().RequestTag( "State.Dead" );
		if ( dead.IsValid() && asc->HasTag( dead ) )
			return nullptr;
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f ? character : nullptr;
	}

	bool DoesChargeTouchTarget( Character const& target, Vec3 const& start, Vec3 const& end, float sphereRadius )
	{
		auto const* body = target.GetComponentByClass< CylinderComponent >();
		if ( !body || !IsFiniteChargePosition( body->m_scale ) )
			return false;
		float const radius = body->m_radius * (std::max)( std::fabs( body->m_scale.x ), std::fabs( body->m_scale.y ) );
		float const bottom = target.m_position.z + body->m_start * body->m_scale.z;
		float const top = target.m_position.z + body->m_end * body->m_scale.z;
		if ( !std::isfinite( bottom ) || !std::isfinite( top ) )
			return false;
		return DoesHorizontalSphereSweepOverlapZCylinder( start, end, sphereRadius, target.m_position.GetXY(), radius, (std::min)( bottom, top ), (std::max)( bottom, top ) );
	}

	class ChargeRuntime final : public AbilityBehaviorRuntime
	{
	public:
		explicit ChargeRuntime( std::shared_ptr< ChargeDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) ) {}

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override;
		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override;
		void CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const override;
		void Stop( AbilityBehaviorStopReason ) noexcept override
		{
			m_stopped = true;
			m_warningActive = false;
		}

	private:
		ChargeDefinition const& Settings() const { return static_cast< ChargeDefinition const& >( *GetDefinition() ); }
		Character* CurrentSource( AbilityBehaviorContext const& context ) const;
		bool CaptureDirection( Character const& source, std::string& error );
		bool SweepContact( AbilityBehaviorContext const& context, Character const& source, Vec3 start, Vec3 end, std::string& error );
		bool ApplyContact( AbilityBehaviorContext const& context, ActorHandle handle, Vec3 const& origin, std::string& error );

		ActorHandle m_source = ActorHandle::INVALID;
		AbilitySystemComponent const* m_sourceASC = nullptr;
		std::vector< ActorHandle > m_hitTargets;
		Vec3 m_direction = Vec3::ZERO;
		double m_start = 0.0;
		float m_traveled = 0.f;
		bool m_warningActive = false;
		bool m_started = false;
		bool m_finished = false;
		bool m_stopped = false;
	};

	bool ChargeRuntime::Prepare( AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = ResolveLivingChargeCharacter( context.m_game, context.m_source );
		if ( m_source.IsValid() || m_stopped || !source || !context.m_isCurrentCast || context.m_ability.m_ownerASC != source->GetAbilitySystemComponent() )
		{
			error = "Charge requires a valid source and fresh cast.";
			return false;
		}
		if ( Settings().HasContactPayload() && !source->GetComponentByClass< CylinderComponent >() )
		{
			error = "Charge contact requires a source body cylinder.";
			return false;
		}
		if ( !Settings().ValidateResources( error ) )
			return false;
		m_source = context.m_source;
		m_sourceASC = source->GetAbilitySystemComponent();
		return true;
	}

	Character* ChargeRuntime::CurrentSource( AbilityBehaviorContext const& context ) const
	{
		if ( m_stopped || context.m_source != m_source || !context.m_isCurrentCast || !context.m_isCurrentCast() )
			return nullptr;
		Character* source = ResolveLivingChargeCharacter( context.m_game, m_source );
		return source && source->GetAbilitySystemComponent() == m_sourceASC && context.m_ability.m_ownerASC == m_sourceASC && context.m_ability.m_isActive ? source : nullptr;
	}

	bool ChargeRuntime::CaptureDirection( Character const& source, std::string& error )
	{
		m_direction = source.m_orientation.GetForwardDir_IFwd_JLeft_KUp();
		m_direction.z = 0.f;
		m_direction = m_direction.GetNormalized();
		if ( !IsFiniteChargePosition( m_direction ) || m_direction == Vec3::ZERO )
		{
			error = "Charge requires a finite horizontal direction.";
			return false;
		}
		return true;
	}

	void ChargeRuntime::CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const
	{
		if ( !m_warningActive )
			return;
		Character const* source = CurrentSource( context );
		if ( !source )
			return;

		ChargeDefinition const& row = Settings();
		AbilityWarning warning;
		warning.m_shape = AbilityWarning::Shape::Lane;
		warning.m_position = Vec3( source->m_position.x, source->m_position.y, 0.04f );
		warning.m_direction = m_direction;
		warning.m_length = row.m_range;
		warning.m_width = row.HasContactPayload() ? (std::max)( row.m_warningWidth, 2.f * row.m_contactRadius ) : row.m_warningWidth;
		warnings.push_back( warning );
	}

	bool ChargeRuntime::ApplyContact( AbilityBehaviorContext const& context, ActorHandle handle, Vec3 const& origin, std::string& error )
	{
		ChargeDefinition const& row = Settings();
		for ( auto const& id : row.m_effectIds )
		{
			Character* source = CurrentSource( context );
			if ( !source )
				return true;
			Character* target = ResolveLivingChargeCharacter( context.m_game, handle );
			if ( !target || !GameTargeting::AreEnemies( *source, *target ) )
				return true;
			auto const* effect = GameplayEffectDefinition::GetDefinitionByName( id );
			if ( !effect )
			{
				error = "Charge.OnHit references an unloaded effect: " + id;
				return false;
			}
			source->GetAbilitySystemComponent()->ApplyGameplayEffectToTarget( GameplayEffect( *effect ), target->GetAbilitySystemComponent() );
		}
		if ( row.m_knockback.m_distance > 0.f && CurrentSource( context ) )
		{
			if ( !row.ValidateEffects( error ) )
				return false;
			GameHitResponse::TryApplyKnockback( { context.m_game, m_source, handle, origin, m_direction, true }, row.m_knockback );
		}
		return true;
	}

	bool ChargeRuntime::SweepContact( AbilityBehaviorContext const& context, Character const& source, Vec3 start, Vec3 end, std::string& error )
	{
		if ( !Settings().HasContactPayload() )
			return true;
		auto const* body = source.GetComponentByClass< CylinderComponent >();
		if ( !body )
		{
			error = "Charge lost its source body cylinder.";
			return false;
		}
		double const midHeight = ( static_cast< double >( body->m_start ) + body->m_end ) * 0.5 * body->m_scale.z;
		start.z = end.z = static_cast< float >( start.z + midHeight );
		if ( !std::isfinite( start.z ) )
		{
			error = "Charge requires a finite source body height.";
			return false;
		}
		std::vector< ActorHandle > contacts;
		for ( auto* actor : context.m_game.m_actors )
		{
			auto* target = dynamic_cast< Character* >( actor );
			if ( !target || target == &source || std::find( m_hitTargets.begin(), m_hitTargets.end(), target->m_handle ) != m_hitTargets.end() )
				continue;
			if ( DoesChargeTouchTarget( *target, start, end, Settings().m_contactRadius ) && ResolveLivingChargeCharacter( context.m_game, target->m_handle ) == target && GameTargeting::AreEnemies( source, *target ) )
				contacts.push_back( target->m_handle );
		}
		for ( ActorHandle handle : contacts )
		{
			Character* currentSource = CurrentSource( context );
			if ( !currentSource )
				break;
			Character* currentTarget = ResolveLivingChargeCharacter( context.m_game, handle );
			if ( !currentTarget || !GameTargeting::AreEnemies( *currentSource, *currentTarget ) || std::find( m_hitTargets.begin(), m_hitTargets.end(), handle ) != m_hitTargets.end() )
				continue;
			m_hitTargets.push_back( handle );
			if ( !ApplyContact( context, handle, start, error ) )
				return false;
		}
		return true;
	}

	bool ChargeRuntime::Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = CurrentSource( context );
		if ( !source )
		{
			m_warningActive = false;
			if ( m_stopped || !context.m_isCurrentCast || !context.m_isCurrentCast() || context.m_source != m_source )
				return true;
			error = "Charge source no longer owns this cast.";
			return false;
		}
		if ( signal.m_type == AbilityBehaviorSignalType::Update && !context.m_animationFinished && context.m_animator.m_stateMachine.m_currentStateIndex != context.m_animation.m_stateIndex )
			return true;
		auto const& row = Settings();
		if ( row.m_warningEnabled && !m_warningActive && !m_started && AbilityTriggers::IsExecute( signal, warningToken ) )
		{
			if ( !CaptureDirection( *source, error ) )
				return false;
			m_warningActive = true;
			return true;
		}

		if ( !m_started && AbilityTriggers::IsExecute( signal, startToken ) )
		{
			if ( row.m_warningEnabled && !m_warningActive )
			{
				error = "Charge movement started before its warning.";
				return false;
			}
			m_warningActive = false;
			if ( !row.m_warningEnabled && !CaptureDirection( *source, error ) )
				return false;
			m_start = signal.m_animationSeconds;
			m_started = true;
			return SweepContact( context, *source, source->m_position, source->m_position, error );
		}
		bool const finish = AbilityTriggers::IsExecute( signal, stopToken );
		if ( !m_started || m_finished || ( !finish && signal.m_type != AbilityBehaviorSignalType::Advance && signal.m_type != AbilityBehaviorSignalType::Update ) )
			return true;
		float const fraction = finish ? 1.f : GetClamped( static_cast< float >( ( signal.m_animationSeconds - m_start ) / row.m_duration ), 0.f, 1.f );
		float const distance = row.m_range * ( row.m_linear ? fraction : SmoothStop3( fraction ) );
		m_finished = finish;
		if ( distance <= m_traveled )
			return true;
		Vec3 const start = source->m_position;
		Vec3 const end = start + m_direction * ( distance - m_traveled );
		if ( !IsFiniteChargePosition( end ) )
		{
			error = "Charge movement exceeds the finite position range.";
			return false;
		}
		m_traveled = distance;
		source->m_position = end;
		return start == end || SweepContact( context, *source, start, end, error );
	}
}

bool RegisterChargeAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< ChargeDefinition, ChargeRuntime >( "Charge", "Charge", BuildFields(), error );
}
