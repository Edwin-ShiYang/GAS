#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include "Game/DesignerAnimationGraphPanel.hpp"
#include "Game/DesignerUI.hpp"
#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "ThirdParty/ImGuiNodeEditor/imgui_node_editor.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>

static ImColor const ANIMATION_BLUE( 137, 180, 250 );
static ImColor const ANIMATION_MUTED( 166, 173, 200 );
static ImColor const ANIMATION_RED( 243, 139, 168 );

enum AnimationColumn : size_t { AnimationHub, AnimationTerminal, AnimationPeer, AnimationColumnCount };

struct AnimationGraphRoute
{
    ImVec2 m_start;
    ImVec2 m_end;
    ImVec2 m_startDirection;
    ImVec2 m_endDirection;
    float  m_strength = 0.f;
    float  m_fraction = .5f;
};

struct AnimationGraphNode
{
    ax::NodeEditor::NodeId m_id;
    std::string            m_name;
    std::string            m_clipPath;
    std::string            m_label;
    bool                   m_authored   = false;
    bool                   m_default    = false;
    bool                   m_loop       = false;
    bool                   m_rootMotion = false;
    std::vector< size_t >  m_incoming;
    std::vector< size_t >  m_outgoing;
    AnimationColumn        m_column = AnimationTerminal;
    ImVec2                 m_size;
    ImVec2                 m_center;
    bool                   m_denseLinks = false;
};

struct AnimationGraphEdge
{
    ax::NodeEditor::LinkId     m_id;
    ax::NodeEditor::PinId      m_output;
    ax::NodeEditor::PinId      m_input;
    size_t                     m_source        = 0;
    size_t                     m_target        = 0;
    size_t                     m_ordinal       = 0;
    float                      m_blendDuration = 0.f;
    float                      m_exitTime      = 0.f;
    bool                       m_hasExitTime   = false;
    std::vector< std::string > m_conditions;
    float                      m_laneEm = 0.f;
    AnimationGraphRoute        m_route;
};

struct DesignerAnimationGraphPanel::State
{
    std::string                                 m_assetId;
    std::string                                 m_graphId;
    std::string                                 m_animationSetId;
    Source                                      m_source   = Source::Character;
    bool                                        m_hasGraph = false;
    bool                                        m_hasSet   = false;
    std::vector< AnimationParameterDefinition > m_parameters;
    std::vector< AnimationGraphNode >           m_nodes;
    std::vector< AnimationGraphEdge >           m_edges;
    ax::NodeEditor::EditorContext*              m_editor         = nullptr;
    std::uintptr_t                              m_selected       = 0;
    std::uintptr_t                              m_focusNode      = 0;
    bool                                        m_allLinks       = false;
    bool                                        m_arrangePending = true;
    bool                                        m_fitPending     = true;
    std::uintptr_t                              m_pressed        = 0;
    int                                         m_lastDrawFrame  = -1;

    ~State();
    void ReadGraph( AnimationGraphDefinition const& graph, AnimationSetDefinition const* animationSet );
    void ArrangeNodes( std::array< float, AnimationColumnCount > const& widths ) const;
    void FitNodes( ImVec2 const& viewport ) const;
    void DrawNodes();
    bool ReadClick( std::string& requestedSequence );
};

//-----------------------------------------------------------------------------------------------
static std::string AnimationGraphNumber( float value )
{
    if ( !std::isfinite( value ) ) return "Unavailable";
    char buffer[64];
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
    return result.ec == std::errc() ? std::string( buffer, result.ptr ) : "Unavailable";
}

//-----------------------------------------------------------------------------------------------
static std::string AnimationGraphValue( AnimationParameterType type, AnimationParameterValue const& value )
{
    switch ( type )
    {
        case AnimationParameterType::Bool:  return value.m_boolValue ? "true" : "false";
        case AnimationParameterType::Int:   return std::to_string( value.m_intValue );
        case AnimationParameterType::Float: return AnimationGraphNumber( value.m_floatValue );
        default:                            return "Unavailable";
    }
}

//-----------------------------------------------------------------------------------------------
static char const* AnimationGraphOperator( AnimationConditionOperator op )
{
    switch ( op )
    {
        case AnimationConditionOperator::Greater:        return ">";
        case AnimationConditionOperator::GreaterOrEqual: return ">=";
        case AnimationConditionOperator::Less:           return "<";
        case AnimationConditionOperator::LessOrEqual:    return "<=";
        case AnimationConditionOperator::Equals:         return "==";
        case AnimationConditionOperator::NotEquals:      return "!=";
        default:                                         return nullptr;
    }
}

