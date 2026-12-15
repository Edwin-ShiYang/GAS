#include "Game/DesignerAbilityDocument.hpp"
#include "Game/DesignerXmlFile.hpp"
#include "Game/GameplayEffectAssetLibrary.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <locale>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <set>

using XmlDocument = tinyxml2::XMLDocument;
using XmlElement = tinyxml2::XMLElement;

//-----------------------------------------------------------------------------------------------
static std::string MakeAbilityAssetFileName( std::string const& abilityTag )
{
	std::string const prefix = "Ability.";
	std::string skillName    = abilityTag;
	if ( skillName.compare( 0, prefix.size(), prefix ) == 0 )
	{
		skillName.erase( 0, prefix.size() );
	}
	std::replace( skillName.begin(), skillName.end(), '.', '_' );
	return "GA_" + skillName + ".xml";
}

namespace
{
	std::string AttributeText( XmlElement const& element, char const* name )
	{
		char const* value = element.Attribute( name );
		return value ? value : "";
	}

	//-----------------------------------------------------------------------------------------------
	bool LoadEffectNames( std::string const& directory, std::vector< std::string >& names, std::string& error )
	{
		GameplayEffectAssetLibrary assets( directory );
		if ( !assets.Refresh( error ) )
		{
			return false;
		}
		std::vector< std::string > effectNames;
		effectNames.reserve( assets.GetAssets().size() );
		for ( GameplayEffectAssetEntry const& entry : assets.GetAssets() )
		{
			effectNames.push_back( entry.m_effectId );
		}
		std::sort( effectNames.begin(), effectNames.end() );
		names = std::move( effectNames );
		return true;
	}

	bool ReadNumber( XmlElement const& element, char const* name, float& value, std::string& error )
	{
		if ( element.Attribute( name ) && element.QueryFloatAttribute( name, &value ) != tinyxml2::XML_SUCCESS )
		{
			error = std::string( "Expected numeric XML attribute: " ) + name;
			return false;
		}
		return true;
	}

	bool UsesDefaultEffect( std::string const& type )
	{
		return type == "AOE" || type == "Projectile";
	}

	bool Positive( float value )
	{
		return std::isfinite( value ) && value > 0.f;
	}

