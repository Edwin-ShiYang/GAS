#include "Game/AbilityBehavior.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <string>

namespace
{
	bool IsAsciiLetter( char value )
	{
		return ( value >= 'A' && value <= 'Z' ) || ( value >= 'a' && value <= 'z' );
	}

	bool IsAsciiDigit( char value )
	{
		return value >= '0' && value <= '9';
	}

	bool HasText( std::string const& value )
	{
		for ( unsigned char character : value )
		{
			if ( !std::isspace( character ) )
			{
				return true;
			}
		}
		return false;
	}

	bool Fail( std::string const& path, std::string const& message, std::string& error )
	{
		error = path + ": " + message;
		return false;
	}

	std::string FieldPath( std::string const& parent, AbilityBehaviorField const& field, std::size_t index )
	{
		std::string const name = field.m_id.empty() ? "field #" + std::to_string( index + 1 ) : field.m_id;
		return parent.empty() ? name : parent + "." + name;
	}

	bool IsFieldTypeValid( AbilityBehaviorFieldType type )
	{
		switch ( type )
		{
			case AbilityBehaviorFieldType::Float:
			case AbilityBehaviorFieldType::Int:
			case AbilityBehaviorFieldType::Bool:
			case AbilityBehaviorFieldType::Text:
			case AbilityBehaviorFieldType::Collection:
			case AbilityBehaviorFieldType::BehaviorList:
				return true;
			default:
				return false;
		}
	}

	bool IsChoiceSourceValid( AbilityBehaviorChoices source )
	{
		switch ( source )
		{
			case AbilityBehaviorChoices::None:
			case AbilityBehaviorChoices::AnimationEvents:
			case AbilityBehaviorChoices::Effects:
			case AbilityBehaviorChoices::GameplayTags:
			case AbilityBehaviorChoices::ActorCues:
			case AbilityBehaviorChoices::GameplayCues:
			case AbilityBehaviorChoices::Projectiles:
			case AbilityBehaviorChoices::IndicatorTextures:
				return true;
			default:
				return false;
		}
	}

	bool ValidateNumber( AbilityBehaviorField const& field, double value, std::string const& path, std::string& error )
	{
		if ( !std::isfinite( value ) )
		{
			return Fail( path, "value must be finite.", error );
		}
		if ( field.m_minValue )
		{
			double const minimum = field.m_type == AbilityBehaviorFieldType::Float ? static_cast< double >( static_cast< float >( *field.m_minValue ) ) : *field.m_minValue;
			if ( value < minimum )
			{
				return Fail( path, "value is below its minimum.", error );
			}
		}
		if ( field.m_maxValue )
		{
			double const maximum = field.m_type == AbilityBehaviorFieldType::Float ? static_cast< double >( static_cast< float >( *field.m_maxValue ) ) : *field.m_maxValue;
			if ( value > maximum )
			{
				return Fail( path, "value is above its maximum.", error );
			}
		}
		return true;
	}

	bool ValidateScalarValue( AbilityBehaviorField const& field, AbilityBehaviorValue const& value, std::string const& path, std::string& error )
	{
		switch ( field.m_type )
		{
			case AbilityBehaviorFieldType::Float:
			{
				auto const* number = std::get_if< float >( &value );
				return number ? ValidateNumber( field, *number, path, error ) : Fail( path, "value must have type Float.", error );
			}
			case AbilityBehaviorFieldType::Int:
			{
				auto const* number = std::get_if< int >( &value );
				return number ? ValidateNumber( field, *number, path, error ) : Fail( path, "value must have type Int.", error );
			}
			case AbilityBehaviorFieldType::Bool:
				return std::get_if< bool >( &value ) ? true : Fail( path, "value must have type Bool.", error );
			case AbilityBehaviorFieldType::Text:
			{
				auto const* text = std::get_if< std::string >( &value );
				if ( !text )
				{
					return Fail( path, "value must have type Text.", error );
				}
				if ( text->empty() )
				{
					return field.m_allowEmpty ? true : Fail( path, "text must not be empty.", error );
				}
				if ( !field.m_choices.empty() && std::find( field.m_choices.begin(), field.m_choices.end(), *text ) == field.m_choices.end() )
				{
					return Fail( path, "text is not one of the declared choices.", error );
				}
				return true;
			}
			default:
				return Fail( path, "a scalar value cannot use this field type.", error );
		}
	}

