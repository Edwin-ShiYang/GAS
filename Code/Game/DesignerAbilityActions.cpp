#include "Game/DesignerAbilityActions.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/ProjectileDefinition.hpp"

#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
	using Element = tinyxml2::XMLElement;
	using Document = tinyxml2::XMLDocument;

	bool Contains( std::vector< std::string > const& values, std::string const& value )
	{
		return std::find( values.begin(), values.end(), value ) != values.end();
	}

	std::string Serialize( Element const& element )
	{
		tinyxml2::XMLPrinter printer( nullptr, true );
		element.Accept( &printer );
		return printer.CStr();
	}

	bool ParseRow( AbilityActionDraft const& action, Document& document, Element const*& element, std::string& error )
	{
		element = nullptr;
		if ( !AbilityBehaviorSchema::IsXmlNameValid( action.m_type ) || document.Parse( action.m_xml.c_str(), action.m_xml.size() ) != tinyxml2::XML_SUCCESS )
		{
			error = "Behavior data is not valid XML.";
			return false;
		}
		element = document.RootElement();
		if ( !element || element->NextSiblingElement() || action.m_type != element->Name() )
		{
			error = "Behavior data must contain one element matching its type.";
			return false;
		}
		return true;
	}

	Element const* FindTarget( Element const& root, AbilityBehaviorField const& field )
	{
		Element const* target = &root;
		for ( std::string const& name : field.m_xmlElementPath )
		{
			target = target->FirstChildElement( name.c_str() );
			if ( !target )
			{
				return nullptr;
			}
		}
		return target;
	}

	bool FieldsReferenceEffect( Element const& root, std::vector< AbilityBehaviorField > const& fields, std::string const& effectId )
	{
		for ( AbilityBehaviorField const& field : fields )
		{
			Element const* target = FindTarget( root, field );
			if ( !target )
			{
				continue;
			}
			if ( field.m_type == AbilityBehaviorFieldType::Collection )
			{
				for ( Element const* entry = target->FirstChildElement( field.m_entryElement.c_str() ); entry; entry = entry->NextSiblingElement( field.m_entryElement.c_str() ) )
				{
					if ( FieldsReferenceEffect( *entry, field.m_children, effectId ) )
					{
						return true;
					}
				}
			}
			else if ( field.m_type == AbilityBehaviorFieldType::BehaviorList )
			{
				for ( Element const* entry = target->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
				{
					AbilityBehaviorEntrySchema const* entryType = AbilityBehaviorSchema::FindEntrySchema( field, entry->Name() );
					if ( entryType && FieldsReferenceEffect( *entry, entryType->m_fields, effectId ) )
					{
						return true;
					}
				}
			}
			else if ( field.m_choiceSource == AbilityBehaviorChoices::Effects )
			{
				char const* value = target->Attribute( field.m_xmlAttribute.c_str() );
				if ( value && effectId == value )
				{
					return true;
				}
			}
		}
		return false;
	}

	void ValidateCatalogs( Element const& root, std::vector< AbilityBehaviorField > const& fields, std::vector< std::string > const& effects, std::vector< std::string > const& tags, std::vector< std::string > const& projectiles, std::string const& prefix, std::vector< std::string >& errors )
	{
		for ( AbilityBehaviorField const& field : fields )
		{
			Element const* target = FindTarget( root, field );
			if ( !target )
			{
				continue;
			}
			std::string const path = prefix + field.m_label;
			if ( field.m_type == AbilityBehaviorFieldType::Collection )
			{
				std::size_t index = 0;
				for ( Element const* entry = target->FirstChildElement( field.m_entryElement.c_str() ); entry; entry = entry->NextSiblingElement( field.m_entryElement.c_str() ) )
				{
					++index;
					ValidateCatalogs( *entry, field.m_children, effects, tags, projectiles, path + " #" + std::to_string( index ) + ": ", errors );
				}
				continue;
			}
			if ( field.m_type == AbilityBehaviorFieldType::BehaviorList )
			{
				std::size_t index = 0;
				for ( Element const* entry = target->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
				{
					++index;
					AbilityBehaviorEntrySchema const* entryType = AbilityBehaviorSchema::FindEntrySchema( field, entry->Name() );
					if ( !entryType )
					{
						errors.push_back( path + " #" + std::to_string( index ) + ": behavior type is not registered: " + entry->Name() );
						continue;
					}
					ValidateCatalogs( *entry, entryType->m_fields, effects, tags, projectiles, path + " #" + std::to_string( index ) + " " + entryType->m_displayName + ": ", errors );
				}
				continue;
			}
			char const* attribute = target->Attribute( field.m_xmlAttribute.c_str() );
			if ( !attribute || ( !attribute [ 0 ] && field.m_allowEmpty ) )
			{
				continue;
			}
			std::string const value = attribute;
			switch ( field.m_choiceSource )
			{
				case AbilityBehaviorChoices::Effects:
					if ( !Contains( effects, value ) )
					{
						errors.push_back( path + ": effect is not in the source effect XML: " + value );
					}
					break;
				case AbilityBehaviorChoices::GameplayTags:
					if ( !Contains( tags, value ) )
					{
						errors.push_back( path + ": tag is not in the source tag XML: " + value );
					}
					break;
				case AbilityBehaviorChoices::ActorCues:
				case AbilityBehaviorChoices::GameplayCues:
					if ( value.compare( 0, 12, "GameplayCue." ) != 0 || !Contains( tags, value ) )
					{
						errors.push_back( path + ": choose a GameplayCue.* tag from the source tag XML." );
					}
					break;
				case AbilityBehaviorChoices::Projectiles:
					if ( !Contains( projectiles, value ) )
					{
						errors.push_back( path + ": projectile definition is not loaded: " + value );
					}
					break;
				default:
					break;
			}
		}
	}

	bool FindTagName( GameplayTagNode const* node, int id, std::string const& prefix, std::string& name )
	{
		if ( !node )
		{
			return false;
		}
		for ( GameplayTagNode const* child : node->m_children )
		{
			if ( !child )
			{
				continue;
			}
			std::string const path = prefix.empty() ? child->m_tag : prefix + "." + child->m_tag;
			if ( child->m_id == id )
			{
				name = path;
				return true;
			}
			if ( FindTagName( child, id, path, name ) )
			{
				return true;
			}
		}
		return false;
	}

	bool TryGetTagName( GameplayTag const& tag, std::string& name )
	{
		GameplayTagManager& tags = GameplayTagManager::Get();
		name.clear();
		return tag.IsValid() && FindTagName( tags.GetRootNode(), tag.m_id, "", name ) && tags.RequestTag( name ) == tag;
	}
}

bool DesignerAbilityActions::Read( tinyxml2::XMLElement const& ability, std::vector< AbilityActionDraft >& actions, std::string& error )
{
	error.clear();
	Element const* list = ability.FirstChildElement( "Actions" );
	if ( !list || list->NextSiblingElement( "Actions" ) || !list->FirstChildElement() )
	{
		error = "Configured ability requires exactly one non-empty Actions element.";
		return false;
	}
	std::vector< AbilityActionDraft > parsed;
	for ( Element const* element = list->FirstChildElement(); element; element = element->NextSiblingElement() )
	{
		AbilityActionDraft draft;
		draft.m_type = element->Name();
		draft.m_xml = Serialize( *element );
		draft.m_sourceIndex = static_cast< int >( parsed.size() );
		parsed.push_back( std::move( draft ) );
	}
	actions.swap( parsed );
	return true;
}

bool DesignerAbilityActions::Patch( tinyxml2::XMLDocument& document, tinyxml2::XMLElement& ability, std::vector< AbilityActionDraft > const& actions )
{
	Element* list = ability.FirstChildElement( "Actions" );
	if ( actions.empty() || ( list && list->NextSiblingElement( "Actions" ) ) )
	{
		return false;
	}
	std::vector< Element* > originals;
	if ( list )
	{
		for ( Element* row = list->FirstChildElement(); row; row = row->NextSiblingElement() )
		{
			originals.push_back( row );
		}
	}
	std::vector< Element* > replacements;
	std::set< int > sourceIndices;
	for ( AbilityActionDraft const& action : actions )
	{
		if ( action.m_sourceIndex >= 0 )
		{
			if ( action.m_sourceIndex >= static_cast< int >( originals.size() ) || action.m_type != originals [ action.m_sourceIndex ]->Name() || !sourceIndices.insert( action.m_sourceIndex ).second )
			{
				return false;
			}
		}
		Document rowDocument;
		Element const* row = nullptr;
		std::string error;
		if ( !ParseRow( action, rowDocument, row, error ) )
		{
			return false;
		}
		replacements.push_back( row->DeepClone( &document )->ToElement() );
	}
	if ( !list )
	{
		list = document.NewElement( "Actions" );
		ability.InsertEndChild( list );
	}
	for ( std::size_t index = 0; index < replacements.size(); ++index )
	{
		if ( index < originals.size() )
		{
			list->InsertAfterChild( originals [ index ], replacements [ index ] );
		}
		else
		{
			list->InsertEndChild( replacements [ index ] );
		}
	}
	for ( Element* original : originals )
	{
		list->DeleteChild( original );
	}
	return true;
}

bool DesignerAbilityActions::Resolve( std::vector< AbilityActionDraft > const& actions, std::vector< AbilityActionDefinition >& definitions, std::string& error )
{
	error.clear();
	Document document;
	Element* ability = document.NewElement( "GameplayAbilityDefinition" );
	document.InsertEndChild( ability );
	Element* list = document.NewElement( "Actions" );
	ability->InsertEndChild( list );
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		Document rowDocument;
		Element const* row = nullptr;
		if ( !ParseRow( actions [ index ], rowDocument, row, error ) )
		{
			error = "Action #" + std::to_string( index + 1 ) + ": " + error;
			return false;
		}
		list->InsertEndChild( row->DeepClone( &document ) );
	}
	std::vector< AbilityActionDefinition > candidate;
	if ( !ConfiguredAbilityDefinition::ParseActions( *ability, candidate, error ) )
	{
		return false;
	}
	definitions.swap( candidate );
	return true;
}

