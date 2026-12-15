#include "Game/GameEditor.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/Game.hpp"

#include "Engine/Core/EventSystem.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>

static constexpr float TOOLBAR_EDGE_PADDING   = 8.f;
static constexpr float TOOLBAR_BUTTON_PADDING = 6.f;
static constexpr float TOOLBAR_BUTTON_GAP     = 3.f;
static constexpr float TOOLBAR_GROUP_GAP      = 8.f;
static constexpr float TOOLBAR_EXIT_GAP       = 13.f;

static constexpr ImU32 TOOLBAR_TEXT    = IM_COL32( 205, 214, 244, 255 );
static constexpr ImU32 TOOLBAR_MUTED   = IM_COL32( 186, 194, 222, 255 );
static constexpr ImU32 TOOLBAR_SURFACE = IM_COL32( 49, 50, 68, 255 );
static constexpr ImU32 TOOLBAR_HOVER   = IM_COL32( 69, 71, 90, 255 );
static constexpr ImU32 TOOLBAR_GREEN   = IM_COL32( 166, 227, 161, 255 );
static constexpr ImU32 TOOLBAR_RED     = IM_COL32( 243, 139, 168, 255 );

struct ToolbarButtonStyle
{
	ImU32 m_text;
	ImU32 m_background = 0;
	ImU32 m_hovered     = TOOLBAR_SURFACE;
	ImU32 m_active      = TOOLBAR_HOVER;
	float m_rounding    = 2.f;
};

static constexpr ToolbarButtonStyle TOOLBAR_PLAY_STYLE =
	{ IM_COL32( 17, 17, 27, 255 ), TOOLBAR_GREEN, IM_COL32( 185, 234, 181, 255 ), TOOLBAR_GREEN, 0.f };
static constexpr ToolbarButtonStyle TOOLBAR_PAUSE_STYLE =
	{ TOOLBAR_GREEN, TOOLBAR_SURFACE, TOOLBAR_HOVER, TOOLBAR_SURFACE, 0.f };
static constexpr ToolbarButtonStyle TOOLBAR_STOP_STYLE     = { TOOLBAR_RED };
static constexpr ToolbarButtonStyle TOOLBAR_TOOL_STYLE     = { TOOLBAR_TEXT };
static constexpr ToolbarButtonStyle TOOLBAR_SELECTED_STYLE = { IM_COL32( 137, 180, 250, 255 ), IM_COL32( 45, 53, 75, 255 ) };
static constexpr ToolbarButtonStyle TOOLBAR_QUIET_STYLE    = { TOOLBAR_MUTED };

struct ToolbarLayout
{
	float m_leftX;
	float m_rightX;
	float m_runWidth;
	float m_stopWidth;
	float m_moreWidth;
	float m_exitWidth;
	float m_metricsWidth;
	bool  m_fullToolLabels;
	bool  m_overflow;
	bool  m_showRun;
	bool  m_showStop;
	bool  m_showExit;
};

//-----------------------------------------------------------------------------------------------
static float GetToolbarButtonWidth( char const* label )
{
	return ImGui::CalcTextSize( label, nullptr, true ).x + TOOLBAR_BUTTON_PADDING * 2.f;
}

