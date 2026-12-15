#pragma once

class AbilityAssetLibrary;

//-----------------------------------------------------------------------------------------------
class GameResources
{
public:
    GameResources()                                  = default;
    ~GameResources();

    GameResources( GameResources const& )            = delete;
    GameResources( GameResources&& )                 = delete;
    GameResources& operator=( GameResources const& ) = delete;
    GameResources& operator=( GameResources&& )      = delete;

    void Startup( AbilityAssetLibrary const& assets );
    void Shutdown();

private:
    bool m_isStarted = false;
};