bool DesignerAbilityActions::ReferencesEffect( AbilityActionDraft const& action, std::string const& effectId )
{
	AbilityBehaviorDescriptor const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
	if ( !descriptor || effectId.empty() )
	{
		return false;
	}
	Document document;
	Element const* row = nullptr;
	std::string error;
	return ParseRow( action, document, row, error ) && FieldsReferenceEffect( *row, descriptor->GetFields(), effectId );
}

void DesignerAbilityActions::GetProjectileChoices( std::vector< std::string >& projectileIds, std::vector< std::string >& projectileCueTags )
{
	projectileIds.clear();
	projectileCueTags.clear();
	for ( ProjectileDefinition const* definition : ProjectileDefinition::s_definitions )
	{
		if ( definition && !definition->m_id.empty() )
		{
			projectileIds.push_back( definition->m_id );
		}
	}
	GameplayCueManager const& cues = GameplayCueManager::Get();
	for ( auto const& factory : cues.m_actorCueFactories )
	{
		std::string name;
		if ( factory.second && cues.m_staticCues.find( factory.first ) == cues.m_staticCues.end() && TryGetTagName( factory.first, name ) && name.compare( 0, 12, "GameplayCue." ) == 0 )
		{
			projectileCueTags.push_back( std::move( name ) );
		}
	}
	std::sort( projectileIds.begin(), projectileIds.end() );
	projectileIds.erase( std::unique( projectileIds.begin(), projectileIds.end() ), projectileIds.end() );
	std::sort( projectileCueTags.begin(), projectileCueTags.end() );
	projectileCueTags.erase( std::unique( projectileCueTags.begin(), projectileCueTags.end() ), projectileCueTags.end() );
}

