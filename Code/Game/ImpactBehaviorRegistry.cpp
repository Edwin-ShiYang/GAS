#include "Game/ImpactBehaviorRegistry.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <cctype>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
	using DescriptorMap = std::map< std::string, std::unique_ptr< ImpactBehaviorDescriptor const > >;

	DescriptorMap& GetDescriptors()
	{
		static DescriptorMap descriptors;
		return descriptors;
	}

	bool& IsRegistryFrozen()
	{
		static bool frozen = false;
		return frozen;
	}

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

	bool ValidateListContainer( tinyxml2::XMLElement const& element, std::string& error )
	{
		if ( !element.Name() || std::string( element.Name() ) != "OnImpact" )
		{
			error = "Impact actions require an OnImpact XML wrapper.";
			return false;
		}
		for ( tinyxml2::XMLNode const* node = element.FirstChild(); node; node = node->NextSibling() )
		{
			if ( node->ToElement() || node->ToComment() )
			{
				continue;
			}
			tinyxml2::XMLText const* text = node->ToText();
			if ( !text || HasNonWhitespaceText( text->Value() ) )
			{
				error = "OnImpact accepts behavior elements, comments and formatting whitespace only.";
				return false;
			}
		}
		return true;
	}
}

std::string const& ImpactBehaviorDescriptor::GetTypeName() const
{
	return m_typeName;
}

std::string const& ImpactBehaviorDescriptor::GetDisplayName() const
{
	return m_displayName;
}

std::vector< AbilityBehaviorField > const& ImpactBehaviorDescriptor::GetFields() const
{
	return m_fields;
}

bool ImpactBehaviorDescriptor::MatchesDefinition( ImpactBehaviorDefinition const& definition ) const
{
	return m_matchesDefinition && m_matchesDefinition( definition );
}

bool ImpactBehaviorDescriptor::ValidateXml( tinyxml2::XMLElement const& element, std::string& error ) const
{
	if ( !element.Name() || m_typeName != element.Name() || !m_validateAuthoring )
	{
		error = "Impact behavior XML does not match registered type: " + m_typeName;
		return false;
	}
	if ( !AbilityBehaviorSchema::ValidateXml( m_fields, element, error ) || !m_validateAuthoring( element, error ) )
	{
		if ( error.empty() )
		{
			error = "Impact behavior failed authoring validation: " + m_typeName;
		}
		return false;
	}
	error.clear();
	return true;
}

bool ImpactBehaviorDescriptor::ReadDefinition( tinyxml2::XMLElement const& element, ImpactBehaviorDefinitionPtr& outDefinition, std::string& error ) const
{
	if ( !ValidateXml( element, error ) )
	{
		return false;
	}
	ImpactBehaviorDefinitionPtr candidate;
	if ( !m_read || !m_read( element, candidate, error ) || !candidate || !MatchesDefinition( *candidate ) )
	{
		if ( error.empty() )
		{
			error = "Impact reader returned no matching definition: " + m_typeName;
		}
		return false;
	}
	outDefinition = std::move( candidate );
	error.clear();
	return true;
}

bool ImpactBehaviorRegistry::RegisterDescriptor( std::unique_ptr< ImpactBehaviorDescriptor > descriptor, std::string& error )
{
	error.clear();
	if ( IsRegistryFrozen() )
	{
		error = "Register impact behaviors before building Projectile field metadata.";
		return false;
	}
	if ( !descriptor || !AbilityBehaviorSchema::IsXmlNameValid( descriptor->m_typeName ) || !HasNonWhitespaceText( descriptor->m_displayName ) )
	{
		error = "Impact registration requires a valid XML type and non-whitespace display name.";
		return false;
	}
	if ( !descriptor->m_read || !descriptor->m_validateAuthoring || !descriptor->m_matchesDefinition || !AbilityBehaviorSchema::ValidateMetadata( descriptor->m_fields, error ) )
	{
		if ( error.empty() )
		{
			error = "Impact behavior requires a reader, validator and valid field metadata.";
		}
		return false;
	}
	DescriptorMap& descriptors = GetDescriptors();
	if ( descriptors.find( descriptor->m_typeName ) != descriptors.end() )
	{
		error = "Impact behavior type is already registered: " + descriptor->m_typeName;
		return false;
	}
	std::string const typeName = descriptor->m_typeName;
	std::unique_ptr< ImpactBehaviorDescriptor const > registered = std::move( descriptor );
	descriptors.emplace( typeName, std::move( registered ) );
	return true;
}