	bool ValidateBound( AbilityBehaviorField const& field, double value, std::string const& path, std::string& error )
	{
		if ( !std::isfinite( value ) )
		{
			return Fail( path, "numeric bounds must be finite.", error );
		}
		if ( field.m_type == AbilityBehaviorFieldType::Int )
		{
			if ( std::trunc( value ) != value || value < static_cast< double >( std::numeric_limits< int >::lowest() ) || value > static_cast< double >( ( std::numeric_limits< int >::max )( ) ) )
			{
				return Fail( path, "Int bounds must be whole numbers in the int range.", error );
			}
		}
		else if ( field.m_type == AbilityBehaviorFieldType::Float )
		{
			if ( value < static_cast< double >( std::numeric_limits< float >::lowest() ) || value > static_cast< double >( ( std::numeric_limits< float >::max )( ) ) )
			{
				return Fail( path, "Float bounds must be in the finite float range.", error );
			}
		}
		else
		{
			return Fail( path, "numeric bounds are supported only on Float and Int fields.", error );
		}
		return true;
	}

	std::string XmlBinding( AbilityBehaviorField const& field )
	{
		std::string binding;
		for ( std::string const& element : field.m_xmlElementPath )
		{
			binding += "/" + element;
		}
		if ( field.m_type == AbilityBehaviorFieldType::BehaviorList )
		{
			return binding + "/*[]";
		}
		return field.m_type == AbilityBehaviorFieldType::Collection ? binding + "/" + field.m_entryElement + "[]" : binding + "/@" + field.m_xmlAttribute;
	}

	AbilityBehaviorField const* FindChildField( AbilityBehaviorField const& collection, std::string const& id )
	{
		for ( AbilityBehaviorField const& child : collection.m_children )
		{
			if ( child.m_id == id )
			{
				return &child;
			}
		}
		return nullptr;
	}

	bool ValidatePresentation( AbilityBehaviorField const& field, std::string const& path, std::string& error )
	{
		if ( !field.m_group.empty() && !HasText( field.m_group ) )
		{
			return Fail( path, "a group name must contain visible text.", error );
		}
		if ( field.m_entryLabelFieldId.empty() && field.m_uniqueEntryFieldId.empty() )
		{
			return true;
		}
		if ( field.m_type != AbilityBehaviorFieldType::Collection )
		{
			return Fail( path, "only a Collection can declare an entry label or unique key.", error );
		}
		if ( !field.m_entryLabelFieldId.empty() )
		{
			AbilityBehaviorField const* label = FindChildField( field, field.m_entryLabelFieldId );
			if ( !label || label->m_type != AbilityBehaviorFieldType::Text )
			{
				return Fail( path, "entry label '" + field.m_entryLabelFieldId + "' must identify a direct Text child.", error );
			}
		}
		if ( !field.m_uniqueEntryFieldId.empty() )
		{
			AbilityBehaviorField const* key = FindChildField( field, field.m_uniqueEntryFieldId );
			if ( !key || key->m_type != AbilityBehaviorFieldType::Text || !key->m_required || key->m_allowEmpty )
			{
				return Fail( path, "unique key '" + field.m_uniqueEntryFieldId + "' must identify a required direct Text child that disallows empty values.", error );
			}
		}
		return true;
	}

