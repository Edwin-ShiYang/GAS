#include "Game/DesignerKeyBindingsPanel.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/Character.hpp"
#include "Game/GameCommon.hpp"
#include "Game/PlayerController.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/Input/InputSystem.hpp"
#include "ThirdParty/imGUI/imgui.h"

namespace
{
	char const* GetAbilityKeyLabel( unsigned char keyCode )
	{
		if ( keyCode == 0 )
		{
			return "Unbound";
		}
		if ( keyCode >= 'A' && keyCode <= 'Z' )
		{
			return ImGui::GetKeyName( static_cast< ImGuiKey >( ImGuiKey_A + keyCode - 'A' ) );
		}
		if ( keyCode >= '0' && keyCode <= '9' )
		{
			return ImGui::GetKeyName( static_cast< ImGuiKey >( ImGuiKey_0 + keyCode - '0' ) );
		}
		return keyCode == KEYCODE_SPACE ? "Space" : "Unsupported key";
	}

	bool IsReservedKey( unsigned char keyCode )
	{
		return keyCode == 'O' || keyCode == 'P' || keyCode == 'T';
	}

	bool IsPlayerAvailable( PlayerController const* controller )
	{
		Character* character = controller ? dynamic_cast< Character* >( controller->GetPossessedActor() ) : nullptr;
		AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;
		return character && asc && !character->IsDead() && asc->GetNumericAttribute( GameAttributes::Health ) > 0.f;
	}

	char const* GetSkillName( PlayerAbilityBinding const& binding )
	{
		return binding.m_displayName.empty() ? "Unnamed skill" : binding.m_displayName.c_str();
	}
}

void DesignerKeyBindingsPanel::BeginFrame()
{
	m_synchronized = false;
	m_applyRequested = false;
	m_discardRequested = false;
}

void DesignerKeyBindingsPanel::CaptureLive( PlayerController const& controller )
{
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		m_live [ index ] = controller.GetAbilityBindings() [ index ].m_keyCode;
	}
}

void DesignerKeyBindingsPanel::Synchronize( PlayerController* controller )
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
		m_focusKey = false;
		m_applyRequested = false;
		m_discardRequested = false;
	}
	m_controller = controller;
	m_game = game;
	m_actorHandle = actorHandle;
	m_hasSession = available;
	ValidateDraft();
}

int DesignerKeyBindingsPanel::GetChangeCount() const
{
	int count = 0;
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		count += m_draft [ index ] != m_applied [ index ] || m_draft [ index ] != m_live [ index ] ? 1 : 0;
	}
	return count;
}

bool DesignerKeyBindingsPanel::HasChanges() const
{
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( m_draft [ index ] != m_applied [ index ] )
		{
			return true;
		}
	}
	return false;
}

bool DesignerKeyBindingsPanel::WantsDetailsFocus() const
{
	return m_focusKey;
}

int DesignerKeyBindingsPanel::GetIssueCount() const
{
	return static_cast< int >( m_issues.size() ) + ( m_error.empty() ? 0 : 1 );
}

std::string DesignerKeyBindingsPanel::GetObjectName() const
{
	return m_hasSession ? "Input / Slot " + std::to_string( m_slotIndex + 1 ) : "Input / No active session";
}

bool DesignerKeyBindingsPanel::RuntimeDiffers() const
{
	return m_live != m_applied;
}

std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > DesignerKeyBindingsPanel::GetApplyKeys() const
{
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > keys = m_live;
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( m_draft [ index ] != m_applied [ index ] )
		{
			keys [ index ] = m_draft [ index ];
		}
	}
	return keys;
}

void DesignerKeyBindingsPanel::ValidateDraft()
{
	m_issues.clear();
	m_issueSlots.clear();
	if ( !m_hasSession )
	{
		m_issues.push_back( "Start a run with a living player to edit session keys." );
		m_issueSlots.push_back( -1 );
		return;
	}
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > const keys = GetApplyKeys();
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		unsigned char const key = keys [ index ];
		bool const supported = key == 0 || key == KEYCODE_SPACE || ( key >= 'A' && key <= 'Z' ) || ( key >= '0' && key <= '9' );
		std::string error;
		if ( !supported )
		{
			error = "Choose a letter, digit, or Space.";
		}
		else if ( IsReservedKey( key ) )
		{
			error = "O, P and T are reserved for time controls.";
		}
		else if ( key != 0 )
		{
			for ( int other = 0; other < index; ++other )
			{
				if ( key == keys [ other ] )
				{
					error = "Applying these edits would assign key " + std::string( GetAbilityKeyLabel( key ) ) + " to both this slot and slot " + std::to_string( other + 1 ) + ".";
					break;
				}
			}
		}
		if ( !error.empty() )
		{
			m_issues.push_back( "Slot " + std::to_string( index + 1 ) + ": " + error );
			m_issueSlots.push_back( index );
		}
	}
}

