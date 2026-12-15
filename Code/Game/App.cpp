#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/App.hpp"
#include "Game/AbilityAssetLoader.hpp"
#include "Game/AbilitySystemComponentAssetLibrary.hpp"
#include "Game/AnimationGraphAssetLibrary.hpp"
#include "Game/GameplayEffectAssetLibrary.hpp"
#include "Game/Game.hpp"
#include "Game/GameEditor.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Input/InputSystem.hpp"
#include "Engine/Renderer/DebugRenderSystem.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Math/AABB2.hpp"
#include "GameCommon.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Game/GameGASRegistration.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <cmath>
#include <filesystem>
#include <system_error>
#include <windows.h>

//-----------------------------------------------------------------------------------------------
static std::string ResolveEditorFontPath( std::string const& configuredPath )
{
    constexpr char directoryPrefix[] = "%WINDIR%";
    constexpr std::size_t prefixLength = sizeof( directoryPrefix ) - 1;
    if ( configuredPath.compare( 0, prefixLength, directoryPrefix ) != 0 ) return configuredPath;

    char const* fallback = "Data/Fonts/Consolas-Regular.ttf";
    constexpr UINT directoryCapacity = MAX_PATH + 1;
    wchar_t directory[directoryCapacity] = {};
    UINT const length = GetWindowsDirectoryW( directory, directoryCapacity );
    if ( length == 0 || length >= directoryCapacity ) return fallback;

    std::string relative = configuredPath.substr( prefixLength );
    std::size_t const firstCharacter = relative.find_first_not_of( "/\\" );
    if ( firstCharacter == std::string::npos ) return fallback;
    relative.erase( 0, firstCharacter );
    std::filesystem::path const relativePath = std::filesystem::u8path( relative );
    if ( relativePath.has_root_name() || relativePath.has_root_directory() ) return fallback;

    std::filesystem::path const fontPath = std::filesystem::path( directory ) / relativePath;
    std::error_code error;
    return std::filesystem::is_regular_file( fontPath, error ) ? fontPath.u8string() : fallback;
}

//-----------------------------------------------------------------------------------------------
App*                  g_app = nullptr;
RandomNumberGenerator g_rng;

//-----------------------------------------------------------------------------------------------
App::App()
    : m_abilityAssets( AbilityAssetLoader::DIRECTORY )
{
    Startup();
}

//-----------------------------------------------------------------------------------------------
void App::Startup()
{
	LoadGameConfig( "Data/GameConfig.xml" );

	GameGAS::RegisterAbilityTypes();
	std::string abilityAssetError;
	bool const assetsLoaded = m_abilityAssets.Refresh( abilityAssetError );
	GUARANTEE_OR_DIE( assetsLoaded, "Failed to load ability assets: " + abilityAssetError );

	EngineConfig config = CreateEngineConfig();
	g_engine = new Engine( config );
	g_engine->Startup();

	Clock::CreateSystemClock();

	GameGAS::RegisterGameplayCues();

	LoadFonts();

	DebugRenderConfig debugRenderConfig;
	DebugRenderSystemStartup( debugRenderConfig );

	RenderLoadingScreen();

	m_gameResources.Startup( m_abilityAssets );
	m_editor = std::make_unique< GameEditor >( m_abilityAssets );
	m_editor->RefreshResources();
	g_engine->m_input->SetCursorMode( CursorMode::POINTER );

	SubscribeEventCallbackFunction( "Quit", App::Event_Quit );
	SubscribeEventCallbackFunction( "TimeScale", App::Event_SetTimeScale );

	StartSession();
}

//-----------------------------------------------------------------------------------------------
App::~App()
{
    Shutdown();
}

//-----------------------------------------------------------------------------------------------
void App::Shutdown()
{
    if ( m_editor )
    {
        m_editor->DetachSession();
    }

    if ( m_game )
    {
        delete m_game;
        m_game = nullptr;
    }

    m_editor.reset();
    m_gameResources.Shutdown();

    DebugRenderSystemShutdown();
    Clock::DestroySystemClock();

    if ( g_engine )
    {
        g_engine->Shutdown();
        delete g_engine;
        g_engine = nullptr;
    }
}

