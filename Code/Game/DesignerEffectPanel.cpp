#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerEffectPanel.hpp"

#include "Game/AbilityTuningSession.hpp"
#include "Game/DesignerAbilityActions.hpp"
#include "Game/DesignerAbilityDocument.hpp"
#include "Game/DesignerEffectDocument.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/DesignerXmlFile.hpp"
#include "Game/GameCommon.hpp"
#include "Game/GameplayEffectAssetLibrary.hpp"

#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"
#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <charconv>
#include <map>
#include <system_error>
#include <cstddef>
#include <cmath>
#include <memory>
#include <sstream>
#include <locale>
#include <limits>
#include <initializer_list>
#include <string>
#include <vector>

namespace
{
	enum class EffectAction
	{
		None,
		New,
		Apply,
		Save,
		Discard,
		Reload,
		Select
	};

	//-----------------------------------------------------------------------------------------------
	std::vector< std::string > GatherAttributeNames()
	{
		std::vector< std::string > names;
		for ( AbilitySystemComponentDefinition const* definition : AbilitySystemComponentDefinition::s_definitions )
		{
			if ( !definition )
			{
				continue;
			}
			for ( auto const& attribute : definition->m_initialAttributeValues )
			{
				if ( !attribute.first.GetName().empty() )
				{
					names.push_back( attribute.first.GetName() );
				}
			}
		}
		std::sort( names.begin(), names.end() );
		names.erase( std::unique( names.begin(), names.end() ), names.end() );
		return names;
	}

