#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerEnemyLoadoutPanel.hpp"
#include "Game/DesignerUI.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "ThirdParty/imGUI/imgui.h"
#include "ThirdParty/imGUI/imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <system_error>
#include <string>

namespace
{
	struct AIFieldDescription
	{
		char const* m_label;
		char const* m_hint;
		float DesignerEnemyAISettings::* m_value;
	};

	AIFieldDescription const AI_FIELDS [] = {
		{ "Sight radius (m)", "Distance at which an enemy first detects the player.", &DesignerEnemyAISettings::m_sightRadius },
		{ "Attack range (m)", "The skill's usable range can further limit this distance.", &DesignerEnemyAISettings::m_attackRange },
		{ "Combat distance (m)", "Preferred stopping distance. Zero uses the attack range.", &DesignerEnemyAISettings::m_combatDistance },
		{ "Resume distance (m)", "Distance at which pursuit resumes. Zero uses the attack range.", &DesignerEnemyAISettings::m_resumeDistance },
		{ "Slowdown distance (m)", "Distance over which approach slows. Zero disables approach slowdown.", &DesignerEnemyAISettings::m_slowdownDistance },
		{ "Turn speed (deg/s)", "Maximum AI turn speed. Zero disables AI turning.", &DesignerEnemyAISettings::m_turnSpeed }
	};

