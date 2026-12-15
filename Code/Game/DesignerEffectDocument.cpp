#include "Game/DesignerEffectDocument.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

using XmlDocument = tinyxml2::XMLDocument;
using XmlElement = tinyxml2::XMLElement;

namespace
{
	std::string AttributeText( XmlElement const& element, char const* name )
	{
		char const* value = element.Attribute( name );
		return value ? value : "";
	}

	std::string SerializeElement( XmlElement const& element )
	{
		tinyxml2::XMLPrinter printer;
		element.Accept( &printer );
		return printer.CStr();
	}

	int NodeKind( tinyxml2::XMLNode const& node )
	{
		if ( node.ToDocument() ) { return 1; }
		if ( node.ToElement() ) { return 2; }
		if ( node.ToText() ) { return 3; }
		if ( node.ToComment() ) { return 4; }
		if ( node.ToDeclaration() ) { return 5; }
		if ( node.ToUnknown() ) { return 6; }
		return 0;
	}

	bool SameAttributes( XmlElement const& source, XmlElement const& reparsed )
	{
		size_t sourceCount = 0;
		size_t reparsedCount = 0;
		for ( tinyxml2::XMLAttribute const* attribute = source.FirstAttribute(); attribute; attribute = attribute->Next() )
		{
			tinyxml2::XMLAttribute const* other = reparsed.FindAttribute( attribute->Name() );
			if ( !other || std::string( attribute->Value() ) != other->Value() )
			{
				return false;
			}
			++sourceCount;
		}
		for ( tinyxml2::XMLAttribute const* attribute = reparsed.FirstAttribute(); attribute; attribute = attribute->Next() )
		{
			++reparsedCount;
		}
		return sourceCount == reparsedCount;
	}

	bool SameDomNode( tinyxml2::XMLNode const& source, tinyxml2::XMLNode const& reparsed )
	{
		if ( NodeKind( source ) == 0 || NodeKind( source ) != NodeKind( reparsed ) )
		{
			return false;
		}
		char const* sourceValue = source.Value();
		char const* reparsedValue = reparsed.Value();
		if ( std::string( sourceValue ? sourceValue : "" ) != ( reparsedValue ? reparsedValue : "" ) )
		{
			return false;
		}
		if ( source.ToElement() && !SameAttributes( *source.ToElement(), *reparsed.ToElement() ) )
		{
			return false;
		}
		tinyxml2::XMLNode const* sourceChild = source.FirstChild();
		tinyxml2::XMLNode const* reparsedChild = reparsed.FirstChild();
		while ( sourceChild && reparsedChild )
		{
			if ( !SameDomNode( *sourceChild, *reparsedChild ) )
			{
				return false;
			}
			sourceChild = sourceChild->NextSibling();
			reparsedChild = reparsedChild->NextSibling();
		}
		return !sourceChild && !reparsedChild;
	}

	void RecordIssue( std::string& reason, std::string const& issue )
	{
		if ( reason.empty() )
		{
			reason = issue;
		}
	}