//-----------------------------------------------------------------------------------------------
static ToolbarLayout GetToolbarLayout( float metricsWidth )
{
	float const windowWidth = ImGui::GetWindowWidth();
	float const edgePadding = std::min( TOOLBAR_EDGE_PADDING, windowWidth * 0.125f );

	ToolbarLayout layout;
	layout.m_leftX        = std::max( ImGui::GetCursorPosX(), edgePadding );
	layout.m_rightX       = windowWidth - std::max( edgePadding, ImGui::GetStyle().DisplaySafeAreaPadding.x );
	layout.m_runWidth     = std::max( { GetToolbarButtonWidth( "Play" ), GetToolbarButtonWidth( "Pause" ), GetToolbarButtonWidth( "Resume" ) } );
	layout.m_stopWidth    = GetToolbarButtonWidth( "Stop" );
	layout.m_moreWidth    = GetToolbarButtonWidth( "..." );
	layout.m_exitWidth    = GetToolbarButtonWidth( "Exit" );
	layout.m_metricsWidth = metricsWidth;

	float const availableWidth  = std::max( layout.m_rightX - layout.m_leftX, 1.f );
	float const playbackWidth    = layout.m_runWidth + TOOLBAR_BUTTON_GAP + layout.m_stopWidth;
	float const overflowWidth    = playbackWidth + TOOLBAR_GROUP_GAP + layout.m_moreWidth;
	float const fixedWidth       = overflowWidth + TOOLBAR_BUTTON_GAP * 2.f + TOOLBAR_GROUP_GAP + metricsWidth + TOOLBAR_EXIT_GAP + layout.m_exitWidth;
	float const fullToolWidth    = GetToolbarButtonWidth( "F3 Debug" ) + GetToolbarButtonWidth( "F4 Designer" );
	float const compactToolWidth = GetToolbarButtonWidth( "F3" ) + GetToolbarButtonWidth( "F4" );

	layout.m_fullToolLabels = availableWidth >= fixedWidth + fullToolWidth;
	layout.m_overflow       = availableWidth < fixedWidth + compactToolWidth;
	layout.m_showRun        = availableWidth >= layout.m_runWidth + TOOLBAR_BUTTON_GAP + layout.m_moreWidth;
	layout.m_showStop       = availableWidth >= overflowWidth;
	layout.m_showExit       = availableWidth >= overflowWidth + TOOLBAR_EXIT_GAP + layout.m_exitWidth;
	layout.m_moreWidth      = std::min( layout.m_moreWidth, availableWidth );
	return layout;
}

//-----------------------------------------------------------------------------------------------
static bool DrawToolbarButton( char const* label, float width, ToolbarButtonStyle const& buttonStyle, bool enabled = true )
{
	float const textWidth = ImGui::CalcTextSize( label, nullptr, true ).x;
	float const paddingX  = std::clamp( ( width - textWidth ) * 0.5f, 0.f, TOOLBAR_BUTTON_PADDING );
	ImVec2 const framePadding( paddingX, ImGui::GetStyle().FramePadding.y );

	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, framePadding );
	ImGui::PushStyleVar( ImGuiStyleVar_FrameBorderSize, 0.f );
	ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, buttonStyle.m_rounding );
	ImGui::PushStyleColor( ImGuiCol_Text, enabled ? buttonStyle.m_text : TOOLBAR_MUTED );
	ImGui::PushStyleColor( ImGuiCol_Button, buttonStyle.m_background );
	ImGui::PushStyleColor( ImGuiCol_ButtonHovered, buttonStyle.m_hovered );
	ImGui::PushStyleColor( ImGuiCol_ButtonActive, buttonStyle.m_active );
	ImGui::BeginDisabled( !enabled );
	bool const pressed = ImGui::Button( label, ImVec2( width, ImGui::GetFrameHeight() ) );
	ImGui::EndDisabled();
	ImGui::PopStyleColor( 4 );
	ImGui::PopStyleVar( 3 );
	return pressed;
}

//-----------------------------------------------------------------------------------------------
static bool DrawToolbarToolButton( char const* label, bool selected )
{
	return DrawToolbarButton( label, GetToolbarButtonWidth( label ), selected ? TOOLBAR_SELECTED_STYLE : TOOLBAR_TOOL_STYLE );
}

//-----------------------------------------------------------------------------------------------
GameEditor::GameEditor( AbilityAssetLibrary const& assets )
	: m_designerTools( assets )
	, m_abilityPreview( *this )
{
}

//-----------------------------------------------------------------------------------------------
GameEditor::~GameEditor() = default;

//-----------------------------------------------------------------------------------------------
void GameEditor::Update( Game* game )
{
	if ( game )
	{
		StopEditorPreviews();
		m_designerTools.Update( game->m_actors );
		return;
	}

	if ( m_characterPreview.IsVisible() )
	{
		m_abilityPreview.Stop();
		m_particlePreview.Stop();
		m_characterPreview.Update( false );
	}
	else if ( m_particlePreview.IsVisible() )
	{
		m_characterPreview.Stop();
		m_abilityPreview.Stop();
		m_particlePreview.Update( false );
	}
	else
	{
		m_characterPreview.Stop();
		m_particlePreview.Stop();
		m_abilityPreview.Update( false );
	}
}

