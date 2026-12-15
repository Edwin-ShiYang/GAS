#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerAbilityGraphPanel.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/DesignerAbilityDocument.hpp"
#include "ThirdParty/ImGuiNodeEditor/imgui_node_editor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <tuple>

static ImColor const GRAPH_TEXT  ( 205, 214, 244 );
static ImColor const GRAPH_MUTED ( 166, 173, 200 );
static ImColor const GRAPH_BLUE  ( 137, 180, 250 );
static ImColor const GRAPH_MAUVE ( 203, 166, 247 );
static ImColor const GRAPH_TEAL  ( 148, 226, 213 );
static ImColor const GRAPH_RED   ( 243, 139, 168 );

struct DesignerAbilityGraphPanel::State
{
	struct Trigger
	{
		AbilityBehaviorTimelineMarker m_marker;
		std::string                   m_value;
		ax::NodeEditor::NodeId        m_node;
		ax::NodeEditor::PinId         m_output;
		ax::NodeEditor::PinId         m_input;
		ax::NodeEditor::LinkId        m_link;
	};

	struct Behavior
	{
		ax::NodeEditor::NodeId m_node;
		std::string            m_name;
		bool                   m_valid = false;
		std::vector< Trigger > m_triggers;
	};

	using NodeKey = std::tuple< int, std::string, std::optional< std::uint32_t > >;

	AbilityEditorDocument const*      m_document = nullptr;
	std::string                       m_abilityId;
	std::vector< AbilityActionDraft > m_actions;
	std::vector< Behavior >           m_behaviors;
	std::vector< NodeKey >            m_keys;
	ax::NodeEditor::EditorContext*    m_editor = nullptr;
	ax::NodeEditor::NodeId            m_pressed;

	~State();
	void Refresh( AbilityEditorDocument const& document );
	void CloseEditor();
	bool ReadClick( bool allowSelection, AbilityGraphSelection& selection );
	void DrawCards( AbilityEditorDocument const& document, bool arrange ) const;
};