	//-----------------------------------------------------------------------------------------------
	bool FindTagPath( GameplayTagNode const* node, std::string const& prefix, GameplayTag const& tag, std::string& name )
	{
		if ( !node ) return false;
		std::string const path = node->m_tag.empty() ? prefix : ( prefix.empty() ? node->m_tag : prefix + "." + node->m_tag );
		if ( !path.empty() && node->m_id == tag.m_id )
		{
			name = path;
			return true;
		}
		for ( GameplayTagNode const* child : node->m_children )
		{
			if ( FindTagPath( child, path, tag, name ) ) return true;
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	std::string RuntimeTagName( GameplayTag const& tag )
	{
		if ( !tag.IsValid() ) return "None";
		std::string name;
		return FindTagPath( GameplayTagManager::Get().GetRootNode(), "", tag, name ) ? name : "Unavailable";
	}

	//-----------------------------------------------------------------------------------------------
	bool GatherEffectTagChoices( AbilitySystemConfig const& config, std::vector< std::string >& tagNames,
		std::vector< std::string >& cueNames, std::string& error )
	{
		std::string source;
		if ( !DesignerXmlFile::Read( config.m_gameplayTagDefsFilePath, source, error ) ) return false;
		tinyxml2::XMLDocument xml;
		if ( xml.Parse( source.c_str(), source.size() ) != tinyxml2::XML_SUCCESS || !xml.RootElement() ||
			 std::string( xml.RootElement()->Name() ) != "Definitions" || xml.RootElement()->NextSiblingElement() )
		{
			error = "Cannot read registered tag choices from the tag definitions.";
			return false;
		}
		std::vector< std::string > declared = config.m_additionalGameplayTagNames;
		for ( auto const* element = xml.RootElement()->FirstChildElement(); element; element = element->NextSiblingElement() )
		{
			char const* name = element->Attribute( "name" );
			if ( std::string( element->Name() ) != "Tag" || !name || !*name || element->FirstChildElement() )
			{
				error = "Tag definitions contain an invalid entry.";
				return false;
			}
			declared.emplace_back( name );
		}
		GameplayTagManager& tags = GameplayTagManager::Get();
		std::vector< std::string > available;
		for ( std::string const& name : declared )
		{
			GameplayTag const tag = tags.RequestTag( name );
			std::string path;
			if ( tag.IsValid() && FindTagPath( tags.GetRootNode(), "", tag, path ) && path == name ) available.push_back( name );
		}
		std::sort( available.begin(), available.end() );
		available.erase( std::unique( available.begin(), available.end() ), available.end() );
		char const* const compatibleCues[] = {
			"GameplayCue.VFX.Burning", "GameplayCue.VFX.Poisoned", "GameplayCue.VFX.Frost", "GameplayCue.VFX.Shock",
			"GameplayCue.VFX.WindDisplacement", "GameplayCue.VFX.WeaponFire", "GameplayCue.VFX.WeaponPoison",
			"GameplayCue.VFX.WeaponFrost", "GameplayCue.VFX.WeaponLightning", "GameplayCue.VFX.WeaponWind"
		};
		GameplayCueManager const& cues = GameplayCueManager::Get();
		std::vector< std::string > availableCues;
		for ( char const* name : compatibleCues )
		{
			GameplayTag const tag = tags.RequestTag( name );
			auto const factory = cues.m_actorCueFactories.find( tag );
			if ( std::binary_search( available.begin(), available.end(), std::string( name ) ) && factory != cues.m_actorCueFactories.end() &&
				 factory->second && cues.m_staticCues.find( tag ) == cues.m_staticCues.end() ) availableCues.emplace_back( name );
		}
		std::sort( availableCues.begin(), availableCues.end() );
		tagNames = std::move( available );
		cueNames = std::move( availableCues );
		error.clear();
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	std::string MetadataShape( DesignerEffectDraft const& draft )
	{
		std::string text = "Tags:";
		std::vector< std::string > names;
		for ( DesignerEffectTagDraft const& tag : draft.m_effectTags ) names.push_back( tag.m_name );
		std::sort( names.begin(), names.end() );
		for ( std::string const& name : names ) text += " " + name;
		return text + " | Granted: " + ( draft.m_grantedTag.empty() ? "None" : draft.m_grantedTag ) +
			" | Cue: " + ( draft.m_gameplayCueTag.empty() ? "None" : draft.m_gameplayCueTag );
	}

	//-----------------------------------------------------------------------------------------------
	std::string MetadataShape( GameplayEffectDefinition const& loaded )
	{
		std::string text = "Tags:";
		std::vector< std::string > names;
		for ( GameplayTag const& tag : loaded.m_effectTags ) names.push_back( RuntimeTagName( tag ) );
		std::sort( names.begin(), names.end() );
		for ( std::string const& name : names ) text += " " + name;
		return text + " | Granted: " + RuntimeTagName( loaded.m_grantedTag ) + " | Cue: " + RuntimeTagName( loaded.m_gameplayCueTag );
	}

	//-----------------------------------------------------------------------------------------------
	std::vector< std::string > EffectTagNames( DesignerEffectDraft const& draft )
	{
		std::vector< std::string > names;
		for ( DesignerEffectTagDraft const& tag : draft.m_effectTags ) names.push_back( tag.m_name );
		std::sort( names.begin(), names.end() );
		return names;
	}

	//-----------------------------------------------------------------------------------------------
	bool MetadataMatches( DesignerEffectDraft const& first, DesignerEffectDraft const& second )
	{
		return first.m_grantedTag == second.m_grantedTag && first.m_gameplayCueTag == second.m_gameplayCueTag &&
			EffectTagNames( first ) == EffectTagNames( second );
	}

	//-----------------------------------------------------------------------------------------------
	bool MetadataMatches( DesignerEffectDraft const& draft, GameplayEffectDefinition const& loaded )
	{
		std::vector< std::string > names;
		for ( GameplayTag const& tag : loaded.m_effectTags ) names.push_back( RuntimeTagName( tag ) );
		std::sort( names.begin(), names.end() );
		bool const granted = draft.m_grantedTag.empty() ? !loaded.m_grantedTag.IsValid() :
			GameplayTagManager::Get().RequestTag( draft.m_grantedTag ).IsValid() && GameplayTagManager::Get().RequestTag( draft.m_grantedTag ) == loaded.m_grantedTag;
		bool const cue = draft.m_gameplayCueTag.empty() ? !loaded.m_gameplayCueTag.IsValid() :
			GameplayTagManager::Get().RequestTag( draft.m_gameplayCueTag ).IsValid() && GameplayTagManager::Get().RequestTag( draft.m_gameplayCueTag ) == loaded.m_gameplayCueTag;
		return granted && cue && EffectTagNames( draft ) == names;
	}

	//-----------------------------------------------------------------------------------------------
	std::vector< std::string > ApplicationTagNames( std::vector< DesignerEffectTagDraft > const& tags )
	{
		std::vector< std::string > names;
		for ( DesignerEffectTagDraft const& tag : tags ) names.push_back( tag.m_name );
		std::sort( names.begin(), names.end() );
		return names;
	}

	//-----------------------------------------------------------------------------------------------
	std::vector< std::string > ApplicationTagNames( std::vector< GameplayTag > const& tags )
	{
		std::vector< std::string > names;
		for ( GameplayTag const& tag : tags ) names.push_back( RuntimeTagName( tag ) );
		std::sort( names.begin(), names.end() );
		return names;
	}

	//-----------------------------------------------------------------------------------------------
	std::string ApplicationTagText( std::vector< std::string > const& names )
	{
		if ( names.empty() ) return "None";
		std::string text;
		for ( std::string const& name : names )
		{
			if ( !text.empty() ) text += ", ";
			text += name;
		}
		return text;
	}

	//-----------------------------------------------------------------------------------------------
	bool ApplicationMatches( DesignerEffectDraft const& first, DesignerEffectDraft const& second )
	{
		return ApplicationTagNames( first.m_applicationRequiredTags ) == ApplicationTagNames( second.m_applicationRequiredTags ) &&
			ApplicationTagNames( first.m_applicationBlockedTags ) == ApplicationTagNames( second.m_applicationBlockedTags ) &&
			ApplicationTagNames( first.m_removeGameplayEffectsWithGrantedTags ) == ApplicationTagNames( second.m_removeGameplayEffectsWithGrantedTags );
	}

	//-----------------------------------------------------------------------------------------------
	bool ApplicationMatches( DesignerEffectDraft const& draft, GameplayEffectDefinition const& loaded )
	{
		return ApplicationTagNames( draft.m_applicationRequiredTags ) == ApplicationTagNames( loaded.m_applicationRequiredTags ) &&
			ApplicationTagNames( draft.m_applicationBlockedTags ) == ApplicationTagNames( loaded.m_applicationBlockedTags ) &&
			ApplicationTagNames( draft.m_removeGameplayEffectsWithGrantedTags ) == ApplicationTagNames( loaded.m_removeGameplayEffectsWithGrantedTags );
	}

	//-----------------------------------------------------------------------------------------------
	std::string ApplicationShape( DesignerEffectDraft const& draft )
	{
		return "Required (all): " + ApplicationTagText( ApplicationTagNames( draft.m_applicationRequiredTags ) ) +
			" | Blocked (any): " + ApplicationTagText( ApplicationTagNames( draft.m_applicationBlockedTags ) ) +
			" | Remove by Granted Tag: " + ApplicationTagText( ApplicationTagNames( draft.m_removeGameplayEffectsWithGrantedTags ) );
	}

	//-----------------------------------------------------------------------------------------------
	std::string ApplicationShape( GameplayEffectDefinition const& loaded )
	{
		return "Required (all): " + ApplicationTagText( ApplicationTagNames( loaded.m_applicationRequiredTags ) ) +
			" | Blocked (any): " + ApplicationTagText( ApplicationTagNames( loaded.m_applicationBlockedTags ) ) +
			" | Remove by Granted Tag: " + ApplicationTagText( ApplicationTagNames( loaded.m_removeGameplayEffectsWithGrantedTags ) );
	}

	//-----------------------------------------------------------------------------------------------
	DesignerEffectTagDraft const* SavedApplicationTag( std::vector< DesignerEffectTagDraft > const& tags,
		std::vector< DesignerEffectTagDraft > const* saved, int index )
	{
		if ( !saved || index < 0 || index >= static_cast< int >( tags.size() ) ) return nullptr;
		int const sourceIndex = tags [ index ].m_sourceIndex;
		return sourceIndex >= 0 && sourceIndex < static_cast< int >( saved->size() ) ? &(*saved) [ sourceIndex ] : nullptr;
	}

	//-----------------------------------------------------------------------------------------------
	bool ContainsApplicationTag( std::vector< DesignerEffectTagDraft > const& tags, std::string const& name, int except = -1 )
	{
		for ( int index = 0; index < static_cast< int >( tags.size() ); ++index )
		{
			if ( index != except && tags [ index ].m_name == name ) return true;
		}
		return false;
	}

	constexpr int STACK_LIMIT_FIELD = ( std::numeric_limits< int >::max )();

	struct StackLimitEdit
	{
		std::vector< char > m_buffer;
		std::string m_error;
		int m_acceptedValue = 1;
		bool m_rejected = false;
		unsigned int m_generation = 0;
	};

	//-----------------------------------------------------------------------------------------------
	bool ParseStackLimit( char const* text, int& value )
	{
		std::istringstream stream( text ? text : "" );
		stream.imbue( std::locale::classic() );
		int candidate = 0;
		bool const parsed = static_cast< bool >( stream >> candidate );
		stream >> std::ws;
		if ( !parsed || !stream.eof() || candidate < 1 ) return false;
		value = candidate;
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void SynchronizeStackLimit( StackLimitEdit& edit, int value )
	{
		std::string const text = std::to_string( value );
		edit.m_buffer.assign( ( std::max )( std::size_t( 64 ), text.size() + 1 ), '\0' );
		std::copy( text.begin(), text.end(), edit.m_buffer.begin() );
		edit.m_acceptedValue = value;
		edit.m_error.clear();
		edit.m_rejected = false;
		++edit.m_generation;
	}

	//-----------------------------------------------------------------------------------------------
	std::string StackingLabel( std::string const& value )
	{
		if ( value == "None" ) return "Independent";
		if ( value == "AggregateBySource" ) return "By Source";
		if ( value == "AggregateByTarget" ) return "By Target";
		if ( value == "NeverRefresh" ) return "Keep time";
		if ( value == "RefreshOnSuccessfulApplication" ) return "Refresh time";
		if ( value == "NeverReset" ) return "Keep progress";
		if ( value == "ResetOnSuccessfulApplication" ) return "Restart interval";
		if ( value == "ClearEntireStack" ) return "Remove all";
		if ( value == "RemoveSingleStackAndRefreshDuration" ) return "Remove one + refresh";
		if ( value == "RefreshDuration" ) return "Refresh time";
		return value;
	}

	//-----------------------------------------------------------------------------------------------
	char const* StackingTypeToken( GameplayEffectStackingType type )
	{
		switch ( type )
		{
		case GameplayEffectStackingType::None:              return "None";
		case GameplayEffectStackingType::AggregateBySource: return "AggregateBySource";
		case GameplayEffectStackingType::AggregateByTarget: return "AggregateByTarget";
		}
		return "Unknown";
	}

	//-----------------------------------------------------------------------------------------------
	char const* StackDurationRefreshToken( GameplayEffectStackingDurationPolicy policy )
	{
		switch ( policy )
		{
		case GameplayEffectStackingDurationPolicy::NeverRefresh:                   return "NeverRefresh";
		case GameplayEffectStackingDurationPolicy::RefreshOnSuccessfulApplication: return "RefreshOnSuccessfulApplication";
		}
		return "Unknown";
	}

	//-----------------------------------------------------------------------------------------------
	char const* StackPeriodResetToken( GameplayEffectStackingPeriodPolicy policy )
	{
		switch ( policy )
		{
		case GameplayEffectStackingPeriodPolicy::NeverReset:                   return "NeverReset";
		case GameplayEffectStackingPeriodPolicy::ResetOnSuccessfulApplication: return "ResetOnSuccessfulApplication";
		}
		return "Unknown";
	}

	//-----------------------------------------------------------------------------------------------
	char const* StackExpirationToken( GameplayEffectStackingExpirationPolicy policy )
	{
		switch ( policy )
		{
		case GameplayEffectStackingExpirationPolicy::ClearEntireStack:                    return "ClearEntireStack";
		case GameplayEffectStackingExpirationPolicy::RemoveSingleStackAndRefreshDuration: return "RemoveSingleStackAndRefreshDuration";
		case GameplayEffectStackingExpirationPolicy::RefreshDuration:                     return "RefreshDuration";
		}
		return "Unknown";
	}

	//-----------------------------------------------------------------------------------------------
	bool StackingMatches( DesignerEffectDraft const& first, DesignerEffectDraft const& second )
	{
		return first.m_stackingType == second.m_stackingType && first.m_stackLimitCount == second.m_stackLimitCount &&
			first.m_stackDurationRefreshPolicy == second.m_stackDurationRefreshPolicy && first.m_stackPeriodResetPolicy == second.m_stackPeriodResetPolicy &&
			first.m_stackExpirationPolicy == second.m_stackExpirationPolicy;
	}

	//-----------------------------------------------------------------------------------------------
	bool StackingMatches( DesignerEffectDraft const& draft, GameplayEffectDefinition const& loaded )
	{
		return draft.m_stackingType == StackingTypeToken( loaded.m_stackingType ) && draft.m_stackLimitCount == loaded.m_stackLimitCount &&
			draft.m_stackDurationRefreshPolicy == StackDurationRefreshToken( loaded.m_stackDurationRefreshPolicy ) &&
			draft.m_stackPeriodResetPolicy == StackPeriodResetToken( loaded.m_stackPeriodResetPolicy ) && draft.m_stackExpirationPolicy == StackExpirationToken( loaded.m_stackExpirationPolicy );
	}

	//-----------------------------------------------------------------------------------------------
	std::string StackingShape( DesignerEffectDraft const& draft )
	{
		return std::string( "Stacking: " ) + StackingLabel( draft.m_stackingType ) + " / max " + std::to_string( draft.m_stackLimitCount ) +
			" / " + StackingLabel( draft.m_stackDurationRefreshPolicy ) + " / " + StackingLabel( draft.m_stackPeriodResetPolicy ) +
			" / expire: " + StackingLabel( draft.m_stackExpirationPolicy );
	}

	//-----------------------------------------------------------------------------------------------
	std::string StackingShape( GameplayEffectDefinition const& loaded )
	{
		return std::string( "Stacking: " ) + StackingLabel( StackingTypeToken( loaded.m_stackingType ) ) + " / max " + std::to_string( loaded.m_stackLimitCount ) +
			" / " + StackingLabel( StackDurationRefreshToken( loaded.m_stackDurationRefreshPolicy ) ) + " / " + StackingLabel( StackPeriodResetToken( loaded.m_stackPeriodResetPolicy ) ) +
			" / expire: " + StackingLabel( StackExpirationToken( loaded.m_stackExpirationPolicy ) );
	}

	struct EffectReviewField
	{
		std::string m_label;
		int m_field = -1;
		float m_saved = 0.f;
		float m_draft = 0.f;
		float m_game = 0.f;
		bool m_gameAvailable = false;
		bool m_savedAvailable = true;

		//-----------------------------------------------------------------------------------------------
		bool IsChanged() const
		{
			return !m_savedAvailable || m_saved != m_draft || ( m_gameAvailable && ( m_game != m_saved || m_game != m_draft ) );
		}
	};

	struct NumberEdit
	{
		float m_acceptedValue = 0.f;
		std::vector< char > m_buffer;
		std::string m_label;
		std::string m_error;
		bool m_rejected = false;
		unsigned int m_generation = 0;
	};

	std::string NumberText( float value )
	{
		char buffer [ 64 ] = {};
		auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
		return result.ec == std::errc() ? std::string( buffer, result.ptr ) : std::string();
	}

	void SynchronizeNumber( NumberEdit& edit, float value )
	{
		std::string const text = NumberText( value );
		edit.m_buffer.assign( std::max< std::size_t >( 64, text.size() + 1 ), '\0' );
		std::copy( text.begin(), text.end(), edit.m_buffer.begin() );
		edit.m_acceptedValue = value;
		edit.m_error.clear();
		edit.m_rejected = false;
		++edit.m_generation;
	}

	//-----------------------------------------------------------------------------------------------
	int ResizeTextBuffer( ImGuiInputTextCallbackData* data )
	{
		if ( data->EventFlag == ImGuiInputTextFlags_CallbackResize )
		{
			auto& buffer = *static_cast< std::vector< char >* >( data->UserData );
			buffer.resize( static_cast< std::size_t >( data->BufSize ) );
			data->Buf = buffer.data();
		}
		return 0;
	}

	bool ParseFiniteNumber( char const* text, float& value )
	{
		std::istringstream stream( text ? text : "" );
		stream.imbue( std::locale::classic() );
		float candidate = 0.f;
		if ( !( stream >> candidate ) || !std::isfinite( candidate ) )
		{
			return false;
		}
		stream >> std::ws;
		if ( !stream.eof() )
		{
			return false;
		}
		value = candidate;
		return true;
	}

	bool ReferencesEffect( AbilityDraft const& ability, std::string const& effectId )
	{
		if ( ability.m_effect == effectId )
		{
			return true;
		}
		for ( OnHitDraft const& hit : ability.m_effects )
		{
			if ( hit.m_effectId == effectId )
			{
				return true;
			}
		}
		for ( auto const& mapping : ability.m_elementEffects )
		{
			if ( mapping.second == effectId )
			{
				return true;
			}
		}
		for ( AbilityActionDraft const& action : ability.m_actions )
		{
			if ( DesignerAbilityActions::ReferencesEffect( action, effectId ) )
			{
				return true;
			}
		}
		return false;
	}

	GameplayEffectDefinition const* FindLoadedEffect( std::string const& id )
	{
		for ( GameplayEffectDefinition const* effect : GameplayEffectDefinition::s_definitions )
		{
			if ( effect && effect->m_id == id )
			{
				return effect;
			}
		}
		return nullptr;
	}

	//-----------------------------------------------------------------------------------------------
	char const* EditModeName( DesignerEffectEditMode mode )
	{
		switch ( mode )
		{
			case DesignerEffectEditMode::InstantDamage: return "Instant damage";
			case DesignerEffectEditMode::PeriodicDamage: return "Periodic damage";
			case DesignerEffectEditMode::AttributeModifiers: return "Attribute modifiers";
			case DesignerEffectEditMode::DurationOnly: return "Duration";
			case DesignerEffectEditMode::ApplicationOnly: return "Application only";
			default: return "Read-only";
		}
	}

	char const* OperationName( GameplayModifierOperation operation )
	{
		switch ( operation )
		{
			case GameplayModifierOperation::Add: return "Add";
			case GameplayModifierOperation::Multiply: return "Multiply";
			case GameplayModifierOperation::Divide: return "Divide";
			case GameplayModifierOperation::Override: return "Override";
			default: return "Unknown";
		}
	}

	//-----------------------------------------------------------------------------------------------
	std::string EffectShape( DesignerEffectDraft const& draft )
	{
		std::string summary = draft.m_durationPolicy + ( draft.m_periodSeconds > 0.f ? " / periodic" : " / nonperiodic" );
		for ( DesignerEffectModifierDraft const& modifier : draft.m_modifiers )
		{
			summary += " | " + modifier.m_attributeName + " / " + modifier.m_operation;
		}
		return summary + " | " + MetadataShape( draft ) + " | " + StackingShape( draft ) + " | " + ApplicationShape( draft );
	}

	//-----------------------------------------------------------------------------------------------
	std::string EffectShape( GameplayEffectDefinition const& loaded )
	{
		std::string summary = std::string( loaded.GetDurationPolicyString() ) + ( loaded.m_periodSeconds > 0.f ? " / periodic" : " / nonperiodic" );
		for ( GameplayModifierDefinition const* modifier : loaded.m_modifiers )
		{
			summary += modifier ? " | " + modifier->m_attribute.GetName() + " / " + OperationName( modifier->m_operation ) : " | Missing modifier";
		}
		return summary + " | " + MetadataShape( loaded ) + " | " + StackingShape( loaded ) + " | " + ApplicationShape( loaded );
	}

	bool ReadableNumber( DesignerEffectDraft const& draft, char const* attribute, int modifierIndex = -1, bool optional = false )
	{
		if ( draft.IsEditable() )
		{
			return true;
		}
		tinyxml2::XMLDocument document;
		if ( document.Parse( draft.m_sourceXml.c_str() ) != tinyxml2::XML_SUCCESS || !document.RootElement() )
		{
			return false;
		}
		tinyxml2::XMLElement const* element = document.RootElement();
		if ( modifierIndex >= 0 )
		{
			element = element->FirstChildElement( "Modifier" );
			for ( int index = 0; element && index < modifierIndex; ++index )
			{
				element = element->NextSiblingElement( "Modifier" );
			}
		}
		if ( !element )
		{
			return false;
		}
		if ( !element->Attribute( attribute ) )
		{
			return optional;
		}
		float value = 0.f;
		std::istringstream stream( element->Attribute( attribute ) );
		stream.imbue( std::locale::classic() );
		if ( !( stream >> value ) || !std::isfinite( value ) )
		{
			return false;
		}
		stream >> std::ws;
		return stream.eof();
	}

	void ContinueToolbar( char const* label )
	{
		float const width = ImGui::CalcTextSize( label ).x + ImGui::GetStyle().FramePadding.x * 2.f;
		float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		if ( ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right )
		{
			ImGui::SameLine();
		}
	}

	void DrawHint( char const* hint )
	{
		if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) && ImGui::BeginTooltip() )
		{
			ImGui::PushTextWrapPos( ImGui::GetFontSize() * 36.f );
			ImGui::TextUnformatted( hint );
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}
	}
}

struct DesignerEffectPanel::State
{
	DesignerEffectDocument m_document;
	ImGuiTextFilter m_filter;
	std::string m_error;
	std::string m_status;
	std::vector< std::string > m_issues;
	std::vector< int > m_issueFields;
	std::map< int, NumberEdit > m_numberEdits;
	StackLimitEdit m_stackLimitEdit;
	bool m_stackLimitDifference = false;
	unsigned int m_numberGeneration = 0;
	std::vector< EffectReviewField > m_review;
	bool m_hasSession    = false;
	bool m_loadAttempted = false;
	bool m_confirmRequested = false;
	bool m_pendingReload = false;
	bool m_pendingNew = false;
	bool m_createdAsset = false;
	std::string m_pendingSelection;
	std::string m_requestedAssetId;
	std::vector< std::string > m_attributeNames;
	std::vector< std::string > m_tagNames;
	std::vector< std::string > m_effectCueNames;
	std::string m_tagChoiceError;
	std::vector< char > m_nameBuffer;
	EffectAction m_requestedAction = EffectAction::None;
	int m_requestedSelection = -1;
	int m_branch = 0;
	int m_modifier = 0;
	int m_focusField = -1;
	bool m_detailsFocusRequested = false;
	int m_changeCount = 0;
	bool m_shapeDrift = false;
	bool m_unreadableReview = false;
	std::string m_savedShape;
	std::string m_draftShape;
	std::string m_gameShape;

	//-----------------------------------------------------------------------------------------------
	bool HasSelection() const
	{
		return m_document.IsNewEffect() || m_document.GetSavedDraft() != nullptr;
	}

	//-----------------------------------------------------------------------------------------------
	bool HasRejectedNumbers() const
	{
		if ( m_stackLimitEdit.m_rejected ) return true;
		for ( auto const& entry : m_numberEdits )
		{
			if ( entry.second.m_rejected )
			{
				return true;
			}
		}
		return false;
	}

	bool HasDraftChanges() const
	{
		return m_document.HasChanges() || HasRejectedNumbers();
	}

	//-----------------------------------------------------------------------------------------------
	bool IsRejectedNumber( int field ) const
	{
		if ( field == STACK_LIMIT_FIELD ) return m_stackLimitEdit.m_rejected;
		auto const found = m_numberEdits.find( field );
		return found != m_numberEdits.end() && found->second.m_rejected;
	}

	//-----------------------------------------------------------------------------------------------
	void ClearNumberEdits()
	{
		m_numberEdits.clear();
		m_stackLimitEdit = StackLimitEdit();
		++m_numberGeneration;
	}

	//-----------------------------------------------------------------------------------------------
	std::string ValidateNumber( int field, float value ) const
	{
		DesignerEffectDraft const& draft = m_document.m_draft;
		if ( !std::isfinite( value ) )
		{
			return "Enter a complete finite number.";
		}
		if ( field == 0 )
		{
			if ( value <= 0.f )
			{
				return "Duration must be greater than zero.";
			}
			if ( draft.m_periodSeconds > 0.f && value < draft.m_periodSeconds )
			{
				return "Duration cannot be shorter than the tick period.";
			}
		}
		else if ( field == 1 )
		{
			if ( draft.m_durationPolicy == "Instant" )
			{
				return "Instant effects do not execute periodically.";
			}
			if ( value < DesignerEffectDocument::MINIMUM_TICK_PERIOD_SECONDS )
			{
				return "Interval must be at least 0.01 seconds.";
			}
			if ( draft.m_durationPolicy == "Duration" && value > draft.m_durationSeconds )
			{
				return "Interval cannot be longer than duration.";
			}
		}
		else if ( draft.IsDamage() )
		{
			if ( value < 0.f )
			{
				return "Damage must be at least zero.";
			}
		}
		else
		{
			int const index = field - 2;
			if ( index < 0 || index >= static_cast< int >( draft.m_modifiers.size() ) )
			{
				return "The selected modifier is unavailable.";
			}
			if ( draft.m_modifiers [ index ].m_operation == "Multiply" && value < 0.f )
			{
				return "Multiply magnitudes must be at least zero.";
			}
		}
		return {};
	}

	//-----------------------------------------------------------------------------------------------
	void RefreshIssues()
	{
		m_issues = m_document.Validate();
		m_issueFields.assign( m_issues.size(), -1 );
		for ( auto const& entry : m_numberEdits )
		{
			NumberEdit const& edit = entry.second;
			if ( edit.m_rejected )
			{
				m_issues.push_back( edit.m_label + ": " + edit.m_error );
				m_issueFields.push_back( entry.first );
			}
		}
		if ( m_stackLimitEdit.m_rejected )
		{
			m_issues.push_back( "Max stacks: " + m_stackLimitEdit.m_error );
			m_issueFields.push_back( STACK_LIMIT_FIELD );
		}
		if ( !m_error.empty() && std::find( m_issues.begin(), m_issues.end(), m_error ) == m_issues.end() )
		{
			m_issues.push_back( m_error );
			m_issueFields.push_back( -1 );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void ResetSelection()
	{
		ClearNumberEdits();
		m_nameBuffer.clear();
		m_branch = 0;
		m_detailsFocusRequested = true;
		m_modifier = 0;
		m_focusField = -1;
	}

	void Edited()
	{
		m_error.clear();
		m_status.clear();
		RefreshIssues();
	}

	//-----------------------------------------------------------------------------------------------
	void RefreshTagChoices()
	{
		if ( !g_engine )
		{
			m_tagChoiceError = "Tag choices are unavailable.";
			return;
		}
		if ( GatherEffectTagChoices( g_engine->m_config.m_abilitySystemConfig, m_tagNames, m_effectCueNames, m_tagChoiceError ) )
		{
			m_document.SetTagChoices( m_tagNames, m_effectCueNames );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void Reload()
	{
		m_loadAttempted = true;
		m_status.clear();
		std::string const directory = g_gameConfigBlackboard.GetValue( "gameplayEffectAssets", GameplayEffectAssetLibrary::DIRECTORY );
		if ( m_document.Load( directory, m_error ) )
		{
			m_attributeNames = GatherAttributeNames();
			m_document.SetAttributeNames( m_attributeNames );
			RefreshTagChoices();
			m_status = "Effect assets loaded.";
			ResetSelection();
		}
		RefreshIssues();
	}

	//-----------------------------------------------------------------------------------------------
	bool Save()
	{
		if ( HasRejectedNumbers() )
		{
			m_error = "Fix invalid numeric input before saving.";
			RefreshIssues();
			return false;
		}
		m_status.clear();
		bool const wasNew = m_document.IsNewEffect();
		if ( !m_document.Save( m_error ) )
		{
			RefreshIssues();
			return false;
		}
		ResetSelection();
		m_createdAsset = m_createdAsset || wasNew;
		m_status = m_document.m_draft.m_editMode == DesignerEffectEditMode::InstantDamage ? "XML saved. Apply updates damage only; restart for other changes." : "XML saved. Restart to load these values.";
		RefreshIssues();
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void Discard()
	{
		m_document.Discard();
		ResetSelection();
		m_error.clear();
		m_status = "Draft discarded.";
		RefreshIssues();
	}

	//-----------------------------------------------------------------------------------------------
	void StartNewEffect()
	{
		m_attributeNames = GatherAttributeNames();
		RefreshTagChoices();
		if ( m_document.CreateNew( m_attributeNames, m_error ) )
		{
			ResetSelection();
			m_status = "New effect draft.";
		}
	}

	//-----------------------------------------------------------------------------------------------
	void CompletePendingAction( bool discard = false )
	{
		if ( m_pendingNew || m_pendingReload )
		{
			if ( discard ) Discard();
			if ( m_pendingNew ) StartNewEffect();
			else Reload();
		}
		else if ( !m_pendingSelection.empty() )
		{
			int const index = m_document.FindAssetIndexById( m_pendingSelection );
			DesignerEffectDocument candidate = m_document;
			if ( discard ) candidate.Discard();
			if ( index < 0 || !candidate.Select( index ) )
			{
				m_error = "The requested effect asset is unavailable. Your draft is retained.";
			}
			else
			{
				m_document = std::move( candidate );
				m_error.clear();
				m_status.clear();
				ResetSelection();
			}
		}
		m_pendingNew = false;
		m_pendingReload = false;
		m_pendingSelection.clear();
		RefreshIssues();
	}

	//-----------------------------------------------------------------------------------------------
	void ProcessAssetRequest()
	{
		if ( m_requestedAssetId.empty() ) return;
		std::string const assetId = m_requestedAssetId;
		m_requestedAssetId.clear();
		if ( assetId == m_document.GetSelectedAssetId() ) return;
		if ( m_requestedAction != EffectAction::None || m_pendingNew || m_pendingReload || !m_pendingSelection.empty() || m_confirmRequested )
		{
			m_error = "Finish the pending effect action before opening another asset.";
			return;
		}
		int const index = m_document.FindAssetIndexById( assetId );
		if ( index < 0 )
		{
			m_error = "The requested effect asset is unavailable. Your draft is retained.";
			return;
		}
		m_requestedAction = EffectAction::Select;
		m_requestedSelection = index;
	}

	//-----------------------------------------------------------------------------------------------
	bool CanApply( AbilityTuningSession const& runtime ) const
	{
		DesignerEffectDraft const& draft = m_document.m_draft;
		if ( !m_hasSession || !HasSelection() || m_document.IsNewEffect() || HasRejectedNumbers() || draft.m_editMode != DesignerEffectEditMode::InstantDamage || !m_document.Validate().empty() )
		{
			return false;
		}
		GameplayEffectDefinition const* loaded = FindLoadedEffect( draft.m_id );
		DamageTuningStatus const live = runtime.InspectDamage( draft.m_id );
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		return loaded && saved && loaded->m_periodSeconds == 0.f && live.m_editable &&
			MetadataMatches( draft, *saved ) && MetadataMatches( draft, *loaded ) &&
			StackingMatches( draft, *saved ) && StackingMatches( draft, *loaded ) &&
			ApplicationMatches( draft, *saved ) && ApplicationMatches( draft, *loaded ) &&
			live.m_liveDamage != draft.GetDamage();
	}

	//-----------------------------------------------------------------------------------------------
	void ProcessAction( AbilityTuningSession& runtime )
	{
		EffectAction const action = m_requestedAction;
		m_requestedAction = EffectAction::None;
		if ( action != EffectAction::None && ( m_pendingNew || m_pendingReload || !m_pendingSelection.empty() || m_confirmRequested ) )
		{
			m_requestedSelection = -1;
			m_error = "Finish the pending effect action before opening another asset.";
			RefreshIssues();
			return;
		}
		if ( action == EffectAction::Apply )
		{
			m_error.clear();
			if ( !CanApply( runtime ) )
			{
				m_error = m_hasSession ? "This draft cannot be applied as live instant damage. Review Issues and Game values." : "No active session.";
			}
			else if ( runtime.ApplyDamage( m_document.m_draft.m_id, m_document.m_draft.GetDamage(), m_error ) )
			{
				m_status = "Applied shared damage. Save XML separately.";
			}
		}
		else if ( action == EffectAction::Save )
		{
			Save();
		}
		else if ( action == EffectAction::Discard )
		{
			Discard();
		}
		else if ( action == EffectAction::New || action == EffectAction::Reload || action == EffectAction::Select )
		{
			m_pendingNew = action == EffectAction::New;
			m_pendingReload = action == EffectAction::Reload;
			m_pendingSelection.clear();
			if ( action == EffectAction::Select && m_requestedSelection >= 0 && m_requestedSelection < static_cast< int >( m_document.m_effects.size() ) )
			{
				DesignerEffectDocument candidate = m_document;
				candidate.Discard();
				if ( candidate.Select( m_requestedSelection ) ) m_pendingSelection = candidate.GetSelectedAssetId();
			}
			if ( HasDraftChanges() )
			{
				m_confirmRequested = true;
			}
			else
			{
				CompletePendingAction();
			}
		}
		m_requestedSelection = -1;
		RefreshIssues();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawActions( AbilityTuningSession const& runtime )
	{
		if ( ImGui::Button( "New" ) )
		{
			m_requestedAction = EffectAction::New;
		}
		ContinueToolbar( "Save XML" );
		if ( m_document.m_draft.m_editMode == DesignerEffectEditMode::InstantDamage )
		{
			ImGui::BeginDisabled( !CanApply( runtime ) );
			if ( DesignerUI::PrimaryButton( "Apply to Game" ) )
			{
				m_requestedAction = EffectAction::Apply;
			}
			ImGui::EndDisabled();
			DrawHint( m_hasSession ? "Updates shared instant damage only. Other definition changes require Save XML and restart." : "No active session." );
			ContinueToolbar( "Save XML" );
		}
		ImGui::BeginDisabled( !HasSelection() || HasRejectedNumbers() || !m_document.m_draft.IsEditable() || !m_document.Validate().empty() || !m_document.HasChanges() );
		if ( ImGui::Button( "Save XML" ) )
		{
			m_requestedAction = EffectAction::Save;
		}
		ImGui::EndDisabled();
		DrawHint( m_document.IsNewEffect() ? "Creates a new XML asset. Restart to load it." : "Writes the draft to XML with a backup. Game values are unchanged." );
		ContinueToolbar( "Discard" );
		ImGui::BeginDisabled( !HasDraftChanges() );
		if ( ImGui::Button( "Discard" ) )
		{
			m_requestedAction = EffectAction::Discard;
		}
		ImGui::EndDisabled();
		ContinueToolbar( "Reload XML" );
		if ( ImGui::Button( "Reload XML" ) )
		{
			m_requestedAction = EffectAction::Reload;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawObjectPicker()
	{
		ImGui::SetNextItemWidth( ( std::min ) ( 340.f, ImGui::GetContentRegionAvail().x ) );
		char const* preview = m_document.IsNewEffect() ? m_document.GetNewAssetName().c_str() : HasSelection() ? m_document.m_draft.m_id.c_str() : "Choose effect...";
		if ( !ImGui::BeginCombo( "##EffectObject", preview, ImGuiComboFlags_HeightLarge ) )
		{
			return;
		}
		ImGui::SetNextItemWidth( -1.f );
		if ( ImGui::InputTextWithHint( "##EffectSearch", "Search effects...", m_filter.InputBuf, IM_ARRAYSIZE( m_filter.InputBuf ) ) )
		{
			m_filter.Build();
		}
		int visible = 0;
		for ( int index = 0; index < static_cast< int >( m_document.m_effects.size() ); ++index )
		{
			DesignerEffectDraft const& effect = m_document.m_effects [ index ];
			if ( !m_filter.PassFilter( effect.m_id.c_str() ) )
			{
				continue;
			}
			++visible;
			ImGui::PushID( index );
			std::string const label = effect.m_id + ( effect.IsEditable() ? "" : " (read-only)" );
			if ( ImGui::Selectable( label.c_str(), m_document.m_selected == index ) && m_document.m_selected != index )
			{
				m_requestedAction = EffectAction::Select;
				m_requestedSelection = index;
			}
			DrawHint( effect.IsEditable() ? EditModeName( effect.m_editMode ) : effect.m_readOnlyReason.c_str() );
			ImGui::PopID();
		}
		if ( visible == 0 )
		{
			ImGui::TextDisabled( "No matching effects." );
		}
		ImGui::EndCombo();
	}

	//-----------------------------------------------------------------------------------------------
	void FocusField( int field )
	{
		if ( field == STACK_LIMIT_FIELD )
		{
			m_focusField = field;
			m_branch = 7;
			m_detailsFocusRequested = true;
			return;
		}
		m_focusField = m_document.m_draft.IsEditable() ? field : -1;
		m_detailsFocusRequested = true;
		m_branch = m_document.m_draft.IsEditable() ? ( field < 2 ? 1 : 2 ) : 4;
		m_detailsFocusRequested = true;
		m_modifier = field < 2 ? 0 : field - 2;
	}

	void DrawBranch( char const* label, int branch )
	{
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
		if ( m_branch == branch )
		{
			flags |= ImGuiTreeNodeFlags_Selected;
		}
		ImGui::TreeNodeEx( label, flags );
		if ( ImGui::IsItemClicked() )
		{
			m_branch = branch;
			m_detailsFocusRequested = true;
			m_focusField = -1;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawStructure()
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an effect." );
			return;
		}
		DesignerEffectDraft const& draft = m_document.m_draft;
		ImGui::SetNextItemOpen( true, ImGuiCond_Once );
		ImGuiTreeNodeFlags const rootFlags = ImGuiTreeNodeFlags_SpanAvailWidth | ( m_branch == 0 ? ImGuiTreeNodeFlags_Selected : 0 );
		std::string const heading = m_document.IsNewEffect() ? m_document.GetNewAssetName() + "###NewEffect" : draft.m_id;
		bool const open = ImGui::TreeNodeEx( heading.c_str(), rootFlags );
		if ( ImGui::IsItemClicked() )
		{
			m_branch = 0;
			m_detailsFocusRequested = true;
		}
		if ( open )
		{
			DrawBranch( "Timing", 1 );
			DrawBranch( "Stacking", 7 );
			DrawBranch( "Application", 8 );
			DrawBranch( "Tags", 5 );
			DrawBranch( "Cue", 6 );
			ImGui::SetNextItemOpen( true, ImGuiCond_Once );
			if ( ImGui::TreeNodeEx( "Modifiers", ImGuiTreeNodeFlags_SpanAvailWidth ) )
			{
				for ( int index = 0; index < static_cast< int >( draft.m_modifiers.size() ); ++index )
				{
					ImGui::PushID( index );
					DesignerEffectModifierDraft const& modifier = draft.m_modifiers [ index ];
					std::string const label = modifier.m_attributeName + " / " + modifier.m_operation;
					ImGuiTreeNodeFlags const flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ( m_branch == 2 && m_modifier == index ? ImGuiTreeNodeFlags_Selected : 0 );
					ImGui::TreeNodeEx( label.c_str(), flags );
					if ( ImGui::IsItemClicked() )
					{
						m_branch = 2;
						m_detailsFocusRequested = true;
						m_modifier = index;
						if ( m_document.CanEditStructure() )
						{
							m_focusField = index + 2;
						}
					}
					ImGui::PopID();
				}
				ImGui::TreePop();
			}
			if ( !m_document.IsNewEffect() )
			{
				DrawBranch( "Ability references", 3 );
				DrawBranch( "Fixed settings", 4 );
			}
			ImGui::TreePop();
		}
	}

	void DrawReferences( AbilityEditorDocument const& abilities )
	{
		DesignerUI::SectionTitle( "Ability references" );
		int count = 0;
		for ( AbilityDraft const& ability : abilities.m_abilities )
		{
			if ( ReferencesEffect( ability, m_document.m_draft.m_id ) )
			{
				ImGui::PushID( ability.m_tag.c_str() );
				if ( ImGui::Selectable( ability.m_tag.c_str(), m_branch == 3 ) )
				{
					m_branch = 3;
					m_detailsFocusRequested = true;
				}
				ImGui::PopID();
				++count;
			}
		}
		if ( count == 0 )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No references in the loaded ability XML." );
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "References use the ability XML snapshot. Reload Abilities to refresh." );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawComposition( AbilityEditorDocument const& abilities )
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an effect to inspect its composition." );
			return;
		}
		DesignerEffectDraft const& draft = m_document.m_draft;
		DesignerUI::SectionTitle( draft.m_id.c_str() );
		DesignerUI::Text( DesignerUI::Tone::Accent, EditModeName( draft.m_editMode ) );
		ImGui::Text( "Policy: %s", draft.m_durationPolicy.c_str() );
		ImGui::Spacing();
		if ( ImGui::Selectable( "Timing", m_branch == 1 ) )
		{
			m_branch = 1;
			m_detailsFocusRequested = true;
		}
		if ( draft.m_durationPolicy == "Duration" )
		{
			ImGui::Text( "Duration: %.3f s", draft.m_durationSeconds );
		}
		if ( !m_document.IsNewEffect() || draft.m_periodSeconds > 0.f )
		{
			ImGui::Text( "Period: %.3f s", draft.m_periodSeconds );
		}
		if ( ImGui::Selectable( "Stacking", m_branch == 7 ) )
		{
			m_branch = 7;
			m_detailsFocusRequested = true;
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, StackingShape( draft ).c_str() );
		if ( ImGui::Selectable( "Application", m_branch == 8 ) )
		{
			m_branch = 8;
			m_detailsFocusRequested = true;
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, ApplicationShape( draft ).c_str() );
		ImGui::Separator();
		DesignerUI::SectionTitle( "Modifiers" );
		for ( int index = 0; index < static_cast< int >( draft.m_modifiers.size() ); ++index )
		{
			DesignerEffectModifierDraft const& modifier = draft.m_modifiers [ index ];
			ImGui::PushID( index );
			std::string const label = modifier.m_attributeName + " / " + modifier.m_operation;
			if ( ImGui::Selectable( label.c_str(), m_branch == 2 && m_modifier == index ) )
			{
				m_branch = 2;
				m_detailsFocusRequested = true;
				m_modifier = index;
			}
			ImGui::Text( "Magnitude: %.3f", modifier.m_magnitude );
			ImGui::PopID();
		}
		if ( draft.m_modifiers.empty() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No attribute modifiers." );
		}
		if ( !m_document.IsNewEffect() )
		{
			ImGui::Separator();
			DrawReferences( abilities );
		}
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawNumber( char const* label, char const* id, float& value, float saved, int field, char const* hint, bool compact = false, bool resetAvailable = true )
	{
		NumberEdit& edit = m_numberEdits [ field ];
		edit.m_label = label;
		if ( edit.m_buffer.empty() || ( !edit.m_rejected && edit.m_acceptedValue != value ) )
		{
			SynchronizeNumber( edit, value );
		}
		ImGui::PushID( static_cast< int >( m_numberGeneration ) );
		ImGui::PushID( field );
		ImGui::PushID( static_cast< int >( edit.m_generation ) );
		bool const hasSaved = !m_document.IsNewEffect() && resetAvailable;
		if ( !compact )
		{
			ImGui::TextUnformatted( label );
		}
		if ( !compact && hasSaved && ( value != saved || edit.m_rejected ) )
		{
			ImGui::SameLine();
			DesignerUI::Text( edit.m_rejected ? DesignerUI::Tone::Error : DesignerUI::Tone::Warning, edit.m_rejected ? "Invalid" : "Modified" );
		}
		ImGuiStyle const& style = ImGui::GetStyle();
		float const resetButtonWidth = hasSaved ? ImGui::CalcTextSize( "Reset" ).x + style.FramePadding.x * 2.f + style.ItemSpacing.x : 0.f;
		float const availableWidth = ( std::max ) ( 1.f, ImGui::GetContentRegionAvail().x - resetButtonWidth );
		ImGui::SetNextItemWidth( compact ? availableWidth : ( std::min ) ( 260.f, availableWidth ) );
		if ( m_focusField == field )
		{
			ImGui::SetKeyboardFocusHere();
			ImGui::SetScrollHereY( 0.35f );
			m_focusField = -1;
		}
		ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
		bool const textChanged = ImGui::InputText( id, edit.m_buffer.data(), edit.m_buffer.size(), ImGuiInputTextFlags_CallbackResize, ResizeTextBuffer, &edit.m_buffer );
		ImGui::PopItemFlag();
		DrawHint( hint );
		bool accepted = false;
		bool refreshed = textChanged;
		if ( textChanged || edit.m_rejected )
		{
			float candidate = 0.f;
			std::string const previousError = edit.m_error;
			bool const wasRejected = edit.m_rejected;
			if ( !ParseFiniteNumber( edit.m_buffer.data(), candidate ) )
			{
				edit.m_error = "Enter a complete finite number.";
			}
			else
			{
				edit.m_error = ValidateNumber( field, candidate );
			}
			edit.m_rejected = !edit.m_error.empty();
			if ( !edit.m_rejected )
			{
				value = candidate;
				edit.m_acceptedValue = candidate;
				accepted = true;
			}
			refreshed = refreshed || wasRejected != edit.m_rejected || previousError != edit.m_error;
		}
		if ( hasSaved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( value == saved && !edit.m_rejected );
			if ( ImGui::SmallButton( "Reset" ) )
			{
				SynchronizeNumber( edit, saved );
				edit.m_error = ValidateNumber( field, saved );
				edit.m_rejected = !edit.m_error.empty();
				if ( !edit.m_rejected )
				{
					value = saved;
					accepted = true;
				}
				refreshed = true;
			}
			ImGui::EndDisabled();
		}
		if ( edit.m_rejected )
		{
			if ( compact )
			{
				DesignerUI::Text( DesignerUI::Tone::Error, "Invalid" );
				DrawHint( edit.m_error.c_str() );
			}
			else
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, edit.m_error.c_str() );
			}
		}
		if ( refreshed )
		{
			Edited();
		}
		if ( !compact )
		{
			ImGui::Spacing();
		}
		ImGui::PopID();
		ImGui::PopID();
		ImGui::PopID();
		return accepted;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawFixedSettings()
	{
		tinyxml2::XMLDocument xml;
		if ( xml.Parse( m_document.m_draft.m_sourceXml.c_str() ) != tinyxml2::XML_SUCCESS || !xml.RootElement() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Source XML unavailable." );
			return;
		}
		tinyxml2::XMLElement const* row = xml.RootElement();
		DesignerUI::SectionTitle( "Fixed settings" );
		for ( tinyxml2::XMLAttribute const* attribute = row->FirstAttribute(); attribute; attribute = attribute->Next() )
		{
			std::string const name = attribute->Name();
			DesignerEffectDraft const& draft = m_document.m_draft;
			bool const editablePolicy = m_document.CanEditStructure() && ( name == "durationPolicy" || name == "durationSeconds" || name == "periodSeconds" );
			bool const editableMetadata = m_document.CanEditMetadata() && ( name == "grantedTag" || name == "gameplayCueTag" );
			bool const editableStacking = m_document.CanEditStacking() && ( name == "stackingType" || name == "stackLimitCount" ||
				name == "stackDurationRefreshPolicy" || name == "stackPeriodResetPolicy" || name == "stackExpirationPolicy" );
			if ( editableStacking || editableMetadata || editablePolicy || ( draft.IsEditable() && draft.m_durationPolicy == "Duration" && name == "durationSeconds" ) ||
				 ( draft.m_editMode == DesignerEffectEditMode::PeriodicDamage && name == "periodSeconds" ) )
			{
				continue;
			}
			std::string const setting = std::string( attribute->Name() ) + ": " + attribute->Value();
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, setting.c_str() );
		}
		for ( tinyxml2::XMLElement const* child = row->FirstChildElement(); child; child = child->NextSiblingElement() )
		{
			std::string const name = child->Name();
			bool const editableApplication = m_document.CanEditApplication() && ( name == "ApplicationRequiredTags" ||
				name == "ApplicationBlockedTags" || name == "RemoveGameplayEffectsWithGrantedTags" );
			if ( editableApplication || ( m_document.m_draft.IsEditable() && name == "Modifier" ) ||
				 ( m_document.CanEditMetadata() && name == "EffectTags" ) )
			{
				continue;
			}
			tinyxml2::XMLPrinter printer;
			child->Accept( &printer );
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, printer.CStr() );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void RemoveModifier( int index )
	{
		int const count = static_cast< int >( m_document.m_draft.m_modifiers.size() );
		if ( !m_document.CanEditStructure() || index < 0 || index >= count || ( !m_document.IsNewEffect() && count <= 1 ) )
		{
			return;
		}
		m_document.m_draft.m_modifiers.erase( m_document.m_draft.m_modifiers.begin() + index );
		std::map< int, NumberEdit > remaining;
		for ( auto& entry : m_numberEdits )
		{
			if ( entry.first != index + 2 )
			{
				int const field = entry.first > index + 2 ? entry.first - 1 : entry.first;
				remaining.emplace( field, std::move( entry.second ) );
			}
		}
		m_numberEdits = std::move( remaining );
		++m_numberGeneration;
		if ( m_modifier > index )
		{
			--m_modifier;
		}
		m_modifier = ( std::max )( 0, ( std::min )( m_modifier, static_cast< int >( m_document.m_draft.m_modifiers.size() ) - 1 ) );
		m_focusField = -1;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetPolicy()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved || !m_document.CanEditStructure() )
		{
			return;
		}
		m_document.m_draft.m_durationPolicy = saved->m_durationPolicy;
		m_document.m_draft.m_durationSeconds = saved->m_durationSeconds;
		m_document.m_draft.m_periodSeconds = saved->m_periodSeconds;
		m_numberEdits.erase( 0 );
		m_numberEdits.erase( 1 );
		RefreshStackLimitAvailability();
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void SetPolicy( std::string const& policy )
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		if ( !m_document.CanEditStructure() || draft.m_durationPolicy == policy ||
			 ( policy != "Instant" && policy != "Duration" && policy != "Infinite" ) ) return;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		draft.m_durationPolicy = policy;
		draft.m_durationSeconds = policy == "Duration" ? ( saved && saved->m_durationPolicy == "Duration" ? saved->m_durationSeconds : 1.f ) : 0.f;
		m_numberEdits.erase( 0 );
		if ( policy == "Instant" )
		{
			draft.m_periodSeconds = 0.f;
			m_numberEdits.erase( 1 );
		}
		else
		{
			auto const intervalEdit = m_numberEdits.find( 1 );
			if ( intervalEdit != m_numberEdits.end() ) intervalEdit->second.m_rejected = true;
		}
		RefreshStackLimitAvailability();
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void SetPeriodic( bool enabled )
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		if ( !m_document.CanEditStructure() || draft.m_durationPolicy == "Instant" || ( draft.m_periodSeconds > 0.f ) == enabled ) return;
		float interval = 0.5f;
		if ( draft.m_durationPolicy == "Duration" )
		{
			interval = ( std::max )( DesignerEffectDocument::MINIMUM_TICK_PERIOD_SECONDS, ( std::min )( interval, draft.m_durationSeconds ) );
		}
		draft.m_periodSeconds = enabled ? interval : 0.f;
		m_numberEdits.erase( 1 );
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	bool CanResetPeriod() const
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved || !saved->IsEditable() ) return false;
		if ( saved->m_periodSeconds == 0.f ) return true;
		DesignerEffectDraft const& draft = m_document.m_draft;
		return draft.m_durationPolicy == "Infinite" ||
			( draft.m_durationPolicy == "Duration" && saved->m_periodSeconds <= draft.m_durationSeconds );
	}

	//-----------------------------------------------------------------------------------------------
	void ResetPeriod()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !CanResetPeriod() || ( !m_document.CanEditStructure() && saved->m_editMode != DesignerEffectEditMode::PeriodicDamage ) ) return;
		m_document.m_draft.m_periodSeconds = saved->m_periodSeconds;
		m_numberEdits.erase( 1 );
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawPeriod()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		bool periodic = draft.m_periodSeconds > 0.f;
		ImGui::PushID( "PeriodicTiming" );
		ImGui::BeginDisabled( !m_document.CanEditStructure() || draft.m_durationPolicy == "Instant" );
		if ( ImGui::Checkbox( "Periodic", &periodic ) ) SetPeriodic( periodic );
		ImGui::EndDisabled();
		DrawHint( "First execution follows one interval. Each tick changes base values; completed ticks remain after removal. Health increases use the existing attribute rules." );
		if ( saved && m_document.CanEditStructure() )
		{
			ImGui::SameLine();
			bool const savedPeriodic = saved->m_periodSeconds > 0.f;
			ImGui::BeginDisabled( !CanResetPeriod() || periodic == savedPeriodic );
			if ( ImGui::SmallButton( "Reset" ) ) ResetPeriod();
			ImGui::EndDisabled();
		}
		if ( draft.m_periodSeconds > 0.f )
		{
			bool const resetAvailable = saved && saved->m_periodSeconds > 0.f && CanResetPeriod();
			DrawNumber( "Interval (s)", "##Interval", draft.m_periodSeconds, saved ? saved->m_periodSeconds : 0.f, 1,
				"First execution occurs after this interval.", false, resetAvailable );
		}
		ImGui::PopID();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetModifier( int index )
	{
		DesignerEffectModifierDraft const* saved = m_document.GetSavedModifier( index );
		if ( !saved || !m_document.CanEditStructure() )
		{
			return;
		}
		m_document.m_draft.m_modifiers [ index ] = *saved;
		m_numberEdits.erase( index + 2 );
		++m_numberGeneration;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetModifiers()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved || !m_document.CanEditStructure() )
		{
			return;
		}
		m_document.m_draft.m_modifiers = saved->m_modifiers;
		for ( auto edit = m_numberEdits.begin(); edit != m_numberEdits.end(); )
		{
			if ( edit->first >= 2 )
			{
				edit = m_numberEdits.erase( edit );
			}
			else
			{
				++edit;
			}
		}
		++m_numberGeneration;
		m_modifier = 0;
		m_focusField = -1;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawPolicy()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		ImGui::TextUnformatted( "Policy" );
		float const resetWidth = saved ? ImGui::CalcTextSize( "Reset" ).x + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetStyle().ItemSpacing.x : 0.f;
		ImGui::SetNextItemWidth( ( std::max )( 1.f, ( std::min )( 220.f, ImGui::GetContentRegionAvail().x - resetWidth ) ) );
		if ( ImGui::BeginCombo( "##EffectPolicy", draft.m_durationPolicy.c_str() ) )
		{
			char const* const policies[] = { "Instant", "Duration", "Infinite" };
			for ( char const* policy : policies )
			{
				if ( ImGui::Selectable( policy, draft.m_durationPolicy == policy ) && draft.m_durationPolicy != policy )
				{
					SetPolicy( policy );
				}
			}
			ImGui::EndCombo();
		}
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( draft.m_durationPolicy == saved->m_durationPolicy && draft.m_durationSeconds == saved->m_durationSeconds &&
				draft.m_periodSeconds == saved->m_periodSeconds && !IsRejectedNumber( 0 ) && !IsRejectedNumber( 1 ) );
			if ( ImGui::SmallButton( "Reset" ) )
			{
				ResetPolicy();
			}
			ImGui::EndDisabled();
		}
		if ( draft.m_durationPolicy == "Duration" )
		{
			bool const hasSavedDuration = saved && saved->m_durationPolicy == "Duration";
			DrawNumber( "Duration (s)", "##Duration", draft.m_durationSeconds, hasSavedDuration ? saved->m_durationSeconds : 0.f, 0, "", false, hasSavedDuration );
		}
		DrawPeriod();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawModifiers()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		DesignerUI::Text( DesignerUI::Tone::Muted, "Modifiers" );
		if ( saved )
		{
			ImGui::SameLine();
			bool hasModifierErrors = false;
			for ( auto edit = m_numberEdits.lower_bound( 2 ); edit != m_numberEdits.end(); ++edit )
			{
				hasModifierErrors = hasModifierErrors || edit->second.m_rejected;
			}
			ImGui::BeginDisabled( draft.m_modifiers == saved->m_modifiers && !hasModifierErrors );
			if ( ImGui::SmallButton( "Reset##Modifiers" ) )
			{
				ResetModifiers();
			}
			ImGui::EndDisabled();
		}
		ImGui::Separator();
		int removeIndex = -1;
		if ( ImGui::BeginTable( "EffectModifiers", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp ) )
		{
			float const actionWidth = ImGui::CalcTextSize( saved ? "ResetRemove" : "Remove" ).x + ImGui::GetStyle().FramePadding.x * ( saved ? 4.f : 2.f ) + ImGui::GetStyle().ItemSpacing.x;
			ImGui::TableSetupColumn( "Attribute", ImGuiTableColumnFlags_WidthStretch, 1.5f );
			ImGui::TableSetupColumn( "Operation", ImGuiTableColumnFlags_WidthStretch, 1.f );
			ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch, 1.f );
			ImGui::TableSetupColumn( "##Actions", ImGuiTableColumnFlags_WidthFixed, actionWidth );
			ImGui::TableHeadersRow();
			for ( int index = 0; index < static_cast< int >( draft.m_modifiers.size() ); ++index )
			{
				DesignerEffectModifierDraft& modifier = draft.m_modifiers [ index ];
				DesignerEffectModifierDraft const* original = m_document.GetSavedModifier( index );
				ImGui::PushID( index );
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth( -1.f );
				if ( ImGui::BeginCombo( "##Attribute", modifier.m_attributeName.empty() ? "Choose..." : modifier.m_attributeName.c_str() ) )
				{
					if ( original && std::find( m_attributeNames.begin(), m_attributeNames.end(), original->m_attributeName ) == m_attributeNames.end() )
					{
						if ( ImGui::Selectable( original->m_attributeName.c_str(), modifier.m_attributeName == original->m_attributeName ) )
						{
							modifier.m_attributeName = original->m_attributeName;
							Edited();
						}
					}
					for ( std::string const& attribute : m_attributeNames )
					{
						if ( ImGui::Selectable( attribute.c_str(), modifier.m_attributeName == attribute ) && modifier.m_attributeName != attribute )
						{
							modifier.m_attributeName = attribute;
							Edited();
						}
					}
					ImGui::EndCombo();
				}
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth( -1.f );
				if ( ImGui::BeginCombo( "##Operation", modifier.m_operation.c_str() ) )
				{
					char const* const operations[] = { "Add", "Multiply" };
					for ( char const* operation : operations )
					{
						if ( ImGui::Selectable( operation, modifier.m_operation == operation ) && modifier.m_operation != operation )
						{
							modifier.m_operation = operation;
							auto const edit = m_numberEdits.find( index + 2 );
							if ( edit != m_numberEdits.end() )
							{
								edit->second.m_rejected = true;
							}
							Edited();
						}
					}
					ImGui::EndCombo();
				}
				ImGui::TableNextColumn();
				DrawNumber( modifier.m_attributeName.c_str(), "##Value", modifier.m_magnitude, 0.f, index + 2, "", true, false );
				ImGui::TableNextColumn();
				if ( original )
				{
					ImGui::BeginDisabled( modifier == *original && !IsRejectedNumber( index + 2 ) );
					if ( ImGui::SmallButton( "Reset" ) )
					{
						ResetModifier( index );
					}
					ImGui::EndDisabled();
					ImGui::SameLine();
				}
				ImGui::BeginDisabled( saved && draft.m_modifiers.size() <= 1 );
				if ( ImGui::SmallButton( "Remove" ) )
				{
					removeIndex = index;
				}
				ImGui::EndDisabled();
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if ( removeIndex >= 0 )
		{
			RemoveModifier( removeIndex );
		}
		ImGui::BeginDisabled( m_attributeNames.empty() );
		if ( ImGui::Button( "Add modifier" ) )
		{
			DesignerEffectModifierDraft modifier;
			modifier.m_attributeName = m_attributeNames.front();
			modifier.m_operation = "Add";
			draft.m_modifiers.push_back( std::move( modifier ) );
			Edited();
		}
		ImGui::EndDisabled();
		if ( m_attributeNames.empty() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No configured attributes." );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void RemoveEffectTag( int index )
	{
		auto& tags = m_document.m_draft.m_effectTags;
		if ( !m_document.CanEditMetadata() || index < 0 || index >= static_cast< int >( tags.size() ) ) return;
		tags.erase( tags.begin() + index );
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetEffectTag( int index )
	{
		DesignerEffectTagDraft const* saved = m_document.GetSavedEffectTag( index );
		if ( !m_document.CanEditMetadata() || !saved ) return;
		m_document.m_draft.m_effectTags [ index ] = *saved;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetEffectTags()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !m_document.CanEditMetadata() || !saved ) return;
		m_document.m_draft.m_effectTags = saved->m_effectTags;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetGrantedTag()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !m_document.CanEditMetadata() || !saved ) return;
		m_document.m_draft.m_grantedTag = saved->m_grantedTag;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetGameplayCueTag()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !m_document.CanEditMetadata() || !saved ) return;
		m_document.m_draft.m_gameplayCueTag = saved->m_gameplayCueTag;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	bool HasEffectTagName( std::string const& name, int except = -1 ) const
	{
		auto const& tags = m_document.m_draft.m_effectTags;
		for ( int index = 0; index < static_cast< int >( tags.size() ); ++index )
		{
			if ( index != except && tags [ index ].m_name == name ) return true;
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawMetadataChoice( char const* label, char const* id, std::string& value, std::string const* saved,
		std::vector< std::string > const& choices )
	{
		ImGui::PushID( id );
		ImGui::TextUnformatted( label );
		bool const instant = m_document.m_draft.m_durationPolicy == "Instant";
		float const resetWidth = saved ? ImGui::CalcTextSize( "Reset" ).x + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetStyle().ItemSpacing.x : 0.f;
		ImGui::SetNextItemWidth( ( std::max )( 1.f, ImGui::GetContentRegionAvail().x - resetWidth ) );
		ImGui::BeginDisabled( instant && value.empty() );
		if ( ImGui::BeginCombo( "##Value", value.empty() ? "None" : value.c_str() ) )
		{
			if ( ImGui::Selectable( "None", value.empty() ) && !value.empty() )
			{
				value.clear();
				Edited();
			}
			if ( !instant )
			{
				for ( std::string const& choice : choices )
				{
					if ( ImGui::Selectable( choice.c_str(), value == choice ) && value != choice )
					{
						value = choice;
						Edited();
					}
				}
			}
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
		bool reset = false;
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( value == *saved );
			reset = ImGui::SmallButton( "Reset" );
			ImGui::EndDisabled();
		}
		ImGui::PopID();
		return reset;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawTags()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		ImGui::PushID( "EffectTags" );
		ImGui::BeginDisabled( !m_document.CanEditMetadata() );
		DesignerUI::Text( DesignerUI::Tone::Muted, "Effect Tags" );
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( draft.m_effectTags == saved->m_effectTags );
			if ( ImGui::SmallButton( "Reset" ) ) ResetEffectTags();
			ImGui::EndDisabled();
		}
		int remove = -1;
		for ( int index = 0; index < static_cast< int >( draft.m_effectTags.size() ); ++index )
		{
			DesignerEffectTagDraft& tag = draft.m_effectTags [ index ];
			DesignerEffectTagDraft const* original = m_document.GetSavedEffectTag( index );
			ImGui::PushID( index );
			float const actions = ImGui::CalcTextSize( original ? "ResetRemove" : "Remove" ).x + ImGui::GetStyle().FramePadding.x * ( original ? 4.f : 2.f ) + ImGui::GetStyle().ItemSpacing.x * 2.f;
			ImGui::SetNextItemWidth( ( std::max )( 1.f, ImGui::GetContentRegionAvail().x - actions ) );
			if ( ImGui::BeginCombo( "##Tag", tag.m_name.empty() ? "Choose..." : tag.m_name.c_str() ) )
			{
				for ( std::string const& name : m_tagNames )
				{
					if ( !HasEffectTagName( name, index ) && ImGui::Selectable( name.c_str(), tag.m_name == name ) && tag.m_name != name )
					{
						tag.m_name = name;
						Edited();
					}
				}
				ImGui::EndCombo();
			}
			if ( original )
			{
				ImGui::SameLine();
				ImGui::BeginDisabled( tag == *original );
				if ( ImGui::SmallButton( "Reset" ) ) ResetEffectTag( index );
				ImGui::EndDisabled();
			}
			ImGui::SameLine();
			if ( ImGui::SmallButton( "Remove" ) ) remove = index;
			ImGui::PopID();
		}
		if ( remove >= 0 ) RemoveEffectTag( remove );
		ImGui::SetNextItemWidth( ( std::min )( 220.f, ImGui::GetContentRegionAvail().x ) );
		if ( ImGui::BeginCombo( "##AddTag", "Add tag" ) )
		{
			for ( std::string const& name : m_tagNames )
			{
				if ( !HasEffectTagName( name ) && ImGui::Selectable( name.c_str() ) )
				{
					draft.m_effectTags.push_back( { name, -1 } );
					Edited();
				}
			}
			ImGui::EndCombo();
		}
		ImGui::Separator();
		if ( DrawMetadataChoice( "Granted Tag", "GrantedTag", draft.m_grantedTag, saved ? &saved->m_grantedTag : nullptr, m_tagNames ) ) ResetGrantedTag();
		if ( draft.m_durationPolicy == "Instant" ) DesignerUI::Text( DesignerUI::Tone::Muted, "Granted Tag requires Duration or Infinite." );
		ImGui::EndDisabled();
		ImGui::PopID();
		if ( !m_tagChoiceError.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_tagChoiceError.c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawCue()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		ImGui::BeginDisabled( !m_document.CanEditMetadata() );
		if ( DrawMetadataChoice( "Gameplay Cue", "GameplayCueTag", draft.m_gameplayCueTag, saved ? &saved->m_gameplayCueTag : nullptr, m_effectCueNames ) ) ResetGameplayCueTag();
		DrawHint( "Character effects only. Weapon cues appear when a right-hand weapon is equipped." );
		if ( draft.m_durationPolicy == "Instant" ) DesignerUI::Text( DesignerUI::Tone::Muted, "Gameplay Cue requires Duration or Infinite." );
		ImGui::EndDisabled();
	}

	//-----------------------------------------------------------------------------------------------
	void RemoveApplicationTag( std::vector< DesignerEffectTagDraft >& tags, int index )
	{
		if ( !m_document.CanEditApplication() || index < 0 || index >= static_cast< int >( tags.size() ) ) return;
		tags.erase( tags.begin() + index );
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetApplicationTag( std::vector< DesignerEffectTagDraft >& tags, std::vector< DesignerEffectTagDraft > const* saved, int index )
	{
		DesignerEffectTagDraft const* original = SavedApplicationTag( tags, saved, index );
		if ( !m_document.CanEditApplication() || !original ) return;
		tags [ index ] = *original;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetApplicationTags( std::vector< DesignerEffectTagDraft >& tags, std::vector< DesignerEffectTagDraft > const* saved )
	{
		if ( !m_document.CanEditApplication() || !saved ) return;
		tags = *saved;
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawApplicationTagList( char const* label, char const* id, std::vector< DesignerEffectTagDraft >& tags,
		std::vector< DesignerEffectTagDraft > const* saved, char const* hint )
	{
		ImGui::PushID( id );
		DesignerUI::Text( DesignerUI::Tone::Muted, label );
		DrawHint( hint );
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( tags == *saved );
			if ( ImGui::SmallButton( "Reset" ) ) ResetApplicationTags( tags, saved );
			ImGui::EndDisabled();
		}
		int removeIndex = -1;
		for ( int index = 0; index < static_cast< int >( tags.size() ); ++index )
		{
			DesignerEffectTagDraft& tag = tags [ index ];
			DesignerEffectTagDraft const* original = SavedApplicationTag( tags, saved, index );
			ImGui::PushID( index );
			float const actions = ImGui::CalcTextSize( original ? "ResetRemove" : "Remove" ).x +
				ImGui::GetStyle().FramePadding.x * ( original ? 4.f : 2.f ) + ImGui::GetStyle().ItemSpacing.x * 2.f;
			ImGui::SetNextItemWidth( ( std::max )( 1.f, ImGui::GetContentRegionAvail().x - actions ) );
			if ( ImGui::BeginCombo( "##Tag", tag.m_name.empty() ? "Choose..." : tag.m_name.c_str() ) )
			{
				for ( std::string const& name : m_tagNames )
				{
					if ( !ContainsApplicationTag( tags, name, index ) && ImGui::Selectable( name.c_str(), tag.m_name == name ) && tag.m_name != name )
					{
						tag.m_name = name;
						Edited();
					}
				}
				ImGui::EndCombo();
			}
			if ( original )
			{
				ImGui::SameLine();
				ImGui::BeginDisabled( tag == *original );
				if ( ImGui::SmallButton( "Reset" ) ) ResetApplicationTag( tags, saved, index );
				ImGui::EndDisabled();
			}
			ImGui::SameLine();
			if ( ImGui::SmallButton( "Remove" ) ) removeIndex = index;
			ImGui::PopID();
		}
		if ( removeIndex >= 0 ) RemoveApplicationTag( tags, removeIndex );
		ImGui::SetNextItemWidth( ( std::min )( 220.f, ImGui::GetContentRegionAvail().x ) );
		if ( ImGui::BeginCombo( "##AddTag", "Add tag" ) )
		{
			for ( std::string const& name : m_tagNames )
			{
				if ( !ContainsApplicationTag( tags, name ) && ImGui::Selectable( name.c_str() ) )
				{
					tags.push_back( { name, -1 } );
					Edited();
				}
			}
			ImGui::EndCombo();
		}
		ImGui::PopID();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawApplication()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		ImGui::PushID( "Application" );
		ImGui::BeginDisabled( !m_document.CanEditApplication() );
		DrawApplicationTagList( "Required Tags", "Required", draft.m_applicationRequiredTags, saved ? &saved->m_applicationRequiredTags : nullptr,
			"The target must have all these tags when this effect is applied." );
		ImGui::Spacing();
		DrawApplicationTagList( "Blocked Tags", "Blocked", draft.m_applicationBlockedTags, saved ? &saved->m_applicationBlockedTags : nullptr,
			"Any matching target tag prevents this effect from being applied." );
		ImGui::Spacing();
		DrawApplicationTagList( "Remove Effects", "Remove", draft.m_removeGameplayEffectsWithGrantedTags, saved ? &saved->m_removeGameplayEffectsWithGrantedTags : nullptr,
			"After the conditions pass, remove active effects by their Granted Tag. Loose target tags are kept." );
		ImGui::EndDisabled();
		ImGui::PopID();
		if ( !m_tagChoiceError.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_tagChoiceError.c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	bool CanEditStackLimit() const
	{
		DesignerEffectDraft const& draft = m_document.m_draft;
		return m_document.CanEditStacking() && ( draft.m_durationPolicy == "Duration" || draft.m_durationPolicy == "Infinite" ) &&
			( draft.m_stackingType == "AggregateBySource" || draft.m_stackingType == "AggregateByTarget" );
	}

	//-----------------------------------------------------------------------------------------------
	void RefreshStackLimitAvailability()
	{
		if ( !CanEditStackLimit() && m_stackLimitEdit.m_rejected )
		{
			SynchronizeStackLimit( m_stackLimitEdit, m_document.m_draft.m_stackLimitCount );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void SetStackingType( std::string const& type )
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		if ( !m_document.CanEditStacking() || draft.m_durationPolicy == "Instant" || draft.m_stackingType == type ||
			 ( type != "None" && type != "AggregateBySource" && type != "AggregateByTarget" ) ) return;
		draft.m_stackingType = type;
		RefreshStackLimitAvailability();
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetStackLimit()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved || !CanEditStackLimit() ) return;
		m_document.m_draft.m_stackLimitCount = saved->m_stackLimitCount;
		SynchronizeStackLimit( m_stackLimitEdit, saved->m_stackLimitCount );
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void ResetStacking()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved || !m_document.CanEditStacking() ) return;
		DesignerEffectDraft& draft = m_document.m_draft;
		draft.m_stackingType = saved->m_stackingType;
		draft.m_stackLimitCount = saved->m_stackLimitCount;
		draft.m_stackDurationRefreshPolicy = saved->m_stackDurationRefreshPolicy;
		draft.m_stackPeriodResetPolicy = saved->m_stackPeriodResetPolicy;
		draft.m_stackExpirationPolicy = saved->m_stackExpirationPolicy;
		SynchronizeStackLimit( m_stackLimitEdit, draft.m_stackLimitCount );
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void AcceptStackLimitText()
	{
		if ( !CanEditStackLimit() ) return;
		int value = 0;
		m_stackLimitEdit.m_rejected = !ParseStackLimit( m_stackLimitEdit.m_buffer.empty() ? "" : m_stackLimitEdit.m_buffer.data(), value );
		m_stackLimitEdit.m_error = m_stackLimitEdit.m_rejected ? "Enter a positive whole number within the integer range." : "";
		if ( !m_stackLimitEdit.m_rejected )
		{
			m_document.m_draft.m_stackLimitCount = value;
			m_stackLimitEdit.m_acceptedValue = value;
		}
		Edited();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawStackLimit()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( m_stackLimitEdit.m_buffer.empty() || ( !m_stackLimitEdit.m_rejected && m_stackLimitEdit.m_acceptedValue != draft.m_stackLimitCount ) )
		{
			SynchronizeStackLimit( m_stackLimitEdit, draft.m_stackLimitCount );
		}
		ImGui::TextUnformatted( "Max stacks" );
		float const resetWidth = saved ? ImGui::CalcTextSize( "Reset" ).x + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetStyle().ItemSpacing.x : 0.f;
		ImGui::SetNextItemWidth( ( std::max )( 1.f, ( std::min )( 260.f, ImGui::GetContentRegionAvail().x - resetWidth ) ) );
		ImGui::PushID( static_cast< int >( m_numberGeneration ) );
		ImGui::PushID( static_cast< int >( m_stackLimitEdit.m_generation ) );
		ImGui::BeginDisabled( !CanEditStackLimit() );
		if ( m_focusField == STACK_LIMIT_FIELD )
		{
			ImGui::SetKeyboardFocusHere();
			ImGui::SetScrollHereY( 0.35f );
			m_focusField = -1;
		}
		ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
		bool const changed = ImGui::InputText( "##MaxStacks", m_stackLimitEdit.m_buffer.data(), m_stackLimitEdit.m_buffer.size(),
			ImGuiInputTextFlags_CallbackResize, ResizeTextBuffer, &m_stackLimitEdit.m_buffer );
		ImGui::PopItemFlag();
		if ( changed ) AcceptStackLimitText();
		DrawHint( "At the limit, repeated applications still follow the refresh rules." );
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( draft.m_stackLimitCount == saved->m_stackLimitCount && !m_stackLimitEdit.m_rejected );
			if ( ImGui::SmallButton( "Reset" ) ) ResetStackLimit();
			ImGui::EndDisabled();
		}
		ImGui::EndDisabled();
		ImGui::PopID();
		ImGui::PopID();
		if ( m_stackLimitEdit.m_rejected ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_stackLimitEdit.m_error.c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawStackingChoice( char const* label, char const* id, std::string& value, std::string const* saved,
		std::initializer_list< char const* > choices )
	{
		ImGui::PushID( id );
		ImGui::TextUnformatted( label );
		float const resetWidth = saved ? ImGui::CalcTextSize( "Reset" ).x + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetStyle().ItemSpacing.x : 0.f;
		ImGui::SetNextItemWidth( ( std::max )( 1.f, ImGui::GetContentRegionAvail().x - resetWidth ) );
		bool changed = false;
		if ( ImGui::BeginCombo( "##Value", StackingLabel( value ).c_str() ) )
		{
			for ( char const* choice : choices )
			{
				if ( ImGui::Selectable( StackingLabel( std::string( choice ) ).c_str(), value == choice ) && value != choice )
				{
					value = choice;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( value == *saved );
			if ( ImGui::SmallButton( "Reset" ) )
			{
				value = *saved;
				changed = true;
			}
			ImGui::EndDisabled();
		}
		ImGui::PopID();
		return changed;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawStacking()
	{
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		RefreshStackLimitAvailability();
		ImGui::PushID( "Stacking" );
		ImGui::BeginDisabled( !m_document.CanEditStacking() );
		DesignerUI::Text( DesignerUI::Tone::Muted, "Stacking" );
		if ( saved )
		{
			ImGui::SameLine();
			ImGui::BeginDisabled( StackingMatches( draft, *saved ) && !m_stackLimitEdit.m_rejected );
			if ( ImGui::SmallButton( "Reset##All" ) ) ResetStacking();
			ImGui::EndDisabled();
		}
		bool const persistent = draft.m_durationPolicy == "Duration" || draft.m_durationPolicy == "Infinite";
		ImGui::BeginDisabled( !persistent );
		std::string type = draft.m_stackingType;
		if ( DrawStackingChoice( "Mode", "Mode", type, saved ? &saved->m_stackingType : nullptr,
			{ "None", "AggregateBySource", "AggregateByTarget" } ) ) SetStackingType( type );
		DrawHint( "Independent creates a separate instance each time. By Source groups each caster separately; By Target groups all casters on the target." );
		DrawStackLimit();
		bool const aggregate = draft.m_stackingType != "None";
		ImGui::BeginDisabled( !aggregate || draft.m_durationPolicy != "Duration" );
		if ( DrawStackingChoice( "On reapply", "DurationRefresh", draft.m_stackDurationRefreshPolicy, saved ? &saved->m_stackDurationRefreshPolicy : nullptr,
			{ "NeverRefresh", "RefreshOnSuccessfulApplication" } ) ) Edited();
		ImGui::EndDisabled();
		ImGui::BeginDisabled( !aggregate || draft.m_periodSeconds <= 0.f );
		if ( DrawStackingChoice( "Interval on reapply", "PeriodReset", draft.m_stackPeriodResetPolicy, saved ? &saved->m_stackPeriodResetPolicy : nullptr,
			{ "NeverReset", "ResetOnSuccessfulApplication" } ) ) Edited();
		ImGui::EndDisabled();
		ImGui::BeginDisabled( draft.m_durationPolicy != "Duration" );
		if ( DrawStackingChoice( "On expiration", "Expiration", draft.m_stackExpirationPolicy, saved ? &saved->m_stackExpirationPolicy : nullptr,
			{ "ClearEntireStack", "RemoveSingleStackAndRefreshDuration", "RefreshDuration" } ) ) Edited();
		DrawHint( "Refresh time renews the effect on expiry. Remove one + refresh removes the final remaining stack after its last duration." );
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		if ( !persistent ) DesignerUI::Text( DesignerUI::Tone::Muted, "Instant effects execute once." );
		ImGui::EndDisabled();
		ImGui::PopID();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawStackLimitChanges()
	{
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved || !m_stackLimitDifference ) return;
		GameplayEffectDefinition const* loaded = m_hasSession ? FindLoadedEffect( m_document.m_draft.m_id ) : nullptr;
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		if ( ImGui::Selectable( "Max stacks", false, ImGuiSelectableFlags_SpanAllColumns ) ) FocusField( STACK_LIMIT_FIELD );
		ImGui::TableNextColumn();
		ImGui::Text( "%d", saved->m_stackLimitCount );
		ImGui::TableNextColumn();
		if ( m_stackLimitEdit.m_rejected ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_stackLimitEdit.m_buffer.empty() || !m_stackLimitEdit.m_buffer.front() ? "<empty>" : m_stackLimitEdit.m_buffer.data() );
		else ImGui::Text( "%d", m_document.m_draft.m_stackLimitCount );
		ImGui::TableNextColumn();
		if ( loaded ) ImGui::Text( "%d", loaded->m_stackLimitCount );
		else ImGui::TextDisabled( "Unavailable" );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawNewDetails()
	{
		DesignerUI::SectionTitle( "New Effect" );
		bool const focusName = m_nameBuffer.empty();
		if ( m_nameBuffer.empty() )
		{
			std::string const& name = m_document.GetNewAssetName();
			m_nameBuffer.assign( ( std::max )( std::size_t( 64 ), name.size() + 1 ), '\0' );
			std::copy( name.begin(), name.end(), m_nameBuffer.begin() );
		}
		ImGui::TextUnformatted( "Name" );
		ImGui::SetNextItemWidth( -1.f );
		if ( focusName )
		{
			ImGui::SetKeyboardFocusHere();
		}
		if ( ImGui::InputText( "##NewEffectName", m_nameBuffer.data(), m_nameBuffer.size(), ImGuiInputTextFlags_CallbackResize, ResizeTextBuffer, &m_nameBuffer ) )
		{
			m_document.SetNewAssetName( m_nameBuffer.data() );
			Edited();
		}
		std::string nameError;
		if ( !GameplayEffectAssetLibrary::ValidateAssetName( m_document.GetNewAssetName(), nameError ) )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Error, nameError.c_str() );
		}
		if ( m_branch == 0 || m_branch == 1 ) DrawPolicy();
		if ( m_branch == 0 || m_branch == 2 ) DrawModifiers();
		if ( m_branch == 0 || m_branch == 5 ) DrawTags();
		if ( m_branch == 0 || m_branch == 6 ) DrawCue();
		if ( m_branch == 0 || m_branch == 7 ) DrawStacking();
		if ( m_branch == 0 || m_branch == 8 ) DrawApplication();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawDetails( AbilityEditorDocument const& abilities )
	{
		if ( m_document.IsNewEffect() )
		{
			DrawNewDetails();
			return;
		}
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an effect to edit its details." );
			return;
		}
		DesignerEffectDraft& draft = m_document.m_draft;
		DesignerUI::SectionTitle( draft.m_id.c_str() );
		DesignerUI::Text( DesignerUI::Tone::Muted, EditModeName( draft.m_editMode ) );
		if ( m_branch == 3 )
		{
			DrawReferences( abilities );
			return;
		}
		if ( m_branch == 4 )
		{
			DrawFixedSettings();
			return;
		}
		if ( m_branch == 7 || m_branch == 8 )
		{
			if ( m_branch == 7 ) DrawStacking();
			else DrawApplication();
			return;
		}
		if ( m_branch == 5 || m_branch == 6 )
		{
			if ( m_branch == 5 ) DrawTags();
			else DrawCue();
			return;
		}
		if ( !draft.IsEditable() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, draft.m_readOnlyReason.c_str() );
			DrawFixedSettings();
			return;
		}
		if ( m_document.CanEditStructure() )
		{
			if ( m_branch == 0 || m_branch == 1 )
			{
				DrawPolicy();
			}
			if ( m_branch == 0 || m_branch == 2 )
			{
				DrawModifiers();
			}
			if ( m_branch == 0 )
			{
				DrawTags();
				DrawCue();
				DrawStacking();
				DrawApplication();
			}
			DesignerUI::Text( DesignerUI::Tone::Muted, "Save XML and restart to load changes." );
			return;
		}
		if ( m_branch == 0 || m_branch == 1 )
		{
			DesignerUI::SectionTitle( "Timing" );
			ImGui::Text( "Policy: %s", draft.m_durationPolicy.c_str() );
			if ( draft.m_durationPolicy == "Duration" )
			{
				DrawNumber( "Duration (seconds)", "##Duration", draft.m_durationSeconds, saved->m_durationSeconds, 0, "Positive authored duration. Save XML and restart to load changes." );
			}
			if ( draft.m_editMode == DesignerEffectEditMode::PeriodicDamage )
			{
				DrawPeriod();
			}
			else
			{
				ImGui::Text( "Period: %.3f s (fixed)", draft.m_periodSeconds );
			}
		}
		if ( ( m_branch == 0 || m_branch == 2 ) && draft.IsDamage() )
		{
			float damage = draft.GetDamage();
			if ( DrawNumber( draft.m_editMode == DesignerEffectEditMode::PeriodicDamage ? "Damage per tick" : "Damage", "##Damage", damage, saved->GetDamage(), 2, "Nonnegative damage. XML stores a negative Health/Add magnitude." ) )
			{
				draft.SetDamage( damage );
				RefreshIssues();
			}
		}
		if ( m_branch == 0 )
		{
			DrawTags();
			DrawCue();
			DrawStacking();
			DrawApplication();
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, draft.m_editMode == DesignerEffectEditMode::InstantDamage ? "Apply updates shared instant damage. Save XML separately." : "Save XML and restart to update game definitions. Active effect instances may retain earlier values." );
	}

	//-----------------------------------------------------------------------------------------------
	void RefreshReview( AbilityTuningSession const& runtime )
	{
		m_review.clear();
		m_changeCount = 0;
		m_stackLimitDifference = false;
		m_shapeDrift = false;
		m_unreadableReview = false;
		m_savedShape.clear();
		m_draftShape.clear();
		m_gameShape.clear();
		if ( m_document.IsNewEffect() )
		{
			m_changeCount = 1;
			return;
		}
		DesignerEffectDraft const* saved = m_document.GetSavedDraft();
		if ( !saved )
		{
			return;
		}
		DesignerEffectDraft const& draft = m_document.m_draft;
		GameplayEffectDefinition const* loaded = m_hasSession ? FindLoadedEffect( draft.m_id ) : nullptr;
		m_savedShape = EffectShape( *saved );
		m_draftShape = EffectShape( draft );
		m_gameShape = loaded ? EffectShape( *loaded ) : ( m_hasSession ? "Not loaded" : "No active session" );
		m_shapeDrift = m_savedShape != m_draftShape || draft.m_effectTags != saved->m_effectTags ||
			draft.m_applicationRequiredTags != saved->m_applicationRequiredTags || draft.m_applicationBlockedTags != saved->m_applicationBlockedTags ||
			draft.m_removeGameplayEffectsWithGrantedTags != saved->m_removeGameplayEffectsWithGrantedTags ||
			( loaded && ( m_draftShape != m_gameShape || !ApplicationMatches( draft, *loaded ) ) );
		m_stackLimitDifference = m_stackLimitEdit.m_rejected || draft.m_stackLimitCount != saved->m_stackLimitCount ||
			( loaded && draft.m_stackLimitCount != loaded->m_stackLimitCount );
		m_changeCount = ( m_shapeDrift ? 1 : 0 ) + ( m_stackLimitDifference ? 1 : 0 );
		bool const readableDuration = m_document.CanEditStructure() || ReadableNumber( draft, "durationSeconds", -1, draft.m_durationPolicy != "Duration" );
		m_unreadableReview = !readableDuration;
		if ( draft.m_durationPolicy == "Duration" && readableDuration )
		{
			EffectReviewField field;
			field.m_label = "Duration (seconds)";
			field.m_field = 0;
			field.m_savedAvailable = saved->m_durationPolicy == "Duration";
			field.m_saved = saved->m_durationSeconds;
			field.m_draft = draft.m_durationSeconds;
			field.m_gameAvailable = loaded && loaded->m_durationPolicy == GameplayEffectDurationPolicy::Duration;
			field.m_game = loaded ? loaded->m_durationSeconds : 0.f;
			m_review.push_back( field );
		}
		bool const reviewPeriod = draft.m_periodSeconds != 0.f || saved->m_periodSeconds != 0.f ||
			( loaded && loaded->m_periodSeconds != 0.f ) || IsRejectedNumber( 1 );
		bool const readablePeriod = ReadableNumber( draft, "periodSeconds", -1, true );
		m_unreadableReview = m_unreadableReview || !readablePeriod;
		if ( reviewPeriod && readablePeriod )
		{
			EffectReviewField field;
			field.m_label = "Interval (s)";
			field.m_field = 1;
			field.m_saved = saved->m_periodSeconds;
			field.m_draft = draft.m_periodSeconds;
			field.m_gameAvailable = loaded != nullptr;
			field.m_game = loaded ? loaded->m_periodSeconds : 0.f;
			m_review.push_back( field );
		}
		for ( int index = 0; index < static_cast< int >( draft.m_modifiers.size() ); ++index )
		{
			DesignerEffectModifierDraft const& modifier = draft.m_modifiers [ index ];
			if ( !draft.IsEditable() && !ReadableNumber( draft, "magnitude", modifier.m_sourceIndex ) )
			{
				m_unreadableReview = true;
				continue;
			}
			EffectReviewField field;
			field.m_label = draft.IsDamage() ? ( draft.m_editMode == DesignerEffectEditMode::PeriodicDamage ? "Damage per tick" : "Damage" ) : modifier.m_attributeName + " / " + modifier.m_operation;
			field.m_field = index + 2;
			DesignerEffectModifierDraft const* original = m_document.GetSavedModifier( index );
			field.m_savedAvailable = original && original->m_attributeName == modifier.m_attributeName && original->m_operation == modifier.m_operation;
			field.m_saved = original ? original->m_magnitude : 0.f;
			field.m_draft = modifier.m_magnitude;
			GameplayModifierDefinition const* live = loaded && index < static_cast< int >( loaded->m_modifiers.size() ) ? loaded->m_modifiers [ index ] : nullptr;
			field.m_gameAvailable = live && m_draftShape == m_gameShape && live->m_attribute.GetName() == modifier.m_attributeName && modifier.m_operation == OperationName( live->m_operation );
			field.m_game = live ? live->m_magnitude : 0.f;
			if ( draft.IsDamage() )
			{
				field.m_saved = -field.m_saved;
				field.m_draft = -field.m_draft;
				field.m_game = -field.m_game;
			}
			if ( loaded && draft.m_editMode == DesignerEffectEditMode::InstantDamage )
			{
				DamageTuningStatus const status = runtime.InspectDamage( draft.m_id );
				field.m_gameAvailable = loaded->m_periodSeconds == 0.f && status.m_editable && MetadataMatches( draft, *loaded ) &&
					StackingMatches( draft, *loaded ) && ApplicationMatches( draft, *loaded );
				field.m_game = status.m_liveDamage;
			}
			m_review.push_back( field );
		}
		for ( EffectReviewField const& field : m_review )
		{
			m_changeCount += field.IsChanged() || IsRejectedNumber( field.m_field ) ? 1 : 0;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawChanges( AbilityTuningSession const& runtime )
	{
		RefreshReview( runtime );
		if ( m_document.IsNewEffect() )
		{
			DesignerUI::Text( DesignerUI::Tone::Warning, "New unsaved effect." );
			DesignerUI::Text( DesignerUI::Tone::Text, m_document.GetNewAssetName().c_str() );
			return;
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, m_hasSession ? "Saved is the XML snapshot. Game shows the loaded definition." : "No active session. Comparing Draft with saved XML." );
		if ( HasRejectedNumbers() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Error, "Invalid numeric text is retained in Draft. Fix or reset it before Save or Apply." );
		}
		if ( m_unreadableReview )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Some authored numbers are invalid or unavailable. Their game comparison is unverified; inspect Fixed settings." );
		}
		if ( m_changeCount == 0 )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No numeric differences in the available values." );
			return;
		}
		if ( ImGui::BeginTable( "EffectChanges", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg ) )
		{
			ImGui::TableSetupColumn( "Field", ImGuiTableColumnFlags_WidthStretch, 2.f );
			ImGui::TableSetupColumn( "Saved" );
			ImGui::TableSetupColumn( "Draft" );
			ImGui::TableSetupColumn( "Game" );
			ImGui::TableHeadersRow();
			if ( m_shapeDrift )
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if ( ImGui::Selectable( "Definition structure / restart", false, ImGuiSelectableFlags_SpanAllColumns ) )
				{
					DesignerEffectDraft const* saved = m_document.GetSavedDraft();
					GameplayEffectDefinition const* loaded = m_hasSession ? FindLoadedEffect( m_document.m_draft.m_id ) : nullptr;
					bool const applicationChanged = ( saved && !ApplicationMatches( m_document.m_draft, *saved ) ) ||
						( loaded && !ApplicationMatches( m_document.m_draft, *loaded ) );
					m_branch = applicationChanged ? 8 : 4;
					m_detailsFocusRequested = true;
				}
				ImGui::TableNextColumn();
				DesignerUI::WrappedText( DesignerUI::Tone::Muted, m_savedShape.c_str() );
				ImGui::TableNextColumn();
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_draftShape.c_str() );
				ImGui::TableNextColumn();
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_gameShape.c_str() );
			}
			DrawStackLimitChanges();
			for ( EffectReviewField const& field : m_review )
			{
				if ( !field.IsChanged() && !IsRejectedNumber( field.m_field ) )
				{
					continue;
				}
				ImGui::PushID( field.m_field );
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if ( ImGui::Selectable( field.m_label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns ) )
				{
					FocusField( field.m_field );
				}
				ImGui::TableNextColumn();
				if ( field.m_savedAvailable )
				{
					ImGui::Text( "%.9g", field.m_saved );
				}
				else
				{
					ImGui::TextDisabled( "Unavailable" );
				}
				ImGui::TableNextColumn();
				if ( IsRejectedNumber( field.m_field ) )
				{
					NumberEdit const& edit = m_numberEdits.at( field.m_field );
					DesignerUI::WrappedText( DesignerUI::Tone::Error, edit.m_buffer.front() == '\0' ? "<empty>" : edit.m_buffer.data() );
					DrawHint( edit.m_error.c_str() );
				}
				else
				{
					ImGui::Text( "%.9g", field.m_draft );
				}
				ImGui::TableNextColumn();
				if ( field.m_gameAvailable )
				{
					ImGui::Text( "%.9g", field.m_game );
				}
				else
				{
					ImGui::TextDisabled( "Unavailable" );
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
	}

	void DrawIssues()
	{
		RefreshIssues();
		for ( std::size_t index = 0; index < m_issues.size(); ++index )
		{
			ImGui::PushID( static_cast< int >( index ) );
			bool show = false;
			if ( m_issueFields [ index ] >= 0 )
			{
				show = ImGui::SmallButton( "Show" );
				ImGui::SameLine();
			}
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_issues [ index ].c_str() );
			if ( m_issueFields [ index ] >= 0 && ( show || ImGui::IsItemClicked() ) )
			{
				FocusField( m_issueFields [ index ] );
			}
			ImGui::PopID();
		}
		if ( m_issues.empty() )
		{
			DesignerUI::Text( DesignerUI::Tone::Success, "No validation issues." );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawRuntime( AbilityTuningSession const& runtime )
	{
		if ( m_document.IsNewEffect() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Save and restart to load this new effect." );
			return;
		}
		if ( !m_hasSession )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No active session." );
			return;
		}
		GameplayEffectDefinition const* loaded = HasSelection() ? FindLoadedEffect( m_document.m_draft.m_id ) : nullptr;
		if ( !loaded )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "The selected effect is not loaded in this game." );
			return;
		}
		if ( m_shapeDrift )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Structure differs from the XML snapshot. Restart to load saved changes." );
		}
		DesignerUI::SectionTitle( "Loaded definition" );
		ImGui::Text( "Effect: %s", loaded->m_id.c_str() );
		ImGui::Text( "Policy: %s", loaded->GetDurationPolicyString() );
		if ( loaded->m_durationPolicy == GameplayEffectDurationPolicy::Duration )
		{
			ImGui::Text( "Duration: %.3f s", loaded->m_durationSeconds );
		}
		ImGui::Text( "Period: %.3f s", loaded->m_periodSeconds );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, MetadataShape( *loaded ).c_str() );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, StackingShape( *loaded ).c_str() );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, ApplicationShape( *loaded ).c_str() );
		for ( GameplayModifierDefinition const* modifier : loaded->m_modifiers )
		{
			if ( modifier )
			{
				ImGui::Text( "%s / %s: %.3f", modifier->m_attribute.GetName().c_str(), OperationName( modifier->m_operation ), modifier->m_magnitude );
			}
		}
		if ( m_document.m_draft.m_editMode == DesignerEffectEditMode::InstantDamage )
		{
			DamageTuningStatus const live = runtime.InspectDamage( m_document.m_draft.m_id );
			if ( live.m_editable && loaded->m_periodSeconds == 0.f )
			{
				ImGui::Text( "Live damage: %.3f", live.m_liveDamage );
			}
			else if ( !live.m_error.empty() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, live.m_error.c_str() );
			}
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Only instant damage supports live Apply. Active duration effects may retain earlier state. Discard changes the draft only." );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawXml()
	{
		if ( HasRejectedNumbers() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Error, "Fix invalid numeric input before previewing draft XML." );
			return;
		}
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an effect to preview draft XML." );
			return;
		}
		std::string preview = m_document.m_draft.m_sourceXml;
		tinyxml2::XMLDocument xml;
		if ( m_document.m_draft.IsEditable() )
		{
			tinyxml2::XMLElement const* effect = m_document.Patch( xml );
			if ( !effect )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Resolve the validation issues to preview the patched draft XML." );
				return;
			}
			tinyxml2::XMLPrinter printer;
			effect->Accept( &printer );
			preview = printer.CStr();
		}
		DesignerUI::Text( DesignerUI::Tone::Muted, m_document.m_path.c_str() );
		if ( !m_document.m_lastBackupPath.empty() )
		{
			ImGui::TextWrapped( "Last backup: %s", m_document.m_lastBackupPath.c_str() );
		}
		ImGui::Separator();
		ImGui::TextUnformatted( preview.c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawStatus()
	{
		if ( !m_hasSession )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No active session." );
			ImGui::SameLine();
		}
		if ( HasRejectedNumbers() )
		{
			DesignerUI::Text( DesignerUI::Tone::Error, m_document.IsNewEffect() ? "Invalid numeric input. Fix the field before saving." : "Invalid numeric input. Fix or reset the field before Save or Apply." );
		}
		else if ( !m_error.empty() )
		{
			DesignerUI::Text( DesignerUI::Tone::Error, m_error.c_str() );
		}
		else if ( m_unreadableReview )
		{
			DesignerUI::Text( DesignerUI::Tone::Warning, "Some source values are unverified. Inspect Fixed settings." );
		}
		else if ( m_hasSession && m_shapeDrift )
		{
			DesignerUI::Text( DesignerUI::Tone::Warning, "Definition structure differs from Game. Restart to load saved XML." );
		}
		else if ( !m_status.empty() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, m_status.c_str() );
		}
		else
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, HasDraftChanges() ? "Draft modified." : "XML saved." );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawConfirmation()
	{
		if ( m_confirmRequested )
		{
			ImGui::OpenPopup( "Unsaved effect draft" );
			m_confirmRequested = false;
		}
		if ( !ImGui::BeginPopupModal( "Unsaved effect draft", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			return;
		}
		ImGui::TextUnformatted( "Save or discard this effect draft before continuing." );
		std::vector< std::string > const issues = m_document.Validate();
		if ( HasRejectedNumbers() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Error, m_document.IsNewEffect() ? "Fix the invalid input or discard this draft." : "Invalid numeric input must be fixed, reset or discarded." );
		}
		ImGui::BeginDisabled( HasRejectedNumbers() || !issues.empty() );
		if ( ImGui::Button( "Save and continue" ) && Save() )
		{
			CompletePendingAction();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if ( ImGui::Button( "Discard and continue" ) )
		{
			CompletePendingAction( true );
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) )
		{
			m_pendingNew = false;
			m_pendingReload = false;
			m_pendingSelection.clear();
			ImGui::CloseCurrentPopup();
		}
		if ( !m_error.empty() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
		}
		ImGui::EndPopup();
	}
};

DesignerEffectPanel::DesignerEffectPanel() : m_state( std::make_unique< State >() )
{
}

DesignerEffectPanel::~DesignerEffectPanel() = default;

bool DesignerEffectPanel::HasChanges() const
{
	return m_state->HasDraftChanges();
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectPanel::RequestSelectAsset( std::string const& assetId )
{
	if ( !assetId.empty() && assetId == GetSelectedAssetId() ) return true;
	if ( assetId.empty() )
	{
		m_state->m_error = "Choose an available effect asset.";
		m_state->RefreshIssues();
		return false;
	}
	if ( !m_state->m_requestedAssetId.empty() || m_state->m_requestedAction != EffectAction::None || m_state->m_pendingNew ||
		m_state->m_pendingReload || !m_state->m_pendingSelection.empty() || m_state->m_confirmRequested )
	{
		m_state->m_error = "Finish the pending effect action before opening another asset.";
		m_state->RefreshIssues();
		return false;
	}
	if ( m_state->m_loadAttempted && m_state->m_document.FindAssetIndexById( assetId ) < 0 )
	{
		m_state->m_error = "The requested effect asset is unavailable. Your draft is retained.";
		m_state->RefreshIssues();
		return false;
	}
	m_state->m_requestedAssetId = assetId;
	return true;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEffectPanel::GetSelectedAssetId() const
{
	return m_state->m_document.GetSelectedAssetId();
}

//-----------------------------------------------------------------------------------------------
bool DesignerEffectPanel::ConsumeCreatedAsset()
{
	bool const created = m_state->m_createdAsset;
	m_state->m_createdAsset = false;
	return created;
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectPanel::ReportCatalogRefreshError( std::string const& error )
{
	m_state->m_error = "Effect saved; skill list refresh failed: " + error;
	m_state->RefreshIssues();
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectPanel::BeginFrame( bool hasSession )
{
	m_state->m_hasSession = hasSession;
	if ( !m_state->m_loadAttempted )
	{
		m_state->Reload();
	}
	m_state->RefreshIssues();
}

void DesignerEffectPanel::DrawRegion( DesignerWorkspaceRegion region, AbilityTuningSession& runtime, AbilityEditorDocument const& abilities )
{
	ImGui::PushID( this );
	switch ( region )
	{
		case DesignerWorkspaceRegion::Actions: m_state->DrawActions( runtime ); break;
		case DesignerWorkspaceRegion::ObjectPicker: m_state->DrawObjectPicker(); break;
		case DesignerWorkspaceRegion::Structure: m_state->DrawStructure(); break;
		case DesignerWorkspaceRegion::Composition: m_state->DrawComposition( abilities ); break;
		case DesignerWorkspaceRegion::Details: m_state->m_detailsFocusRequested = false; m_state->DrawDetails( abilities ); break;
		case DesignerWorkspaceRegion::Changes: m_state->DrawChanges( runtime ); break;
		case DesignerWorkspaceRegion::Issues: m_state->DrawIssues(); break;
		case DesignerWorkspaceRegion::Runtime: m_state->DrawRuntime( runtime ); break;
		case DesignerWorkspaceRegion::XML: m_state->DrawXml(); break;
		case DesignerWorkspaceRegion::Status: m_state->DrawStatus(); break;
	}
	ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectPanel::EndFrame( AbilityTuningSession& runtime )
{
	ImGui::PushID( this );
	m_state->ProcessAssetRequest();
	m_state->ProcessAction( runtime );
	m_state->DrawConfirmation();
	m_state->RefreshReview( runtime );
	m_state->RefreshIssues();
	ImGui::PopID();
}

int DesignerEffectPanel::GetIssueCount() const
{
	return static_cast< int >( m_state->m_issues.size() );
}

int DesignerEffectPanel::GetChangeCount() const
{
	return m_state->m_changeCount;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEffectPanel::GetObjectName() const
{
	return m_state->m_document.IsNewEffect() ? m_state->m_document.GetNewAssetName() : m_state->HasSelection() ? m_state->m_document.m_draft.m_id : "No effect selected";
}

//-----------------------------------------------------------------------------------------------
void DesignerEffectPanel::Draw( AbilityTuningSession& runtime, AbilityEditorDocument const& abilities, bool hasSession )
{
	BeginFrame( hasSession );
	DrawRegion( DesignerWorkspaceRegion::ObjectPicker, runtime, abilities );
	DrawRegion( DesignerWorkspaceRegion::Actions, runtime, abilities );
	ImGui::Separator();
	if ( ImGui::BeginTable( "EffectWorkspace", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV ) )
	{
		ImGui::TableSetupColumn( "Structure", ImGuiTableColumnFlags_WidthFixed, 210.f );
		ImGui::TableSetupColumn( "Details", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableNextColumn();
		DrawRegion( DesignerWorkspaceRegion::Structure, runtime, abilities );
		ImGui::TableNextColumn();
		DrawRegion( DesignerWorkspaceRegion::Details, runtime, abilities );
		ImGui::EndTable();
	}
	DrawRegion( DesignerWorkspaceRegion::Status, runtime, abilities );
	EndFrame( runtime );
}

bool DesignerEffectPanel::WantsDetailsFocus() const
{
	return m_state && m_state->m_detailsFocusRequested;
}
