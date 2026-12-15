#include "Game/AbilityAssetLoader.hpp"
#include "Game/AbilityAssetLibrary.hpp"

#include "Engine/AbilitySystem/AbilitySystem.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <string_view>
#include <system_error>
#include <vector>

//-----------------------------------------------------------------------------------------------
static bool IsAssetCooldownTag( std::string_view tag )
{
	constexpr std::string_view prefix = "Cooldown.";
	if ( tag.substr( 0, prefix.size() ) != prefix )
	{
		return false;
	}
	bool emptySegment = true;
	for ( std::size_t index = prefix.size(); index < tag.size(); ++index )
	{
		char const character = tag [ index ];
		if ( character == '.' )
		{
			if ( emptySegment )
			{
				return false;
			}
			emptySegment = true;
			continue;
		}
		if ( !( character >= 'A' && character <= 'Z' ) && !( character >= 'a' && character <= 'z' ) &&
			 !( character >= '0' && character <= '9' ) && character != '_' )
		{
			return false;
		}
		emptySegment = false;
	}
	return !emptySegment;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAssetNumber( tinyxml2::XMLElement const& element, char const* name, double minimum, double maximum, double& value, std::string& error )
{
	char const* text = element.Attribute( name );
	if ( !text )
	{
		return true;
	}
	char const* end = text + std::string_view( text ).size();
	auto const parsed = std::from_chars( text, end, value );
	if ( parsed.ec != std::errc {} || parsed.ptr != end || !std::isfinite( value ) || value < minimum || value > maximum )
	{
		error = std::string( name ) + " must be a finite number in its supported range.";
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateAssetBool( tinyxml2::XMLElement const& element, char const* name, std::string& error )
{
	char const* text = element.Attribute( name );
	if ( !text )
	{
		return true;
	}
	std::string_view const value( text );
	if ( value != "true" && value != "false" && value != "1" && value != "0" )
	{
		error = std::string( name ) + " must be true, false, 1 or 0.";
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateAssetDefinition( tinyxml2::XMLElement const& element, std::string& cooldown, std::string& error )
{
	char const* animation = element.Attribute( "animationTrigger" );
	if ( !animation || std::string_view( animation ).find_first_not_of( " \t\r\n" ) == std::string_view::npos )
	{
		error = "An ability asset requires one animationTrigger.";
		return false;
	}
	if ( element.Attribute( "effect" ) )
	{
		error = "Configured abilities specify effects inside Actions, not on the ability root.";
		return false;
	}
	tinyxml2::XMLElement const* actions = element.FirstChildElement( "Actions" );
	if ( !actions || actions->NextSiblingElement( "Actions" ) || !actions->FirstChildElement() )
	{
		error = "Expected exactly one non-empty Actions element.";
		return false;
	}
	double duration = 0.0;
	double playback = 1.0;
	double range    = 0.0;
	double radius   = 0.0;
	double const maximum = std::numeric_limits< float >::max();
	if ( !ReadAssetNumber( element, "cooldownDuration", 0.0, maximum, duration, error ) ||
		 !ReadAssetNumber( element, "animationPlaybackRate", 0.1, 4.0, playback, error ) ||
		 !ReadAssetNumber( element, "range", 0.0, maximum, range, error ) ||
		 !ReadAssetNumber( element, "radius", 0.0, maximum, radius, error ) ||
		 !ValidateAssetBool( element, "canBeCanceled", error ) || !ValidateAssetBool( element, "useAttackSpeed", error ) ||
		 !ValidateAssetBool( element, "allowMovementWhileCasting", error ) || !ValidateAssetBool( element, "allowAutoCast", error ) )
	{
		return false;
	}
	char const* cooldownText = element.Attribute( "cooldownTag" );
	cooldown = cooldownText ? cooldownText : "";
	if ( ( duration > 0.0 && cooldown.empty() ) || ( !cooldown.empty() && !IsAssetCooldownTag( cooldown ) ) )
	{
		error = "Use a complete Cooldown.* tag; a positive cooldown requires its own cooldown tag.";
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static void AppendAssetInput( std::vector< std::string >& values, std::string const& value )
{
	if ( !value.empty() && std::find( values.begin(), values.end(), value ) == values.end() )
	{
		values.push_back( value );
	}
}

//-----------------------------------------------------------------------------------------------
bool AbilityAssetLoader::Configure( AbilitySystemConfig& config, AbilityAssetLibrary const& assets, std::string& error )
{
	if ( assets.GetAssets().empty() )
	{
		error.clear();
		return true;
	}
	std::map< std::string, std::string > cooldowns;
	std::vector< std::string > tagNames = config.m_additionalGameplayTagNames;
	std::vector< std::string > paths    = config.m_additionalGameplayAbilityDefsFilePaths;
	for ( AbilityAssetEntry const& entry : assets.GetAssets() )
	{
		std::string const& tag = entry.m_asset.GetAbilityTag();
		tinyxml2::XMLDocument document;
		std::string const& definition = entry.m_asset.GetDefinitionXml();
		if ( document.Parse( definition.data(), definition.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() )
		{
			error = "Invalid ability definition for " + tag + " in " + entry.m_path;
			return false;
		}
		std::string cooldown;
		if ( !ValidateAssetDefinition( *document.RootElement(), cooldown, error ) )
		{
			error = entry.m_path + " [" + tag + "]: " + error;
			return false;
		}
		if ( !cooldown.empty() )
		{
			auto const existingCooldown = cooldowns.find( cooldown );
			if ( existingCooldown != cooldowns.end() )
			{
				error = "Duplicate cooldown tag " + cooldown + " for " + tag + " in " + existingCooldown->second + " and " + entry.m_path;
				return false;
			}
			cooldowns.emplace( cooldown, entry.m_path );
		}
		AppendAssetInput( tagNames, tag );
		AppendAssetInput( tagNames, cooldown );
		AppendAssetInput( paths, entry.m_path );
	}
	config.m_additionalGameplayTagNames.swap( tagNames );
	config.m_additionalGameplayAbilityDefsFilePaths.swap( paths );
	error.clear();
	return true;
}
