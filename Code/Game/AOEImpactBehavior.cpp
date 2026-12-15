#include "Game/AOEImpactBehavior.hpp"

#include "Game/AOEExecution.hpp"
#include "Game/ImpactBehaviorRegistry.hpp"

#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <cctype>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
	struct AOEImpactXml
	{
		float m_radius = 2.5f;
		KnockbackSettings m_knockback;
		std::string m_cueName;
		std::vector< std::string > m_effectIds;
	};

	class AOEImpactDefinition final : public ImpactBehaviorDefinition
	{
	public:
		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override;
		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override;
		bool ValidateResources( std::string& error ) const override;
		bool IsEquivalent( ImpactBehaviorDefinition const& other ) const override;
		std::unique_ptr< ImpactBehaviorExecution > Prepare( ImpactBehaviorContext const& context, std::string& error ) const override;

	private:
		float m_radius = 2.5f;
		KnockbackSettings m_knockback;
		std::vector< GameplayEffectDefinition const* > m_effects;
		GameplayTag m_cueTag;
	};

	class AOEImpactExecution final : public ImpactBehaviorExecution
	{
	public:
		AOEImpactExecution( ImpactBehaviorContext const& context, Vec3 const& center, float radius, KnockbackSettings const& knockback, std::vector< GameplayEffectDefinition const* > effects, GameplayTag const& cueTag, std::vector< ActorHandle > targets );
		bool Execute( ImpactBehaviorContext const& context, std::string& error ) override;

	private:
		Game* m_game = nullptr;
		ActorHandle m_source = ActorHandle::INVALID;
		Vec3 m_center = Vec3::ZERO;
		float m_radius = 0.f;
		KnockbackSettings const m_knockback;
		std::vector< GameplayEffectDefinition const* > m_effects;
		GameplayTag m_cueTag;
		std::vector< ActorHandle > m_targets;
		bool m_executed = false;
	};

	bool HasNonWhitespaceText( std::string const& text )
	{
		for ( unsigned char character : text )
		{
			if ( !std::isspace( character ) )
			{
				return true;
			}
		}
		return false;
	}

	bool HasOnlyElementsAndFormatting( tinyxml2::XMLElement const& element )
	{
		for ( tinyxml2::XMLNode const* node = element.FirstChild(); node; node = node->NextSibling() )
		{
			if ( node->ToElement() || node->ToComment() )
			{
				continue;
			}
			tinyxml2::XMLText const* text = node->ToText();
			if ( !text || HasNonWhitespaceText( text->Value() ) )
			{
				return false;
			}
		}
		return true;
	}

	bool ReadAuthoring( tinyxml2::XMLElement const& element, AOEImpactXml& outXml, std::string& error )
	{
		error.clear();
		if ( !element.Name() || std::string( element.Name() ) != "AOE" || !HasOnlyElementsAndFormatting( element ) )
		{
			error = "Impact AOE requires an AOE element containing only behavior data and formatting.";
			return false;
		}
		if ( element.Attribute( "effect" ) || element.Attribute( "effectId" ) )
		{
			error = "Impact AOE effects belong in OnHit / ApplyEffect entries.";
			return false;
		}
		AOEImpactXml candidate;
		if ( element.QueryFloatAttribute( "radius", &candidate.m_radius ) != tinyxml2::XML_SUCCESS || !std::isfinite( candidate.m_radius ) || candidate.m_radius <= 0.f )
		{
			error = "Impact AOE.radius must be a finite number greater than zero.";
			return false;
		}
		if ( !GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error ) )
		{
			return false;
		}
		char const* cue = element.Attribute( "cueTag" );
		if ( cue && cue [ 0 ] )
		{
			candidate.m_cueName = cue;
			if ( candidate.m_cueName.compare( 0, 12, "GameplayCue." ) != 0 || candidate.m_cueName.size() <= 12 )
			{
				error = "Impact AOE.cueTag must be empty or name a GameplayCue.* tag.";
				return false;
			}
		}
		tinyxml2::XMLElement const* onHit = element.FirstChildElement();
		if ( !onHit || std::string( onHit->Name() ) != "OnHit" || onHit->NextSiblingElement() || !onHit->FirstChildElement() || !HasOnlyElementsAndFormatting( *onHit ) )
		{
			error = "Impact AOE requires exactly one non-empty OnHit child.";
			return false;
		}
		for ( tinyxml2::XMLElement const* entry = onHit->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			char const* effectId = entry->Attribute( "effectId" );
			if ( std::string( entry->Name() ) != "ApplyEffect" || entry->FirstChildElement() || !HasOnlyElementsAndFormatting( *entry ) || !effectId || !HasNonWhitespaceText( effectId ) )
			{
				error = "Impact AOE.OnHit.ApplyEffect[" + std::to_string( candidate.m_effectIds.size() + 1 ) + "] requires an effectId and no child elements.";
				return false;
			}
			candidate.m_effectIds.emplace_back( effectId );
		}
		outXml = std::move( candidate );
		return true;
	}

	GameplayEffectDefinition const* FindLoadedEffect( std::string const& id )
	{
		for ( GameplayEffectDefinition const* effect : GameplayEffectDefinition::s_definitions )
		{
			if ( effect && effect->m_id == id )
			{
				return effect;
			}
		}
		return nullptr;
	}

	std::vector< AbilityBehaviorField > BuildAOEImpactFields()
	{
		std::vector< AbilityBehaviorField > fields;
		AbilityBehaviorField radius;
		radius.m_id = "radius";
		radius.m_label = "Radius";
		radius.m_type = AbilityBehaviorFieldType::Float;
		radius.m_xmlAttribute = "radius";
		radius.m_defaultValue = 2.5f;
		radius.m_minValue = static_cast< double >( std::numeric_limits< float >::denorm_min() );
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
		cue.m_required = false;
		cue.m_allowEmpty = true;
		cue.m_defaultValue = std::string( "GameplayCue.VFX.FireAOE" );
		cue.m_choiceSource = AbilityBehaviorChoices::GameplayCues;
		fields.push_back( std::move( cue ) );
		GameHitResponse::AppendKnockbackFields( fields );
		return fields;
	}

	bool AOEImpactDefinition::ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
	{
		AOEImpactXml xml;
		return ReadAuthoring( element, xml, error );
	}

	bool AOEImpactDefinition::ReadFromXml( tinyxml2::XMLElement const& element, std::string& error )
	{
		AOEImpactXml xml;
		if ( !ReadAuthoring( element, xml, error ) )
		{
			return false;
		}
		AOEImpactDefinition candidate;
		candidate.m_radius = xml.m_radius;
		candidate.m_knockback = xml.m_knockback;
		for ( std::size_t index = 0; index < xml.m_effectIds.size(); ++index )
		{
			GameplayEffectDefinition const* effect = FindLoadedEffect( xml.m_effectIds [ index ] );
			if ( !effect )
			{
				error = "Impact AOE.OnHit.ApplyEffect[" + std::to_string( index + 1 ) + "] references unknown effect: " + xml.m_effectIds [ index ];
				return false;
			}
			candidate.m_effects.push_back( effect );
		}
		if ( !xml.m_cueName.empty() )
		{
			candidate.m_cueTag = GameplayTagManager::Get().RequestTag( xml.m_cueName );
			if ( !candidate.m_cueTag.IsValid() )
			{
				error = "Impact AOE references an unregistered cue tag: " + xml.m_cueName;
				return false;
			}
		}
		if ( !AOEExecution::ValidatePayload( candidate.m_radius, candidate.m_effects, candidate.m_cueTag, false, error ) )
		{
			return false;
		}
		m_radius = candidate.m_radius;
		m_knockback = candidate.m_knockback;
		m_effects = std::move( candidate.m_effects );
		m_cueTag = candidate.m_cueTag;
		return true;
	}

	bool AOEImpactDefinition::ValidateResources( std::string& error ) const
	{
		return GameHitResponse::ValidateKnockbackSettings( m_knockback, error ) && AOEExecution::ValidateResources( m_radius, m_effects, m_cueTag, false, error );
	}

	bool AOEImpactDefinition::IsEquivalent( ImpactBehaviorDefinition const& other ) const
	{
		auto const* aoe = dynamic_cast< AOEImpactDefinition const* >( &other );
		return aoe && m_radius == aoe->m_radius && m_knockback == aoe->m_knockback && m_effects == aoe->m_effects && m_cueTag == aoe->m_cueTag;
	}

	std::unique_ptr< ImpactBehaviorExecution > AOEImpactDefinition::Prepare( ImpactBehaviorContext const& context, std::string& error ) const
	{
		error.clear();
		Character* source = ResolveImpactSource( context );
		Vec3 const center( context.m_impactPosition.x, context.m_impactPosition.y, context.m_targetPositionAtImpact.z );
		if ( !source || !std::isfinite( center.x ) || !std::isfinite( center.y ) || !std::isfinite( center.z ) )
		{
			error = "Impact AOE requires a registered source and a finite captured hit position.";
			return nullptr;
		}
		if ( !ValidateResources( error ) )
		{
			return nullptr;
		}
		std::vector< ActorHandle > targets = AOEExecution::SnapshotTargets( context.m_game, *source, center, m_radius );
		return std::make_unique< AOEImpactExecution >( context, center, m_radius, m_knockback, m_effects, m_cueTag, std::move( targets ) );
	}

	AOEImpactExecution::AOEImpactExecution( ImpactBehaviorContext const& context, Vec3 const& center, float radius, KnockbackSettings const& knockback, std::vector< GameplayEffectDefinition const* > effects, GameplayTag const& cueTag, std::vector< ActorHandle > targets )
		: m_game( &context.m_game ), m_source( context.m_source ), m_center( center ), m_radius( radius ), m_knockback( knockback ), m_effects( std::move( effects ) ), m_cueTag( cueTag ), m_targets( std::move( targets ) )
	{
	}

	bool AOEImpactExecution::Execute( ImpactBehaviorContext const& context, std::string& error )
	{
		error.clear();
		if ( m_executed )
		{
			return true;
		}
		if ( m_game != &context.m_game || m_source != context.m_source )
		{
			error = "Impact AOE execution does not match its prepared source and game.";
			return false;
		}
		m_executed = true;
		AOESourceResolver const resolver = [ &context ] ( Character*& source, std::string& sourceError )
			{
				sourceError.clear();
				source = ResolveImpactSource( context );
				return true;
			};
		return AOEExecution::Execute( context.m_game, m_center, m_radius, m_effects, m_cueTag, m_targets, resolver, context.m_effectCauser, error, m_knockback );
	}
}

bool RegisterAOEImpactBehavior( std::string& error )
{
	return ImpactBehaviorRegistry::Register< AOEImpactDefinition >( "AOE", "AOE", BuildAOEImpactFields(), error );
}