bool DesignerKeyBindingsPanel::RestoreRuntime( PlayerController& controller, std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > const& keys )
{
	std::string error;
	bool restored = true;
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( !controller.SetAbilityKey( index, 0, error ) )
		{
			restored = false;
		}
	}
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( !controller.SetAbilityKey( index, keys [ index ], error ) )
		{
			restored = false;
		}
	}
	CaptureLive( controller );
	return restored && m_live == keys;
}

void DesignerKeyBindingsPanel::ApplyDraft( PlayerController* controller )
{
	m_error.clear();
	m_status.clear();
	ValidateDraft();
	if ( !controller || !m_hasSession || !m_issues.empty() || !HasChanges() )
	{
		return;
	}
	CaptureLive( *controller );
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > const before = m_live;
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > const desired = GetApplyKeys();
	std::string error;
	bool applied = true;
	for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
	{
		if ( before [ index ] != desired [ index ] && !controller->SetAbilityKey( index, 0, error ) )
		{
			applied = false;
			break;
		}
	}
	if ( applied )
	{
		for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
		{
			if ( controller->GetAbilityBindings() [ index ].m_keyCode != desired [ index ] && !controller->SetAbilityKey( index, desired [ index ], error ) )
			{
				applied = false;
				break;
			}
		}
	}
	if ( !applied )
	{
		bool const restored = RestoreRuntime( *controller, before );
		m_error = "Input Apply failed: " + error + ( restored ? " Previous keys were restored; draft retained." : " Previous keys could not be fully restored. Review Runtime; draft retained." );
		return;
	}
	CaptureLive( *controller );
	m_applied = m_live;
	m_draft = m_live;
	m_status = "Applied ability keys for this session.";
}

void DesignerKeyBindingsPanel::DiscardDraft()
{
	m_draft = m_applied;
	if ( RuntimeDiffers() )
	{
		m_applied = m_live;
		m_draft = m_live;
	}
	m_error.clear();
	m_status = "Draft discarded. Current session keys are unchanged.";
}

void DesignerKeyBindingsPanel::DrawDetails( PlayerController* controller )
{
	if ( !m_hasSession || !controller )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Start a run with a living player to edit these fields." );
		return;
	}
	PlayerAbilityBinding const& binding = controller->GetAbilityBindings() [ m_slotIndex ];
	ImGui::PushID( m_controller );
	ImGui::PushID( static_cast< int >( m_actorHandle.GetData() ) );
	ImGui::PushID( m_slotIndex );
	ImGui::Text( "Slot %d / %s", m_slotIndex + 1, GetSkillName( binding ) );
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Apply updates modified keys. O, P and T are reserved for time controls." );
	bool const changed = m_draft [ m_slotIndex ] != m_applied [ m_slotIndex ];
	unsigned char const previous = m_draft [ m_slotIndex ];
	ImGui::Text( "Ability key%s", changed ? " *" : "" );
	if ( changed )
	{
		ImGui::SameLine();
		if ( ImGui::SmallButton( "Reset to Applied" ) )
		{
			m_draft [ m_slotIndex ] = m_applied [ m_slotIndex ];
		}
	}
	ImGui::SetNextItemWidth( -1.f );
	if ( m_focusKey )
	{
		ImGui::SetKeyboardFocusHere();
		m_focusKey = false;
	}
	if ( ImGui::BeginCombo( "##DraftAbilityKey", GetAbilityKeyLabel( m_draft [ m_slotIndex ] ), ImGuiComboFlags_HeightLarge ) )
	{
		char const keys [] = "1234567890ABCDEFGHIJKLMNOPQRSTUVWXYZ";
		for ( int option = 0; option < static_cast< int >( sizeof( keys ) ) + 1; ++option )
		{
			unsigned char const key = option == 0 ? 0 : option == static_cast< int >( sizeof( keys ) ) ? KEYCODE_SPACE : static_cast< unsigned char >( keys [ option - 1 ] );
			bool const selected = m_draft [ m_slotIndex ] == key;
			ImGui::BeginDisabled( IsReservedKey( key ) );
			if ( ImGui::Selectable( GetAbilityKeyLabel( key ), selected ) )
			{
				m_draft [ m_slotIndex ] = key;
			}
			if ( selected )
			{
				ImGui::SetItemDefaultFocus();
			}
			ImGui::EndDisabled();
		}
		ImGui::EndCombo();
	}
	if ( previous != m_draft [ m_slotIndex ] )
	{
		m_error.clear();
		m_status.clear();
	}
	ImGui::Text( "Applied: %s", GetAbilityKeyLabel( m_applied [ m_slotIndex ] ) );
	ImGui::Text( "Current runtime: %s", GetAbilityKeyLabel( m_live [ m_slotIndex ] ) );
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, "In FreeFly, WASD moves the camera. Those keys cast skills in TopDown." );
	ImGui::PopID();
	ImGui::PopID();
	ImGui::PopID();
	ValidateDraft();
}