	bool ValidateFields( std::vector< AbilityBehaviorField > const& fields, std::string const& parent, std::string& error )
	{
		std::set< std::string > ids;
		std::set< std::string > bindings;
		for ( std::size_t index = 0; index < fields.size(); ++index )
		{
			AbilityBehaviorField const& field = fields [ index ];
			std::string const path = FieldPath( parent, field, index );
			if ( !AbilityBehaviorSchema::IsXmlNameValid( field.m_id ) || !HasText( field.m_label ) )
			{
				return Fail( path, "field requires a valid identifier and a non-blank display label.", error );
			}
			if ( !ids.insert( field.m_id ).second )
			{
				return Fail( path, "duplicate sibling field identifier.", error );
			}
			if ( !IsFieldTypeValid( field.m_type ) || !IsChoiceSourceValid( field.m_choiceSource ) )
			{
				return Fail( path, "unknown field type or choice source.", error );
			}
			if ( !ValidatePresentation( field, path, error ) )
			{
				return false;
			}
			for ( std::string const& element : field.m_xmlElementPath )
			{
				if ( !AbilityBehaviorSchema::IsXmlNameValid( element ) )
				{
					return Fail( path, "XML path contains an invalid element name.", error );
				}
			}
			if ( field.m_type == AbilityBehaviorFieldType::Collection )
			{
				if ( !AbilityBehaviorSchema::IsXmlNameValid( field.m_entryElement ) || field.m_children.empty() || !field.m_entryTypes.empty() )
				{
					return Fail( path, "Collection requires a valid entry element and non-empty child fields.", error );
				}
				if ( !field.m_xmlAttribute.empty() || field.m_allowEmpty || field.m_defaultValue || field.m_minValue || field.m_maxValue || !field.m_unit.empty() || !field.m_choices.empty() || field.m_choiceSource != AbilityBehaviorChoices::None )
				{
					return Fail( path, "Collection cannot declare scalar attributes, defaults, bounds, units or choices.", error );
				}
				if ( field.m_maxEntries && field.m_minEntries > *field.m_maxEntries )
				{
					return Fail( path, "Collection minimum entry count exceeds its maximum.", error );
				}
				if ( !ValidateFields( field.m_children, path + "[]", error ) )
				{
					return false;
				}
			}
			else if ( field.m_type == AbilityBehaviorFieldType::BehaviorList )
			{
				if ( field.m_xmlElementPath.empty() || !field.m_entryElement.empty() || !field.m_children.empty() )
				{
					return Fail( path, "BehaviorList requires a dedicated wrapper path and typed entry schemas, without fixed Collection metadata.", error );
				}
				if ( !field.m_xmlAttribute.empty() || field.m_allowEmpty || field.m_defaultValue || field.m_minValue || field.m_maxValue || !field.m_unit.empty() || !field.m_choices.empty() || field.m_choiceSource != AbilityBehaviorChoices::None )
				{
					return Fail( path, "BehaviorList cannot declare scalar attributes, defaults, bounds, units or choices.", error );
				}
				if ( field.m_maxEntries && field.m_minEntries > *field.m_maxEntries )
				{
					return Fail( path, "BehaviorList minimum entry count exceeds its maximum.", error );
				}
				if ( field.m_minEntries > 0 && field.m_entryTypes.empty() )
				{
					return Fail( path, "BehaviorList requires an available type when its minimum entry count is positive.", error );
				}
				std::set< std::string > types;
				for ( AbilityBehaviorEntrySchema const& entryType : field.m_entryTypes )
				{
					if ( !AbilityBehaviorSchema::IsXmlNameValid( entryType.m_typeName ) || !HasText( entryType.m_displayName ) || !types.insert( entryType.m_typeName ).second )
					{
						return Fail( path, "BehaviorList entry types require unique valid XML names and non-blank display names.", error );
					}
					if ( !ValidateFields( entryType.m_fields, path + "[]." + entryType.m_typeName, error ) )
					{
						return false;
					}
				}
			}
			else
			{
				if ( !AbilityBehaviorSchema::IsXmlNameValid( field.m_xmlAttribute ) )
				{
					return Fail( path, "scalar field requires a valid XML attribute name.", error );
				}
				if ( !field.m_entryElement.empty() || field.m_minEntries != 0 || field.m_maxEntries || !field.m_children.empty() || !field.m_entryTypes.empty() )
				{
					return Fail( path, "scalar field cannot declare Collection metadata.", error );
				}
				if ( field.m_type != AbilityBehaviorFieldType::Text && ( field.m_allowEmpty || !field.m_choices.empty() || field.m_choiceSource != AbilityBehaviorChoices::None ) )
				{
					return Fail( path, "allowEmpty and choices are supported only on Text fields.", error );
				}
				if ( !field.m_choices.empty() && field.m_choiceSource != AbilityBehaviorChoices::None )
				{
					return Fail( path, "static choices and a dynamic choice source are mutually exclusive.", error );
				}
				std::set< std::string > choices;
				for ( std::string const& choice : field.m_choices )
				{
					if ( ( choice.empty() && !field.m_allowEmpty ) || !choices.insert( choice ).second )
					{
						return Fail( path, "static choices contain a duplicate or a disallowed empty value.", error );
					}
				}
				if ( ( field.m_minValue && !ValidateBound( field, *field.m_minValue, path, error ) ) || ( field.m_maxValue && !ValidateBound( field, *field.m_maxValue, path, error ) ) )
				{
					return false;
				}
				if ( field.m_minValue && field.m_maxValue && *field.m_minValue > *field.m_maxValue )
				{
					return Fail( path, "minimum value exceeds maximum value.", error );
				}
				if ( field.m_defaultValue && !ValidateScalarValue( field, *field.m_defaultValue, path + ".default", error ) )
				{
					return false;
				}
			}
			if ( !bindings.insert( XmlBinding( field ) ).second )
			{
				return Fail( path, "duplicate sibling XML binding.", error );
			}
		}
		for ( AbilityBehaviorField const& collection : fields )
		{
			if ( collection.m_type != AbilityBehaviorFieldType::Collection && collection.m_type != AbilityBehaviorFieldType::BehaviorList )
			{
				continue;
			}
			std::size_t const wrapperLength = collection.m_xmlElementPath.size();
			for ( std::size_t index = 0; index < fields.size(); ++index )
			{
				AbilityBehaviorField const& field = fields [ index ];
				if ( &field == &collection || field.m_xmlElementPath.size() < wrapperLength )
				{
					continue;
				}
				bool const sameWrapper = std::equal( collection.m_xmlElementPath.begin(), collection.m_xmlElementPath.end(), field.m_xmlElementPath.begin() );
				if ( sameWrapper && collection.m_type == AbilityBehaviorFieldType::BehaviorList )
				{
					return Fail( FieldPath( parent, field, index ), "XML path enters dedicated BehaviorList '" + collection.m_id + "'; declare this field in its entry schemas.", error );
				}
				if ( sameWrapper && field.m_xmlElementPath.size() > wrapperLength && field.m_xmlElementPath [ wrapperLength ] == collection.m_entryElement )
				{
					return Fail( FieldPath( parent, field, index ), "XML path enters Collection '" + collection.m_id + "' entries; declare this field in that Collection's children.", error );
				}
			}
		}
		return true;
	}

