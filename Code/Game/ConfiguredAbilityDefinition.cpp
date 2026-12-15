#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"

#include "Engine/Core/ErrorWarningAssert.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <charconv>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

bool AbilityActionDefinition::IsEquivalent( AbilityActionDefinition const& other ) const
{
	if ( m_descriptor != other.m_descriptor )
	{
		return false;
	}
	if ( !m_definition || !other.m_definition )
	{
		return m_definition == other.m_definition;
	}
	return m_definition == other.m_definition || m_definition->IsEquivalent( *other.m_definition );
}

bool AbilityActionDefinition::operator==( AbilityActionDefinition const& other ) const
{
	return IsEquivalent( other );
}

bool AbilityActionDefinition::operator!=( AbilityActionDefinition const& other ) const
{
	return !IsEquivalent( other );
}

bool ConfiguredAbilityDefinition::ValidateActions( std::vector< AbilityActionDefinition > const& actions, std::string& error )
{
	error.clear();
	if ( actions.empty() )
	{
		error = "Configured ability requires at least one behavior.";
		return false;
	}
	std::set< std::string > groups;
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		AbilityActionDefinition const& action = actions [ index ];
		std::string const prefix = "Behavior #" + std::to_string( index + 1 ) + ": ";
		if ( !action.m_descriptor || !action.m_definition || AbilityBehaviorRegistry::Find( action.m_descriptor->GetTypeName() ) != action.m_descriptor )
		{
			error = prefix + "definition and registered descriptor are required.";
			return false;
		}
		if ( !action.m_descriptor->MatchesDefinition( *action.m_definition ) )
		{
			error = prefix + "definition data does not match its registered behavior type.";
			return false;
		}
		bool const requiresDyingSource = action.m_descriptor->RequiresDyingSource();
		if ( action.m_definition->RequiresDyingSource() != requiresDyingSource )
		{
			error = prefix + "dying-source requirement differs from its registered type.";
			return false;
		}
		if ( actions.size() != 1 && requiresDyingSource )
		{
			error = prefix + "a dying-only behavior must be the sole action.";
			return false;
		}
		std::string const& group = action.m_descriptor->GetExclusiveGroup();
		if ( action.m_definition->GetExclusiveGroup() != std::string_view( group ) )
		{
			error = prefix + "exclusive group differs from its registered type.";
			return false;
		}
		if ( !group.empty() && !groups.insert( group ).second )
		{
			error = prefix + "only one behavior in exclusive group '" + group + "' is allowed.";
			return false;
		}
	}
	return true;
}

bool ConfiguredAbilityDefinition::ParseActions( XmlElement const& abilityElement, std::vector< AbilityActionDefinition >& actions, std::string& error )
{
	error.clear();
	XmlElement const* list = abilityElement.FirstChildElement( "Actions" );
	if ( !list || list->NextSiblingElement( "Actions" ) || !list->FirstChildElement() )
	{
		error = "Expected exactly one non-empty Actions element.";
		return false;
	}
	std::vector< AbilityActionDefinition > candidate;
	for ( XmlElement const* element = list->FirstChildElement(); element; element = element->NextSiblingElement() )
	{
		std::string const type = element->Name() ? element->Name() : "";
		AbilityBehaviorDescriptor const* descriptor = AbilityBehaviorRegistry::Find( type );
		if ( !descriptor )
		{
			error = "Behavior #" + std::to_string( candidate.size() + 1 ) + ": type is not registered: " + type;
			return false;
		}
		AbilityActionDefinition action;
		action.m_descriptor = descriptor;
		if ( !descriptor->ReadDefinition( *element, action.m_definition, error ) )
		{
			error = "Behavior #" + std::to_string( candidate.size() + 1 ) + ": " + error;
			return false;
		}
		tinyxml2::XMLPrinter printer;
		element->Accept( &printer );
		action.m_sourceXml = printer.CStr();
		candidate.push_back( std::move( action ) );
	}
	if ( !ValidateActions( candidate, error ) )
	{
		return false;
	}
	actions.swap( candidate );
	return true;
}

bool ConfiguredAbilityDefinition::RequiresDyingSource() const noexcept
{
	return m_actions.size() == 1 && m_actions.front().m_definition && m_actions.front().m_definition->RequiresDyingSource();
}