//-----------------------------------------------------------------------------------------------
static std::string AnimationGraphCondition( AnimationGraphDefinition const& graph, AnimationConditionDefinition const& condition )
{
    auto const* parameter = graph.GetParameterDefinitionByName( condition.m_param );
    std::string const unavailable = condition.m_param.empty() ? "Unavailable" : condition.m_param + " (Unavailable)";
    if ( !parameter ) return unavailable;
    if ( condition.m_op == AnimationConditionOperator::Triggered )
    {
        return parameter->m_type == AnimationParameterType::Trigger ? condition.m_param + " triggered" : unavailable;
    }
    char const* op = AnimationGraphOperator( condition.m_op );
    if ( !op || parameter->m_type == AnimationParameterType::Trigger ) return unavailable;
    return condition.m_param + " " + op + " " + AnimationGraphValue( parameter->m_type, condition.m_value );
}

//-----------------------------------------------------------------------------------------------
static bool IsAnimationTerminal( AnimationGraphNode const& node )
{
    return node.m_outgoing.empty();
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::State::ReadGraph( AnimationGraphDefinition const& graph, AnimationSetDefinition const* animationSet )
{
    m_parameters = graph.m_animationParameterDefs;
    std::map< std::string, size_t > nodeIndices;
    for ( auto const& state : graph.m_animationStateDefs )
    {
        nodeIndices.emplace( state.m_id, m_nodes.size() );
        AnimationGraphNode& node = m_nodes.emplace_back();
        node.m_id       = m_nodes.size();
        node.m_name     = state.m_id;
        node.m_authored = true;
        node.m_loop     = state.m_isLoop;
        node.m_default  = state.m_isDefaultState;
        if ( !m_focusNode && node.m_default ) m_focusNode = node.m_id.Get();
        if ( !animationSet ) continue;
        for ( auto const& sequence : animationSet->m_sequenceDefs )
        {
            if ( sequence.m_id != state.m_id ) continue;
            node.m_clipPath   = sequence.m_animation;
            node.m_rootMotion = sequence.m_rootMotion;
            break;
        }
    }

    for ( size_t source = 0; source < graph.m_animationStateDefs.size(); ++source )
    {
        for ( auto const& transition : graph.m_animationStateDefs[source].m_animationTransitionDefs )
        {
            auto const target = nodeIndices.emplace( transition.m_to, m_nodes.size() );
            if ( target.second )
            {
                AnimationGraphNode& missing = m_nodes.emplace_back();
                missing.m_id   = m_nodes.size();
                missing.m_name = transition.m_to;
            }
            size_t const index = m_edges.size();
            AnimationGraphEdge& edge = m_edges.emplace_back();
            edge.m_source        = source;
            edge.m_target        = target.first->second;
            edge.m_ordinal       = m_nodes[source].m_outgoing.size() + 1;
            edge.m_blendDuration = transition.m_blendDuration;
            edge.m_hasExitTime   = transition.m_hasExitTime;
            edge.m_exitTime      = transition.m_exitTime;
            for ( auto const& condition : transition.m_animationConditionDefs )
            {
                edge.m_conditions.push_back( AnimationGraphCondition( graph, condition ) );
            }
            m_nodes[source].m_outgoing.push_back( index );
            m_nodes[edge.m_target].m_incoming.push_back( index );
        }
    }
    if ( !m_focusNode && !m_nodes.empty() ) m_focusNode = m_nodes.front().m_id.Get();
    bool const hasTerminal = std::any_of( m_nodes.begin(), m_nodes.end(), IsAnimationTerminal );
    bool placedSecondHub = false;
    for ( auto& node : m_nodes )
    {
        node.m_label = node.m_name.empty() ? "Unavailable" : node.m_name;
        for ( char& ch : node.m_label )
            if ( ch == '\r' || ch == '\n' || ch == '\t' ) ch = ' ';
        if ( node.m_id.Get() == m_focusNode ) node.m_column = AnimationHub;
        else if ( !IsAnimationTerminal( node ) )
        {
            bool const secondHub = !hasTerminal && !placedSecondHub && node.m_outgoing.size() >= 3 && node.m_outgoing.size() + 1 >= m_nodes.size();
            node.m_column = secondHub ? AnimationHub : AnimationPeer;
            if ( secondHub ) placedSecondHub = true;
        }
    }
    std::uintptr_t nextId = m_nodes.size() + 1;
    std::map< std::pair< size_t, size_t >, std::vector< size_t > > lanes;
    for ( size_t index = 0; index < m_edges.size(); ++index )
    {
        auto& edge = m_edges[index];
        edge.m_output = nextId++;
        edge.m_input  = nextId++;
        edge.m_id     = nextId++;
        lanes[std::minmax( edge.m_source, edge.m_target )].push_back( index );
    }
    for ( auto const& pair : lanes )
    {
        auto const& links = pair.second;
        if ( links.size() < 2 ) continue;
        float const intervals = static_cast< float >( links.size() - 1 );
        float const pitch = ( std::min )( .8f, 1.8f / intervals );
        for ( size_t index = 0; index < links.size(); ++index )
        {
            auto& edge = m_edges[links[index]];
            float const sign = edge.m_source <= edge.m_target ? 1.f : -1.f;
            edge.m_laneEm = sign * ( static_cast< float >( index ) - intervals * .5f ) * pitch;
            edge.m_route.m_fraction = .34f;
            bool const sameDirection = index > 0 && edge.m_source == m_edges[links[index - 1]].m_source;
            if ( links.size() > 4 || sameDirection ) m_nodes[edge.m_source].m_denseLinks = true;
        }
    }
}

//-----------------------------------------------------------------------------------------------
DesignerAnimationGraphPanel::State::~State()
{
    if ( m_editor ) ax::NodeEditor::DestroyEditor( m_editor );
}

//-----------------------------------------------------------------------------------------------
DesignerAnimationGraphPanel::DesignerAnimationGraphPanel() = default;

//-----------------------------------------------------------------------------------------------
DesignerAnimationGraphPanel::~DesignerAnimationGraphPanel() = default;

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::Reset()
{
    m_state.reset();
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::SetSource( std::string const& characterAssetId, std::string const& graphId, std::string const& animationSetId )
{
    SetSource( characterAssetId, graphId, animationSetId, Source::Character );
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::SetStandaloneSource( std::string const& assetId, std::string const& graphId )
{
    SetSource( assetId, graphId, {}, Source::Standalone );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAnimationGraphPanel::HasGraph() const
{
    return m_state && m_state->m_hasGraph;
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::SetSource( std::string const& assetId, std::string const& graphId, std::string const& animationSetId, Source source )
{
    if ( m_state && m_state->m_assetId == assetId && m_state->m_graphId == graphId &&
         m_state->m_animationSetId == animationSetId && m_state->m_source == source ) return;

    m_state = std::make_unique< State >();
    m_state->m_assetId        = assetId;
    m_state->m_graphId        = graphId;
    m_state->m_animationSetId = animationSetId;
    m_state->m_source         = source;
    AnimationSetDefinition const* animationSet = nullptr;
    if ( source == Source::Character )
    {
        for ( auto const* candidate : AnimationSetDefinition::s_definitions )
        {
            if ( candidate && candidate->m_id == animationSetId )
            {
                animationSet = candidate;
                break;
            }
        }
    }
    auto const* graph = AnimationGraphDefinition::GetDefinitionById( graphId );
    m_state->m_hasGraph = graph != nullptr;
    m_state->m_hasSet   = animationSet != nullptr;
    if ( graph ) m_state->ReadGraph( *graph, animationSet );
}

//-----------------------------------------------------------------------------------------------
static void StyleAnimationGraph()
{
    auto& style = ax::NodeEditor::GetStyle();
    style.NodePadding             = ImVec4( 0.f, 0.f, 0.f, 0.f );
    style.NodeRounding            = 6.f;
    style.NodeBorderWidth         = 1.f;
    style.HoveredNodeBorderWidth  = 1.5f;
    style.SelectedNodeBorderWidth = 2.f;
    style.PinRadius               = 0.f;
    style.PinArrowSize            = 0.f;
    style.PinArrowWidth           = 0.f;
    style.LinkStrength            = 0.f;
    style.HighlightConnectedLinks = 0.f;
    style.Colors[ax::NodeEditor::StyleColor_Bg]            = ImColor( 30, 30, 46 );
    style.Colors[ax::NodeEditor::StyleColor_Grid]          = ImColor( 108, 112, 134, 22 );
    style.Colors[ax::NodeEditor::StyleColor_NodeBg]        = ImColor( 49, 50, 68 );
    style.Colors[ax::NodeEditor::StyleColor_NodeBorder]    = ImColor( 82, 84, 106 );
    style.Colors[ax::NodeEditor::StyleColor_HovNodeBorder] = ANIMATION_MUTED;
    style.Colors[ax::NodeEditor::StyleColor_SelNodeBorder] = ANIMATION_BLUE;
    style.Colors[ax::NodeEditor::StyleColor_HovLinkBorder] = ANIMATION_MUTED;
    style.Colors[ax::NodeEditor::StyleColor_SelLinkBorder] = ANIMATION_BLUE;
}

//-----------------------------------------------------------------------------------------------
static ImVec2 MeasureAnimationNode( AnimationGraphNode const& node )
{
    float const font = ImGui::GetFontSize();
    float const width = ImGui::CalcTextSize( node.m_label.c_str() ).x + font * 1.8f;
    return ImVec2( std::ceil( std::clamp( width, font * 5.8f, font * 17.f ) ), std::ceil( font * 2.6f ) );
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::State::ArrangeNodes( std::array< float, AnimationColumnCount > const& widths ) const
{
    float const font = ImGui::GetFontSize();
    std::array< size_t, AnimationColumnCount > counts{};
    for ( auto const& node : m_nodes ) ++counts[node.m_column];
    float columnGap = font * 6.4f;
    if ( counts[AnimationHub] > 1 && !counts[AnimationTerminal] )
        columnGap = ( std::max )( columnGap, widths[AnimationPeer] * static_cast< float >( counts[AnimationPeer] ) / 3.f );
    float x = 0.f;
    for ( size_t column = 0; column < AnimationColumnCount; ++column )
    {
        if ( !counts[column] ) continue;
        size_t row = 0;
        for ( auto const& node : m_nodes )
        {
            if ( node.m_column != column ) continue;
            float y = ( static_cast< float >( row ) - .5f * static_cast< float >( counts[column] - 1 ) ) * font * 4.8f;
            if ( column == AnimationPeer && counts[AnimationTerminal] )
            {
                size_t const upperRows = ( counts[column] + 1 ) / 2;
                float const middle = 6.3f + 2.4f * static_cast< float >( counts[AnimationTerminal] - 1 );
                y = row < upperRows ? -( middle + 4.8f * static_cast< float >( upperRows - 1 - row ) ) * font
                                    :  ( middle + 4.8f * static_cast< float >( row - upperRows ) ) * font;
            }
            ImVec2 const center( x + widths[column] * .5f, y );
            ax::NodeEditor::SetNodePosition( node.m_id, center - node.m_size * .5f );
            ++row;
        }
        x += widths[column] + columnGap;
    }
}

//-----------------------------------------------------------------------------------------------
static ImVec2 AnimationBoundary( AnimationGraphNode const& node, ImVec2 const& direction, ImVec2 const& offset )
{
    ImVec2 const half = node.m_size * .5f;
    float const tx = direction.x == 0.f ? std::numeric_limits< float >::max()
                                        : ( std::copysign( half.x, direction.x ) - offset.x ) / direction.x;
    float const ty = direction.y == 0.f ? std::numeric_limits< float >::max()
                                        : ( std::copysign( half.y, direction.y ) - offset.y ) / direction.y;
    return node.m_center + offset + direction * ( std::min )( tx, ty );
}

//-----------------------------------------------------------------------------------------------
static bool CrossesAnimationNode( ImVec2 const& start, ImVec2 const& end, AnimationGraphNode const& node, float margin )
{
    ImVec2 const half = node.m_size * .5f + ImVec2( margin, margin );
    ImVec2 const mid = ( start + end ) * .5f - node.m_center;
    ImVec2 const span = ( end - start ) * .5f;
    if ( std::abs( mid.x ) > half.x + std::abs( span.x ) || std::abs( mid.y ) > half.y + std::abs( span.y ) ) return false;
    return std::abs( mid.x * span.y - mid.y * span.x ) <= half.x * std::abs( span.y ) + half.y * std::abs( span.x );
}

//-----------------------------------------------------------------------------------------------
static void RouteAnimationEdge( AnimationGraphEdge& edge, std::vector< AnimationGraphNode > const& nodes, float font )
{
    auto const& source = nodes[edge.m_source];
    auto const& target = nodes[edge.m_target];
    auto& route = edge.m_route;
    if ( edge.m_source == edge.m_target )
    {
        ImVec2 const side( 0.f, edge.m_laneEm > 0.f ? 1.f : -1.f );
        ImVec2 const face = source.m_center + side * ( source.m_size.y * .5f );
        ImVec2 const span( source.m_size.x * .29f, 0.f );
        route.m_start          = face - span;
        route.m_end            = face + span;
        route.m_startDirection = route.m_endDirection = side;
        route.m_strength       = ( std::min )( span.x, font * 1.55f );
        return;
    }

    ImVec2 const delta = target.m_center - source.m_center;
    float const distance = std::hypot( delta.x, delta.y );
    ImVec2 const direction = distance > .001f ? delta / distance : ImVec2( 1.f, 0.f );
    ImVec2 const offset = ImVec2( -direction.y, direction.x ) * ( font * edge.m_laneEm );
    route.m_start          = AnimationBoundary( source, direction, offset );
    route.m_end            = AnimationBoundary( target, -direction, offset );
    route.m_startDirection = direction;
    route.m_endDirection   = -direction;
    route.m_strength       = 0.f;

    bool const vertical = std::abs( delta.y ) > std::abs( delta.x );
    ImVec2 const side = vertical ? ImVec2( -std::copysign( 1.f, direction.y ), 0.f ) : ImVec2( 0.f, std::copysign( 1.f, direction.x ) );
    float clearance = 0.f;
    for ( auto const& obstacle : nodes )
    {
        if ( obstacle.m_id == source.m_id || obstacle.m_id == target.m_id ) continue;
        if ( !CrossesAnimationNode( route.m_start, route.m_end, obstacle, font * .2f ) ) continue;
        float const reach = vertical ? ( obstacle.m_center.x - source.m_center.x ) * side.x + ( obstacle.m_size.x - source.m_size.x ) * .5f
                                     : ( obstacle.m_center.y - source.m_center.y ) * side.y + ( obstacle.m_size.y - source.m_size.y ) * .5f;
        clearance = ( std::max )( clearance, ( std::max )( 0.f, reach ) + font * .6f );
    }
    if ( clearance <= 0.f ) return;
    ImVec2 const along = vertical ? ImVec2( 0.f, std::copysign( .48f, delta.y ) ) : ImVec2( std::copysign( .48f, delta.x ), 0.f );
    route.m_start          = source.m_center + ( side + along ) * source.m_size * .5f;
    route.m_end            = target.m_center + ( side - along ) * target.m_size * .5f;
    route.m_startDirection = route.m_endDirection = side;
    ImVec2 const chord = route.m_end - route.m_start;
    route.m_strength = ( std::min )( std::clamp( clearance * 2.f, font, font * 4.f ), std::hypot( chord.x, chord.y ) * .5f );
}

//-----------------------------------------------------------------------------------------------
static void DrawAnimationChevron( ImDrawList* drawList, AnimationGraphRoute const& route, ImU32 color, float font )
{
    float const t = route.m_fraction;
    float const u = 1.f - t;
    ImVec2 tangent = route.m_end - route.m_start;
    ImVec2 point = route.m_start + tangent * t;
    if ( route.m_strength > 0.f )
    {
        ImVec2 const a = route.m_start + route.m_startDirection * route.m_strength;
        ImVec2 const b = route.m_end + route.m_endDirection * route.m_strength;
        point   = route.m_start * ( u * u * u ) + a * ( 3.f * u * u * t ) + b * ( 3.f * u * t * t ) + route.m_end * ( t * t * t );
        tangent = ( a - route.m_start ) * ( u * u ) + ( b - a ) * ( 2.f * u * t ) + ( route.m_end - b ) * ( t * t );
    }
    float const length = std::hypot( tangent.x, tangent.y );
    if ( length < .001f ) return;
    ImVec2 const forward = tangent / length;
    ImVec2 const wing = ImVec2( -forward.y, forward.x ) * ( font * .25f );
    ImVec2 const tip = point + forward * ( font * .19f );
    ImVec2 const back = point - forward * ( font * .2f );
    ImVec2 const points[] = { back + wing, tip, back - wing };
    drawList->AddPolyline( points, 3, color, 1.4f, ImDrawFlags_None );
}

//-----------------------------------------------------------------------------------------------
static void SubmitAnimationPin( ax::NodeEditor::PinId id, ax::NodeEditor::PinKind kind, AnimationGraphRoute const& route, ImVec2 const& origin )
{
    bool const output = kind == ax::NodeEditor::PinKind::Output;
    ImVec2 const pivot = output ? route.m_start : route.m_end;
    ax::NodeEditor::PushStyleVar( output ? ax::NodeEditor::StyleVar_SourceDirection : ax::NodeEditor::StyleVar_TargetDirection,
                                  output ? route.m_startDirection : route.m_endDirection );
    ax::NodeEditor::PushStyleVar( ax::NodeEditor::StyleVar_LinkStrength, route.m_strength );
    ImGui::SetCursorScreenPos( origin );
    ax::NodeEditor::BeginPin( id, kind );
    ax::NodeEditor::PinRect( pivot, pivot );
    ax::NodeEditor::PinPivotRect( pivot, pivot );
    ax::NodeEditor::EndPin();
    ax::NodeEditor::PopStyleVar( 2 );
}

//-----------------------------------------------------------------------------------------------
static void DrawAnimationNode( AnimationGraphNode const& node, std::vector< AnimationGraphEdge > const& edges, bool focused, bool showClipDetails )
{
    auto border = ax::NodeEditor::GetStyle().Colors[ax::NodeEditor::StyleColor_NodeBorder];
    if ( !node.m_authored || ( showClipDetails && node.m_clipPath.empty() ) ) border = ANIMATION_RED;
    else if ( focused ) border = ANIMATION_BLUE;
    ax::NodeEditor::PushStyleColor( ax::NodeEditor::StyleColor_NodeBorder, border );
    ax::NodeEditor::BeginNode( node.m_id );
    ImVec2 const origin = ImGui::GetCursorScreenPos();
    for ( size_t index : node.m_outgoing )
        SubmitAnimationPin( edges[index].m_output, ax::NodeEditor::PinKind::Output, edges[index].m_route, origin );
    for ( size_t index : node.m_incoming )
        SubmitAnimationPin( edges[index].m_input, ax::NodeEditor::PinKind::Input, edges[index].m_route, origin );
    ImGui::SetCursorScreenPos( origin );
    ImGui::Dummy( node.m_size );
    float const font = ImGui::GetFontSize();
    char const* title = node.m_label.c_str();
    float const room = node.m_size.x - font * 1.6f;
    float width = ImGui::CalcTextSize( title ).x;
    bool const shortened = width > room;
    char const* end = nullptr;
    float suffixWidth = 0.f;
    if ( shortened )
    {
        suffixWidth = ImGui::CalcTextSize( "..." ).x;
        width = ImGui::GetFont()->CalcTextSizeA( font, room - suffixWidth, 0.f, title, nullptr, &end ).x;
    }
    ImVec2 const textPos = origin + ( node.m_size - ImVec2( width + suffixWidth, font ) ) * .5f;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImU32 const textColor = ImGui::GetColorU32( ImGuiCol_Text );
    drawList->AddText( textPos, textColor, title, end );
    if ( shortened ) drawList->AddText( textPos + ImVec2( width, 0.f ), textColor, "..." );
    if ( node.m_default )
    {
        ImVec2 const entry( origin.x, origin.y + node.m_size.y * .5f );
        drawList->AddLine( entry - ImVec2( font * .65f, 0.f ), entry, ANIMATION_BLUE, 1.25f );
        drawList->AddRectFilled( entry - ImVec2( font * .95f, font * .15f ), entry - ImVec2( font * .65f, -font * .15f ), ANIMATION_BLUE );
    }
    ax::NodeEditor::EndNode();
    ax::NodeEditor::PopStyleColor();
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::State::DrawNodes()
{
    float const font = ImGui::GetFontSize();
    std::array< float, AnimationColumnCount > widths{};
    for ( auto& node : m_nodes )
    {
        node.m_size = MeasureAnimationNode( node );
        widths[node.m_column] = ( std::max )( widths[node.m_column], node.m_size.x );
    }
    if ( m_arrangePending ) ArrangeNodes( widths );
    for ( auto& node : m_nodes ) node.m_center = ax::NodeEditor::GetNodePosition( node.m_id ) + node.m_size * .5f;
    struct Stroke
    {
        AnimationGraphEdge const& m_edge;
        ImColor                   m_color;
        float                     m_width;
    };
    std::vector< Stroke > links;
    links.reserve( m_edges.size() );
    for ( auto& edge : m_edges )
    {
        RouteAnimationEdge( edge, m_nodes, font );
        bool const incident = m_nodes[edge.m_source].m_id.Get() == m_focusNode || m_nodes[edge.m_target].m_id.Get() == m_focusNode;
        bool const selected = edge.m_id.Get() == m_selected;
        if ( !m_allLinks && !incident && !selected ) continue;
        ImColor color( 112, 117, 140 );
        if ( selected || incident ) color = ANIMATION_BLUE;
        if ( !m_nodes[edge.m_target].m_authored ) color = ANIMATION_RED;
        float const thickness = selected ? 1.9f : ( incident ? 1.4f : 1.1f );
        DrawAnimationChevron( ImGui::GetWindowDrawList(), edge.m_route, color, font );
        links.push_back( { edge, color, thickness } );
    }
    bool const showClipDetails = m_source == Source::Character;
    for ( auto const& node : m_nodes ) DrawAnimationNode( node, m_edges, node.m_id.Get() == m_focusNode, showClipDetails );
    for ( auto const& link : links )
        ax::NodeEditor::Link( link.m_edge.m_id, link.m_edge.m_output, link.m_edge.m_input, link.m_color, link.m_width );
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::State::FitNodes( ImVec2 const& viewport ) const
{
    ImVec2 minimum = m_nodes.front().m_center;
    ImVec2 maximum = minimum;
    for ( auto const& node : m_nodes )
    {
        ImVec2 const corner = node.m_center - node.m_size * .5f;
        minimum.x = ( std::min )( minimum.x, corner.x );
        minimum.y = ( std::min )( minimum.y, corner.y );
        maximum.x = ( std::max )( maximum.x, corner.x + node.m_size.x );
        maximum.y = ( std::max )( maximum.y, corner.y + node.m_size.y );
    }
    ImVec2 const extent = maximum - minimum;
    float const margin = ( std::max )( ( std::max )( extent.x, extent.y ) * .05f, ImGui::GetFontSize() * 2.f );
    ImVec2 const visible = viewport * ax::NodeEditor::GetCurrentZoom();
    if ( extent.x + margin > visible.x || extent.y + margin > visible.y )
    {
        ax::NodeEditor::NavigateToContent( 0.f );
        return;
    }
    std::vector< ax::NodeEditor::NodeId > added;
    for ( auto const& node : m_nodes )
    {
        if ( ax::NodeEditor::IsNodeSelected( node.m_id ) ) continue;
        ax::NodeEditor::SelectNode( node.m_id, true );
        added.push_back( node.m_id );
    }
    ax::NodeEditor::NavigateToSelection( false, 0.f );
    for ( auto id : added ) ax::NodeEditor::DeselectNode( id );
}

//-----------------------------------------------------------------------------------------------
static void RejectAnimationGraphEdits()
{
    if ( ax::NodeEditor::BeginCreate() )
    {
        ax::NodeEditor::PinId start;
        ax::NodeEditor::PinId end;
        if ( ax::NodeEditor::QueryNewLink( &start, &end ) || ax::NodeEditor::QueryNewNode( &start ) )
            ax::NodeEditor::RejectNewItem( ANIMATION_RED );
    }
    ax::NodeEditor::EndCreate();
    if ( ax::NodeEditor::BeginDelete() )
    {
        ax::NodeEditor::NodeId node;
        ax::NodeEditor::LinkId link;
        while ( ax::NodeEditor::QueryDeletedNode( &node ) ) ax::NodeEditor::RejectDeletedItem();
        while ( ax::NodeEditor::QueryDeletedLink( &link ) ) ax::NodeEditor::RejectDeletedItem();
    }
    ax::NodeEditor::EndDelete();
}

//-----------------------------------------------------------------------------------------------
static std::uintptr_t GetSingleAnimationGraphSelection()
{
    if ( ax::NodeEditor::GetSelectedObjectCount() != 1 ) return 0;
    ax::NodeEditor::NodeId node;
    if ( ax::NodeEditor::GetSelectedNodes( &node, 1 ) == 1 ) return node.Get();
    ax::NodeEditor::LinkId link;
    if ( ax::NodeEditor::GetSelectedLinks( &link, 1 ) == 1 ) return link.Get();
    return 0;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAnimationGraphPanel::State::ReadClick( std::string& requestedSequence )
{
    auto const node = ax::NodeEditor::GetHoveredNode();
    auto const link = ax::NodeEditor::GetHoveredLink();
    std::uintptr_t const hovered = node ? node.Get() : link.Get();
    auto const& io = ImGui::GetIO();
    int const frame = ImGui::GetFrameCount();
    if ( frame != m_lastDrawFrame + 1 ) m_pressed = 0;
    m_lastDrawFrame = frame;
    m_selected = GetSingleAnimationGraphSelection();
    if ( m_selected && m_selected <= m_nodes.size() ) m_focusNode = m_selected;
    if ( io.KeyMods || io.MouseDown[ImGuiMouseButton_Right] || io.MouseDown[ImGuiMouseButton_Middle]
         || ax::NodeEditor::GetHoveredPin() || io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= io.MouseDragThreshold * io.MouseDragThreshold )
    {
        m_pressed = 0;
    }
    else if ( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) m_pressed = hovered;
    if ( !ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) return false;
    std::uintptr_t const pressed = m_pressed;
    m_pressed = 0;
    if ( !pressed || pressed != hovered || pressed != m_selected ) return false;
    if ( node && m_source == Source::Character )
    {
        auto const& selected = m_nodes[node.Get() - 1];
        if ( selected.m_authored && !selected.m_clipPath.empty() ) requestedSequence = selected.m_name;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAnimationGraphPanel::Draw( std::string& requestedSequence )
{
    requestedSequence.clear();
    if ( !ImGui::GetCurrentContext() ) return false;
    DesignerUI::SectionTitle( "Animation graph" );
    if ( !m_state || !m_state->m_hasGraph || m_state->m_nodes.empty() )
    {
        ImGui::TextDisabled( "%s", m_state && m_state->m_hasGraph ? "No authored states." : "Animation graph unavailable." );
        return false;
    }
    ImGui::PushID( this );
    bool const fit = ImGui::Button( "Fit" );
    ImGui::SameLine();
    bool const arrange = ImGui::Button( "Arrange" );
    ImGui::SameLine();
    ImGui::Checkbox( "All links", &m_state->m_allLinks );
    if ( arrange ) m_state->m_arrangePending = true;
    if ( arrange || fit ) m_state->m_fitPending = true;
    ImVec2 const available = ImGui::GetContentRegionAvail();
    if ( available.x <= 0.f || available.y <= 0.f || ImGui::IsWindowCollapsed() || !ImGui::IsRectVisible( available ) )
    {
        m_state->m_pressed = 0;
        ImGui::PopID();
        return false;
    }
    bool const opening = !m_state->m_editor;
    ax::NodeEditor::EditorContext* previous = ax::NodeEditor::GetCurrentEditor();
    if ( opening )
    {
        ax::NodeEditor::Config config;
        config.SettingsFile   = nullptr;
        config.CanvasSizeMode = ax::NodeEditor::CanvasSizeMode::CenterOnly;
        m_state->m_editor = ax::NodeEditor::CreateEditor( &config );
    }
    ax::NodeEditor::SetCurrentEditor( m_state->m_editor );
    if ( opening )
    {
        StyleAnimationGraph();
        ax::NodeEditor::EnableShortcuts( false );
    }
    ax::NodeEditor::Begin( "AnimationStateGraph" );
    m_state->DrawNodes();
    RejectAnimationGraphEdits();
    ax::NodeEditor::End();
    bool const selected = m_state->ReadClick( requestedSequence );
    ImVec2 const measured = ax::NodeEditor::GetNodeSize( m_state->m_nodes.front().m_id );
    if ( m_state->m_fitPending && measured.x > 0.f && measured.y > 0.f )
    {
        m_state->FitNodes( available );
        m_state->m_arrangePending = false;
        m_state->m_fitPending = false;
    }
    ax::NodeEditor::SetCurrentEditor( previous );
    ImGui::PopID();
    return selected;
}

//-----------------------------------------------------------------------------------------------
static void DrawAnimationStateDetails( AnimationGraphNode const& node, bool showClipDetails )
{
    DesignerUI::SectionTitle( "State" );
    ImGui::TextWrapped( "%s", node.m_name.empty() ? "Unavailable" : node.m_name.c_str() );
    if ( !node.m_authored )
    {
        DesignerUI::Text( DesignerUI::Tone::Warning, "Target state unavailable." );
        return;
    }
    ImGui::Text( "Default state: %s", node.m_default ? "Yes" : "No" );
    if ( showClipDetails )
    {
        ImGui::Text( "Playback: %s", node.m_loop ? "Loop" : "Once" );
        ImGui::TextWrapped( "Clip: %s", node.m_clipPath.empty() ? "Unavailable" : node.m_clipPath.c_str() );
        if ( !node.m_clipPath.empty() ) ImGui::Text( "Root motion: %s", node.m_rootMotion ? "Yes" : "No" );
    }
    else ImGui::Text( "Loop: %s", node.m_loop ? "Yes" : "No" );
    ImGui::Text( "Outgoing transitions: %zu", node.m_outgoing.size() );
}

//-----------------------------------------------------------------------------------------------
static void DrawAnimationTransitionDetails( AnimationGraphEdge const& edge, std::vector< AnimationGraphNode > const& nodes )
{
    DesignerUI::SectionTitle( "Transition" );
    ImGui::TextWrapped( "%s -> %s", nodes[edge.m_source].m_name.c_str(), nodes[edge.m_target].m_name.c_str() );
    if ( !nodes[edge.m_target].m_authored ) DesignerUI::Text( DesignerUI::Tone::Warning, "Target state unavailable." );
    ImGui::Text( "Transition order: %zu", edge.m_ordinal );
    ImGui::Text( "Blend duration: %s s", AnimationGraphNumber( edge.m_blendDuration ).c_str() );
    ImGui::Text( "Exit time enabled: %s", edge.m_hasExitTime ? "Yes" : "No" );
    ImGui::Text( "Normalized exit time: %s", AnimationGraphNumber( edge.m_exitTime ).c_str() );
    DesignerUI::SectionTitle( "Conditions" );
    if ( edge.m_conditions.empty() ) ImGui::TextDisabled( "No parameter conditions." );
    for ( size_t index = 0; index < edge.m_conditions.size(); ++index )
    {
        ImGui::TextWrapped( "%zu. %s", index + 1, edge.m_conditions[index].c_str() );
    }
}

//-----------------------------------------------------------------------------------------------
void DesignerAnimationGraphPanel::DrawDetails() const
{
    if ( !ImGui::GetCurrentContext() ) return;
    DesignerUI::SectionTitle( "Animation graph" );
    if ( !m_state ) return;
    ImGui::TextWrapped( "%s", m_state->m_graphId.empty() ? "Unavailable" : m_state->m_graphId.c_str() );
    if ( !m_state->m_hasGraph )
    {
        DesignerUI::Text( DesignerUI::Tone::Warning, "Animation graph unavailable." );
        return;
    }
    bool const showClipDetails = m_state->m_source == Source::Character;
    if ( showClipDetails )
    {
        ImGui::TextWrapped( "Animation set: %s", m_state->m_animationSetId.empty() ? "Unavailable" : m_state->m_animationSetId.c_str() );
        if ( !m_state->m_hasSet ) DesignerUI::Text( DesignerUI::Tone::Warning, "Animation set unavailable." );
    }
    for ( auto const& node : m_state->m_nodes )
    {
        if ( node.m_id.Get() == m_state->m_selected )
        {
            DrawAnimationStateDetails( node, showClipDetails );
            if ( node.m_denseLinks && ImGui::TreeNode( "Inspect outgoing transitions" ) )
            {
                for ( size_t index : node.m_outgoing )
                {
                    auto const& edge = m_state->m_edges[index];
                    std::string const label = std::to_string( edge.m_ordinal ) + ". " + m_state->m_nodes[edge.m_target].m_label;
                    if ( !ImGui::Selectable( label.c_str() ) ) continue;
                    auto* previous = ax::NodeEditor::GetCurrentEditor();
                    ax::NodeEditor::SetCurrentEditor( m_state->m_editor );
                    ax::NodeEditor::SelectLink( edge.m_id );
                    ax::NodeEditor::SetCurrentEditor( previous );
                    m_state->m_selected = edge.m_id.Get();
                }
                ImGui::TreePop();
            }
            return;
        }
    }
    for ( auto const& edge : m_state->m_edges )
    {
        if ( edge.m_id.Get() == m_state->m_selected )
        {
            DrawAnimationTransitionDetails( edge, m_state->m_nodes );
            return;
        }
    }
    char const* const selectionHint = showClipDetails
        ? "Select a state to preview its clip or a transition to inspect its conditions."
        : "Select a state or transition to inspect its details.";
    DesignerUI::WrappedText( DesignerUI::Tone::Muted, selectionHint );
    if ( ImGui::CollapsingHeader( "Parameters" ) )
    {
        for ( auto const& parameter : m_state->m_parameters )
        {
            std::string const value = parameter.m_type == AnimationParameterType::Trigger ? "Trigger" : AnimationGraphValue( parameter.m_type, parameter.m_value );
            ImGui::TextWrapped( "%s: %s", parameter.m_id.c_str(), value.c_str() );
        }
        if ( m_state->m_parameters.empty() ) ImGui::TextDisabled( "No authored parameters." );
    }
}