	template< typename NumberType >
	bool ReadNumber( char const* text, NumberType& value )
	{
		std::istringstream input( text );
		input.imbue( std::locale::classic() );
		if ( !( input >> value ) )
		{
			return false;
		}
		input >> std::ws;
		return input.eof();
	}

	bool ReadScalar( AbilityBehaviorField const& field, tinyxml2::XMLElement const& element, std::string const& path, std::string& error )
	{
		char const* text = element.Attribute( field.m_xmlAttribute.c_str() );
		if ( !text )
		{
			return field.m_required ? Fail( path, "missing required XML attribute '" + field.m_xmlAttribute + "'.", error ) : true;
		}
		AbilityBehaviorValue value;
		switch ( field.m_type )
		{
			case AbilityBehaviorFieldType::Float:
			{
				float number = 0.f;
				if ( !ReadNumber( text, number ) || !std::isfinite( number ) )
				{
					return Fail( path, "XML attribute must contain one finite number in the float range.", error );
				}
				value = number;
				break;
			}
			case AbilityBehaviorFieldType::Int:
			{
				int number = 0;
				if ( !ReadNumber( text, number ) )
				{
					return Fail( path, "XML attribute must contain one whole number in the int range.", error );
				}
				value = number;
				break;
			}
			case AbilityBehaviorFieldType::Bool:
			{
				std::string const boolean = text;
				if ( boolean != "true" && boolean != "false" && boolean != "1" && boolean != "0" )
				{
					return Fail( path, "XML boolean must be exactly true, false, 1 or 0.", error );
				}
				value = boolean == "true" || boolean == "1";
				break;
			}
			case AbilityBehaviorFieldType::Text:
				value = std::string( text );
				break;
			default:
				return Fail( path, "cannot read a non-scalar XML attribute.", error );
		}
		return ValidateScalarValue( field, value, path, error );
	}