	bool ReadFiniteNumber( XmlElement const& element, char const* name, float& value, bool required, std::string& reason )
	{
		char const* text = element.Attribute( name );
		if ( !text )
		{
			if ( required )
			{
				RecordIssue( reason, std::string( "Missing authored numeric attribute: " ) + name + "." );
			}
			return !required;
		}
		std::istringstream stream( text );
		stream.imbue( std::locale::classic() );
		float number = 0.f;
		if ( !( stream >> number ) || !std::isfinite( number ) )
		{
			RecordIssue( reason, std::string( "Expected a finite number for " ) + name + ". Repair the source XML first." );
			return false;
		}
		stream >> std::ws;
		if ( !stream.eof() )
		{
			RecordIssue( reason, std::string( "Unexpected text after numeric attribute " ) + name + ". Repair the source XML first." );
			return false;
		}
		value = number;
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void ReadEnumAttribute( XmlElement const& element, char const* name, std::string& result,
		std::initializer_list< char const* > choices, std::string& reason )
	{
		std::string const value = AttributeText( element, name );
		if ( value.empty() )
		{
			return;
		}
		result = value;
		for ( char const* choice : choices )
		{
			if ( value == choice )
			{
				return;
			}
		}
		RecordIssue( reason, std::string( "Unsupported " ) + name + ": " + value + "." );
	}

	//-----------------------------------------------------------------------------------------------
	void ReadStacking( XmlElement const& element, DesignerEffectDraft& draft, std::string& reason )
	{
		ReadEnumAttribute( element, "stackingType", draft.m_stackingType, { "None", "AggregateBySource", "AggregateByTarget" }, reason );
		ReadEnumAttribute( element, "stackDurationRefreshPolicy", draft.m_stackDurationRefreshPolicy, { "RefreshOnSuccessfulApplication", "NeverRefresh" }, reason );
		ReadEnumAttribute( element, "stackPeriodResetPolicy", draft.m_stackPeriodResetPolicy, { "ResetOnSuccessfulApplication", "NeverReset" }, reason );
		ReadEnumAttribute( element, "stackExpirationPolicy", draft.m_stackExpirationPolicy, { "ClearEntireStack", "RemoveSingleStackAndRefreshDuration", "RefreshDuration" }, reason );
		char const* text = element.Attribute( "stackLimitCount" );
		if ( text && *text )
		{
			std::istringstream stream( text );
			stream.imbue( std::locale::classic() );
			int count = 0;
			bool const valid = static_cast< bool >( stream >> count );
			stream >> std::ws;
			if ( !valid || !stream.eof() || count < 1 )
			{
				RecordIssue( reason, "stackLimitCount must be a positive whole number. Repair the source XML first." );
			}
			else
			{
				draft.m_stackLimitCount = count;
			}
		}
	}

	//-----------------------------------------------------------------------------------------------
	void ReadTagContainer( XmlElement const& element, char const* name, std::vector< DesignerEffectTagDraft >& tags, std::string& reason )
	{
		XmlElement const* container = element.FirstChildElement( name );
		if ( !container )
		{
			return;
		}
		if ( container->NextSiblingElement( name ) )
		{
			RecordIssue( reason, std::string( "Repeated " ) + name + " containers are not editable." );
		}
		int sourceIndex = 0;
		for ( XmlElement const* tag = container->FirstChildElement( "Tag" ); tag; tag = tag->NextSiblingElement( "Tag" ) )
		{
			DesignerEffectTagDraft entry;
			entry.m_name = AttributeText( *tag, "name" );
			entry.m_sourceIndex = sourceIndex++;
			if ( entry.m_name.empty() || tag->FirstChildElement() )
			{
				RecordIssue( reason, std::string( name ) + " requires leaf Tag elements with nonempty names." );
			}
			tags.push_back( std::move( entry ) );
		}
	}

	//-----------------------------------------------------------------------------------------------
	bool IsValidPeriodicTiming( DesignerEffectDraft const& draft )
	{
		if ( !std::isfinite( draft.m_periodSeconds ) || draft.m_periodSeconds < DesignerEffectDocument::MINIMUM_TICK_PERIOD_SECONDS )
		{
			return false;
		}
		if ( draft.m_durationPolicy == "Duration" )
		{
			return std::isfinite( draft.m_durationSeconds ) && draft.m_durationSeconds > 0.f && draft.m_periodSeconds <= draft.m_durationSeconds;
		}
		return draft.m_durationPolicy == "Infinite" && draft.m_durationSeconds == 0.f;
	}

	//-----------------------------------------------------------------------------------------------
	DesignerEffectDraft ReadEffect( XmlElement const& element )
	{
		DesignerEffectDraft draft;
		draft.m_id = AttributeText( element, "id" );
		draft.m_durationPolicy = AttributeText( element, "durationPolicy" );
		draft.m_grantedTag = AttributeText( element, "grantedTag" );
		draft.m_gameplayCueTag = AttributeText( element, "gameplayCueTag" );
		draft.m_sourceXml = SerializeElement( element );
		std::string& reason = draft.m_readOnlyReason;
		ReadFiniteNumber( element, "durationSeconds", draft.m_durationSeconds, draft.m_durationPolicy == "Duration", reason );
		ReadFiniteNumber( element, "periodSeconds", draft.m_periodSeconds, false, reason );
		if ( draft.m_durationSeconds < 0.f || draft.m_periodSeconds < 0.f )
		{
			RecordIssue( reason, "Negative authored duration or period is not supported." );
		}
		ReadTagContainer( element, "EffectTags", draft.m_effectTags, reason );
		ReadTagContainer( element, "ApplicationRequiredTags", draft.m_applicationRequiredTags, reason );
		ReadTagContainer( element, "ApplicationBlockedTags", draft.m_applicationBlockedTags, reason );
		ReadTagContainer( element, "RemoveGameplayEffectsWithGrantedTags", draft.m_removeGameplayEffectsWithGrantedTags, reason );
		bool damageTag = false;
		for ( DesignerEffectTagDraft const& tag : draft.m_effectTags )
		{
			damageTag = damageTag || tag.m_name == "Effect.Damage";
		}
		ReadStacking( element, draft, reason );
		int sourceIndex = 0;
		for ( XmlElement const* modifier = element.FirstChildElement( "Modifier" ); modifier; modifier = modifier->NextSiblingElement( "Modifier" ) )
		{
			DesignerEffectModifierDraft entry;
			entry.m_sourceIndex = sourceIndex++;
			entry.m_attributeName = AttributeText( *modifier, "attributeName" );
			entry.m_operation = AttributeText( *modifier, "operation" );
			ReadFiniteNumber( *modifier, "magnitude", entry.m_magnitude, true, reason );
			if ( entry.m_attributeName.empty() || ( entry.m_operation != "Add" && entry.m_operation != "Multiply" ) )
			{
				RecordIssue( reason, "Only named attributes with Add or Multiply modifiers are editable." );
			}
			if ( entry.m_operation == "Multiply" && entry.m_magnitude < 0.f )
			{
				RecordIssue( reason, "Multiply magnitudes must be at least zero." );
			}
			draft.m_modifiers.push_back( std::move( entry ) );
		}
		if ( !reason.empty() )
		{
			return draft;
		}
		bool const validInstant = draft.m_durationPolicy == "Instant" && draft.m_durationSeconds == 0.f;
		bool const validDuration = draft.m_durationPolicy == "Duration" && draft.m_durationSeconds > 0.f;
		bool const validInfinite = draft.m_durationPolicy == "Infinite" && draft.m_durationSeconds == 0.f;
		bool const validPeriodic = IsValidPeriodicTiming( draft );
		bool const damageModifier = draft.m_modifiers.size() == 1 && draft.m_modifiers.front().m_attributeName == "Health" && draft.m_modifiers.front().m_operation == "Add" && draft.m_modifiers.front().m_magnitude <= 0.f;
		if ( damageTag && damageModifier && draft.m_durationPolicy == "Instant" && draft.m_periodSeconds == 0.f )
		{
			draft.m_editMode = DesignerEffectEditMode::InstantDamage;
		}
		else if ( damageTag && damageModifier && validPeriodic )
		{
			draft.m_editMode = DesignerEffectEditMode::PeriodicDamage;
		}
		else if ( !damageTag && !draft.m_modifiers.empty() && ( validPeriodic ||
			 ( draft.m_periodSeconds == 0.f && ( validInstant || validDuration || validInfinite ) ) ) )
		{
			draft.m_editMode = DesignerEffectEditMode::AttributeModifiers;
		}
		else if ( !damageTag && draft.m_periodSeconds == 0.f && draft.m_modifiers.empty() && validDuration )
		{
			draft.m_editMode = DesignerEffectEditMode::DurationOnly;
		}
		else if ( !damageTag && draft.m_periodSeconds == 0.f && draft.m_modifiers.empty() && validInstant )
		{
			draft.m_editMode = DesignerEffectEditMode::ApplicationOnly;
		}
		else if ( draft.m_durationPolicy != "Instant" && draft.m_durationPolicy != "Duration" && draft.m_durationPolicy != "Infinite" )
		{
			reason = "Missing or unsupported durationPolicy.";
		}
		else if ( draft.m_durationPolicy == "Duration" && !validDuration )
		{
			reason = "Duration effects require a positive authored duration; runtime-supplied durations are read-only.";
		}
		else if ( draft.m_durationPolicy == "Infinite" && !validInfinite )
		{
			reason = "Infinite effects require zero authored duration.";
		}
		else if ( draft.m_periodSeconds != 0.f && !validPeriodic )
		{
			reason = "Periodic effects require Duration or Infinite policy and an interval of at least 0.01 seconds, no longer than a finite Duration.";
		}
		else if ( damageTag )
		{
			reason = "Damage editing requires exactly one nonpositive Health/Add modifier and either Instant with no period or valid periodic Duration/Infinite timing.";
		}
		else
		{
			reason = "This effect structure has no supported numeric editing profile.";
		}
		return draft;
	}

	//-----------------------------------------------------------------------------------------------
	bool ReadEffectAsset( GameplayEffectAssetEntry const& asset, DesignerEffectDraft& effect, std::string& error )
	{
		XmlDocument document;
		if ( document.Parse( asset.m_definitionXml.c_str(), asset.m_definitionXml.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() ||
			 std::string( document.RootElement()->Name() ) != "GameplayEffectDefinition" || document.RootElement()->NextSiblingElement() ||
			 AttributeText( *document.RootElement(), "id" ) != asset.m_effectId )
		{
			error = "Invalid effect definition in asset: " + asset.m_path;
			return false;
		}
		effect = ReadEffect( *document.RootElement() );
		return true;
	}

	bool HasSelection( DesignerEffectDocument const& document )
	{
		return document.m_selected >= 0 && document.m_selected < static_cast< int >( document.m_effects.size() );
	}

	//-----------------------------------------------------------------------------------------------
	bool CanEditDuration( DesignerEffectDraft const& draft )
	{
		return draft.m_durationPolicy == "Duration" && ( draft.m_editMode == DesignerEffectEditMode::PeriodicDamage ||
			draft.m_editMode == DesignerEffectEditMode::DurationOnly || draft.m_editMode == DesignerEffectEditMode::AttributeModifiers );
	}

	void SetNumber( XmlElement& element, char const* name, float value )
	{
		std::ostringstream stream;
		stream.imbue( std::locale::classic() );
		stream.precision( std::numeric_limits< float >::max_digits10 );
		stream << value;
		element.SetAttribute( name, stream.str().c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateAttributeEffect( DesignerEffectDraft const& draft, DesignerEffectDraft const* source,
		std::vector< std::string > const& attributeNames, std::vector< std::string >& errors )
	{
		bool const duration = draft.m_durationPolicy == "Duration";
		if ( draft.m_durationPolicy != "Instant" && !duration && draft.m_durationPolicy != "Infinite" )
		{
			errors.push_back( "Attribute effects require Instant, Duration or Infinite policy." );
		}
		if ( !std::isfinite( draft.m_durationSeconds ) || ( duration ? draft.m_durationSeconds <= 0.f : draft.m_durationSeconds != 0.f ) )
		{
			errors.push_back( "Duration must be finite and positive for Duration effects, and zero for Instant or Infinite effects." );
		}
		if ( draft.m_periodSeconds != 0.f && !IsValidPeriodicTiming( draft ) )
		{
			errors.push_back( "Periodic modifiers require Duration or Infinite policy and a finite interval of at least 0.01 seconds, no longer than a finite Duration." );
		}
		if ( draft.m_modifiers.empty() )
		{
			errors.push_back( "Add at least one attribute modifier." );
		}
		std::vector< bool > used( source ? source->m_modifiers.size() : 0, false );
		for ( DesignerEffectModifierDraft const& modifier : draft.m_modifiers )
		{
			DesignerEffectModifierDraft const* original = nullptr;
			if ( modifier.m_sourceIndex < -1 || ( modifier.m_sourceIndex >= 0 &&
				 ( !source || modifier.m_sourceIndex >= static_cast< int >( source->m_modifiers.size() ) ) ) )
			{
				errors.push_back( "Modifier source indices must reference an original row or be -1 for a new row." );
			}
			else if ( modifier.m_sourceIndex >= 0 )
			{
				std::size_t const index = static_cast< std::size_t >( modifier.m_sourceIndex );
				if ( used [ index ] )
				{
					errors.push_back( "Modifier source indices cannot be repeated." );
				}
				used [ index ] = true;
				original = &source->m_modifiers [ index ];
			}
			bool const unchangedAttribute = original && modifier.m_attributeName == original->m_attributeName;
			if ( modifier.m_attributeName.empty() || ( !unchangedAttribute &&
				 std::find( attributeNames.begin(), attributeNames.end(), modifier.m_attributeName ) == attributeNames.end() ) )
			{
				errors.push_back( "Choose a configured attribute for every new or renamed modifier." );
			}
			if ( modifier.m_operation != "Add" && modifier.m_operation != "Multiply" )
			{
				errors.push_back( "Modifier operation must be Add or Multiply." );
			}
			if ( !std::isfinite( modifier.m_magnitude ) || ( modifier.m_operation == "Multiply" && modifier.m_magnitude < 0.f ) )
			{
				errors.push_back( "Modifier values must be finite; Multiply values must be at least zero." );
			}
		}
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateTagChoice( std::string const& name, std::string const& original, std::vector< std::string > const& choices,
		char const* label, std::vector< std::string >& errors )
	{
		if ( name.empty() )
		{
			return;
		}
		if ( name.find_first_not_of( " \t\r\n\v\f" ) == std::string::npos || ( name != original &&
			 std::find( choices.begin(), choices.end(), name ) == choices.end() ) )
		{
			errors.push_back( std::string( "Choose an available " ) + label + "." );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateStacking( DesignerEffectDraft const& draft, std::vector< std::string >& errors )
	{
		if ( draft.m_stackingType != "None" && draft.m_stackingType != "AggregateBySource" && draft.m_stackingType != "AggregateByTarget" )
		{
			errors.push_back( "Stacking type must be None, AggregateBySource or AggregateByTarget." );
		}
		if ( draft.m_stackLimitCount < 1 )
		{
			errors.push_back( "Max stacks must be a positive whole number." );
		}
		if ( draft.m_stackDurationRefreshPolicy != "NeverRefresh" && draft.m_stackDurationRefreshPolicy != "RefreshOnSuccessfulApplication" )
		{
			errors.push_back( "Stack duration refresh must be NeverRefresh or RefreshOnSuccessfulApplication." );
		}
		if ( draft.m_stackPeriodResetPolicy != "NeverReset" && draft.m_stackPeriodResetPolicy != "ResetOnSuccessfulApplication" )
		{
			errors.push_back( "Stack period reset must be NeverReset or ResetOnSuccessfulApplication." );
		}
		if ( draft.m_stackExpirationPolicy != "ClearEntireStack" && draft.m_stackExpirationPolicy != "RemoveSingleStackAndRefreshDuration" &&
			 draft.m_stackExpirationPolicy != "RefreshDuration" )
		{
			errors.push_back( "Stack expiration must be ClearEntireStack, RemoveSingleStackAndRefreshDuration or RefreshDuration." );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateTagList( std::vector< DesignerEffectTagDraft > const& tags, std::vector< DesignerEffectTagDraft > const* source,
		std::vector< std::string > const& tagNames, char const* label, std::vector< std::string >& errors )
	{
		std::vector< bool > used( source ? source->size() : 0, false );
		std::vector< std::string > names;
		for ( DesignerEffectTagDraft const& tag : tags )
		{
			DesignerEffectTagDraft const* original = nullptr;
			if ( tag.m_sourceIndex < -1 || ( tag.m_sourceIndex >= 0 &&
				 ( !source || tag.m_sourceIndex >= static_cast< int >( source->size() ) ) ) )
			{
				errors.push_back( std::string( "The " ) + label + " source indices must reference an original row or be -1 for a new row." );
			}
			else if ( tag.m_sourceIndex >= 0 )
			{
				std::size_t const index = static_cast< std::size_t >( tag.m_sourceIndex );
				if ( used [ index ] )
				{
					errors.push_back( std::string( "The " ) + label + " source indices cannot be repeated." );
				}
				used [ index ] = true;
				original = &( *source ) [ index ];
			}
			if ( tag.m_name.empty() )
			{
				errors.push_back( std::string( "Choose a nonempty name for every " ) + label + "." );
			}
			ValidateTagChoice( tag.m_name, original ? original->m_name : "", tagNames, label, errors );
			if ( std::find( names.begin(), names.end(), tag.m_name ) != names.end() )
			{
				errors.push_back( std::string( "Names must be unique within the " ) + label + " list." );
			}
			names.push_back( tag.m_name );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateApplication( DesignerEffectDraft const& draft, DesignerEffectDraft const* source,
		std::vector< std::string > const& tagNames, std::vector< std::string >& errors )
	{
		ValidateTagList( draft.m_applicationRequiredTags, source ? &source->m_applicationRequiredTags : nullptr,
			tagNames, "required application tag", errors );
		ValidateTagList( draft.m_applicationBlockedTags, source ? &source->m_applicationBlockedTags : nullptr,
			tagNames, "blocked application tag", errors );
		ValidateTagList( draft.m_removeGameplayEffectsWithGrantedTags, source ? &source->m_removeGameplayEffectsWithGrantedTags : nullptr,
			tagNames, "effect removal tag", errors );
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateMetadata( DesignerEffectDraft const& draft, DesignerEffectDraft const* source,
		std::vector< std::string > const& tagNames, std::vector< std::string > const& cueTags, std::vector< std::string >& errors )
	{
		ValidateTagList( draft.m_effectTags, source ? &source->m_effectTags : nullptr, tagNames, "effect tag", errors );
		ValidateTagChoice( draft.m_grantedTag, source ? source->m_grantedTag : "", tagNames, "granted tag", errors );
		ValidateTagChoice( draft.m_gameplayCueTag, source ? source->m_gameplayCueTag : "", tagNames, "registered cue tag", errors );
		ValidateTagChoice( draft.m_gameplayCueTag, source ? source->m_gameplayCueTag : "", cueTags, "compatible Gameplay Cue", errors );
		if ( draft.m_durationPolicy == "Instant" )
		{
			bool const sourceInstant = source && source->m_durationPolicy == "Instant";
			if ( !draft.m_grantedTag.empty() && ( !sourceInstant || draft.m_grantedTag != source->m_grantedTag ) )
			{
				errors.push_back( "Instant effects cannot gain a granted tag. Clear it explicitly before changing to Instant." );
			}
			if ( !draft.m_gameplayCueTag.empty() && ( !sourceInstant || draft.m_gameplayCueTag != source->m_gameplayCueTag ) )
			{
				errors.push_back( "Instant effects cannot gain a Gameplay Cue. Clear it explicitly before changing to Instant." );
			}
		}
	}

	//-----------------------------------------------------------------------------------------------
	bool PatchTagContainer( XmlDocument& document, XmlElement& element, char const* name,
		std::vector< DesignerEffectTagDraft > const* source, std::vector< DesignerEffectTagDraft > const& tags )
	{
		if ( source && *source == tags )
		{
			return true;
		}
		XmlElement* container = element.FirstChildElement( name );
		if ( !container && tags.empty() )
		{
			return true;
		}
		if ( !container )
		{
			container = document.NewElement( name );
			element.InsertEndChild( container );
		}
		std::vector< XmlElement* > originals;
		for ( XmlElement* tag = container->FirstChildElement( "Tag" ); tag; tag = tag->NextSiblingElement( "Tag" ) )
		{
			originals.push_back( tag );
		}
		if ( originals.size() != ( source ? source->size() : 0 ) )
		{
			return false;
		}
		std::vector< bool > used( originals.size(), false );
		XmlElement* previous = nullptr;
		for ( DesignerEffectTagDraft const& entry : tags )
		{
			DesignerEffectTagDraft const* original = nullptr;
			XmlElement* tag = nullptr;
			if ( entry.m_sourceIndex >= 0 )
			{
				std::size_t const index = static_cast< std::size_t >( entry.m_sourceIndex );
				original = &( *source ) [ index ];
				tag = originals [ index ];
				used [ index ] = true;
			}
			else
			{
				tag = document.NewElement( "Tag" );
			}
			if ( !original || entry.m_name != original->m_name )
			{
				tag->SetAttribute( "name", entry.m_name.c_str() );
			}
			if ( previous )
			{
				bool followsPrevious = false;
				for ( tinyxml2::XMLNode const* node = previous->NextSibling(); node; node = node->NextSibling() )
				{
					if ( node == tag )
					{
						followsPrevious = true;
						break;
					}
				}
				if ( !followsPrevious ) container->InsertAfterChild( previous, tag );
			}
			else if ( !original )
			{
				tinyxml2::XMLNode* before = originals.empty() ? container->LastChild() : originals.front()->PreviousSibling();
				if ( before ) container->InsertAfterChild( before, tag );
				else container->InsertFirstChild( tag );
			}
			previous = tag;
		}
		for ( std::size_t index = 0; index < originals.size(); ++index )
		{
			if ( !used [ index ] ) container->DeleteChild( originals [ index ] );
		}
		if ( tags.empty() && !container->FirstAttribute() && !container->FirstChild() )
		{
			element.DeleteChild( container );
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool PatchApplication( XmlDocument& document, XmlElement& element, DesignerEffectDraft const* source, DesignerEffectDraft const& draft )
	{
		return PatchTagContainer( document, element, "ApplicationRequiredTags",
				source ? &source->m_applicationRequiredTags : nullptr, draft.m_applicationRequiredTags ) &&
			PatchTagContainer( document, element, "ApplicationBlockedTags",
				source ? &source->m_applicationBlockedTags : nullptr, draft.m_applicationBlockedTags ) &&
			PatchTagContainer( document, element, "RemoveGameplayEffectsWithGrantedTags",
				source ? &source->m_removeGameplayEffectsWithGrantedTags : nullptr, draft.m_removeGameplayEffectsWithGrantedTags );
	}

	//-----------------------------------------------------------------------------------------------
	bool PatchMetadata( XmlDocument& document, XmlElement& element, DesignerEffectDraft const* source, DesignerEffectDraft const& draft )
	{
		if ( !source || source->m_grantedTag != draft.m_grantedTag )
		{
			if ( draft.m_grantedTag.empty() ) element.DeleteAttribute( "grantedTag" );
			else element.SetAttribute( "grantedTag", draft.m_grantedTag.c_str() );
		}
		if ( !source || source->m_gameplayCueTag != draft.m_gameplayCueTag )
		{
			if ( draft.m_gameplayCueTag.empty() ) element.DeleteAttribute( "gameplayCueTag" );
			else element.SetAttribute( "gameplayCueTag", draft.m_gameplayCueTag.c_str() );
		}
		return PatchTagContainer( document, element, "EffectTags", source ? &source->m_effectTags : nullptr, draft.m_effectTags );
	}

	//-----------------------------------------------------------------------------------------------
	bool PatchAttributeEffect( XmlDocument& document, XmlElement& element, DesignerEffectDraft const& source, DesignerEffectDraft const& draft )
	{
		bool const changedPolicy = source.m_durationPolicy != draft.m_durationPolicy;
		if ( changedPolicy )
		{
			element.SetAttribute( "durationPolicy", draft.m_durationPolicy.c_str() );
		}
		if ( draft.m_durationPolicy == "Duration" )
		{
			if ( changedPolicy || source.m_durationSeconds != draft.m_durationSeconds )
			{
				SetNumber( element, "durationSeconds", draft.m_durationSeconds );
			}
		}
		else if ( changedPolicy )
		{
			element.DeleteAttribute( "durationSeconds" );
		}
		if ( source.m_periodSeconds != draft.m_periodSeconds )
		{
			if ( draft.m_periodSeconds > 0.f ) SetNumber( element, "periodSeconds", draft.m_periodSeconds );
			else element.DeleteAttribute( "periodSeconds" );
		}
		else if ( changedPolicy && draft.m_durationPolicy == "Instant" )
		{
			element.DeleteAttribute( "periodSeconds" );
		}
		std::vector< XmlElement* > originals;
		for ( XmlElement* modifier = element.FirstChildElement( "Modifier" ); modifier; modifier = modifier->NextSiblingElement( "Modifier" ) )
		{
			originals.push_back( modifier );
		}
		if ( originals.size() != source.m_modifiers.size() )
		{
			return false;
		}
		std::vector< bool > used( originals.size(), false );
		XmlElement* previous = nullptr;
		for ( DesignerEffectModifierDraft const& entry : draft.m_modifiers )
		{
			DesignerEffectModifierDraft const* original = nullptr;
			XmlElement* modifier = nullptr;
			if ( entry.m_sourceIndex >= 0 )
			{
				std::size_t const index = static_cast< std::size_t >( entry.m_sourceIndex );
				original = &source.m_modifiers [ index ];
				modifier = originals [ index ];
				used [ index ] = true;
			}
			else
			{
				modifier = document.NewElement( "Modifier" );
			}
			if ( !original || entry.m_attributeName != original->m_attributeName )
			{
				modifier->SetAttribute( "attributeName", entry.m_attributeName.c_str() );
			}
			if ( !original || entry.m_operation != original->m_operation )
			{
				modifier->SetAttribute( "operation", entry.m_operation.c_str() );
			}
			if ( !original || entry.m_magnitude != original->m_magnitude )
			{
				SetNumber( *modifier, "magnitude", entry.m_magnitude );
			}
			if ( previous )
			{
				bool followsPrevious = false;
				for ( tinyxml2::XMLNode const* node = previous->NextSibling(); node; node = node->NextSibling() )
				{
					if ( node == modifier )
					{
						followsPrevious = true;
						break;
					}
				}
				if ( !followsPrevious ) element.InsertAfterChild( previous, modifier );
			}
			else if ( !original )
			{
				tinyxml2::XMLNode* before = originals.empty() ? element.LastChild() : originals.front()->PreviousSibling();
				if ( before ) element.InsertAfterChild( before, modifier );
				else element.InsertFirstChild( modifier );
			}
			previous = modifier;
		}
		for ( std::size_t index = 0; index < originals.size(); ++index )
		{
			if ( !used [ index ] ) element.DeleteChild( originals [ index ] );
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void PatchStackingAttribute( XmlElement& element, char const* name, std::string const& value,
		std::string const& original, std::string const& defaultValue )
	{
		if ( value == original ) return;
		if ( value == defaultValue ) element.DeleteAttribute( name );
		else element.SetAttribute( name, value.c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	void PatchStacking( XmlElement& element, DesignerEffectDraft const* source, DesignerEffectDraft const& draft )
	{
		DesignerEffectDraft const defaults;
		DesignerEffectDraft const& original = source ? *source : defaults;
		PatchStackingAttribute( element, "stackingType", draft.m_stackingType, original.m_stackingType, defaults.m_stackingType );
		PatchStackingAttribute( element, "stackDurationRefreshPolicy", draft.m_stackDurationRefreshPolicy,
			original.m_stackDurationRefreshPolicy, defaults.m_stackDurationRefreshPolicy );
		PatchStackingAttribute( element, "stackPeriodResetPolicy", draft.m_stackPeriodResetPolicy,
			original.m_stackPeriodResetPolicy, defaults.m_stackPeriodResetPolicy );
		PatchStackingAttribute( element, "stackExpirationPolicy", draft.m_stackExpirationPolicy,
			original.m_stackExpirationPolicy, defaults.m_stackExpirationPolicy );
		if ( draft.m_stackLimitCount != original.m_stackLimitCount )
		{
			if ( draft.m_stackLimitCount == defaults.m_stackLimitCount ) element.DeleteAttribute( "stackLimitCount" );
			else element.SetAttribute( "stackLimitCount", draft.m_stackLimitCount );
		}
	}

	//-----------------------------------------------------------------------------------------------
	bool PatchEffectDefinition( XmlDocument& document, XmlElement& element, DesignerEffectDraft const* source, DesignerEffectDraft const& draft )
	{
		if ( !source )
		{
			element.SetAttribute( "id", draft.m_id.c_str() );
			element.SetAttribute( "durationPolicy", draft.m_durationPolicy.c_str() );
			if ( draft.m_durationPolicy == "Duration" )
			{
				SetNumber( element, "durationSeconds", draft.m_durationSeconds );
			}
			if ( draft.m_periodSeconds > 0.f )
			{
				SetNumber( element, "periodSeconds", draft.m_periodSeconds );
			}
			for ( DesignerEffectModifierDraft const& entry : draft.m_modifiers )
			{
				XmlElement* modifier = document.NewElement( "Modifier" );
				modifier->SetAttribute( "attributeName", entry.m_attributeName.c_str() );
				modifier->SetAttribute( "operation", entry.m_operation.c_str() );
				SetNumber( *modifier, "magnitude", entry.m_magnitude );
				element.InsertEndChild( modifier );
			}
		}
		else if ( source->m_editMode == DesignerEffectEditMode::AttributeModifiers )
		{
			if ( !PatchAttributeEffect( document, element, *source, draft ) )
			{
				return false;
			}
		}
		else
		{
			if ( source->m_durationSeconds != draft.m_durationSeconds )
			{
				SetNumber( element, "durationSeconds", draft.m_durationSeconds );
			}
			if ( source->m_periodSeconds != draft.m_periodSeconds )
			{
				SetNumber( element, "periodSeconds", draft.m_periodSeconds );
			}
			XmlElement* modifier = element.FirstChildElement( "Modifier" );
			for ( std::size_t index = 0; index < source->m_modifiers.size(); ++index )
			{
				if ( !modifier || source->m_modifiers [ index ].m_sourceIndex != static_cast< int >( index ) )
				{
					return false;
				}
				if ( source->m_modifiers [ index ].m_magnitude != draft.m_modifiers [ index ].m_magnitude )
				{
					SetNumber( *modifier, "magnitude", draft.m_modifiers [ index ].m_magnitude );
				}
				modifier = modifier->NextSiblingElement( "Modifier" );
			}
		}
		if ( !PatchMetadata( document, element, source, draft ) || !PatchApplication( document, element, source, draft ) ) return false;
		PatchStacking( element, source, draft );
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void ValidateCandidateProfile( DesignerEffectDraft const& draft, DesignerEffectDraft const* source, std::vector< std::string >& errors )
	{
		if ( !errors.empty() )
		{
			return;
		}
		XmlDocument document;
		XmlElement* element = nullptr;
		if ( source )
		{
			if ( document.Parse( source->m_sourceXml.c_str() ) == tinyxml2::XML_SUCCESS )
			{
				element = document.RootElement();
			}
		}
		else
		{
			element = document.NewElement( "GameplayEffectDefinition" );
			document.InsertEndChild( element );
		}
		if ( !element || !PatchEffectDefinition( document, *element, source, draft ) )
		{
			errors.push_back( "Cannot validate the candidate effect against its source XML." );
			return;
		}
		DesignerEffectDraft const candidate = ReadEffect( *element );
		if ( !candidate.IsEditable() )
		{
			errors.push_back( "The selected tags and values would create an unsupported effect profile. " + candidate.m_readOnlyReason );
		}
	}
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectTagDraft::operator==( DesignerEffectTagDraft const& other ) const
{
	return m_name == other.m_name && m_sourceIndex == other.m_sourceIndex;
}

bool DesignerEffectModifierDraft::operator==( DesignerEffectModifierDraft const& other ) const
{
	return m_attributeName == other.m_attributeName && m_operation == other.m_operation && m_magnitude == other.m_magnitude && m_sourceIndex == other.m_sourceIndex;
}

bool DesignerEffectDraft::IsEditable() const
{
	return m_editMode != DesignerEffectEditMode::ReadOnly;
}

bool DesignerEffectDraft::IsDamage() const
{
	return m_editMode == DesignerEffectEditMode::InstantDamage || m_editMode == DesignerEffectEditMode::PeriodicDamage;
}

float DesignerEffectDraft::GetDamage() const
{
	return IsDamage() && m_modifiers.size() == 1 ? -m_modifiers.front().m_magnitude : 0.f;
}

void DesignerEffectDraft::SetDamage( float damage )
{
	if ( IsDamage() && m_modifiers.size() == 1 )
	{
		m_modifiers.front().m_magnitude = -damage;
	}
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDraft::operator==( DesignerEffectDraft const& other ) const
{
	return m_id == other.m_id && m_durationPolicy == other.m_durationPolicy && m_readOnlyReason == other.m_readOnlyReason &&
		m_sourceXml == other.m_sourceXml && m_editMode == other.m_editMode && m_durationSeconds == other.m_durationSeconds &&
		m_periodSeconds == other.m_periodSeconds && m_modifiers == other.m_modifiers && m_effectTags == other.m_effectTags &&
		m_applicationRequiredTags == other.m_applicationRequiredTags && m_applicationBlockedTags == other.m_applicationBlockedTags &&
		m_removeGameplayEffectsWithGrantedTags == other.m_removeGameplayEffectsWithGrantedTags &&
		m_grantedTag == other.m_grantedTag && m_gameplayCueTag == other.m_gameplayCueTag && m_stackingType == other.m_stackingType &&
		m_stackLimitCount == other.m_stackLimitCount && m_stackDurationRefreshPolicy == other.m_stackDurationRefreshPolicy &&
		m_stackPeriodResetPolicy == other.m_stackPeriodResetPolicy && m_stackExpirationPolicy == other.m_stackExpirationPolicy;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::Load( std::string const& directory, std::string& error )
{
	error.clear();
	if ( HasChanges() )
	{
		error = "Save or discard the effect draft before reloading.";
		return false;
	}
	GameplayEffectAssetLibrary assets( directory );
	if ( !assets.Refresh( error ) )
	{
		return false;
	}
	std::vector< DesignerEffectDraft > effects;
	effects.reserve( assets.GetAssets().size() );
	for ( GameplayEffectAssetEntry const& asset : assets.GetAssets() )
	{
		DesignerEffectDraft effect;
		if ( !ReadEffectAsset( asset, effect, error ) )
		{
			return false;
		}
		effects.push_back( std::move( effect ) );
	}
	std::string selectedId;
	if ( m_selected >= 0 && m_selected < static_cast< int >( m_savedAssets.size() ) )
	{
		selectedId = m_savedAssets [ m_selected ].m_assetId;
	}
	m_savedAssets = assets.GetAssets();
	m_assets = std::move( assets );
	m_effects = std::move( effects );
	m_savedEffects = m_effects;
	m_path.clear();
	m_source.clear();
	m_lastBackupPath.clear();
	m_newAssetName.clear();
	m_previousAssetId.clear();
	m_isNewEffect = false;
	m_selected = -1;
	m_draft = DesignerEffectDraft();
	int selected = -1;
	int firstEditable = -1;
	for ( int index = 0; index < static_cast< int >( m_effects.size() ); ++index )
	{
		if ( m_savedAssets [ index ].m_assetId == selectedId )
		{
			selected = index;
		}
		if ( firstEditable < 0 && m_effects [ index ].IsEditable() )
		{
			firstEditable = index;
		}
	}
	if ( selected < 0 && !m_effects.empty() )
	{
		selected = firstEditable >= 0 ? firstEditable : 0;
	}
	if ( selected >= 0 )
	{
		Select( selected );
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectDocument::SetAttributeNames( std::vector< std::string > const& attributeNames )
{
	m_attributeNames = attributeNames;
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectDocument::SetTagChoices( std::vector< std::string > const& tagNames, std::vector< std::string > const& cueTags )
{
	m_tagNames = tagNames;
	m_cueTags = cueTags;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::CanEditStructure() const
{
	DesignerEffectDraft const* saved = GetSavedDraft();
	return m_isNewEffect || ( saved && saved->m_editMode == DesignerEffectEditMode::AttributeModifiers );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::CanEditMetadata() const
{
	DesignerEffectDraft const* saved = GetSavedDraft();
	return m_isNewEffect || ( saved && saved->IsEditable() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::CanEditStacking() const
{
	DesignerEffectDraft const* saved = GetSavedDraft();
	return m_isNewEffect || ( saved && saved->IsEditable() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::CanEditApplication() const
{
	DesignerEffectDraft const* saved = GetSavedDraft();
	return m_isNewEffect || ( saved && saved->IsEditable() );
}

//-----------------------------------------------------------------------------------------------
DesignerEffectModifierDraft const* DesignerEffectDocument::GetSavedModifier( int draftIndex ) const
{
	DesignerEffectDraft const* saved = GetSavedDraft();
	if ( !saved || draftIndex < 0 || draftIndex >= static_cast< int >( m_draft.m_modifiers.size() ) )
	{
		return nullptr;
	}
	int const sourceIndex = m_draft.m_modifiers [ draftIndex ].m_sourceIndex;
	return sourceIndex >= 0 && sourceIndex < static_cast< int >( saved->m_modifiers.size() ) ? &saved->m_modifiers [ sourceIndex ] : nullptr;
}

//-----------------------------------------------------------------------------------------------
DesignerEffectTagDraft const* DesignerEffectDocument::GetSavedEffectTag( int draftIndex ) const
{
	DesignerEffectDraft const* saved = GetSavedDraft();
	if ( !saved || draftIndex < 0 || draftIndex >= static_cast< int >( m_draft.m_effectTags.size() ) )
	{
		return nullptr;
	}
	int const sourceIndex = m_draft.m_effectTags [ draftIndex ].m_sourceIndex;
	return sourceIndex >= 0 && sourceIndex < static_cast< int >( saved->m_effectTags.size() ) ? &saved->m_effectTags [ sourceIndex ] : nullptr;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::CreateNew( std::vector< std::string > const& attributeNames, std::string& error )
{
	error.clear();
	if ( !m_assets )
	{
		error = "Load the effect asset directory before creating an effect.";
		return false;
	}
	if ( HasChanges() )
	{
		error = "Save or discard the effect draft before creating an effect.";
		return false;
	}
	m_previousAssetId.clear();
	if ( m_selected >= 0 && m_selected < static_cast< int >( m_savedAssets.size() ) )
	{
		m_previousAssetId = m_savedAssets [ m_selected ].m_assetId;
	}
	SetAttributeNames( attributeNames );
	m_isNewEffect = true;
	m_selected = -1;
	m_draft = DesignerEffectDraft();
	m_draft.m_durationPolicy = "Instant";
	m_draft.m_editMode = DesignerEffectEditMode::AttributeModifiers;
	m_source.clear();
	m_lastBackupPath.clear();
	SetNewAssetName( "GE_NewEffect" );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::IsNewEffect() const
{
	return m_isNewEffect;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerEffectDocument::GetNewAssetName() const
{
	return m_newAssetName;
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectDocument::SetNewAssetName( std::string const& assetName )
{
	if ( !m_isNewEffect )
	{
		return;
	}
	m_newAssetName = assetName;
	m_draft.m_id = assetName.compare( 0, 3, "GE_" ) == 0 ? assetName.substr( 3 ) : "";
	std::string error;
	if ( GameplayEffectAssetLibrary::ValidateAssetName( assetName, error ) )
	{
		m_path = ( std::filesystem::u8path( m_assets->GetDirectory() ) / ( assetName + ".xml" ) ).u8string();
	}
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::Select( int index )
{
	if ( index < 0 || index >= static_cast< int >( m_effects.size() ) || index >= static_cast< int >( m_savedAssets.size() ) || HasChanges() )
	{
		return false;
	}
	m_selected = index;
	m_draft = m_effects [ index ];
	m_path = m_savedAssets [ index ].m_path;
	m_source = m_savedAssets [ index ].m_source;
	m_lastBackupPath.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEffectDocument::GetSelectedAssetId() const
{
	return !m_isNewEffect && m_selected >= 0 && m_selected < static_cast< int >( m_savedAssets.size() )
		? m_savedAssets [ m_selected ].m_assetId : "";
}

//-----------------------------------------------------------------------------------------------
int DesignerEffectDocument::FindAssetIndexById( std::string const& assetId ) const
{
	for ( int index = 0; index < static_cast< int >( m_savedAssets.size() ); ++index )
	{
		if ( m_savedAssets [ index ].m_assetId == assetId ) return index;
	}
	return -1;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::HasChanges() const
{
	return m_isNewEffect || ( HasSelection( *this ) && !( m_draft == m_effects [ m_selected ] ) );
}

//-----------------------------------------------------------------------------------------------
DesignerEffectDraft const* DesignerEffectDocument::GetSavedDraft() const
{
	return !m_isNewEffect && HasSelection( *this ) && m_selected < static_cast< int >( m_savedEffects.size() ) ? &m_savedEffects [ m_selected ] : nullptr;
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectDocument::Discard()
{
	if ( m_isNewEffect )
	{
		std::string const previousAssetId = m_previousAssetId;
		m_isNewEffect = false;
		m_newAssetName.clear();
		m_previousAssetId.clear();
		m_selected = -1;
		m_draft = DesignerEffectDraft();
		m_path.clear();
		m_source.clear();
		m_lastBackupPath.clear();
		for ( std::size_t index = 0; index < m_savedAssets.size(); ++index )
		{
			if ( m_savedAssets [ index ].m_assetId == previousAssetId )
			{
				Select( static_cast< int >( index ) );
				break;
			}
		}
		return;
	}
	m_draft = HasSelection( *this ) ? m_effects [ m_selected ] : DesignerEffectDraft();
}

//-----------------------------------------------------------------------------------------------
std::vector< std::string > DesignerEffectDocument::Validate() const
{
	if ( m_isNewEffect )
	{
		std::vector< std::string > errors;
		ValidateStacking( m_draft, errors );
		ValidateApplication( m_draft, nullptr, m_tagNames, errors );
		std::string nameError;
		bool const validName = GameplayEffectAssetLibrary::ValidateAssetName( m_newAssetName, nameError );
		if ( !validName )
		{
			errors.push_back( nameError );
		}
		if ( !m_assets || m_selected != -1 || !m_source.empty() || !m_draft.m_sourceXml.empty() || !m_draft.m_readOnlyReason.empty() ||
			 m_draft.m_editMode != DesignerEffectEditMode::AttributeModifiers )
		{
			errors.push_back( "New effects require an unchanged attribute-effect draft without authored source XML." );
		}
		if ( validName && ( m_draft.m_id != m_newAssetName.substr( 3 ) || ( m_assets &&
			 m_path != ( std::filesystem::u8path( m_assets->GetDirectory() ) / ( m_newAssetName + ".xml" ) ).u8string() ) ) )
		{
			errors.push_back( "The new effect ID and destination must match its asset name." );
		}
		ValidateAttributeEffect( m_draft, nullptr, m_attributeNames, errors );
		ValidateMetadata( m_draft, nullptr, m_tagNames, m_cueTags, errors );
		ValidateCandidateProfile( m_draft, nullptr, errors );
		return errors;
	}
	if ( !HasSelection( *this ) )
	{
		return { "Select an effect." };
	}
	DesignerEffectDraft const& source = m_effects [ m_selected ];
	if ( !m_assets || m_selected >= static_cast< int >( m_savedEffects.size() ) || m_selected >= static_cast< int >( m_savedAssets.size() ) ||
		 !( source == m_savedEffects [ m_selected ] ) || m_savedAssets [ m_selected ].m_effectId != source.m_id ||
		 m_path != m_savedAssets [ m_selected ].m_path || m_source != m_savedAssets [ m_selected ].m_source )
	{
		return { "The selected source snapshot is inconsistent. Reload the effect XML." };
	}
	if ( !source.IsEditable() )
	{
		return { source.m_readOnlyReason.empty() ? "This effect is read-only." : source.m_readOnlyReason };
	}
	std::vector< std::string > errors;
	ValidateStacking( m_draft, errors );
	ValidateApplication( m_draft, &source, m_tagNames, errors );
	if ( m_draft.m_id != source.m_id || m_draft.m_editMode != source.m_editMode || m_draft.m_readOnlyReason != source.m_readOnlyReason || m_draft.m_sourceXml != source.m_sourceXml )
	{
		errors.push_back( "Effect identity, editing profile, and source XML are read-only." );
	}
	if ( CanEditStructure() )
	{
		ValidateAttributeEffect( m_draft, &source, m_attributeNames, errors );
		ValidateMetadata( m_draft, &source, m_tagNames, m_cueTags, errors );
		ValidateCandidateProfile( m_draft, &source, errors );
		return errors;
	}
	if ( m_draft.m_durationPolicy != source.m_durationPolicy )
	{
		errors.push_back( "Duration policy is read-only for this effect profile." );
	}
	if ( !std::isfinite( m_draft.m_durationSeconds ) || !std::isfinite( m_draft.m_periodSeconds ) )
	{
		errors.push_back( "Duration and period must be finite numbers." );
	}
	if ( CanEditDuration( source ) )
	{
		if ( m_draft.m_durationSeconds <= 0.f )
		{
			errors.push_back( "Duration must be greater than zero." );
		}
	}
	else if ( m_draft.m_durationSeconds != source.m_durationSeconds )
	{
		errors.push_back( "Duration is read-only for this effect profile." );
	}
	if ( source.m_editMode == DesignerEffectEditMode::PeriodicDamage )
	{
		if ( !IsValidPeriodicTiming( m_draft ) )
		{
			errors.push_back( "Periodic damage requires a finite interval of at least 0.01 seconds, no longer than a finite Duration." );
		}
	}
	else if ( m_draft.m_periodSeconds != source.m_periodSeconds )
	{
		errors.push_back( "Tick period is read-only for this effect profile." );
	}
	if ( m_draft.m_modifiers.size() != source.m_modifiers.size() )
	{
		errors.push_back( "The modifier list is read-only; modifiers cannot be added or removed." );
		return errors;
	}
	for ( size_t index = 0; index < source.m_modifiers.size(); ++index )
	{
		DesignerEffectModifierDraft const& original = source.m_modifiers [ index ];
		DesignerEffectModifierDraft const& draft = m_draft.m_modifiers [ index ];
		if ( draft.m_attributeName != original.m_attributeName || draft.m_operation != original.m_operation || draft.m_sourceIndex != original.m_sourceIndex )
		{
			errors.push_back( "Modifier order, source index, attribute, and operation are read-only." );
		}
		if ( !std::isfinite( draft.m_magnitude ) )
		{
			errors.push_back( "Modifier magnitudes must be finite numbers." );
		}
		else if ( source.IsDamage() && draft.m_magnitude > 0.f )
		{
			errors.push_back( "Damage must be at least zero; its XML magnitude must be at most zero." );
		}
		else if ( original.m_operation == "Multiply" && draft.m_magnitude < 0.f )
		{
			errors.push_back( "Multiply magnitudes must be at least zero." );
		}
	}
	ValidateMetadata( m_draft, &source, m_tagNames, m_cueTags, errors );
	ValidateCandidateProfile( m_draft, &source, errors );
	return errors;
}

//-----------------------------------------------------------------------------------------------
XmlElement* DesignerEffectDocument::Patch( XmlDocument& document ) const
{
	if ( !Validate().empty() )
	{
		return nullptr;
	}
	if ( m_isNewEffect )
	{
		document.Clear();
		XmlElement* element = document.NewElement( "GameplayEffectDefinition" );
		document.InsertEndChild( element );
		return PatchEffectDefinition( document, *element, nullptr, m_draft ) ? element : nullptr;
	}
	std::string const& definition = m_savedAssets [ m_selected ].m_definitionXml;
	if ( document.Parse( definition.c_str(), definition.size() ) != tinyxml2::XML_SUCCESS )
	{
		return nullptr;
	}
	XmlElement* element = document.RootElement();
	DesignerEffectDraft const& source = m_effects [ m_selected ];
	if ( !element || std::string( element->Name() ) != "GameplayEffectDefinition" || element->NextSiblingElement() ||
		 AttributeText( *element, "id" ) != source.m_id || SerializeElement( *element ) != source.m_sourceXml )
	{
		return nullptr;
	}
	return PatchEffectDefinition( document, *element, &source, m_draft ) ? element : nullptr;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectDocument::Save( std::string& error )
{
	error.clear();
	std::vector< std::string > const errors = Validate();
	if ( !errors.empty() )
	{
		error = errors.front();
		return false;
	}
	if ( !HasChanges() )
	{
		error = "No unsaved effect changes.";
		return false;
	}
	XmlDocument document;
	XmlElement const* element = Patch( document );
	if ( !element )
	{
		error = "Cannot locate the selected source effect. Your draft is retained.";
		return false;
	}
	tinyxml2::XMLPrinter printer;
	element->Accept( &printer );
	std::string const serialized = printer.CStr();
	XmlDocument reparsed;
	if ( reparsed.Parse( serialized.c_str(), serialized.size() ) != tinyxml2::XML_SUCCESS || !SameDomNode( document, reparsed ) )
	{
		error = "Saving would change existing XML values during serialization. No file was written; your draft is retained. Repair the source XML before saving.";
		return false;
	}
	XmlElement const* savedElement = reparsed.RootElement();
	if ( !savedElement || std::string( savedElement->Name() ) != "GameplayEffectDefinition" || AttributeText( *savedElement, "id" ) != m_draft.m_id )
	{
		error = "Cannot locate the serialized source effect. Your draft is retained.";
		return false;
	}
	DesignerEffectDraft savedDraft = ReadEffect( *savedElement );
	if ( m_isNewEffect )
	{
		std::vector< GameplayEffectAssetEntry > savedAssets = m_savedAssets;
		std::vector< DesignerEffectDraft > effects = m_effects;
		std::vector< DesignerEffectDraft > savedEffects = m_savedEffects;
		std::size_t insertion = 0;
		while ( insertion < savedAssets.size() && savedAssets [ insertion ].m_path < m_path )
		{
			++insertion;
		}
		savedAssets.insert( savedAssets.begin() + insertion, GameplayEffectAssetEntry() );
		effects.insert( effects.begin() + insertion, savedDraft );
		savedEffects.insert( savedEffects.begin() + insertion, savedDraft );
		std::string createdId;
		if ( !m_assets->Create( m_newAssetName, serialized, createdId, error ) )
		{
			return false;
		}
		GameplayEffectAssetEntry const& created = *m_assets->FindById( createdId );
		savedAssets [ insertion ] = created;
		int selected = -1;
		for ( std::size_t index = 0; index < savedAssets.size(); ++index )
		{
			if ( savedAssets [ index ].m_assetId == createdId )
			{
				selected = static_cast< int >( index );
				break;
			}
		}
		m_savedAssets = std::move( savedAssets );
		m_effects = std::move( effects );
		m_savedEffects = std::move( savedEffects );
		m_selected = selected;
		m_draft = std::move( savedDraft );
		m_path = created.m_path;
		m_source = created.m_source;
		m_lastBackupPath.clear();
		m_newAssetName.clear();
		m_previousAssetId.clear();
		m_isNewEffect = false;
		return true;
	}
	std::string const assetId = m_savedAssets [ m_selected ].m_assetId;
	std::string backupPath;
	if ( !m_assets->SaveDefinition( m_savedAssets [ m_selected ], serialized, backupPath, error ) )
	{
		return false;
	}
	m_savedAssets [ m_selected ] = *m_assets->FindById( assetId );
	m_source = m_savedAssets [ m_selected ].m_source;
	m_lastBackupPath = std::move( backupPath );
	m_draft = std::move( savedDraft );
	m_effects [ m_selected ] = m_draft;
	m_savedEffects [ m_selected ] = m_draft;
	return true;
}
