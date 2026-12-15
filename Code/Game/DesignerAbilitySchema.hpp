#pragma once

#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

//-----------------------------------------------------------------------------------------------
enum class DesignerFieldType
{
	Float,
	Int,
	Bool,
	Text
};

//-----------------------------------------------------------------------------------------------
using DesignerFieldValue = std::variant< float, int, bool, std::string >;
using DesignerFieldValues = std::map< std::string, DesignerFieldValue >;

//-----------------------------------------------------------------------------------------------
class DesignerField
{
public:
	template< typename DefinitionType, typename ValueType >
	static DesignerField Bind( std::string id, std::string label, ValueType DefinitionType::* member )
	{
		static_assert( std::is_base_of_v< GameplayAbilityDefinition, DefinitionType >, "DefinitionType must derive from GameplayAbilityDefinition." );
		static_assert( std::is_same_v< ValueType, float > || std::is_same_v< ValueType, int > || std::is_same_v< ValueType, bool > || std::is_same_v< ValueType, std::string >, "Unsupported designer field type." );

		DesignerField field;
		field.m_id = std::move( id );
		field.m_label = std::move( label );

		if constexpr ( std::is_same_v< ValueType, float > )
		{
			field.m_type = DesignerFieldType::Float;
		}
		else if constexpr ( std::is_same_v< ValueType, int > )
		{
			field.m_type = DesignerFieldType::Int;
		}
		else if constexpr ( std::is_same_v< ValueType, bool > )
		{
			field.m_type = DesignerFieldType::Bool;
		}
		else
		{
			field.m_type = DesignerFieldType::Text;
		}

		if ( member == nullptr )
		{
			return field;
		}

		field.m_read = [ member ] ( GameplayAbilityDefinition const& definition, DesignerFieldValue& value )
			{
				DefinitionType const* typedDefinition = dynamic_cast< DefinitionType const* >( &definition );

				if ( !typedDefinition )
				{
					return false;
				}

				value = typedDefinition->*member;
				return true;
			};

		field.m_write = [ member ] ( GameplayAbilityDefinition& definition, DesignerFieldValue const& value )
			{
				DefinitionType* typedDefinition = dynamic_cast< DefinitionType* >( &definition );
				ValueType const* typedValue = std::get_if< ValueType >( &value );

				if ( !typedDefinition || !typedValue )
				{
					return false;
				}

				typedDefinition->*member = *typedValue;
				return true;
			};

		return field;
	}

	DesignerFieldType GetType() const;

	bool ValidateMetadata( std::string& error ) const;
	bool ValidateValue( DesignerFieldValue const& value, std::string& error ) const;

public:
	std::string m_id;
	std::string m_label;
	std::string m_group = "General";
	std::string m_unit;

	std::vector< std::string > m_xmlElementPath;
	std::string m_xmlAttribute;

	std::optional< double > m_minValue;
	std::optional< double > m_maxValue;

	std::vector< std::string > m_choices;

private:
	friend class DesignerAbilitySchema;

	DesignerFieldType m_type = DesignerFieldType::Float;

	std::function< bool( GameplayAbilityDefinition const&, DesignerFieldValue& ) > m_read;
	std::function< bool( GameplayAbilityDefinition&, DesignerFieldValue const& ) > m_write;
};

//-----------------------------------------------------------------------------------------------
class DesignerAbilitySchema
{
public:
	template< typename DefinitionType >
	static DesignerAbilitySchema For( std::string typeName, std::string displayName )
	{
		static_assert( std::is_base_of_v< GameplayAbilityDefinition, DefinitionType >, "DefinitionType must derive from GameplayAbilityDefinition." );
		static_assert( std::is_default_constructible_v< DefinitionType >, "DefinitionType must be default constructible." );

		DesignerAbilitySchema schema;
		schema.m_typeName = std::move( typeName );
		schema.m_displayName = std::move( displayName );

		schema.m_matchesDefinition = [] ( GameplayAbilityDefinition const& definition )
			{
				return dynamic_cast< DefinitionType const* >( &definition ) != nullptr;
			};

		schema.m_readDefaults = [] ( DesignerAbilitySchema const& registeredSchema, DesignerFieldValues& values, std::string& error )
			{
				DefinitionType defaults {};
				defaults.m_type = registeredSchema.m_typeName;

				return registeredSchema.ReadValues( defaults, values, error );
			};

		return schema;
	}

	bool ValidateMetadata( std::string& error ) const;

	bool ReadDefaultValues( DesignerFieldValues& values, std::string& error ) const;
	bool ReadValues( GameplayAbilityDefinition const& definition, DesignerFieldValues& values, std::string& error ) const;

	bool WriteToCandidate( GameplayAbilityDefinition& candidate, DesignerFieldValues const& values, std::string& error ) const;

public:
	std::string m_typeName;
	std::string m_displayName;

	std::vector< DesignerField > m_fields;

private:
	bool MatchesDefinition( GameplayAbilityDefinition const& definition ) const;

	std::function< bool( GameplayAbilityDefinition const& ) > m_matchesDefinition;
	std::function< bool( DesignerAbilitySchema const&, DesignerFieldValues&, std::string& ) > m_readDefaults;
};

//-----------------------------------------------------------------------------------------------
class DesignerAbilitySchemaRegistry
{
public:
	static bool Register( DesignerAbilitySchema schema, std::string& error );
	static DesignerAbilitySchema const* Find( std::string const& typeName );
	static std::map< std::string, DesignerAbilitySchema > const& GetAll();
};