//-----------------------------------------------------------------------------------------------
void App::RunMainLoop()
{
    while ( !IsQuitting() )
    {
        RunFrame();
    }
}

//-----------------------------------------------------------------------------------------------
void App::RunFrame()
{
    Clock::GetSystemClock().TickSystemClock();

    g_engine->BeginFrame();
    DebugRenderBeginFrame();
    if ( m_game ) m_game->BeginFrame();

    Update();
    Render();

    if ( m_game ) m_game->EndFrame();
    DebugRenderEndFrame();
    g_engine->EndFrame();
}

//-----------------------------------------------------------------------------------------------
void App::Update()
{
    UpdateFromKeyboard();
    ApplySessionAction( m_editor->Draw( m_game ) );
    if ( m_game )
    {
        m_game->SetEditorInputBlocked( m_editor->BlocksGameplayInput() );
        m_game->Update();
    }
    m_editor->Update( m_game );
}

//-----------------------------------------------------------------------------------------------
void App::Render() const
{
    if ( m_game && !m_editor->IsDesignerToolsOpen() )
    {
        m_game->Render();
    }
    else
    {
        g_engine->m_render->ClearScreen( Rgba8( 24, 24, 37 ) );
    }

    m_editor->RenderEditorPreviews();

    if ( g_engine->m_devConsole->GetMode() == DevConsoleMode::OPEN_FULL )
    {
        AABB2 bounds = g_engine->m_window->GetClientBounds();
        g_engine->m_devConsole->Render( bounds );
    }
}

//-----------------------------------------------------------------------------------------------
void App::UpdateFromKeyboard()
{
    if ( g_engine->m_input->WasKeyJustPressed( KEYCODE_TILDE ) )
    {
        g_engine->m_devConsole->ToggleOpen( DevConsoleMode::OPEN_FULL );
        g_engine->m_input->SetCursorMode( CursorMode::POINTER );
    }

    if ( m_isSlowMotionHeld && ( !g_engine->m_input->IsKeyDown( 'T' ) || !m_game ||
        m_editor->BlocksGameplayInput() || m_game->IsSessionPaused() ) )
    {
        if ( m_game && m_game->m_clock ) m_game->m_clock->SetTimeScale( 1.0 );
        m_isSlowMotionHeld = false;
    }

    if ( g_engine->m_devConsole->IsOpen() )
    {
        return;
    }

    ImGuiIO const& io             = ImGui::GetIO();
    bool const    canSwitchTools = !io.WantTextInput && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup );
    if ( m_game && canSwitchTools && g_engine->m_input->WasKeyJustPressed( KEYCODE_F3 ) )
    {
        bool const opening = !m_editor->IsDebugToolsOpen();
        m_editor->SetToolsOpen( opening, opening ? false : m_editor->IsDesignerToolsOpen() );
    }
    if ( canSwitchTools && g_engine->m_input->WasKeyJustPressed( KEYCODE_F4 ) )
    {
        bool const opening = !m_editor->IsDesignerToolsOpen();
        m_editor->SetToolsOpen( opening ? false : m_editor->IsDebugToolsOpen(), opening );
    }
    if ( io.WantCaptureKeyboard )
    {
        return;
    }

    bool const allowGameShortcuts = m_game && m_game->m_clock && !m_editor->BlocksGameplayInput();
    if ( allowGameShortcuts && g_engine->m_input->WasKeyJustPressed( KEYCODE_F1 ) )
    {
        m_game->m_cameraMode = m_game->m_cameraMode == CameraMode::TopDown ? CameraMode::FreeFly : CameraMode::TopDown;
    }
    if ( allowGameShortcuts && g_engine->m_input->WasKeyJustPressed( KEYCODE_F5 ) )
    {
        m_game->m_showAiDebug = !m_game->m_showAiDebug;
    }
    if ( allowGameShortcuts && g_engine->m_input->WasKeyJustPressed( KEYCODE_F6 ) )
    {
        m_game->m_showDebugRender = !m_game->m_showDebugRender;
    }
    if ( allowGameShortcuts && g_engine->m_input->WasKeyJustPressed( 'P' ) )
    {
        m_game->SetSessionPaused( !m_game->IsSessionPaused() );
    }
    if ( allowGameShortcuts && g_engine->m_input->WasKeyJustPressed( 'O' ) )
    {
        m_game->StepSession();
    }
    if ( allowGameShortcuts && !m_game->IsSessionPaused() && g_engine->m_input->IsKeyDown( 'T' ) )
    {
        m_game->m_clock->SetTimeScale( 0.1 );
        m_isSlowMotionHeld = true;
    }

    if ( g_engine->m_input->WasKeyJustPressed( KEYCODE_ESC ) )
    {
        SetIsQuitting();
    }
    if ( g_engine->m_input->WasKeyJustPressed( KEYCODE_F8 ) )
    {
        ResetGame();
    }
}

