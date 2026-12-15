#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerAssetBrowser.hpp"
#include "Game/AbilityAssetLibrary.hpp"
#include "Game/AbilitySystemComponentAssetLibrary.hpp"
#include "Game/AnimationGraphAssetLibrary.hpp"
#include "Game/CharacterAssetLibrary.hpp"
#include "Game/GameplayEffectAssetLibrary.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/DesignerUI.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <set>
#include <utility>

struct AssetCategory
{
    DesignerAssetType m_type;
    char const*       m_label;
    char const*       m_searchHint;
};

static constexpr std::array<AssetCategory, 6> ASSET_CATEGORIES = {{
    { DesignerAssetType::Ability,        "Abilities",        "Search abilities" },
    { DesignerAssetType::Effect,         "Effects",          "Search effects" },
    { DesignerAssetType::Particle,       "Particles",        "Search particles" },
    { DesignerAssetType::Character,      "Characters",       "Search characters" },
    { DesignerAssetType::ASC,            "ASC",              "Search ASC" },
    { DesignerAssetType::AnimationGraph, "Animation Graphs", "Search animation graphs" },
}};

//-----------------------------------------------------------------------------------------------
static AssetCategory const* FindAssetCategory( DesignerAssetType type )
{
    for ( AssetCategory const& category : ASSET_CATEGORIES )
    {
        if ( category.m_type == type ) return &category;
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
static bool CompareAssetEntries( DesignerAssetEntry const& first, DesignerAssetEntry const& second )
{
    if ( first.m_key.m_type != second.m_key.m_type ) return first.m_key.m_type < second.m_key.m_type;
    if ( first.m_displayName != second.m_displayName ) return first.m_displayName < second.m_displayName;
    return first.m_key.m_id < second.m_key.m_id;
}

//-----------------------------------------------------------------------------------------------
static std::string ReadableAssetName( DesignerAssetEntry const& entry )
{
    char const* prefix = "";
    switch ( entry.m_key.m_type )
    {
        case DesignerAssetType::Ability:        prefix = "GA_"; break;
        case DesignerAssetType::Effect:         prefix = "GE_"; break;
        case DesignerAssetType::Character:      prefix = "CH_"; break;
        case DesignerAssetType::ASC:            prefix = "ASC_"; break;
        case DesignerAssetType::AnimationGraph: prefix = "AG_"; break;
        case DesignerAssetType::Particle:       break;
    }
    std::size_t const prefixLength = std::char_traits<char>::length( prefix );
    if ( prefixLength == 0 || entry.m_name.compare( 0, prefixLength, prefix ) != 0 ) return entry.m_name;

    std::string name = entry.m_name.substr( prefixLength );
    if ( entry.m_key.m_type == DesignerAssetType::Effect && name.compare( 0, 5, "Buff_" ) == 0 ) name.erase( 0, 5 );

    std::string display;
    for ( std::size_t index = 0; index < name.size(); ++index )
    {
        unsigned char const current = static_cast<unsigned char>( name[index] );
        if ( current == '_' )
        {
            if ( !display.empty() && display.back() != ' ' ) display.push_back( ' ' );
            continue;
        }
        if ( index > 0 && std::isupper( current ) )
        {
            unsigned char const previous = static_cast<unsigned char>( name[index - 1] );
            bool const nextIsLower = index + 1 < name.size() && std::islower( static_cast<unsigned char>( name[index + 1] ) );
            bool const boundary = std::islower( previous ) || std::isdigit( previous ) || ( std::isupper( previous ) && nextIsLower );
            if ( boundary && !display.empty() && display.back() != ' ' ) display.push_back( ' ' );
        }
        display.push_back( static_cast<char>( current ) );
    }
    while ( !display.empty() && display.back() == ' ' ) display.pop_back();
    return display.empty() ? entry.m_name : display;
}

//-----------------------------------------------------------------------------------------------
static std::string AssetSourceLabel( DesignerAssetEntry const& entry )
{
    std::filesystem::path const path = std::filesystem::u8path( entry.m_path );
    std::string const relative = path.parent_path().filename().u8string() + " / " + path.filename().u8string();
    return entry.m_name + "  |  " + relative;
}

//-----------------------------------------------------------------------------------------------
static void ContinueAssetControlRow( float width )
{
    float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if ( ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right ) ImGui::SameLine();
}

//-----------------------------------------------------------------------------------------------
static float AssetButtonWidth( char const* label )
{
    return ImGui::CalcTextSize( label ).x + ImGui::GetStyle().FramePadding.x * 2.f;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAssetKey::operator==( DesignerAssetKey const& other ) const
{
    return m_type == other.m_type && m_id == other.m_id;
}

struct DesignerAssetBrowser::State
{
    DesignerAssetBrowserDirectories m_directories;
    std::vector<DesignerAssetEntry>  m_assets;
    std::optional<DesignerAssetKey>  m_selected;
    ImGuiTextFilter                 m_search;
    DesignerAssetType               m_category             = DesignerAssetType::Ability;
    std::string                     m_error;
    bool                            m_initialized          = false;
    bool                            m_selectionInitialized = false;
    bool                            m_resetListScroll      = false;

    //-----------------------------------------------------------------------------------------------
    DesignerAssetEntry const* Find( DesignerAssetKey const& key ) const
    {
        for ( DesignerAssetEntry const& entry : m_assets )
        {
            if ( entry.m_key == key ) return &entry;
        }
        return nullptr;
    }

    //-----------------------------------------------------------------------------------------------
    bool Refresh( std::string& error )
    {
        AbilityAssetLibrary abilities( m_directories.m_abilities );
        GameplayEffectAssetLibrary effects( m_directories.m_effects );
        CharacterAssetLibrary characters( m_directories.m_characters );
        AbilitySystemComponentAssetLibrary components( m_directories.m_asc );
        AnimationGraphAssetLibrary graphs( m_directories.m_animationGraphs );
        if ( !abilities.Refresh( error ) || !effects.Refresh( error ) || !characters.Refresh( error ) || !components.Refresh( error ) ||
             ( !m_directories.m_animationGraphs.empty() && !graphs.Refresh( error ) ) )
        {
            m_error = error;
            return false;
        }

        std::vector<DesignerAssetEntry> candidate;
        for ( AbilityAssetEntry const& entry : abilities.GetAssets() )
        {
            candidate.push_back( { { DesignerAssetType::Ability, entry.m_asset.GetId() }, entry.m_asset.GetDisplayName(), entry.m_path, entry.m_asset.GetAbilityTag() } );
        }
        for ( GameplayEffectAssetEntry const& entry : effects.GetAssets() )
        {
            candidate.push_back( { { DesignerAssetType::Effect, entry.m_assetId }, entry.m_name, entry.m_path, entry.m_effectId } );
        }
        for ( ParticleEffectAssetInfo const& entry : ParticleEffectDefinition::GetAssets() )
        {
            candidate.push_back( { { DesignerAssetType::Particle, entry.m_id }, entry.m_name, entry.m_path, {} } );
        }
        for ( CharacterAssetEntry const& entry : characters.GetAssets() )
        {
            candidate.push_back( { { DesignerAssetType::Character, entry.m_assetId }, entry.m_name, entry.m_path, entry.m_characterId } );
        }
        for ( AbilitySystemComponentAssetEntry const& entry : components.GetAssets() )
        {
            candidate.push_back( { { DesignerAssetType::ASC, entry.m_assetId }, entry.m_name, entry.m_path, entry.m_definitionName } );
        }
        for ( AnimationGraphAssetEntry const& entry : graphs.GetAssets() )
        {
            candidate.push_back( { { DesignerAssetType::AnimationGraph, entry.m_assetId }, entry.m_name, entry.m_path, entry.m_graphId } );
        }

        std::set<std::pair<DesignerAssetType, std::string>> keys;
        for ( DesignerAssetEntry& entry : candidate )
        {
            if ( entry.m_key.m_id.empty() || entry.m_name.empty() || entry.m_path.empty() || !keys.emplace( entry.m_key.m_type, entry.m_key.m_id ).second )
            {
                error = "The asset catalog contains an invalid or duplicate asset ID.";
                m_error = error;
                return false;
            }
            entry.m_displayName = ReadableAssetName( entry );
        }
        std::sort( candidate.begin(), candidate.end(), CompareAssetEntries );
        m_assets = std::move( candidate );
        ReviewSelection();
        m_initialized = true;
        m_error.clear();
        error.clear();
        return true;
    }

    //-----------------------------------------------------------------------------------------------
    void InitializeSelection( std::optional<DesignerAssetKey> const& openAsset )
    {
        if ( m_selectionInitialized ) return;
        if ( openAsset && FindAssetCategory( openAsset->m_type ) )
        {
            m_category = openAsset->m_type;
            m_selected = openAsset;
            ReviewSelection();
        }
        m_selectionInitialized = true;
    }

    //-----------------------------------------------------------------------------------------------
    bool PassesFilter( DesignerAssetEntry const& entry ) const
    {
        if ( entry.m_key.m_type != m_category ) return false;
        if ( !m_search.IsActive() ) return true;
        std::string const searchable = entry.m_displayName + " " + entry.m_name + " " + entry.m_definitionName + " " + entry.m_path;
        return m_search.PassFilter( searchable.c_str() );
    }

    //-----------------------------------------------------------------------------------------------
    DesignerAssetEntry const* ReviewSelection()
    {
        if ( !m_selected ) return nullptr;
        DesignerAssetEntry const* selected = Find( *m_selected );
        if ( selected && PassesFilter( *selected ) ) return selected;
        m_selected.reset();
        return nullptr;
    }

    //-----------------------------------------------------------------------------------------------
    void DrawCategories( bool wrap )
    {
        DesignerUI::Text( DesignerUI::Tone::Muted, "Categories" );
        ImGui::PushStyleVar( ImGuiStyleVar_SelectableTextAlign, ImVec2( 0.f, 0.5f ) );
        float const width = std::max( 1.f, ImGui::GetContentRegionAvail().x );
        bool first = true;
        for ( AssetCategory const& category : ASSET_CATEGORIES )
        {
            float const controlWidth = wrap ? std::min( width, AssetButtonWidth( category.m_label ) ) : 0.f;
            if ( wrap && !first ) ContinueAssetControlRow( controlWidth );
            bool const selected = category.m_type == m_category;
            if ( selected ) ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextLink ) );
            bool const pressed = ImGui::Selectable( category.m_label, selected, ImGuiSelectableFlags_None, ImVec2( controlWidth, ImGui::GetFrameHeight() ) );
            if ( selected ) ImGui::PopStyleColor();
            if ( wrap && width < ImGui::CalcTextSize( category.m_label ).x && ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", category.m_label );
            if ( pressed && !selected )
            {
                m_category = category.m_type;
                m_search.Clear();
                m_selected.reset();
                m_resetListScroll = true;
            }
            first = false;
        }
        ImGui::PopStyleVar();
    }

    //-----------------------------------------------------------------------------------------------
    void DrawToolbar( char const* searchHint, std::optional<DesignerAssetKey>& requested )
    {
        float const available = ImGui::GetContentRegionAvail().x;
        float const openWidth = AssetButtonWidth( "Open" );
        float const refreshWidth = AssetButtonWidth( "Refresh" );
        float const actionWidth = openWidth + refreshWidth + ImGui::GetStyle().ItemSpacing.x * 2.f;
        float const minSearchWidth = ImGui::CalcTextSize( searchHint ).x + ImGui::GetStyle().FramePadding.x * 2.f;
        float const searchWidth = available >= actionWidth + minSearchWidth ? available - actionWidth : available;
        ImGui::SetNextItemWidth( std::clamp( searchWidth, 1.f, ImGui::GetFontSize() * 24.f ) );
        char const* hint = available >= minSearchWidth ? searchHint : "Search";
        if ( ImGui::InputTextWithHint( "##AssetSearch", hint, m_search.InputBuf, IM_ARRAYSIZE( m_search.InputBuf ) ) )
        {
            m_search.Build();
            m_resetListScroll = true;
        }
        ReviewSelection();
        ContinueAssetControlRow( openWidth );
        ImGui::BeginDisabled( !m_selected );
        if ( ImGui::Button( "Open" ) ) requested = m_selected;
        ImGui::EndDisabled();
        ContinueAssetControlRow( refreshWidth );
        if ( ImGui::Button( "Refresh" ) )
        {
            std::string error;
            Refresh( error );
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawRows( std::optional<DesignerAssetKey> const& openAsset, std::optional<DesignerAssetKey>& requested )
    {
        std::vector<std::size_t> visible;
        for ( std::size_t index = 0; index < m_assets.size(); ++index )
        {
            if ( PassesFilter( m_assets[index] ) ) visible.push_back( index );
        }
        ImGuiListClipper clipper;
        clipper.Begin( static_cast<int>( visible.size() ) );
        while ( clipper.Step() )
        {
            for ( int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index )
            {
                DesignerAssetEntry const& entry = m_assets[visible[static_cast<std::size_t>( index )]];
                ImGui::PushID( static_cast<int>( entry.m_key.m_type ) );
                ImGui::PushID( entry.m_key.m_id.c_str() );
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex( 0 );
                ImVec2 const position = ImGui::GetCursorScreenPos();
                float const textWidth = ImGui::GetContentRegionAvail().x;
                bool const selected = m_selected && *m_selected == entry.m_key;
                if ( ImGui::Selectable( "##AssetRow", selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick, ImVec2( 0.f, ImGui::GetTextLineHeight() ) ) )
                {
                    m_selected = entry.m_key;
                    if ( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) requested = entry.m_key;
                }
                if ( ImGui::IsItemFocused() && ImGui::IsKeyPressed( ImGuiKey_Enter, false ) )
                {
                    m_selected = entry.m_key;
                    requested = entry.m_key;
                }
                bool const hovered = ImGui::IsItemHovered();
                ImDrawList* drawList = ImGui::GetWindowDrawList();
                drawList->PushClipRect( position, ImVec2( position.x + textWidth, position.y + ImGui::GetTextLineHeight() ), true );
                drawList->AddText( position, ImGui::GetColorU32( ImGuiCol_Text ), entry.m_displayName.c_str(), entry.m_displayName.c_str() + entry.m_displayName.size() );
                drawList->PopClipRect();
                if ( hovered ) ImGui::SetTooltip( "%s\n%s", entry.m_name.c_str(), entry.m_path.c_str() );
                ImGui::TableSetColumnIndex( 1 );
                if ( openAsset && *openAsset == entry.m_key ) DesignerUI::Text( DesignerUI::Tone::Accent, "Open" );
                ImGui::PopID();
                ImGui::PopID();
            }
        }
        if ( visible.empty() )
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex( 0 );
            ImGui::TextDisabled( "No matching assets." );
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawAssetList( std::optional<DesignerAssetKey> const& openAsset, std::optional<DesignerAssetKey>& requested )
    {
        float const footerHeight = ImGui::GetTextLineHeightWithSpacing() * ( m_error.empty() ? 1.f : 2.f );
        float const minTableHeight = ImGui::GetFrameHeightWithSpacing() * 2.f;
        float const tableHeight = std::max( minTableHeight, ImGui::GetContentRegionAvail().y - footerHeight );
        ImGuiTableFlags const flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings;
        if ( m_resetListScroll ) ImGui::SetNextWindowScroll( ImVec2( -1.f, 0.f ) );
        if ( ImGui::BeginTable( "AssetsTable", 2, flags, ImVec2( 0.f, tableHeight ) ) )
        {
            m_resetListScroll = false;
            ImGui::TableSetupScrollFreeze( 0, 1 );
            ImGui::TableSetupColumn( "Name", ImGuiTableColumnFlags_WidthStretch );
            ImGui::TableSetupColumn( "Editor", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize | ImGuiTableColumnFlags_NoHeaderLabel, ImGui::CalcTextSize( "Editor" ).x );
            ImGui::TableHeadersRow();
            DrawRows( openAsset, requested );
            ImGui::EndTable();
        }
    }

    //-----------------------------------------------------------------------------------------------
    void DrawFooter()
    {
        if ( DesignerAssetEntry const* selected = ReviewSelection() )
        {
            std::string const source = AssetSourceLabel( *selected );
            DesignerUI::WrappedText( DesignerUI::Tone::Muted, source.c_str() );
            if ( ImGui::IsItemHovered() ) ImGui::SetTooltip( "%s", selected->m_path.c_str() );
        }
        else DesignerUI::WrappedText( DesignerUI::Tone::Muted, "No asset selected." );
        if ( !m_error.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
    }
};

//-----------------------------------------------------------------------------------------------
DesignerAssetBrowser::DesignerAssetBrowser( DesignerAssetBrowserDirectories directories )
    : m_state( std::make_unique<State>() )
{
    m_state->m_directories = std::move( directories );
}

//-----------------------------------------------------------------------------------------------
DesignerAssetBrowser::~DesignerAssetBrowser() = default;

//-----------------------------------------------------------------------------------------------
bool DesignerAssetBrowser::Refresh( std::string& error )
{
    return m_state->Refresh( error );
}

//-----------------------------------------------------------------------------------------------
std::optional<DesignerAssetKey> DesignerAssetBrowser::Draw( std::optional<DesignerAssetKey> const& openAsset )
{
    State& state = *m_state;
    if ( !state.m_initialized )
    {
        std::string error;
        state.Refresh( error );
        state.m_initialized = true;
    }
    state.InitializeSelection( openAsset );

    std::optional<DesignerAssetKey> requested;
    float const fontSize = ImGui::GetFontSize();
    float const available = ImGui::GetContentRegionAvail().x;
    float railWidth = fontSize * 8.8f;
    for ( AssetCategory const& category : ASSET_CATEGORIES )
    {
        float const labelWidth = ImGui::CalcTextSize( category.m_label ).x + ImGui::GetStyle().WindowPadding.x * 2.f;
        railWidth = std::max( railWidth, labelWidth );
    }
    bool const wide = available >= std::max( fontSize * 25.f, railWidth + fontSize * 17.f );
    if ( wide )
    {
        if ( ImGui::BeginChild( "AssetCategories", ImVec2( railWidth, 0.f ), ImGuiChildFlags_Borders ) )
        {
            state.DrawCategories( false );
        }
        ImGui::EndChild();
        ImGui::SameLine();
    }

    ImGuiChildFlags const padding = wide ? ImGuiChildFlags_AlwaysUseWindowPadding : ImGuiChildFlags_None;
    ImGui::PushStyleColor( ImGuiCol_ChildBg, ImGui::GetStyleColorVec4( ImGuiCol_WindowBg ) );
    if ( ImGui::BeginChild( "AssetBrowserContent", ImVec2( 0.f, 0.f ), padding ) )
    {
        if ( !wide )
        {
            state.DrawCategories( true );
            ImGui::Separator();
        }
        AssetCategory const& category = *FindAssetCategory( state.m_category );
        state.DrawToolbar( category.m_searchHint, requested );
        ImGui::Separator();
        ImGui::TextUnformatted( category.m_label );
        state.DrawAssetList( openAsset, requested );
        state.DrawFooter();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    return requested;
}

//-----------------------------------------------------------------------------------------------
std::vector<DesignerAssetEntry> const& DesignerAssetBrowser::GetAssets() const
{
    return m_state->m_assets;
}

//-----------------------------------------------------------------------------------------------
DesignerAssetEntry const* DesignerAssetBrowser::FindAsset( DesignerAssetKey const& key ) const
{
    return m_state->Find( key );
}
