#include "Game/BreathAbilityBehavior.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/AbilityWarning.hpp"
#include "Game/BreathState.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Game.hpp"
#include "Game/GameHitResponse.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilityTypes.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayAbilitySpec.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/GameFramework/CylinderComponent.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"
#include "Engine/Math/Mat44.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Math/Vec2.hpp"
#include "Engine/Math/Vec3.hpp"
#include "Engine/Model/ModelImporter.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr AbilityTriggerSlot START_SLOT { "start", "Start", AbilityTriggerMode::AnimationEvent, "Breath", 0.f };
	constexpr std::uint32_t BREATH_START_TOKEN = 0;

	constexpr std::uint32_t BREATH_STOP_TOKEN = 1;
	constexpr AbilityTriggerSlot WARNING_SLOT { "warning", "Warning", AbilityTriggerMode::AnimationTime, "Activate", 0.f };
	constexpr std::uint32_t BREATH_WARNING_TOKEN = 2;
	constexpr bool DEFAULT_WARNING_ENABLED = true;
	constexpr char const* WARNING_ORDER_ERROR = "Breath requires warning at or before start.";
	constexpr double MAX_BREATH_DAMAGE_TICKS = 1024.0;

	struct BreathTimeline
	{
		double m_warningTime = 0.0;
		double m_startTime = 0.0;
		double m_duration = 0.0;
		double m_stopTime = 0.0;
		std::size_t m_damageTickCount = 0;
	};

	class BreathBehaviorDefinition final : public AbilityBehaviorDefinition
	{
	public:
		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override;
		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override;
		bool ValidateResources( std::string& error ) const override;
		bool ValidateSource( Actor const& source, std::string& error ) const override;
		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override;
		void CollectAnimationEvents( std::vector< std::string >& events ) const override;
		AbilityBehaviorTimelineDescription DescribeTimeline() const override;
		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const override;
		std::string_view GetExclusiveGroup() const noexcept override;
		bool ReadTriggers( tinyxml2::XMLElement const& element, std::string& error );
		bool Validate( std::string& error ) const;
		bool ResolveTimeline( ConfiguredAnimationPlan const& animation, BreathTimeline& timeline, std::string& error ) const;

		AbilityTrigger m_start { START_SLOT.m_defaultMode, START_SLOT.m_defaultEvent, START_SLOT.m_defaultTime };
		AbilityTrigger m_warning { WARNING_SLOT.m_defaultMode, WARNING_SLOT.m_defaultEvent, WARNING_SLOT.m_defaultTime };
		bool m_warningEnabled = DEFAULT_WARNING_ENABLED;
		float m_range = 0.f;
		float m_angleDegrees = 24.f;
		float m_height = 2.5f;
		float m_duration = 3.f;
		float m_damageInterval = 0.5f;
		float m_startYawOffset = 45.f;
		float m_endYawOffset = -45.f;
		GameplayEffectDefinition const* m_effect = nullptr;
		GameplayTag m_cueTag;
		KnockbackSettings m_knockback;
	};

	class BreathBehaviorRuntime;

	class BreathCueDispatchScope
	{
	public:
		explicit BreathCueDispatchScope( BreathBehaviorRuntime& runtime );
		~BreathCueDispatchScope();
		BreathCueDispatchScope( BreathCueDispatchScope const& ) = delete;
		BreathCueDispatchScope& operator=( BreathCueDispatchScope const& ) = delete;

	private:
		BreathBehaviorRuntime& m_runtime;
	};

	class BreathFlagScope
	{
	public:
		explicit BreathFlagScope( bool& flag ) : m_flag( flag )
		{
			m_flag = true;
		}

		~BreathFlagScope()
		{
			m_flag = false;
		}

		BreathFlagScope( BreathFlagScope const& ) = delete;
		BreathFlagScope& operator=( BreathFlagScope const& ) = delete;

	private:
		bool& m_flag;
	};

	class BreathBehaviorRuntime final : public AbilityBehaviorRuntime, public BreathStateProvider
	{
	public:
		explicit BreathBehaviorRuntime( std::shared_ptr< BreathBehaviorDefinition const > definition );
		~BreathBehaviorRuntime() override;
		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override;
		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override;
		void Stop( AbilityBehaviorStopReason reason ) noexcept override;
		void CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const override;
		BreathState const& GetBreathState() const override;

	private:
		friend class BreathCueDispatchScope;
		BreathBehaviorDefinition const& GetBreathDefinition() const;
		bool IsCurrentCast( AbilityBehaviorContext const& context ) const;
		bool ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error );
		bool ValidateHostBridge( AbilityBehaviorContext const& context, std::string& error ) const;
		bool StartEmission( AbilityBehaviorContext const& context, std::string& error );
		bool CreateAndActivateCue( AbilityBehaviorContext const& context, std::string& error );
		bool DispatchOwnedCue( GameplayCueEvent event, Character& source, std::string& error );
		bool AdvanceTo( double animationSeconds, AbilityBehaviorContext const& context, std::string& error );
		bool ApplyDamageTick( AbilityBehaviorContext const& context, std::string& error );
		void EndEmission() noexcept;
		void BeginCueDispatch() noexcept;
		void EndCueDispatch() noexcept;
		GameplayCueNotify_Actor* FindOwnedCue() const;
		std::unique_ptr< GameplayCueNotify_Actor > ExtractOwnedCue() noexcept;
		Actor* ResolveCleanupOwner( Actor* expectedOwner ) const noexcept;
		void FlushRetiredCue() noexcept;

		Game* m_cleanupGame = nullptr;
		ActorHandle m_source = ActorHandle::INVALID;
		int m_headJointIndex = -1;
		int m_animationStateIndex = -1;
		BreathTimeline m_timeline;
		BreathState m_breathState;
		std::vector< ActorHandle > m_knockbackTargets;
		float m_castYawDegrees = 0.f;
		double m_lastAnimationTime = 0.0;
		std::size_t m_nextDamageTick = 0;
		bool m_prepared = false;
		bool m_warningActive = false;
		bool m_started = false;
		bool m_starting = false;
		bool m_updating = false;
		bool m_animationEntered = false;
		bool m_stopped = false;
		GameplayCueNotify_Actor* m_ownedCue = nullptr;
		Actor* m_cueOwner = nullptr;
		GameplayTag m_ownedCueTag;
		std::unique_ptr< GameplayCueNotify_Actor > m_retiredCue;
		std::size_t m_cueDispatchDepth = 0;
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

	bool IsLoadedEffect( GameplayEffectDefinition const* effect )
	{
		return effect && std::find( GameplayEffectDefinition::s_definitions.begin(), GameplayEffectDefinition::s_definitions.end(), effect ) != GameplayEffectDefinition::s_definitions.end();
	}

	bool ValidateCueTag( GameplayTag const& cueTag, std::string& error )
	{
		std::string name;
		if ( !TryGetRegisteredTagName( cueTag, name ) || name.compare( 0, 12, "GameplayCue." ) != 0 )
		{
			error = "Breath requires a registered GameplayCue.* tag.";
			return false;
		}
		return true;
	}

	bool ValidateActorCue( GameplayTag const& cueTag, std::string& error )
	{
		if ( !ValidateCueTag( cueTag, error ) )
		{
			return false;
		}
		GameplayCueManager const& cues = GameplayCueManager::Get();
		auto const factory = cues.m_actorCueFactories.find( cueTag );
		if ( cues.m_staticCues.find( cueTag ) != cues.m_staticCues.end() || factory == cues.m_actorCueFactories.end() || !factory->second )
		{
			error = "Breath cue requires a registered actor factory and no static cue entry.";
			return false;
		}
		return true;
	}

	bool HasActorCue( Actor const* owner, GameplayTag const& tag )
	{
		for ( auto const& cue : GameplayCueManager::Get().m_activatedActorCues )
		{
			if ( cue && cue->m_owner == owner && cue->m_tag == tag )
			{
				return true;
			}
		}
		return false;
	}

	bool ValidateBreathAvailability( AbilitySystemComponent const& asc, GameplayAbility const& ability, GameplayTag const& cueTag, std::string& error )
	{
		if ( !ValidateActorCue( cueTag, error ) )
		{
			return false;
		}
		for ( GameplayAbilitySpec const& spec : asc.m_grantedAbilitySpecs )
		{
			GameplayAbility const* other = spec.m_instance;
			if ( !other || other == &ability || !other->m_isActive )
			{
				continue;
			}
			auto const* provider = dynamic_cast< BreathStateProvider const* >( other );
			if ( provider && provider->GetBreathState().m_isEmitting )
			{
				error = "The actor already has another emitting Breath source.";
				return false;
			}
		}
		if ( HasActorCue( asc.GetOwner(), cueTag ) )
		{
			error = "The actor already owns the selected Breath cue.";
			return false;
		}
		return true;
	}

	bool ValidateSystems( std::string& error )
	{
		if ( !g_engine || !g_engine->m_render || !g_engine->m_particleSystem )
		{
			error = "Breath requires initialized renderer and particle systems.";
			return false;
		}
		return true;
	}

	bool ReadRequiredText( tinyxml2::XMLElement const& element, char const* attribute, std::string& value, std::string& error )
	{
		char const* text = element.Attribute( attribute );
		if ( !text || !text [ 0 ] )
		{
			error = std::string( "Breath requires a non-empty '" ) + attribute + "' attribute.";
			return false;
		}
		value = text;
		return true;
	}

	bool ReadNumber( tinyxml2::XMLElement const& element, char const* attribute, float& value, bool required, bool positive, std::string& error )
	{
		if ( !required && !element.Attribute( attribute ) )
		{
			return true;
		}
		if ( element.QueryFloatAttribute( attribute, &value ) != tinyxml2::XML_SUCCESS || !std::isfinite( value ) || ( positive && value <= 0.f ) )
		{
			error = std::string( "Breath." ) + attribute + " must be a finite number";
			if ( positive )
			{
				error += " greater than zero";
			}
			error += ".";
			return false;
		}
		return true;
	}

	bool ReadEffect( tinyxml2::XMLElement const& element, GameplayEffectDefinition const*& effect, std::string& error )
	{
		std::string id;
		if ( !ReadRequiredText( element, "effect", id, error ) )
		{
			return false;
		}
		for ( GameplayEffectDefinition const* candidate : GameplayEffectDefinition::s_definitions )
		{
			if ( candidate && candidate->m_id == id )
			{
				effect = candidate;
				return true;
			}
		}
		error = "Unknown Breath effect: " + id;
		return false;
	}

	AbilityBehaviorField MakeFloatField( std::string id, std::string label, float defaultValue, bool required, bool positive, std::string unit )
	{
		AbilityBehaviorField field;
		field.m_xmlAttribute = id;
		field.m_id = std::move( id );
		field.m_label = std::move( label );
		field.m_type = AbilityBehaviorFieldType::Float;
		field.m_required = required;
		field.m_defaultValue = defaultValue;
		field.m_unit = std::move( unit );
		if ( positive )
		{
			field.m_minValue = static_cast< double >( std::numeric_limits< float >::denorm_min() );
		}
		return field;
	}

	std::vector< AbilityBehaviorField > BuildBreathFields()
	{
		std::vector< AbilityBehaviorField > fields;
		fields.reserve( 20 );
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
		fields.push_back( MakeFloatField( "range", "Range", 4.f, true, true, "" ) );
		AbilityBehaviorField angle = MakeFloatField( "angleDegrees", "Cone angle", 24.f, false, true, "deg" );
		angle.m_maxValue = static_cast< double >( std::nextafter( 180.f, 0.f ) );
		fields.push_back( std::move( angle ) );
		fields.push_back( MakeFloatField( "height", "Height", 2.5f, false, true, "" ) );
		fields.push_back( MakeFloatField( "duration", "Duration", 3.f, false, true, "animation s" ) );
		fields.push_back( MakeFloatField( "damageInterval", "Damage interval", 0.5f, false, true, "animation s" ) );
		fields.push_back( MakeFloatField( "startYawOffset", "Start yaw offset", 45.f, false, false, "deg" ) );
		fields.push_back( MakeFloatField( "endYawOffset", "End yaw offset", -45.f, false, false, "deg" ) );
		AbilityBehaviorField effect;
		effect.m_id = "effect";
		effect.m_label = "Tick effect";
		effect.m_type = AbilityBehaviorFieldType::Text;
		effect.m_xmlAttribute = "effect";
		effect.m_choiceSource = AbilityBehaviorChoices::Effects;
		fields.push_back( std::move( effect ) );
		AbilityBehaviorField cue;
		cue.m_id = "cueTag";
		cue.m_label = "Visual cue";
		cue.m_type = AbilityBehaviorFieldType::Text;
		cue.m_xmlAttribute = "cueTag";
		cue.m_choiceSource = AbilityBehaviorChoices::ActorCues;
		fields.push_back( std::move( cue ) );
		GameHitResponse::AppendKnockbackFields( fields );
		return fields;
	}

	bool BreathBehaviorDefinition::ReadTriggers( tinyxml2::XMLElement const& element, std::string& error )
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
		if ( !AbilityTriggers::Read( element, START_SLOT, m_start, error ) )
		{
			return false;
		}
		bool const warningRead = AbilityTriggers::Read( element, WARNING_SLOT, m_warning, error );
		if ( !m_warningEnabled )
		{
			error.clear();
			return true;
		}
		return warningRead && AbilityTriggers::ValidateKnownOrder( m_warning, m_start, AbilityTriggerOrder::BeforeOrEqual, WARNING_ORDER_ERROR, error );
	}

	bool BreathBehaviorDefinition::ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
	{
		error.clear();
		if ( !element.Name() || std::string( element.Name() ) != "Breath" || element.FirstChildElement() )
		{
			error = "Breath requires a Breath XML element without child elements.";
			return false;
		}
		BreathBehaviorDefinition candidate;
		if ( !candidate.ReadTriggers( element, error ) )
		{
			return false;
		}
		if ( !ReadNumber( element, "range", candidate.m_range, true, true, error ) || !ReadNumber( element, "angleDegrees", candidate.m_angleDegrees, false, true, error ) || !ReadNumber( element, "height", candidate.m_height, false, true, error ) )
		{
			return false;
		}
		if ( !ReadNumber( element, "duration", candidate.m_duration, false, true, error ) || !ReadNumber( element, "damageInterval", candidate.m_damageInterval, false, true, error ) || !ReadNumber( element, "startYawOffset", candidate.m_startYawOffset, false, false, error ) || !ReadNumber( element, "endYawOffset", candidate.m_endYawOffset, false, false, error ) )
		{
			return false;
		}
		std::string effectId;
		std::string cueName;
		if ( !ReadRequiredText( element, "effect", effectId, error ) || !ReadRequiredText( element, "cueTag", cueName, error ) )
		{
			return false;
		}
		if ( candidate.m_angleDegrees >= 180.f )
		{
			error = "Breath requires an angle in (0, 180).";
			return false;
		}
		if ( cueName.compare( 0, 12, "GameplayCue." ) != 0 )
		{
			error = "Breath cueTag must name a GameplayCue.* tag.";
			return false;
		}
		return GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error );
	}

	bool BreathBehaviorDefinition::ValidateResources( std::string& error ) const
	{
		return Validate( error ) && ValidateSystems( error ) && ValidateActorCue( m_cueTag, error );
	}

	bool BreathBehaviorDefinition::ValidateSource( Actor const& source, std::string& error ) const
	{
		error.clear();
		auto const* character = dynamic_cast< Character const* >( &source );
		SkeletalMeshComponent const* mesh = source.GetComponentByClass< SkeletalMeshComponent >();
		if ( !character || !mesh || !mesh->m_animator )
		{
			error = "Breath requires a Character with an Animator.";
			return false;
		}
		int const head = mesh->m_skeletalModel.m_skeleton.GetJointIndexByName( "mixamorig:Head" );
		if ( head < 0 || static_cast< std::size_t >( head ) >= mesh->m_jointToModelTransforms.size() )
		{
			error = "Breath requires an initialized mixamorig:Head joint on its source.";
			return false;
		}
		return true;
	}

	bool BreathBehaviorDefinition::Validate( std::string& error ) const
	{
		error.clear();
		if ( !std::isfinite( m_range ) || m_range <= 0.f || !std::isfinite( m_angleDegrees ) || m_angleDegrees <= 0.f || m_angleDegrees >= 180.f || !std::isfinite( m_height ) || m_height <= 0.f )
		{
			error = "Breath requires positive finite range and height, and an angle in (0, 180).";
			return false;
		}
		if ( !std::isfinite( m_duration ) || m_duration <= 0.f || !std::isfinite( m_damageInterval ) || m_damageInterval <= 0.f || !std::isfinite( m_startYawOffset ) || !std::isfinite( m_endYawOffset ) )
		{
			error = "Breath requires positive finite duration and interval, and finite sweep offsets.";
			return false;
		}
		if ( !IsLoadedEffect( m_effect ) )
		{
			error = "Breath effect is no longer loaded.";
			return false;
		}
		return ValidateCueTag( m_cueTag, error ) && GameHitResponse::ValidateKnockbackSettings( m_knockback, error );
	}

	bool BreathBehaviorDefinition::ReadFromXml( tinyxml2::XMLElement const& element, std::string& error )
	{
		error.clear();
		BreathBehaviorDefinition candidate;
		if ( !element.Name() || std::string( element.Name() ) != "Breath" || element.FirstChildElement() )
		{
			error = "Breath requires a Breath XML element without child elements.";
			return false;
		}
		if ( !candidate.ReadTriggers( element, error ) )
		{
			return false;
		}
		if ( !ReadNumber( element, "range", candidate.m_range, true, true, error ) || !ReadNumber( element, "angleDegrees", candidate.m_angleDegrees, false, true, error ) || !ReadNumber( element, "height", candidate.m_height, false, true, error ) )
		{
			return false;
		}
		if ( !ReadNumber( element, "duration", candidate.m_duration, false, true, error ) || !ReadNumber( element, "damageInterval", candidate.m_damageInterval, false, true, error ) || !ReadNumber( element, "startYawOffset", candidate.m_startYawOffset, false, false, error ) || !ReadNumber( element, "endYawOffset", candidate.m_endYawOffset, false, false, error ) )
		{
			return false;
		}
		std::string cueName;
		if ( !ReadEffect( element, candidate.m_effect, error ) || !ReadRequiredText( element, "cueTag", cueName, error ) || !GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error ) )
		{
			return false;
		}
		candidate.m_cueTag = GameplayTagManager::Get().RequestTag( cueName );
		if ( !candidate.Validate( error ) )
		{
			return false;
		}
		m_start = std::move( candidate.m_start );
		m_warning = std::move( candidate.m_warning );
		m_warningEnabled = candidate.m_warningEnabled;
		m_range = candidate.m_range;
		m_angleDegrees = candidate.m_angleDegrees;
		m_height = candidate.m_height;
		m_duration = candidate.m_duration;
		m_damageInterval = candidate.m_damageInterval;
		m_startYawOffset = candidate.m_startYawOffset;
		m_endYawOffset = candidate.m_endYawOffset;
		m_effect = candidate.m_effect;
		m_cueTag = candidate.m_cueTag;
		m_knockback = candidate.m_knockback;
		return true;
	}

	bool BreathBehaviorDefinition::IsEquivalent( AbilityBehaviorDefinition const& other ) const
	{
		auto const* breath = dynamic_cast< BreathBehaviorDefinition const* >( &other );
		return breath && m_start == breath->m_start && m_range == breath->m_range && m_angleDegrees == breath->m_angleDegrees
			&& m_height == breath->m_height && m_duration == breath->m_duration && m_damageInterval == breath->m_damageInterval
			&& m_startYawOffset == breath->m_startYawOffset && m_endYawOffset == breath->m_endYawOffset && m_effect == breath->m_effect
			&& m_cueTag == breath->m_cueTag && m_knockback == breath->m_knockback
			&& m_warningEnabled == breath->m_warningEnabled && m_warning == breath->m_warning;
	}

	void BreathBehaviorDefinition::CollectAnimationEvents( std::vector< std::string >& events ) const
	{
		AbilityTriggers::CollectEvents( m_start, events );
		if ( m_warningEnabled )
			AbilityTriggers::CollectEvents( m_warning, events );
	}

	std::string_view BreathBehaviorDefinition::GetExclusiveGroup() const noexcept
	{
		return "Breath";
	}

	bool BreathBehaviorDefinition::ResolveTimeline( ConfiguredAnimationPlan const& animation, BreathTimeline& timeline, std::string& error ) const
	{
		if ( !Validate( error ) )
		{
			return false;
		}
		BreathTimeline candidate;
		if ( !AbilityTriggers::ResolveTime( m_start, animation, candidate.m_startTime, error ) )
			return false;
		if ( m_warningEnabled )
		{
			if ( !AbilityTriggers::ResolveTime( m_warning, animation, candidate.m_warningTime, error ) )
				return false;
			if ( candidate.m_warningTime > candidate.m_startTime )
			{
				error = WARNING_ORDER_ERROR;
				return false;
			}
		}
		candidate.m_duration = m_duration;
		double const stop = candidate.m_startTime + candidate.m_duration;
		if ( stop > AbilityTriggers::MAX_EXECUTION_SECONDS || static_cast< float >( stop ) <= candidate.m_startTime )
		{
			error = "Breath duration must resolve to a later time within 3600 seconds.";
			return false;
		}
		candidate.m_stopTime = static_cast< float >( stop );
		double const tickCount = std::ceil( candidate.m_duration / static_cast< double >( m_damageInterval ) );
		if ( !std::isfinite( tickCount ) || tickCount > MAX_BREATH_DAMAGE_TICKS )
		{
			error = "Breath exceeds 1024 actual damage ticks; increase damageInterval or shorten duration.";
			return false;
		}
		candidate.m_damageTickCount = static_cast< std::size_t >( tickCount );
		timeline = candidate;
		return true;
	}

	AbilityBehaviorTimelineDescription BreathBehaviorDefinition::DescribeTimeline() const
	{
		AbilityBehaviorTimelineDescription description;
		if ( m_warningEnabled )
		{
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( WARNING_SLOT, m_warning, BREATH_WARNING_TOKEN ) );
			description.m_spans.push_back( { "Warning", BREATH_WARNING_TOKEN, BREATH_START_TOKEN } );
		}
		description.m_markers.push_back( AbilityTriggers::DescribeMarker( START_SLOT, m_start, BREATH_START_TOKEN ) );
		description.m_markers.push_back( { BREATH_STOP_TOKEN, "Stop", "duration", {} } );
		description.m_spans.push_back( { "Emission", BREATH_START_TOKEN, BREATH_STOP_TOKEN } );
		return description;
	}

	bool BreathBehaviorDefinition::BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const
	{
		BreathTimeline timeline;
		if ( !ResolveTimeline( animation, timeline, error ) )
		{
			return false;
		}
		std::vector< AbilityBehaviorTimedEvent > candidate;
		if ( !AbilityTriggers::AppendPoint( m_start, animation, BREATH_START_TOKEN, candidate, timeline.m_startTime, error ) )
			return false;
		candidate.push_back( AbilityBehaviorTimedEvent { timeline.m_stopTime, BREATH_STOP_TOKEN } );
		if ( m_warningEnabled )
			candidate.push_back( AbilityBehaviorTimedEvent { timeline.m_warningTime, BREATH_WARNING_TOKEN } );
		timedEvents.swap( candidate );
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
		if ( !source || source->m_game != &context.m_game || source->m_handle != context.m_source || !asc || asc->GetOwner() != source || source->GetAbilitySystemComponent() != asc || source->IsDead() )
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

	Vec3 CalculateBreathOrigin( Character const& source, int headJointIndex )
	{
		SkeletalMeshComponent* mesh = source.GetComponentByClass< SkeletalMeshComponent >();
		if ( !mesh || headJointIndex < 0 || static_cast< std::size_t >( headJointIndex ) >= mesh->m_jointToModelTransforms.size() )
		{
			return source.m_position;
		}
		Mat44 transform = source.GetModelToWorldTransform();
		transform.Append( mesh->m_jointToModelTransforms [ headJointIndex ] );
		Mat44 offset;
		offset.SetTranslation3D( source.m_definition.m_breathOriginOffset );
		transform.Append( offset );
		return transform.GetTranslation3D();
	}

	float CalculateBreathYaw( BreathBehaviorDefinition const& definition, BreathTimeline const& timeline, float castYaw, double elapsed )
	{
		float const fraction = GetClampedZeroToOne( static_cast< float >( elapsed / timeline.m_duration ) );
		double const start = static_cast< double >( definition.m_startYawOffset );
		double const end = static_cast< double >( definition.m_endYawOffset );
		double const offset = start + ( end - start ) * fraction;
		double const yaw = static_cast< double >( castYaw ) + offset;
		return static_cast< float >( std::fmod( yaw, 360.0 ) );
	}

	BreathCueDispatchScope::BreathCueDispatchScope( BreathBehaviorRuntime& runtime ) : m_runtime( runtime )
	{
		m_runtime.BeginCueDispatch();
	}

	BreathCueDispatchScope::~BreathCueDispatchScope()
	{
		m_runtime.EndCueDispatch();
	}

	BreathBehaviorRuntime::BreathBehaviorRuntime( std::shared_ptr< BreathBehaviorDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) )
	{
	}

	BreathBehaviorRuntime::~BreathBehaviorRuntime()
	{
		Stop( AbilityBehaviorStopReason::SourceDestroyed );
	}

	BreathBehaviorDefinition const& BreathBehaviorRuntime::GetBreathDefinition() const
	{
		return static_cast< BreathBehaviorDefinition const& >( *GetDefinition() );
	}

	BreathState const& BreathBehaviorRuntime::GetBreathState() const
	{
		return m_breathState;
	}

	bool BreathBehaviorRuntime::Prepare( AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_prepared || m_stopped )
		{
			error = "Each Breath runtime can prepare only one cast.";
			return false;
		}
		Character* source = ResolveLivingSource( context );
		if ( !context.m_isCurrentCast || !source )
		{
			error = "Breath requires a living source and a cast validity callback.";
			return false;
		}
		if ( !dynamic_cast< BreathStateProvider const* >( &context.m_ability ) )
		{
			error = "The Breath host ability must implement BreathStateProvider.";
			return false;
		}
		SkeletalMeshComponent* mesh = source->GetComponentByClass< SkeletalMeshComponent >();
		if ( !mesh || mesh->m_animator != &context.m_animator || context.m_animation.m_stateIndex < 0 )
		{
			error = "Breath requires its source Animator and a valid cast animation state.";
			return false;
		}
		int const head = mesh->m_skeletalModel.m_skeleton.GetJointIndexByName( "mixamorig:Head" );
		if ( head < 0 || static_cast< std::size_t >( head ) >= mesh->m_jointToModelTransforms.size() )
		{
			error = "Breath requires an initialized mixamorig:Head joint on its source.";
			return false;
		}
		BreathBehaviorDefinition const& definition = GetBreathDefinition();
		BreathTimeline timeline;
		if ( !definition.ResolveTimeline( context.m_animation, timeline, error ) || !ValidateSystems( error ) || !ValidateBreathAvailability( *source->GetAbilitySystemComponent(), context.m_ability, definition.m_cueTag, error ) )
		{
			return false;
		}
		m_cleanupGame = &context.m_game;
		m_source = context.m_source;
		m_headJointIndex = head;
		m_animationStateIndex = context.m_animation.m_stateIndex;
		m_animationEntered = context.m_animator.m_stateMachine.m_currentStateIndex == m_animationStateIndex;
		m_timeline = timeline;
		m_lastAnimationTime = timeline.m_startTime;
		m_knockbackTargets.clear();
		m_prepared = true;
		return true;
	}

	bool BreathBehaviorRuntime::IsCurrentCast( AbilityBehaviorContext const& context ) const
	{
		return m_prepared && !m_stopped && context.m_source == m_source && context.m_ability.m_isActive && context.m_isCurrentCast && context.m_isCurrentCast();
	}

	bool BreathBehaviorRuntime::ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error )
	{
		source = nullptr;
		if ( !IsCurrentCast( context ) )
		{
			return true;
		}
		source = ResolveLivingSource( context );
		if ( !source )
		{
			error = "The Breath source is no longer alive or no longer owns this cast.";
			return false;
		}
		if ( context.m_animator.m_stateMachine.m_currentStateIndex == m_animationStateIndex )
		{
			m_animationEntered = true;
		}
		else if ( m_animationEntered && !context.m_animationFinished )
		{
			error = "The Breath cast animation was interrupted.";
			return false;
		}
		return true;
	}

	bool BreathBehaviorRuntime::ValidateHostBridge( AbilityBehaviorContext const& context, std::string& error ) const
	{
		auto const* provider = dynamic_cast< BreathStateProvider const* >( &context.m_ability );
		if ( !provider || &provider->GetBreathState() != &m_breathState )
		{
			error = "The Breath host must bridge BreathStateProvider to this runtime's stable state before cue dispatch.";
			return false;
		}
		return true;
	}

	bool BreathBehaviorRuntime::Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_stopped )
		{
			return true;
		}
		if ( !m_prepared || !context.m_isCurrentCast )
		{
			error = "Breath must be prepared with a cast validity callback before dispatch.";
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
		if ( !m_started && AbilityTriggers::IsExecute( signal, BREATH_WARNING_TOKEN ) && GetBreathDefinition().m_warningEnabled )
			m_warningActive = true;
		if ( AbilityTriggers::IsPrepare( signal, BREATH_START_TOKEN ) )
			return StartEmission( context, error );
		if ( AbilityTriggers::IsExecute( signal, BREATH_START_TOKEN ) || AbilityTriggers::IsExecute( signal, BREATH_STOP_TOKEN ) || signal.m_type == AbilityBehaviorSignalType::Advance )
			return AdvanceTo( signal.m_animationSeconds, context, error );
		return true;
	}

	bool BreathBehaviorRuntime::StartEmission( AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || m_started )
		{
			return true;
		}
		BreathBehaviorDefinition const& definition = GetBreathDefinition();
		if ( !definition.Validate( error ) || !ValidateSystems( error ) || !ValidateBreathAvailability( *source->GetAbilitySystemComponent(), context.m_ability, definition.m_cueTag, error ) )
		{
			return false;
		}
		float const castYaw = source->m_orientation.m_yawDegrees;
		if ( !std::isfinite( castYaw ) )
		{
			error = "Breath requires a finite source yaw.";
			return false;
		}
		m_warningActive = false;
		m_started = true;
		m_castYawDegrees = castYaw;
		m_lastAnimationTime = m_timeline.m_startTime;
		m_nextDamageTick = 0;
		m_breathState.m_isEmitting = true;
		m_breathState.m_origin = CalculateBreathOrigin( *source, m_headJointIndex );
		m_breathState.m_yawDegrees = CalculateBreathYaw( definition, m_timeline, m_castYawDegrees, 0.0 );
		m_breathState.m_range = definition.m_range;
		m_breathState.m_angleDegrees = definition.m_angleDegrees;
		BreathFlagScope starting( m_starting );
		if ( !ValidateHostBridge( context, error ) || !CreateAndActivateCue( context, error ) )
		{
			EndEmission();
			if ( !IsCurrentCast( context ) )
			{
				error.clear();
				return true;
			}
			return false;
		}
		return ResolveCurrentSource( context, source, error );
	}

	bool BreathBehaviorRuntime::CreateAndActivateCue( AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source )
		{
			return true;
		}
		BreathBehaviorDefinition const& definition = GetBreathDefinition();
		GameplayCueManager& cues = GameplayCueManager::Get();
		std::unique_ptr< GameplayCueNotify_Actor > cue;
		{
			BreathCueDispatchScope dispatch( *this );
			cue = cues.CreateActorCue( definition.m_cueTag );
		}
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || !m_breathState.m_isEmitting )
		{
			return true;
		}
		if ( !cue )
		{
			error = "Breath cue factory returned no actor cue.";
			return false;
		}
		if ( !ValidateSystems( error ) || !ValidateBreathAvailability( *source->GetAbilitySystemComponent(), context.m_ability, definition.m_cueTag, error ) )
		{
			return false;
		}
		cue->m_owner = source;
		cue->m_tag = definition.m_cueTag;
		GameplayCueNotify_Actor* identity = cue.get();
		cues.m_activatedActorCues.push_back( std::move( cue ) );
		m_ownedCue = identity;
		m_cueOwner = source;
		m_ownedCueTag = definition.m_cueTag;
		if ( !DispatchOwnedCue( GameplayCueEvent::OnActive, *source, error ) )
		{
			return false;
		}
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || !m_breathState.m_isEmitting )
		{
			return true;
		}
		if ( !ValidateSystems( error ) || !ValidateHostBridge( context, error ) || !DispatchOwnedCue( GameplayCueEvent::WhileActive, *source, error ) )
		{
			return false;
		}
		return ResolveCurrentSource( context, source, error );
	}

	bool BreathBehaviorRuntime::DispatchOwnedCue( GameplayCueEvent event, Character& source, std::string& error )
	{
		GameplayCueNotify_Actor* cue = FindOwnedCue();
		if ( !cue || m_cueOwner != &source )
		{
			error = "The Breath cast's owned cue lease disappeared or changed owner.";
			return false;
		}
		GameplayCueParameters parameters;
		parameters.m_instigator = &source;
		parameters.m_location = m_breathState.m_origin;
		BreathCueDispatchScope dispatch( *this );
		cue->HandleGameplayCue( &source, event, parameters );
		return true;
	}

	bool BreathBehaviorRuntime::AdvanceTo( double animationSeconds, AbilityBehaviorContext const& context, std::string& error )
	{
		if ( !std::isfinite( animationSeconds ) )
		{
			error = "Breath requires a finite animation time.";
			return false;
		}
		if ( !m_started || !m_breathState.m_isEmitting )
		{
			return true;
		}
		m_lastAnimationTime = ( std::max ) ( m_lastAnimationTime, ( std::min ) ( animationSeconds, m_timeline.m_stopTime ) );
		if ( m_updating || m_starting || m_cueDispatchDepth != 0 )
		{
			return true;
		}
		BreathFlagScope updating( m_updating );
		BreathBehaviorDefinition const& definition = GetBreathDefinition();
		while ( IsCurrentCast( context ) && m_breathState.m_isEmitting && m_nextDamageTick < m_timeline.m_damageTickCount )
		{
			double const elapsed = static_cast< double >( m_nextDamageTick ) * static_cast< double >( definition.m_damageInterval );
			if ( elapsed >= m_timeline.m_duration || ( m_lastAnimationTime < m_timeline.m_stopTime && elapsed > m_lastAnimationTime - m_timeline.m_startTime ) )
			{
				break;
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
			++m_nextDamageTick;
			m_breathState.m_origin = CalculateBreathOrigin( *source, m_headJointIndex );
			m_breathState.m_yawDegrees = CalculateBreathYaw( definition, m_timeline, m_castYawDegrees, elapsed );
			if ( !ApplyDamageTick( context, error ) )
			{
				return false;
			}
		}
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || !m_breathState.m_isEmitting )
		{
			return true;
		}
		m_breathState.m_origin = CalculateBreathOrigin( *source, m_headJointIndex );
		m_breathState.m_yawDegrees = CalculateBreathYaw( definition, m_timeline, m_castYawDegrees, m_lastAnimationTime - m_timeline.m_startTime );
		if ( m_lastAnimationTime >= m_timeline.m_stopTime )
		{
			EndEmission();
			return ResolveCurrentSource( context, source, error );
		}
		return true;
	}

	bool BreathBehaviorRuntime::ApplyDamageTick( AbilityBehaviorContext const& context, std::string& error )
	{
		Character* source = nullptr;
		if ( !ResolveCurrentSource( context, source, error ) )
		{
			return false;
		}
		if ( !source || !m_breathState.m_isEmitting )
		{
			return true;
		}
		BreathBehaviorDefinition const& definition = GetBreathDefinition();
		KnockbackSettings const knockback = definition.m_knockback;
		Vec3 const tickOrigin = m_breathState.m_origin;
		Vec2 const origin( tickOrigin.x, tickOrigin.y );
		Vec2 const forward = Vec2::MakeFromPolarDegrees( m_breathState.m_yawDegrees );
		Vec3 const tickDirection( forward.x, forward.y, 0.f );
		float const minBreathZ = tickOrigin.z - definition.m_height * 0.5f;
		float const maxBreathZ = tickOrigin.z + definition.m_height * 0.5f;
		std::vector< ActorHandle > targets;
		targets.reserve( context.m_game.m_actors.size() );
		for ( Actor* actor : context.m_game.m_actors )
		{
			Character* target = actor ? ResolveLivingEnemy( context.m_game, *source, actor->m_handle ) : nullptr;
			CylinderComponent const* cylinder = target ? target->GetComponentByClass< CylinderComponent >() : nullptr;
			if ( !target || !cylinder )
			{
				continue;
			}
			float const startZ = target->m_position.z + cylinder->m_start * cylinder->m_scale.z;
			float const endZ = target->m_position.z + cylinder->m_end * cylinder->m_scale.z;
			float const minTargetZ = startZ < endZ ? startZ : endZ;
			float const maxTargetZ = startZ > endZ ? startZ : endZ;
			if ( maxTargetZ < minBreathZ || minTargetZ > maxBreathZ )
			{
				continue;
			}
			if ( IsPointInsideDirectedSector2D( Vec2( target->m_position.x, target->m_position.y ), origin, forward, definition.m_angleDegrees, definition.m_range ) )
			{
				targets.push_back( target->m_handle );
			}
		}
		for ( ActorHandle const& handle : targets )
		{
			if ( !ResolveCurrentSource( context, source, error ) )
			{
				return false;
			}
			if ( !source || !m_breathState.m_isEmitting )
			{
				return true;
			}
			{
				Character* target = ResolveLivingEnemy( context.m_game, *source, handle );
				if ( !target )
				{
					continue;
				}
				if ( !IsLoadedEffect( definition.m_effect ) )
				{
					error = "Breath effect was removed during the cast.";
					return false;
				}
				GameplayEffect effect( *definition.m_effect );
				context.m_ability.m_ownerASC->ApplyGameplayEffectToTarget( effect, target->GetAbilitySystemComponent() );
			}
			if ( !ResolveCurrentSource( context, source, error ) )
			{
				return false;
			}
			if ( !source || !m_breathState.m_isEmitting )
			{
				return true;
			}
			GameHitResponseContext const hitResponse { context.m_game, m_source, handle, tickOrigin, tickDirection };
			GameHitResponse::TryApplyKnockback( hitResponse, knockback, &m_knockbackTargets );
			if ( !ResolveCurrentSource( context, source, error ) )
			{
				return false;
			}
			if ( !source || !m_breathState.m_isEmitting )
			{
				return true;
			}
		}
		return true;
	}

	void BreathBehaviorRuntime::BeginCueDispatch() noexcept
	{
		++m_cueDispatchDepth;
	}

	void BreathBehaviorRuntime::EndCueDispatch() noexcept
	{
		if ( m_cueDispatchDepth != 0 )
		{
			--m_cueDispatchDepth;
		}
		if ( m_cueDispatchDepth == 0 )
		{
			FlushRetiredCue();
		}
	}

	GameplayCueNotify_Actor* BreathBehaviorRuntime::FindOwnedCue() const
	{
		if ( !m_ownedCue )
		{
			return nullptr;
		}
		for ( auto const& cue : GameplayCueManager::Get().m_activatedActorCues )
		{
			if ( cue.get() == m_ownedCue && cue->m_owner == m_cueOwner && cue->m_tag == m_ownedCueTag )
			{
				return cue.get();
			}
		}
		return nullptr;
	}

	std::unique_ptr< GameplayCueNotify_Actor > BreathBehaviorRuntime::ExtractOwnedCue() noexcept
	{
		GameplayCueNotify_Actor* identity = std::exchange( m_ownedCue, nullptr );
		Actor* owner = std::exchange( m_cueOwner, nullptr );
		GameplayTag const tag = std::exchange( m_ownedCueTag, GameplayTag() );
		if ( !identity )
		{
			return nullptr;
		}
		auto& active = GameplayCueManager::Get().m_activatedActorCues;
		for ( auto entry = active.begin(); entry != active.end(); ++entry )
		{
			if ( entry->get() != identity )
			{
				continue;
			}
			if ( !( *entry ) || ( *entry )->m_owner != owner || ( *entry )->m_tag != tag )
			{
				return nullptr;
			}
			auto cue = std::move( *entry );
			active.erase( entry );
			return cue;
		}
		return nullptr;
	}

	Actor* BreathBehaviorRuntime::ResolveCleanupOwner( Actor* expectedOwner ) const noexcept
	{
		if ( !m_cleanupGame || !expectedOwner )
		{
			return nullptr;
		}
		Actor* owner = m_cleanupGame->GetActorByHandle( m_source );
		return owner == expectedOwner ? owner : nullptr;
	}

	void BreathBehaviorRuntime::FlushRetiredCue() noexcept
	{
		if ( m_cueDispatchDepth != 0 || !m_retiredCue )
		{
			return;
		}
		auto cue = std::move( m_retiredCue );
		Actor* owner = ResolveCleanupOwner( cue->m_owner );
		cue->m_owner = owner;
		GameplayCueParameters parameters;
		parameters.m_instigator = owner;
		parameters.m_location = m_breathState.m_origin;
		{
			BreathCueDispatchScope dispatch( *this );
			cue->HandleGameplayCue( owner, GameplayCueEvent::OnRemove, parameters );
		}
		cue->m_owner = nullptr;
	}

	void BreathBehaviorRuntime::EndEmission() noexcept
	{
		m_breathState.m_isEmitting = false;
		m_knockbackTargets.clear();
		auto cue = ExtractOwnedCue();
		if ( cue )
		{
			m_retiredCue = std::move( cue );
		}
		FlushRetiredCue();
	}

	void BreathBehaviorRuntime::Stop( AbilityBehaviorStopReason reason ) noexcept
	{
		( void ) reason;
		m_stopped = true;
		m_warningActive = false;
		EndEmission();
	}

	void BreathBehaviorRuntime::CollectWarnings( AbilityBehaviorContext const& context, std::vector< AbilityWarning >& warnings ) const
	{
		if ( !m_warningActive || m_started || m_cleanupGame != &context.m_game || !IsCurrentCast( context ) )
		{
			return;
		}
		Character const* source = ResolveLivingSource( context );
		if ( !source || source->HasStartedDeath() )
		{
			return;
		}
		SkeletalMeshComponent const* mesh = source->GetComponentByClass< SkeletalMeshComponent >();
		if ( !mesh || mesh->m_animator != &context.m_animator
			|| ( m_animationEntered && !context.m_animationFinished && context.m_animator.m_stateMachine.m_currentStateIndex != m_animationStateIndex ) )
		{
			return;
		}

		float const sourceYaw = source->m_orientation.m_yawDegrees;
		if ( !std::isfinite( sourceYaw ) )
		{
			return;
		}
		Vec3 const origin = CalculateBreathOrigin( *source, m_headJointIndex );
		BreathBehaviorDefinition const& definition = GetBreathDefinition();
		float const yaw = CalculateBreathYaw( definition, m_timeline, sourceYaw, m_timeline.m_duration * 0.5 );
		if ( !std::isfinite( origin.x ) || !std::isfinite( origin.y ) || !std::isfinite( origin.z ) || !std::isfinite( yaw ) )
		{
			return;
		}

		double const startOffset = definition.m_startYawOffset;
		double const endOffset = definition.m_endYawOffset;
		double const aperture = ( std::min )( 360.0, definition.m_angleDegrees + std::abs( endOffset - startOffset ) );
		double const yawMagnitude = std::abs( static_cast< double >( sourceYaw ) ) + ( std::max )( std::abs( startOffset ), std::abs( endOffset ) );
		double const yawResolution = std::numeric_limits< double >::epsilon() * yawMagnitude;
		Vec2 const forward = Vec2::MakeFromPolarDegrees( yaw );
		AbilityWarning warning;
		warning.m_shape = AbilityWarning::Shape::Sector;
		warning.m_position = Vec3( origin.x, origin.y, 0.04f );
		warning.m_direction = Vec3( forward.x, forward.y, 0.f );
		warning.m_radius = definition.m_range;
		bool const impreciseSweep = startOffset != endOffset && yawResolution >= ( std::min )( 1.0, definition.m_angleDegrees * 0.5 );
		warning.m_angleDegrees = impreciseSweep ? 360.f : static_cast< float >( aperture );
		warnings.push_back( warning );
	}
}

bool RegisterBreathAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< BreathBehaviorDefinition, BreathBehaviorRuntime >( "Breath", "Breath", BuildBreathFields(), error );
}