ImpactBehaviorDescriptor const* ImpactBehaviorRegistry::Find( std::string const& typeName )
{
	DescriptorMap const& descriptors = GetDescriptors();
	auto const found = descriptors.find( typeName );
	return found != descriptors.end() ? found->second.get() : nullptr;
}

std::vector< ImpactBehaviorDescriptor const* > ImpactBehaviorRegistry::GetAll()
{
	std::vector< ImpactBehaviorDescriptor const* > result;
	for ( auto const& entry : GetDescriptors() )
	{
		result.push_back( entry.second.get() );
	}
	return result;
}

std::vector< AbilityBehaviorEntrySchema > ImpactBehaviorRegistry::GetEntrySchemas()
{
	IsRegistryFrozen() = true;
	std::vector< AbilityBehaviorEntrySchema > result;
	for ( auto const& entry : GetDescriptors() )
	{
		ImpactBehaviorDescriptor const& descriptor = *entry.second;
		AbilityBehaviorEntrySchema schema;
		schema.m_typeName = descriptor.GetTypeName();
		schema.m_displayName = descriptor.GetDisplayName();
		schema.m_fields = descriptor.GetFields();
		result.push_back( std::move( schema ) );
	}
	return result;
}

bool ImpactBehaviorRegistry::ValidateAuthoringList( tinyxml2::XMLElement const& onImpact, std::string& error )
{
	error.clear();
	if ( !ValidateListContainer( onImpact, error ) )
	{
		return false;
	}
	std::size_t index = 0;
	for ( tinyxml2::XMLElement const* entry = onImpact.FirstChildElement(); entry; entry = entry->NextSiblingElement(), ++index )
	{
		ImpactBehaviorDescriptor const* descriptor = Find( entry->Name() );
		if ( !descriptor )
		{
			error = "OnImpact[" + std::to_string( index + 1 ) + "] has an unregistered behavior type: " + entry->Name();
			return false;
		}
		if ( !descriptor->ValidateXml( *entry, error ) )
		{
			error = "OnImpact[" + std::to_string( index + 1 ) + "]." + descriptor->GetTypeName() + ": " + error;
			return false;
		}
	}
	return true;
}

bool ImpactBehaviorRegistry::ReadList( tinyxml2::XMLElement const& onImpact, std::vector< ImpactActionDefinition >& outActions, std::string& error )
{
	if ( !ValidateAuthoringList( onImpact, error ) )
	{
		return false;
	}
	std::vector< ImpactActionDefinition > candidate;
	for ( tinyxml2::XMLElement const* entry = onImpact.FirstChildElement(); entry; entry = entry->NextSiblingElement() )
	{
		ImpactActionDefinition action;
		action.m_descriptor = Find( entry->Name() );
		if ( !action.m_descriptor || !action.m_descriptor->ReadDefinition( *entry, action.m_definition, error ) )
		{
			return false;
		}
		candidate.push_back( std::move( action ) );
	}
	if ( !ValidateActions( candidate, error ) )
	{
		return false;
	}
	outActions.swap( candidate );
	error.clear();
	return true;
}

bool ImpactBehaviorRegistry::ValidateActions( std::vector< ImpactActionDefinition > const& actions, std::string& error )
{
	error.clear();
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		ImpactActionDefinition const& action = actions [ index ];
		bool registered = false;
		for ( auto const& entry : GetDescriptors() )
		{
			if ( entry.second.get() == action.m_descriptor )
			{
				registered = true;
				break;
			}
		}
		if ( !registered || !action.m_definition || !action.m_descriptor->MatchesDefinition( *action.m_definition ) )
		{
			error = "OnImpact[" + std::to_string( index + 1 ) + "] requires a registered descriptor and matching immutable definition.";
			return false;
		}
	}
	return true;
}
