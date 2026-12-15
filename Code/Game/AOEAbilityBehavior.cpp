#include "Game/AOEAbilityBehavior.hpp"

#include "Game/AOEExecution.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/AbilityWarning.hpp"
#include "Game/Character.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Game.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Math/Vec3.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	constexpr AbilityTriggerSlot WARNING_SLOT { "warning", "Warning", AbilityTriggerMode::AnimationEvent, "Activate", 0.f };
	constexpr std::uint32_t AOE_WARNING_TOKEN = 0;
	constexpr AbilityTriggerSlot EXECUTE_SLOT { "execute", "Execute", AbilityTriggerMode::AnimationTime, "AnimEnd", 0.8f };

	constexpr std::uint32_t AOE_EXECUTE_TOKEN = 1;
	constexpr float MAX_AOE_RADIUS = ( std::numeric_limits< float >::max )( ) * 0.5f;

	enum class AOEBehaviorCenter
	{
		Self,
		Target
	};

	enum class AOEBehaviorCenterTracking
	{
		Locked,
		Follow
	};

	class AOEBehaviorDefinition final : public AbilityBehaviorDefinition
	{
	public:
		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override;
		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override;
		bool ValidateResources( std::string& error ) const override;
		bool RequiresTarget() const noexcept override;
		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override;
		void CollectAnimationEvents( std::vector< std::string >& events ) const override;
		AbilityBehaviorTimelineDescription DescribeTimeline() const override;
		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const override;
		bool Validate( std::string& error ) const;

		AbilityTrigger m_warning { WARNING_SLOT.m_defaultMode, WARNING_SLOT.m_defaultEvent, WARNING_SLOT.m_defaultTime };
		AbilityTrigger m_execute { EXECUTE_SLOT.m_defaultMode, EXECUTE_SLOT.m_defaultEvent, EXECUTE_SLOT.m_defaultTime };
		AOEBehaviorCenter m_centerSource = AOEBehaviorCenter::Self;
		AOEBehaviorCenterTracking m_centerTracking = AOEBehaviorCenterTracking::Locked;
		float m_radius = 0.f;
		KnockbackSettings m_knockback;
		std::vector< GameplayEffectDefinition const* > m_onHitEffects;
		GameplayTag m_cueTag;
	};

	class AOEBehaviorRuntime final : public AbilityBehaviorRuntime
	{
	public:
		explicit AOEBehaviorRuntime( std::shared_ptr< AOEBehaviorDefinition const > definition );

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override;
		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override;
		void Stop( AbilityBehaviorStopReason reason ) noexcept override;
		void CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const override;
		std::optional< double > GetPendingWorkTime() const noexcept override;
		bool IsRecoveryReady() const noexcept override { return m_explosionCompleted; }

	private:
		AOEBehaviorDefinition const& GetAOEDefinition() const;
		bool IsCurrentCast( AbilityBehaviorContext const& context ) const;
		bool ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error ) const;
		bool ResolveCenter( Game& game, Character const& source, std::string& error );
		bool StartWarning( AbilityBehaviorContext const& context, std::string& error );
		bool UpdateFollowCenter( AbilityBehaviorContext const& context, std::string& error );
		bool ExecuteExplosion( AbilityBehaviorContext const& context, std::string& error );

		ActorHandle m_source = ActorHandle::INVALID;
		ActorHandle m_target = ActorHandle::INVALID;
		VFXSystem* m_vfx = nullptr;
		Vec3 m_center = Vec3::ZERO;
		std::optional< double > m_pendingExecuteTime;
		bool m_prepared = false;
		bool m_warned = false;
		bool m_exploded = false;
		bool m_explosionCompleted = false;
		bool m_stopped = false;
	};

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
		return tag.IsValid() && FindTagName( tags.GetRootNode(), tag.m_id, "", name ) && tags.RequestTag( name ) == tag;
	}

	bool ValidateCueTag( GameplayTag const& cueTag, std::string& error )
	{
		std::string name;
		if ( !TryGetRegisteredTagName( cueTag, name ) || name.compare( 0, 12, "GameplayCue." ) != 0 )
		{
			error = "AOE requires a registered GameplayCue.* tag.";
			return false;
		}
		return true;
	}

	bool ValidateSystems( VFXSystem const* expectedVFX, std::string& error )
	{
		if ( !g_engine || !g_engine->m_vfxSystem || !g_engine->m_render || !g_engine->m_particleSystem )
		{
			error = "AOE requires the VFX, renderer and particle systems.";
			return false;
		}
		if ( expectedVFX && g_engine->m_vfxSystem.get() != expectedVFX )
		{
			error = "The AOE cast's VFX system was replaced.";
			return false;
		}
		return true;
	}

	bool ReadRequiredText( tinyxml2::XMLElement const& element, char const* attribute, std::string& value, std::string& error )
	{
		char const* text = element.Attribute( attribute );
		if ( !text || !text [ 0 ] )
		{
			error = std::string( "AOE requires a non-empty '" ) + attribute + "' attribute.";
			return false;
		}
		value = text;
		return true;
	}

	bool ValidateRadius( float radius, std::string& error )
	{
		if ( !std::isfinite( radius ) || radius <= 0.f || radius > MAX_AOE_RADIUS )
		{
			error = "AOE radius must be positive and have a finite warning diameter.";
			return false;
		}
		return true;
	}

	bool ReadRadius( tinyxml2::XMLElement const& element, float& radius, std::string& error )
	{
		if ( element.QueryFloatAttribute( "radius", &radius ) != tinyxml2::XML_SUCCESS )
		{
			error = "AOE radius must be a number.";
			return false;
		}
		return ValidateRadius( radius, error );
	}

	bool ReadCenter( tinyxml2::XMLElement const& element, AOEBehaviorCenter& center, std::string& error )
	{
		char const* text = element.Attribute( "center" );
		if ( !text )
		{
			return true;
		}
		std::string const value = text;
		if ( value == "Self" )
		{
			center = AOEBehaviorCenter::Self;
			return true;
		}
		if ( value == "Target" )
		{
			center = AOEBehaviorCenter::Target;
			return true;
		}
		error = "AOE.center must be Self or Target.";
		return false;
	}

	bool ReadCenterTracking( tinyxml2::XMLElement const& element, AOEBehaviorCenterTracking& tracking, std::string& error )
	{
		char const* text = element.Attribute( "centerTracking" );
		if ( !text )
		{
			return true;
		}
		std::string const value = text;
		if ( value == "Locked" )
		{
			tracking = AOEBehaviorCenterTracking::Locked;
			return true;
		}
		if ( value == "Follow" )
		{
			tracking = AOEBehaviorCenterTracking::Follow;
			return true;
		}
		error = "AOE.centerTracking must be Locked or Follow.";
		return false;
	}

	std::string GetEffectEntryPath( std::size_t index )
	{
		return "AOE.OnHit.ApplyEffect[" + std::to_string( index + 1 ) + "]";
	}

	bool ReadHitEffectIds( tinyxml2::XMLElement const& element, std::vector< std::string >& ids, std::string& error )
	{
		if ( element.Attribute( "effect" ) )
		{
			error = "AOE no longer accepts the root 'effect' attribute. Use OnHit with ApplyEffect effectId entries.";
			return false;
		}
		tinyxml2::XMLElement const* onHit = element.FirstChildElement();
		if ( !onHit || std::string( onHit->Name() ) != "OnHit" || onHit->NextSiblingElement() || !onHit->FirstChildElement() )
		{
			error = "AOE requires exactly one non-empty OnHit child.";
			return false;
		}
		for ( tinyxml2::XMLElement const* entry = onHit->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			char const* id = entry->Attribute( "effectId" );
			if ( std::string( entry->Name() ) != "ApplyEffect" || entry->FirstChildElement() || !id || !id [ 0 ] )
			{
				error = GetEffectEntryPath( ids.size() ) + " must be an ApplyEffect element with a non-empty effectId and no child elements.";
				return false;
			}
			ids.emplace_back( id );
		}
		return true;
	}

	GameplayEffectDefinition const* FindLoadedEffect( std::string const& id )
	{
		for ( GameplayEffectDefinition const* candidate : GameplayEffectDefinition::s_definitions )
		{
			if ( candidate && candidate->m_id == id )
			{
				return candidate;
			}
		}
		return nullptr;
	}

	bool ReadHitEffects( tinyxml2::XMLElement const& element, std::vector< GameplayEffectDefinition const* >& effects, std::string& error )
	{
		std::vector< std::string > ids;
		if ( !ReadHitEffectIds( element, ids, error ) )
		{
			return false;
		}
		effects.reserve( ids.size() );
		for ( std::size_t index = 0; index < ids.size(); ++index )
		{
			GameplayEffectDefinition const* effect = FindLoadedEffect( ids [ index ] );
			if ( !effect )
			{
				error = GetEffectEntryPath( index ) + " references unknown effect '" + ids [ index ] + "'.";
				return false;
			}
			effects.push_back( effect );
		}
		return true;
	}

	bool ReadCue( tinyxml2::XMLElement const& element, GameplayTag& cueTag, std::string& error )
	{
		std::string name;
		if ( !ReadRequiredText( element, "cueTag", name, error ) )
		{
			return false;
		}
		cueTag = GameplayTagManager::Get().RequestTag( name );
		return ValidateCueTag( cueTag, error );
	}

	std::vector< AbilityBehaviorField > BuildAOEFields()
	{
		std::vector< AbilityBehaviorField > fields;
		fields.reserve( 16 );

		AbilityTriggers::AppendFields( fields, WARNING_SLOT );

		AbilityTriggers::AppendFields( fields, EXECUTE_SLOT );

		AbilityBehaviorField center;
		center.m_id = "center";
		center.m_label = "Center";
		center.m_type = AbilityBehaviorFieldType::Text;
		center.m_xmlAttribute = "center";
		center.m_required = false;
		center.m_defaultValue = std::string( "Self" );
		center.m_choices = { "Self", "Target" };
		fields.push_back( std::move( center ) );

		AbilityBehaviorField tracking;
		tracking.m_id = "centerTracking";
		tracking.m_label = "Center tracking";
		tracking.m_type = AbilityBehaviorFieldType::Text;
		tracking.m_xmlAttribute = "centerTracking";
		tracking.m_required = false;
		tracking.m_defaultValue = std::string( "Locked" );
		tracking.m_choices = { "Locked", "Follow" };
		fields.push_back( std::move( tracking ) );

		AbilityBehaviorField radius;
		radius.m_id = "radius";
		radius.m_label = "AOE radius";
		radius.m_type = AbilityBehaviorFieldType::Float;
		radius.m_xmlAttribute = "radius";
		radius.m_defaultValue = 2.5f;
		radius.m_minValue = static_cast< double >( std::numeric_limits< float >::denorm_min() );
		radius.m_maxValue = MAX_AOE_RADIUS;
		fields.push_back( std::move( radius ) );

		AbilityBehaviorField effect;
		effect.m_id = "effectId";
		effect.m_label = "Hit effect";
		effect.m_type = AbilityBehaviorFieldType::Text;
		effect.m_xmlAttribute = "effectId";
		effect.m_choiceSource = AbilityBehaviorChoices::Effects;

		AbilityBehaviorField onHit;
		onHit.m_id = "onHit";
		onHit.m_label = "Area effects";
		onHit.m_entryLabelFieldId = "effectId";
		onHit.m_type = AbilityBehaviorFieldType::Collection;
		onHit.m_xmlElementPath = { "OnHit" };
		onHit.m_entryElement = "ApplyEffect";
		onHit.m_minEntries = 1;
		onHit.m_children.push_back( std::move( effect ) );
		fields.push_back( std::move( onHit ) );

		AbilityBehaviorField cue;
		cue.m_id = "cueTag";
		cue.m_label = "Explosion cue";
		cue.m_type = AbilityBehaviorFieldType::Text;
		cue.m_xmlAttribute = "cueTag";
		cue.m_choiceSource = AbilityBehaviorChoices::GameplayCues;
		fields.push_back( std::move( cue ) );

		GameHitResponse::AppendKnockbackFields( fields );
		return fields;
	}

	bool AOEBehaviorDefinition::ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
	{
		error.clear();
		if ( !element.Name() || std::string( element.Name() ) != "AOE" )
		{
			error = "AOE behavior requires an AOE XML element.";
			return false;
		}
		AOEBehaviorDefinition candidate;
		if ( !AbilityTriggers::Read( element, WARNING_SLOT, candidate.m_warning, error ) || !AbilityTriggers::Read( element, EXECUTE_SLOT, candidate.m_execute, error ) || !ReadCenter( element, candidate.m_centerSource, error ) || !ReadCenterTracking( element, candidate.m_centerTracking, error ) || !ReadRadius( element, candidate.m_radius, error )
			|| !GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error ) )
		{
			return false;
		}
		if ( !AbilityTriggers::ValidateKnownOrder( candidate.m_warning, candidate.m_execute, AbilityTriggerOrder::Before, "AOE requires warning before execute.", error ) )
		{
			return false;
		}
		std::vector< std::string > effectIds;
		std::string cueName;
		if ( !ReadHitEffectIds( element, effectIds, error ) || !ReadRequiredText( element, "cueTag", cueName, error ) )
		{
			return false;
		}
		if ( cueName.compare( 0, 12, "GameplayCue." ) != 0 )
		{
			error = "AOE cueTag must name a GameplayCue.* tag.";
			return false;
		}
		return true;
	}

	bool AOEBehaviorDefinition::ValidateResources( std::string& error ) const
	{
		return Validate( error ) && ValidateSystems( nullptr, error ) && AOEExecution::ValidateResources( m_radius, m_onHitEffects, m_cueTag, true, error );
	}

	bool AOEBehaviorDefinition::RequiresTarget() const noexcept
	{
		return m_centerSource == AOEBehaviorCenter::Target;
	}

	bool AOEBehaviorDefinition::Validate( std::string& error ) const
	{
		if ( !AbilityTriggers::ValidateKnownOrder( m_warning, m_execute, AbilityTriggerOrder::Before, "AOE requires warning before execute.", error ) )
		{
			return false;
		}
		if ( !ValidateRadius( m_radius, error ) )
		{
			return false;
		}
		if ( m_centerSource != AOEBehaviorCenter::Self && m_centerSource != AOEBehaviorCenter::Target )
		{
			error = "AOE center is invalid.";
			return false;
		}
		if ( m_centerTracking != AOEBehaviorCenterTracking::Locked && m_centerTracking != AOEBehaviorCenterTracking::Follow )
		{
			error = "AOE center tracking is invalid.";
			return false;
		}
		return GameHitResponse::ValidateKnockbackSettings( m_knockback, error ) && AOEExecution::ValidatePayload( m_radius, m_onHitEffects, m_cueTag, true, error );
	}

	bool AOEBehaviorDefinition::ReadFromXml( tinyxml2::XMLElement const& element, std::string& error )
	{
		error.clear();
		AOEBehaviorDefinition candidate;
		if ( !element.Name() || std::string( element.Name() ) != "AOE" )
		{
			error = "AOE behavior requires an AOE XML element.";
			return false;
		}
		if ( !AbilityTriggers::Read( element, WARNING_SLOT, candidate.m_warning, error ) || !AbilityTriggers::Read( element, EXECUTE_SLOT, candidate.m_execute, error ) || !ReadCenter( element, candidate.m_centerSource, error ) || !ReadCenterTracking( element, candidate.m_centerTracking, error ) || !ReadRadius( element, candidate.m_radius, error )
			|| !GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error ) )
		{
			return false;
		}
		if ( !ReadHitEffects( element, candidate.m_onHitEffects, error ) || !ReadCue( element, candidate.m_cueTag, error ) || !candidate.Validate( error ) )
		{
			return false;
		}
		m_warning = std::move( candidate.m_warning );
		m_execute = candidate.m_execute;
		m_centerSource = candidate.m_centerSource;
		m_centerTracking = candidate.m_centerTracking;
		m_radius = candidate.m_radius;
		m_knockback = candidate.m_knockback;
		m_onHitEffects = std::move( candidate.m_onHitEffects );
		m_cueTag = candidate.m_cueTag;
		return true;
	}

	bool AOEBehaviorDefinition::IsEquivalent( AbilityBehaviorDefinition const& other ) const
	{
		auto const* aoe = dynamic_cast< AOEBehaviorDefinition const* >( &other );
		return aoe && m_warning == aoe->m_warning && m_execute == aoe->m_execute && m_centerSource == aoe->m_centerSource && m_centerTracking == aoe->m_centerTracking && m_radius == aoe->m_radius && m_knockback == aoe->m_knockback
			&& m_onHitEffects == aoe->m_onHitEffects && m_cueTag == aoe->m_cueTag;
	}

	void AOEBehaviorDefinition::CollectAnimationEvents( std::vector< std::string >& events ) const
	{
		AbilityTriggers::CollectEvents( m_warning, events );
		AbilityTriggers::CollectEvents( m_execute, events );
	}

	AbilityBehaviorTimelineDescription AOEBehaviorDefinition::DescribeTimeline() const
	{
		AbilityBehaviorTimelineDescription description;
		description.m_markers.push_back( AbilityTriggers::DescribeMarker( WARNING_SLOT, m_warning, AOE_WARNING_TOKEN ) );
		description.m_markers.push_back( AbilityTriggers::DescribeMarker( EXECUTE_SLOT, m_execute, AOE_EXECUTE_TOKEN ) );
		description.m_spans.push_back( { "Warning", AOE_WARNING_TOKEN, AOE_EXECUTE_TOKEN } );
		return description;
	}

	bool AOEBehaviorDefinition::BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const
	{
		if ( !Validate( error ) )
		{
			return false;
		}
		std::vector< AbilityBehaviorTimedEvent > points;
		double warning = 0.0;
		double execute = 0.0;
		if ( !AbilityTriggers::AppendPoint( m_warning, animation, AOE_WARNING_TOKEN, points, warning, error ) || !AbilityTriggers::AppendPoint( m_execute, animation, AOE_EXECUTE_TOKEN, points, execute, error ) )
		{
			return false;
		}
		if ( warning >= execute )
		{
			error = "AOE requires warning before execute.";
			return false;
		}
		timedEvents.swap( points );
		return true;
	}

	Character* ResolveLivingSource( AbilityBehaviorContext const& context )
	{
		if ( !context.m_source.IsValid() )
		{
			return nullptr;
		}
		AbilitySystemComponent* asc = context.m_ability.m_ownerASC;
		Character* source = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_source ) );
		if ( !source || source->m_game != &context.m_game || source->m_handle != context.m_source || source->IsDead()
			|| !asc || source->GetAbilitySystemComponent() != asc || source->GetComponentByClass< AbilitySystemComponent >() != asc
			|| asc->GetOwner() != source || !asc->m_attributeSet )
		{
			return nullptr;
		}
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		if ( !std::isfinite( health ) || health <= 0.f )
		{
			return nullptr;
		}
		return source;
	}

	Character* ResolveLivingEnemy( Game& game, Character const& source, ActorHandle const& handle )
	{
		Character* target = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
		AbilitySystemComponent* asc = target ? target->GetAbilitySystemComponent() : nullptr;
		if ( !target || !asc || target->IsDead() || !GameTargeting::AreEnemies( source, *target ) )
		{
			return nullptr;
		}
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		if ( !std::isfinite( health ) || health <= 0.f )
		{
			return nullptr;
		}
		return target;
	}

	AOEBehaviorRuntime::AOEBehaviorRuntime( std::shared_ptr< AOEBehaviorDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) )
	{
	}

	AOEBehaviorDefinition const& AOEBehaviorRuntime::GetAOEDefinition() const
	{
		return static_cast< AOEBehaviorDefinition const& >( *GetDefinition() );
	}

	bool AOEBehaviorRuntime::Prepare( AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_prepared || m_stopped )
		{
			error = "Each AOE runtime can prepare only one cast.";
			return false;
		}
		Character* source = ResolveLivingSource( context );
		if ( !context.m_isCurrentCast || !source )
		{
			error = "AOE requires a living source and a cast validity callback.";
			return false;
		}
		AOEBehaviorDefinition const& definition = GetAOEDefinition();
		std::vector< AbilityBehaviorTimedEvent > timeline;
		if ( !definition.BuildTimeline( context.m_animation, timeline, error ) || !ValidateSystems( nullptr, error ) || !AOEExecution::ValidateResources( definition.m_radius, definition.m_onHitEffects, definition.m_cueTag, true, error ) )
		{
			return false;
		}
		if ( definition.m_centerSource == AOEBehaviorCenter::Target && !ResolveLivingEnemy( context.m_game, *source, context.m_target ) )
		{
			error = "AOE center=Target requires an explicit living enemy before activation.";
			return false;
		}
		m_source = context.m_source;
		m_target = context.m_target;
		m_vfx = g_engine->m_vfxSystem.get();
		m_prepared = true;
		return true;
	}

	bool AOEBehaviorRuntime::IsCurrentCast( AbilityBehaviorContext const& context ) const
	{
		return m_prepared && !m_stopped && context.m_source == m_source && context.m_ability.m_isActive && context.m_isCurrentCast && context.m_isCurrentCast();
	}

	bool AOEBehaviorRuntime::ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error ) const
	{
		source = nullptr;
		if ( !IsCurrentCast( context ) )
		{
			return true;
		}
		source = ResolveLivingSource( context );
		if ( !source )
		{
			error = "The AOE source is no longer alive or no longer owns this cast.";
			return false;
		}
		return true;
	}

	bool AOEBehaviorRuntime::ResolveCenter( Game& game, Character const& source, std::string& error )
	{
		Character const* centerActor = &source;
		if ( GetAOEDefinition().m_centerSource == AOEBehaviorCenter::Target )
		{
			centerActor = ResolveLivingEnemy( game, source, m_target );
			if ( !centerActor )
			{
				error = "AOE center=Target requires the selected enemy to remain alive until the center is sampled.";
				return false;
			}
		}
		Vec3 const position = centerActor->m_position;
		if ( !std::isfinite( position.x ) || !std::isfinite( position.y ) || !std::isfinite( position.z ) )
		{
			error = "AOE center must contain finite coordinates.";
			return false;
		}
		m_center = position;
		return true;
	}

	bool AOEBehaviorRuntime::Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_stopped )
		{
			return true;
		}
		if ( !m_prepared || !context.m_isCurrentCast )
		{
			error = "AOE must be prepared with a cast validity callback before dispatch.";
			return false;
		}
		if ( !IsCurrentCast( context ) )
		{
			return true;
		}
		if ( AbilityTriggers::IsPrepare( signal, AOE_WARNING_TOKEN ) )
		{
			return StartWarning( context, error );
		}
		bool const followsCenter = GetAOEDefinition().m_centerTracking == AOEBehaviorCenterTracking::Follow;
		if ( AbilityTriggers::IsExecute( signal, AOE_EXECUTE_TOKEN ) )
		{
			if ( followsCenter )
			{
				if ( m_warned && !m_exploded && !m_pendingExecuteTime.has_value() )
				{
					m_pendingExecuteTime = signal.m_animationSeconds;
				}
				return true;
			}
			return ExecuteExplosion( context, error );
		}
		if ( followsCenter && signal.m_type == AbilityBehaviorSignalType::AfterMovement )
		{
			return UpdateFollowCenter( context, error );
		}
		return true;
	}

	bool AOEBehaviorRuntime::StartWarning( AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || m_warned || m_exploded )
		{
			return true;
		}
		if ( !ResolveCenter( context.m_game, *source, error ) )
		{
			return false;
		}
		m_warned = true;
		return true;
	}

	bool AOEBehaviorRuntime::UpdateFollowCenter( AbilityBehaviorContext const& context, std::string& error )
	{
		if ( m_exploded )
		{
			return true;
		}
		bool const execute = std::exchange( m_pendingExecuteTime, std::nullopt ).has_value();
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
		if ( !ResolveCenter( context.m_game, *source, error ) )
		{
			return false;
		}
		if ( !m_warned )
		{
			return true;
		}
		return !execute || ExecuteExplosion( context, error );
	}

	bool AOEBehaviorRuntime::ExecuteExplosion( AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || !m_warned || m_exploded )
		{
			return true;
		}
		AOEBehaviorDefinition const& definition = GetAOEDefinition();
		if ( !definition.Validate( error ) || !ValidateSystems( m_vfx, error ) || !AOEExecution::ValidateResources( definition.m_radius, definition.m_onHitEffects, definition.m_cueTag, true, error ) )
		{
			return false;
		}
		m_exploded = true;
		Vec3 const center = m_center;
		std::vector< ActorHandle > const targets = AOEExecution::SnapshotTargets( context.m_game, *source, center, definition.m_radius );
		AOESourceResolver const resolver = [ this, &context ] ( Character*& currentSource, std::string& sourceError )
			{
				return ResolveCurrentSource( context, currentSource, sourceError );
			};
		m_explosionCompleted = AOEExecution::Execute( context.m_game, center, definition.m_radius, definition.m_onHitEffects, definition.m_cueTag, targets, resolver, ActorHandle::INVALID, error, definition.m_knockback );
		return m_explosionCompleted;
	}

	void AOEBehaviorRuntime::Stop( AbilityBehaviorStopReason reason ) noexcept
	{
		( void ) reason;
		m_stopped = true;
		m_pendingExecuteTime.reset();
	}

	void AOEBehaviorRuntime::CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const
	{
		if ( !m_warned || m_exploded || !IsCurrentCast( context ) )
		{
			return;
		}
		Character const* source = ResolveLivingSource( context );
		if ( !source || source->HasStartedDeath() )
		{
			return;
		}

		AbilityWarning warning;
		warning.m_shape = AbilityWarning::Shape::Circle;
		warning.m_position = Vec3( m_center.x, m_center.y, 0.04f );
		warning.m_radius = GetAOEDefinition().m_radius;
		warnings.push_back( warning );
	}

	std::optional< double > AOEBehaviorRuntime::GetPendingWorkTime() const noexcept
	{
		return m_pendingExecuteTime;
	}
}

bool RegisterAOEAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< AOEBehaviorDefinition, AOEBehaviorRuntime >( "AOE", "AOE", BuildAOEFields(), error );
}
