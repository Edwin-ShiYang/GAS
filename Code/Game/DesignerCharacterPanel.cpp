#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerCharacterPanel.hpp"
#include "Game/CharacterPreviewSession.hpp"
#include "Game/DesignerUI.hpp"
#include "ThirdParty/imGUI/imgui.h"
#include "ThirdParty/imGUI/imgui_internal.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <system_error>

//-----------------------------------------------------------------------------------------------
static std::string FormatCharacterAttribute( float value )
{
    char buffer[64] = {};
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
    return result.ec == std::errc() ? std::string( buffer, result.ptr ) : "Unavailable";
}

//-----------------------------------------------------------------------------------------------
static void NextCharacterButton( char const* label )
{
    ImGuiStyle const& style = ImGui::GetStyle();
    float const width = ImGui::CalcTextSize( label ).x + style.FramePadding.x * 2.f;
    float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if ( ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right ) ImGui::SameLine();
}

//-----------------------------------------------------------------------------------------------
static bool CharacterRowChoice( char const* label, bool selected )
{
    ImVec2 const position = ImGui::GetCursorScreenPos();
    bool const clicked = ImGui::Selectable( "##CharacterRow", selected, ImGuiSelectableFlags_SpanAllColumns, ImVec2( 0.f, ImGui::GetTextLineHeight() ) );
    ImGui::GetWindowDrawList()->AddText( position, ImGui::GetColorU32( ImGuiCol_Text ), label, label + std::strlen( label ) );
    return clicked;
}

//-----------------------------------------------------------------------------------------------
static void DrawCharacterComboPreview( std::string const& text )
{
    if ( !ImGui::BeginComboPreview() ) return;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImRect const clip( drawList->GetClipRectMin(), drawList->GetClipRectMax() );
    ImGui::RenderTextClippedEx( drawList, ImGui::GetCursorScreenPos(), clip.Max, text.data(), text.data() + text.size(), nullptr, ImVec2(), &clip );
    ImGui::EndComboPreview();
}

