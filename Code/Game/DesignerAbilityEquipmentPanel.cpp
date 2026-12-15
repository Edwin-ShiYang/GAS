#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerAbilityEquipmentPanel.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/AbilityAssetLibrary.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/GameCommon.hpp"
#include "Game/PlayerController.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/Core/StringUtils.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"
#include "ThirdParty/imGUI/imgui.h"
#include "ThirdParty/imGUI/imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <system_error>

namespace
{
	int ResizeDisplayName( ImGuiInputTextCallbackData* data )
	{
		if ( data->EventFlag == ImGuiInputTextFlags_CallbackResize )
		{
			auto* buffer = static_cast< std::vector<char>* >( data->UserData );
			buffer->resize( static_cast< std::size_t >( data->BufSize ) );
			data->Buf = buffer->data();
		}
		return 0;
	}

	//-----------------------------------------------------------------------------------------------
	ConfiguredAbilityDefinition const* FindLoadedAbility( std::string const& tagName )
	{
		GameplayTag const tag = GameplayTagManager::Get().RequestTag( tagName );
		auto const* configured = tag.IsValid() ? dynamic_cast< ConfiguredAbilityDefinition const* >( GameplayAbilityDefinition::GetDefinitionByTag( tag ) ) : nullptr;
		return configured && configured->m_type == "Configured" ? configured : nullptr;
	}

	//-----------------------------------------------------------------------------------------------
	bool AllowsSlotAutoCast( AbilityAssetLibrary const& assets, std::string const& assetId, std::string const& unmappedTag )
	{
		AbilityAssetEntry const* entry = assets.FindById( assetId );
		ConfiguredAbilityDefinition const* definition = FindLoadedAbility( entry ? entry->m_asset.GetAbilityTag() : unmappedTag );
		return !definition || definition->AllowsAutoCast();
	}

	//-----------------------------------------------------------------------------------------------
	char const* GetSlotCastModeLabel( AbilityAssetLibrary const& assets, std::string const& assetId, std::string const& unmappedTag, bool enabled )
	{
		return enabled && AllowsSlotAutoCast( assets, assetId, unmappedTag ) ? "Auto" : "Manual";
	}