//-----------------------------------------------------------------------------------------------
static bool IsGraphScalarField( AbilityBehaviorDescriptor const& descriptor, std::string const& fieldId )
{
	for ( AbilityBehaviorField const& field : descriptor.GetFields() )
	{
		if ( field.m_id == fieldId )
			return field.m_type != AbilityBehaviorFieldType::Collection && field.m_type != AbilityBehaviorFieldType::BehaviorList;
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
static std::string GraphTriggerValue( AbilityBehaviorTimelineMarker const& marker )
{
	if ( !marker.m_eventName.empty() )
		return marker.m_eventName;
	if ( !marker.m_authoredTimeSeconds || !std::isfinite( *marker.m_authoredTimeSeconds ) || *marker.m_authoredTimeSeconds < 0.0 )
		return {};
	char seconds[48];
	double const value = *marker.m_authoredTimeSeconds;
	std::snprintf( seconds, sizeof( seconds ), value < 1000000.0 ? "%.2f s" : "%.6g s", value );
	return seconds;
}

//-----------------------------------------------------------------------------------------------
DesignerAbilityGraphPanel::State::~State()
{
	CloseEditor();
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityGraphPanel::State::CloseEditor()
{
	if ( m_editor )
		ax::NodeEditor::DestroyEditor( m_editor );
	m_editor = nullptr;
	m_pressed = {};
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityGraphPanel::State::Refresh( AbilityEditorDocument const& document )
{
	auto const& source    = document.GetSource();
	auto const& abilityId = source.m_isAsset ? source.m_assetId : document.m_draft.m_tag;
	bool const newAbility = m_document != &document || m_abilityId != abilityId;
	if ( !newAbility && m_actions == document.m_draft.m_actions )
		return;

	m_document  = &document;
	m_abilityId = abilityId;
	m_actions   = document.m_draft.m_actions;
	m_behaviors.clear();
	std::vector< NodeKey > keys;
	std::uintptr_t nextId = 2;
	for ( AbilityActionDraft const& action : m_actions )
	{
		Behavior& behavior = m_behaviors.emplace_back();
		behavior.m_node = nextId++;
		auto const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
		behavior.m_name = descriptor ? descriptor->GetDisplayName() : action.m_type;
		keys.emplace_back( action.m_sourceIndex, action.m_type, std::nullopt );

		std::vector< AbilityActionDefinition > definitions;
		std::string error;
		if ( !DesignerAbilityActions::Resolve( { action }, definitions, error ) )
			continue;
		auto const& definition = definitions.front();
		behavior.m_valid = true;
		behavior.m_name  = definition.m_descriptor->GetDisplayName();
		for ( auto const& marker : definition.m_definition->DescribeTimeline().m_markers )
		{
			std::string value = GraphTriggerValue( marker );
			if ( value.empty() || marker.m_label.empty() || !IsGraphScalarField( *definition.m_descriptor, marker.m_fieldId ) )
				continue;
			keys.emplace_back( action.m_sourceIndex, action.m_type, marker.m_token );
			behavior.m_triggers.push_back( { marker, std::move( value ), nextId++, nextId++, nextId++, nextId++ } );
		}
	}
	if ( newAbility || keys != m_keys )
		CloseEditor();
	m_keys = std::move( keys );
}

//-----------------------------------------------------------------------------------------------
static void SetGraphStyle()
{
	auto& style = ax::NodeEditor::GetStyle();
	style.NodePadding             = ImVec4( 10.f, 8.f, 10.f, 8.f );
	style.NodeRounding            = 6.f;
	style.NodeBorderWidth         = 1.f;
	style.HoveredNodeBorderWidth  = 1.5f;
	style.SelectedNodeBorderWidth = 2.f;
	style.LinkStrength            = 48.f;
	style.Colors[ax::NodeEditor::StyleColor_Bg]                = ImColor( 30, 30, 46 );
	style.Colors[ax::NodeEditor::StyleColor_Grid]              = ImColor( 108, 112, 134, 45 );
	style.Colors[ax::NodeEditor::StyleColor_NodeBg]            = ImColor( 49, 50, 68 );
	style.Colors[ax::NodeEditor::StyleColor_NodeBorder]        = ImColor( 108, 112, 134 );
	style.Colors[ax::NodeEditor::StyleColor_HovNodeBorder]     = GRAPH_MUTED;
	style.Colors[ax::NodeEditor::StyleColor_SelNodeBorder]     = GRAPH_BLUE;
	style.Colors[ax::NodeEditor::StyleColor_HovLinkBorder]     = GRAPH_MUTED;
	style.Colors[ax::NodeEditor::StyleColor_SelLinkBorder]     = GRAPH_BLUE;
	style.Colors[ax::NodeEditor::StyleColor_NodeSelRect]       = ImColor( 137, 180, 250, 38 );
	style.Colors[ax::NodeEditor::StyleColor_NodeSelRectBorder] = GRAPH_BLUE;
	style.Colors[ax::NodeEditor::StyleColor_LinkSelRect]       = style.Colors[ax::NodeEditor::StyleColor_NodeSelRect];
	style.Colors[ax::NodeEditor::StyleColor_LinkSelRectBorder] = GRAPH_BLUE;
}

//-----------------------------------------------------------------------------------------------
static void GraphText( char const* text, ImColor const& color, float width )
{
	ImGui::PushStyleColor( ImGuiCol_Text, color.Value );
	ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + width );
	ImGui::TextUnformatted( text );
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
}

//-----------------------------------------------------------------------------------------------
static void GraphPin( ax::NodeEditor::PinId id, ax::NodeEditor::PinKind kind, ImColor const& color )
{
	ax::NodeEditor::BeginPin( id, kind );
	float const size = ImGui::GetTextLineHeight();
	ImVec2 const pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy( ImVec2( size, size ) );
	ImGui::GetWindowDrawList()->AddCircleFilled( ImVec2( pos.x + size * 0.5f, pos.y + size * 0.5f ), size * 0.27f, color );
	ax::NodeEditor::EndPin();
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityGraphPanel::State::DrawCards( AbilityEditorDocument const& document, bool arrange ) const
{
	float const font  = ImGui::GetFontSize();
	float const width = font * 10.f;
	float const left  = font;
	float const right = left + width + 20.f + font * 4.f;
	float y = font;

	auto const& source = document.GetSource();
	auto const& draft  = document.m_draft;
	if ( arrange )
		ax::NodeEditor::SetNodePosition( 1, ImVec2( left, y ) );
	ax::NodeEditor::BeginNode( 1 );
	GraphText( "Ability", GRAPH_BLUE, width * 2.f );
	GraphText( source.m_displayName.empty() ? draft.m_tag.c_str() : source.m_displayName.c_str(), GRAPH_TEXT, width * 2.f );
	std::string animation = "Animation  " + draft.m_animationTrigger;
	GraphText( animation.c_str(), GRAPH_MUTED, width * 2.f );
	ax::NodeEditor::EndNode();
	y += ax::NodeEditor::GetNodeSize( 1 ).y + font * 1.5f;

	for ( size_t i = 0; i < m_behaviors.size(); ++i )
	{
		Behavior const& behavior = m_behaviors[i];
		float markerY = y;
		for ( Trigger const& trigger : behavior.m_triggers )
		{
			bool const     isEvent = !trigger.m_marker.m_eventName.empty();
			ImColor const& accent  = isEvent ? GRAPH_MAUVE : GRAPH_TEAL;
			if ( arrange )
				ax::NodeEditor::SetNodePosition( trigger.m_node, ImVec2( left, markerY ) );
			ax::NodeEditor::BeginNode( trigger.m_node );
			float const startX = ImGui::GetCursorPosX();
			GraphText( isEvent ? "Event" : "Time", accent, width );
			ImGui::SameLine();
			ImGui::SetCursorPosX( startX + width - ImGui::GetTextLineHeight() );
			GraphPin( trigger.m_output, ax::NodeEditor::PinKind::Output, accent );
			GraphText( trigger.m_value.c_str(), GRAPH_TEXT, width );
			ax::NodeEditor::EndNode();
			markerY += ax::NodeEditor::GetNodeSize( trigger.m_node ).y + font;
		}

		if ( arrange )
			ax::NodeEditor::SetNodePosition( behavior.m_node, ImVec2( right, y ) );
		ax::NodeEditor::BeginNode( behavior.m_node );
		GraphText( behavior.m_name.c_str(), GRAPH_BLUE, width );
		if ( !behavior.m_valid )
			GraphText( "Check behavior data", GRAPH_RED, width );
		for ( Trigger const& trigger : behavior.m_triggers )
		{
			bool const isEvent = !trigger.m_marker.m_eventName.empty();
			GraphPin( trigger.m_input, ax::NodeEditor::PinKind::Input, isEvent ? GRAPH_MAUVE : GRAPH_TEAL );
			ImGui::SameLine();
			GraphText( trigger.m_marker.m_label.c_str(), GRAPH_MUTED, width );
		}
		ax::NodeEditor::EndNode();
		for ( Trigger const& trigger : behavior.m_triggers )
		{
			bool const isEvent = !trigger.m_marker.m_eventName.empty();
			ax::NodeEditor::Link( trigger.m_link, trigger.m_output, trigger.m_input, isEvent ? GRAPH_MAUVE : GRAPH_TEAL, 2.f );
		}
		y = std::max( markerY, y + ax::NodeEditor::GetNodeSize( behavior.m_node ).y + font ) + font;
	}
}

//-----------------------------------------------------------------------------------------------
static void RejectGraphEdits()
{
	if ( ax::NodeEditor::BeginCreate() )
	{
		ax::NodeEditor::PinId start;
		ax::NodeEditor::PinId end;
		if ( ax::NodeEditor::QueryNewLink( &start, &end ) || ax::NodeEditor::QueryNewNode( &start ) )
			ax::NodeEditor::RejectNewItem( GRAPH_RED );
	}
	ax::NodeEditor::EndCreate();
	if ( ax::NodeEditor::BeginDelete() )
	{
		ax::NodeEditor::NodeId node;
		ax::NodeEditor::LinkId link;
		while ( ax::NodeEditor::QueryDeletedNode( &node ) )
			ax::NodeEditor::RejectDeletedItem();
		while ( ax::NodeEditor::QueryDeletedLink( &link ) )
			ax::NodeEditor::RejectDeletedItem();
	}
	ax::NodeEditor::EndDelete();
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityGraphPanel::State::ReadClick( bool allowSelection, AbilityGraphSelection& selection )
{
	auto const  hovered = ax::NodeEditor::GetHoveredNode();
	auto const& io      = ImGui::GetIO();
	if ( !allowSelection || io.KeyMods || ax::NodeEditor::GetHoveredPin() || ImGui::IsMouseDragging( ImGuiMouseButton_Left ) )
		m_pressed = {};
	else if ( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) )
		m_pressed = hovered;
	if ( !ImGui::IsMouseReleased( ImGuiMouseButton_Left ) )
		return false;
	auto const clicked = m_pressed;
	m_pressed = {};
	if ( !clicked || clicked != hovered || !ax::NodeEditor::IsNodeSelected( clicked ) )
		return false;
	if ( clicked == ax::NodeEditor::NodeId( 1 ) )
	{
		selection = { -1, "animationTrigger" };
		return true;
	}
	for ( size_t i = 0; i < m_behaviors.size(); ++i )
	{
		Behavior const& behavior = m_behaviors[i];
		if ( clicked == behavior.m_node )
		{
			selection = { static_cast< int >( i ), {} };
			return true;
		}
		for ( Trigger const& trigger : behavior.m_triggers )
		{
			if ( clicked == trigger.m_node )
			{
				selection = { static_cast< int >( i ), trigger.m_marker.m_fieldId };
				return true;
			}
		}
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
DesignerAbilityGraphPanel::DesignerAbilityGraphPanel() = default;

//-----------------------------------------------------------------------------------------------
DesignerAbilityGraphPanel::~DesignerAbilityGraphPanel() = default;

//-----------------------------------------------------------------------------------------------
void DesignerAbilityGraphPanel::Reset()
{
	m_state.reset();
}

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityGraphPanel::Draw( AbilityEditorDocument const& document, bool allowSelection, AbilityGraphSelection& selection )
{
	if ( !ImGui::GetCurrentContext() )
		return false;
	if ( !m_state )
		m_state = std::make_unique< State >();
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
		SetGraphStyle();
		ax::NodeEditor::EnableShortcuts( false );
	}
	ImGui::PushID( this );
	ax::NodeEditor::Begin( "AbilityGraph" );
	m_state->DrawCards( document, arrange );
	RejectGraphEdits();
	ax::NodeEditor::End();
	bool const selected = m_state->ReadClick( allowSelection, selection );
	ImGui::PopID();
	ax::NodeEditor::SetCurrentEditor( previous );
	return selected;
}
