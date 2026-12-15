#include "Game/AbilityBehaviorRegistry.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	using DescriptorMap = std::map< std::string, std::unique_ptr< AbilityBehaviorDescriptor const > >;

	DescriptorMap& GetDescriptors()
	{
		static DescriptorMap descriptors;
		return descriptors;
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
}

std::string const& AbilityBehaviorDescriptor::GetTypeName() const
{
	return m_typeName;
}

std::string const& AbilityBehaviorDescriptor::GetDisplayName() const
{
	return m_displayName;
}

std::vector< AbilityBehaviorField > const& AbilityBehaviorDescriptor::GetFields() const
{
	return m_fields;
}

std::string const& AbilityBehaviorDescriptor::GetExclusiveGroup() const
{
	return m_exclusiveGroup;
}

bool AbilityBehaviorDescriptor::RequiresDyingSource() const noexcept
{
	return m_requiresDyingSource;
}

bool AbilityBehaviorDescriptor::MatchesDefinition( AbilityBehaviorDefinition const& definition ) const
{
	return m_matchesDefinition && m_matchesDefinition( definition );
}

bool AbilityBehaviorDescriptor::ValidateXml( tinyxml2::XMLElement const& element, std::string& error ) const
{
	error.clear();
	if ( !element.Name() || m_typeName != element.Name() )
	{
		error = "Behavior XML element does not match registered type: " + m_typeName;
		return false;
	}
	if ( !m_validateAuthoring )
	{
		error = "Behavior has no authoring validator: " + m_typeName;
		return false;
	}
	if ( !AbilityBehaviorSchema::ValidateXml( m_fields, element, error ) )
	{
		if ( error.empty() )
		{
			error = "Behavior XML does not match its schema: " + m_typeName;
		}
		return false;
	}
	if ( !m_validateAuthoring( element, error ) )
	{
		if ( error.empty() )
		{
			error = "Behavior XML failed authoring validation: " + m_typeName;
		}
		return false;
	}
	error.clear();
	return true;
}

bool AbilityBehaviorDescriptor::ReadDefinition( tinyxml2::XMLElement const& element, AbilityBehaviorDefinitionPtr& outDefinition, std::string& error ) const
{
	if ( !ValidateXml( element, error ) )
	{
		return false;
	}
	if ( !m_read )
	{
		error = "Behavior has no definition reader: " + m_typeName;
		return false;
	}

	AbilityBehaviorDefinitionPtr candidate;
	if ( !m_read( element, candidate, error ) )
	{
		if ( error.empty() )
		{
			error = "Cannot read behavior definition: " + m_typeName;
		}
		return false;
	}
	if ( !candidate )
	{
		error = "Behavior reader returned no definition: " + m_typeName;
		return false;
	}
	if ( !MatchesDefinition( *candidate ) )
	{
		error = "Behavior reader returned data for a different registered type: " + m_typeName;
		return false;
	}
	if ( candidate->GetExclusiveGroup() != std::string_view( m_exclusiveGroup ) )
	{
		error = "Behavior exclusive group must match its registered type: " + m_typeName;
		return false;
	}
	if ( candidate->RequiresDyingSource() != RequiresDyingSource() )
	{
		error = "Behavior dying-source requirement must match its registered type: " + m_typeName;
		return false;
	}

	std::vector< std::string > events;
	candidate->CollectAnimationEvents( events );
	for ( std::string const& event : events )
	{
		if ( event.empty() )
		{
			error = "Behavior requires a non-empty animation event name: " + m_typeName;
			return false;
		}
	}
	std::optional< AbilityBehaviorApproach > const approach = candidate->GetApproach();
	if ( approach && ( !std::isfinite( approach->m_range ) || approach->m_range <= 0.f || !std::isfinite( approach->m_angleDegrees ) || approach->m_angleDegrees <= 0.f || approach->m_angleDegrees > 360.f ) )
	{
		error = "Behavior approach requires a positive finite range and an angle in (0, 360]: " + m_typeName;
		return false;
	}

	error.clear();
	outDefinition = std::move( candidate );
	return true;
}

std::unique_ptr< AbilityBehaviorRuntime > AbilityBehaviorDescriptor::CreateRuntime( AbilityBehaviorDefinitionPtr const& definition, std::string& error ) const
{
	error.clear();
	if ( !definition )
	{
		error = "Cannot create a runtime without a behavior definition: " + m_typeName;
		return nullptr;
	}
	if ( !m_createRuntime )
	{
		error = "Behavior has no runtime factory: " + m_typeName;
		return nullptr;
	}

	std::unique_ptr< AbilityBehaviorRuntime > runtime = m_createRuntime( definition, error );
	if ( !runtime )
	{
		if ( error.empty() )
		{
			error = "Behavior runtime factory returned no instance: " + m_typeName;
		}
		return nullptr;
	}
	if ( runtime->GetDefinition().get() != definition.get() )
	{
		error = "Behavior runtime did not retain its supplied definition: " + m_typeName;
		return nullptr;
	}

	error.clear();
	return runtime;
}

bool AbilityBehaviorRegistry::RegisterDescriptor( std::unique_ptr< AbilityBehaviorDescriptor > descriptor, std::string& error )
{
	error.clear();
	if ( !descriptor )
	{
		error = "Cannot register an empty behavior descriptor.";
		return false;
	}
	if ( !AbilityBehaviorSchema::IsXmlNameValid( descriptor->m_typeName ) )
	{
		error = "Behavior type must be a valid XML element name: " + descriptor->m_typeName;
		return false;
	}
	if ( !HasNonWhitespaceText( descriptor->m_displayName ) )
	{
		error = "Behavior requires a non-whitespace display name: " + descriptor->m_typeName;
		return false;
	}
	if ( !descriptor->m_read || !descriptor->m_createRuntime || !descriptor->m_validateAuthoring || !descriptor->m_matchesDefinition )
	{
		error = "Behavior requires a definition reader and runtime factory: " + descriptor->m_typeName;
		return false;
	}
	if ( !AbilityBehaviorSchema::ValidateMetadata( descriptor->m_fields, error ) )
	{
		if ( error.empty() )
		{
			error = "Behavior has invalid field metadata: " + descriptor->m_typeName;
		}
		return false;
	}

	DescriptorMap& descriptors = GetDescriptors();
	if ( descriptors.find( descriptor->m_typeName ) != descriptors.end() )
	{
		error = "Behavior type is already registered: " + descriptor->m_typeName;
		return false;
	}

	std::string const typeName = descriptor->m_typeName;
	std::unique_ptr< AbilityBehaviorDescriptor const > registered = std::move( descriptor );
	descriptors.emplace( typeName, std::move( registered ) );
	error.clear();
	return true;
}

AbilityBehaviorDescriptor const* AbilityBehaviorRegistry::Find( std::string const& typeName )
{
	DescriptorMap const& descriptors = GetDescriptors();
	auto const found = descriptors.find( typeName );
	return found != descriptors.end() ? found->second.get() : nullptr;
}

std::vector< AbilityBehaviorDescriptor const* > AbilityBehaviorRegistry::GetAll()
{
	DescriptorMap const& descriptors = GetDescriptors();
	std::vector< AbilityBehaviorDescriptor const* > result;
	result.reserve( descriptors.size() );
	for ( auto const& entry : descriptors )
	{
		result.push_back( entry.second.get() );
	}
	return result;
}