	//-----------------------------------------------------------------------------------------------
	std::string FormatAssetLabel( AbilityAssetLibrary const& assets, AbilityAsset const& asset )
	{
		std::string const& name = asset.GetDisplayName();
		int duplicates = 0;
		for ( AbilityAssetEntry const& entry : assets.GetAssets() )
		{
			duplicates += entry.m_asset.GetDisplayName() == name ? 1 : 0;
		}
		return duplicates > 1 ? name + " (" + asset.GetAbilityTag() + ")" : name;
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawLiteralSelectable( char const* id, std::string const& label, bool selected = false )
	{
		ImGuiWindow const& window = *ImGui::GetCurrentWindowRead();
		ImVec2 const position( window.DC.CursorPos.x, window.DC.CursorPos.y + window.DC.CurrLineTextBaseOffset );
		char const* const labelBegin = label.c_str();
		char const* const labelEnd   = labelBegin + label.size();
		ImVec2 const labelSize       = ImGui::CalcTextSize( labelBegin, labelEnd );
		bool const pressed           = ImGui::Selectable( id, selected, ImGuiSelectableFlags_SpanAvailWidth, labelSize );
		if ( ImGui::IsItemVisible() )
		{
			ImVec2 const textMax( window.WorkRect.Max.x, position.y + labelSize.y );
			ImGui::RenderTextClippedEx( window.DrawList, position, textMax, labelBegin, labelEnd, &labelSize, ImGui::GetStyle().SelectableTextAlign );
		}
		return pressed;
	}

	bool IsPlayerAvailable( PlayerController const* controller )
	{
		Character* character = controller ? dynamic_cast< Character* >( controller->GetPossessedActor() ) : nullptr;
		AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;
		return character && asc && !character->IsDead() && asc->GetNumericAttribute( GameAttributes::Health ) > 0.f;
	}

	bool ValidatePlayerAbility( PlayerController const& controller, ConfiguredAbilityDefinition const& definition, std::string& error )
	{
		if ( definition.RequiresDyingSource() )
		{
			error = "This skill is reserved for the character death lifecycle.";
			return false;
		}
		Character* character = dynamic_cast< Character* >( controller.GetPossessedActor() );
		AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;
		if ( !character || !asc )
		{
			error = "Start a run before equipping a skill.";
			return false;
		}
		if ( character->IsDead() || asc->GetNumericAttribute( GameAttributes::Health ) <= 0.f )
		{
			error = "The player must be alive.";
			return false;
		}
		if ( asc->HasActiveAbility() )
		{
			error = "Wait for the current ability to finish.";
			return false;
		}
		if ( definition.m_actions.empty() )
		{
			error = "This skill has no actions.";
			return false;
		}
		if ( !ConfiguredAbilityDefinition::ValidateActions( definition.m_actions, error ) )
		{
			return false;
		}
		for ( size_t index = 0; index < definition.m_actions.size(); ++index )
		{
			AbilityActionDefinition const& action = definition.m_actions [ index ];
			std::string behaviorError;
			if ( !action.m_definition->ValidateResources( behaviorError ) || !action.m_definition->ValidateSource( *character, behaviorError ) )
			{
				if ( behaviorError.empty() )
				{
					behaviorError = "The behavior is incompatible with the current player or resources.";
				}
				error = "Action #" + std::to_string( index + 1 ) + ": " + behaviorError;
				return false;
			}
		}
		SkeletalMeshComponent* mesh = character->GetComponentByClass< SkeletalMeshComponent >();
		if ( !mesh || mesh->GetOwner() != character || !mesh->m_animator )
		{
			error = "The player has no Animator.";
			return false;
		}
		ConfiguredAnimationPlan plan;
		return ConfiguredAbilityAnimation::BuildPlan( *mesh->m_animator, definition, character->m_definition.m_movementCasting, plan, error );
	}

	char const* DisplayValue( std::string const& value )
	{
		return value.empty() ? "(none)" : value.c_str();
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawFieldTitle( char const* label, bool changed )
	{
		ImGui::Text( "%s%s", label, changed ? " *" : "" );
		if ( !changed )
		{
			return false;
		}
		ImGui::SameLine();
		return ImGui::SmallButton( "Reset" );
	}
}

//-----------------------------------------------------------------------------------------------
DesignerAbilityEquipmentPanel::DesignerAbilityEquipmentPanel( AbilityAssetLibrary const& assets )
	: m_abilityAssets( &assets )
{
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityEquipmentPanel::SlotDraft::HasSameAbility( SlotDraft const& other ) const
{
	return m_abilityAssetId == other.m_abilityAssetId && m_unmappedAbilityTag == other.m_unmappedAbilityTag;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerAbilityEquipmentPanel::AbilityChoice > DesignerAbilityEquipmentPanel::GetAbilityChoices() const
{
	std::vector< AbilityChoice > choices;
	for ( AbilityAssetEntry const& entry : m_abilityAssets->GetAssets() )
	{
		AbilityAsset const& asset = entry.m_asset;
		ConfiguredAbilityDefinition const* definition = FindLoadedAbility( asset.GetAbilityTag() );
		if ( definition && !definition->RequiresDyingSource() )
		{
			choices.push_back( { asset.GetId(), asset.GetAbilityTag(), FormatAssetLabel( *m_abilityAssets, asset ) } );
		}
	}
	std::sort( choices.begin(), choices.end(), []( AbilityChoice const& first, AbilityChoice const& second )
	{
		return first.m_label == second.m_label ? first.m_assetId < second.m_assetId : first.m_label < second.m_label;
	} );
	return choices;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerAbilityEquipmentPanel::GetAbilityLabel( SlotDraft const& slot ) const
{
	if ( slot.m_abilityAssetId.empty() )
	{
		return slot.m_unmappedAbilityTag.empty() ? "(none)" : "Unmapped runtime skill: " + slot.m_unmappedAbilityTag;
	}
	AbilityAssetEntry const* entry = m_abilityAssets->FindById( slot.m_abilityAssetId );
	if ( !entry )
	{
		return "Missing skill asset: " + slot.m_abilityAssetId;
	}
	std::string label = FormatAssetLabel( *m_abilityAssets, entry->m_asset );
	ConfiguredAbilityDefinition const* definition = FindLoadedAbility( entry->m_asset.GetAbilityTag() );
	if ( !definition )
	{
		label += " (not loaded)";
	}
	else if ( definition->RequiresDyingSource() )
	{
		label += " (death lifecycle)";
	}
	return label;
}

//-----------------------------------------------------------------------------------------------
ConfiguredAbilityDefinition const* DesignerAbilityEquipmentPanel::ResolveAbility( SlotDraft const& slot, std::string& error ) const
{
	if ( slot.m_abilityAssetId.empty() )
	{
		error = slot.m_unmappedAbilityTag.empty() ? "Choose a loaded configured skill asset." : "The current skill has no matching asset. Choose a loaded configured skill asset to apply changes.";
		return nullptr;
	}
	AbilityAssetEntry const* entry = m_abilityAssets->FindById( slot.m_abilityAssetId );
	if ( !entry )
	{
		error = "The selected skill asset is missing.";
		return nullptr;
	}
	ConfiguredAbilityDefinition const* definition = FindLoadedAbility( entry->m_asset.GetAbilityTag() );
	if ( !definition )
	{
		error = "The selected skill is not loaded as a configured ability.";
	}
	return definition;
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::RefreshIcons()
{
	m_iconsLoaded = true;
	m_icons.clear();
	m_iconError.clear();
	std::error_code error;
	std::filesystem::recursive_directory_iterator iterator( "Data/UI/Icon", std::filesystem::directory_options::skip_permission_denied, error );
	std::filesystem::recursive_directory_iterator const end;
	while ( !error && iterator != end )
	{
		std::error_code entryError;
		if ( iterator->is_regular_file( entryError ) && !entryError )
		{
			std::string extension = iterator->path().extension().string();
			for ( char& character : extension )
			{
				character = static_cast< char >( std::tolower( static_cast< unsigned char >( character ) ) );
			}
			if ( extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" || extension == ".tga" )
			{
				m_icons.push_back( iterator->path().generic_string() );
			}
		}
		iterator.increment( error );
	}
	std::sort( m_icons.begin(), m_icons.end() );
	if ( error )
	{
		m_iconError = "Could not read the complete icon list: " + error.message();
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::BeginFrame()
{
	m_synchronized = false;
	m_applyRequested = false;
	m_discardRequested = false;
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::CaptureLive( PlayerController const& controller )
{
	auto const& bindings = controller.GetAbilityBindings();
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		PlayerAbilityBinding const& binding = bindings [ index ];
		std::string const tagName = binding.m_abilityTag.IsValid() ? GameplayTagManager::Get().GetTagName( binding.m_abilityTag ) : std::string();
		AbilityAssetEntry const* asset = m_abilityAssets->FindByTag( tagName );
		SlotDraft& live = m_live [ index ];
		live.m_abilityAssetId     = asset ? asset->m_asset.GetId() : std::string();
		live.m_unmappedAbilityTag = asset ? std::string() : tagName;
		live.m_displayName        = binding.m_displayName;
		live.m_iconPath           = binding.m_iconPath;
		live.m_autoCastEnabled    = binding.m_autoCastEnabled;
		live.m_autoTargetRange    = binding.m_autoTargetRange;
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::Synchronize( PlayerController* controller )
{
	Actor* actor = controller ? controller->GetPossessedActor() : nullptr;
	ActorHandle const actorHandle = actor ? actor->m_handle : ActorHandle::INVALID;
	void const* game = controller ? controller->m_game : nullptr;
	bool const available = IsPlayerAvailable( controller );
	bool const ownerChanged = controller != m_controller || game != m_game || actorHandle != m_actorHandle || available != m_hasSession;
	if ( controller )
	{
		CaptureLive( *controller );
	}
	else
	{
		m_live = {};
	}
	if ( ownerChanged || !available || !HasChanges() )
	{
		m_applied = m_live;
		m_draft = m_live;
	}
	if ( ownerChanged )
	{
		m_error.clear();
		m_status.clear();
		m_focusField = -1;
		m_applyRequested = false;
		m_discardRequested = false;
	}
	m_controller = controller;
	m_game = game;
	m_actorHandle = actorHandle;
	m_hasSession = available;
	ValidateDraft( controller );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityEquipmentPanel::EquipmentChanged( int slotIndex ) const
{
	SlotDraft const& applied = m_applied [ slotIndex ];
	SlotDraft const& draft = m_draft [ slotIndex ];
	return !applied.HasSameAbility( draft ) || applied.m_displayName != draft.m_displayName || applied.m_iconPath != draft.m_iconPath;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityEquipmentPanel::SlotChanged( int slotIndex ) const
{
	SlotDraft const& applied = m_applied [ slotIndex ];
	SlotDraft const& draft = m_draft [ slotIndex ];
	return EquipmentChanged( slotIndex ) || applied.m_autoCastEnabled != draft.m_autoCastEnabled || applied.m_autoTargetRange != draft.m_autoTargetRange;
}

//-----------------------------------------------------------------------------------------------
DesignerAbilityEquipmentPanel::SlotDraft DesignerAbilityEquipmentPanel::GetApplyValue( int slotIndex ) const
{
	SlotDraft const& applied = m_applied [ slotIndex ];
	SlotDraft const& draft = m_draft [ slotIndex ];
	SlotDraft value = m_live [ slotIndex ];
	if ( !draft.HasSameAbility( applied ) )
	{
		value.m_abilityAssetId     = draft.m_abilityAssetId;
		value.m_unmappedAbilityTag = draft.m_unmappedAbilityTag;
	}
	if ( draft.m_displayName != applied.m_displayName )
	{
		value.m_displayName = draft.m_displayName;
	}
	if ( draft.m_iconPath != applied.m_iconPath )
	{
		value.m_iconPath = draft.m_iconPath;
	}
	if ( draft.m_autoCastEnabled != applied.m_autoCastEnabled )
	{
		value.m_autoCastEnabled = draft.m_autoCastEnabled;
	}
	if ( draft.m_autoTargetRange != applied.m_autoTargetRange )
	{
		value.m_autoTargetRange = draft.m_autoTargetRange;
	}
	if ( !AllowsSlotAutoCast( *m_abilityAssets, value.m_abilityAssetId, value.m_unmappedAbilityTag ) )
	{
		value.m_autoCastEnabled = false;
	}
	return value;
}

//-----------------------------------------------------------------------------------------------
int DesignerAbilityEquipmentPanel::GetChangeCount() const
{
	int count = 0;
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		SlotDraft const& applied = m_applied [ index ];
		SlotDraft const& draft   = m_draft [ index ];
		SlotDraft const& live    = m_live [ index ];
		count += !applied.HasSameAbility( draft ) || !draft.HasSameAbility( live ) ? 1 : 0;
		count += applied.m_displayName != draft.m_displayName || draft.m_displayName != live.m_displayName ? 1 : 0;
		count += applied.m_iconPath != draft.m_iconPath || draft.m_iconPath != live.m_iconPath ? 1 : 0;
		count += applied.m_autoCastEnabled != draft.m_autoCastEnabled || draft.m_autoCastEnabled != live.m_autoCastEnabled ? 1 : 0;
		count += applied.m_autoTargetRange != draft.m_autoTargetRange || draft.m_autoTargetRange != live.m_autoTargetRange ? 1 : 0;
	}
	return count;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityEquipmentPanel::HasChanges() const
{
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( SlotChanged( index ) )
		{
			return true;
		}
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityEquipmentPanel::WantsDetailsFocus() const
{
	return m_focusField >= 0;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityEquipmentPanel::RuntimeDiffers() const
{
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		SlotDraft const& live    = m_live [ index ];
		SlotDraft const& applied = m_applied [ index ];
		if ( !live.HasSameAbility( applied ) || live.m_displayName != applied.m_displayName || live.m_iconPath != applied.m_iconPath || live.m_autoCastEnabled != applied.m_autoCastEnabled || live.m_autoTargetRange != applied.m_autoTargetRange )
		{
			return true;
		}
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerAbilityEquipmentPanel::GetObjectName() const
{
	if ( !m_hasSession )
	{
		return "Player / No active session";
	}
	std::string const& name = m_draft [ m_slotIndex ].m_displayName;
	return "Player / Slot " + std::to_string( m_slotIndex + 1 ) + ( name.empty() ? std::string() : " / " + name );
}

//-----------------------------------------------------------------------------------------------
int DesignerAbilityEquipmentPanel::GetIssueCount() const
{
	return static_cast< int >( m_issues.size() ) + ( m_error.empty() ? 0 : 1 ) + ( m_iconError.empty() ? 0 : 1 );
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::ValidateDraft( PlayerController* controller )
{
	m_issues.clear();
	m_issueSlots.clear();
	m_issueFields.clear();
	if ( !m_hasSession || !controller )
	{
		m_issues.push_back( "Start a run with a living player to edit session equipment." );
		m_issueSlots.push_back( -1 );
		m_issueFields.push_back( -1 );
		return;
	}
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( !SlotChanged( index ) )
		{
			continue;
		}
		SlotDraft const draft = GetApplyValue( index );
		if ( !PlayerController::IsValidAutoCastRange( draft.m_autoTargetRange ) )
		{
			m_issues.push_back( "Slot " + std::to_string( index + 1 ) + ": Target range must be a finite value from 0.1 to 1000 m." );
			m_issueSlots.push_back( index );
			m_issueFields.push_back( 4 );
		}
		if ( !EquipmentChanged( index ) )
		{
			continue;
		}
		std::string error;
		ConfiguredAbilityDefinition const* definition = ResolveAbility( draft, error );
		if ( definition && !ValidatePlayerAbility( *controller, *definition, error ) && error.empty() )
		{
			error = "This skill cannot be equipped by the current player.";
		}
		if ( !error.empty() )
		{
			m_issues.push_back( "Slot " + std::to_string( index + 1 ) + ": " + error );
			m_issueSlots.push_back( index );
			m_issueFields.push_back( 0 );
		}
		if ( !draft.m_iconPath.empty() )
		{
			std::error_code fileError;
			if ( !std::filesystem::is_regular_file( draft.m_iconPath, fileError ) || fileError )
			{
				m_issues.push_back( "Slot " + std::to_string( index + 1 ) + ": The selected HUD icon is missing or inaccessible." );
				m_issueSlots.push_back( index );
				m_issueFields.push_back( 2 );
			}
		}
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::DiscardDraft()
{
	m_draft = m_applied;
	if ( RuntimeDiffers() )
	{
		m_applied = m_live;
		m_draft = m_live;
	}
	m_error.clear();
	m_status = "Draft discarded. Current session equipment is unchanged.";
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::ApplyDraft( PlayerController* controller )
{
	m_error.clear();
	m_status.clear();
	ValidateDraft( controller );
	if ( !controller || !m_hasSession || !m_issues.empty() || !HasChanges() )
	{
		return;
	}
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( !SlotChanged( index ) )
		{
			continue;
		}
		SlotDraft const& applied = m_applied [ index ];
		SlotDraft const& draft = m_draft [ index ];
		bool const equipmentChanged = EquipmentChanged( index );
		bool const autoCastChanged = equipmentChanged || draft.m_autoCastEnabled != applied.m_autoCastEnabled || draft.m_autoTargetRange != applied.m_autoTargetRange;
		SlotDraft const value = GetApplyValue( index );
		bool success = true;
		if ( equipmentChanged )
		{
			ConfiguredAbilityDefinition const* definition = ResolveAbility( value, m_error );
			success = definition && ValidatePlayerAbility( *controller, *definition, m_error ) && controller->EquipAbility( index, definition->m_tag, value.m_displayName, value.m_iconPath, m_error );
		}
		if ( success && autoCastChanged )
		{
			CaptureLive( *controller );
			SlotDraft const currentValue = GetApplyValue( index );
			success = controller->SetAbilityAutoCast( index, value.m_autoCastEnabled, currentValue.m_autoTargetRange, m_error );
		}
		if ( !success )
		{
			if ( m_error.empty() )
			{
				m_error = "The selected skill is no longer loaded.";
			}
			m_error = "Slot " + std::to_string( index + 1 ) + ": " + m_error + " Earlier successful slots remain applied; remaining drafts are retained.";
			CaptureLive( *controller );
			return;
		}
		CaptureLive( *controller );
		m_applied [ index ] = m_live [ index ];
		m_draft [ index ] = m_live [ index ];
	}
	m_applied = m_live;
	m_draft = m_live;
	m_status = "Applied player slot settings for this session.";
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::FocusField( int slotIndex, int fieldIndex )
{
	m_slotIndex = slotIndex;
	m_focusField = fieldIndex;
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::DrawDetails( PlayerController* controller )
{
	if ( !m_hasSession )
	{
		m_focusField = -1;
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Start a run with a living player to edit these fields." );
		return;
	}
	if ( !m_iconsLoaded )
	{
		RefreshIcons();
	}
	SlotDraft& draft = m_draft [ m_slotIndex ];
	SlotDraft const& applied = m_applied [ m_slotIndex ];
	SlotDraft const previous = draft;
	ImGui::PushID( m_controller );
	ImGui::PushID( static_cast< int >( m_actorHandle.GetData() ) );
	ImGui::PushID( m_slotIndex );
	ImGui::Text( "Slot %d", m_slotIndex + 1 );
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Apply updates modified session fields. Other live fields and the slot's input key are preserved." );
	ImGui::PushID( "Skill" );
	if ( DrawFieldTitle( "Loaded configured skill", !draft.HasSameAbility( applied ) ) )
	{
		draft.m_abilityAssetId     = applied.m_abilityAssetId;
		draft.m_unmappedAbilityTag = applied.m_unmappedAbilityTag;
	}
	ImGui::SetNextItemWidth( -1.f );
	if ( m_focusField == 0 )
	{
		ImGui::SetKeyboardFocusHere();
		m_focusField = -1;
	}
	if ( ImGui::BeginCombo( "##Ability", nullptr, ImGuiComboFlags_HeightLarge | ImGuiComboFlags_CustomPreview ) )
	{
		std::vector< AbilityChoice > const choices = GetAbilityChoices();
		for ( AbilityChoice const& choice : choices )
		{
			ImGui::PushID( choice.m_assetId.c_str() );
			bool const selected = choice.m_assetId == draft.m_abilityAssetId;
			if ( DrawLiteralSelectable( "###AbilityChoice", choice.m_label, selected ) )
			{
				draft.m_abilityAssetId = choice.m_assetId;
				draft.m_unmappedAbilityTag.clear();
			}
			if ( selected )
			{
				ImGui::SetItemDefaultFocus();
			}
			ImGui::PopID();
		}
		if ( choices.empty() )
		{
			ImGui::TextUnformatted( "No configured skill assets are loaded." );
		}
		ImGui::EndCombo();
	}
	if ( ImGui::BeginComboPreview() )
	{
		std::string const preview = GetAbilityLabel( draft );
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		ImRect const clipRect( drawList->GetClipRectMin(), drawList->GetClipRectMax() );
		ImGui::RenderTextClippedEx( drawList, ImGui::GetCursorScreenPos(), clipRect.Max, preview.c_str(), preview.c_str() + preview.size(), nullptr, ImVec2(), &clipRect );
		ImGui::EndComboPreview();
	}
	ImGui::PopID();
	ImGui::PushID( "Name" );
	if ( DrawFieldTitle( "Display name", draft.m_displayName != applied.m_displayName ) )
	{
		draft.m_displayName = applied.m_displayName;
	}
	std::string displayNameHint;
	if ( draft.m_displayName.empty() )
	{
		SlotDraft const value = GetApplyValue( m_slotIndex );
		displayNameHint = value.m_displayName;
		if ( displayNameHint.empty() && !value.m_abilityAssetId.empty() )
		{
			std::string error;
			ConfiguredAbilityDefinition const* definition = ResolveAbility( value, error );
			if ( definition && !definition->RequiresDyingSource() )
			{
				displayNameHint = GameplayTagManager::Get().GetTagName( definition->m_tag );
			}
		}
	}
	std::vector<char> displayName( std::max<std::size_t>( 256, draft.m_displayName.size() + 1 ), '\0' );
	std::copy( draft.m_displayName.begin(), draft.m_displayName.end(), displayName.begin() );
	ImGui::SetNextItemWidth( -1.f );
	if ( m_focusField == 1 )
	{
		ImGui::SetKeyboardFocusHere();
		m_focusField = -1;
	}
	ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
	if ( ImGui::InputTextWithHint( "##DisplayName", displayNameHint.c_str(), displayName.data(), displayName.size(), ImGuiInputTextFlags_CallbackResize, ResizeDisplayName, &displayName ) )
	{
		draft.m_displayName = displayName.data();
	}
	ImGui::PopItemFlag();
	ImGui::PopID();
	ImGui::PushID( "Icon" );
	if ( DrawFieldTitle( "Gameplay HUD icon path", draft.m_iconPath != applied.m_iconPath ) )
	{
		draft.m_iconPath = applied.m_iconPath;
	}
	ImGui::SetNextItemWidth( -1.f );
	if ( m_focusField == 2 )
	{
		ImGui::SetKeyboardFocusHere();
		m_focusField = -1;
	}
	if ( ImGui::BeginCombo( "##IconPath", draft.m_iconPath.empty() ? "No icon" : draft.m_iconPath.c_str(), ImGuiComboFlags_HeightLarge ) )
	{
		if ( ImGui::Selectable( "No icon", draft.m_iconPath.empty() ) )
		{
			draft.m_iconPath.clear();
		}
		for ( std::string const& path : m_icons )
		{
			bool const selected = path == draft.m_iconPath;
			if ( ImGui::Selectable( path.c_str(), selected ) )
			{
				draft.m_iconPath = path;
			}
			if ( selected )
			{
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	if ( ImGui::SmallButton( "Refresh icon paths" ) )
	{
		RefreshIcons();
	}
	ImGui::PopID();
	ImGui::PushID( "CastMode" );
	if ( DrawFieldTitle( "Cast mode", draft.m_autoCastEnabled != applied.m_autoCastEnabled ) )
	{
		draft.m_autoCastEnabled = applied.m_autoCastEnabled;
	}
	ImGui::SetNextItemWidth( -1.f );
	if ( m_focusField == 3 )
	{
		ImGui::SetKeyboardFocusHere();
		m_focusField = -1;
	}
	bool const allowsAutoCast = AllowsSlotAutoCast( *m_abilityAssets, draft.m_abilityAssetId, draft.m_unmappedAbilityTag );
	char const* castMode = GetSlotCastModeLabel( *m_abilityAssets, draft.m_abilityAssetId, draft.m_unmappedAbilityTag, draft.m_autoCastEnabled );
	if ( ImGui::BeginCombo( "##CastMode", castMode ) )
	{
		ImGui::BeginDisabled( !allowsAutoCast );
		if ( ImGui::Selectable( "Auto", allowsAutoCast && draft.m_autoCastEnabled ) )
		{
			draft.m_autoCastEnabled = true;
		}
		ImGui::EndDisabled();
		if ( ImGui::Selectable( "Manual", !allowsAutoCast || !draft.m_autoCastEnabled ) )
		{
			draft.m_autoCastEnabled = false;
		}
		ImGui::EndCombo();
	}
	ImGui::PopID();
	ImGui::PushID( "TargetRange" );
	if ( DrawFieldTitle( "Target range (m)", draft.m_autoTargetRange != applied.m_autoTargetRange ) )
	{
		draft.m_autoTargetRange = applied.m_autoTargetRange;
	}
	ImGui::SetNextItemWidth( -1.f );
	if ( m_focusField == 4 )
	{
		ImGui::SetKeyboardFocusHere();
		m_focusField = -1;
	}
	ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputScalar, true );
	ImGui::InputFloat( "##TargetRange", &draft.m_autoTargetRange, 0.f, 0.f, "%.2f" );
	ImGui::PopItemFlag();
	ImGui::PopID();
	ImGui::PopID();
	ImGui::PopID();
	ImGui::PopID();
	if ( !previous.HasSameAbility( draft ) || previous.m_displayName != draft.m_displayName || previous.m_iconPath != draft.m_iconPath || previous.m_autoCastEnabled != draft.m_autoCastEnabled || previous.m_autoTargetRange != draft.m_autoTargetRange )
	{
		m_error.clear();
		m_status.clear();
	}
	ValidateDraft( controller );
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::DrawChanges()
{
	if ( RuntimeDiffers() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, "The current player changed after this draft began. Applied and Draft remain separate; Runtime shows the live values." );
	}
	if ( GetChangeCount() == 0 )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "No session differences." );
		return;
	}
	if ( !ImGui::BeginTable( "EquipmentChanges", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp ) )
	{
		return;
	}
	ImGui::TableSetupColumn( "Field" );
	ImGui::TableSetupColumn( "Applied" );
	ImGui::TableSetupColumn( "Draft" );
	ImGui::TableSetupColumn( "Game" );
	ImGui::TableHeadersRow();
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		SlotDraft const& applied = m_applied [ index ];
		SlotDraft const& draft   = m_draft [ index ];
		SlotDraft const& live    = m_live [ index ];
		if ( !applied.HasSameAbility( draft ) || !draft.HasSameAbility( live ) )
		{
			DrawChangeRow( index, 0, GetAbilityLabel( applied ), GetAbilityLabel( draft ), GetAbilityLabel( live ) );
		}
		if ( applied.m_displayName != draft.m_displayName || draft.m_displayName != live.m_displayName )
		{
			DrawChangeRow( index, 1, applied.m_displayName, draft.m_displayName, live.m_displayName );
		}
		if ( applied.m_iconPath != draft.m_iconPath || draft.m_iconPath != live.m_iconPath )
		{
			DrawChangeRow( index, 2, applied.m_iconPath, draft.m_iconPath, live.m_iconPath );
		}
		if ( applied.m_autoCastEnabled != draft.m_autoCastEnabled || draft.m_autoCastEnabled != live.m_autoCastEnabled )
		{
			DrawChangeRow( index, 3,
				GetSlotCastModeLabel( *m_abilityAssets, applied.m_abilityAssetId, applied.m_unmappedAbilityTag, applied.m_autoCastEnabled ),
				GetSlotCastModeLabel( *m_abilityAssets, draft.m_abilityAssetId, draft.m_unmappedAbilityTag, draft.m_autoCastEnabled ),
				GetSlotCastModeLabel( *m_abilityAssets, live.m_abilityAssetId, live.m_unmappedAbilityTag, live.m_autoCastEnabled ) );
		}
		if ( applied.m_autoTargetRange != draft.m_autoTargetRange || draft.m_autoTargetRange != live.m_autoTargetRange )
		{
			DrawChangeRow( index, 4, Stringf( "%.2f", applied.m_autoTargetRange ), Stringf( "%.2f", draft.m_autoTargetRange ), Stringf( "%.2f", live.m_autoTargetRange ) );
		}
	}
	ImGui::EndTable();
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::DrawChangeRow( int slotIndex, int fieldIndex, std::string const& applied, std::string const& draft, std::string const& live )
{
	char const* fieldNames [] = { "Skill", "Display name", "HUD icon path", "Cast mode", "Target range (m)" };
	ImGui::PushID( slotIndex * 5 + fieldIndex );
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex( 0 );
	std::string const label = "Slot " + std::to_string( slotIndex + 1 ) + " / " + fieldNames [ fieldIndex ];
	if ( ImGui::Selectable( label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns ) )
	{
		FocusField( slotIndex, fieldIndex );
	}
	ImGui::TableSetColumnIndex( 1 );
	ImGui::TextWrapped( "%s", DisplayValue( applied ) );
	ImGui::TableSetColumnIndex( 2 );
	ImGui::TextWrapped( "%s", DisplayValue( draft ) );
	ImGui::TableSetColumnIndex( 3 );
	ImGui::TextWrapped( "%s", DisplayValue( live ) );
	ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::DrawRuntime( PlayerController* controller )
{
	if ( !controller )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "No current player controller." );
		return;
	}
	CaptureLive( *controller );
	ImGui::Text( "Player handle: %u", m_actorHandle.GetData() );
	ImGui::Text( "Session: %s", m_hasSession ? "Living player" : "Unavailable or dead player" );
	if ( ImGui::BeginTable( "EquipmentRuntime", 6, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp ) )
	{
		ImGui::TableSetupColumn( "Slot" );
		ImGui::TableSetupColumn( "Current skill" );
		ImGui::TableSetupColumn( "Current display name" );
		ImGui::TableSetupColumn( "Current HUD icon path" );
		ImGui::TableSetupColumn( "Current cast mode" );
		ImGui::TableSetupColumn( "Target range (m)" );
		ImGui::TableHeadersRow();
		for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::Text( "%d", index + 1 );
			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextWrapped( "%s", GetAbilityLabel( m_live [ index ] ).c_str() );
			ImGui::TableSetColumnIndex( 2 );
			ImGui::TextWrapped( "%s", DisplayValue( m_live [ index ].m_displayName ) );
			ImGui::TableSetColumnIndex( 3 );
			ImGui::TextWrapped( "%s", DisplayValue( m_live [ index ].m_iconPath ) );
			ImGui::TableSetColumnIndex( 4 );
			SlotDraft const& live = m_live [ index ];
			ImGui::TextUnformatted( GetSlotCastModeLabel( *m_abilityAssets, live.m_abilityAssetId, live.m_unmappedAbilityTag, live.m_autoCastEnabled ) );
			ImGui::TableSetColumnIndex( 5 );
			ImGui::Text( "%.2f", m_live [ index ].m_autoTargetRange );
		}
		ImGui::EndTable();
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::DrawRegion( DesignerWorkspaceRegion region, PlayerController* controller )
{
	if ( !m_synchronized )
	{
		Synchronize( controller );
		m_synchronized = true;
	}
	switch ( region )
	{
		case DesignerWorkspaceRegion::ObjectPicker:
		{
			char const* slots [] = { "Player / Slot 1", "Player / Slot 2", "Player / Slot 3", "Player / Slot 4" };
			ImGui::SetNextItemWidth( 220.f );
			if ( ImGui::Combo( "##PlayerSessionObject", &m_slotIndex, slots, IM_ARRAYSIZE( slots ) ) )
			{
				m_focusField = -1;
			}
			break;
		}
		case DesignerWorkspaceRegion::Actions:
			ImGui::BeginDisabled( !m_hasSession || !HasChanges() || !m_issues.empty() );
			m_applyRequested = DesignerUI::PrimaryButton( "Apply" );
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled( !HasChanges() );
			m_discardRequested = ImGui::Button( "Discard" );
			ImGui::EndDisabled();
			break;
		case DesignerWorkspaceRegion::Structure:
			if ( ImGui::TreeNodeEx( "Current player", ImGuiTreeNodeFlags_DefaultOpen ) )
			{
				for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
				{
					std::string const label = "Slot " + std::to_string( index + 1 ) + ( SlotChanged( index ) ? " *" : "" );
					if ( ImGui::Selectable( label.c_str(), m_slotIndex == index ) )
					{
						FocusField( index, 0 );
					}
				}
				ImGui::TreePop();
			}
			break;
		case DesignerWorkspaceRegion::Composition:
		{
			SlotDraft const& draft = m_draft [ m_slotIndex ];
			ImGui::Text( "Slot %d", m_slotIndex + 1 );
			if ( DrawLiteralSelectable( "###SkillRelationship", "Skill: " + GetAbilityLabel( draft ) ) )
			{
				FocusField( m_slotIndex, 0 );
			}
			if ( DrawLiteralSelectable( "###DisplayNameRelationship", "Display name: " + std::string( DisplayValue( draft.m_displayName ) ) ) )
			{
				FocusField( m_slotIndex, 1 );
			}
			if ( DrawLiteralSelectable( "###HudIconRelationship", "HUD icon: " + std::string( DisplayValue( draft.m_iconPath ) ) ) )
			{
				FocusField( m_slotIndex, 2 );
			}
			char const* castMode = GetSlotCastModeLabel( *m_abilityAssets, draft.m_abilityAssetId, draft.m_unmappedAbilityTag, draft.m_autoCastEnabled );
			if ( DrawLiteralSelectable( "###CastModeRelationship", std::string( "Cast mode: " ) + castMode ) )
			{
				FocusField( m_slotIndex, 3 );
			}
			if ( DrawLiteralSelectable( "###TargetRangeRelationship", Stringf( "Target range: %.2f m", draft.m_autoTargetRange ) ) )
			{
				FocusField( m_slotIndex, 4 );
			}
			if ( RuntimeDiffers() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Runtime changed while this draft was open. Apply updates modified fields; review current values in Runtime." );
			}
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Select a relationship to focus its field in Details." );
			break;
		}
		case DesignerWorkspaceRegion::Details:
			DrawDetails( controller );
			break;
		case DesignerWorkspaceRegion::Changes:
			DrawChanges();
			break;
		case DesignerWorkspaceRegion::Issues:
			for ( size_t index = 0; index < m_issues.size(); ++index )
			{
				ImGui::PushID( static_cast< int >( index ) );
				if ( ImGui::Selectable( m_issues [ index ].c_str() ) && m_issueSlots [ index ] >= 0 )
				{
					FocusField( m_issueSlots [ index ], m_issueFields [ index ] );
				}
				ImGui::PopID();
			}
			if ( !m_error.empty() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
			}
			if ( !m_iconError.empty() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, m_iconError.c_str() );
			}
			if ( GetIssueCount() == 0 )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Success, "No equipment issues." );
			}
			break;
		case DesignerWorkspaceRegion::Runtime:
			DrawRuntime( controller );
			break;
		case DesignerWorkspaceRegion::Status:
			if ( !m_error.empty() )
			{
				DesignerUI::Text( DesignerUI::Tone::Error, m_error.c_str() );
			}
			else if ( !m_status.empty() )
			{
				DesignerUI::Text( DesignerUI::Tone::Success, m_status.c_str() );
			}
			else
			{
				ImGui::Text( "Session only | %d changed fields | %d issues", GetChangeCount(), GetIssueCount() );
			}
			break;
		case DesignerWorkspaceRegion::XML:
			break;
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::EndFrame( PlayerController* controller )
{
	Synchronize( controller );
	if ( m_discardRequested )
	{
		DiscardDraft();
	}
	else if ( m_applyRequested )
	{
		ApplyDraft( controller );
	}
	ValidateDraft( controller );
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityEquipmentPanel::Draw( PlayerController* controller )
{
	BeginFrame();
	DrawRegion( DesignerWorkspaceRegion::ObjectPicker, controller );
	DrawRegion( DesignerWorkspaceRegion::Actions, controller );
	DrawRegion( DesignerWorkspaceRegion::Details, controller );
	DrawRegion( DesignerWorkspaceRegion::Status, controller );
	EndFrame( controller );
}
