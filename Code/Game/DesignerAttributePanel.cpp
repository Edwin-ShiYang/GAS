#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerAttributePanel.hpp"
#include "Game/DesignerUI.hpp"
#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <system_error>
#include <utility>

//-----------------------------------------------------------------------------------------------
static std::string FormatAttributeNumber( float value )
{
    char buffer[64] = {};
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
    return result.ec == std::errc() ? std::string( buffer, result.ptr ) : "Invalid";
}

//-----------------------------------------------------------------------------------------------
static bool ParseAttributeNumber( char const* text, float& value )
{
    char const* begin = text;
    char const* end   = text + std::strlen( text );
    while ( begin < end && ( *begin == ' ' || *begin == '\t' || *begin == '\r' || *begin == '\n' ) ) ++begin;
    while ( end > begin && ( end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n' ) ) --end;
    if ( begin == end ) return false;
    if ( *begin == '+' )
    {
        ++begin;
        if ( begin == end || *begin == '+' || *begin == '-' ) return false;
    }
    float candidate = 0.f;
    auto const result = std::from_chars( begin, end, candidate );
    if ( result.ec != std::errc() || result.ptr != end || !std::isfinite( candidate ) ) return false;
    value = candidate;
    return true;
}

//-----------------------------------------------------------------------------------------------
static void NextAttributeButton( char const* label )
{
    ImGuiStyle const& style = ImGui::GetStyle();
    float const width = ImGui::CalcTextSize( label ).x + style.FramePadding.x * 2.f;
    float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if ( ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right ) ImGui::SameLine();
}

//-----------------------------------------------------------------------------------------------
static bool AttributeRowChoice( char const* label, bool selected )
{
    ImVec2 const position = ImGui::GetCursorScreenPos();
    bool const clicked = ImGui::Selectable( "##AttributeRow", selected, ImGuiSelectableFlags_SpanAllColumns, ImVec2( 0.f, ImGui::GetTextLineHeight() ) );
    ImGui::GetWindowDrawList()->AddText( position, ImGui::GetColorU32( ImGuiCol_Text ), label, label + std::strlen( label ) );
    return clicked;
}

//-----------------------------------------------------------------------------------------------
DesignerAttributePanel::DesignerAttributePanel( std::string const& characterDirectory, std::string const& attributeDirectory )
    : m_document( characterDirectory, attributeDirectory )
{
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::BeginFrame()
{
    m_detailsFocusRequested = false;
    if ( !m_loadAttempted ) Load();
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributePanel::Load()
{
    m_loadAttempted = true;
    if ( !m_document.Load( m_error ) ) return false;
    SynchronizeInputs();
    m_status = "Initial attributes loaded.";
    return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::SynchronizeInputs()
{
    m_numberEdits.resize( m_document.GetValues().size() );
    for ( int index = 0; index < static_cast< int >( m_numberEdits.size() ); ++index ) SynchronizeInput( index );
    m_selectedValue = -1;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::SynchronizeInput( int index )
{
    NumberEdit& edit = m_numberEdits[index];
    std::string const value = FormatAttributeNumber( m_document.GetValues()[index].m_value );
    std::memset( edit.m_buffer, 0, sizeof( edit.m_buffer ) );
    std::memcpy( edit.m_buffer, value.data(), value.size() );
    edit.m_error.clear();
    edit.m_generation = ++m_inputGeneration;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::EditValue( int index )
{
    NumberEdit& edit = m_numberEdits[index];
    float value = 0.f;
    if ( !ParseAttributeNumber( edit.m_buffer, value ) )
    {
        edit.m_error = "Enter a complete, finite number.";
        return;
    }
    m_document.SetValue( index, value, edit.m_error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributePanel::HasInvalidInput() const
{
    for ( NumberEdit const& edit : m_numberEdits ) if ( !edit.m_error.empty() ) return true;
    return false;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributePanel::HasChanges() const
{
    return m_document.IsModified() || HasInvalidInput();
}

//-----------------------------------------------------------------------------------------------
int DesignerAttributePanel::FindASCSelection( std::string const& expectedAssetId, std::string const& definitionName, std::string& error ) const
{
    auto const& roles = m_document.GetRoles();
    for ( int index = 0; index < static_cast< int >( roles.size() ); ++index )
    {
        if ( roles[index].m_ascName != definitionName ) continue;
        DesignerAttributeDocument candidate = m_document;
        if ( !candidate.Select( index, error ) ) return -1;
        AbilitySystemComponentAssetEntry const* asset = candidate.GetSelectedAsset();
        if ( !asset || asset->m_assetId != expectedAssetId || asset->m_definitionName != definitionName )
        {
            error = "The requested ASC identity is unavailable. Your draft is retained.";
            return -1;
        }
        error.clear();
        return index;
    }
    error = "The requested ASC is not referenced by an editable character role. Your draft is retained.";
    return -1;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributePanel::RequestSelectASC( std::string const& expectedAssetId, std::string const& definitionName )
{
    if ( !expectedAssetId.empty() && expectedAssetId == GetSelectedAssetId() ) return true;
    if ( expectedAssetId.empty() || definitionName.empty() )
    {
        m_error = "Choose an available ASC asset.";
        return false;
    }
    if ( !m_requestedAssetId.empty() || m_requestedAction != Action::None || m_pendingAction != Action::None || m_confirmRequested )
    {
        m_error = "Finish the pending attribute action before opening another asset.";
        return false;
    }
    if ( m_loadAttempted && FindASCSelection( expectedAssetId, definitionName, m_error ) < 0 ) return false;
    m_requestedAssetId = expectedAssetId;
    m_requestedDefinitionName = definitionName;
    return true;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerAttributePanel::GetSelectedAssetId() const
{
    AbilitySystemComponentAssetEntry const* asset = m_document.GetSelectedAsset();
    return asset ? asset->m_assetId : "";
}

//-----------------------------------------------------------------------------------------------
int DesignerAttributePanel::GetChangeCount() const
{
    int count = 0;
    auto const& values = m_document.GetValues();
    for ( std::size_t index = 0; index < values.size(); ++index )
    {
        bool const rejected = index < m_numberEdits.size() && !m_numberEdits[index].m_error.empty();
        if ( values[index].m_value != values[index].m_savedValue || rejected ) ++count;
    }
    return count;
}

//-----------------------------------------------------------------------------------------------
int DesignerAttributePanel::GetIssueCount() const
{
    int count = m_error.empty() ? 0 : 1;
    for ( NumberEdit const& edit : m_numberEdits ) if ( !edit.m_error.empty() ) ++count;
    return count;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributePanel::WantsDetailsFocus() const
{
    return m_detailsFocusRequested;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerAttributePanel::GetObjectName() const
{
    return m_document.HasSelection() ? m_document.GetRoles()[m_document.GetSelectedIndex()].m_characterId + " / Attributes" : "Attributes";
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DetachSession()
{
    m_requestedAction    = Action::None;
    m_pendingAction      = Action::None;
    m_requestedSelection = -1;
    m_pendingSelection   = -1;
    m_pendingCharacterId.clear();
    m_requestedAssetId.clear();
    m_requestedDefinitionName.clear();
    m_pendingExpectedAssetId.clear();
    m_confirmRequested   = false;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::RefreshResources()
{
    if ( !m_loadAttempted ) return;
    if ( HasChanges() )
    {
        m_status = "Resources refreshed. Attribute draft retained.";
        return;
    }
    Load();
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributePanel::Save()
{
    if ( HasInvalidInput() )
    {
        m_error = "Fix the highlighted numbers before saving.";
        return false;
    }
    if ( !m_document.Save( m_error ) ) return false;
    SynchronizeInputs();
    m_status = "XML saved. Initial attributes load after a full application restart.";
    return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::Discard()
{
    m_document.Discard();
    SynchronizeInputs();
    m_error.clear();
    m_status = "Draft discarded.";
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::CompletePendingAction( bool discard )
{
    if ( m_pendingAction == Action::Select )
    {
        int selection = m_pendingSelection;
        if ( !m_pendingCharacterId.empty() )
        {
            selection = -1;
            auto const& roles = m_document.GetRoles();
            for ( int index = 0; index < static_cast< int >( roles.size() ); ++index )
            {
                if ( roles[index].m_characterId == m_pendingCharacterId ) selection = index;
            }
        }
        DesignerAttributeDocument candidate = m_document;
        if ( candidate.Select( selection, m_error ) )
        {
            AbilitySystemComponentAssetEntry const* asset = candidate.GetSelectedAsset();
            if ( !m_pendingExpectedAssetId.empty() && ( !asset || asset->m_assetId != m_pendingExpectedAssetId ) )
            {
                m_error = "The requested ASC identity is unavailable. Your draft is retained.";
            }
            else
            {
                m_document = std::move( candidate );
                SynchronizeInputs();
                m_status = discard ? "Previous draft discarded. Initial attributes loaded." : "Initial attributes loaded.";
            }
        }
    }
    else if ( m_pendingAction == Action::Reload ) Load();
    m_pendingAction    = Action::None;
    m_pendingSelection = -1;
    m_pendingCharacterId.clear();
    m_pendingExpectedAssetId.clear();
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::ProcessAction()
{
    std::string expectedAssetId;
    if ( !m_requestedAssetId.empty() )
    {
        std::string const assetId = m_requestedAssetId;
        std::string const definitionName = m_requestedDefinitionName;
        m_requestedAssetId.clear();
        m_requestedDefinitionName.clear();
        if ( assetId != GetSelectedAssetId() )
        {
            if ( m_requestedAction != Action::None || m_pendingAction != Action::None || m_confirmRequested )
            {
                m_error = "Finish the pending attribute action before opening another asset.";
            }
            else
            {
                int const selection = FindASCSelection( assetId, definitionName, m_error );
                if ( selection >= 0 )
                {
                    m_requestedAction = Action::Select;
                    m_requestedSelection = selection;
                    expectedAssetId = assetId;
                }
            }
        }
    }
    Action const action = m_requestedAction;
    m_requestedAction = Action::None;
    if ( action != Action::None && ( m_pendingAction != Action::None || m_confirmRequested ) )
    {
        m_requestedSelection = -1;
        m_error = "Finish the pending attribute action before opening another asset.";
        return;
    }
    if ( action == Action::Save ) Save();
    else if ( action == Action::Discard ) Discard();
    else if ( action == Action::Select || action == Action::Reload )
    {
        m_pendingAction = action;
        m_pendingExpectedAssetId = expectedAssetId;
        m_pendingSelection = m_requestedSelection;
        m_pendingCharacterId.clear();
        auto const& roles = m_document.GetRoles();
        if ( action == Action::Select && m_pendingSelection >= 0 && m_pendingSelection < static_cast< int >( roles.size() ) )
        {
            m_pendingCharacterId = roles[m_pendingSelection].m_characterId;
        }
        if ( HasChanges() ) m_confirmRequested = true;
        else CompletePendingAction( false );
    }
    m_requestedSelection = -1;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::EndFrame()
{
    ImGui::PushID( "DesignerAttributeActions" );
    ProcessAction();
    DrawConfirmation();
    ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawConfirmation()
{
    if ( m_confirmRequested )
    {
        ImGui::OpenPopup( "Unsaved attribute draft" );
        m_confirmRequested = false;
    }
    if ( !ImGui::BeginPopupModal( "Unsaved attribute draft", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) ) return;
    if ( m_pendingAction == Action::None )
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextUnformatted( "Save or discard this attribute draft before continuing." );
    ImGui::BeginDisabled( HasInvalidInput() );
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
        m_pendingCharacterId.clear();
        m_pendingExpectedAssetId.clear();
        ImGui::CloseCurrentPopup();
    }
    if ( !m_error.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
    ImGui::EndPopup();
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawActions()
{
    ImGui::BeginDisabled( !m_document.HasSelection() || !HasChanges() || HasInvalidInput() );
    if ( DesignerUI::PrimaryButton( "Save XML" ) ) m_requestedAction = Action::Save;
    ImGui::EndDisabled();
    NextAttributeButton( "Discard" );
    ImGui::BeginDisabled( !HasChanges() );
    if ( ImGui::Button( "Discard" ) ) m_requestedAction = Action::Discard;
    ImGui::EndDisabled();
    NextAttributeButton( "Reload XML" );
    if ( ImGui::Button( "Reload XML" ) ) m_requestedAction = Action::Reload;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawObjectPicker()
{
    auto const& roles = m_document.GetRoles();
    char const* selected = m_document.HasSelection() ? roles[m_document.GetSelectedIndex()].m_characterId.c_str() : "Choose character...";
    ImGui::SetNextItemWidth( ( std::min )( 340.f, ImGui::GetContentRegionAvail().x ) );
    if ( !ImGui::BeginCombo( "##AttributeCharacter", selected, ImGuiComboFlags_HeightLarge ) ) return;
    for ( int index = 0; index < static_cast< int >( roles.size() ); ++index )
    {
        ImGui::PushID( index );
        if ( AttributeRowChoice( roles[index].m_characterId.c_str(), index == m_document.GetSelectedIndex() ) && index != m_document.GetSelectedIndex() )
        {
            m_requestedAction = Action::Select;
            m_requestedSelection = index;
        }
        ImGui::PopID();
    }
    if ( roles.empty() ) ImGui::TextDisabled( "No character assets." );
    ImGui::EndCombo();
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawStructure()
{
    if ( !m_document.HasSelection() ) return;
    if ( ImGui::Selectable( "Initial attributes", m_selectedValue == -1 ) )
    {
        m_selectedValue = -1;
        m_detailsFocusRequested = true;
    }
    auto const& values = m_document.GetValues();
    ImGui::Indent();
    for ( int index = 0; index < static_cast< int >( values.size() ); ++index )
    {
        ImGui::PushID( index );
        if ( AttributeRowChoice( values[index].m_name.c_str(), m_selectedValue == index ) )
        {
            m_selectedValue = index;
            m_detailsFocusRequested = true;
        }
        ImGui::PopID();
    }
    ImGui::Unindent();
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawValueTable( bool changesOnly )
{
    auto const& values = m_document.GetValues();
    if ( !ImGui::BeginTable( "AttributeValues", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg ) ) return;
    ImGui::TableSetupColumn( "Attribute", ImGuiTableColumnFlags_WidthStretch, 1.6f );
    ImGui::TableSetupColumn( "Saved" );
    ImGui::TableSetupColumn( "Draft" );
    ImGui::TableSetupColumn( "Loaded" );
    ImGui::TableHeadersRow();
    for ( int index = 0; index < static_cast< int >( values.size() ); ++index )
    {
        DesignerAttributeValue const& value = values[index];
        float loaded = 0.f;
        bool const available = m_document.TryGetLoadedValue( index, loaded );
        bool const invalid = !m_numberEdits[index].m_error.empty();
        bool const modified = value.m_value != value.m_savedValue || invalid;
        if ( changesOnly && !modified ) continue;
        ImGui::PushID( index );
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if ( AttributeRowChoice( value.m_name.c_str(), m_selectedValue == index ) )
        {
            m_selectedValue = index;
            m_detailsFocusRequested = true;
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted( FormatAttributeNumber( value.m_savedValue ).c_str() );
        ImGui::TableNextColumn();
        DesignerUI::Text( invalid ? DesignerUI::Tone::Error : modified ? DesignerUI::Tone::Accent : DesignerUI::Tone::Text, m_numberEdits[index].m_buffer );
        ImGui::TableNextColumn();
        if ( available ) ImGui::TextUnformatted( FormatAttributeNumber( loaded ).c_str() );
        else DesignerUI::Text( DesignerUI::Tone::Muted, "Unavailable" );
        ImGui::PopID();
    }
    ImGui::EndTable();
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawComposition()
{
    if ( !m_document.HasSelection() )
    {
        DesignerUI::Text( DesignerUI::Tone::Muted, "Choose a character." );
        return;
    }
    DesignerUI::SectionTitle( "Initial attributes" );
    auto const& shared = m_document.GetSharedCharacters();
    if ( shared.size() > 1 )
    {
        DesignerUI::Text( DesignerUI::Tone::Warning, "Shared attribute asset" );
        for ( std::string const& character : shared ) ImGui::TextUnformatted( character.c_str() );
    }
    DrawValueTable( false );
    if ( m_document.RequiresRestart() ) DesignerUI::Text( DesignerUI::Tone::Warning, "Saved values differ from loaded defaults. Full application restart required." );
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawDetails()
{
    if ( !m_document.HasSelection() ) return;
    auto const& values = m_document.GetValues();
    DesignerUI::SectionTitle( m_selectedValue >= 0 ? values[m_selectedValue].m_name.c_str() : "Initial attributes" );
    float labelWidth = 0.f;
    for ( DesignerAttributeValue const& value : values ) labelWidth = ( std::max )( labelWidth, ImGui::CalcTextSize( value.m_name.c_str() ).x );
    float const resetWidth = ImGui::CalcTextSize( "Reset" ).x + ImGui::GetStyle().FramePadding.x * 2.f;
    if ( ImGui::BeginTable( "AttributeInputs", 3, ImGuiTableFlags_SizingStretchProp ) )
    {
        ImGui::TableSetupColumn( "Name", ImGuiTableColumnFlags_WidthFixed, labelWidth );
        ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch );
        ImGui::TableSetupColumn( "Reset", ImGuiTableColumnFlags_WidthFixed, resetWidth );
        for ( int index = 0; index < static_cast< int >( values.size() ); ++index )
        {
            if ( m_selectedValue >= 0 && index != m_selectedValue ) continue;
            ImGui::PushID( index );
            NumberEdit& edit = m_numberEdits[index];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted( values[index].m_name.c_str() );
            ImGui::TableNextColumn();
            ImGui::PushID( static_cast< int >( edit.m_generation ) );
            ImGui::SetNextItemWidth( -1.f );
            bool const invalidBeforeEdit = !edit.m_error.empty();
            if ( invalidBeforeEdit ) ImGui::PushStyleColor( ImGuiCol_FrameBg, ImVec4( .37f, .20f, .29f, 1.f ) );
            if ( ImGui::InputText( "##Value", edit.m_buffer, sizeof( edit.m_buffer ) ) ) EditValue( index );
            if ( invalidBeforeEdit ) ImGui::PopStyleColor();
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::BeginDisabled( values[index].m_value == values[index].m_savedValue && edit.m_error.empty() );
            if ( ImGui::Button( "Reset" ) )
            {
                m_document.ResetValue( index );
                SynchronizeInput( index );
            }
            ImGui::EndDisabled();
            if ( !edit.m_error.empty() )
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex( 1 );
                DesignerUI::WrappedText( DesignerUI::Tone::Error, edit.m_error.c_str() );
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if ( ImGui::CollapsingHeader( "Source" ) )
    {
        AbilitySystemComponentAssetEntry const* asset = m_document.GetSelectedAsset();
        ImGui::TextUnformatted( asset->m_definitionName.c_str() );
        DesignerUI::WrappedText( DesignerUI::Tone::Muted, asset->m_path.c_str() );
        for ( std::string const& character : m_document.GetSharedCharacters() ) ImGui::TextUnformatted( character.c_str() );
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawChanges()
{
    if ( m_document.HasSelection() ) DrawValueTable( true );
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawIssues()
{
    if ( !m_error.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
    for ( std::size_t index = 0; index < m_numberEdits.size(); ++index )
    {
        if ( m_numberEdits[index].m_error.empty() ) continue;
        std::string const issue = m_document.GetValues()[index].m_name + ": " + m_numberEdits[index].m_error;
        DesignerUI::WrappedText( DesignerUI::Tone::Error, issue.c_str() );
    }
    if ( GetIssueCount() == 0 ) DesignerUI::Text( DesignerUI::Tone::Success, "No issues." );
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawRuntime()
{
    DesignerUI::SectionTitle( "Loaded initial defaults" );
    if ( !m_document.HasSelection() ) return;
    DrawValueTable( false );
    DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Loaded defaults come from application startup. Play, Stop and F8 do not reload them." );
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawXml()
{
    if ( HasInvalidInput() )
    {
        DesignerUI::Text( DesignerUI::Tone::Warning, "Fix invalid numbers to preview the draft XML." );
        return;
    }
    std::string preview;
    std::string error;
    if ( !m_document.BuildPreviewXml( preview, error ) )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, error.c_str() );
        return;
    }
    ImGui::TextUnformatted( m_document.GetSelectedAsset()->m_path.c_str() );
    if ( !m_document.GetBackupPath().empty() ) ImGui::TextWrapped( "Last backup: %s", m_document.GetBackupPath().c_str() );
    ImGui::Separator();
    ImGui::TextUnformatted( preview.c_str() );
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawStatus()
{
    if ( !m_error.empty() ) DesignerUI::Text( DesignerUI::Tone::Error, m_error.c_str() );
    else if ( HasInvalidInput() ) DesignerUI::Text( DesignerUI::Tone::Error, "Draft contains invalid numbers." );
    else if ( HasChanges() ) DesignerUI::Text( DesignerUI::Tone::Warning, "Draft modified." );
    else DesignerUI::Text( DesignerUI::Tone::Muted, m_status.c_str() );
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributePanel::DrawRegion( DesignerWorkspaceRegion region )
{
    ImGui::PushID( "DesignerAttributes" );
    switch ( region )
    {
        case DesignerWorkspaceRegion::Actions: DrawActions(); break;
        case DesignerWorkspaceRegion::ObjectPicker: DrawObjectPicker(); break;
        case DesignerWorkspaceRegion::Structure: DrawStructure(); break;
        case DesignerWorkspaceRegion::Composition: DrawComposition(); break;
        case DesignerWorkspaceRegion::Details: DrawDetails(); break;
        case DesignerWorkspaceRegion::Changes: DrawChanges(); break;
        case DesignerWorkspaceRegion::Issues: DrawIssues(); break;
        case DesignerWorkspaceRegion::Runtime: DrawRuntime(); break;
        case DesignerWorkspaceRegion::XML: DrawXml(); break;
        case DesignerWorkspaceRegion::Status: DrawStatus(); break;
    }
    ImGui::PopID();
}
