#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerParticleGraphPanel.hpp"
#include "Game/DesignerParticleDocument.hpp"
#include "ThirdParty/ImGuiNodeEditor/imgui_node_editor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#ifdef OPAQUE
#undef OPAQUE
#endif

static ImColor const PARTICLE_GRAPH_TEXT  ( 205, 214, 244 );
static ImColor const PARTICLE_GRAPH_MUTED ( 166, 173, 200 );
static ImColor const PARTICLE_GRAPH_BLUE  ( 137, 180, 250 );
static ImColor const PARTICLE_GRAPH_MAUVE ( 203, 166, 247 );
static ImColor const PARTICLE_GRAPH_TEAL  ( 148, 226, 213 );
static ImColor const PARTICLE_GRAPH_PEACH ( 250, 179, 135 );

struct DesignerParticleGraphPanel::State
{
    struct ModuleRow
    {
        ax::NodeEditor::NodeId  m_node;
        ParticleGraphSelection m_selection;
        ImVec2                 m_minimum;
        ImVec2                 m_maximum;
        ImColor                m_accent;
    };

    ax::NodeEditor::EditorContext* m_editor = nullptr;
    std::string                    m_assetId;
    std::vector< std::string >     m_layerNames;
    std::vector< ModuleRow >       m_rows;
    ParticleGraphSelection         m_lastSelection;
    ParticleGraphSelection         m_pressedSelection;
    ax::NodeEditor::NodeId         m_pressedNode;
    bool                           m_hasSelection = false;

    ~State();
    void CloseEditor();
    void Refresh( DesignerParticleDocument const& document );
    void DrawCards( DesignerParticleDocument const& document, ParticleGraphSelection const& selection, bool arrange );
    void DrawRow( ax::NodeEditor::NodeId node, ParticleGraphSelection const& rowSelection,
        char const* title, std::string const& summary, ImColor const& accent, float width );
    void DecorateRows( ax::NodeEditor::NodeId node, ParticleGraphSelection const& selection ) const;
    bool ReadClick( bool allowSelection, ParticleGraphSelection& selection );
};

//-----------------------------------------------------------------------------------------------
static bool SameParticleSelection( ParticleGraphSelection const& first, ParticleGraphSelection const& second )
{
    return first.m_layerIndex == second.m_layerIndex && first.m_module == second.m_module;
}

//-----------------------------------------------------------------------------------------------
static char const* ParticleRenderName( ParticleRenderMode mode )
{
    switch ( mode )
    {
    case ParticleRenderMode::Billboard:   return "Billboard";
    case ParticleRenderMode::GroundPlane: return "Ground plane";
    case ParticleRenderMode::Ribbon:      return "Ribbon";
    }
    return "Unknown renderer";
}

