#include "Game/ProjectileAbilityBehavior.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/Character.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Game.hpp"
#include "Game/ImpactBehaviorRegistry.hpp"
#include "Game/Projectile.hpp"
#include "Game/ProjectileDefinition.hpp"
#include "Game/StaticMeshDefinition.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilityTypes.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Math/Mat44.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <locale>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr AbilityTriggerSlot SPAWN_SLOT { "spawn", "Spawn", AbilityTriggerMode::AnimationEvent, "SpawnProjectile", 0.3f };
	constexpr std::uint32_t PROJECTILE_SPAWN_TOKEN = 0;
	constexpr char const* RETURN_FLIGHT_GROUP = "Return flight";
	constexpr int MAX_VOLLEY_COUNT = 9;
	constexpr float MAX_SPREAD_ANGLE_DEGREES = 180.f;

	struct ProjectileVolleySettings
	{
		int m_projectileCount = 1;
		float m_spreadAngleDegrees = 0.f;
		int m_maxDirectHitsPerTarget = 1;
		int m_maxImpactsPerVolley = 1;

		bool operator==( ProjectileVolleySettings const& other ) const
		{
			return m_projectileCount == other.m_projectileCount && m_spreadAngleDegrees == other.m_spreadAngleDegrees
				&& m_maxDirectHitsPerTarget == other.m_maxDirectHitsPerTarget && m_maxImpactsPerVolley == other.m_maxImpactsPerVolley;
		}
	};

	struct ProjectileVolleyCountField
	{
		char const* m_attribute;
		char const* m_label;
		int ProjectileVolleySettings::* m_value;
	};

	constexpr ProjectileVolleyCountField VOLLEY_COUNT_FIELDS[] {
		{ "projectileCount", "Projectile count", &ProjectileVolleySettings::m_projectileCount },
		{ "maxDirectHitsPerTarget", "Direct hits per target", &ProjectileVolleySettings::m_maxDirectHitsPerTarget },
		{ "maxImpactsPerVolley", "Impact triggers per volley", &ProjectileVolleySettings::m_maxImpactsPerVolley }
	};

	struct ProjectileFlightField
	{
		char const* m_attribute;
		char const* m_label;
		char const* m_unit;
		float ProjectileFlightSettings::* m_value;
	};

	constexpr ProjectileFlightField FLIGHT_FIELDS[] {
		{ "outboundDistance", "Outbound distance", "m", &ProjectileFlightSettings::m_outboundDistance },
		{ "outboundSpeed", "Outbound speed", "m/s", &ProjectileFlightSettings::m_outboundSpeed },
		{ "returnSpeed", "Return speed", "m/s", &ProjectileFlightSettings::m_returnSpeed },
		{ "collisionRadius", "Collision radius", "m", &ProjectileFlightSettings::m_collisionRadius },
		{ "maxFlightSeconds", "Maximum flight time", "s", &ProjectileFlightSettings::m_maxFlightSeconds }
	};

	struct ProjectileHitPayloadXml
	{
		std::vector< std::string > m_effectIds;
		tinyxml2::XMLElement const* m_onImpactXml = nullptr;
		KnockbackSettings m_knockback;
	};

	struct ProjectilePayloadXml
	{
		ProjectileHitPayloadXml m_outboundHit;
		ProjectileHitPayloadXml m_returnHit;
		std::string m_cueTag;
	};

	struct ProjectileElementOverrideXml
	{
		std::string m_requiredTag;
		ProjectilePayloadXml m_payload;
	};

	struct ProjectileBehaviorXml
	{
		AbilityTrigger m_spawn { SPAWN_SLOT.m_defaultMode, SPAWN_SLOT.m_defaultEvent, SPAWN_SLOT.m_defaultTime };
		std::string m_projectileId;
		ProjectileFlightSettings m_flight;
		ProjectileVolleySettings m_volley;
		ProjectilePayloadXml m_payload;
		std::vector< ProjectileElementOverrideXml > m_elementOverrides;
	};

	bool AreHitPayloadsEquivalent( ProjectileHitPayload const& first, ProjectileHitPayload const& second )
	{
		if ( first.m_onHitEffects != second.m_onHitEffects || first.m_onImpactBehaviors.size() != second.m_onImpactBehaviors.size()
			|| !( first.m_knockback == second.m_knockback ) )
		{
			return false;
		}
		for ( std::size_t index = 0; index < first.m_onImpactBehaviors.size(); ++index )
		{
			if ( !first.m_onImpactBehaviors [ index ].IsEquivalent( second.m_onImpactBehaviors [ index ] ) )
			{
				return false;
			}
		}
		return true;
	}

	struct ProjectileBehaviorPayload
	{
		ProjectileHitPayload m_outboundHit;
		ProjectileHitPayload m_returnHit;
		GameplayTag m_cueTag;

		bool IsEquivalent( ProjectileBehaviorPayload const& other ) const
		{
			return m_cueTag == other.m_cueTag && AreHitPayloadsEquivalent( m_outboundHit, other.m_outboundHit ) && AreHitPayloadsEquivalent( m_returnHit, other.m_returnHit );
		}
	};

	struct ProjectileElementOverrideData
	{
		GameplayTag m_requiredTag;
		ProjectileBehaviorPayload m_payload;
	};

	class ProjectileBehaviorDefinition final : public AbilityBehaviorDefinition
	{
	public:
		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override;
		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override;
		bool ValidateResources( std::string& error ) const override;
		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override;
		void CollectAnimationEvents( std::vector< std::string >& events ) const override;
		AbilityBehaviorTimelineDescription DescribeTimeline() const override;
		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const override;
		bool Validate( std::string& error ) const;
		ProjectileBehaviorPayload const& ResolveForSource( AbilitySystemComponent const& source ) const;

		AbilityTrigger m_spawn { SPAWN_SLOT.m_defaultMode, SPAWN_SLOT.m_defaultEvent, SPAWN_SLOT.m_defaultTime };
		std::string m_projectileId;
		ProjectileFlightSettings m_flight;
		ProjectileVolleySettings m_volley;
		ProjectileBehaviorPayload m_payload;
		std::vector< ProjectileElementOverrideData > m_elementOverrides;
	};

	class ProjectileBehaviorRuntime final : public AbilityBehaviorRuntime
	{
	public:
		explicit ProjectileBehaviorRuntime( std::shared_ptr< ProjectileBehaviorDefinition const > definition );
		~ProjectileBehaviorRuntime() override;

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override;
		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override;
		bool IsRecoveryReady() const noexcept override { return m_spawned; }
		void Stop( AbilityBehaviorStopReason reason ) noexcept override;

	private:
		ProjectileBehaviorDefinition const& GetProjectileBehaviorDefinition() const;
		bool IsCurrentCast( AbilityBehaviorContext const& context ) const;
		bool ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error ) const;
		ProjectileDefinition const* ResolveSpawnProjectile( std::string const& id, ProjectileFlightMode mode, std::string& error ) const;
		bool ExecuteSpawn( AbilityBehaviorContext const& context, std::string& error );

		ProjectileDefinition const* m_projectileDefinition = nullptr;
		ActorHandle m_source = ActorHandle::INVALID;
		AbilitySystemComponent const* m_sourceASC = nullptr;
		bool m_prepared = false;
		bool m_spawnAttempted = false;
		bool m_spawned = false;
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

	bool IsLoadedEffect( GameplayEffectDefinition const* effect )
	{
		return effect && std::find( GameplayEffectDefinition::s_definitions.begin(), GameplayEffectDefinition::s_definitions.end(), effect ) != GameplayEffectDefinition::s_definitions.end();
	}

	bool ValidateOptionalCueTag( GameplayTag const& cueTag, std::string& error )
	{
		if ( cueTag.m_id == -1 )
		{
			return true;
		}
		std::string name;
		if ( !TryGetRegisteredTagName( cueTag, name ) || name.compare( 0, 12, "GameplayCue." ) != 0 )
		{
			error = "Projectile cue must reference a registered GameplayCue.* tag or be empty.";
			return false;
		}
		return true;
	}

	bool ValidateSelectedCue( GameplayTag const& cueTag, std::string& error )
	{
		if ( !ValidateOptionalCueTag( cueTag, error ) )
		{
			return false;
		}
		if ( cueTag.m_id == -1 )
		{
			return true;
		}
		GameplayCueManager const& cues = GameplayCueManager::Get();
		auto const factory = cues.m_actorCueFactories.find( cueTag );
		if ( cues.m_staticCues.find( cueTag ) != cues.m_staticCues.end() || factory == cues.m_actorCueFactories.end() || !factory->second )
		{
			error = "Projectile cue requires a registered actor factory and no static cue entry.";
			return false;
		}
		return true;
	}

	bool ValidateLoadedEffects( std::vector< GameplayEffectDefinition const* > const& effects, std::string const& path, std::string& error )
	{
		if ( effects.empty() )
		{
			error = path + " requires at least one hit effect.";
			return false;
		}
		for ( std::size_t index = 0; index < effects.size(); ++index )
		{
			if ( !IsLoadedEffect( effects [ index ] ) )
			{
				error = path + ".ApplyEffect[" + std::to_string( index + 1 ) + "] references an effect that is no longer loaded.";
				return false;
			}
		}
		return true;
	}

	bool ValidateHitPayload( ProjectileHitPayload const& payload, std::string const& path, char const* hitName, char const* impactName, bool required, std::string& error )
	{
		if ( ( required || !payload.m_onHitEffects.empty() ) && !ValidateLoadedEffects( payload.m_onHitEffects, path + "." + hitName, error ) )
		{
			return false;
		}
		if ( !GameHitResponse::ValidateKnockbackSettings( payload.m_knockback, error ) )
		{
			error = path + "." + hitName + ": " + error;
			return false;
		}
		if ( !ImpactBehaviorRegistry::ValidateActions( payload.m_onImpactBehaviors, error ) )
		{
			error = path + "." + impactName + ": " + error;
			return false;
		}
		return true;
	}

	bool ValidatePayload( ProjectileBehaviorPayload const& payload, ProjectileFlightMode mode, std::string const& path, std::string& error )
	{
		return ValidateHitPayload( payload.m_outboundHit, path, "OnHit", "OnImpact", true, error )
			&& ValidateHitPayload( payload.m_returnHit, path, "ReturnOnHit", "ReturnOnImpact", mode == ProjectileFlightMode::ReturnToSource, error )
			&& ValidateOptionalCueTag( payload.m_cueTag, error );
	}

	bool ValidateImpactResources( ProjectileHitPayload const& payload, std::string const& path, std::string& error )
	{
		for ( std::size_t index = 0; index < payload.m_onImpactBehaviors.size(); ++index )
		{
			if ( !payload.m_onImpactBehaviors [ index ].m_definition->ValidateResources( error ) )
			{
				error = path + "[" + std::to_string( index + 1 ) + "]: " + error;
				return false;
			}
		}
		return true;
	}

	bool ValidateSelectedPayload( ProjectileBehaviorPayload const& payload, ProjectileFlightMode mode, std::string& error )
	{
		return ValidatePayload( payload, mode, "Selected Projectile", error )
			&& ValidateSelectedCue( payload.m_cueTag, error )
			&& ValidateImpactResources( payload.m_outboundHit, "Projectile.OnImpact", error )
			&& ValidateImpactResources( payload.m_returnHit, "Projectile.ReturnOnImpact", error );
	}

	bool ValidateFlightSettings( ProjectileFlightSettings const& flight, std::string& error )
	{
		if ( flight.m_pierceCount < 0 || flight.m_pierceCount > ProjectileFlightSettings::MAX_PIERCE_COUNT )
		{
			error = "Projectile.pierceCount must be between 0 and " + std::to_string( ProjectileFlightSettings::MAX_PIERCE_COUNT ) + ".";
			return false;
		}
		if ( flight.m_mode == ProjectileFlightMode::Straight )
		{
			return true;
		}
		if ( flight.m_mode != ProjectileFlightMode::ReturnToSource )
		{
			error = "Projectile.flightMode must be Straight or ReturnToSource.";
			return false;
		}
		if ( flight.m_pierceCount > 0 )
		{
			error = "Projectile.pierceCount must be zero in ReturnToSource mode.";
			return false;
		}
		for ( ProjectileFlightField const& field : FLIGHT_FIELDS )
		{
			float const value = flight.*field.m_value;
			if ( !std::isfinite( value ) || value <= 0.f )
			{
				error = std::string( "Projectile." ) + field.m_attribute + " must be finite and positive in ReturnToSource mode.";
				return false;
			}
		}
		return true;
	}

	bool AreFlightSettingsEquivalent( ProjectileFlightSettings const& first, ProjectileFlightSettings const& second )
	{
		if ( first.m_mode != second.m_mode || first.m_pierceCount != second.m_pierceCount )
		{
			return false;
		}
		for ( ProjectileFlightField const& field : FLIGHT_FIELDS )
		{
			if ( first.*field.m_value != second.*field.m_value )
			{
				return false;
			}
		}
		return true;
	}

	bool ReadFlightSettings( tinyxml2::XMLElement const& element, ProjectileFlightSettings& flight, std::string& error )
	{
		if ( char const* text = element.Attribute( "pierceCount" ) )
		{
			std::istringstream input( text );
			input.imbue( std::locale::classic() );
			if ( !( input >> flight.m_pierceCount ) || !( input >> std::ws ).eof() )
			{
				error = "Projectile.pierceCount must contain one whole number.";
				return false;
			}
		}
		char const* mode = element.Attribute( "flightMode" );
		if ( !mode || std::string_view( mode ) == "Straight" )
		{
			return ValidateFlightSettings( flight, error );
		}
		if ( std::string_view( mode ) != "ReturnToSource" )
		{
			error = "Projectile.flightMode must be Straight or ReturnToSource.";
			return false;
		}
		flight.m_mode = ProjectileFlightMode::ReturnToSource;
		for ( ProjectileFlightField const& field : FLIGHT_FIELDS )
		{
			if ( char const* text = element.Attribute( field.m_attribute ) )
			{
				std::istringstream input( text );
				input.imbue( std::locale::classic() );
				if ( !( input >> ( flight.*field.m_value ) ) || !( input >> std::ws ).eof() )
				{
					error = std::string( "Projectile." ) + field.m_attribute + " must contain one finite number.";
					return false;
				}
			}
		}
		return ValidateFlightSettings( flight, error );
	}

	bool ValidateVolleySettings( ProjectileVolleySettings const& volley, ProjectileFlightMode mode, std::string& error )
	{
		for ( ProjectileVolleyCountField const& field : VOLLEY_COUNT_FIELDS )
		{
			int const value = volley.*field.m_value;
			if ( value < 1 || value > MAX_VOLLEY_COUNT )
			{
				error = std::string( "Projectile." ) + field.m_attribute + " must be between 1 and " + std::to_string( MAX_VOLLEY_COUNT ) + ".";
				return false;
			}
		}
		if ( !std::isfinite( volley.m_spreadAngleDegrees ) || volley.m_spreadAngleDegrees < 0.f || volley.m_spreadAngleDegrees > MAX_SPREAD_ANGLE_DEGREES )
		{
			error = "Projectile.spreadAngleDegrees must be finite and between 0 and 180.";
			return false;
		}
		if ( mode == ProjectileFlightMode::ReturnToSource && volley.m_projectileCount > 1 )
		{
			error = "Projectile.projectileCount must be one in ReturnToSource mode.";
			return false;
		}
		return true;
	}

	bool ReadVolleySettings( tinyxml2::XMLElement const& element, ProjectileVolleySettings& volley, ProjectileFlightMode mode, std::string& error )
	{
		for ( ProjectileVolleyCountField const& field : VOLLEY_COUNT_FIELDS )
		{
			if ( char const* text = element.Attribute( field.m_attribute ) )
			{
				std::istringstream input( text );
				input.imbue( std::locale::classic() );
				if ( !( input >> ( volley.*field.m_value ) ) || !( input >> std::ws ).eof() )
				{
					error = std::string( "Projectile." ) + field.m_attribute + " must contain one whole number.";
					return false;
				}
			}
		}
		if ( char const* text = element.Attribute( "spreadAngleDegrees" ) )
		{
			std::istringstream input( text );
			input.imbue( std::locale::classic() );
			if ( !( input >> volley.m_spreadAngleDegrees ) || !( input >> std::ws ).eof() )
			{
				error = "Projectile.spreadAngleDegrees must contain one finite number.";
				return false;
			}
		}
		return ValidateVolleySettings( volley, mode, error );
	}

	bool ReadRequiredText( tinyxml2::XMLElement const& element, char const* attribute, std::string& value, std::string& error )
	{
		char const* text = element.Attribute( attribute );
		if ( !text || !text [ 0 ] )
		{
			error = std::string( element.Name() ) + " requires a non-empty '" + attribute + "' attribute.";
			return false;
		}
		value = text;
		return true;
	}

	bool HasOnlyElementsAndFormatting( tinyxml2::XMLElement const& element )
	{
		for ( tinyxml2::XMLNode const* child = element.FirstChild(); child; child = child->NextSibling() )
		{
			if ( child->ToElement() || child->ToComment() )
			{
				continue;
			}
			if ( !child->ToText() || std::string_view( child->Value() ).find_first_not_of( " \t\r\n" ) != std::string_view::npos )
			{
				return false;
			}
		}
		return true;
	}

	bool ReadHitEffectIds( tinyxml2::XMLElement const& onHit, std::string const& path, bool required, std::vector< std::string >& ids, std::string& error )
	{
		if ( !HasOnlyElementsAndFormatting( onHit ) || ( required && !onHit.FirstChildElement() ) )
		{
			error = path + ( required ? " requires at least one ApplyEffect entry." : " accepts only ApplyEffect entries." );
			return false;
		}
		for ( tinyxml2::XMLElement const* entry = onHit.FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			char const* id = entry->Attribute( "effectId" );
			if ( std::string_view( entry->Name() ) != "ApplyEffect" || !id || !id [ 0 ] || entry->FirstChildElement() || !HasOnlyElementsAndFormatting( *entry ) )
			{
				error = path + ".ApplyEffect[" + std::to_string( ids.size() + 1 ) + "] must be a leaf ApplyEffect with a non-empty effectId.";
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

	bool ResolveHitEffects( std::vector< std::string > const& ids, std::string const& path, std::vector< GameplayEffectDefinition const* >& effects, std::string& error )
	{
		effects.reserve( ids.size() );
		for ( std::size_t index = 0; index < ids.size(); ++index )
		{
			std::string const& id = ids [ index ];
			GameplayEffectDefinition const* effect = FindLoadedEffect( id );
			if ( !effect )
			{
				error = path + ".ApplyEffect[" + std::to_string( index + 1 ) + "] references unknown effect '" + id + "'.";
				return false;
			}
			effects.push_back( effect );
		}
		return true;
	}

	bool ResolveCue( std::string const& name, GameplayTag& cueTag, std::string& error )
	{
		if ( name.empty() )
		{
			return true;
		}
		cueTag = GameplayTagManager::Get().RequestTag( name );
		if ( !cueTag.IsValid() )
		{
			error = "Unknown Projectile cue tag: " + name;
			return false;
		}
		return true;
	}

	bool ReadCueText( tinyxml2::XMLElement const& element, bool required, std::string& cue, std::string& error )
	{
		char const* text = element.Attribute( "cueTag" );
		if ( !text )
		{
			if ( required )
			{
				error = std::string( element.Name() ) + " requires cueTag; use an empty value for no cue.";
				return false;
			}
			return true;
		}
		if ( text [ 0 ] && std::string_view( text ).compare( 0, 12, "GameplayCue." ) != 0 )
		{
			error = std::string( element.Name() ) + ".cueTag must name a GameplayCue.* tag or be empty.";
			return false;
		}
		cue = text;
		return true;
	}

	std::string GetOverridePath( std::size_t index )
	{
		return "Projectile.ElementOverrides.Element[" + std::to_string( index + 1 ) + "]";
	}

	tinyxml2::XMLElement const& GetImpactList( tinyxml2::XMLElement const& element, tinyxml2::XMLDocument& document )
	{
		if ( std::string_view( element.Name() ) == "OnImpact" )
		{
			return element;
		}
		auto* list = element.DeepClone( &document )->ToElement();
		list->SetName( "OnImpact" );
		document.InsertEndChild( list );
		return *list;
	}

	bool ReadHitPayloadXml( tinyxml2::XMLElement const& element, std::string const& path, char const* hitName, char const* impactName, bool required, ProjectileHitPayloadXml& xml, std::string& error )
	{
		tinyxml2::XMLElement const* onHit = element.FirstChildElement( hitName );
		std::string const hitPath = path + "." + hitName;
		if ( ( !onHit && required ) || ( onHit && onHit->NextSiblingElement( hitName ) ) )
		{
			error = hitPath + ( required ? " requires exactly one wrapper." : " accepts at most one wrapper." );
			return false;
		}
		if ( onHit && !ReadHitEffectIds( *onHit, hitPath, required, xml.m_effectIds, error ) )
		{
			return false;
		}
		if ( onHit && !GameHitResponse::ReadKnockbackSettings( *onHit, xml.m_knockback, error ) )
		{
			error = hitPath + ": " + error;
			return false;
		}
		xml.m_onImpactXml = element.FirstChildElement( impactName );
		if ( xml.m_onImpactXml )
		{
			std::string const impactPath = path + "." + impactName;
			if ( xml.m_onImpactXml->NextSiblingElement( impactName ) )
			{
				error = impactPath + " accepts at most one wrapper.";
				return false;
			}
			tinyxml2::XMLDocument document;
			if ( !ImpactBehaviorRegistry::ValidateAuthoringList( GetImpactList( *xml.m_onImpactXml, document ), error ) )
			{
				error = impactPath + ": " + error;
				return false;
			}
		}
		return true;
	}

	bool ReadPayloadXml( tinyxml2::XMLElement const& element, std::string const& path, ProjectileFlightMode mode, bool isOverride, ProjectilePayloadXml& xml, std::string& error )
	{
		if ( !HasOnlyElementsAndFormatting( element ) )
		{
			error = path + " accepts only behavior elements and formatting.";
			return false;
		}
		for ( tinyxml2::XMLElement const* child = element.FirstChildElement(); child; child = child->NextSiblingElement() )
		{
			std::string_view const name = child->Name();
			if ( name != "OnHit" && name != "OnImpact" && name != "ReturnOnHit" && name != "ReturnOnImpact" && ( isOverride || name != "ElementOverrides" ) )
			{
				error = path + " has an unexpected child: " + child->Name();
				return false;
			}
		}
		return ReadCueText( element, isOverride, xml.m_cueTag, error )
			&& ReadHitPayloadXml( element, path, "OnHit", "OnImpact", true, xml.m_outboundHit, error )
			&& ReadHitPayloadXml( element, path, "ReturnOnHit", "ReturnOnImpact", mode == ProjectileFlightMode::ReturnToSource, xml.m_returnHit, error );
	}

	bool ReadElementOverridesXml( tinyxml2::XMLElement const& wrapper, ProjectileFlightMode mode, std::vector< ProjectileElementOverrideXml >& overrides, std::string& error )
	{
		if ( !HasOnlyElementsAndFormatting( wrapper ) )
		{
			error = "Projectile.ElementOverrides accepts only Element entries.";
			return false;
		}
		std::set< std::string > requiredTags;
		for ( tinyxml2::XMLElement const* entry = wrapper.FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			if ( std::string_view( entry->Name() ) != "Element" )
			{
				error = "Projectile.ElementOverrides accepts only Element entries.";
				return false;
			}
			if ( entry->Attribute( "effect" ) )
			{
				error = "Projectile Element overrides use OnHit with ApplyEffect entries. Remove the 'effect' attribute.";
				return false;
			}
			ProjectileElementOverrideXml mapping;
			if ( !ReadRequiredText( *entry, "tag", mapping.m_requiredTag, error ) || !ReadPayloadXml( *entry, GetOverridePath( overrides.size() ), mode, true, mapping.m_payload, error ) )
			{
				return false;
			}
			if ( !requiredTags.insert( mapping.m_requiredTag ).second )
			{
				error = "Projectile overrides contain a duplicate required tag: " + mapping.m_requiredTag;
				return false;
			}
			overrides.push_back( std::move( mapping ) );
		}
		return true;
	}

	bool ReadProjectileXml( tinyxml2::XMLElement const& element, ProjectileBehaviorXml& xml, std::string& error )
	{
		if ( !element.Name() || std::string_view( element.Name() ) != "Projectile" )
		{
			error = "Projectile behavior requires a Projectile XML element.";
			return false;
		}
		if ( element.Attribute( "effect" ) )
		{
			error = "Projectile uses OnHit with ApplyEffect entries. Remove the 'effect' attribute.";
			return false;
		}
		if ( !AbilityTriggers::Read( element, SPAWN_SLOT, xml.m_spawn, error ) || !ReadRequiredText( element, "projectileId", xml.m_projectileId, error )
			|| !ReadFlightSettings( element, xml.m_flight, error ) || !ReadVolleySettings( element, xml.m_volley, xml.m_flight.m_mode, error )
			|| !ReadPayloadXml( element, "Projectile", xml.m_flight.m_mode, false, xml.m_payload, error ) )
		{
			return false;
		}
		tinyxml2::XMLElement const* overrides = element.FirstChildElement( "ElementOverrides" );
		if ( !overrides )
		{
			return true;
		}
		if ( overrides->NextSiblingElement( "ElementOverrides" ) )
		{
			error = "Projectile allows at most one ElementOverrides child.";
			return false;
		}
		return ReadElementOverridesXml( *overrides, xml.m_flight.m_mode, xml.m_elementOverrides, error );
	}

	bool ResolveHitPayload( ProjectileHitPayloadXml const& xml, std::string const& path, char const* hitName, char const* impactName, ProjectileHitPayload& payload, std::string& error )
	{
		if ( !ResolveHitEffects( xml.m_effectIds, path + "." + hitName, payload.m_onHitEffects, error ) )
		{
			return false;
		}
		if ( xml.m_onImpactXml )
		{
			tinyxml2::XMLDocument document;
			if ( !ImpactBehaviorRegistry::ReadList( GetImpactList( *xml.m_onImpactXml, document ), payload.m_onImpactBehaviors, error ) )
			{
				error = path + "." + impactName + ": " + error;
				return false;
			}
		}
		payload.m_knockback = xml.m_knockback;
		return true;
	}

	bool ResolvePayload( ProjectilePayloadXml const& xml, std::string const& path, ProjectileBehaviorPayload& payload, std::string& error )
	{
		return ResolveHitPayload( xml.m_outboundHit, path, "OnHit", "OnImpact", payload.m_outboundHit, error )
			&& ResolveHitPayload( xml.m_returnHit, path, "ReturnOnHit", "ReturnOnImpact", payload.m_returnHit, error )
			&& ResolveCue( xml.m_cueTag, payload.m_cueTag, error );
	}

	AbilityBehaviorField BuildOnHitField( char const* group, bool returning = false )
	{
		AbilityBehaviorField effect;
		effect.m_id = "effectId";
		effect.m_label = "Hit effect";
		effect.m_type = AbilityBehaviorFieldType::Text;
		effect.m_xmlAttribute = "effectId";
		effect.m_choiceSource = AbilityBehaviorChoices::Effects;

		AbilityBehaviorField onHit;
		onHit.m_id = returning ? "returnOnHit" : "onHit";
		onHit.m_label = returning ? "Return direct effects" : "Direct effects";
		onHit.m_group = group;
		onHit.m_entryLabelFieldId = "effectId";
		onHit.m_type = AbilityBehaviorFieldType::Collection;
		onHit.m_xmlElementPath = { returning ? "ReturnOnHit" : "OnHit" };
		onHit.m_entryElement = "ApplyEffect";
		onHit.m_required = !returning;
		onHit.m_minEntries = returning ? 0 : 1;
		onHit.m_children.push_back( std::move( effect ) );
		return onHit;
	}

	AbilityBehaviorField BuildOnImpactField( char const* group, bool returning = false )
	{
		AbilityBehaviorField onImpact;
		onImpact.m_id = returning ? "returnOnImpact" : "onImpact";
		onImpact.m_label = returning ? "Return impact" : "On impact";
		onImpact.m_group = group;
		onImpact.m_type = AbilityBehaviorFieldType::BehaviorList;
		onImpact.m_xmlElementPath = { returning ? "ReturnOnImpact" : "OnImpact" };
		onImpact.m_required = false;
		onImpact.m_minEntries = 0;
		onImpact.m_entryTypes = ImpactBehaviorRegistry::GetEntrySchemas();
		return onImpact;
	}

	void AppendProjectileKnockbackFields( std::vector< AbilityBehaviorField >& fields )
	{
		GameHitResponse::AppendKnockbackFields( fields, { "OnHit" }, "direct." );
		GameHitResponse::AppendKnockbackFields( fields, { "ReturnOnHit" }, "return.", "Return knockback" );
	}

	void AppendFlightFields( std::vector< AbilityBehaviorField >& fields )
	{
		AbilityBehaviorField mode;
		mode.m_id = "flightMode";
		mode.m_label = "Flight mode";
		mode.m_type = AbilityBehaviorFieldType::Text;
		mode.m_xmlAttribute = "flightMode";
		mode.m_required = false;
		mode.m_defaultValue = std::string( "Straight" );
		mode.m_choices = { "Straight", "ReturnToSource" };
		fields.push_back( std::move( mode ) );

		ProjectileFlightSettings const defaults;
		AbilityBehaviorField pierceCount;
		pierceCount.m_id = "pierceCount";
		pierceCount.m_label = "Pierce count";
		pierceCount.m_type = AbilityBehaviorFieldType::Int;
		pierceCount.m_xmlAttribute = "pierceCount";
		pierceCount.m_required = false;
		pierceCount.m_defaultValue = defaults.m_pierceCount;
		pierceCount.m_minValue = 0.0;
		pierceCount.m_maxValue = ProjectileFlightSettings::MAX_PIERCE_COUNT;
		fields.push_back( std::move( pierceCount ) );

		for ( ProjectileFlightField const& field : FLIGHT_FIELDS )
		{
			AbilityBehaviorField number;
			number.m_id = field.m_attribute;
			number.m_label = field.m_label;
			number.m_type = AbilityBehaviorFieldType::Float;
			number.m_xmlAttribute = field.m_attribute;
			number.m_required = false;
			number.m_defaultValue = defaults.*field.m_value;
			number.m_unit = field.m_unit;
			fields.push_back( std::move( number ) );
		}
	}

	void AppendVolleyFields( std::vector< AbilityBehaviorField >& fields )
	{
		ProjectileVolleySettings const defaults;
		for ( ProjectileVolleyCountField const& field : VOLLEY_COUNT_FIELDS )
		{
			AbilityBehaviorField number;
			number.m_id = field.m_attribute;
			number.m_label = field.m_label;
			number.m_type = AbilityBehaviorFieldType::Int;
			number.m_xmlAttribute = field.m_attribute;
			number.m_required = false;
			number.m_defaultValue = defaults.*field.m_value;
			number.m_minValue = 1.0;
			number.m_maxValue = MAX_VOLLEY_COUNT;
			fields.push_back( std::move( number ) );
		}

		AbilityBehaviorField spread;
		spread.m_id = "spreadAngleDegrees";
		spread.m_label = "Spread angle";
		spread.m_type = AbilityBehaviorFieldType::Float;
		spread.m_xmlAttribute = "spreadAngleDegrees";
		spread.m_required = false;
		spread.m_defaultValue = defaults.m_spreadAngleDegrees;
		spread.m_minValue = 0.0;
		spread.m_maxValue = MAX_SPREAD_ANGLE_DEGREES;
		spread.m_unit = "deg";
		fields.push_back( std::move( spread ) );
	}

	std::vector< AbilityBehaviorField > BuildProjectileFields()
	{
		std::vector< AbilityBehaviorField > fields;
		fields.reserve( 29 );

		AbilityBehaviorField projectile;
		projectile.m_id = "projectileId";
		projectile.m_label = "Projectile resource";
		projectile.m_type = AbilityBehaviorFieldType::Text;
		projectile.m_xmlAttribute = "projectileId";
		projectile.m_choiceSource = AbilityBehaviorChoices::Projectiles;
		fields.push_back( std::move( projectile ) );

		AppendFlightFields( fields );
		AppendVolleyFields( fields );

		AbilityBehaviorField cue;
		cue.m_id = "cueTag";
		cue.m_label = "Flight cue";
		cue.m_type = AbilityBehaviorFieldType::Text;
		cue.m_xmlAttribute = "cueTag";
		cue.m_required = false;
		cue.m_allowEmpty = true;
		cue.m_defaultValue = std::string();
		cue.m_choiceSource = AbilityBehaviorChoices::ActorCues;
		fields.push_back( std::move( cue ) );

		fields.push_back( BuildOnHitField( "Hit effects" ) );
		fields.push_back( BuildOnImpactField( "Hit effects" ) );
		fields.push_back( BuildOnHitField( "Return effects", true ) );
		fields.push_back( BuildOnImpactField( "Return effects", true ) );
		AppendProjectileKnockbackFields( fields );
		AbilityTriggers::AppendFields( fields, SPAWN_SLOT );

		AbilityBehaviorField requiredTag;
		requiredTag.m_id = "tag";
		requiredTag.m_label = "Required tag";
		requiredTag.m_type = AbilityBehaviorFieldType::Text;
		requiredTag.m_xmlAttribute = "tag";
		requiredTag.m_choiceSource = AbilityBehaviorChoices::GameplayTags;

		AbilityBehaviorField overrideCue;
		overrideCue.m_id = "cueTag";
		overrideCue.m_label = "Flight cue";
		overrideCue.m_type = AbilityBehaviorFieldType::Text;
		overrideCue.m_xmlAttribute = "cueTag";
		overrideCue.m_allowEmpty = true;
		overrideCue.m_defaultValue = std::string();
		overrideCue.m_choiceSource = AbilityBehaviorChoices::ActorCues;

		AbilityBehaviorField overrides;
		overrides.m_id = "elementOverrides";
		overrides.m_label = "Source overrides";
		overrides.m_entryLabelFieldId = "tag";
		overrides.m_uniqueEntryFieldId = "tag";
		overrides.m_type = AbilityBehaviorFieldType::Collection;
		overrides.m_xmlElementPath = { "ElementOverrides" };
		overrides.m_required = false;
		overrides.m_entryElement = "Element";
		overrides.m_minEntries = 0;
		overrides.m_children.reserve( 14 );
		overrides.m_children.push_back( std::move( requiredTag ) );
		overrides.m_children.push_back( BuildOnHitField( "" ) );
		overrides.m_children.push_back( BuildOnImpactField( "" ) );
		overrides.m_children.push_back( std::move( overrideCue ) );
		overrides.m_children.push_back( BuildOnHitField( RETURN_FLIGHT_GROUP, true ) );
		overrides.m_children.push_back( BuildOnImpactField( RETURN_FLIGHT_GROUP, true ) );
		AppendProjectileKnockbackFields( overrides.m_children );
		fields.push_back( std::move( overrides ) );
		return fields;
	}

	bool ProjectileBehaviorDefinition::ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
	{
		error.clear();
		ProjectileBehaviorXml xml;
		return ReadProjectileXml( element, xml, error );
	}

	bool ProjectileBehaviorDefinition::Validate( std::string& error ) const
	{
		error.clear();
		if ( m_projectileId.empty() )
		{
			error = "Projectile requires a non-empty projectileId.";
			return false;
		}
		if ( !ValidateFlightSettings( m_flight, error ) || !ValidateVolleySettings( m_volley, m_flight.m_mode, error )
			|| !ValidatePayload( m_payload, m_flight.m_mode, "Projectile", error ) )
		{
			return false;
		}
		std::set< int > requiredTags;
		for ( std::size_t index = 0; index < m_elementOverrides.size(); ++index )
		{
			ProjectileElementOverrideData const& mapping = m_elementOverrides [ index ];
			std::string name;
			if ( !TryGetRegisteredTagName( mapping.m_requiredTag, name ) )
			{
				error = "Projectile override requires a registered source tag.";
				return false;
			}
			if ( !requiredTags.insert( mapping.m_requiredTag.m_id ).second )
			{
				error = "Projectile overrides contain a duplicate required tag: " + name;
				return false;
			}
			if ( !ValidatePayload( mapping.m_payload, m_flight.m_mode, GetOverridePath( index ), error ) )
			{
				return false;
			}
		}
		return true;
	}

	bool ProjectileBehaviorDefinition::ReadFromXml( tinyxml2::XMLElement const& element, std::string& error )
	{
		error.clear();
		ProjectileBehaviorXml xml;
		if ( !ReadProjectileXml( element, xml, error ) )
		{
			return false;
		}
		ProjectileBehaviorDefinition candidate;
		candidate.m_spawn = std::move( xml.m_spawn );
		candidate.m_projectileId = std::move( xml.m_projectileId );
		candidate.m_flight = xml.m_flight;
		candidate.m_volley = xml.m_volley;
		if ( !ResolvePayload( xml.m_payload, "Projectile", candidate.m_payload, error ) )
		{
			return false;
		}
		candidate.m_elementOverrides.reserve( xml.m_elementOverrides.size() );
		for ( std::size_t index = 0; index < xml.m_elementOverrides.size(); ++index )
		{
			ProjectileElementOverrideXml const& entry = xml.m_elementOverrides [ index ];
			ProjectileElementOverrideData mapping;
			mapping.m_requiredTag = GameplayTagManager::Get().RequestTag( entry.m_requiredTag );
			if ( !mapping.m_requiredTag.IsValid() )
			{
				error = "Projectile override references an unregistered source tag: " + entry.m_requiredTag;
				return false;
			}
			if ( !ResolvePayload( entry.m_payload, GetOverridePath( index ), mapping.m_payload, error ) )
			{
				return false;
			}
			candidate.m_elementOverrides.push_back( std::move( mapping ) );
		}
		if ( !candidate.Validate( error ) )
		{
			return false;
		}
		m_spawn = std::move( candidate.m_spawn );
		m_projectileId = std::move( candidate.m_projectileId );
		m_flight = candidate.m_flight;
		m_volley = candidate.m_volley;
		m_payload = std::move( candidate.m_payload );
		m_elementOverrides = std::move( candidate.m_elementOverrides );
		return true;
	}

	bool ProjectileBehaviorDefinition::IsEquivalent( AbilityBehaviorDefinition const& other ) const
	{
		auto const* projectile = dynamic_cast< ProjectileBehaviorDefinition const* >( &other );
		if ( !projectile || m_spawn != projectile->m_spawn || m_projectileId != projectile->m_projectileId || !AreFlightSettingsEquivalent( m_flight, projectile->m_flight )
			|| !( m_volley == projectile->m_volley ) || !m_payload.IsEquivalent( projectile->m_payload ) || m_elementOverrides.size() != projectile->m_elementOverrides.size() )
		{
			return false;
		}
		for ( std::size_t index = 0; index < m_elementOverrides.size(); ++index )
		{
			ProjectileElementOverrideData const& mapping = m_elementOverrides [ index ];
			ProjectileElementOverrideData const& otherMapping = projectile->m_elementOverrides [ index ];
			if ( mapping.m_requiredTag != otherMapping.m_requiredTag || !mapping.m_payload.IsEquivalent( otherMapping.m_payload ) )
			{
				return false;
			}
		}
		return true;
	}

	void ProjectileBehaviorDefinition::CollectAnimationEvents( std::vector< std::string >& events ) const
	{
		AbilityTriggers::CollectEvents( m_spawn, events );
	}

	AbilityBehaviorTimelineDescription ProjectileBehaviorDefinition::DescribeTimeline() const
	{
		AbilityBehaviorTimelineDescription description;
		description.m_markers.push_back( AbilityTriggers::DescribeMarker( SPAWN_SLOT, m_spawn, PROJECTILE_SPAWN_TOKEN ) );
		return description;
	}

	bool ProjectileBehaviorDefinition::BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const
	{
		if ( !Validate( error ) )
		{
			return false;
		}
		std::vector< AbilityBehaviorTimedEvent > points;
		double spawn = 0.0;
		if ( !AbilityTriggers::AppendPoint( m_spawn, animation, PROJECTILE_SPAWN_TOKEN, points, spawn, error ) )
		{
			return false;
		}
		timedEvents.swap( points );
		return true;
	}

	ProjectileBehaviorPayload const& ProjectileBehaviorDefinition::ResolveForSource( AbilitySystemComponent const& source ) const
	{
		for ( ProjectileElementOverrideData const& mapping : m_elementOverrides )
		{
			if ( source.HasTag( mapping.m_requiredTag ) )
			{
				return mapping.m_payload;
			}
		}
		return m_payload;
	}

	ProjectileDefinition const* FindProjectileDefinition( std::string const& id )
	{
		for ( ProjectileDefinition const* definition : ProjectileDefinition::s_definitions )
		{
			if ( definition && definition->m_id == id )
			{
				return definition;
			}
		}
		return nullptr;
	}

	bool ValidateProjectileResources( ProjectileDefinition const& definition, ProjectileFlightMode mode, std::string& error )
	{
		if ( mode == ProjectileFlightMode::Straight && ( !std::isfinite( definition.m_speed ) || definition.m_speed <= 0.f
			|| !std::isfinite( definition.m_duration ) || definition.m_duration <= 0.f || !std::isfinite( definition.m_collisionRadius ) || definition.m_collisionRadius <= 0.f ) )
		{
			error = "Projectile speed, duration and collision radius must be finite and positive.";
			return false;
		}
		if ( !g_engine || ( definition.m_visualType == ProjectileVisualType::MESH && !g_engine->m_modelAssets ) )
		{
			error = "Projectile spawning requires initialized game resources.";
			return false;
		}
		if ( definition.m_visualType == ProjectileVisualType::MESH )
		{
			auto const mesh = StaticMeshDefinition::s_definitions.find( definition.m_staticMeshId );
			if ( mesh == StaticMeshDefinition::s_definitions.end() || !mesh->second )
			{
				error = "Projectile static mesh definition is not loaded: " + definition.m_staticMeshId;
				return false;
			}
			StaticMeshDefinition const& meshDefinition = *mesh->second;
			if ( meshDefinition.m_filePath.empty() || meshDefinition.m_axes.find( "x" ) == meshDefinition.m_axes.end() || meshDefinition.m_axes.find( "y" ) == meshDefinition.m_axes.end() || meshDefinition.m_axes.find( "z" ) == meshDefinition.m_axes.end() )
			{
				error = "Projectile static mesh requires a file path and x, y and z axes.";
				return false;
			}
		}
		return true;
	}

	bool ProjectileBehaviorDefinition::ValidateResources( std::string& error ) const
	{
		if ( !Validate( error ) )
		{
			return false;
		}
		ProjectileDefinition const* projectile = FindProjectileDefinition( m_projectileId );
		if ( !projectile )
		{
			error = "Projectile definition is not loaded: " + m_projectileId;
			return false;
		}
		if ( !ValidateProjectileResources( *projectile, m_flight.m_mode, error ) || !ValidateSelectedPayload( m_payload, m_flight.m_mode, error ) )
		{
			return false;
		}
		for ( std::size_t index = 0; index < m_elementOverrides.size(); ++index )
		{
			ProjectileElementOverrideData const& mapping = m_elementOverrides [ index ];
			if ( !ValidateSelectedPayload( mapping.m_payload, m_flight.m_mode, error ) )
			{
				error = "Projectile override #" + std::to_string( index + 1 ) + ": " + error;
				return false;
			}
		}
		return true;
	}

	Character* ResolveLivingSource( AbilityBehaviorContext const& context )
	{
		if ( !context.m_source.IsValid() || !context.m_game.m_clock )
		{
			return nullptr;
		}
		AbilitySystemComponent* asc = context.m_ability.m_ownerASC;
		Character* source = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_source ) );
		if ( !source || source->m_game != &context.m_game || source->m_handle != context.m_source || !asc || source->GetAbilitySystemComponent() != asc || asc->GetOwner() != source || source->IsDead() )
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

	ProjectileBehaviorRuntime::ProjectileBehaviorRuntime( std::shared_ptr< ProjectileBehaviorDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) )
	{
	}

	ProjectileBehaviorRuntime::~ProjectileBehaviorRuntime()
	{
		Stop( AbilityBehaviorStopReason::SourceDestroyed );
	}

	ProjectileBehaviorDefinition const& ProjectileBehaviorRuntime::GetProjectileBehaviorDefinition() const
	{
		return static_cast< ProjectileBehaviorDefinition const& >( *GetDefinition() );
	}

	bool ProjectileBehaviorRuntime::Prepare( AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_prepared || m_stopped )
		{
			error = "Each Projectile runtime can prepare only one cast.";
			return false;
		}
		Character* source = ResolveLivingSource( context );
		if ( !context.m_isCurrentCast || !source )
		{
			error = "Projectile requires a living source, a game clock and a cast validity callback.";
			return false;
		}
		ProjectileBehaviorDefinition const& definition = GetProjectileBehaviorDefinition();
		std::vector< AbilityBehaviorTimedEvent > timeline;
		if ( !definition.BuildTimeline( context.m_animation, timeline, error ) )
		{
			return false;
		}
		ProjectileDefinition const* projectile = FindProjectileDefinition( definition.m_projectileId );
		if ( !projectile )
		{
			error = "Projectile definition is not loaded: " + definition.m_projectileId;
			return false;
		}
		if ( !ValidateProjectileResources( *projectile, definition.m_flight.m_mode, error ) )
		{
			return false;
		}
		ProjectileBehaviorPayload const& payload = definition.ResolveForSource( *source->GetAbilitySystemComponent() );
		if ( !ValidateSelectedPayload( payload, definition.m_flight.m_mode, error ) )
		{
			return false;
		}
		m_projectileDefinition = projectile;
		m_source = context.m_source;
		m_sourceASC = source->GetAbilitySystemComponent();
		m_prepared = true;
		return true;
	}

	bool ProjectileBehaviorRuntime::IsCurrentCast( AbilityBehaviorContext const& context ) const
	{
		return m_prepared && !m_stopped && context.m_source == m_source && context.m_isCurrentCast && context.m_isCurrentCast() && context.m_ability.m_isActive;
	}

	bool ProjectileBehaviorRuntime::ResolveCurrentSource( AbilityBehaviorContext const& context, Character*& source, std::string& error ) const
	{
		source = nullptr;
		if ( !IsCurrentCast( context ) )
		{
			return true;
		}
		source = ResolveLivingSource( context );
		if ( !source || source->GetAbilitySystemComponent() != m_sourceASC )
		{
			error = "The Projectile source is no longer alive or no longer owns this running cast.";
			return false;
		}
		return true;
	}

	bool ProjectileBehaviorRuntime::Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_stopped )
		{
			return true;
		}
		if ( !m_prepared || !context.m_isCurrentCast )
		{
			error = "Projectile must be prepared with a cast validity callback before dispatch.";
			return false;
		}
		if ( !IsCurrentCast( context ) || m_spawnAttempted || !AbilityTriggers::IsExecute( signal, PROJECTILE_SPAWN_TOKEN ) )
		{
			return true;
		}
		return ExecuteSpawn( context, error );
	}

	ProjectileDefinition const* ProjectileBehaviorRuntime::ResolveSpawnProjectile( std::string const& id, ProjectileFlightMode mode, std::string& error ) const
	{
		ProjectileDefinition const* projectile = FindProjectileDefinition( id );
		if ( !projectile || projectile != m_projectileDefinition )
		{
			error = "Projectile definition was removed or replaced during the cast.";
			return nullptr;
		}
		return ValidateProjectileResources( *projectile, mode, error ) ? projectile : nullptr;
	}

	bool ProjectileBehaviorRuntime::ExecuteSpawn( AbilityBehaviorContext const& context, std::string& error )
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
		ProjectileBehaviorDefinition const& definition = GetProjectileBehaviorDefinition();
		std::string const projectileId = definition.m_projectileId;
		ProjectileFlightMode const mode = definition.m_flight.m_mode;
		ProjectileDefinition const* projectile = ResolveSpawnProjectile( projectileId, mode, error );
		if ( !projectile )
		{
			return false;
		}
		ProjectileBehaviorPayload const payload = definition.ResolveForSource( *source->GetAbilitySystemComponent() );
		if ( !ValidateSelectedPayload( payload, mode, error ) )
		{
			return false;
		}
		m_spawnAttempted = true;
		ProjectileVolleySettings const volley = definition.m_volley;
		ProjectileLaunchParameters parameters { definition.m_flight, payload.m_outboundHit, payload.m_returnHit, payload.m_cueTag, source };
		Vec3 baseDirection = Vec3::ZERO;
		if ( volley.m_projectileCount > 1 )
		{
			Mat44 const ownerTransform = source->Actor::GetModelToWorldTransform();
			baseDirection = ownerTransform.GetIBasis3D();
			parameters.m_transform = ProjectileLaunchTransform { ownerTransform.TransformPosition3D( source->m_projectileSpawnPoint.m_position ), baseDirection };
			parameters.m_volley = std::make_shared< ProjectileVolleyState >( volley.m_maxDirectHitsPerTarget, volley.m_maxImpactsPerVolley );
		}

		for ( int index = 0; index < volley.m_projectileCount; ++index )
		{
			if ( parameters.m_transform )
			{
				float const fraction = static_cast< float >( index ) / static_cast< float >( volley.m_projectileCount - 1 );
				float const offset = volley.m_spreadAngleDegrees * ( fraction - 0.5f );
				parameters.m_transform->m_direction = offset == 0.f ? baseDirection : baseDirection.GetRotatedAboutZDegrees( offset );
			}
			parameters.m_instigator = source;
			std::string launchError;
			bool const launched = Projectile::Launch( *source, *projectile, parameters, launchError );
			if ( !ResolveCurrentSource( context, source, error ) )
			{
				return false;
			}
			if ( !source )
			{
				error.clear();
				return true;
			}
			if ( !launched )
			{
				error = launchError.empty() ? "Projectile launch failed." : launchError;
				return false;
			}
			if ( index + 1 < volley.m_projectileCount )
			{
				projectile = ResolveSpawnProjectile( projectileId, mode, error );
				if ( !projectile || !ValidateSelectedPayload( payload, mode, error ) )
				{
					return false;
				}
			}
		}
		m_spawned = true;
		return true;
	}

	void ProjectileBehaviorRuntime::Stop( AbilityBehaviorStopReason reason ) noexcept
	{
		( void ) reason;
		m_stopped = true;
		m_projectileDefinition = nullptr;
	}
}

bool RegisterProjectileAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< ProjectileBehaviorDefinition, ProjectileBehaviorRuntime >( "Projectile", "Projectile", BuildProjectileFields(), error );
}