//-----------------------------------------------------------------------------------------------
GameSessionAction GameEditor::DrawToolbar( Game* game )
{
	GameSessionAction action   = GameSessionAction::None;
	ImVec2 const editorPadding = ImGui::GetStyle().FramePadding;
	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( editorPadding.x, 10.f ) );
	if ( !ImGui::BeginMainMenuBar() )
	{
		ImGui::PopStyleVar();
		return action;
	}

	bool const sessionPaused  = game && game->IsSessionPaused();
	bool const canTogglePause = game && ( game->GetCurrentState() == GameState::Playing ||
		( game->GetCurrentState() == GameState::UpgradeSelection && sessionPaused ) );
	bool const canRun                 = !game || canTogglePause;
	bool const paused                 = game && ( sessionPaused || BlocksGameplayInput() );
	char const* const runLabel        = !game ? "Play###Run" : paused ? "Resume###Run" : "Pause###Run";
	GameSessionAction const runAction = !game ? GameSessionAction::Play : paused ? GameSessionAction::Resume : GameSessionAction::Pause;

	ToolbarLayout const layout = GetToolbarLayout( m_debugTools.GetToolbarMetricsWidth() );
	bool const showDebugMenus  = game && m_showDebugTools;
	bool toggleDebug           = false;
	bool toggleDesigner        = false;

	ImGui::SetCursorPosX( layout.m_leftX );
	if ( layout.m_showRun && DrawToolbarButton( runLabel, layout.m_runWidth, !game || paused ? TOOLBAR_PLAY_STYLE : TOOLBAR_PAUSE_STYLE, canRun ) )
	{
		action = runAction;
	}
	if ( layout.m_showStop )
	{
		ImGui::SameLine( 0.f, TOOLBAR_BUTTON_GAP );
		if ( DrawToolbarButton( "Stop", layout.m_stopWidth, TOOLBAR_STOP_STYLE, game != nullptr ) )
		{
			action = GameSessionAction::Stop;
		}
	}

	if ( !layout.m_overflow )
	{
		ImGui::SameLine( 0.f, TOOLBAR_GROUP_GAP );
		if ( game )
		{
			toggleDebug = DrawToolbarToolButton( layout.m_fullToolLabels ? "F3 Debug###DebugTool" : "F3###DebugTool", m_showDebugTools );
			if ( !layout.m_fullToolLabels )
			{
				ImGui::SetItemTooltip( "F3 Debug" );
			}
			ImGui::SameLine( 0.f, TOOLBAR_BUTTON_GAP );
		}
		toggleDesigner = DrawToolbarToolButton( layout.m_fullToolLabels ? "F4 Designer###DesignerTool" : "F4###DesignerTool", m_showDesignerTools );
		if ( !layout.m_fullToolLabels )
		{
			ImGui::SetItemTooltip( "F4 Designer" );
		}
	}

	if ( layout.m_overflow || showDebugMenus )
	{
		if ( !layout.m_overflow || layout.m_showRun )
		{
			ImGui::SameLine( 0.f, layout.m_overflow && layout.m_showStop ? TOOLBAR_GROUP_GAP : TOOLBAR_BUTTON_GAP );
		}
		if ( DrawToolbarButton( "...###ToolbarMoreButton", layout.m_moreWidth, TOOLBAR_QUIET_STYLE ) )
		{
			ImGui::OpenPopup( "##ToolbarMore" );
		}
		ImGui::SetItemTooltip( "%s", layout.m_overflow ? "More toolbar controls" : "Debug menus" );
	}

	if ( !layout.m_overflow )
	{
		ImGui::SetCursorPosX( layout.m_rightX - layout.m_exitWidth - TOOLBAR_EXIT_GAP - layout.m_metricsWidth );
		m_debugTools.DrawToolbarMetrics( game );
	}
	if ( layout.m_showExit )
	{
		ImGui::SetCursorPosX( layout.m_rightX - layout.m_exitWidth );
		if ( DrawToolbarButton( "Exit", layout.m_exitWidth, TOOLBAR_QUIET_STYLE ) )
		{
			FireEvent( "Quit" );
		}
	}

	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, editorPadding );
	if ( ImGui::BeginPopup( "##ToolbarMore" ) )
	{
		if ( layout.m_overflow )
		{
			if ( !layout.m_showRun && ImGui::MenuItem( runLabel, nullptr, false, canRun ) )
			{
				action = runAction;
			}
			if ( !layout.m_showStop && ImGui::MenuItem( "Stop", nullptr, false, game != nullptr ) )
			{
				action = GameSessionAction::Stop;
			}
			if ( game )
			{
				toggleDebug = ImGui::MenuItem( "F3 Debug", nullptr, m_showDebugTools );
			}
			toggleDesigner = ImGui::MenuItem( "F4 Designer", nullptr, m_showDesignerTools );
			if ( !layout.m_showExit && ImGui::MenuItem( "Exit" ) )
			{
				FireEvent( "Quit" );
			}
			ImGui::Separator();
		}
		if ( showDebugMenus )
		{
			m_debugTools.DrawMenu( game, true );
		}
		if ( layout.m_overflow )
		{
			if ( showDebugMenus )
			{
				ImGui::Separator();
			}
			m_debugTools.DrawToolbarMetrics( game );
		}
		else if ( !showDebugMenus )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();

	if ( toggleDebug )
	{
		bool const opening = !m_showDebugTools;
		SetToolsOpen( opening, opening ? false : m_showDesignerTools );
	}
	if ( toggleDesigner )
	{
		bool const opening = !m_showDesignerTools;
		SetToolsOpen( opening ? false : m_showDebugTools, opening );
	}

	ImGui::EndMainMenuBar();
	ImGui::PopStyleVar();
	return action;
}

