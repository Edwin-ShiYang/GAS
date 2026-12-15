#include "Game/MeleeAbilityBehavior.hpp"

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
#include "Engine/GameFramework/CylinderComponent.hpp"
#include "Engine/Math/EulerAngles.hpp"
#include "Engine/Math/Vec2.hpp"
#include "Engine/Math/Vec3.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr AbilityTriggerSlot START_SLOT { "start", "Start", AbilityTriggerMode::AnimationEvent, "HitStart", 0.6f };
	constexpr std::uint32_t MELEE_START_TOKEN = 0;
	constexpr AbilityTriggerSlot END_SLOT { "end", "End", AbilityTriggerMode::AnimationEvent, "HitEnd", 0.9f };
	constexpr std::uint32_t MELEE_END_TOKEN = 1;
	constexpr AbilityTriggerSlot WARNING_SLOT { "warning", "Warning", AbilityTriggerMode::AnimationTime, "Activate", 0.f };
	constexpr std::uint32_t MELEE_WARNING_TOKEN = 2;
	constexpr bool DEFAULT_WARNING_ENABLED = true;
	constexpr char const* WARNING_ORDER_ERROR = "Melee requires warning at or before start.";

	class MeleeBehaviorDefinition final : public AbilityBehaviorDefinition
	{
	public:
		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override;
		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override;
		bool ValidateResources( std::string& error ) const override;
		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override;
		void CollectAnimationEvents( std::vector< std::string >& events ) const override;
		AbilityBehaviorTimelineDescription DescribeTimeline() const override;
		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const override;
		std::optional< AbilityBehaviorApproach > GetApproach() const override;
		bool ReadTriggers( tinyxml2::XMLElement const& element, std::string& error );
		bool ValidateTriggerOrder( std::string& error ) const;
		bool Validate( std::string& error ) const;

		AbilityTrigger m_start { START_SLOT.m_defaultMode, START_SLOT.m_defaultEvent, START_SLOT.m_defaultTime };
		AbilityTrigger m_end { END_SLOT.m_defaultMode, END_SLOT.m_defaultEvent, END_SLOT.m_defaultTime };
		AbilityTrigger m_warning { WARNING_SLOT.m_defaultMode, WARNING_SLOT.m_defaultEvent, WARNING_SLOT.m_defaultTime };
		bool m_warningEnabled = DEFAULT_WARNING_ENABLED;
		float m_range = 0.f;
		float m_angleDegrees = 0.f;
		std::vector< GameplayEffectDefinition const* > m_onHitEffects;
		KnockbackSettings m_knockback;
	};

	class MeleeBehaviorRuntime final : public AbilityBehaviorRuntime
	{
	public:
		explicit MeleeBehaviorRuntime( std::shared_ptr< MeleeBehaviorDefinition const > definition );
		~MeleeBehaviorRuntime() override;

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override;
		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override;
		void Stop( AbilityBehaviorStopReason reason ) noexcept override;
		void CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const override;
		bool IsRecoveryReady() const noexcept override;

	private:
		MeleeBehaviorDefinition const& GetMeleeDefinition() const;
		bool IsCurrentCast( AbilityBehaviorContext const& context ) const;
		bool ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error ) const;
		bool ProcessHits( AbilityBehaviorContext const& context, std::string& error );
		bool ApplyHit( AbilityBehaviorContext const& context, GameHitResponseContext const& hitResponse, std::string& error );
		bool HasHit( ActorHandle const& targetHandle ) const;

		ActorHandle m_source = ActorHandle::INVALID;
		bool m_prepared = false;
		bool m_warningActive = false;
		bool m_started = false;
		bool m_active = false;
		bool m_stopped = false;
		bool m_processingHits = false;
		std::vector< ActorHandle > m_hitTargets;
	};

	class MeleeUpdateScope
	{
	public:

		explicit MeleeUpdateScope( bool& processing ) : m_processing( processing )
		{
			m_processing = true;
		}

		~MeleeUpdateScope()
		{
			m_processing = false;
		}

		MeleeUpdateScope( MeleeUpdateScope const& ) = delete;
		MeleeUpdateScope& operator=( MeleeUpdateScope const& ) = delete;

	private:
		bool& m_processing;
	};

	Character* ResolveLivingSource( AbilityBehaviorContext const& context )
	{
		AbilitySystemComponent* asc = context.m_ability.m_ownerASC;
		Character* source = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_source ) );
		if ( !source || source->m_game != &context.m_game || source->m_handle != context.m_source || !asc || asc->GetOwner() != source || source->GetAbilitySystemComponent() != asc || source->IsDead() || asc->GetNumericAttribute( GameAttributes::Health ) <= 0.f )
		{
			return nullptr;
		}
		return source;
	}

	Character* ResolveLivingEnemy( Game& game, Character const& source, ActorHandle const& handle )
	{
		Character* target = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
		AbilitySystemComponent* asc = target ? target->GetAbilitySystemComponent() : nullptr;
		if ( !target || !asc || target->IsDead() || asc->GetNumericAttribute( GameAttributes::Health ) <= 0.f || !GameTargeting::AreEnemies( source, *target ) )
		{
			return nullptr;
		}
		return target;
	}

	bool ReadHitEffects( tinyxml2::XMLElement const& element, std::vector< GameplayEffectDefinition const* >& effects, std::string& error )
	{
		tinyxml2::XMLElement const* onHit = element.FirstChildElement();
		if ( !onHit || std::string( onHit->Name() ) != "OnHit" || onHit->NextSiblingElement() )
		{
			error = "Melee requires exactly one OnHit child.";
			return false;
		}
		for ( tinyxml2::XMLElement const* entry = onHit->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			if ( std::string( entry->Name() ) != "ApplyEffect" || entry->FirstChildElement() )
			{
				error = "Melee.OnHit supports ApplyEffect entries without child elements only.";
				return false;
			}
			char const* id = entry->Attribute( "effectId" );
			if ( !id || !id [ 0 ] )
			{
				error = "Melee.OnHit.ApplyEffect requires a non-empty effectId.";
				return false;
			}
			GameplayEffectDefinition const* effect = GameplayEffectDefinition::GetDefinitionByName( id );
			if ( !effect )
			{
				error = std::string( "Unknown Melee effect: " ) + id;
				return false;
			}
			effects.push_back( effect );
		}
		if ( effects.empty() )
		{
			error = "Melee.OnHit requires at least one ApplyEffect entry.";
			return false;
		}
		return true;
	}

	std::vector< AbilityBehaviorField > BuildMeleeFields()
	{
		std::vector< AbilityBehaviorField > fields;
		fields.reserve( 17 );

		AbilityBehaviorField warningEnabled;
		warningEnabled.m_id = "warningEnabled";
		warningEnabled.m_label = "Show warning";
		warningEnabled.m_group = WARNING_SLOT.m_label;
		warningEnabled.m_type = AbilityBehaviorFieldType::Bool;
		warningEnabled.m_xmlAttribute = "warningEnabled";
		warningEnabled.m_required = false;
		warningEnabled.m_defaultValue = DEFAULT_WARNING_ENABLED;
		fields.push_back( std::move( warningEnabled ) );
		AbilityTriggers::AppendFields( fields, WARNING_SLOT );
		AbilityTriggers::AppendFields( fields, START_SLOT );

		AbilityTriggers::AppendFields( fields, END_SLOT );

		AbilityBehaviorField range;
		range.m_id = "range";
		range.m_label = "Melee range";
		range.m_type = AbilityBehaviorFieldType::Float;
		range.m_xmlAttribute = "range";
		range.m_defaultValue = 3.f;
		range.m_minValue = static_cast< double >( std::numeric_limits< float >::denorm_min() );
		fields.push_back( std::move( range ) );

		AbilityBehaviorField angle;
		angle.m_id = "angleDegrees";
		angle.m_label = "Sector angle";
		angle.m_type = AbilityBehaviorFieldType::Float;
		angle.m_xmlAttribute = "angleDegrees";
		angle.m_defaultValue = 60.f;
		angle.m_minValue = static_cast< double >( std::numeric_limits< float >::denorm_min() );
		angle.m_maxValue = 360.0;
		angle.m_unit = "deg";
		fields.push_back( std::move( angle ) );

		AbilityBehaviorField effect;
		effect.m_id = "effectId";
		effect.m_label = "Hit effect";
		effect.m_type = AbilityBehaviorFieldType::Text;
		effect.m_xmlAttribute = "effectId";
		effect.m_choiceSource = AbilityBehaviorChoices::Effects;

		AbilityBehaviorField onHit;
		onHit.m_id = "onHit";
		onHit.m_label = "Hit effects";
		onHit.m_entryLabelFieldId = "effectId";
		onHit.m_type = AbilityBehaviorFieldType::Collection;
		onHit.m_xmlElementPath = { "OnHit" };
		onHit.m_entryElement = "ApplyEffect";
		onHit.m_minEntries = 1;
		onHit.m_children.push_back( std::move( effect ) );
		fields.push_back( std::move( onHit ) );
		GameHitResponse::AppendKnockbackFields( fields );
		return fields;
	}

	bool MeleeBehaviorDefinition::ReadTriggers( tinyxml2::XMLElement const& element, std::string& error )
	{
		if ( char const* authoredEnabled = element.Attribute( "warningEnabled" ) )
		{
			std::string_view const value( authoredEnabled );
			if ( value != "true" && value != "false" && value != "1" && value != "0" )
			{
				error = "warningEnabled must be exactly true, false, 1 or 0.";
				return false;
			}
			m_warningEnabled = value == "true" || value == "1";
		}
		if ( !AbilityTriggers::Read( element, START_SLOT, m_start, error ) || !AbilityTriggers::Read( element, END_SLOT, m_end, error ) )
		{
			return false;
		}
		bool const warningRead = AbilityTriggers::Read( element, WARNING_SLOT, m_warning, error );
		if ( !m_warningEnabled )
		{
			error.clear();
		}
		return warningRead || !m_warningEnabled;
	}

	bool MeleeBehaviorDefinition::ValidateTriggerOrder( std::string& error ) const
	{
		return AbilityTriggers::ValidateKnownOrder( m_start, m_end, AbilityTriggerOrder::Before, "Melee requires start before end.", error )
			&& ( !m_warningEnabled || AbilityTriggers::ValidateKnownOrder( m_warning, m_start, AbilityTriggerOrder::BeforeOrEqual, WARNING_ORDER_ERROR, error ) );
	}

	bool MeleeBehaviorDefinition::ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
	{
		error.clear();
		if ( !element.Name() || std::string( element.Name() ) != "Melee" )
		{
			error = "Melee behavior requires a Melee XML element.";
			return false;
		}
		MeleeBehaviorDefinition candidate;
		if ( !candidate.ReadTriggers( element, error ) || !candidate.ValidateTriggerOrder( error ) )
		{
			return false;
		}
		float range = 0.f;
		float angle = 0.f;
		if ( element.QueryFloatAttribute( "range", &range ) != tinyxml2::XML_SUCCESS || element.QueryFloatAttribute( "angleDegrees", &angle ) != tinyxml2::XML_SUCCESS || !std::isfinite( range ) || range <= 0.f || !std::isfinite( angle ) || angle <= 0.f || angle > 360.f )
		{
			error = "Melee requires positive finite range and an angle in (0, 360].";
			return false;
		}
		tinyxml2::XMLElement const* onHit = element.FirstChildElement();
		if ( !onHit || std::string( onHit->Name() ) != "OnHit" || onHit->NextSiblingElement() || !onHit->FirstChildElement() )
		{
			error = "Melee requires exactly one non-empty OnHit child.";
			return false;
		}
		for ( tinyxml2::XMLElement const* entry = onHit->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			char const* effectId = entry->Attribute( "effectId" );
			if ( std::string( entry->Name() ) != "ApplyEffect" || entry->FirstChildElement() || !effectId || !effectId [ 0 ] )
			{
				error = "Melee.OnHit requires ApplyEffect entries with a non-empty effectId and no child elements.";
				return false;
			}
		}
		KnockbackSettings knockback;
		return GameHitResponse::ReadKnockbackSettings( element, knockback, error );
	}

	bool MeleeBehaviorDefinition::ValidateResources( std::string& error ) const
	{
		return Validate( error );
	}

	bool MeleeBehaviorDefinition::Validate( std::string& error ) const
	{
		if ( !ValidateTriggerOrder( error ) )
		{
			return false;
		}
		if ( !std::isfinite( m_range ) || m_range <= 0.f || !std::isfinite( m_angleDegrees ) || m_angleDegrees <= 0.f || m_angleDegrees > 360.f )
		{
			error = "Melee requires positive finite range and an angle in (0, 360].";
			return false;
		}
		if ( m_onHitEffects.empty() )
		{
			error = "Melee requires at least one loaded hit effect.";
			return false;
		}
		for ( GameplayEffectDefinition const* effect : m_onHitEffects )
		{
			if ( !effect || std::find( GameplayEffectDefinition::s_definitions.begin(), GameplayEffectDefinition::s_definitions.end(), effect ) == GameplayEffectDefinition::s_definitions.end() )
			{
				error = "Melee references an effect that is no longer loaded.";
				return false;
			}
		}
		return GameHitResponse::ValidateKnockbackSettings( m_knockback, error );
	}

	bool MeleeBehaviorDefinition::ReadFromXml( tinyxml2::XMLElement const& element, std::string& error )
	{
		error.clear();
		MeleeBehaviorDefinition candidate;
		if ( !element.Name() || std::string( element.Name() ) != "Melee" )
		{
			error = "Melee behavior requires a Melee XML element.";
			return false;
		}
		if ( !candidate.ReadTriggers( element, error ) )
		{
			return false;
		}
		if ( element.QueryFloatAttribute( "range", &candidate.m_range ) != tinyxml2::XML_SUCCESS || element.QueryFloatAttribute( "angleDegrees", &candidate.m_angleDegrees ) != tinyxml2::XML_SUCCESS )
		{
			error = "Melee requires numeric range and angleDegrees attributes.";
			return false;
		}
		if ( !GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error ) || !ReadHitEffects( element, candidate.m_onHitEffects, error ) || !candidate.Validate( error ) )
		{
			return false;
		}
		m_start = std::move( candidate.m_start );
		m_end = std::move( candidate.m_end );
		m_warning = std::move( candidate.m_warning );
		m_warningEnabled = candidate.m_warningEnabled;
		m_range = candidate.m_range;
		m_angleDegrees = candidate.m_angleDegrees;
		m_onHitEffects = std::move( candidate.m_onHitEffects );
		m_knockback = candidate.m_knockback;
		return true;
	}

	bool MeleeBehaviorDefinition::IsEquivalent( AbilityBehaviorDefinition const& other ) const
	{
		auto const* melee = dynamic_cast< MeleeBehaviorDefinition const* >( &other );
		return melee && m_start == melee->m_start && m_end == melee->m_end && m_range == melee->m_range && m_angleDegrees == melee->m_angleDegrees
			&& m_onHitEffects == melee->m_onHitEffects && m_knockback == melee->m_knockback && m_warningEnabled == melee->m_warningEnabled && m_warning == melee->m_warning;
	}

	void MeleeBehaviorDefinition::CollectAnimationEvents( std::vector< std::string >& events ) const
	{
		if ( m_warningEnabled )
			AbilityTriggers::CollectEvents( m_warning, events );
		AbilityTriggers::CollectEvents( m_start, events );
		AbilityTriggers::CollectEvents( m_end, events );
	}

	AbilityBehaviorTimelineDescription MeleeBehaviorDefinition::DescribeTimeline() const
	{
		AbilityBehaviorTimelineDescription description;
		if ( m_warningEnabled )
		{
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( WARNING_SLOT, m_warning, MELEE_WARNING_TOKEN ) );
			description.m_spans.push_back( { "Warning", MELEE_WARNING_TOKEN, MELEE_START_TOKEN } );
		}
		description.m_markers.push_back( AbilityTriggers::DescribeMarker( START_SLOT, m_start, MELEE_START_TOKEN ) );
		description.m_markers.push_back( AbilityTriggers::DescribeMarker( END_SLOT, m_end, MELEE_END_TOKEN ) );
		description.m_spans.push_back( { "Hit window", MELEE_START_TOKEN, MELEE_END_TOKEN } );
		return description;
	}

	bool MeleeBehaviorDefinition::BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const
	{
		if ( !Validate( error ) )
		{
			return false;
		}
		std::vector< AbilityBehaviorTimedEvent > points;
		double start = 0.0;
		double end = 0.0;
		if ( !AbilityTriggers::AppendPoint( m_start, animation, MELEE_START_TOKEN, points, start, error ) || !AbilityTriggers::AppendPoint( m_end, animation, MELEE_END_TOKEN, points, end, error ) )
		{
			return false;
		}
		if ( start >= end )
		{
			error = "Melee requires start before end.";
			return false;
		}
		if ( m_warningEnabled )
		{
			double warning = 0.0;
			if ( !AbilityTriggers::AppendPoint( m_warning, animation, MELEE_WARNING_TOKEN, points, warning, error ) )
			{
				return false;
			}
			if ( warning > start )
			{
				error = WARNING_ORDER_ERROR;
				return false;
			}
		}
		timedEvents.swap( points );
		return true;
	}

	std::optional< AbilityBehaviorApproach > MeleeBehaviorDefinition::GetApproach() const
	{
		return AbilityBehaviorApproach { m_range, m_angleDegrees };
	}

	MeleeBehaviorRuntime::MeleeBehaviorRuntime( std::shared_ptr< MeleeBehaviorDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) )
	{
	}

	MeleeBehaviorRuntime::~MeleeBehaviorRuntime()
	{
		Stop( AbilityBehaviorStopReason::SourceDestroyed );
	}

	MeleeBehaviorDefinition const& MeleeBehaviorRuntime::GetMeleeDefinition() const
	{
		return static_cast< MeleeBehaviorDefinition const& >( *GetDefinition() );
	}

	bool MeleeBehaviorRuntime::Prepare( AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_prepared || m_stopped )
		{
			error = "Each Melee runtime can prepare only one cast.";
			return false;
		}
		if ( !context.m_isCurrentCast || !ResolveLivingSource( context ) )
		{
			error = "Melee requires a living source and a cast validity callback.";
			return false;
		}
		std::vector< AbilityBehaviorTimedEvent > timeline;
		if ( !GetMeleeDefinition().BuildTimeline( context.m_animation, timeline, error ) )
		{
			return false;
		}
		m_hitTargets.reserve( context.m_game.m_actors.size() );
		m_source = context.m_source;
		m_prepared = true;
		return true;
	}

	bool MeleeBehaviorRuntime::IsCurrentCast( AbilityBehaviorContext const& context ) const
	{
		return m_prepared && !m_stopped && context.m_source == m_source && context.m_ability.m_isActive && context.m_isCurrentCast && context.m_isCurrentCast();
	}

	bool MeleeBehaviorRuntime::ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error ) const
	{
		source = nullptr;
		if ( !IsCurrentCast( context ) )
		{
			return true;
		}
		source = ResolveLivingSource( context );
		if ( !source )
		{
			error = "The Melee source is no longer alive or no longer owns this cast.";
			return false;
		}
		return true;
	}

	bool MeleeBehaviorRuntime::Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_stopped )
		{
			return true;
		}
		if ( !m_prepared || !context.m_isCurrentCast )
		{
			error = "Melee must be prepared with a cast validity callback before dispatch.";
			return false;
		}
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
		if ( AbilityTriggers::IsPrepare( signal, MELEE_START_TOKEN ) && !m_started )
		{
			m_warningActive = false;
			m_started = true;
			m_active = true;
		}
		if ( !m_started && AbilityTriggers::IsExecute( signal, MELEE_WARNING_TOKEN ) && GetMeleeDefinition().m_warningEnabled )
			m_warningActive = true;
		if ( AbilityTriggers::IsPrepare( signal, MELEE_END_TOKEN ) )
			m_active = false;
		if ( AbilityTriggers::IsExecute( signal, MELEE_START_TOKEN ) || signal.m_type == AbilityBehaviorSignalType::Update )
			return ProcessHits( context, error );
		return true;
	}

	bool MeleeBehaviorRuntime::HasHit( ActorHandle const& targetHandle ) const
	{
		return std::find( m_hitTargets.begin(), m_hitTargets.end(), targetHandle ) != m_hitTargets.end();
	}

	bool MeleeBehaviorRuntime::IsRecoveryReady() const noexcept
	{
		return m_started && !m_active;
	}

	bool MeleeBehaviorRuntime::ProcessHits( AbilityBehaviorContext const& context, std::string& error )
	{
		if ( !m_active || m_processingHits )
		{
			return true;
		}
		MeleeUpdateScope updateScope( m_processingHits );
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
		MeleeBehaviorDefinition const& definition = GetMeleeDefinition();
		Vec3 const sourcePosition = source->m_position;
		Vec3 const forward = source->m_orientation.GetForwardDir_IFwd_JLeft_KUp();
		Vec2 const direction( forward.x, forward.y );
		Vec2 const origin( sourcePosition.x, sourcePosition.y );
		std::vector< ActorHandle > targets;
		targets.reserve( context.m_game.m_actors.size() );
		for ( Actor* actor : context.m_game.m_actors )
		{
			Character* target = actor ? ResolveLivingEnemy( context.m_game, *source, actor->m_handle ) : nullptr;
			if ( !target || HasHit( target->m_handle ) )
			{
				continue;
			}
			CylinderComponent const* cylinder = target->GetComponentByClass< CylinderComponent >();
			float targetRadius = 0.f;
			if ( cylinder )
			{
				float const scaleX = std::fabs( cylinder->m_scale.x );
				float const scaleY = std::fabs( cylinder->m_scale.y );
				if ( !std::isfinite( scaleX ) || !std::isfinite( scaleY ) || !std::isfinite( cylinder->m_radius ) || cylinder->m_radius < 0.f )
				{
					continue;
				}
				targetRadius = cylinder->m_radius * ( scaleX > scaleY ? scaleX : scaleY );
			}
			Vec2 const targetCenter( target->m_position.x, target->m_position.y );
			if ( DoesDiscOverlapMeleeSector( targetCenter, targetRadius, origin, direction, definition.m_range, definition.m_angleDegrees ) )
			{
				targets.push_back( target->m_handle );
			}
		}
		for ( ActorHandle const& handle : targets )
		{
			if ( !IsCurrentCast( context ) )
			{
				return true;
			}
			if ( HasHit( handle ) )
			{
				continue;
			}

			m_hitTargets.push_back( handle );
			GameHitResponseContext const hitResponse { context.m_game, m_source, handle, sourcePosition, forward };
			if ( !ApplyHit( context, hitResponse, error ) )
			{
				return false;
			}
		}
		return true;
	}

	bool MeleeBehaviorRuntime::ApplyHit( AbilityBehaviorContext const& context, GameHitResponseContext const& hitResponse, std::string& error )
	{
		Character* source = nullptr;
		MeleeBehaviorDefinition const& definition = GetMeleeDefinition();
		for ( GameplayEffectDefinition const* effectDefinition : definition.m_onHitEffects )
		{
			if ( !ResolveCurrentSource( context, source, error ) )
			{
				return false;
			}
			if ( !source )
			{
				return true;
			}
			Character* target = ResolveLivingEnemy( context.m_game, *source, hitResponse.m_target );
			if ( !target )
			{
				return true;
			}
			GameplayEffect effect( *effectDefinition );
			context.m_ability.m_ownerASC->ApplyGameplayEffectToTarget( effect, target->GetAbilitySystemComponent() );
		}
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
		GameHitResponse::TryApplyKnockback( hitResponse, definition.m_knockback );
		return ResolveCurrentSource( context, source, error );
	}

	void MeleeBehaviorRuntime::Stop( AbilityBehaviorStopReason reason ) noexcept
	{
		( void ) reason;
		m_stopped = true;
		m_warningActive = false;
		m_active = false;
		m_hitTargets.clear();
	}

	void MeleeBehaviorRuntime::CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const
	{
		if ( !m_warningActive || m_started || !IsCurrentCast( context ) )
		{
			return;
		}
		Character const* source = ResolveLivingSource( context );
		if ( !source || source->HasStartedDeath() )
		{
			return;
		}

		MeleeBehaviorDefinition const& definition = GetMeleeDefinition();
		Vec3 const forward = source->m_orientation.GetForwardDir_IFwd_JLeft_KUp();
		AbilityWarning warning;
		warning.m_shape = AbilityWarning::Shape::Sector;
		warning.m_position = Vec3( source->m_position.x, source->m_position.y, 0.04f );
		warning.m_direction = Vec3( forward.x, forward.y, 0.f );
		warning.m_radius = definition.m_range;
		warning.m_angleDegrees = definition.m_angleDegrees;
		warnings.push_back( warning );
	}
}

bool RegisterMeleeAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< MeleeBehaviorDefinition, MeleeBehaviorRuntime >( "Melee", "Melee", BuildMeleeFields(), error );
}