//-----------------------------------------------------------------------------------------------
DesignerCharacterPanel::DesignerCharacterPanel( std::string const& characterDirectory, std::string const& ascDirectory )
    : m_document( characterDirectory, ascDirectory )
{
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::BeginFrame( bool hasSession, CharacterPreviewSession* preview )
{
    m_hasSession = hasSession;
    m_preview = preview;
    m_detailsFocusRequested = false;
    if ( !m_loadAttempted ) Load();
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterPanel::Load()
{
    m_loadAttempted = true;
    if ( !m_document.Load( m_error ) ) return false;
    m_animationGraph.Reset();
    if ( m_preview ) m_preview->Stop();
    ++m_selectionGeneration;
    m_branch = 3;
    m_status = "Character assets loaded.";
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterPanel::Save()
{
    if ( !m_document.Save( m_error ) ) return false;
    ++m_selectionGeneration;
    m_status = "Character reference saved. Fully restart the application to load this configuration.";
    return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::Discard()
{
    m_document.Discard();
    ++m_selectionGeneration;
    m_error.clear();
    m_status = "Draft discarded.";
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterPanel::HasChanges() const
{
    return m_document.IsModified();
}

//-----------------------------------------------------------------------------------------------
int DesignerCharacterPanel::FindAssetIndexById( std::string const& assetId ) const
{
    auto const& characters = m_document.GetCharacters();
    for ( int index = 0; index < static_cast< int >( characters.size() ); ++index )
    {
        if ( characters[index].m_assetId == assetId ) return index;
    }
    return -1;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterPanel::RequestSelectAsset( std::string const& assetId )
{
    if ( !assetId.empty() && assetId == GetSelectedAssetId() ) return true;
    if ( assetId.empty() )
    {
        m_error = "Choose an available character asset.";
        return false;
    }
    if ( !m_requestedAssetId.empty() || m_requestedAction != Action::None || m_pendingAction != Action::None || m_confirmRequested )
    {
        m_error = "Finish the pending character action before opening another asset.";
        return false;
    }
    if ( m_loadAttempted && FindAssetIndexById( assetId ) < 0 )
    {
        m_error = "The requested character asset is unavailable. Your draft is retained.";
        return false;
    }
    m_requestedAssetId = assetId;
    return true;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerCharacterPanel::GetSelectedAssetId() const
{
    CharacterAssetEntry const* asset = m_document.GetSelectedAsset();
    return asset ? asset->m_assetId : "";
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterPanel::WantsDetailsFocus() const
{
    return m_detailsFocusRequested;
}

//-----------------------------------------------------------------------------------------------
int DesignerCharacterPanel::GetChangeCount() const
{
    return HasChanges() ? 1 : 0;
}

//-----------------------------------------------------------------------------------------------
int DesignerCharacterPanel::GetIssueCount() const
{
    return m_error.empty() ? 0 : 1;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerCharacterPanel::GetObjectName() const
{
    DesignerCharacterEntry const* character = m_document.GetSelectedCharacter();
    return character ? character->m_characterId : "Characters";
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DetachSession()
{
    m_animationGraph.Reset();
    if ( m_preview ) m_preview->Stop();
    m_preview = nullptr;
    m_hasSession = false;
    m_requestedAction = Action::None;
    m_pendingAction = Action::None;
    m_requestedSelection = -1;
    m_requestedAssetId.clear();
    m_pendingCharacterAssetId.clear();
    m_confirmRequested = false;
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::RefreshResources()
{
    m_animationGraph.Reset();
    if ( m_preview ) m_preview->Stop();
    if ( !m_loadAttempted ) return;
    if ( HasChanges() )
    {
        m_status = "Resources refreshed. Character draft retained.";
        return;
    }
    Load();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::CompletePendingAction()
{
    if ( m_pendingAction == Action::Select )
    {
        int selection = -1;
        auto const& characters = m_document.GetCharacters();
        for ( int index = 0; index < static_cast< int >( characters.size() ); ++index )
        {
            if ( characters[index].m_assetId == m_pendingCharacterAssetId ) selection = index;
        }
        if ( m_document.Select( selection, m_error ) )
        {
            m_animationGraph.Reset();
            if ( m_preview ) m_preview->Stop();
            ++m_selectionGeneration;
            m_branch = 3;
            m_status = "Character asset loaded.";
        }
    }
    else if ( m_pendingAction == Action::Reload ) Load();
    m_pendingAction = Action::None;
    m_pendingCharacterAssetId.clear();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::ProcessAction()
{
    if ( !m_requestedAssetId.empty() )
    {
        std::string const assetId = m_requestedAssetId;
        m_requestedAssetId.clear();
        if ( assetId != GetSelectedAssetId() )
        {
            if ( m_requestedAction != Action::None || m_pendingAction != Action::None || m_confirmRequested )
            {
                m_error = "Finish the pending character action before opening another asset.";
            }
            else
            {
                int const selection = FindAssetIndexById( assetId );
                if ( selection < 0 ) m_error = "The requested character asset is unavailable. Your draft is retained.";
                else
                {
                    m_requestedAction = Action::Select;
                    m_requestedSelection = selection;
                }
            }
        }
    }
    Action const action = m_requestedAction;
    m_requestedAction = Action::None;
    if ( action != Action::None && ( m_pendingAction != Action::None || m_confirmRequested ) )
    {
        m_requestedSelection = -1;
        m_error = "Finish the pending character action before opening another asset.";
        return;
    }
    if ( action == Action::Save ) Save();
    else if ( action == Action::Discard ) Discard();
    else if ( action == Action::Select || action == Action::Reload )
    {
        m_pendingAction = action;
        m_pendingCharacterAssetId.clear();
        auto const& characters = m_document.GetCharacters();
        if ( action == Action::Select && m_requestedSelection >= 0 && m_requestedSelection < static_cast< int >( characters.size() ) )
        {
            m_pendingCharacterAssetId = characters[m_requestedSelection].m_assetId;
        }
        if ( HasChanges() ) m_confirmRequested = true;
        else CompletePendingAction();
    }
    m_requestedSelection = -1;
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::EndFrame()
{
    ImGui::PushID( "DesignerCharacterActions" );
    ProcessAction();
    DrawConfirmation();
    ImGui::PopID();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawConfirmation()
{
    if ( m_confirmRequested )
    {
        ImGui::OpenPopup( "Unsaved character draft" );
        m_confirmRequested = false;
    }
    if ( !ImGui::BeginPopupModal( "Unsaved character draft", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) ) return;
    if ( m_pendingAction == Action::None )
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextUnformatted( "Save or discard this character draft before continuing." );
    if ( ImGui::Button( "Save and continue" ) && Save() )
    {
        CompletePendingAction();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if ( ImGui::Button( "Discard and continue" ) )
    {
        CompletePendingAction();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if ( ImGui::Button( "Cancel" ) )
    {
        m_pendingAction = Action::None;
        m_pendingCharacterAssetId.clear();
        ImGui::CloseCurrentPopup();
    }
    if ( !m_error.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
    ImGui::EndPopup();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawActions()
{
    ImGui::BeginDisabled( !m_document.HasSelection() || !HasChanges() );
    if ( DesignerUI::PrimaryButton( "Save XML" ) ) m_requestedAction = Action::Save;
    ImGui::EndDisabled();
    NextCharacterButton( "Discard" );
    ImGui::BeginDisabled( !HasChanges() );
    if ( ImGui::Button( "Discard" ) ) m_requestedAction = Action::Discard;
    ImGui::EndDisabled();
    NextCharacterButton( "Reload XML" );
    if ( ImGui::Button( "Reload XML" ) ) m_requestedAction = Action::Reload;
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawObjectPicker()
{
    std::string const preview = m_document.HasSelection() ? GetObjectName() : "Choose character...";
    ImGui::SetNextItemWidth( ( std::min )( 340.f, ImGui::GetContentRegionAvail().x ) );
    if ( ImGui::BeginCombo( "##CharacterAsset", nullptr, ImGuiComboFlags_HeightLarge | ImGuiComboFlags_CustomPreview ) )
    {
        auto const& characters = m_document.GetCharacters();
        for ( int index = 0; index < static_cast< int >( characters.size() ); ++index )
        {
            ImGui::PushID( index );
            if ( CharacterRowChoice( characters[index].m_characterId.c_str(), index == m_document.GetSelectedIndex() ) && index != m_document.GetSelectedIndex() )
            {
                m_requestedAction = Action::Select;
                m_requestedSelection = index;
            }
            ImGui::PopID();
        }
        if ( characters.empty() ) ImGui::TextDisabled( "No character assets." );
        ImGui::EndCombo();
    }
    DrawCharacterComboPreview( preview );
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawStructure()
{
    if ( !m_document.HasSelection() ) return;
    char const* labels[] = { "Mesh", "Animation set", "Animation graph", "ASC" };
    for ( int branch = 0; branch < IM_ARRAYSIZE( labels ); ++branch )
    {
        if ( ImGui::Selectable( labels[branch], m_branch == branch ) )
        {
            m_branch = branch;
            m_detailsFocusRequested = true;
        }
    }
}

//-----------------------------------------------------------------------------------------------
std::string DesignerCharacterPanel::GetProfileLabel( std::string const& assetId ) const
{
    for ( DesignerCharacterProfile const& profile : m_document.GetProfiles() )
    {
        if ( profile.m_assetId == assetId ) return profile.m_definitionName;
    }
    return "Unavailable";
}

//-----------------------------------------------------------------------------------------------
std::string DesignerCharacterPanel::GetLoadedLabel() const
{
    std::string name;
    if ( !m_document.TryGetLoadedASC( name ) ) return "Unavailable";
    return name;
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawReferences()
{
    DesignerCharacterEntry const* character = m_document.GetSelectedCharacter();
    if ( !character ) return;
    char const* labels[] = { "Mesh", "Animation set", "Animation graph" };
    std::string const* references[] = { &character->m_skeletalMesh, &character->m_animationSet, &character->m_animationGraph };
    if ( !ImGui::BeginTable( "CharacterReferences", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable ) ) return;
    ImGui::TableSetupColumn( "Reference", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize( "Animation graph" ).x );
    ImGui::TableSetupColumn( "Asset", ImGuiTableColumnFlags_WidthStretch );
    for ( int index = 0; index < IM_ARRAYSIZE( labels ); ++index )
    {
        ImGui::PushID( index );
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if ( CharacterRowChoice( labels[index], m_branch == index ) )
        {
            m_branch = index;
            m_detailsFocusRequested = true;
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted( references[index]->c_str() );
        ImGui::PopID();
    }
    ImGui::EndTable();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawBindingTable()
{
    DesignerCharacterEntry const* character = m_document.GetSelectedCharacter();
    if ( !character || !ImGui::BeginTable( "CharacterASCBinding", 3, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable ) ) return;
    ImGui::TableSetupColumn( "Saved ASC" );
    ImGui::TableSetupColumn( "Draft ASC" );
    ImGui::TableSetupColumn( "Loaded ASC" );
    ImGui::TableHeadersRow();
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted( GetProfileLabel( character->m_savedAscAssetId ).c_str() );
    ImGui::TableNextColumn();
    DesignerUI::Text( HasChanges() ? DesignerUI::Tone::Accent : DesignerUI::Tone::Text, GetProfileLabel( m_document.GetDraftASCId() ).c_str() );
    ImGui::TableNextColumn();
    ImGui::TextUnformatted( GetLoadedLabel().c_str() );
    ImGui::EndTable();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawProfile()
{
    DesignerCharacterProfile const* profile = m_document.GetDraftProfile();
    if ( !profile ) return;
    DesignerUI::SectionTitle( "ASC asset preview" );
    ImGui::TextUnformatted( profile->m_definitionName.c_str() );
    if ( ImGui::CollapsingHeader( "Initial attributes", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        if ( ImGui::BeginTable( "CharacterASCAttributes", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable ) )
        {
            ImGui::TableSetupColumn( "Attribute" );
            ImGui::TableSetupColumn( "Value" );
            ImGui::TableHeadersRow();
            for ( DesignerCharacterAttribute const& attribute : profile->m_attributes )
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted( attribute.m_name.c_str() );
                ImGui::TableNextColumn();
                ImGui::TextUnformatted( FormatCharacterAttribute( attribute.m_value ).c_str() );
            }
            ImGui::EndTable();
        }
        if ( profile->m_attributes.empty() ) DesignerUI::Text( DesignerUI::Tone::Muted, "No authored attributes." );
    }
    if ( ImGui::CollapsingHeader( "ASC grants", ImGuiTreeNodeFlags_DefaultOpen ) )
    {
        for ( std::string const& ability : profile->m_grantedAbilities ) ImGui::TextUnformatted( ability.c_str() );
        if ( profile->m_grantedAbilities.empty() ) DesignerUI::Text( DesignerUI::Tone::Muted, "No authored ability grants." );
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawComposition()
{
    if ( !m_document.HasSelection() )
    {
        DesignerUI::Text( DesignerUI::Tone::Muted, "Choose a character." );
        return;
    }
    DesignerUI::SectionTitle( GetObjectName().c_str() );
    if ( m_branch == 2 )
    {
        DrawAnimationGraph();
        return;
    }
    DrawPreview();
    if ( !ImGui::CollapsingHeader( "Character data" ) ) return;
    DrawReferences();
    ImGui::Spacing();
    DrawBindingTable();
    if ( m_document.RequiresReload() ) DesignerUI::Text( DesignerUI::Tone::Warning, "Saved ASC differs from the loaded character." );
    ImGui::Spacing();
    DrawProfile();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawAnimationGraph()
{
    DesignerCharacterEntry const& character = *m_document.GetSelectedCharacter();
    m_animationGraph.SetSource( character.m_assetId, character.m_animationGraph, character.m_animationSet );
    ImVec2 const available = ImGui::GetContentRegionAvail();
    float const font = ImGui::GetFontSize();
    bool const sideBySide = available.x >= font * 43.f;
    float const gap = ImGui::GetStyle().ItemSpacing.x;
    float const graphWidth = sideBySide ? ( available.x - gap ) * .58f : available.x;
    float const graphHeight = sideBySide ? available.y : available.y * .52f;
    std::string sequence;
    if ( ImGui::BeginChild( "State graph", ImVec2( graphWidth, ( std::max )( font * 10.f, graphHeight ) ), ImGuiChildFlags_Borders ) )
    {
        if ( m_animationGraph.Draw( sequence ) ) m_detailsFocusRequested = true;
    }
    ImGui::EndChild();
    if ( sideBySide ) ImGui::SameLine();
    ImGui::BeginChild( "Clip preview", ImVec2( 0.f, ( std::max )( font * 10.f, ImGui::GetContentRegionAvail().y ) ), ImGuiChildFlags_Borders );
    DesignerUI::SectionTitle( "Character preview" );
    DrawPreview();
    ImGui::EndChild();

    if ( sequence.empty() || m_hasSession || !m_preview ) return;
    CharacterPreviewStatus const& preview = m_preview->GetStatus();
    if ( !preview.m_hasModel || preview.m_assetId != character.m_assetId ) return;
    auto const& animations = m_preview->GetAnimations();
    if ( std::find( animations.begin(), animations.end(), sequence ) == animations.end() ) return;
    m_preview->RequestAnimation( sequence );
    m_preview->RequestPlay();
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawPreview()
{
    if ( m_hasSession )
    {
        DesignerUI::Text( DesignerUI::Tone::Muted, "Stop the game to preview this character." );
        return;
    }
    if ( !m_preview )
    {
        DesignerUI::Text( DesignerUI::Tone::Muted, "Character preview is unavailable." );
        return;
    }
    DesignerCharacterEntry const* character = m_document.GetSelectedCharacter();
    if ( !character ) return;
    CharacterPreviewRequest request;
    request.m_assetId        = character->m_assetId;
    request.m_characterId    = character->m_characterId;
    request.m_skeletalMesh   = character->m_skeletalMesh;
    request.m_animationSet   = character->m_animationSet;
    request.m_animationGraph = character->m_animationGraph;
    m_preview->SetVisible( true );
    m_preview->RequestShow( request );

    CharacterPreviewStatus const& status = m_preview->GetStatus();
    bool const ready = status.m_hasModel && status.m_assetId == character->m_assetId;
    auto const& animations = m_preview->GetAnimations();
    std::string animation;
    ImGui::BeginDisabled( !ready || animations.empty() );
    ImGui::SetNextItemWidth( ( std::min )( 260.f, ImGui::GetContentRegionAvail().x ) );
    if ( ImGui::BeginCombo( "##CharacterAnimation", nullptr, ImGuiComboFlags_HeightLarge | ImGuiComboFlags_CustomPreview ) )
    {
        for ( std::string const& sequence : animations )
        {
            ImGui::PushID( sequence.c_str() );
            if ( CharacterRowChoice( sequence.c_str(), sequence == status.m_sequenceId ) && sequence != status.m_sequenceId ) animation = sequence;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    DrawCharacterComboPreview( ready && !status.m_sequenceId.empty() ? status.m_sequenceId : "Animation" );
    if ( !animation.empty() ) m_preview->RequestAnimation( animation );
    char const* playLabel = status.m_playing ? "Pause" : "Play";
    NextCharacterButton( playLabel );
    if ( ImGui::Button( playLabel ) )
    {
        if ( status.m_playing ) m_preview->RequestPause();
        else m_preview->RequestPlay();
    }
    NextCharacterButton( "Replay" );
    if ( ImGui::Button( "Replay" ) ) m_preview->RequestReplay();
    ImGui::EndDisabled();
    NextCharacterButton( "Reset view" );
    ImGui::BeginDisabled( !ready );
    if ( ImGui::Button( "Reset view" ) ) m_preview->ResetCamera();
    ImGui::EndDisabled();
    if ( ready ) ImGui::Text( "%.2f / %.2f s", status.m_elapsedSeconds, status.m_durationSeconds );
    if ( !status.m_error.empty() )
    {
        DesignerUI::WrappedText( DesignerUI::Tone::Error, status.m_error.c_str() );
        if ( ImGui::Button( "Retry preview" ) )
        {
            m_preview->Stop();
            m_preview->SetVisible( true );
            m_preview->RequestShow( request );
        }
    }

    float const aspect = m_preview->GetImageAspect();
    float const availableWidth = ( std::max )( 1.f, ImGui::GetContentRegionAvail().x );
    float const availableHeight = ( std::max )( 80.f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() - 8.f );
    float const width = ( std::min )( availableWidth, availableHeight * aspect );
    ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( availableWidth - width ) * .5f );
    ImGui::InvisibleButton( "##CharacterViewport", ImVec2( width, width / aspect ) );
    ImVec2 const minimum = ImGui::GetItemRectMin();
    ImVec2 const maximum = ImGui::GetItemRectMax();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ID3D11ShaderResourceView* image = ready ? m_preview->GetImage() : nullptr;
    if ( image ) drawList->AddImage( reinterpret_cast< ImTextureID >( image ), minimum, maximum );
    else
    {
        drawList->AddRectFilled( minimum, maximum, ImGui::GetColorU32( ImGuiCol_FrameBg ) );
        char const* message = !status.m_error.empty() ? "Preview unavailable" : "Preparing character preview...";
        ImVec2 const size = ImGui::CalcTextSize( message );
        ImVec2 const center( ( minimum.x + maximum.x - size.x ) * .5f, ( minimum.y + maximum.y - size.y ) * .5f );
        drawList->AddText( center, ImGui::GetColorU32( ImGuiCol_TextDisabled ), message );
    }
    drawList->AddRect( minimum, maximum, ImGui::GetColorU32( ImGuiCol_Border ) );
    if ( ready && ImGui::IsItemHovered() )
    {
        ImGui::SetItemKeyOwner( ImGuiKey_MouseWheelY );
        float const wheel = ImGui::GetIO().MouseWheel;
        if ( wheel != 0.f ) m_preview->Zoom( wheel );
    }
    if ( ready && ImGui::IsItemActive() && ImGui::IsMouseDragging( ImGuiMouseButton_Left ) )
    {
        ImVec2 const delta = ImGui::GetIO().MouseDelta;
        m_preview->Orbit( -delta.x * .35f, delta.y * .35f );
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawASC()
{
    DesignerUI::SectionTitle( "ASC" );
    float const resetWidth = ImGui::CalcTextSize( "Reset" ).x + ImGui::GetStyle().FramePadding.x * 2.f;
    ImGui::SetNextItemWidth( ( std::max )( 1.f, ImGui::GetContentRegionAvail().x - resetWidth - ImGui::GetStyle().ItemSpacing.x ) );
    std::string const preview = GetProfileLabel( m_document.GetDraftASCId() );
    std::string requestedASC;
    ImGui::PushID( static_cast< int >( m_selectionGeneration ) );
    if ( ImGui::BeginCombo( "##CharacterASC", nullptr, ImGuiComboFlags_HeightLarge | ImGuiComboFlags_CustomPreview ) )
    {
        for ( DesignerCharacterProfile const& profile : m_document.GetProfiles() )
        {
            ImGui::PushID( profile.m_assetId.c_str() );
            bool const selected = profile.m_assetId == m_document.GetDraftASCId();
            if ( CharacterRowChoice( profile.m_definitionName.c_str(), selected ) && !selected )
            {
                requestedASC = profile.m_assetId;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    DrawCharacterComboPreview( preview );
    ImGui::PopID();
    if ( !requestedASC.empty() && m_document.SetASC( requestedASC, m_error ) ) m_status = "ASC reference modified.";
    ImGui::SameLine();
    ImGui::BeginDisabled( !HasChanges() );
    if ( ImGui::Button( "Reset" ) )
    {
        m_document.ResetASC();
        ++m_selectionGeneration;
        m_error.clear();
        m_status = "ASC reset to Saved.";
    }
    ImGui::EndDisabled();
    DesignerCharacterProfile const* profile = m_document.GetDraftProfile();
    if ( profile )
    {
        ImGui::TextUnformatted( profile->m_definitionName.c_str() );
        DesignerUI::WrappedText( DesignerUI::Tone::Muted, profile->m_path.c_str() );
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawDetails()
{
    DesignerCharacterEntry const* character = m_document.GetSelectedCharacter();
    if ( !character ) return;
    if ( m_branch == 3 ) DrawASC();
    else if ( m_branch == 2 )
    {
        m_animationGraph.SetSource( character->m_assetId, character->m_animationGraph, character->m_animationSet );
        m_animationGraph.DrawDetails();
    }
    else
    {
        char const* labels[] = { "Mesh", "Animation set" };
        std::string const* references[] = { &character->m_skeletalMesh, &character->m_animationSet };
        if ( m_branch >= 0 && m_branch < IM_ARRAYSIZE( labels ) )
        {
            DesignerUI::SectionTitle( labels[m_branch] );
            ImGui::TextUnformatted( references[m_branch]->c_str() );
            DesignerUI::Text( DesignerUI::Tone::Muted, "Read-only reference" );
        }
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawChanges()
{
    if ( HasChanges() ) DrawBindingTable();
    else DesignerUI::Text( DesignerUI::Tone::Muted, "No differences." );
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawIssues()
{
    if ( !m_error.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
    else DesignerUI::Text( DesignerUI::Tone::Success, "No issues." );
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawRuntime()
{
    DesignerUI::SectionTitle( "Loaded character reference" );
    if ( !m_document.HasSelection() ) return;
    DrawBindingTable();
    DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Loaded ASC shows the current character definition. Restart the application to load new or edited ASC assets." );
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawXml()
{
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
void DesignerCharacterPanel::DrawStatus()
{
    if ( !m_error.empty() ) DesignerUI::Text( DesignerUI::Tone::Error, m_error.c_str() );
    else if ( HasChanges() ) DesignerUI::Text( DesignerUI::Tone::Warning, "Character draft modified." );
    else DesignerUI::Text( DesignerUI::Tone::Muted, m_status.c_str() );
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterPanel::DrawRegion( DesignerWorkspaceRegion region )
{
    ImGui::PushID( "DesignerCharacters" );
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