//-----------------------------------------------------------------------------------------------
GameSessionAction GameEditor::Draw( Game* game )
{
	m_abilityPreview.PrepareFrame( game != nullptr );
	m_particlePreview.PrepareFrame( game != nullptr );
	m_characterPreview.PrepareFrame( game != nullptr );
	if ( !game )
	{
		m_showDebugTools = false;
	}

	GameSessionAction action = GameSessionAction::None;
	{
		DesignerUI::ScopedTheme theme;
		action = DrawToolbar( game );
		if ( !game && !m_showDebugTools && !m_showDesignerTools )
		{
			SetToolsOpen( false, true );
		}
		m_debugTools.Draw( game, m_showDebugTools );
	}
	std::vector< Actor* > const emptyActors;
	m_designerTools.Draw( game ? game->m_actors : emptyActors,
		game ? game->m_playerController : nullptr, m_showDesignerTools, game != nullptr, &m_abilityPreview, &m_particlePreview, &m_characterPreview );
	return action;
}

//-----------------------------------------------------------------------------------------------
void GameEditor::RenderPreview( std::vector< Actor* > const& actors, Actor const* previewActor ) const
{
	m_designerTools.RenderPreview( actors, previewActor, m_showDesignerTools );
}

//-----------------------------------------------------------------------------------------------
void GameEditor::RenderEditorPreviews() const
{
	if ( m_characterPreview.IsVisible() )
	{
		m_characterPreview.Render();
	}
	else if ( m_particlePreview.IsVisible() )
	{
		m_particlePreview.Render();
	}
	else
	{
		m_abilityPreview.Render();
	}
}

//-----------------------------------------------------------------------------------------------
void GameEditor::StopEditorPreviews()
{
	m_abilityPreview.Stop();
	m_particlePreview.Stop();
	m_characterPreview.Stop();
}

//-----------------------------------------------------------------------------------------------
void GameEditor::DetachSession()
{
	StopEditorPreviews();
	m_showDebugTools = false;
	m_designerTools.DetachSession();
	m_debugTools.DetachSession();
}

//-----------------------------------------------------------------------------------------------
void GameEditor::RefreshResources()
{
	m_characterPreview.Stop();
	m_designerTools.RefreshResources();
}

//-----------------------------------------------------------------------------------------------
void GameEditor::SetToolsOpen( bool debugOpen, bool designerOpen )
{
	m_showDebugTools    = debugOpen && !designerOpen;
	m_showDesignerTools = designerOpen;
}

//-----------------------------------------------------------------------------------------------
bool GameEditor::IsDebugToolsOpen() const
{
	return m_showDebugTools;
}

//-----------------------------------------------------------------------------------------------
bool GameEditor::IsDesignerToolsOpen() const
{
	return m_showDesignerTools;
}

//-----------------------------------------------------------------------------------------------
bool GameEditor::BlocksGameplayInput() const
{
	return m_showDebugTools || m_showDesignerTools;
}