bool ConfiguredAbilityDefinition::RequiresTarget() const noexcept
{
	for ( AbilityActionDefinition const& action : m_actions )
	{
		if ( action.m_definition && action.m_definition->RequiresTarget() )
		{
			return true;
		}
	}
	return false;
}

bool ConfiguredAbilityDefinition::ReplacesMovementCommand() const noexcept
{
	for ( AbilityActionDefinition const& action : m_actions )
	{
		if ( action.m_definition && action.m_definition->ReplacesMovementCommand() )
		{
			return true;
		}
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
bool ConfiguredAbilityDefinition::AllowsAutoCast() const noexcept
{
	return m_allowAutoCast && !ReplacesMovementCommand();
}

std::optional< float > ConfiguredAbilityDefinition::GetStartFacingToleranceDegrees() const noexcept
{
	std::optional< float > smallest;
	for ( AbilityActionDefinition const& action : m_actions )
	{
		if ( !action.m_definition || !action.m_descriptor || !action.m_descriptor->MatchesDefinition( *action.m_definition ) )
		{
			continue;
		}
		std::optional< float > const tolerance = action.m_definition->GetStartFacingToleranceDegrees();
		if ( tolerance && std::isfinite( *tolerance ) && *tolerance >= 0.f && *tolerance <= 180.f && ( !smallest || *tolerance < *smallest ) )
		{
			smallest = tolerance;
		}
	}
	return smallest;
}

bool ConfiguredAbilityDefinition::IsValidAnimationPlaybackRate( double rate ) noexcept
{
	return std::isfinite( rate ) && rate >= 0.1 && rate <= 4.0;
}

//-----------------------------------------------------------------------------------------------
void ConfiguredAbilityDefinition::LoadFromXmlElement( XmlElement const& element )
{
	std::vector< AbilityActionDefinition > actions;
	std::string error;
	bool const validActions = ParseActions( element, actions, error );
	GUARANTEE_OR_DIE( validActions, "Configured ability: " + error );
	GUARANTEE_OR_DIE( ParseXmlAttribute( element, "type", "" ) == "Configured", "ConfiguredAbilityDefinition requires type=Configured" );
	GUARANTEE_OR_DIE( element.Attribute( "effect" ) == nullptr, "Configured abilities specify effects inside Actions, not on the ability root" );
	GameplayAbilityDefinition::LoadFromXmlElement( element );
	GUARANTEE_OR_DIE( !m_animationTrigger.empty(), "Configured ability requires one animationTrigger" );
	GUARANTEE_OR_DIE( std::isfinite( m_cooldownDuration ) && m_cooldownDuration >= 0.f, "Configured ability cooldown must be finite and non-negative" );
	GUARANTEE_OR_DIE( m_cooldownDuration == 0.f || m_cooldownTag.IsValid(), "Configured ability with a cooldown requires a registered cooldownTag" );

	double playbackRate = 1.0;
	if ( char const* rateText = element.Attribute( "animationPlaybackRate" ) )
	{
		char const* end = rateText + std::string_view( rateText ).size();
		auto const parsed = std::from_chars( rateText, end, playbackRate );
		GUARANTEE_OR_DIE( parsed.ec == std::errc{} && parsed.ptr == end && IsValidAnimationPlaybackRate( playbackRate ), "Configured ability animationPlaybackRate must be a finite number from 0.1 through 4.0" );
	}
	m_animationPlaybackRate = static_cast< float >( playbackRate );
	m_useAttackSpeed = ParseXmlAttribute( element, "useAttackSpeed", false );

	m_allowAutoCast = true;
	if ( char const* text = element.Attribute( "allowAutoCast" ) )
	{
		std::string_view const value( text );
		GUARANTEE_OR_DIE( value == "true" || value == "false" || value == "1" || value == "0", "Configured ability allowAutoCast must be true, false, 1 or 0" );
		m_allowAutoCast = value == "true" || value == "1";
	}

	m_allowMovementWhileCasting = false;
	if ( char const* text = element.Attribute( "allowMovementWhileCasting" ) )
	{
		std::string_view const value( text );
		GUARANTEE_OR_DIE( value == "true" || value == "false" || value == "1" || value == "0", "Configured ability allowMovementWhileCasting must be true, false, 1 or 0" );
		m_allowMovementWhileCasting = value == "true" || value == "1";
	}
	m_actions.swap( actions );
}