//-----------------------------------------------------------------------------------------------
void App::SetIsQuitting()
{
    m_isQuitting = true;
}

//-----------------------------------------------------------------------------------------------
bool App::IsQuitting() const
{
    return m_isQuitting;
}

//-----------------------------------------------------------------------------------------------
void App::LoadGameConfig( char const* path )
{
    XmlResult result = m_gameConfigDoc.LoadFile( path );
    GUARANTEE_OR_DIE( result == XML_SUCCESS, "Failed to load XML file!" );

    XmlElement* root = m_gameConfigDoc.RootElement();
    GUARANTEE_OR_DIE( root != nullptr, "No root element!" );

    g_gameConfigBlackboard.PopulateFromXmlElementAttributes( *root );
}

//-----------------------------------------------------------------------------------------------
void App::LoadFonts()
{
	std::string fontPath = g_gameConfigBlackboard.GetValue( "defaultFont", "Data/Fonts/SquirrelFixedFont" );
	g_engine->m_render->CreateOrGetTextureFromFile( ( fontPath + ".png" ).c_str() );
	g_engine->m_render->CreateOrGetBitmapFont( fontPath.c_str(), "DefaultFont" );
}

//-----------------------------------------------------------------------------------------------
void App::ResetGame()
{
    bool const hadSession   = m_game != nullptr;
    bool const debugOpen    = m_editor->IsDebugToolsOpen();
    bool const designerOpen = m_editor->IsDesignerToolsOpen();
    StopSession();
    m_gameResources.Shutdown();
    m_gameResources.Startup( m_abilityAssets );
    m_editor->RefreshResources();
    if ( hadSession )
    {
        StartSession();
    }
    m_editor->SetToolsOpen( debugOpen, designerOpen );
}

//-----------------------------------------------------------------------------------------------
void App::StartSession()
{
    if ( m_game || !m_editor )
    {
        return;
    }
    m_editor->StopEditorPreviews();
    m_editor->SetToolsOpen( false, false );
    m_game = new Game( *m_editor );
    try
    {
        m_game->Startup( m_abilityAssets );
    }
    catch ( ... )
    {
        StopSession();
        throw;
    }
}

//-----------------------------------------------------------------------------------------------
void App::StopSession()
{
    if ( m_editor ) m_editor->DetachSession();
    delete m_game;
    m_game = nullptr;
    m_isSlowMotionHeld = false;
    if ( m_editor )
    {
        m_editor->RefreshResources();
        m_editor->SetToolsOpen( false, true );
    }
    if ( g_engine && g_engine->m_input )
    {
        g_engine->m_input->SetCursorMode( CursorMode::POINTER );
    }
}

//-----------------------------------------------------------------------------------------------
void App::ApplySessionAction( GameSessionAction action )
{
    switch ( action )
    {
        case GameSessionAction::Play: StartSession(); break;
        case GameSessionAction::Stop: StopSession(); break;
        case GameSessionAction::Pause:
            if ( m_game ) m_game->SetSessionPaused( true );
            break;
        case GameSessionAction::Resume:
            if ( m_game )
            {
                m_editor->SetToolsOpen( false, false );
                m_game->SetEditorInputBlocked( false );
                m_game->SetSessionPaused( false );
            }
            break;
        case GameSessionAction::None: break;
    }
}

