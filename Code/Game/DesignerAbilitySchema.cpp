#include "Game/DesignerAbilitySchema.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <set>

//-----------------------------------------------------------------------------------------------
namespace
{
	std::map< std::string, DesignerAbilitySchema > g_abilitySchemas;

	bool IsFieldIdValid( std::string const& id )
	{
		if ( id.empty() )
		{
			return false;
		}

		for ( unsigned char character : id )
		{
			if ( !std::isalnum( character ) && character != '_' && character != '.' )
			{
				return false;
			}
		}

		return true;
	}
}

//-----------------------------------------------------------------------------------------------
DesignerFieldType DesignerField::GetType() const
{
	return m_type;
}

//-----------------------------------------------------------------------------------------------
bool DesignerField::ValidateMetadata( std::string& error ) const
{
	error.clear();

	if ( !IsFieldIdValid( m_id ) || m_label.empty() || !m_read || !m_write )
	{
		error = "Field requires a valid ID, label and member binding: " + m_id;
		return false;
	}

	bool const numeric = m_type == DesignerFieldType::Float || m_type == DesignerFieldType::Int;

	if ( !numeric && ( m_minValue || m_maxValue ) )
	{
		error = "Only numeric fields may have numeric bounds: " + m_id;
		return false;
	}

	if ( ( m_minValue && !std::isfinite( *m_minValue ) ) || ( m_maxValue && !std::isfinite( *m_maxValue ) ) )
	{
		error = "Field bounds must be finite: " + m_id;
		return false;
	}

	if ( m_minValue && m_maxValue && *m_minValue > *m_maxValue )
	{
		error = "Field minimum exceeds its maximum: " + m_id;
		return false;
	}

	if ( !m_choices.empty() && m_type != DesignerFieldType::Text )
	{
		error = "Choices require a text field: " + m_id;
		return false;
	}

	std::set< std::string > choices;

	for ( std::string const& choice : m_choices )
	{
		if ( !choices.insert( choice ).second )
		{
			error = "Field contains duplicate choices: " + m_id;
			return false;
		}
	}

	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerField::ValidateValue( DesignerFieldValue const& value, std::string& error ) const
{
	error.clear();

	if ( value.index() != static_cast< std::size_t >( m_type ) )
	{
		error = "Value type does not match field: " + m_id;
		return false;
	}

	std::optional< double > number;

	if ( float const* floatValue = std::get_if< float >( &value ) )
	{
		number = static_cast< double >( *floatValue );
	}
	else if ( int const* intValue = std::get_if< int >( &value ) )
	{
		number = static_cast< double >( *intValue );
	}

	if ( number )
	{
		if ( !std::isfinite( *number ) || ( m_minValue && *number < *m_minValue ) || ( m_maxValue && *number > *m_maxValue ) )
		{
			error = "Value is outside the allowed range: " + m_id;
			return false;
		}
	}

	if ( !m_choices.empty() )
	{
		std::string const& text = std::get< std::string >( value );

		if ( std::find( m_choices.begin(), m_choices.end(), text ) == m_choices.end() )
		{
			error = "Value is not an allowed choice: " + m_id;
			return false;
		}
	}

	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilitySchema::MatchesDefinition( GameplayAbilityDefinition const& definition ) const
{
	return definition.m_type == m_typeName && m_matchesDefinition && m_matchesDefinition( definition );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilitySchema::ValidateMetadata( std::string& error ) const
{
	error.clear();

	if ( m_typeName.empty() || m_displayName.empty() || !m_matchesDefinition || !m_readDefaults || m_fields.empty() )
	{
		error = "Schema requires a native type, display name, default reader and fields.";
		return false;
	}

	std::set< std::string > fieldIds;

	for ( DesignerField const& field : m_fields )
	{
		if ( !field.ValidateMetadata( error ) )
		{
			return false;
		}

		if ( !fieldIds.insert( field.m_id ).second )
		{
			error = "Duplicate field ID: " + field.m_id;
			return false;
		}
	}

	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilitySchema::ReadDefaultValues( DesignerFieldValues& values, std::string& error ) const
{
	error.clear();

	if ( !m_readDefaults )
	{
		error = "Schema has no default-value reader: " + m_typeName;
		return false;
	}

	return m_readDefaults( *this, values, error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilitySchema::ReadValues( GameplayAbilityDefinition const& definition, DesignerFieldValues& values, std::string& error ) const
{
	error.clear();

	if ( !MatchesDefinition( definition ) )
	{
		error = "Definition does not match schema: " + m_typeName;
		return false;
	}

	DesignerFieldValues result;

	for ( DesignerField const& field : m_fields )
	{
		DesignerFieldValue value;

		if ( !field.m_read( definition, value ) )
		{
			error = "Cannot read field: " + field.m_id;
			return false;
		}

		result.emplace( field.m_id, std::move( value ) );
	}

	values.swap( result );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilitySchema::WriteToCandidate( GameplayAbilityDefinition& candidate, DesignerFieldValues const& values, std::string& error ) const
{
	error.clear();

	if ( !MatchesDefinition( candidate ) )
	{
		error = "Candidate does not match schema: " + m_typeName;
		return false;
	}

	if ( values.size() != m_fields.size() )
	{
		error = "Provide one value for every registered field.";
		return false;
	}

	for ( DesignerField const& field : m_fields )
	{
		auto const value = values.find( field.m_id );

		if ( value == values.end() )
		{
			error = "Missing field: " + field.m_id;
			return false;
		}

		if ( !field.ValidateValue( value->second, error ) )
		{
			return false;
		}
	}

	for ( DesignerField const& field : m_fields )
	{
		if ( !field.m_write( candidate, values.at( field.m_id ) ) )
		{
			error = "Cannot write field: " + field.m_id;
			return false;
		}
	}

	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilitySchemaRegistry::Register( DesignerAbilitySchema schema, std::string& error )
{
	error.clear();

	if ( !schema.ValidateMetadata( error ) )
	{
		return false;
	}

	if ( g_abilitySchemas.find( schema.m_typeName ) != g_abilitySchemas.end() )
	{
		error = "Schema already registered: " + schema.m_typeName;
		return false;
	}

	std::string const typeName = schema.m_typeName;
	g_abilitySchemas.emplace( typeName, std::move( schema ) );

	return true;
}

//-----------------------------------------------------------------------------------------------
DesignerAbilitySchema const* DesignerAbilitySchemaRegistry::Find( std::string const& typeName )
{
	auto const found = g_abilitySchemas.find( typeName );

	return found != g_abilitySchemas.end() ? &found->second : nullptr;
}

//-----------------------------------------------------------------------------------------------
std::map< std::string, DesignerAbilitySchema > const& DesignerAbilitySchemaRegistry::GetAll()
{
	return g_abilitySchemas;
}