	bool ReadCancellationRules( XmlElement const& element, AbilityDraft& draft, std::string& error )
	{
		draft.m_canBeCanceled = false;
		draft.m_cancelAbilitiesWithTags.clear();
		if ( char const* attribute = element.Attribute( "canBeCanceled" ) )
		{
			std::string const value = attribute;
			if ( value != "true" && value != "false" && value != "1" && value != "0" )
			{
				error = draft.m_tag + ": canBeCanceled must be true, false, 1 or 0.";
				return false;
			}
			draft.m_canBeCanceled = value == "true" || value == "1";
		}
		XmlElement const* rules = element.FirstChildElement( "CancelAbilitiesWithTags" );
		if ( !rules )
		{
			return true;
		}
		if ( rules->NextSiblingElement( "CancelAbilitiesWithTags" ) )
		{
			error = draft.m_tag + ": expected at most one CancelAbilitiesWithTags element.";
			return false;
		}
		for ( XmlElement const* entry = rules->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
		{
			std::string const name = AttributeText( *entry, "name" );
			if ( std::string( entry->Name() ) != "Tag" || entry->FirstChildElement() || name.empty() )
			{
				error = draft.m_tag + ": cancellation rules require leaf Tag elements with a name.";
				return false;
			}
			draft.m_cancelAbilitiesWithTags.push_back( name );
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool ReadDraft( XmlElement const& element, AbilityDraft& draft, std::string& error )
	{
		draft.m_tag = AttributeText( element, "tag" );
		draft.m_type = AttributeText( element, "type" );
		draft.m_cooldownTag = AttributeText( element, "cooldownTag" );
		draft.m_animationTrigger = AttributeText( element, "animationTrigger" );
		draft.m_effect = AttributeText( element, "effect" );
		if ( draft.m_tag.empty() || draft.m_type.empty() )
		{
			error = "Every ability needs a tag and type.";
			return false;
		}
		if ( !ReadCancellationRules( element, draft, error ) )
		{
			return false;
		}
		draft.m_allowMovementWhileCasting = false;
		if ( char const* text = element.Attribute( "allowMovementWhileCasting" ); text && draft.m_type == "Configured" )
		{
			std::string_view const value( text );
			if ( value != "true" && value != "false" && value != "1" && value != "0" )
			{
				error = draft.m_tag + ": allowMovementWhileCasting must be true, false, 1 or 0.";
				return false;
			}
			draft.m_allowMovementWhileCasting = value == "true" || value == "1";
		}
		if ( element.Attribute( "cooldownDuration" ) && element.QueryFloatAttribute( "cooldownDuration", &draft.m_cooldownDuration ) != tinyxml2::XML_SUCCESS )
		{
			error = draft.m_tag + ": cooldownDuration is not a number. Repair the source XML first.";
			return false;
		}
		if ( XmlElement const* tags = element.FirstChildElement( "ActivationBlockedTags" ) )
		{
			for ( XmlElement const* tag = tags->FirstChildElement( "Tag" ); tag; tag = tag->NextSiblingElement( "Tag" ) )
			{
				draft.m_blockedTags.push_back( AttributeText( *tag, "name" ) );
			}
		}
		if ( XmlElement const* projectile = element.FirstChildElement( "Projectile" ) )
		{
			draft.m_projectile = AttributeText( *projectile, "ref" );
		}
		if ( XmlElement const* elements = element.FirstChildElement( "ElementEffects" ) )
		{
			for ( XmlElement const* mapping = elements->FirstChildElement( "Element" ); mapping; mapping = mapping->NextSiblingElement( "Element" ) )
			{
				draft.m_elementEffects.emplace_back( AttributeText( *mapping, "tag" ), AttributeText( *mapping, "effect" ) );
			}
		}
		if ( draft.m_type == "Configured" )
		{
			if ( element.Attribute( "effect" ) )
			{
				error = "Configured effects belong inside Actions, not on the ability root.";
				return false;
			}
			return DesignerAbilityActions::Read( element, draft.m_actions, error );
		}
		if ( draft.m_type == "AOE" && !ReadNumber( element, "radius", draft.m_radius, error ) )
		{
			return false;
		}
		if ( draft.m_type != "Melee" )
		{
			return true;
		}
		XmlElement const* melee = element.FirstChildElement( "Melee" );
		XmlElement const* onHit = element.FirstChildElement( "OnHit" );
		if ( element.Attribute( "effect" ) || !melee || melee->NextSiblingElement( "Melee" ) || !onHit || onHit->NextSiblingElement( "OnHit" ) )
		{
			error = draft.m_tag + ": expected one Melee and one OnHit, without a root effect attribute.";
			return false;
		}
		if ( melee->QueryFloatAttribute( "range", &draft.m_hitRange ) != tinyxml2::XML_SUCCESS || melee->QueryFloatAttribute( "angleDegrees", &draft.m_angleDegrees ) != tinyxml2::XML_SUCCESS )
		{
			error = draft.m_tag + ": Melee needs numeric range and angleDegrees.";
			return false;
		}
		for ( XmlElement const* action = onHit->FirstChildElement(); action; action = action->NextSiblingElement() )
		{
			if ( std::string( action->Name() ) != "ApplyEffect" )
			{
				error = draft.m_tag + ": this editor cannot safely edit the unsupported OnHit action " + action->Name();
				return false;
			}
			draft.m_effects.push_back( { AttributeText( *action, "effectId" ), static_cast< int >( draft.m_effects.size() ) } );
		}
		return true;
	}

	template< typename ValueType >
	struct DraftFieldBinding
	{
		char const* m_abilityType;
		char const* m_element;
		char const* m_attribute;
		ValueType AbilityDraft::* m_member;
	};

	DraftFieldBinding< float > const FLOAT_DRAFT_FIELDS [] =
	{
		{ "*", "", "cooldownDuration", &AbilityDraft::m_cooldownDuration },
		{ "*", "", "radius", &AbilityDraft::m_radius },
		{ "Melee", "Melee", "range", &AbilityDraft::m_hitRange },
		{ "Melee", "Melee", "angleDegrees", &AbilityDraft::m_angleDegrees }
	};

	DraftFieldBinding< std::string > const TEXT_DRAFT_FIELDS [] =
	{
		{ "*", "", "animationTrigger", &AbilityDraft::m_animationTrigger },
		{ "*", "", "effect", &AbilityDraft::m_effect },
		{ "*", "Projectile", "ref", &AbilityDraft::m_projectile }
	};

	template< typename ValueType, std::size_t Count >
	ValueType AbilityDraft::* FindDraftMember( AbilityDraft const& draft, DesignerField const& field, DraftFieldBinding< ValueType > const ( &bindings ) [ Count ] )
	{
		for ( DraftFieldBinding< ValueType > const& binding : bindings )
		{
			bool const matchesType = std::string( binding.m_abilityType ) == "*" || draft.m_type == binding.m_abilityType;
			bool const matchesPath = binding.m_element [ 0 ] == '\0' ? field.m_xmlElementPath.empty() : field.m_xmlElementPath.size() == 1 && field.m_xmlElementPath.front() == binding.m_element;

			if ( matchesType && matchesPath && field.m_xmlAttribute == binding.m_attribute )
			{
				return binding.m_member;
			}
		}

		return nullptr;
	}

	bool IsXmlNameValid( std::string const& name )
	{
		for ( std::size_t index = 0; index < name.size(); ++index )
		{
			char const character = name [ index ];
			bool const letter = ( character >= 'A' && character <= 'Z' ) || ( character >= 'a' && character <= 'z' );
			bool const digit = character >= '0' && character <= '9';

			if ( !letter && character != '_' && ( index == 0 || ( !digit && character != '-' && character != '.' ) ) )
			{
				return false;
			}
		}

		return !name.empty();
	}

	bool ValidateSchemaXmlBindings( DesignerAbilitySchema const& schema, std::string& error )
	{
		if ( !schema.ValidateMetadata( error ) )
		{
			return false;
		}

		std::set< std::pair< std::vector< std::string >, std::string > > locations;

		for ( DesignerField const& field : schema.m_fields )
		{
			if ( !IsXmlNameValid( field.m_xmlAttribute ) )
			{
				error = "Field requires a valid XML attribute: " + field.m_id;
				return false;
			}

			for ( std::string const& element : field.m_xmlElementPath )
			{
				if ( !IsXmlNameValid( element ) )
				{
					error = "Invalid XML element path for field: " + field.m_id;
					return false;
				}
			}

			if ( field.m_xmlElementPath.empty() && field.m_xmlAttribute == "canBeCanceled" )
			{
				error = "Cancellation settings use their dedicated editor: " + field.m_id;
				return false;
			}

			if ( field.m_xmlElementPath.empty() && ( field.m_xmlAttribute == "tag" || field.m_xmlAttribute == "type" || field.m_xmlAttribute == "cooldownTag" ) )
			{
				error = "Skill identity cannot be edited through a value field: " + field.m_id;
				return false;
			}

			if ( !field.m_xmlElementPath.empty() )
			{
				std::string const& first = field.m_xmlElementPath.front();

				if ( first == "Actions" || first == "OnHit" || first == "ActivationBlockedTags" || first == "ElementEffects" || first == "CancelAbilitiesWithTags" )
				{
					error = "Collection entries require their existing collection editor: " + field.m_id;
					return false;
				}
			}

			if ( !locations.emplace( field.m_xmlElementPath, field.m_xmlAttribute ).second )
			{
				error = "Multiple fields target the same XML attribute: " + field.m_id;
				return false;
			}
		}

		return true;
	}

	bool ReadDraftField( AbilityDraft const& draft, DesignerField const& field, DesignerFieldValue& value, std::string& error )
	{
		if ( auto floatMember = FindDraftMember( draft, field, FLOAT_DRAFT_FIELDS ) )
		{
			value = draft.*floatMember;
		}
		else if ( auto textMember = FindDraftMember( draft, field, TEXT_DRAFT_FIELDS ) )
		{
			value = draft.*textMember;
		}
		else
		{
			auto const found = draft.m_additionalFields.find( field.m_id );

			if ( found == draft.m_additionalFields.end() )
			{
				error = "Draft is missing registered field: " + field.m_id;
				return false;
			}

			value = found->second;
		}

		if ( value.index() != static_cast< std::size_t >( field.GetType() ) )
		{
			error = "Draft value type does not match field: " + field.m_id;
			return false;
		}

		return true;
	}

	bool WriteDraftField( AbilityDraft& draft, DesignerField const& field, DesignerFieldValue const& value, std::string& error )
	{
		if ( value.index() != static_cast< std::size_t >( field.GetType() ) )
		{
			error = "Draft value type does not match field: " + field.m_id;
			return false;
		}

		if ( auto floatMember = FindDraftMember( draft, field, FLOAT_DRAFT_FIELDS ) )
		{
			float const* number = std::get_if< float >( &value );

			if ( !number )
			{
				error = "XML attribute is already represented by a float draft member: " + field.m_id;
				return false;
			}

			draft.*floatMember = *number;
		}
		else if ( auto textMember = FindDraftMember( draft, field, TEXT_DRAFT_FIELDS ) )
		{
			std::string const* text = std::get_if< std::string >( &value );

			if ( !text )
			{
				error = "XML attribute is already represented by a text draft member: " + field.m_id;
				return false;
			}

			draft.*textMember = *text;
		}
		else
		{
			draft.m_additionalFields.insert_or_assign( field.m_id, value );
		}

		return true;
	}

	bool ReadDraftSchemaValues( AbilityDraft const& draft, DesignerFieldValues& values, std::string& error )
	{
		DesignerAbilitySchema const* schema = DesignerAbilitySchemaRegistry::Find( draft.m_type );
		DesignerFieldValues result;

		if ( !schema )
		{
			if ( !draft.m_additionalFields.empty() )
			{
				error = "Draft has additional fields without a registered schema: " + draft.m_type;
				return false;
			}

			values.swap( result );
			return true;
		}

		if ( !ValidateSchemaXmlBindings( *schema, error ) )
		{
			return false;
		}

		for ( auto const& entry : draft.m_additionalFields )
		{
			auto const field = std::find_if( schema->m_fields.begin(), schema->m_fields.end(), [ &entry ] ( DesignerField const& candidate ) { return candidate.m_id == entry.first; } );

			if ( field == schema->m_fields.end() || FindDraftMember( draft, *field, FLOAT_DRAFT_FIELDS ) || FindDraftMember( draft, *field, TEXT_DRAFT_FIELDS ) )
			{
				error = "Unknown or duplicated draft field: " + entry.first;
				return false;
			}
		}

		for ( DesignerField const& field : schema->m_fields )
		{
			DesignerFieldValue value;

			if ( !ReadDraftField( draft, field, value, error ) )
			{
				return false;
			}

			result.emplace( field.m_id, std::move( value ) );
		}

		values.swap( result );
		return true;
	}

	bool FindFieldElement( XmlElement const& root, DesignerField const& field, XmlElement const*& result, std::string& error )
	{
		result = &root;

		for ( std::string const& name : field.m_xmlElementPath )
		{
			XmlElement const* child = result->FirstChildElement( name.c_str() );

			if ( !child )
			{
				result = nullptr;
				return true;
			}

			if ( child->NextSiblingElement( name.c_str() ) )
			{
				error = "Field XML path contains repeated elements: " + field.m_id;
				return false;
			}

			result = child;
		}

		return true;
	}

	template< typename ValueType >
	bool ParseFieldNumber( char const* text, ValueType& value )
	{
		std::istringstream stream( text );
		stream.imbue( std::locale::classic() );
		ValueType parsed {};

		if ( !( stream >> parsed ) )
		{
			return false;
		}

		stream >> std::ws;

		if ( !stream.eof() )
		{
			return false;
		}

		value = parsed;
		return true;
	}

	bool ReadFieldXmlValue( XmlElement const& element, DesignerField const& field, DesignerFieldValue& value, std::string& error )
	{
		char const* text = element.Attribute( field.m_xmlAttribute.c_str() );

		if ( !text )
		{
			return true;
		}

		switch ( field.GetType() )
		{
			case DesignerFieldType::Float:
			{
				float number = 0.f;

				if ( ParseFieldNumber( text, number ) && std::isfinite( number ) )
				{
					value = number;
					return true;
				}
				break;
			}
			case DesignerFieldType::Int:
			{
				int number = 0;

				if ( ParseFieldNumber( text, number ) )
				{
					value = number;
					return true;
				}
				break;
			}
			case DesignerFieldType::Bool:
			{
				std::istringstream stream( text );
				std::string token;
				stream >> token;
				stream >> std::ws;

				if ( stream.eof() && ( token == "true" || token == "false" || token == "1" || token == "0" ) )
				{
					value = token == "true" || token == "1";
					return true;
				}
				break;
			}
			case DesignerFieldType::Text:
				value = std::string( text );
				return true;
		}

		error = "Invalid XML value for field: " + field.m_id;
		return false;
	}

	bool ReadRegisteredDraftFields( XmlElement const* element, AbilityDraft& draft, std::string& error )
	{
		DesignerAbilitySchema const* schema = DesignerAbilitySchemaRegistry::Find( draft.m_type );

		if ( !schema )
		{
			return true;
		}

		DesignerFieldValues defaults;

		if ( !ValidateSchemaXmlBindings( *schema, error ) || !schema->ReadDefaultValues( defaults, error ) )
		{
			return false;
		}

		for ( DesignerField const& field : schema->m_fields )
		{
			auto const found = defaults.find( field.m_id );

			if ( found == defaults.end() )
			{
				error = "Schema is missing a default value: " + field.m_id;
				return false;
			}

			DesignerFieldValue value = found->second;

			if ( element )
			{
				XmlElement const* fieldElement = nullptr;

				if ( !FindFieldElement( *element, field, fieldElement, error ) || ( fieldElement && !ReadFieldXmlValue( *fieldElement, field, value, error ) ) )
				{
					return false;
				}
			}

			if ( !WriteDraftField( draft, field, value, error ) )
			{
				return false;
			}
		}

		return true;
	}

	bool RegisteredFieldsDiffer( AbilityDraft const& source, AbilityDraft const& draft )
	{
		if ( source.m_type != draft.m_type || source.m_additionalFields != draft.m_additionalFields )
		{
			return true;
		}

		DesignerAbilitySchema const* schema = DesignerAbilitySchemaRegistry::Find( draft.m_type );

		if ( !schema )
		{
			return !draft.m_additionalFields.empty();
		}

		for ( DesignerField const& field : schema->m_fields )
		{
			DesignerFieldValue sourceValue;
			DesignerFieldValue draftValue;
			std::string error;

			if ( !ReadDraftField( source, field, sourceValue, error ) || !ReadDraftField( draft, field, draftValue, error ) || sourceValue != draftValue )
			{
				return true;
			}
		}

		return false;
	}

	void PatchCancellationRules( XmlDocument& document, XmlElement& element, AbilityDraft const* source, AbilityDraft const& draft )
	{
		if ( source ? source->m_canBeCanceled != draft.m_canBeCanceled : draft.m_canBeCanceled )
		{
			element.SetAttribute( "canBeCanceled", draft.m_canBeCanceled );
		}
		if ( source && source->m_cancelAbilitiesWithTags == draft.m_cancelAbilitiesWithTags )
		{
			return;
		}
		for ( XmlElement* rules = element.FirstChildElement( "CancelAbilitiesWithTags" ); rules; )
		{
			XmlElement* next = rules->NextSiblingElement( "CancelAbilitiesWithTags" );
			element.DeleteChild( rules );
			rules = next;
		}
		if ( draft.m_cancelAbilitiesWithTags.empty() )
		{
			return;
		}
		XmlElement* rules = document.NewElement( "CancelAbilitiesWithTags" );
		element.InsertEndChild( rules );
		for ( std::string const& name : draft.m_cancelAbilitiesWithTags )
		{
			XmlElement* entry = document.NewElement( "Tag" );
			entry->SetAttribute( "name", name.c_str() );
			rules->InsertEndChild( entry );
		}
	}

	//-----------------------------------------------------------------------------------------------
	XmlElement* FinishRegisteredPatch( XmlDocument& document, XmlElement& element, AbilityDraft const* source, AbilityDraft const& draft )
	{
		PatchCancellationRules( document, element, source, draft );
		bool const savedAllowsMovement = source && source->m_allowMovementWhileCasting;
		if ( draft.m_type == "Configured" && savedAllowsMovement != draft.m_allowMovementWhileCasting )
		{
			element.SetAttribute( "allowMovementWhileCasting", draft.m_allowMovementWhileCasting );
		}
		DesignerFieldValues values;
		std::string error;

		if ( !ReadDraftSchemaValues( draft, values, error ) )
		{
			return nullptr;
		}

		DesignerAbilitySchema const* schema = DesignerAbilitySchemaRegistry::Find( draft.m_type );

		if ( !schema )
		{
			return &element;
		}

		for ( DesignerField const& field : schema->m_fields )
		{
			DesignerFieldValue const& value = values.at( field.m_id );

			if ( !field.ValidateValue( value, error ) )
			{
				return nullptr;
			}

			if ( source )
			{
				DesignerFieldValue original;

				if ( !ReadDraftField( *source, field, original, error ) )
				{
					return nullptr;
				}

				if ( original == value )
				{
					continue;
				}
			}

			XmlElement* target = &element;

			for ( std::string const& name : field.m_xmlElementPath )
			{
				XmlElement* child = target->FirstChildElement( name.c_str() );

				if ( child && child->NextSiblingElement( name.c_str() ) )
				{
					return nullptr;
				}

				if ( !child )
				{
					child = document.NewElement( name.c_str() );
					target->InsertEndChild( child );
				}

				target = child;
			}

			std::visit( [ target, &field ] ( auto const& typedValue )
						{
							using ValueType = std::decay_t< decltype( typedValue ) >;

							if constexpr ( std::is_same_v< ValueType, std::string > )
							{
								target->SetAttribute( field.m_xmlAttribute.c_str(), typedValue.c_str() );
							}
							else
							{
								target->SetAttribute( field.m_xmlAttribute.c_str(), typedValue );
							}
						}, value );
		}

		return &element;
	}

	bool IsWellFormedEditorTag( std::string const& tag )
	{
		bool emptySegment = true;
		for ( char character : tag )
		{
			if ( character == '.' )
			{
				if ( emptySegment )
				{
					return false;
				}
				emptySegment = true;
				continue;
			}
			bool const isLetter = ( character >= 'A' && character <= 'Z' ) || ( character >= 'a' && character <= 'z' );
			bool const isDigit = character >= '0' && character <= '9';
			if ( !isLetter && !isDigit && character != '_' )
			{
				return false;
			}
			emptySegment = false;
		}
		return !emptySegment;
	}

	std::string GetNewAbilityIdentityError( std::vector< AbilityDraft > const& abilities, std::string const& abilityTag, std::string const& cooldownTag, bool needsCooldown )
	{
		if ( abilityTag.compare( 0, 8, "Ability." ) != 0 || !IsWellFormedEditorTag( abilityTag ) )
		{
			return "Use an Ability.* tag with letters, digits, underscores and non-empty dot-separated segments.";
		}
		if ( needsCooldown && cooldownTag.empty() )
		{
			return "A positive cooldown requires a new cooldown tag.";
		}
		if ( !cooldownTag.empty() && ( cooldownTag.compare( 0, 9, "Cooldown." ) != 0 || !IsWellFormedEditorTag( cooldownTag ) ) )
		{
			return "Use a Cooldown.* tag with letters, digits, underscores and non-empty dot-separated segments.";
		}
		for ( AbilityDraft const& ability : abilities )
		{
			if ( ability.m_tag == abilityTag )
			{
				return "An ability already uses this tag: " + abilityTag;
			}
			if ( !cooldownTag.empty() && ability.m_cooldownTag == cooldownTag )
			{
				return "Choose an independent cooldown tag; this one is already used: " + cooldownTag;
			}
		}
		return {};
	}

	bool SaveNewAbilityTags( std::string const& path, std::string const& abilityTag, std::string const& cooldownTag, std::string& backupPath, std::string& error )
	{
		if ( path.empty() )
		{
			error = "No gameplay tag XML path is configured.";
			return false;
		}
		std::string source;
		if ( !DesignerXmlFile::Read( path, source, error ) )
		{
			return false;
		}
		XmlDocument document;
		if ( document.Parse( source.c_str(), source.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() || std::string( document.RootElement()->Name() ) != "Definitions" )
		{
			error = "Invalid gameplay tag XML: " + path;
			return false;
		}
		XmlElement* root = document.RootElement();
		std::set< std::string > names;
		for ( XmlElement const* element = root->FirstChildElement(); element; element = element->NextSiblingElement() )
		{
			std::string const name = AttributeText( *element, "name" );
			if ( std::string( element->Name() ) != "Tag" || !IsWellFormedEditorTag( name ) || !names.insert( name ).second )
			{
				error = "Gameplay tag XML contains an unsupported element, invalid name or duplicate tag: " + path;
				return false;
			}
		}
		bool changed = false;
		std::string const requiredTags [] = { abilityTag, cooldownTag };
		for ( std::string const& name : requiredTags )
		{
			if ( !name.empty() && names.insert( name ).second )
			{
				XmlElement* element = document.NewElement( "Tag" );
				element->SetAttribute( "name", name.c_str() );
				root->InsertEndChild( element );
				changed = true;
			}
		}
		if ( !changed )
		{
			return true;
		}
		if ( !DesignerXmlFile::CheckWritable( path, error ) )
		{
			return false;
		}
		tinyxml2::XMLPrinter printer;
		document.Print( &printer );
		return DesignerXmlFile::Save( path, source, printer.CStr(), backupPath, error );
	}

}

static bool LoadEditorTagNames( std::string const& path, std::vector< std::string >& names, std::string& error )
{
	std::string source;
	if ( !DesignerXmlFile::Read( path, source, error ) )
	{
		return false;
	}
	XmlDocument xml;
	if ( xml.Parse( source.c_str(), source.size() ) != tinyxml2::XML_SUCCESS || !xml.RootElement() || std::string( xml.RootElement()->Name() ) != "Definitions" )
	{
		error = "Invalid gameplay tag XML: " + path;
		return false;
	}
	std::set< std::string > unique;
	for ( XmlElement const* element = xml.RootElement()->FirstChildElement(); element; element = element->NextSiblingElement() )
	{
		std::string const name = AttributeText( *element, "name" );
		if ( std::string( element->Name() ) != "Tag" || !IsWellFormedEditorTag( name ) || !unique.insert( name ).second )
		{
			error = "Gameplay tag XML contains an invalid or duplicate entry: " + path;
			return false;
		}
	}
	names.assign( unique.begin(), unique.end() );
	return true;
}

//-----------------------------------------------------------------------------------------------
static void AppendAssetIdentityTags( AbilityDraft const& draft, std::vector< std::string >& names )
{
	std::string const identities [] = { draft.m_tag, draft.m_cooldownTag };
	char const* const prefixes [] = { "Ability.", "Cooldown." };
	for ( size_t index = 0; index < 2; ++index )
	{
		std::string const& identity = identities [ index ];
		if ( identity.rfind( prefixes [ index ], 0 ) == 0 && IsWellFormedEditorTag( identity ) )
		{
			names.push_back( identity );
		}
	}
	std::sort( names.begin(), names.end() );
	names.erase( std::unique( names.begin(), names.end() ), names.end() );
}

//-----------------------------------------------------------------------------------------------
static bool IsValidEditorAssetName( std::string const& name )
{
	if ( name.find_first_not_of( ' ' ) == std::string::npos || name.size() > INT_MAX )
	{
		return false;
	}
	if ( !MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), static_cast< int >( name.size() ), nullptr, 0 ) )
	{
		return false;
	}
	for ( size_t index = 0; index < name.size(); ++index )
	{
		unsigned char const ch = static_cast< unsigned char >( name[index] );
		if ( ch < 32 || ch == 127 || ( ch == 0xc2 && index + 1 < name.size() && static_cast< unsigned char >( name[index + 1] ) <= 0x9f ) )
		{
			return false;
		}
	}
	return name.find( "\xef\xbf\xbe" ) == std::string::npos && name.find( "\xef\xbf\xbf" ) == std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool AppendAbilityDraft( XmlElement const* element, std::vector< AbilityDraft >& abilities, std::set< std::string >& tags, std::string& error )
{
	if ( !element || std::string( element->Name() ) != "GameplayAbilityDefinition" )
	{
		error = "Expected a GameplayAbilityDefinition element.";
		return false;
	}
	AbilityDraft draft;
	if ( !ReadDraft( *element, draft, error ) || !ReadRegisteredDraftFields( element, draft, error ) )
	{
		return false;
	}
	if ( !tags.insert( draft.m_tag ).second )
	{
		error = "Duplicate ability tag: " + draft.m_tag;
		return false;
	}
	abilities.push_back( std::move( draft ) );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::Load( std::string const& path, std::string const& effectsDirectory, std::string const& tagsPath, std::string& error )
{
	return Load( path, effectsDirectory, tagsPath, {}, error );
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::Load( std::string const& path, std::string const& effectsDirectory, std::string const& tagsPath, std::string const& assetsDirectory, std::string& error )
{
	if ( HasChanges() )
	{
		error = "Discard or save the draft before reloading.";
		return false;
	}
	if ( path.empty() && assetsDirectory.empty() )
	{
		error = "An ability XML path or asset directory is required.";
		return false;
	}
	if ( tagsPath.empty() )
	{
		error = "A gameplay tag XML path is required.";
		return false;
	}
	std::string text;
	std::vector<std::string> effects;
	std::vector< std::string > tagNames;
	if ( ( !path.empty() && !DesignerXmlFile::Read( path, text, error ) ) || !LoadEffectNames( effectsDirectory, effects, error ) || !LoadEditorTagNames( tagsPath, tagNames, error ) )
	{
		return false;
	}
	std::vector<AbilityDraft> abilities;
	std::set<std::string> tags;
	std::vector< SavedSource > sources;
	std::optional< AbilityAssetLibrary > assets;
	if ( !path.empty() )
	{
		XmlDocument document;
		if ( document.Parse( text.c_str(), text.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() || std::string( document.RootElement()->Name() ) != "Definitions" )
		{
			error = "Invalid ability XML: " + path + ". Repair the XML and click Reload.";
			return false;
		}
		for ( XmlElement const* element = document.RootElement()->FirstChildElement(); element; element = element->NextSiblingElement() )
		{
			if ( !AppendAbilityDraft( element, abilities, tags, error ) )
			{
				return false;
			}
			sources.push_back( { { false, {}, {}, path }, {}, {} } );
		}
	}
	if ( !assetsDirectory.empty() )
	{
		assets.emplace( assetsDirectory );
		if ( !assets->Refresh( error ) )
		{
			return false;
		}
		for ( AbilityAssetEntry const& entry : assets->GetAssets() )
		{
			std::string const& name = entry.m_asset.GetDisplayName();
			if ( !IsValidEditorAssetName( name ) )
			{
				error = "Invalid ability asset display name in " + entry.m_path;
				return false;
			}
			std::string const& definition = entry.m_asset.GetDefinitionXml();
			XmlDocument xml;
			if ( xml.Parse( definition.data(), definition.size() ) != tinyxml2::XML_SUCCESS )
			{
				error = "Invalid ability definition XML in " + entry.m_path;
				return false;
			}
			if ( !AppendAbilityDraft( xml.RootElement(), abilities, tags, error ) )
			{
				error = entry.m_path + ": " + error;
				return false;
			}
			AppendAssetIdentityTags( abilities.back(), tagNames );
			sources.push_back( { { true, entry.m_asset.GetId(), name, entry.m_path }, entry.m_source, definition } );
		}
	}
	std::string const selectedTag = m_draft.m_tag;
	AbilityEditorSource const selectedSource = m_draftSource;
	m_path = path;
	m_effectsDirectory = effectsDirectory;
	m_tagsPath = tagsPath;
	m_source = std::move( text );
	m_abilities = std::move( abilities );
	m_savedSources = std::move( sources );
	m_assets = std::move( assets );
	m_effectNames = std::move( effects );
	m_tagNames = std::move( tagNames );
	m_previousSelection = -1;
	m_selected = -1;
	m_isNewAbility = false;
	m_draft = AbilityDraft();
	m_draftSource = {};
	for ( size_t index = 0; index < m_abilities.size(); ++index )
	{
		AbilityEditorSource const& info = m_savedSources[index].m_info;
		if ( selectedSource.m_isAsset ? info.m_isAsset && info.m_assetId == selectedSource.m_assetId : !info.m_isAsset && m_abilities[index].m_tag == selectedTag )
		{
			Select( static_cast< int >( index ) );
			break;
		}
	}
	if ( m_selected < 0 && !m_abilities.empty() )
	{
		Select( 0 );
	}
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::LoadAssets( std::string const& assetsDirectory, std::string const& effectsDirectory, std::string const& tagsPath, std::string& error )
{
	return Load( {}, effectsDirectory, tagsPath, assetsDirectory, error );
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::IsLoaded() const
{
	return !m_path.empty() || m_assets.has_value();
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::Select( int index )
{
	if ( HasChanges() || index < 0 || index >= static_cast< int >( m_abilities.size() ) )
	{
		return false;
	}
	m_selected = index;
	m_isNewAbility = false;
	m_draft = m_abilities [ index ];
	AbilityEditorSource const* source = GetSource( index );
	m_draftSource = source ? *source : AbilityEditorSource{};
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::CreateNew( std::string const& abilityTag, std::string const& cooldownTag, std::string const& animationTrigger, std::string& error )
{
	error.clear();
	if ( !IsLoaded() || HasChanges() )
	{
		error = "Load XML, then save or discard the current draft before creating a skill.";
		return false;
	}
	error = GetNewAbilityIdentityError( m_abilities, abilityTag, cooldownTag, true );
	if ( !error.empty() )
	{
		return false;
	}
	if ( animationTrigger.empty() )
	{
		error = "Choose the one animation used by this skill.";
		return false;
	}
	AbilityDraft draft;
	draft.m_type = "Configured";
	if ( !ReadRegisteredDraftFields( nullptr, draft, error ) )
	{
		return false;
	}
	draft.m_tag = abilityTag;
	draft.m_cooldownTag = cooldownTag;
	draft.m_animationTrigger = animationTrigger;
	draft.m_cooldownDuration = 1.f;
	draft.m_blockedTags = { "State.Dead", "State.Stunned" };
	m_previousSelection = m_selected;
	m_selected = -1;
	m_draft = std::move( draft );
	m_draftSource = { false, {}, {}, m_path };
	m_isNewAbility = true;
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::CreateAsset( std::string const& displayName, std::string const& abilityTag, std::string const& cooldownTag, std::string const& animationTrigger, std::string& error )
{
	if ( !m_assets )
	{
		error = "Load the ability asset directory before creating an asset.";
		return false;
	}
	if ( !IsValidEditorAssetName( displayName ) )
	{
		error = "Enter a nonblank ability name with valid text and no control characters.";
		return false;
	}
	if ( !CreateNew( abilityTag, cooldownTag, animationTrigger, error ) )
	{
		return false;
	}
	std::filesystem::path const path = std::filesystem::u8path( m_assets->GetDirectory() ) / MakeAbilityAssetFileName( abilityTag );
	m_draftSource = { true, {}, displayName, path.u8string() };
	return true;
}

//-----------------------------------------------------------------------------------------------
AbilityEditorSource const& AbilityEditorDocument::GetSource() const
{
	return m_draftSource;
}

//-----------------------------------------------------------------------------------------------
AbilityEditorSource const* AbilityEditorDocument::GetSource( int index ) const
{
	return index >= 0 && index < static_cast< int >( m_savedSources.size() ) ? &m_savedSources[index].m_info : nullptr;
}

//-----------------------------------------------------------------------------------------------
void AbilityEditorDocument::SetDisplayName( std::string const& displayName )
{
	if ( m_draftSource.m_isAsset )
	{
		m_draftSource.m_displayName = displayName;
	}
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::HasChanges() const
{
	AbilityEditorSource const* saved = GetSource( m_selected );
	return ( saved && saved->m_displayName != m_draftSource.m_displayName ) || HasDefinitionChanges();
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::HasDefinitionChanges() const
{
	if ( m_isNewAbility )
	{
		return true;
	}
	if ( m_selected < 0 || m_selected >= static_cast< int >( m_abilities.size() ) )
	{
		return false;
	}
	AbilityDraft const& source = m_abilities [ m_selected ];
	return RegisteredFieldsDiffer( source, m_draft )
		|| source.m_canBeCanceled != m_draft.m_canBeCanceled
		|| source.m_allowMovementWhileCasting != m_draft.m_allowMovementWhileCasting
		|| source.m_cancelAbilitiesWithTags != m_draft.m_cancelAbilitiesWithTags
		|| source.m_cooldownDuration != m_draft.m_cooldownDuration
		|| ( source.m_type == "Configured" && ( source.m_animationTrigger != m_draft.m_animationTrigger || source.m_actions != m_draft.m_actions ) )
		|| ( UsesDefaultEffect( source.m_type ) && source.m_effect != m_draft.m_effect )
		|| ( source.m_type == "Melee" && ( source.m_hitRange != m_draft.m_hitRange || source.m_angleDegrees != m_draft.m_angleDegrees || source.m_effects != m_draft.m_effects ) )
		|| ( source.m_type == "AOE" && source.m_radius != m_draft.m_radius );
}

//-----------------------------------------------------------------------------------------------
void AbilityEditorDocument::Discard()
{
	if ( m_isNewAbility )
	{
		m_selected = m_previousSelection;
		m_previousSelection = -1;
	}
	if ( m_selected >= 0 && m_selected < static_cast< int >( m_abilities.size() ) )
	{
		m_draft = m_abilities [ m_selected ];
	}
	else
	{
		m_selected = -1;
		m_draft = AbilityDraft();
	}
	AbilityEditorSource const* source = GetSource( m_selected );
	m_draftSource = source ? *source : AbilityEditorSource{};
	m_isNewAbility = false;
}

//-----------------------------------------------------------------------------------------------
std::vector<std::string> AbilityEditorDocument::Validate() const
{
	std::vector<std::string> errors;
	if ( !m_isNewAbility && ( m_selected < 0 || m_selected >= static_cast< int >( m_abilities.size() ) ) )
	{
		errors.push_back( "Select an ability to edit." );
		return errors;
	}
	AbilityDraft const* source = m_isNewAbility ? nullptr : &m_abilities [ m_selected ];
	if ( m_draftSource.m_isAsset && !IsValidEditorAssetName( m_draftSource.m_displayName ) )
	{
		errors.push_back( "Enter a nonblank ability name with valid text and no control characters." );
	}
	if ( source && m_draft.m_type != source->m_type )
	{
		errors.push_back( "An existing skill must keep its behavior type." );
	}
	if ( m_isNewAbility )
	{
		std::string const identityError = GetNewAbilityIdentityError( m_abilities, m_draft.m_tag, m_draft.m_cooldownTag, m_draft.m_cooldownDuration > 0.f );
		if ( !identityError.empty() )
		{
			errors.push_back( identityError );
		}
	}
	else if ( source && ( m_draft.m_tag != source->m_tag || m_draft.m_cooldownTag != source->m_cooldownTag ) )
	{
		errors.push_back( "Use New Ability to create a new skill identity." );
	}
	if ( m_isNewAbility && m_draft.m_type != "Configured" )
	{
		errors.push_back( "New skills must use the Configured behavior list." );
	}
	std::set< std::string > cancellationTargets;
	for ( std::string const& tag : m_draft.m_cancelAbilitiesWithTags )
	{
		if ( tag.compare( 0, 8, "Ability." ) != 0 || std::find( m_tagNames.begin(), m_tagNames.end(), tag ) == m_tagNames.end() )
		{
			errors.push_back( "Choose a registered complete skill tag to cancel: " + tag );
		}
		if ( std::none_of( m_abilities.begin(), m_abilities.end(), [ &tag ] ( AbilityDraft const& ability ) { return ability.m_tag == tag; } ) )
		{
			errors.push_back( "Cancellation target has no skill definition: " + tag );
		}
		if ( tag == m_draft.m_tag )
		{
			errors.push_back( "A skill cannot cancel itself: " + tag );
		}
		if ( !cancellationTargets.insert( tag ).second )
		{
			errors.push_back( "Duplicate cancellation target: " + tag );
		}
	}
	if ( m_draft.m_type == "Configured" )
	{
		if ( m_draft.m_animationTrigger.empty() )
		{
			errors.push_back( "Choose one animation for this skill." );
		}
		for ( std::string const& tag : m_draft.m_blockedTags )
		{
			if ( std::find( m_tagNames.begin(), m_tagNames.end(), tag ) == m_tagNames.end() )
			{
				errors.push_back( "Unregistered activation blocked tag: " + tag );
			}
		}
		std::vector< std::string > projectileIds;
		std::vector< std::string > projectileCueTags;
		DesignerAbilityActions::GetProjectileChoices( projectileIds, projectileCueTags );
		std::vector< std::string > actionErrors = DesignerAbilityActions::Validate( m_draft.m_actions, m_effectNames, m_tagNames, projectileIds, projectileCueTags );
		errors.insert( errors.end(), actionErrors.begin(), actionErrors.end() );
	}
	if ( !std::isfinite( m_draft.m_cooldownDuration ) || m_draft.m_cooldownDuration < 0.f )
	{
		errors.push_back( "Cooldown must be finite and at least 0 seconds." );
	}
	if ( m_draft.m_cooldownDuration > 0.f && m_draft.m_cooldownTag.empty() )
	{
		errors.push_back( "A positive cooldown requires a cooldown tag in the source XML." );
	}
	if ( UsesDefaultEffect( m_draft.m_type ) && std::find( m_effectNames.begin(), m_effectNames.end(), m_draft.m_effect ) == m_effectNames.end() )
	{
		errors.push_back( "Choose a valid effect from the effect XML." );
	}
	if ( m_draft.m_type == "AOE" && !Positive( m_draft.m_radius ) )
	{
		errors.push_back( "AOE radius must be finite and greater than 0." );
	}
	if ( m_draft.m_type == "Melee" )
	{
		if ( !std::isfinite( m_draft.m_hitRange ) || m_draft.m_hitRange <= 0.f )
		{
			errors.push_back( "Hit range must be finite and greater than 0." );
		}
		if ( !std::isfinite( m_draft.m_angleDegrees ) || m_draft.m_angleDegrees <= 0.f || m_draft.m_angleDegrees > 360.f )
		{
			errors.push_back( "Sector angle must be greater than 0 and at most 360 degrees." );
		}
		for ( size_t index = 0; index < m_draft.m_effects.size(); ++index )
		{
			if ( std::find( m_effectNames.begin(), m_effectNames.end(), m_draft.m_effects [ index ].m_effectId ) == m_effectNames.end() )
			{
				errors.push_back( "OnHit #" + std::to_string( index + 1 ) + ": unknown effect '" + m_draft.m_effects [ index ].m_effectId + "'." );
			}
		}
	}
	DesignerFieldValues registeredValues;
	std::string fieldError;

	if ( !ReadRegisteredValues( registeredValues, fieldError ) )
	{
		errors.push_back( fieldError );
	}
	else if ( DesignerAbilitySchema const* schema = GetSchema() )
	{
		for ( DesignerField const& field : schema->m_fields )
		{
			if ( !field.ValidateValue( registeredValues.at( field.m_id ), fieldError ) )
			{
				errors.push_back( fieldError );
			}
		}
	}

	return errors;
}

//-----------------------------------------------------------------------------------------------
XmlElement* AbilityEditorDocument::Patch( XmlDocument& document ) const
{
	if ( m_isNewAbility )
	{
		if ( m_draftSource.m_isAsset )
		{
			document.Clear();
		}
		else if ( document.Parse( m_source.c_str(), m_source.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() || std::string( document.RootElement()->Name() ) != "Definitions" )
		{
			return nullptr;
		}
		XmlElement* element = document.NewElement( "GameplayAbilityDefinition" );
		if ( m_draftSource.m_isAsset )
		{
			document.InsertEndChild( element );
		}
		else
		{
			document.RootElement()->InsertEndChild( element );
		}
		element->SetAttribute( "tag", m_draft.m_tag.c_str() );
		element->SetAttribute( "type", "Configured" );
		element->SetAttribute( "cooldownTag", m_draft.m_cooldownTag.c_str() );
		element->SetAttribute( "cooldownDuration", m_draft.m_cooldownDuration );
		element->SetAttribute( "animationTrigger", m_draft.m_animationTrigger.c_str() );
		if ( !DesignerAbilityActions::Patch( document, *element, m_draft.m_actions ) )
		{
			return nullptr;
		}
		XmlElement* blocked = document.NewElement( "ActivationBlockedTags" );
		element->InsertEndChild( blocked );
		for ( std::string const& name : m_draft.m_blockedTags )
		{
			XmlElement* tag = document.NewElement( "Tag" );
			tag->SetAttribute( "name", name.c_str() );
			blocked->InsertEndChild( tag );
		}
		return FinishRegisteredPatch( document, *element, nullptr, m_draft );
	}
	if ( m_selected < 0 || m_selected >= static_cast< int >( m_abilities.size() ) )
	{
		return nullptr;
	}
	std::string const& xml = m_draftSource.m_isAsset ? m_savedSources[m_selected].m_definitionXml : m_source;
	if ( document.Parse( xml.data(), xml.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() )
	{
		return nullptr;
	}
	XmlElement* element = document.RootElement();
	if ( !m_draftSource.m_isAsset )
	{
		if ( std::string( element->Name() ) != "Definitions" )
		{
			return nullptr;
		}
		element = element->FirstChildElement();
		for ( int index = 0; index < m_selected && element; ++index )
		{
			element = element->NextSiblingElement();
		}
	}
	if ( !element || std::string( element->Name() ) != "GameplayAbilityDefinition" )
	{
		return nullptr;
	}
	AbilityDraft const& source = m_abilities [ m_selected ];
	if ( m_draft.m_type == "Configured" )
	{
		if ( source.m_cooldownDuration != m_draft.m_cooldownDuration )
		{
			element->SetAttribute( "cooldownDuration", m_draft.m_cooldownDuration );
		}
		if ( source.m_animationTrigger != m_draft.m_animationTrigger )
		{
			element->SetAttribute( "animationTrigger", m_draft.m_animationTrigger.c_str() );
		}
		if ( source.m_actions != m_draft.m_actions && !DesignerAbilityActions::Patch( document, *element, m_draft.m_actions ) )
		{
			return nullptr;
		}
		return FinishRegisteredPatch( document, *element, &source, m_draft );
	}
	if ( source.m_cooldownDuration != m_draft.m_cooldownDuration )
	{
		element->SetAttribute( "cooldownDuration", m_draft.m_cooldownDuration );
	}
	if ( UsesDefaultEffect( source.m_type ) && source.m_effect != m_draft.m_effect )
	{
		element->SetAttribute( "effect", m_draft.m_effect.c_str() );
	}
	if ( source.m_type == "AOE" && source.m_radius != m_draft.m_radius )
	{
		element->SetAttribute( "radius", m_draft.m_radius );
	}
	if ( source.m_type == "Melee" )
	{
		XmlElement* melee = element->FirstChildElement( "Melee" );
		if ( source.m_hitRange != m_draft.m_hitRange )
		{
			melee->SetAttribute( "range", m_draft.m_hitRange );
		}
		if ( source.m_angleDegrees != m_draft.m_angleDegrees )
		{
			melee->SetAttribute( "angleDegrees", m_draft.m_angleDegrees );
		}
		if ( source.m_effects != m_draft.m_effects )
		{
			XmlElement* onHit = element->FirstChildElement( "OnHit" );
			std::vector<XmlElement*> originalActions;
			for ( XmlElement* action = onHit->FirstChildElement(); action; action = action->NextSiblingElement() )
			{
				originalActions.push_back( action );
			}
			for ( OnHitDraft const& actionDraft : m_draft.m_effects )
			{
				XmlElement* replacement = nullptr;
				if ( actionDraft.m_sourceIndex >= 0 && actionDraft.m_sourceIndex < static_cast< int >( originalActions.size() ) )
				{
					replacement = originalActions [ actionDraft.m_sourceIndex ]->DeepClone( &document )->ToElement();
				}
				if ( !replacement )
				{
					replacement = document.NewElement( "ApplyEffect" );
				}
				replacement->SetAttribute( "effectId", actionDraft.m_effectId.c_str() );
				onHit->InsertEndChild( replacement );
			}
			for ( XmlElement* action : originalActions )
			{
				onHit->DeleteChild( action );
			}
		}
	}
	return FinishRegisteredPatch( document, *element, &source, m_draft );
}

DesignerAbilitySchema const* AbilityEditorDocument::GetSchema() const
{
	return DesignerAbilitySchemaRegistry::Find( m_draft.m_type );
}

AbilityDraft const* AbilityEditorDocument::GetSavedDraft() const
{
	return !m_isNewAbility && m_selected >= 0 && m_selected < static_cast< int >( m_abilities.size() ) ? &m_abilities [ m_selected ] : nullptr;
}

bool AbilityEditorDocument::ReadSavedRegisteredValues( DesignerFieldValues& values, std::string& error ) const
{
	error.clear();
	AbilityDraft const* saved = GetSavedDraft();
	if ( !saved )
	{
		error = "This draft has no Saved version.";
		return false;
	}
	return ReadDraftSchemaValues( *saved, values, error );
}

bool AbilityEditorDocument::ResetRegisteredValue( std::string const& fieldId, std::string& error )
{
	DesignerFieldValues values;
	if ( !ReadSavedRegisteredValues( values, error ) )
	{
		return false;
	}
	auto const value = values.find( fieldId );
	if ( value == values.end() )
	{
		error = "Unknown registered field: " + fieldId;
		return false;
	}
	AbilityDraft const* saved = GetSavedDraft();
	DesignerAbilitySchema const* schema = GetSchema();
	if ( !saved || saved->m_type != m_draft.m_type || !schema || !ValidateSchemaXmlBindings( *schema, error ) )
	{
		if ( error.empty() )
		{
			error = "Saved fields do not match this draft schema.";
		}
		return false;
	}
	for ( DesignerField const& field : schema->m_fields )
	{
		if ( field.m_id == fieldId )
		{
			return WriteDraftField( m_draft, field, value->second, error );
		}
	}
	error = "Unknown registered field: " + fieldId;
	return false;
}

bool AbilityEditorDocument::ReadRegisteredValues( DesignerFieldValues& values, std::string& error ) const
{
	error.clear();

	if ( !m_isNewAbility && ( m_selected < 0 || m_selected >= static_cast< int >( m_abilities.size() ) ) )
	{
		error = "Select an ability to edit.";
		return false;
	}

	return ReadDraftSchemaValues( m_draft, values, error );
}

bool AbilityEditorDocument::SetRegisteredValue( std::string const& fieldId, DesignerFieldValue const& value, std::string& error )
{
	error.clear();

	if ( !m_isNewAbility && ( m_selected < 0 || m_selected >= static_cast< int >( m_abilities.size() ) ) )
	{
		error = "Select an ability to edit.";
		return false;
	}

	DesignerAbilitySchema const* schema = GetSchema();

	if ( !schema )
	{
		error = "No editable field schema is registered for: " + m_draft.m_type;
		return false;
	}

	if ( !ValidateSchemaXmlBindings( *schema, error ) )
	{
		return false;
	}

	auto const field = std::find_if( schema->m_fields.begin(), schema->m_fields.end(), [ &fieldId ] ( DesignerField const& candidate ) { return candidate.m_id == fieldId; } );

	if ( field == schema->m_fields.end() )
	{
		error = "Unknown registered field: " + fieldId;
		return false;
	}

	if ( !field->ValidateValue( value, error ) )
	{
		return false;
	}

	return WriteDraftField( m_draft, *field, value, error );
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::RefreshEffects( std::string& error )
{
	error.clear();
	std::vector<std::string> effectNames;
	if ( !LoadEffectNames( m_effectsDirectory, effectNames, error ) )
	{
		return false;
	}
	m_effectNames = std::move( effectNames );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::Save( std::string& error )
{
	error.clear();
	std::vector< std::string > tagNames;
	if ( !RefreshEffects( error ) || !LoadEditorTagNames( m_tagsPath, tagNames, error ) )
	{
		return false;
	}
	for ( size_t index = 0; index < m_abilities.size() && index < m_savedSources.size(); ++index )
	{
		if ( m_savedSources [ index ].m_info.m_isAsset )
		{
			AppendAssetIdentityTags( m_abilities [ index ], tagNames );
		}
	}
	m_tagNames = std::move( tagNames );
	std::vector< std::string > const errors = Validate();
	if ( !errors.empty() )
	{
		error = errors.front();
		return false;
	}
	if ( !HasChanges() )
	{
		error = "No unsaved changes.";
		return false;
	}
	if ( m_draftSource.m_isAsset )
	{
		return SaveAsset( error );
	}
	std::string current;
	if ( !DesignerXmlFile::Read( m_path, current, error ) )
	{
		return false;
	}
	if ( current != m_source )
	{
		error = "Source XML changed outside this editor. Your draft is retained. Reload after resolving the conflict.";
		return false;
	}
	if ( !DesignerXmlFile::CheckWritable( m_path, error ) )
	{
		return false;
	}
	XmlDocument document;
	if ( !Patch( document ) )
	{
		error = "Cannot locate the selected source ability.";
		return false;
	}
	tinyxml2::XMLPrinter printer;
	document.Print( &printer );
	std::string serialized = printer.CStr();
	bool const creatingAbility = m_isNewAbility;

	if ( creatingAbility && !SaveNewAbilityTags( m_tagsPath, m_draft.m_tag, m_draft.m_cooldownTag, m_lastTagBackupPath, error ) )
	{
		error = "New ability was not saved. " + error;
		return false;
	}
	if ( !DesignerXmlFile::Save( m_path, m_source, serialized, m_lastBackupPath, error ) )
	{
		if ( creatingAbility )
		{
			error = "Ability XML was not saved. Its tags may already be present in the tag XML. Your draft is retained. " + error;
		}
		return false;
	}
	m_source = std::move( serialized );
	CommitSavedDraft( { { false, {}, {}, m_path }, {}, {} } );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::SavedSource::Matches( AbilityAssetEntry const* entry ) const
{
	return entry && entry->m_path == m_info.m_path && entry->m_source == m_assetXml;
}

//-----------------------------------------------------------------------------------------------
bool AbilityEditorDocument::SaveAsset( std::string& error )
{
	std::string definition;
	if ( HasDefinitionChanges() )
	{
		XmlDocument xml;
		XmlElement* element = Patch( xml );
		if ( !element )
		{
			error = "Cannot build the selected asset definition.";
			return false;
		}
		tinyxml2::XMLPrinter printer;
		element->Accept( &printer );
		definition = printer.CStr();
	}
	std::string id = m_draftSource.m_assetId;
	std::string backupPath;
	if ( m_isNewAbility )
	{
		if ( !m_path.empty() )
		{
			std::string current;
			if ( !DesignerXmlFile::Read( m_path, current, error ) )
			{
				return false;
			}
			if ( current != m_source )
			{
				error = "Legacy ability XML changed outside this editor. Reload to check for duplicate skill identities.";
				return false;
			}
		}
		AbilityAssetLibrary diskAssets( m_assets->GetDirectory() );
		if ( !diskAssets.Refresh( error ) )
		{
			return false;
		}
		std::vector< AbilityDraft > diskIdentities;
		diskIdentities.reserve( diskAssets.GetAssets().size() );
		for ( AbilityAssetEntry const& diskEntry : diskAssets.GetAssets() )
		{
			XmlDocument diskXml;
			std::string const& payload = diskEntry.m_asset.GetDefinitionXml();
			if ( diskXml.Parse( payload.c_str(), payload.size() ) != tinyxml2::XML_SUCCESS || !diskXml.RootElement() )
			{
				error = "Cannot inspect asset identities: " + diskEntry.m_path;
				return false;
			}
			AbilityDraft identity;
			identity.m_tag = diskEntry.m_asset.GetAbilityTag();
			identity.m_cooldownTag = ParseXmlAttribute( *diskXml.RootElement(), "cooldownTag", "" );
			diskIdentities.push_back( std::move( identity ) );
		}
		error = GetNewAbilityIdentityError( diskIdentities, m_draft.m_tag, m_draft.m_cooldownTag, m_draft.m_cooldownDuration > 0.f );
		if ( !error.empty() )
		{
			return false;
		}
		if ( !m_assets->Create( MakeAbilityAssetFileName( m_draft.m_tag ), m_draftSource.m_displayName, definition, id, error ) )
		{
			return false;
		}
	}
	else
	{
		SavedSource const& original = m_savedSources[m_selected];
		AbilityAssetLibrary* library = &*m_assets;
		AbilityAssetEntry const* entry = library->FindById( id );
		std::optional< AbilityAssetLibrary > recovered;
		if ( !original.Matches( entry ) )
		{
			recovered.emplace( library->GetDirectory() );
			if ( !recovered->Refresh( error ) )
			{
				return false;
			}
			library = &*recovered;
			entry = library->FindById( id );
		}
		if ( !original.Matches( entry ) )
		{
			error = "Ability asset changed outside this editor: " + m_draftSource.m_path;
			return false;
		}
		AbilityAsset asset = entry->m_asset;
		if ( !asset.SetDisplayName( m_draftSource.m_displayName, error ) || ( !definition.empty() && !asset.SetDefinitionXml( definition, error ) )
			|| !library->Save( asset, backupPath, error ) )
		{
			return false;
		}
		if ( recovered )
		{
			m_assets = std::move( recovered );
		}
	}
	AbilityAssetEntry const& saved = *m_assets->FindById( id );
	m_lastBackupPath = std::move( backupPath );
	m_lastTagBackupPath.clear();
	CommitSavedDraft( { { true, id, saved.m_asset.GetDisplayName(), saved.m_path }, saved.m_source, saved.m_asset.GetDefinitionXml() } );
	return true;
}

//-----------------------------------------------------------------------------------------------
void AbilityEditorDocument::CommitSavedDraft( SavedSource source )
{
	for ( size_t index = 0; index < m_draft.m_effects.size(); ++index )
	{
		m_draft.m_effects [ index ].m_sourceIndex = static_cast< int >( index );
	}
	DesignerAbilityActions::Reindex( m_draft.m_actions );
	m_draftSource = source.m_info;
	if ( m_isNewAbility )
	{
		m_previousSelection = -1;
		int row = 0;
		for ( SavedSource const& saved : m_savedSources )
		{
			if ( saved.m_info.m_isAsset && ( !source.m_info.m_isAsset || source.m_info.m_path < saved.m_info.m_path ) )
			{
				break;
			}
			++row;
		}
		m_abilities.insert( m_abilities.begin() + row, m_draft );
		m_savedSources.insert( m_savedSources.begin() + row, std::move( source ) );
		m_selected = row;
	}
	else
	{
		m_abilities [ m_selected ] = m_draft;
		m_savedSources[m_selected] = std::move( source );
	}
	if ( m_draftSource.m_isAsset )
	{
		AppendAssetIdentityTags( m_draft, m_tagNames );
	}
	m_isNewAbility = false;
}
