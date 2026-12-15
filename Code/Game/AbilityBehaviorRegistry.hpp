#pragma once

#include "Game/AbilityBehavior.hpp"

#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

class AbilityBehaviorRegistry;

class AbilityBehaviorDescriptor
{
public:
	std::string const& GetTypeName() const;
	std::string const& GetDisplayName() const;
	std::vector< AbilityBehaviorField > const& GetFields() const;
	std::string const& GetExclusiveGroup() const;
	bool RequiresDyingSource() const noexcept;
	bool ValidateXml( tinyxml2::XMLElement const& element, std::string& error ) const;
	bool MatchesDefinition( AbilityBehaviorDefinition const& definition ) const;

	bool ReadDefinition( tinyxml2::XMLElement const& element, AbilityBehaviorDefinitionPtr& outDefinition, std::string& error ) const;
	std::unique_ptr< AbilityBehaviorRuntime > CreateRuntime( AbilityBehaviorDefinitionPtr const& definition, std::string& error ) const;

private:
	friend class AbilityBehaviorRegistry;
	using DefinitionReader = bool ( * )( tinyxml2::XMLElement const&, AbilityBehaviorDefinitionPtr&, std::string& );
	using RuntimeFactory = std::unique_ptr< AbilityBehaviorRuntime >( * )( AbilityBehaviorDefinitionPtr const&, std::string& );
	using AuthoringValidator = bool ( * )( tinyxml2::XMLElement const&, std::string& );
	using DefinitionMatcher = bool ( * )( AbilityBehaviorDefinition const& );

	AbilityBehaviorDescriptor() = default;

	std::string m_typeName;
	std::string m_displayName;
	std::vector< AbilityBehaviorField > m_fields;
	std::string m_exclusiveGroup;
	bool m_requiresDyingSource = false;
	AuthoringValidator m_validateAuthoring = nullptr;
	DefinitionMatcher m_matchesDefinition = nullptr;
	DefinitionReader m_read = nullptr;
	RuntimeFactory m_createRuntime = nullptr;
};

class AbilityBehaviorRegistry
{
public:
	template< typename DefinitionType, typename RuntimeType >
	static bool Register( std::string typeName, std::string displayName, std::vector< AbilityBehaviorField > fields, std::string& error )
	{
		static_assert( std::is_base_of_v< AbilityBehaviorDefinition, DefinitionType >, "DefinitionType must derive from AbilityBehaviorDefinition." );
		static_assert( std::is_default_constructible_v< DefinitionType >, "DefinitionType must be concrete and default constructible." );
		static_assert( std::is_base_of_v< AbilityBehaviorRuntime, RuntimeType >, "RuntimeType must derive from AbilityBehaviorRuntime." );
		static_assert( std::is_constructible_v< RuntimeType, std::shared_ptr< DefinitionType const > >, "RuntimeType must accept shared immutable definition data." );

		auto descriptor = std::unique_ptr< AbilityBehaviorDescriptor >( new AbilityBehaviorDescriptor() );
		descriptor->m_typeName = std::move( typeName );
		descriptor->m_displayName = std::move( displayName );
		descriptor->m_fields = std::move( fields );
		DefinitionType prototype;
		descriptor->m_exclusiveGroup = std::string( prototype.GetExclusiveGroup() );
		descriptor->m_requiresDyingSource = prototype.RequiresDyingSource();
		descriptor->m_validateAuthoring = &ValidateAuthoringXml< DefinitionType >;
		descriptor->m_matchesDefinition = &MatchesDefinitionData< DefinitionType >;
		descriptor->m_read = &ReadDefinitionData< DefinitionType >;
		descriptor->m_createRuntime = &CreateRuntimeInstance< DefinitionType, RuntimeType >;
		return RegisterDescriptor( std::move( descriptor ), error );
	}

	static AbilityBehaviorDescriptor const* Find( std::string const& typeName );
	static std::vector< AbilityBehaviorDescriptor const* > GetAll();

private:
	template< typename DefinitionType >
	static bool MatchesDefinitionData( AbilityBehaviorDefinition const& definition )
	{
		return dynamic_cast< DefinitionType const* >( &definition ) != nullptr;
	}

	template< typename DefinitionType >
	static bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error )
	{
		DefinitionType prototype;
		return prototype.ValidateAuthoringXml( element, error );
	}

	template< typename DefinitionType >
	static bool ReadDefinitionData( tinyxml2::XMLElement const& element, AbilityBehaviorDefinitionPtr& definition, std::string& error )
	{
		auto candidate = std::make_shared< DefinitionType >();
		if ( !candidate->ReadFromXml( element, error ) )
		{
			return false;
		}
		definition = std::move( candidate );
		return true;
	}

	template< typename DefinitionType, typename RuntimeType >
	static std::unique_ptr< AbilityBehaviorRuntime > CreateRuntimeInstance( AbilityBehaviorDefinitionPtr const& definition, std::string& error )
	{
		auto typed = std::dynamic_pointer_cast< DefinitionType const >( definition );
		if ( !typed )
		{
			error = "Behavior definition does not match its registered runtime type.";
			return nullptr;
		}
		return std::make_unique< RuntimeType >( std::move( typed ) );
	}

	static bool RegisterDescriptor( std::unique_ptr< AbilityBehaviorDescriptor > descriptor, std::string& error );
};