	bool ValidateXmlFields( std::vector< AbilityBehaviorField > const& fields, tinyxml2::XMLElement const& element, std::string const& parent, std::string& error )
	{
		for ( std::size_t index = 0; index < fields.size(); ++index )
		{
			AbilityBehaviorField const& field = fields [ index ];
			std::string const path = FieldPath( parent, field, index );
			tinyxml2::XMLElement const* target = &element;
			for ( std::string const& name : field.m_xmlElementPath )
			{
				target = target->FirstChildElement( name.c_str() );
				if ( !target )
				{
					break;
				}
				if ( target->NextSiblingElement( name.c_str() ) )
				{
					return Fail( path, "XML path element '" + name + "' must occur at most once.", error );
				}
			}
			if ( !target )
			{
				if ( field.m_required || ( ( field.m_type == AbilityBehaviorFieldType::Collection || field.m_type == AbilityBehaviorFieldType::BehaviorList ) && field.m_minEntries > 0 ) )
				{
					return Fail( path, "missing required XML element path.", error );
				}
				continue;
			}
			if ( field.m_type == AbilityBehaviorFieldType::BehaviorList )
			{
				std::size_t count = 0;
				for ( tinyxml2::XMLNode const* node = target->FirstChild(); node; node = node->NextSibling() )
				{
					tinyxml2::XMLElement const* entry = node->ToElement();
					if ( !entry )
					{
						if ( node->ToComment() || ( node->ToText() && !HasText( node->Value() ) ) )
						{
							continue;
						}
						return Fail( path, "BehaviorList accepts only behavior elements, comments and formatting whitespace.", error );
					}
					++count;
					if ( field.m_maxEntries && count > *field.m_maxEntries )
					{
						return Fail( path, "BehaviorList exceeds its maximum entry count.", error );
					}
					AbilityBehaviorEntrySchema const* entryType = AbilityBehaviorSchema::FindEntrySchema( field, entry->Name() );
					if ( !entryType )
					{
						return Fail( path, "unknown behavior entry type '" + std::string( entry->Name() ) + "'.", error );
					}
					if ( !ValidateXmlFields( entryType->m_fields, *entry, path + "[" + std::to_string( count ) + "]." + entryType->m_typeName, error ) )
					{
						return false;
					}
				}
				if ( count < field.m_minEntries )
				{
					return Fail( path, "BehaviorList has fewer than its minimum entry count.", error );
				}
				continue;
			}
			if ( field.m_type != AbilityBehaviorFieldType::Collection )
			{
				if ( !ReadScalar( field, *target, path, error ) )
				{
					return false;
				}
				continue;
			}
			std::size_t count = 0;
			AbilityBehaviorField const* key = field.m_uniqueEntryFieldId.empty() ? nullptr : FindChildField( field, field.m_uniqueEntryFieldId );
			std::set< std::string > usedKeys;
			for ( tinyxml2::XMLElement const* entry = target->FirstChildElement( field.m_entryElement.c_str() ); entry; entry = entry->NextSiblingElement( field.m_entryElement.c_str() ) )
			{
				++count;
				if ( field.m_maxEntries && count > *field.m_maxEntries )
				{
					return Fail( path, "Collection exceeds its maximum entry count.", error );
				}
				std::string const entryPath = path + "[" + std::to_string( count ) + "]";
				if ( !ValidateXmlFields( field.m_children, *entry, entryPath, error ) )
				{
					return false;
				}
				if ( key )
				{

					tinyxml2::XMLElement const* keyElement = entry;
					for ( std::string const& name : key->m_xmlElementPath )
					{
						keyElement = keyElement->FirstChildElement( name.c_str() );
					}
					char const* value = keyElement->Attribute( key->m_xmlAttribute.c_str() );
					if ( !usedKeys.emplace( value ).second )
					{
						return Fail( entryPath + "." + key->m_id, "duplicate " + key->m_label + " '" + value + "' in " + field.m_label + ".", error );
					}
				}
			}
			if ( count < field.m_minEntries )
			{
				return Fail( path, "Collection has fewer than its minimum entry count.", error );
			}
		}
		return true;
	}
}

AbilityBehaviorEntrySchema const* AbilityBehaviorSchema::FindEntrySchema( AbilityBehaviorField const& field, std::string_view typeName )
{
	if ( field.m_type != AbilityBehaviorFieldType::BehaviorList )
	{
		return nullptr;
	}
	for ( AbilityBehaviorEntrySchema const& entryType : field.m_entryTypes )
	{
		if ( entryType.m_typeName == typeName )
		{
			return &entryType;
		}
	}
	return nullptr;
}

bool AbilityBehaviorSchema::IsXmlNameValid( std::string const& name )
{
	if ( name.empty() || ( !IsAsciiLetter( name.front() ) && name.front() != '_' ) )
	{
		return false;
	}
	for ( char character : name )
	{
		if ( !IsAsciiLetter( character ) && !IsAsciiDigit( character ) && character != '_' && character != '.' && character != '-' )
		{
			return false;
		}
	}
	return true;
}

bool AbilityBehaviorSchema::ValidateMetadata( std::vector< AbilityBehaviorField > const& fields, std::string& error )
{
	error.clear();
	return ValidateFields( fields, "", error );
}

bool AbilityBehaviorSchema::ValidateXml( std::vector< AbilityBehaviorField > const& fields, tinyxml2::XMLElement const& element, std::string& error )
{
	if ( !ValidateMetadata( fields, error ) )
	{
		return false;
	}
	char const* name = element.Name();
	return ValidateXmlFields( fields, element, name ? name : "<behavior>", error );
}