std::vector< std::string > DesignerAbilityActions::Validate( std::vector< AbilityActionDraft > const& actions, std::vector< std::string > const& effects, std::vector< std::string > const& tags, std::vector< std::string > const& projectileIds, std::vector< std::string > const& projectileCueTags )
{
	( void ) projectileCueTags;
	std::vector< std::string > errors;
	std::set< std::string > groups;
	if ( actions.empty() )
	{
		errors.push_back( "Add at least one behavior to this skill." );
	}
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		AbilityActionDraft const& action = actions [ index ];
		std::string const prefix = "Action #" + std::to_string( index + 1 ) + ": ";
		Document document;
		Element const* row = nullptr;
		std::string error;
		if ( !ParseRow( action, document, row, error ) )
		{
			errors.push_back( prefix + error );
			continue;
		}
		AbilityBehaviorDescriptor const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
		if ( !descriptor )
		{
			errors.push_back( prefix + "Behavior type is not registered: " + action.m_type );
			continue;
		}
		if ( actions.size() != 1 && descriptor->RequiresDyingSource() )
		{
			errors.push_back( prefix + "A behavior that requires a dying source must be the only action in this skill." );
		}
		std::string const& group = descriptor->GetExclusiveGroup();
		if ( !group.empty() && !groups.insert( group ).second )
		{
			errors.push_back( prefix + "Only one behavior in exclusive group '" + group + "' is allowed per skill." );
		}
		if ( !descriptor->ValidateXml( *row, error ) )
		{
			errors.push_back( prefix + error );
			continue;
		}
		ValidateCatalogs( *row, descriptor->GetFields(), effects, tags, projectileIds, prefix, errors );
	}
	return errors;
}

void DesignerAbilityActions::Reindex( std::vector< AbilityActionDraft >& actions )
{
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		actions [ index ].m_sourceIndex = static_cast< int >( index );
	}
}
