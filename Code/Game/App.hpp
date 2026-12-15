#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/GameResources.hpp"
#include "Game/AbilityAssetLibrary.hpp"
#include "Engine/Core/EventSystem.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Math/RandomNumberGenerator.hpp"

#include <memory>

//-----------------------------------------------------------------------------------------------
class Game;
class GameEditor;
class Camera;
class App;
class NamedStrings;
enum class GameSessionAction;

extern App*                  g_app;
extern RandomNumberGenerator g_rng;

//-----------------------------------------------------------------------------------------------
class App
{
public:
    App();
    ~App();

    void        Startup();
    void        Shutdown();

    void        RunMainLoop();
    void        RunFrame();
    void        ResetGame();

    void        Update();
    void        UpdateFromKeyboard();

    void        Render() const;

    void        SetIsQuitting();
    bool        IsQuitting() const;

    static bool Event_Quit( EventArgs& args );
    static bool Event_SetTimeScale( EventArgs& args );

private:
	void         StartSession();
	void         StopSession();
	void         ApplySessionAction( GameSessionAction action );
    void         LoadGameConfig( char const* path );
    void         LoadFonts();
    void         RenderLoadingScreen();
    EngineConfig CreateEngineConfig();
    AbilityAssetLibrary           m_abilityAssets;
    GameResources                 m_gameResources;
    std::unique_ptr< GameEditor > m_editor;
    bool                          m_isSlowMotionHeld = false;

public:
    bool         m_isDebugMode = false;
    bool         m_isQuitting  = false;
    Game*        m_game = nullptr;
    XmlDocument  m_gameConfigDoc;
};