//-----------------------------------------------------------------------------------------------
static std::string GetRuntimeXmlFilePath( std::string const& assetPath, char const* assetType )
{
    try
    {
        std::filesystem::path path = std::filesystem::u8path( assetPath );
        std::filesystem::path const relative = path.lexically_relative( std::filesystem::current_path() );
        if ( !relative.empty() ) path = relative;
        std::string const runtimePath = path.string();
        GUARANTEE_OR_DIE( !runtimePath.empty() && std::filesystem::path( runtimePath ) == path,
            std::string( assetType ) + " definition path cannot be represented by the runtime XML reader: " + assetPath );
        return runtimePath;
    }
    catch ( std::system_error const& error )
    {
        ERROR_AND_DIE( "Cannot prepare " + std::string( assetType ) + " definition path '" + assetPath + "': " + error.what() );
    }
}

//-----------------------------------------------------------------------------------------------
EngineConfig App::CreateEngineConfig()
{
    EngineConfig config;

    config.m_particleSystemConfig.m_isEnabled  = g_gameConfigBlackboard.GetValue( "particle", false );
    config.m_animationSystemConfig.m_isEnabled = g_gameConfigBlackboard.GetValue( "animation", false );
    config.m_abilitySystemConfig.m_isEnabled   = g_gameConfigBlackboard.GetValue( "gas", false );
    config.m_networkConfig.m_isEnabled         = g_gameConfigBlackboard.GetValue( "network", false );

    if ( config.m_animationSystemConfig.m_isEnabled )
    {
        auto const& settings       = g_gameConfigBlackboard.GetKeyValuePairs();
        auto const  graphDirectory = settings.find( "animationGraphAssets" );
        if ( graphDirectory != settings.end() )
        {
            AnimationGraphAssetLibrary graphAssets( graphDirectory->second );
            std::string graphAssetError;
            bool const graphsLoaded = graphAssets.Refresh( graphAssetError );
            GUARANTEE_OR_DIE( graphsLoaded, "Failed to load animation graph assets: " + graphAssetError );
            GUARANTEE_OR_DIE( !graphAssets.GetAssets().empty(), "No animation graph assets were found in " + graphDirectory->second );
            for ( AnimationGraphAssetEntry const& entry : graphAssets.GetAssets() )
            {
                config.m_animationSystemConfig.m_additionalAnimationGraphDefsFilePaths.push_back( GetRuntimeXmlFilePath( entry.m_path, "Animation graph" ) );
            }
        }
        else
        {
            config.m_animationSystemConfig.m_animationGraphDefsFilePath = g_gameConfigBlackboard.GetValue( "animationGraphDefs", "" );
            GUARANTEE_OR_DIE( !config.m_animationSystemConfig.m_animationGraphDefsFilePath.empty(), "GameConfig is missing required attribute: animationGraphDefs" );
        }

        config.m_animationSystemConfig.m_animationSetDefsFilePath = g_gameConfigBlackboard.GetValue( "animationSetDefs", "" );
        GUARANTEE_OR_DIE( !config.m_animationSystemConfig.m_animationSetDefsFilePath.empty(), "GameConfig is missing required attribute: animationSetDefs" );
    }

    if ( config.m_abilitySystemConfig.m_isEnabled )
    {
        std::string const effectDirectory = g_gameConfigBlackboard.GetValue( "gameplayEffectAssets", GameplayEffectAssetLibrary::DIRECTORY );
        GameplayEffectAssetLibrary effectAssets( effectDirectory );
        std::string effectAssetError;
        bool const effectsLoaded = effectAssets.Refresh( effectAssetError );
        GUARANTEE_OR_DIE( effectsLoaded, "Failed to load gameplay effect assets: " + effectAssetError );
        GUARANTEE_OR_DIE( !effectAssets.GetAssets().empty(), "No gameplay effect assets were found in " + effectDirectory );
        for ( GameplayEffectAssetEntry const& entry : effectAssets.GetAssets() )
        {
            config.m_abilitySystemConfig.m_additionalGameplayEffectDefsFilePaths.push_back( entry.m_path );
        }

        std::string const ascDirectory = g_gameConfigBlackboard.GetValue( "abilitySystemComponentAssets", AbilitySystemComponentAssetLibrary::DIRECTORY );
        AbilitySystemComponentAssetLibrary ascAssets( ascDirectory );
        std::string ascError;
        GUARANTEE_OR_DIE( ascAssets.Refresh( ascError ), "Failed to load ASC assets: " + ascError );
        GUARANTEE_OR_DIE( !ascAssets.GetAssets().empty(), "No ASC assets were found in " + ascDirectory );
        for ( AbilitySystemComponentAssetEntry const& entry : ascAssets.GetAssets() )
        {
            config.m_abilitySystemConfig.m_additionalAbilitySystemComponentDefsFilePaths.push_back( GetRuntimeXmlFilePath( entry.m_path, "ASC" ) );
        }

		config.m_abilitySystemConfig.m_gameplayTagDefsFilePath = g_gameConfigBlackboard.GetValue( "gameplayTagDefs", "" );
		GUARANTEE_OR_DIE( !config.m_abilitySystemConfig.m_gameplayTagDefsFilePath.empty(), "GameConfig is missing required attribute: gameplayTagDefs" );

        std::string abilityAssetError;
        bool const assetsConfigured = AbilityAssetLoader::Configure( config.m_abilitySystemConfig, m_abilityAssets, abilityAssetError );
        GUARANTEE_OR_DIE( assetsConfigured, "Failed to configure ability assets: " + abilityAssetError );
    }

    bool        isFullScreen             = g_gameConfigBlackboard.GetValue( "isFullScreen", false );
    std::string windowTitle              = g_gameConfigBlackboard.GetValue( "windowTitle", "Unknow Title" );
    config.m_windowConfig.m_windowTitle  = windowTitle;
    config.m_windowConfig.m_isFullScreen = isFullScreen;

    std::string imguiFontPath                 = g_gameConfigBlackboard.GetValue( "imguiFontPath", "Data/Fonts/Consolas-Regular.ttf" );
    float       imguiFontSize                 = g_gameConfigBlackboard.GetValue( "imguiFontSize", 18.0f );
    config.m_dearImGUISystemConfig.m_fontPath = ResolveEditorFontPath( imguiFontPath );
    config.m_dearImGUISystemConfig.m_fontSize = imguiFontSize;

    config.m_renderConfig.m_enablePBR                = true;
    config.m_renderConfig.m_hdrTexture               = g_gameConfigBlackboard.GetValue( "hdrTexture", "" );
    config.m_renderConfig.m_pbrLitStatic             = g_gameConfigBlackboard.GetValue( "pbrLitStatic", "Data/Shaders/pbrLitStatic" );
    config.m_renderConfig.m_pbrLitSkinned            = g_gameConfigBlackboard.GetValue( "pbrLitSkinned", "Data/Shaders/pbrLitSkinned" );
    config.m_renderConfig.m_brightPass               = g_gameConfigBlackboard.GetValue( "brightPass", "Data/Shaders/BrightPass" );
    config.m_renderConfig.m_horizontalBlurPass       = g_gameConfigBlackboard.GetValue( "horizontalBlurPass", "Data/Shaders/HorizontalBlurPass" );
    config.m_renderConfig.m_verticalBlurPass         = g_gameConfigBlackboard.GetValue( "verticalBlurPass", "Data/Shaders/VerticalBlur" );
    config.m_renderConfig.m_toneMappingPass          = g_gameConfigBlackboard.GetValue( "toneMappingPass", "Data/Shaders/ToneMapping" );
    config.m_renderConfig.m_shadowMap                = g_gameConfigBlackboard.GetValue( "shadowMap", "Data/Shaders/ShadowMap" );
    config.m_renderConfig.m_skybox                   = g_gameConfigBlackboard.GetValue( "skybox", "Data/Shaders/Skybox" );
    config.m_renderConfig.m_equirectangularToCubemap = g_gameConfigBlackboard.GetValue( "equirectangularToCubemap", "Data/Shaders/EquirectangularToCubemap" );
    config.m_renderConfig.m_irradianceConvolution    = g_gameConfigBlackboard.GetValue( "irradianceConvolution", "Data/Shaders/IrradianceConvolution" );
    config.m_renderConfig.m_prefilterEnvironment     = g_gameConfigBlackboard.GetValue( "prefilterEnvironment", "Data/Shaders/PrefilterEnvironment" );
    config.m_renderConfig.m_brdfIntegration          = g_gameConfigBlackboard.GetValue( "brdfIntegration", "Data/Shaders/BRDFIntegration" );
    config.m_renderConfig.m_shadowMapSkinned         = g_gameConfigBlackboard.GetValue( "shadowMapSkinned", "Data/Shaders/shadowMapSkinned" );
    config.m_renderConfig.m_VFXAdditive              = g_gameConfigBlackboard.GetValue( "VFXAdditive", "Data/Shaders/VFXAdditive" );

    config.m_vfxConfig.m_isEnabled = true;

    return config;
}