void DesignerKeyBindingsPanel::DrawChanges()
{
	if ( RuntimeDiffers() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Current keys changed after this draft began. Applied and Draft remain separate; Runtime shows the live assignments." );
	}
	if ( GetChangeCount() == 0 )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "No session differences." );
		return;
	}
	if ( ImGui::BeginTable( "InputChanges", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp ) )
	{
		ImGui::TableSetupColumn( "Field" );
		ImGui::TableSetupColumn( "Applied" );
		ImGui::TableSetupColumn( "Draft" );
		ImGui::TableSetupColumn( "Game" );
		ImGui::TableHeadersRow();
		for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
		{
			if ( m_applied [ index ] == m_draft [ index ] && m_draft [ index ] == m_live [ index ] )
			{
				continue;
			}
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			std::string const label = "Slot " + std::to_string( index + 1 ) + " / Ability key";
			if ( ImGui::Selectable( label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns ) )
			{
				m_slotIndex = index;
				m_focusKey = true;
			}
			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextUnformatted( GetAbilityKeyLabel( m_applied [ index ] ) );
			ImGui::TableSetColumnIndex( 2 );
			ImGui::TextUnformatted( GetAbilityKeyLabel( m_draft [ index ] ) );
			ImGui::TableSetColumnIndex( 3 );
			ImGui::TextUnformatted( GetAbilityKeyLabel( m_live [ index ] ) );
		}
		ImGui::EndTable();
	}
}

void DesignerKeyBindingsPanel::DrawRuntime( PlayerController* controller )
{
	if ( !controller )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "No current player controller." );
		return;
	}
	CaptureLive( *controller );
	ImGui::Text( "Player handle: %u", m_actorHandle.GetData() );
	ImGui::Text( "Session: %s", m_hasSession ? "Living player" : "Unavailable or dead player" );
	if ( ImGui::BeginTable( "InputRuntime", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp ) )
	{
		ImGui::TableSetupColumn( "Slot" );
		ImGui::TableSetupColumn( "Current skill" );
		ImGui::TableSetupColumn( "Current key" );
		ImGui::TableHeadersRow();
		for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::Text( "%d", index + 1 );
			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextWrapped( "%s", GetSkillName( controller->GetAbilityBindings() [ index ] ) );
			ImGui::TableSetColumnIndex( 2 );
			ImGui::TextUnformatted( GetAbilityKeyLabel( m_live [ index ] ) );
		}
		ImGui::EndTable();
	}
}

void DesignerKeyBindingsPanel::DrawRegion( DesignerWorkspaceRegion region, PlayerController* controller )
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
			char const* slots [] = { "Input / Slot 1", "Input / Slot 2", "Input / Slot 3", "Input / Slot 4" };
			ImGui::SetNextItemWidth( 220.f );
			if ( ImGui::Combo( "##InputSessionObject", &m_slotIndex, slots, IM_ARRAYSIZE( slots ) ) )
			{
				m_focusKey = false;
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
			if ( ImGui::TreeNodeEx( "Ability keys", ImGuiTreeNodeFlags_DefaultOpen ) )
			{
				for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
				{
					std::string const label = "Slot " + std::to_string( index + 1 ) + " / " + GetAbilityKeyLabel( m_draft [ index ] ) + ( m_draft [ index ] != m_applied [ index ] ? " *" : "" );
					if ( ImGui::Selectable( label.c_str(), m_slotIndex == index ) )
					{
						m_slotIndex = index;
						m_focusKey = true;
					}
				}
				ImGui::TreePop();
			}
			break;
		case DesignerWorkspaceRegion::Composition:
			ImGui::Text( "Slot %d", m_slotIndex + 1 );
			if ( controller )
			{
				ImGui::TextWrapped( "Current skill: %s", GetSkillName( controller->GetAbilityBindings() [ m_slotIndex ] ) );
			}
			if ( ImGui::Selectable( ( "Draft key: " + std::string( GetAbilityKeyLabel( m_draft [ m_slotIndex ] ) ) ).c_str() ) )
			{
				m_focusKey = true;
			}
			ImGui::Text( "Applied key: %s", GetAbilityKeyLabel( m_applied [ m_slotIndex ] ) );
			ImGui::Text( "Current runtime key: %s", GetAbilityKeyLabel( m_live [ m_slotIndex ] ) );
			if ( RuntimeDiffers() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Runtime changed while this draft was open. Apply updates modified keys; review current values in Runtime." );
			}
			break;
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
					m_slotIndex = m_issueSlots [ index ];
					m_focusKey = true;
				}
				ImGui::PopID();
			}
			if ( !m_error.empty() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
			}
			if ( GetIssueCount() == 0 )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Success, "No input issues." );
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

void DesignerKeyBindingsPanel::EndFrame( PlayerController* controller )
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
	ValidateDraft();
}

void DesignerKeyBindingsPanel::Draw( PlayerController* controller )
{
	BeginFrame();
	DrawRegion( DesignerWorkspaceRegion::ObjectPicker, controller );
	DrawRegion( DesignerWorkspaceRegion::Actions, controller );
	DrawRegion( DesignerWorkspaceRegion::Details, controller );
	DrawRegion( DesignerWorkspaceRegion::Status, controller );
	EndFrame( controller );
}