//-----------------------------------------------------------------------------------------------
static char const* ParticleBlendName( BlendMode mode )
{
    switch ( mode )
    {
        case BlendMode::ALPHA:    return "Alpha";
        case BlendMode::ADDITIVE: return "Additive";
        case BlendMode::OPAQUE:   return "Opaque";
        default:                 return "Invalid";
    }
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleTextureName( std::string const& path )
{
    size_t const separator = path.find_last_of( "/\\" );
    return separator == std::string::npos ? path : path.substr( separator + 1 );
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleInitializeSummary( DesignerParticleLayerDraft const& layer )
{
    char summary[ 160 ];
    std::snprintf( summary, sizeof( summary ), "Size  %.2f - %.2f\nLifetime  %.2f - %.2f s",
        layer.m_sizeRange.m_min, layer.m_sizeRange.m_max,
        layer.m_lifetimeRange.m_min, layer.m_lifetimeRange.m_max );
    return summary;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleGraphRange( char const* name, FloatRange const& range, char const* unit )
{
    char summary[ 144 ];
    std::snprintf( summary, sizeof( summary ), "\n%s  %.2f - %.2f %s", name, range.m_min, range.m_max, unit );
    return summary;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleMovementSummary( DesignerParticleLayerDraft const& layer )
{
    std::string summary;
    switch ( layer.m_motionMode )
    {
        case ParticleMotionMode::Directional:
            summary = "\nDirectional";
            summary += ParticleGraphRange( "Yaw", layer.m_yawRange, "deg" );
            summary += ParticleGraphRange( "Pitch", layer.m_pitchRange, "deg" );
            summary += ParticleGraphRange( "Roll", layer.m_rollRange, "deg" );
            summary += ParticleGraphRange( "Speed", layer.m_speedRange, "m/s" );
            break;
        case ParticleMotionMode::Radial:
            summary = "\nRadial";
            summary += ParticleGraphRange( "Spawn radius", layer.m_spawnRadiusRange, "m" );
            summary += ParticleGraphRange( "Radial speed", layer.m_radialSpeedRange, "m/s" );
            summary += ParticleGraphRange( "Tangential speed", layer.m_tangentialSpeedRange, "m/s" );
            summary += ParticleGraphRange( "Vertical speed", layer.m_verticalSpeedRange, "m/s" );
            break;
        case ParticleMotionMode::Helix:
            summary = "\nHelix";
            summary += ParticleGraphRange( "Radius", layer.m_helixRadiusRange, "m" );
            summary += ParticleGraphRange( "Axis distance", layer.m_helixAxisRange, "m" );
            summary += ParticleGraphRange( "Angular speed", layer.m_helixAngularSpeedRange, "deg/s" );
            summary += ParticleGraphRange( "Axis speed", layer.m_helixAxisSpeedRange, "m/s" );
            break;
    }
    summary += layer.m_useLocalSpace ? "\nLocal space" : "\nWorld space";
    if ( layer.m_useLocalTransform ) summary += " / attachment transform";
    return summary;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleEmissionSummary( DesignerParticleLayerDraft const& layer )
{
    if ( !layer.m_looping && layer.m_burstCount > 0 && layer.m_spawnRate == 0.f && layer.m_emissionDuration == 0.f )
    {
        return "Burst  " + std::to_string( layer.m_burstCount ) + " particles";
    }
    if ( layer.m_burstCount == 0 && std::isfinite( layer.m_spawnRate ) && layer.m_spawnRate > 0.f )
    {
        char summary[ 160 ];
        if ( layer.m_looping && layer.m_emissionDuration == 0.f )
        {
            std::snprintf( summary, sizeof( summary ), "Until Removed\nRate  %.2f /s", layer.m_spawnRate );
            return summary;
        }
        if ( !layer.m_looping && std::isfinite( layer.m_emissionDuration ) && layer.m_emissionDuration > 0.f )
        {
            std::snprintf( summary, sizeof( summary ), "Rate  %.2f /s\nDuration  %.2f s", layer.m_spawnRate, layer.m_emissionDuration );
            return summary;
        }
    }
    return "Invalid emission settings";
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleRenderSummary( DesignerParticleLayerDraft const& layer )
{
    std::string summary = std::string( ParticleRenderName( layer.m_renderMode ) ) + " / " + ParticleBlendName( layer.m_blendMode );
    summary += "\n" + ParticleTextureName( layer.m_texturePath );
    char values[ 192 ];
    std::snprintf( values, sizeof( values ), "\nEmissive  %.2f", layer.m_emissiveIntensity );
    summary += values;
    if ( layer.m_renderMode == ParticleRenderMode::Ribbon )
    {
        std::snprintf( values, sizeof( values ), "\nWidth  %.2f to %.2f m\nPoint life  %.3g s\nSample  %.3g s / %d points",
            layer.m_ribbonWidthStart, layer.m_ribbonWidthEnd, layer.m_ribbonPointLifetime, layer.m_ribbonSampleInterval, layer.m_ribbonMaxPoints );
        summary += values;
    }
    return summary;
}

//-----------------------------------------------------------------------------------------------
static bool SameParticleCurve( std::vector< ParticleFloatKeyframe > const& first,
    std::vector< ParticleFloatKeyframe > const& second )
{
    if ( first.size() != second.size() )
    {
        return false;
    }
    for ( size_t index = 0; index < first.size(); ++index )
    {
        if ( first[ index ].m_time != second[ index ].m_time || first[ index ].m_value != second[ index ].m_value )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleCurveSummary( char const* name, std::vector< ParticleFloatKeyframe > const& keys,
    std::vector< ParticleFloatKeyframe > const& saved, bool alpha, ParticleRenderMode renderer = ParticleRenderMode::Billboard )
{
    std::string const label = std::string( name ) + ( SameParticleCurve( keys, saved ) ? "  " : " *  " );
    if ( keys.size() != saved.size() )
    {
        return label + "Invalid";
    }
    if ( keys.empty() )
    {
        if ( alpha )
        {
            return label + "Constant 1.00";
        }
        return label + ( renderer == ParticleRenderMode::Ribbon ? "Start / end width" : "Start / end size" );
    }
    float previousTime = -1.f;
    float minimum      = keys.front().m_value;
    float maximum      = minimum;
    for ( ParticleFloatKeyframe const& key : keys )
    {
        if ( !std::isfinite( key.m_time ) || !std::isfinite( key.m_value ) ||
             key.m_time < 0.f || key.m_time > 1.f || key.m_time <= previousTime ||
             key.m_value < 0.f || ( alpha && key.m_value > 1.f ) )
        {
            return label + "Invalid";
        }
        previousTime = key.m_time;
        minimum      = std::min( minimum, key.m_value );
        maximum      = std::max( maximum, key.m_value );
    }
    char values[ 128 ];
    std::snprintf( values, sizeof( values ), "%zu keys\n%.2f - %.2f", keys.size(), minimum, maximum );
    return label + values;
}

//-----------------------------------------------------------------------------------------------
static std::string ParticleRecipeSummary( ParticleEffectRecipe const& recipe )
{
    std::string summary = recipe.m_kind + "\n" + std::to_string( recipe.m_parameters.size() ) + " settings";
    size_t shown = 0;
    for ( auto const& parameter : recipe.m_parameters )
    {
        if ( std::holds_alternative< std::string >( parameter.m_value ) ) continue;
        std::string value = FormatParticleRecipeValue( parameter.m_value );
        if ( value.size() > 48 ) value = value.substr( 0, 45 ) + "...";
        summary += "\n" + parameter.m_name + "  " + value;
        if ( ++shown == 4 ) break;
    }
    return summary;
}

//-----------------------------------------------------------------------------------------------
static void SetParticleGraphStyle()
{
    ax::NodeEditor::Style& style = ax::NodeEditor::GetStyle();
    style.NodePadding             = ImVec4( 10.f, 10.f, 10.f, 10.f );
    style.NodeRounding            = 5.f;
    style.NodeBorderWidth         = 1.f;
    style.HoveredNodeBorderWidth  = 1.5f;
    style.SelectedNodeBorderWidth = 2.f;
    style.Colors[ ax::NodeEditor::StyleColor_Bg ]                = ImColor( 24, 24, 37 );
    style.Colors[ ax::NodeEditor::StyleColor_Grid ]              = ImColor( 108, 112, 134, 35 );
    style.Colors[ ax::NodeEditor::StyleColor_NodeBg ]            = ImColor( 30, 30, 46 );
    style.Colors[ ax::NodeEditor::StyleColor_NodeBorder ]        = ImColor( 88, 91, 112 );
    style.Colors[ ax::NodeEditor::StyleColor_HovNodeBorder ]     = PARTICLE_GRAPH_MUTED;
    style.Colors[ ax::NodeEditor::StyleColor_SelNodeBorder ]     = PARTICLE_GRAPH_BLUE;
    style.Colors[ ax::NodeEditor::StyleColor_NodeSelRect ]       = ImColor( 137, 180, 250, 32 );
    style.Colors[ ax::NodeEditor::StyleColor_NodeSelRectBorder ] = PARTICLE_GRAPH_BLUE;
}

//-----------------------------------------------------------------------------------------------
static void RejectParticleGraphEdits()
{
    if ( ax::NodeEditor::BeginCreate() )
    {
        ax::NodeEditor::PinId start;
        ax::NodeEditor::PinId end;
        if ( ax::NodeEditor::QueryNewLink( &start, &end ) || ax::NodeEditor::QueryNewNode( &start ) )
        {
            ax::NodeEditor::RejectNewItem();
        }
    }
    ax::NodeEditor::EndCreate();

    if ( ax::NodeEditor::BeginDelete() )
    {
        ax::NodeEditor::NodeId node;
        ax::NodeEditor::LinkId link;
        while ( ax::NodeEditor::QueryDeletedNode( &node ) )
        {
            ax::NodeEditor::RejectDeletedItem();
        }
        while ( ax::NodeEditor::QueryDeletedLink( &link ) )
        {
            ax::NodeEditor::RejectDeletedItem();
        }
    }
    ax::NodeEditor::EndDelete();
}

//-----------------------------------------------------------------------------------------------
DesignerParticleGraphPanel::State::~State()
{
    CloseEditor();
}

//-----------------------------------------------------------------------------------------------
void DesignerParticleGraphPanel::State::CloseEditor()
{
    if ( m_editor )
    {
        if ( ax::NodeEditor::GetCurrentEditor() == m_editor )
        {
            ax::NodeEditor::SetCurrentEditor( nullptr );
        }
        ax::NodeEditor::DestroyEditor( m_editor );
    }
    m_editor       = nullptr;
    m_pressedNode  = {};
    m_hasSelection = false;
    m_rows.clear();
}

//-----------------------------------------------------------------------------------------------
void DesignerParticleGraphPanel::State::Refresh( DesignerParticleDocument const& document )
{
    std::vector< std::string > layerNames;
    for ( DesignerParticleLayerDraft const& layer : document.GetDraftLayers() )
    {
        layerNames.push_back( layer.m_name );
    }
    if ( m_assetId != document.GetAssetId() || m_layerNames != layerNames )
    {
        CloseEditor();
        m_assetId    = document.GetAssetId();
        m_layerNames = std::move( layerNames );
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerParticleGraphPanel::State::DrawRow( ax::NodeEditor::NodeId node,
    ParticleGraphSelection const& rowSelection, char const* title, std::string const& summary,
    ImColor const& accent, float width )
{
    ImVec2 const minimum = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + width );
    ImGui::TextColored( accent.Value, "%s", title );
    ImGui::TextColored( PARTICLE_GRAPH_MUTED.Value, "%s", summary.c_str() );
    ImGui::PopTextWrapPos();
    ImGui::Dummy( ImVec2( width, 0.f ) );
    ImGui::EndGroup();
    ImVec2 const maximum = ImGui::GetItemRectMax();
    ImVec2 const rowMinimum( minimum.x - 4.f, minimum.y - 3.f );
    ImVec2 const rowMaximum( maximum.x + 4.f, maximum.y + 3.f );
    m_rows.push_back( { node, rowSelection, rowMinimum, rowMaximum, accent } );
    ImGui::Dummy( ImVec2( 0.f, 7.f ) );
}

//-----------------------------------------------------------------------------------------------
void DesignerParticleGraphPanel::State::DecorateRows( ax::NodeEditor::NodeId node,
    ParticleGraphSelection const& selection ) const
{
    ImDrawList* drawList = ax::NodeEditor::GetNodeBackgroundDrawList( node );
    if ( !drawList )
    {
        return;
    }
    for ( ModuleRow const& row : m_rows )
    {
        if ( row.m_node != node )
        {
            continue;
        }
        ImVec2 const minimum = row.m_minimum;
        ImVec2 const maximum = row.m_maximum;
        bool const selected = SameParticleSelection( row.m_selection, selection );
        ImColor const background = selected ? ImColor( 49, 50, 68 ) : ImColor( 36, 36, 53 );
        drawList->AddRectFilled( minimum, maximum, background, 3.f );
        drawList->AddRectFilled( minimum, ImVec2( minimum.x + 2.f, maximum.y ), row.m_accent, 1.f );
        if ( selected )
        {
            drawList->AddRect( minimum, maximum, row.m_accent, 3.f );
        }
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerParticleGraphPanel::State::DrawCards( DesignerParticleDocument const& document,
    ParticleGraphSelection const& selection, bool arrange )
{
    m_rows.clear();
    float const font  = ImGui::GetFontSize();
    float const width = font * 15.f;
    float const gap   = font * 3.f;
    auto const& drafts = document.GetDraftLayers();
    auto const& saved  = document.GetSavedLayers();
    float rowY        = font;
    float rowHeight   = 0.f;

    if ( arrange )
    {
        ax::NodeEditor::SetNodePosition( 1, ImVec2( font, font ) );
    }
    ax::NodeEditor::BeginNode( 1 );
    DrawRow( 1, { -1, ParticleGraphModule::System }, "Particle system", document.GetName(), PARTICLE_GRAPH_BLUE, width );
    ImGui::TextColored( PARTICLE_GRAPH_TEXT.Value, "%d emitters", static_cast< int >( drafts.size() ) );
    ImGui::Dummy( ImVec2( width, 0.f ) );
    ax::NodeEditor::EndNode();
    DecorateRows( 1, selection );

    auto const& recipe = document.GetDraftRecipe();
    if ( !recipe.m_kind.empty() )
    {
        if ( arrange ) ax::NodeEditor::SetNodePosition( 2, ImVec2( font, font * 10.f ) );
        ax::NodeEditor::BeginNode( 2 );
        DrawRow( 2, { -1, ParticleGraphModule::Parameters }, "Parameters", ParticleRecipeSummary( recipe ), PARTICLE_GRAPH_TEAL, width );
        ax::NodeEditor::EndNode();
        DecorateRows( 2, selection );
    }

    for ( size_t index = 0; index < drafts.size(); ++index )
    {
        int const layerIndex = static_cast< int >( index );
        ax::NodeEditor::NodeId const node( 100 + index );
        DesignerParticleLayerDraft const& layer = drafts[ index ];
        if ( arrange )
        {
            if ( index > 0 && index % 4 == 0 )
            {
                rowY += rowHeight + gap;
                rowHeight = 0.f;
            }
            float const x = font + ( width + gap ) * static_cast< float >( 1 + index % 4 );
            ax::NodeEditor::SetNodePosition( node, ImVec2( x, rowY ) );
        }

        ax::NodeEditor::BeginNode( node );
        DrawRow( node, { layerIndex, ParticleGraphModule::Emitter }, layer.m_name.c_str(), "Emitter", PARTICLE_GRAPH_PEACH, width );
        DrawRow( node, { layerIndex, ParticleGraphModule::Spawn }, "Spawn", ParticleEmissionSummary( layer ), PARTICLE_GRAPH_TEAL, width );
        std::string const initialize = ParticleInitializeSummary( layer ) + ParticleMovementSummary( layer );
        DrawRow( node, { layerIndex, ParticleGraphModule::Initialize }, "Initialize", initialize, PARTICLE_GRAPH_BLUE, width );
        std::string const colors = layer.m_colorKeys.empty() ? "Start / end colors"
            : std::to_string( layer.m_colorKeys.size() ) + " color keys";
        std::string update = colors;
        if ( index < saved.size() )
        {
            DesignerParticleLayerDraft const& original = saved[ index ];
            update += "\n" + ParticleCurveSummary( "Size", layer.m_sizeKeys, original.m_sizeKeys, false, layer.m_renderMode );
            update += "\n" + ParticleCurveSummary( "Alpha", layer.m_alphaKeys, original.m_alphaKeys, true );
        }
        DrawRow( node, { layerIndex, ParticleGraphModule::Update }, "Update", update, PARTICLE_GRAPH_MAUVE, width );
        DrawRow( node, { layerIndex, ParticleGraphModule::Render }, "Render", ParticleRenderSummary( layer ), PARTICLE_GRAPH_PEACH, width );
        ax::NodeEditor::EndNode();
        DecorateRows( node, selection );
        if ( arrange )
        {
            rowHeight = std::max( rowHeight, ax::NodeEditor::GetNodeSize( node ).y );
        }
    }
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleGraphPanel::State::ReadClick( bool allowSelection, ParticleGraphSelection& selection )
{
    ax::NodeEditor::NodeId const hovered = ax::NodeEditor::GetHoveredNode();
    ImGuiIO const& input = ImGui::GetIO();
    ImVec2 const mouse = ax::NodeEditor::ScreenToCanvas( input.MousePos );
    ParticleGraphSelection hoveredSelection;
    if ( hovered == ax::NodeEditor::NodeId( 2 ) ) hoveredSelection = { -1, ParticleGraphModule::Parameters };
    if ( hovered != ax::NodeEditor::NodeId( 1 ) && hovered != ax::NodeEditor::NodeId( 2 ) )
    {
        for ( ModuleRow const& row : m_rows )
        {
            if ( row.m_node == hovered )
            {
                hoveredSelection = { row.m_selection.m_layerIndex, ParticleGraphModule::Emitter };
                break;
            }
        }
    }
    for ( ModuleRow const& row : m_rows )
    {
        if ( row.m_node == hovered && mouse.x >= row.m_minimum.x && mouse.x <= row.m_maximum.x
            && mouse.y >= row.m_minimum.y && mouse.y <= row.m_maximum.y )
        {
            hoveredSelection = row.m_selection;
            break;
        }
    }

    if ( !allowSelection || input.KeyMods || ImGui::IsMouseDragging( ImGuiMouseButton_Left ) )
    {
        m_pressedNode = {};
    }
    else if ( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
    {
        m_pressedNode      = hovered;
        m_pressedSelection = hoveredSelection;
    }
    if ( !ImGui::IsMouseReleased( ImGuiMouseButton_Left ) )
    {
        return false;
    }

    ax::NodeEditor::NodeId const pressed = m_pressedNode;
    m_pressedNode = {};
    if ( !pressed || pressed != hovered || !ax::NodeEditor::IsNodeSelected( pressed )
        || !SameParticleSelection( m_pressedSelection, hoveredSelection ) )
    {
        return false;
    }
    selection = hoveredSelection;
    return true;
}

//-----------------------------------------------------------------------------------------------
DesignerParticleGraphPanel::DesignerParticleGraphPanel() = default;

//-----------------------------------------------------------------------------------------------
DesignerParticleGraphPanel::~DesignerParticleGraphPanel() = default;

//-----------------------------------------------------------------------------------------------
bool DesignerParticleGraphPanel::Draw( DesignerParticleDocument const& document, bool allowSelection,
    ParticleGraphSelection& selection )
{
    if ( !ImGui::GetCurrentContext() )
    {
        return false;
    }
    if ( !document.IsLoaded() )
    {
        ImGui::TextDisabled( "Select a particle asset." );
        return false;
    }
    if ( !m_state )
    {
        m_state = std::make_unique< State >();
    }
    m_state->Refresh( document );
    ax::NodeEditor::EditorContext* previous = ax::NodeEditor::GetCurrentEditor();
    bool const arrange = !m_state->m_editor;
    if ( arrange )
    {
        ax::NodeEditor::Config config;
        config.SettingsFile = nullptr;
        m_state->m_editor = ax::NodeEditor::CreateEditor( &config );
    }
    ax::NodeEditor::SetCurrentEditor( m_state->m_editor );
    if ( arrange )
    {
        SetParticleGraphStyle();
        ax::NodeEditor::EnableShortcuts( false );
    }
    ImGui::PushID( this );
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted( "System Overview" );
    ImGui::SameLine();
    bool const frameAll = ImGui::Button( "Frame all" );
    ax::NodeEditor::Begin( "ParticleSystemGraph" );
    m_state->DrawCards( document, selection, arrange );
    if ( !m_state->m_hasSelection || !SameParticleSelection( selection, m_state->m_lastSelection ) )
    {
        ax::NodeEditor::NodeId node = 1;
        if ( selection.m_module == ParticleGraphModule::Parameters ) node = 2;
        if ( selection.m_layerIndex >= 0
            && static_cast< size_t >( selection.m_layerIndex ) < document.GetDraftLayers().size() )
        {
            node = ax::NodeEditor::NodeId( 100 + static_cast< size_t >( selection.m_layerIndex ) );
        }
        ax::NodeEditor::SelectNode( node );
    }
    RejectParticleGraphEdits();
    ax::NodeEditor::End();
    bool const changed = m_state->ReadClick( allowSelection, selection );
    if ( arrange || frameAll )
    {
        ax::NodeEditor::NavigateToContent( 0.f );
    }
    ImGui::PopID();
    m_state->m_lastSelection = selection;
    m_state->m_hasSelection  = true;
    ax::NodeEditor::SetCurrentEditor( previous );
    return changed;
}