//-----------------------------------------------------------------------------------------------
void App::RenderLoadingScreen()
{
	AABB2 screenBounds = g_engine->m_window->GetClientBounds();
	Camera screenCamera; 
    screenCamera.SetOrthographicView( screenBounds.m_mins, screenBounds.m_maxs );

	std::vector< Vertex > verts;
	Texture* loadingTexture = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/LoadingScreen.png" );
	BitmapFont* font        = g_engine->m_render->m_loadedFontsByName [ "DefaultFont" ];

	g_engine->BeginFrame();

	g_engine->m_render->ClearScreen( Rgba8( 0, 0, 0 ) );
	g_engine->m_render->BeginCamera( screenCamera );

    AddVertsForAABB2D( verts, screenBounds, Rgba8::WHITE, AABB2::ZERO_TO_ONE );
	g_engine->m_render->BindTexture( loadingTexture );
	g_engine->m_render->DrawVertexArray( verts );
	g_engine->m_render->BindTexture( nullptr );

	verts.clear();

	AABB2 shadowBounds = screenBounds;
	shadowBounds.m_mins += Vec2( 2.f, -2.f );
	shadowBounds.m_maxs += Vec2( 2.f, -2.f );

	font->AddVertsForTextInBox2D( verts, "Loading...", shadowBounds, 50.f, Rgba8( 12, 22, 18, 220 ), 1.f, Vec2( 0.95f, 0.08f ), TextDrawMode::OVERRUN );
	g_engine->m_render->BindTexture( &font->GetTexture() );
	g_engine->m_render->DrawVertexArray( verts );

	verts.clear();

	font->AddVertsForTextInBox2D( verts, "Loading...", screenBounds, 50.f, Rgba8( 232, 214, 166, 255 ), 1.f, Vec2( 0.95f, 0.08f ), TextDrawMode::OVERRUN );

	g_engine->m_render->DrawVertexArray( verts );
	g_engine->m_render->BindTexture( nullptr );

	g_engine->EndFrame();
}

//-----------------------------------------------------------------------------------------------
bool App::Event_Quit( [[maybe_unused]] EventArgs& args )
{
    g_app->SetIsQuitting();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool App::Event_SetTimeScale( EventArgs& args )
{
    if ( !g_engine->m_devConsole || !g_engine->m_devConsole->IsOpen() )
    {
        return false;
    }

    float scale = static_cast< float >( args.GetValue( "Scale", -1.f ) );
    if ( !std::isfinite( scale ) || scale < 0.f )
    {
        g_engine->m_devConsole->AddLine( DevConsole::ERROR_COLOR, "[Error] Set the time scale by typing: TimeScale Scale=0.1" );
        return false;
    }

    if ( !g_app->m_game || !g_app->m_game->m_clock )
    {
        g_engine->m_devConsole->AddLine( DevConsole::ERROR_COLOR, "[Error] No active game session." );
        return false;
    }
    g_app->m_game->m_clock->SetTimeScale( scale );
    return true;
}
