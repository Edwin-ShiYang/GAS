#pragma once

#include "Game/AbilityBehavior.hpp"
#include "Game/ImpactBehavior.hpp"

#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

class ImpactBehaviorRegistry;

class ImpactBehaviorDescriptor
{
public:
	std::string const& GetTypeName() const;
	std::string const& GetDisplayName() const;
	std::vector< AbilityBehaviorField > const& GetFields() const;
	bool MatchesDefinition( ImpactBehaviorDefinition const& definition ) const;
	bool ValidateXml( tinyxml2::XMLElement const& element, std::string& error ) const;
	bool ReadDefinition( tinyxml2::XMLElement const& element, ImpactBehaviorDefinitionPtr& outDefinition, std::string& error ) const;

private:
	friend class ImpactBehaviorRegistry;
	using DefinitionReader = bool ( * )( tinyxml2::XMLElement const&, ImpactBehaviorDefinitionPtr&, std::string& );
	using AuthoringValidator = bool ( * )( tinyxml2::XMLElement const&, std::string& );
	using DefinitionMatcher = bool ( * )( ImpactBehaviorDefinition const& );
	ImpactBehaviorDescriptor() = default;

	std::string m_typeName;
	std::string m_displayName;
	std::vector< AbilityBehaviorField > m_fields;
	DefinitionReader m_read = nullptr;
	AuthoringValidator m_validateAuthoring = nullptr;
	DefinitionMatcher m_matchesDefinition = nullptr;
};

// Register every type before Projectile metadata requests its immutable entry schemas.
class ImpactBehaviorRegistry
{
public:
	template< typename DefinitionType >
	static bool Register( std::string typeName, std::string displayName, std::vector< AbilityBehaviorField > fields, std::string& error )
	{
		static_assert( std::is_base_of_v< ImpactBehaviorDefinition, DefinitionType >, "DefinitionType must derive from ImpactBehaviorDefinition." );
		static_assert( std::is_default_constructible_v< DefinitionType >, "DefinitionType must be concrete and default constructible." );
		auto descriptor = std::unique_ptr< ImpactBehaviorDescriptor >( new ImpactBehaviorDescriptor() );
		descriptor->m_typeName = std::move( typeName );
		descriptor->m_displayName = std::move( displayName );
		descriptor->m_fields = std::move( fields );
		descriptor->m_read = &ReadDefinitionData< DefinitionType >;
		descriptor->m_validateAuthoring = &ValidateAuthoring< DefinitionType >;
		descriptor->m_matchesDefinition = &MatchesDefinitionData< DefinitionType >;
		return RegisterDescriptor( std::move( descriptor ), error );
	}

	static ImpactBehaviorDescriptor const* Find( std::string const& typeName );
	static std::vector< ImpactBehaviorDescriptor const* > GetAll();
	static std::vector< AbilityBehaviorEntrySchema > GetEntrySchemas();
	static bool ValidateAuthoringList( tinyxml2::XMLElement const& onImpact, std::string& error );
	static bool ReadList( tinyxml2::XMLElement const& onImpact, std::vector< ImpactActionDefinition >& outActions, std::string& error );
	static bool ValidateActions( std::vector< ImpactActionDefinition > const& actions, std::string& error );

private:
	template< typename DefinitionType >
	static bool MatchesDefinitionData( ImpactBehaviorDefinition const& definition )
	{
		return dynamic_cast< DefinitionType const* >( &definition ) != nullptr;
	}

	template< typename DefinitionType >
	static bool ValidateAuthoring( tinyxml2::XMLElement const& element, std::string& error )
	{
		DefinitionType prototype;
		return prototype.ValidateAuthoringXml( element, error );
	}

	template< typename DefinitionType >
	static bool ReadDefinitionData( tinyxml2::XMLElement const& element, ImpactBehaviorDefinitionPtr& definition, std::string& error )
	{
		auto candidate = std::make_shared< DefinitionType >();
		if ( !candidate->ReadFromXml( element, error ) )
		{
			return false;
		}
		definition = std::move( candidate );
		return true;
	}

	static bool RegisterDescriptor( std::unique_ptr< ImpactBehaviorDescriptor > descriptor, std::string& error );
};