	//-----------------------------------------------------------------------------------------------
	bool ParseAINumber( char const* text, float& value )
	{
		if ( !text ) return false;
		char const* begin = text;
		char const* end = text + std::strlen( text );
		while ( begin < end && std::isspace( static_cast< unsigned char >( *begin ) ) ) ++begin;
		while ( end > begin && std::isspace( static_cast< unsigned char >( end [ -1 ] ) ) ) --end;
		if ( begin < end && *begin == '+' )
		{
			++begin;
			if ( begin == end || *begin == '+' || *begin == '-' ) return false;
		}
		float candidate = 0.f;
		auto const result = std::from_chars( begin, end, candidate );
		if ( result.ec != std::errc() || result.ptr != end || !std::isfinite( candidate ) || candidate < 0.f ) return false;
		value = candidate;
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	std::string FormatAIValue( float value )
	{
		char buffer [ 64 ] = {};
		auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
		return result.ec == std::errc() ? std::string( buffer, result.ptr ) : "Invalid";
	}

	//-----------------------------------------------------------------------------------------------
	bool MatchesFilter( std::string const& text, char const* filter )
	{
		std::string normalizedText = text;
		std::string normalizedFilter = filter;
		for ( char& value : normalizedText )
		{
			value = static_cast< char >( std::tolower( static_cast< unsigned char >( value ) ) );
		}
		for ( char& value : normalizedFilter )
		{
			value = static_cast< char >( std::tolower( static_cast< unsigned char >( value ) ) );
		}
		return normalizedText.find( normalizedFilter ) != std::string::npos;
	}

	//-----------------------------------------------------------------------------------------------
	void NextToolbarButton( char const* label )
	{
		ImGuiStyle const& style = ImGui::GetStyle();
		float const width = ImGui::CalcTextSize( label ).x + style.FramePadding.x * 2.f;
		float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		if ( ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right )
		{
			ImGui::SameLine();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawHint( char const* reason )
	{
		if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
		{
			ImGui::SetTooltip( "%s", reason );
		}
	}

	//-----------------------------------------------------------------------------------------------
	AbilitySystemComponentDefinition const* FindASC( std::string const& name )
	{
		for ( AbilitySystemComponentDefinition const* definition : AbilitySystemComponentDefinition::s_definitions )
		{
			if ( definition && definition->m_name == name )
			{
				return definition;
			}
		}
		return nullptr;
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawAbilityChoice( DesignerEnemyAbilityChoice const& choice, bool selected )
	{
		ImGuiWindow const& window = *ImGui::GetCurrentWindowRead();
		ImVec2 const position( window.DC.CursorPos.x, window.DC.CursorPos.y + window.DC.CurrLineTextBaseOffset );
		char const* const labelBegin = choice.m_label.c_str();
		char const* const labelEnd   = labelBegin + choice.m_label.size();
		ImVec2 const labelSize       = ImGui::CalcTextSize( labelBegin, labelEnd );
		bool const pressed           = ImGui::Selectable( "###PrimaryAbilityChoice", selected, ImGuiSelectableFlags_SpanAvailWidth, labelSize );
		if ( ImGui::IsItemVisible() )
		{
			ImVec2 const textMax( window.WorkRect.Max.x, position.y + labelSize.y );
			ImGui::RenderTextClippedEx( window.DrawList, position, textMax, labelBegin, labelEnd, &labelSize, ImGui::GetStyle().SelectableTextAlign );
		}
		return pressed;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawASCGrants( std::string const& name )
	{
		AbilitySystemComponentDefinition const* definition = FindASC( name );
		if ( !definition )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "The ASC definition is unavailable." );
			return;
		}
		DesignerUI::SectionTitle( "Authored ability grants" );
		int count = 0;
		for ( GrantedAbilityDefinition const& grant : definition->m_grantedAbilityDefs )
		{
			if ( grant.m_abilityDef )
			{
				std::string const abilityName = GameplayTagManager::Get().GetTagName( grant.m_abilityDef->m_tag );
				ImGui::BulletText( "%s", abilityName.c_str() );
				++count;
			}
		}
		if ( count == 0 )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No authored ability grants." );
		}
	}
}

//-----------------------------------------------------------------------------------------------
DesignerEnemyLoadoutPanel::DesignerEnemyLoadoutPanel( AbilityAssetLibrary const& assets )
	: m_document( assets )
{
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutPanel::HasChanges() const
{
	return m_document.IsModified() || HasRejectedAIInput();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::RefreshCounts()
{
	m_issueCount = m_validationError.empty() ? 0 : 1;
	if ( !m_editValidationError.empty() && m_editValidationError != m_validationError ) ++m_issueCount;
	if ( !m_error.empty() && m_error != m_validationError && m_error != m_editValidationError ) ++m_issueCount;
	for ( AINumberEdit const& edit : m_aiNumberEdits )
	{
		if ( !edit.m_error.empty() ) ++m_issueCount;
	}
	m_changeCount = 0;
	if ( !m_document.HasSelection() ) return;
	if ( m_document.IsPrimaryModified() || ( m_hasSession && !m_document.MatchesRuntime() ) ) ++m_changeCount;
	DesignerEnemyAISettings const& saved = m_document.m_entries [ m_document.m_selected ].m_savedAISettings;
	DesignerEnemyAISettings loaded;
	bool const loadedAvailable = m_document.TryGetRuntimeAISettings( loaded );
	for ( int field = 0; field < 6; ++field )
	{
		auto const member = AI_FIELDS [ field ].m_value;
		if ( m_document.m_aiSettings.*member != saved.*member || ( loadedAvailable && saved.*member != loaded.*member ) || !m_aiNumberEdits [ field ].m_error.empty() ) ++m_changeCount;
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::Load()
{
	m_loadAttempted = true;
	m_status.clear();
	m_error.clear();
	if ( m_document.Load( m_error ) )
	{
		SynchronizeAIInputs();
		m_status = m_document.RequiresRestart() ? "XML loaded. Restart to load saved AI settings." : "Enemy XML loaded.";
		m_branch = 0;
		m_detailsFocusRequested = true;
		m_focusPrimary = false;
		CheckCompatibility();
	}
	RefreshCounts();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::CheckCompatibility()
{
	m_validationError.clear();
	m_compatible = m_document.HasSelection() && m_document.Validate( m_validationError );
	m_abilityChoices = m_document.GetAbilityChoices();
	CheckEdits();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::CheckEdits()
{
	m_editValidationError.clear();
	bool const valid = m_document.HasSelection() && m_document.ValidateEdits( m_editValidationError );
	m_canSave = valid && !HasRejectedAIInput() && ( !m_document.IsPrimaryModified() || m_compatible );
	RefreshCounts();
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutPanel::HasRejectedAIInput() const
{
	for ( AINumberEdit const& edit : m_aiNumberEdits )
	{
		if ( !edit.m_error.empty() ) return true;
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::SynchronizeAIInput( int field )
{
	AINumberEdit& edit = m_aiNumberEdits [ field ];
	std::string const text = FormatAIValue( m_document.m_aiSettings.*AI_FIELDS [ field ].m_value );
	std::copy( text.begin(), text.end(), edit.m_buffer );
	edit.m_buffer [ text.size() ] = '\0';
	edit.m_error.clear();
	++edit.m_generation;
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::SynchronizeAIInputs()
{
	for ( int field = 0; field < 6; ++field ) SynchronizeAIInput( field );
	m_focusAIField = -1;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutPanel::Save()
{
	m_status.clear();
	m_error.clear();
	if ( HasRejectedAIInput() )
	{
		m_error = "Correct the invalid AI input before saving.";
		RefreshCounts();
		return false;
	}
	bool const saved = m_document.Save( m_error );
	if ( saved )
	{
		SynchronizeAIInputs();
		m_status = m_document.RequiresRestart() ? "XML saved. Restart to load AI settings." : "XML saved. Apply primary ability separately.";
	}
	CheckEdits();
	return saved;
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::Discard()
{
	bool const primaryChanged = m_document.IsPrimaryModified();
	m_document.Discard();
	SynchronizeAIInputs();
	m_error.clear();
	m_status = "Draft discarded.";
	if ( primaryChanged ) CheckCompatibility();
	else CheckEdits();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::SelectEnemy( int index )
{
	m_error.clear();
	if ( m_document.Select( index, m_error ) )
	{
		SynchronizeAIInputs();
		m_status.clear();
		m_branch = 0;
		m_detailsFocusRequested = true;
		m_focusPrimary = false;
		CheckCompatibility();
	}
	RefreshCounts();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::CompletePendingAction( bool discard )
{
	Action const action = m_pendingAction;
	int const selection = m_pendingSelection;
	m_pendingAction = Action::None;
	m_pendingSelection = -1;
	if ( action == Action::Reload )
	{
		Load();
	}
	else if ( action == Action::Select )
	{
		if ( discard )
		{
			m_document.Discard();
		}
		SelectEnemy( selection );
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::ProcessAction()
{
	Action const action = m_requestedAction;
	m_requestedAction = Action::None;
	if ( action == Action::Apply )
	{
		m_status.clear();
		m_error.clear();
		if ( !m_hasSession )
		{
			m_error = "No active session.";
		}
		else if ( m_document.Apply( m_error ) )
		{
			m_status = "Applied to future spawns. Existing enemies keep their primary ability.";
		}
		CheckCompatibility();
	}
	else if ( action == Action::Save )
	{
		Save();
	}
	else if ( action == Action::Discard )
	{
		Discard();
	}
	else if ( action == Action::Check )
	{
		m_error.clear();
		CheckCompatibility();
		m_status = m_compatible ? "Compatibility check passed." : "Compatibility check found an issue.";
	}
	else if ( action == Action::Select || action == Action::Reload )
	{
		m_pendingAction = action;
		m_pendingSelection = action == Action::Select ? m_requestedSelection : -1;
		if ( HasChanges() )
		{
			m_confirmRequested = true;
		}
		else
		{
			CompletePendingAction( false );
		}
	}
	m_requestedSelection = -1;
	RefreshCounts();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawActions()
{
	bool const selected = m_document.HasSelection();
	ImGui::BeginDisabled( !m_hasSession || !selected || !m_compatible || m_document.MatchesRuntime() );
	if ( DesignerUI::PrimaryButton( "Apply to Future Spawns" ) )
	{
		m_requestedAction = Action::Apply;
	}
	ImGui::EndDisabled();
	DrawHint( m_hasSession ? "Changes the next-spawn primary only. Existing enemies keep their current ability. Apply checks compatibility again." : "No active session." );
	NextToolbarButton( "Save XML" );
	ImGui::BeginDisabled( !selected || !m_canSave || !HasChanges() );
	if ( ImGui::Button( "Save XML" ) )
	{
		m_requestedAction = Action::Save;
	}
	ImGui::EndDisabled();
	DrawHint( "Saves the selected enemy asset with a backup. AI settings load after restart; primary ability Apply is separate." );
	NextToolbarButton( "Discard" );
	ImGui::BeginDisabled( !HasChanges() );
	if ( ImGui::Button( "Discard" ) )
	{
		m_requestedAction = Action::Discard;
	}
	ImGui::EndDisabled();
	NextToolbarButton( "Reload XML" );
	if ( ImGui::Button( "Reload XML" ) )
	{
		m_requestedAction = Action::Reload;
	}
	NextToolbarButton( "Check Compatibility" );
	ImGui::BeginDisabled( !selected );
	if ( ImGui::Button( "Check Compatibility" ) )
	{
		m_requestedAction = Action::Check;
	}
	ImGui::EndDisabled();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawObjectPicker()
{
	ImGui::SetNextItemWidth( ( std::min ) ( 340.f, ImGui::GetContentRegionAvail().x ) );
	char const* preview = m_document.HasSelection() ? m_document.m_entries [ m_document.m_selected ].m_id.c_str() : "Choose enemy...";
	if ( !ImGui::BeginCombo( "##EnemyObject", preview, ImGuiComboFlags_HeightLarge ) )
	{
		return;
	}
	ImGui::SetNextItemWidth( -1.f );
	ImGui::InputTextWithHint( "##EnemyFilter", "Search enemies...", m_filter, sizeof( m_filter ) );
	int visible = 0;
	for ( int index = 0; index < static_cast< int >( m_document.m_entries.size() ); ++index )
	{
		DesignerEnemyLoadoutEntry const& entry = m_document.m_entries [ index ];
		if ( !MatchesFilter( entry.m_id, m_filter ) )
		{
			continue;
		}
		++visible;
		ImGui::PushID( index );
		if ( ImGui::Selectable( entry.m_id.c_str(), m_document.m_selected == index ) && m_document.m_selected != index )
		{
			m_requestedAction = Action::Select;
			m_requestedSelection = index;
		}
		ImGui::PopID();
	}
	if ( visible == 0 )
	{
		ImGui::TextDisabled( "No matching enemies." );
	}
	ImGui::EndCombo();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawStructure()
{
	if ( !m_document.HasSelection() )
	{
		DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an enemy." );
		return;
	}
	DesignerEnemyLoadoutEntry const& entry = m_document.m_entries [ m_document.m_selected ];
	ImGui::SetNextItemOpen( true, ImGuiCond_Once );
	bool const open = ImGui::TreeNodeEx( entry.m_id.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | ( m_branch == 0 ? ImGuiTreeNodeFlags_Selected : 0 ) );
	if ( ImGui::IsItemClicked() )
	{
		m_branch = 0;
		m_detailsFocusRequested = true;
	}
	if ( open )
	{
		ImGuiTreeNodeFlags const flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
		ImGui::TreeNodeEx( "Primary ability", flags | ( m_branch == 1 ? ImGuiTreeNodeFlags_Selected : 0 ) );
		if ( ImGui::IsItemClicked() )
		{
			m_branch = 1;
			m_detailsFocusRequested = true;
		}
		ImGui::TreeNodeEx( "AI settings", flags | ( m_branch == 3 ? ImGuiTreeNodeFlags_Selected : 0 ) );
		if ( ImGui::IsItemClicked() )
		{
			m_branch = 3;
			m_detailsFocusRequested = true;
		}
		std::string const asc = "ASC: " + entry.m_ascId;
		ImGui::TreeNodeEx( asc.c_str(), flags | ( m_branch == 2 ? ImGuiTreeNodeFlags_Selected : 0 ) );
		if ( ImGui::IsItemClicked() )
		{
			m_branch = 2;
			m_detailsFocusRequested = true;
		}
		ImGui::TreePop();
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawComposition()
{
	if ( !m_document.HasSelection() )
	{
		DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an enemy to inspect its composition." );
		return;
	}
	DesignerEnemyLoadoutEntry const& entry = m_document.m_entries [ m_document.m_selected ];
	DesignerUI::SectionTitle( entry.m_id.c_str() );
	if ( ImGui::Selectable( "Primary ability", m_branch == 1 ) )
	{
		m_branch = 1;
		m_detailsFocusRequested = true;
	}
	DesignerUI::WrappedText( DesignerUI::Tone::Accent, m_document.GetAbilityLabel( m_document.m_primaryAbilityAssetId ).c_str() );
	ImGui::Separator();
	if ( ImGui::Selectable( "AI settings", m_branch == 3 ) )
	{
		m_branch = 3;
		m_detailsFocusRequested = true;
	}
	ImGui::Text( "Sight %s m / Attack %s m", FormatAIValue( m_document.m_aiSettings.m_sightRadius ).c_str(), FormatAIValue( m_document.m_aiSettings.m_attackRange ).c_str() );
	if ( m_document.RequiresRestart() ) DesignerUI::Text( DesignerUI::Tone::Warning, "Saved AI: restart required" );
	ImGui::Separator();
	std::string const asc = "ASC: " + entry.m_ascId;
	if ( ImGui::Selectable( asc.c_str(), m_branch == 2 ) )
	{
		m_branch = 2;
		m_detailsFocusRequested = true;
	}
	DrawASCGrants( entry.m_ascId );
	ImGui::Spacing();
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, "The primary ability is granted on spawn. Authored ASC grants are preserved." );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawDetails()
{
	if ( !m_document.HasSelection() )
	{
		DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an enemy to edit its details." );
		return;
	}
	DesignerEnemyLoadoutEntry const& entry = m_document.m_entries [ m_document.m_selected ];
	DesignerUI::SectionTitle( entry.m_id.c_str() );
	if ( m_branch == 2 )
	{
		ImGui::Text( "ASC: %s", entry.m_ascId.c_str() );
		DrawASCGrants( entry.m_ascId );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "The authored ASC and its grants are read-only." );
		return;
	}
	if ( m_branch != 3 ) DrawPrimaryAbility();
	if ( m_branch != 1 )
	{
		if ( m_branch == 0 ) ImGui::Separator();
		DrawAISettings();
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawPrimaryAbility()
{
	ImGui::TextUnformatted( "Primary ability" );
	if ( m_document.IsPrimaryModified() )
	{
		ImGui::SameLine();
		DesignerUI::Text( DesignerUI::Tone::Warning, "Modified" );
	}
	ImGuiStyle const& style = ImGui::GetStyle();
	float const resetButtonWidth = ImGui::CalcTextSize( "Reset" ).x + style.FramePadding.x * 2.f;
	float const inputWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x - resetButtonWidth - style.ItemSpacing.x );
	ImGui::SetNextItemWidth( inputWidth );
	if ( m_focusPrimary )
	{
		ImGui::SetKeyboardFocusHere();
		ImGui::SetScrollHereY( 0.35f );
		m_focusPrimary = false;
	}
	std::string const preview = m_document.GetAbilityLabel( m_document.m_primaryAbilityAssetId );
	bool changed = false;
	if ( ImGui::BeginCombo( "##EnemyPrimaryAbility", nullptr, ImGuiComboFlags_HeightLarge | ImGuiComboFlags_CustomPreview ) )
	{
		for ( DesignerEnemyAbilityChoice const& choice : m_abilityChoices )
		{
			ImGui::PushID( choice.m_assetId.c_str() );
			bool const selected = choice.m_assetId == m_document.m_primaryAbilityAssetId;
			if ( DrawAbilityChoice( choice, selected ) && !selected )
			{
				m_document.m_primaryAbilityAssetId = choice.m_assetId;
				m_error.clear();
				m_status.clear();
				changed = true;
			}
			if ( selected )
			{
				ImGui::SetItemDefaultFocus();
			}
			ImGui::PopID();
		}
		if ( m_abilityChoices.empty() )
		{
			ImGui::TextDisabled( "No loaded abilities. Save new definitions and restart to load them." );
		}
		ImGui::EndCombo();
	}
	if ( ImGui::BeginComboPreview() )
	{
		ImDrawList* const drawList = ImGui::GetWindowDrawList();
		ImRect const clipRect( drawList->GetClipRectMin(), drawList->GetClipRectMax() );
		ImGui::RenderTextClippedEx( drawList, ImGui::GetCursorScreenPos(), clipRect.Max, preview.c_str(), preview.c_str() + preview.size(), nullptr, ImVec2(), &clipRect );
		ImGui::EndComboPreview();
	}
	if ( changed )
	{
		CheckCompatibility();
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( !m_document.IsPrimaryModified() );
	if ( ImGui::SmallButton( "Reset" ) )
	{
		m_document.m_primaryAbilityAssetId = m_document.m_entries [ m_document.m_selected ].m_savedPrimaryAbilityAssetId;
		m_error.clear();
		m_status = "Primary reset to Saved. Future spawns unchanged.";
		CheckCompatibility();
	}
	ImGui::EndDisabled();
	for ( DesignerEnemyAbilityChoice const& choice : m_abilityChoices )
	{
		if ( choice.m_assetId == m_document.m_primaryAbilityAssetId && !choice.m_abilityTag.empty() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, choice.m_abilityTag.c_str() );
			break;
		}
	}
	ImGui::Spacing();
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Apply to Future Spawns affects newly spawned enemies. Existing enemies keep their primary ability." );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawAISettings()
{
	DesignerUI::SectionTitle( "AI settings" );
	DesignerUI::Text( m_document.RequiresRestart() ? DesignerUI::Tone::Warning : DesignerUI::Tone::Muted,
		m_document.RequiresRestart() ? "Saved AI: restart required" : "AI changes load after restart." );
	for ( int field = 0; field < 6; ++field ) DrawAIField( field );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawAIField( int field )
{
	AIFieldDescription const& description = AI_FIELDS [ field ];
	AINumberEdit& edit = m_aiNumberEdits [ field ];
	float& value = m_document.m_aiSettings.*description.m_value;
	float const saved = m_document.m_entries [ m_document.m_selected ].m_savedAISettings.*description.m_value;
	ImGui::PushID( field );
	ImGui::PushID( static_cast< int >( edit.m_generation ) );
	ImGui::TextUnformatted( description.m_label );
	if ( value != saved || !edit.m_error.empty() )
	{
		ImGui::SameLine();
		DesignerUI::Text( edit.m_error.empty() ? DesignerUI::Tone::Warning : DesignerUI::Tone::Error, edit.m_error.empty() ? "Modified" : "Invalid" );
	}
	ImGuiStyle const& style = ImGui::GetStyle();
	float const resetWidth = ImGui::CalcTextSize( "Reset" ).x + style.FramePadding.x * 2.f;
	ImGui::SetNextItemWidth( ( std::max ) ( 1.f, ImGui::GetContentRegionAvail().x - resetWidth - style.ItemSpacing.x ) );
	if ( m_focusAIField == field )
	{
		ImGui::SetKeyboardFocusHere();
		ImGui::SetScrollHereY( 0.35f );
		m_focusAIField = -1;
	}
	ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
	bool changed = ImGui::InputText( "##AIValue", edit.m_buffer, sizeof( edit.m_buffer ) );
	ImGui::PopItemFlag();
	DrawHint( description.m_hint );
	if ( changed )
	{
		float candidate = 0.f;
		edit.m_error = ParseAINumber( edit.m_buffer, candidate ) ? "" : "Enter a complete, finite, nonnegative number.";
		if ( edit.m_error.empty() ) value = candidate;
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( value == saved && edit.m_error.empty() );
	if ( ImGui::SmallButton( "Reset" ) )
	{
		value = saved;
		SynchronizeAIInput( field );
		changed = true;
	}
	ImGui::EndDisabled();
	if ( !edit.m_error.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, edit.m_error.c_str() );
	ImGui::PopID();
	ImGui::PopID();
	if ( changed )
	{
		m_error.clear();
		m_status.clear();
		CheckEdits();
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawChanges()
{
	RefreshCounts();
	if ( !m_document.HasSelection() || m_changeCount == 0 )
	{
		DesignerUI::Text( DesignerUI::Tone::Muted, "No differences." );
		return;
	}
	DesignerEnemyLoadoutEntry const& entry = m_document.m_entries [ m_document.m_selected ];
	DesignerEnemyAISettings loaded;
	bool const loadedAvailable = m_document.TryGetRuntimeAISettings( loaded );
	if ( ImGui::BeginTable( "EnemyChanges", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg ) )
	{
		ImGui::TableSetupColumn( "Field" );
		ImGui::TableSetupColumn( "Saved" );
		ImGui::TableSetupColumn( "Draft" );
		ImGui::TableSetupColumn( "Loaded" );
		ImGui::TableHeadersRow();
		if ( m_document.IsPrimaryModified() || ( m_hasSession && !m_document.MatchesRuntime() ) )
		{
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if ( ImGui::Selectable( "Primary ability", false, ImGuiSelectableFlags_SpanAllColumns ) )
			{
				m_branch = 1;
				m_detailsFocusRequested = true;
				m_focusPrimary = true;
			}
			ImGui::TableNextColumn();
			ImGui::TextWrapped( "%s", m_document.GetAbilityLabel( entry.m_savedPrimaryAbilityAssetId ).c_str() );
			ImGui::TableNextColumn();
			ImGui::TextWrapped( "%s", m_document.GetAbilityLabel( m_document.m_primaryAbilityAssetId ).c_str() );
			ImGui::TableNextColumn();
			ImGui::TextWrapped( "%s", m_document.GetAbilityLabel( m_document.GetRuntimePrimaryAbilityAssetId() ).c_str() );
		}
		for ( int field = 0; field < 6; ++field )
		{
			auto const member = AI_FIELDS [ field ].m_value;
			float const saved = entry.m_savedAISettings.*member;
			float const draft = m_document.m_aiSettings.*member;
			AINumberEdit const& edit = m_aiNumberEdits [ field ];
			if ( saved == draft && ( !loadedAvailable || saved == loaded.*member ) && edit.m_error.empty() ) continue;
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if ( ImGui::Selectable( AI_FIELDS [ field ].m_label, false, ImGuiSelectableFlags_SpanAllColumns ) )
			{
				m_branch = 3;
				m_detailsFocusRequested = true;
				m_focusAIField = field;
			}
			ImGui::TableNextColumn();
			ImGui::TextUnformatted( FormatAIValue( saved ).c_str() );
			ImGui::TableNextColumn();
			if ( edit.m_error.empty() ) ImGui::TextUnformatted( FormatAIValue( draft ).c_str() );
			else DesignerUI::Text( DesignerUI::Tone::Error, edit.m_buffer );
			ImGui::TableNextColumn();
			if ( loadedAvailable ) ImGui::TextUnformatted( FormatAIValue( loaded.*member ).c_str() );
			else DesignerUI::Text( DesignerUI::Tone::Muted, "Unavailable" );
		}
		ImGui::EndTable();
	}
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Primary ability applies to future spawns. AI settings load after restart." );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawIssues()
{
	if ( !m_validationError.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_validationError.c_str() );
	if ( !m_editValidationError.empty() && m_editValidationError != m_validationError ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_editValidationError.c_str() );
	for ( int field = 0; field < 6; ++field )
	{
		if ( m_aiNumberEdits [ field ].m_error.empty() ) continue;
		std::string const error = std::string( AI_FIELDS [ field ].m_label ) + ": " + m_aiNumberEdits [ field ].m_error;
		DesignerUI::WrappedText( DesignerUI::Tone::Error, error.c_str() );
	}
	if ( !m_error.empty() && m_error != m_validationError && m_error != m_editValidationError ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
	if ( m_issueCount == 0 ) DesignerUI::Text( DesignerUI::Tone::Success, "No issues." );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawRuntime()
{
	if ( !m_document.HasSelection() )
	{
		DesignerUI::Text( DesignerUI::Tone::Muted, "Choose an enemy." );
		return;
	}
	DesignerUI::SectionTitle( "Primary ability / future spawns" );
	if ( !m_hasSession ) DesignerUI::Text( DesignerUI::Tone::Muted, "No active session." );
	DesignerUI::WrappedText( DesignerUI::Tone::Text, m_document.GetAbilityLabel( m_document.GetRuntimePrimaryAbilityAssetId() ).c_str() );
	DesignerUI::Text( m_document.MatchesRuntime() ? DesignerUI::Tone::Success : DesignerUI::Tone::Warning,
		m_document.MatchesRuntime() ? "Primary matches Draft." : "Primary differs from Draft." );
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, m_document.GetRuntimePrimaryAbility().c_str() );
	ImGui::Separator();
	DesignerUI::SectionTitle( "Loaded AI" );
	DesignerEnemyAISettings loaded;
	if ( !m_document.TryGetRuntimeAISettings( loaded ) )
	{
		DesignerUI::Text( DesignerUI::Tone::Warning, "Loaded AI is unavailable." );
		return;
	}
	for ( AIFieldDescription const& field : AI_FIELDS ) ImGui::Text( "%s: %s", field.m_label, FormatAIValue( loaded.*field.m_value ).c_str() );
	if ( m_document.RequiresRestart() ) DesignerUI::Text( DesignerUI::Tone::Warning, "Saved AI: restart required" );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawXml()
{
	std::string preview;
	std::string error;
	if ( !m_document.BuildPreviewXml( preview, error ) )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, error.c_str() );
		return;
	}
	DesignerUI::Text( DesignerUI::Tone::Muted, m_document.GetSelectedFilePath().c_str() );
	if ( !m_document.m_backupPath.empty() )
	{
		ImGui::TextWrapped( "Last backup: %s", m_document.m_backupPath.c_str() );
	}
	ImGui::Separator();
	ImGui::TextUnformatted( preview.c_str() );
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawStatus()
{
	if ( !m_error.empty() ) DesignerUI::Text( DesignerUI::Tone::Error, m_error.c_str() );
	else if ( !m_status.empty() ) DesignerUI::Text( DesignerUI::Tone::Muted, m_status.c_str() );
	else DesignerUI::Text( HasChanges() ? DesignerUI::Tone::Warning : DesignerUI::Tone::Muted, HasChanges() ? "Draft modified." : "XML saved." );
	if ( m_document.RequiresRestart() )
	{
		ImGui::SameLine();
		DesignerUI::Text( DesignerUI::Tone::Warning, "AI: restart required" );
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawConfirmation()
{
	if ( m_confirmRequested )
	{
		ImGui::OpenPopup( "Unsaved enemy draft" );
		m_confirmRequested = false;
	}
	if ( !ImGui::BeginPopupModal( "Unsaved enemy draft", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
	{
		return;
	}
	if ( m_pendingAction == Action::None )
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}
	ImGui::TextUnformatted( "Save or discard this enemy draft before continuing." );
	ImGui::BeginDisabled( !m_canSave );
	if ( ImGui::Button( "Save and continue" ) && Save() )
	{
		CompletePendingAction( false );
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
		m_pendingAction = Action::None;
		m_pendingSelection = -1;
		ImGui::CloseCurrentPopup();
	}
	if ( !m_error.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
	}
	else if ( !m_editValidationError.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_editValidationError.c_str() );
	}
	else if ( HasRejectedAIInput() )
	{
		DesignerUI::Text( DesignerUI::Tone::Warning, "Correct invalid AI input before saving." );
	}
	else if ( !m_validationError.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_validationError.c_str() );
	}
	ImGui::EndPopup();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DetachSession()
{
	bool const retryInitialLoad = m_document.m_entries.empty() && !m_error.empty();
	m_hasSession            = false;
	m_requestedAction       = Action::None;
	m_pendingAction         = Action::None;
	m_requestedSelection    = -1;
	m_pendingSelection      = -1;
	m_confirmRequested      = false;
	m_focusPrimary          = false;
	m_detailsFocusRequested = false;
	m_compatible            = false;
	m_canSave               = false;
	m_editValidationError.clear();
	m_abilityChoices.clear();
	m_validationError.clear();
	if ( retryInitialLoad )
	{
		m_loadAttempted = false;
	}
	else
	{
		m_error.clear();
	}
	m_status.clear();
	RefreshCounts();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::RefreshResources()
{
	if ( m_loadAttempted )
	{
		CheckCompatibility();
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::BeginFrame( bool hasSession )
{
	m_hasSession = hasSession;
	if ( !m_loadAttempted )
	{
		Load();
	}
	RefreshCounts();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::DrawRegion( DesignerWorkspaceRegion region )
{
	ImGui::PushID( this );
	switch ( region )
	{
		case DesignerWorkspaceRegion::Actions: DrawActions(); break;
		case DesignerWorkspaceRegion::ObjectPicker: DrawObjectPicker(); break;
		case DesignerWorkspaceRegion::Structure: DrawStructure(); break;
		case DesignerWorkspaceRegion::Composition: DrawComposition(); break;
		case DesignerWorkspaceRegion::Details: m_detailsFocusRequested = false; DrawDetails(); break;
		case DesignerWorkspaceRegion::Changes: DrawChanges(); break;
		case DesignerWorkspaceRegion::Issues: DrawIssues(); break;
		case DesignerWorkspaceRegion::Runtime: DrawRuntime(); break;
		case DesignerWorkspaceRegion::XML: DrawXml(); break;
		case DesignerWorkspaceRegion::Status: DrawStatus(); break;
	}
	ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::EndFrame()
{
	ImGui::PushID( this );
	ProcessAction();
	DrawConfirmation();
	RefreshCounts();
	ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
int DesignerEnemyLoadoutPanel::GetIssueCount() const
{
	return m_issueCount;
}

//-----------------------------------------------------------------------------------------------
int DesignerEnemyLoadoutPanel::GetChangeCount() const
{
	return m_changeCount;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEnemyLoadoutPanel::GetObjectName() const
{
	return m_document.HasSelection() ? m_document.m_entries [ m_document.m_selected ].m_id : "No enemy selected";
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutPanel::Draw( bool hasSession )
{
	BeginFrame( hasSession );
	DrawRegion( DesignerWorkspaceRegion::ObjectPicker );
	DrawRegion( DesignerWorkspaceRegion::Actions );
	ImGui::Separator();
	if ( ImGui::BeginTable( "EnemyWorkspace", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV ) )
	{
		ImGui::TableSetupColumn( "Structure", ImGuiTableColumnFlags_WidthFixed, 210.f );
		ImGui::TableSetupColumn( "Details", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableNextColumn();
		DrawRegion( DesignerWorkspaceRegion::Structure );
		ImGui::TableNextColumn();
		DrawRegion( DesignerWorkspaceRegion::Details );
		ImGui::EndTable();
	}
	DrawRegion( DesignerWorkspaceRegion::Status );
	EndFrame();
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutPanel::WantsDetailsFocus() const
{
	return m_detailsFocusRequested;
}
