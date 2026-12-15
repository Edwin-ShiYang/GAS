#pragma once

#include <memory>
#include <string>
#include <vector>

struct ID3D11ShaderResourceView;

struct CharacterPreviewRequest
{
    std::string m_assetId;
    std::string m_characterId;
    std::string m_skeletalMesh;
    std::string m_animationSet;
    std::string m_animationGraph;
};

struct CharacterPreviewStatus
{
    bool        m_hasModel        = false;
    bool        m_playing         = false;
    float       m_elapsedSeconds  = 0.f;
    float       m_durationSeconds = 0.f;
    std::string m_assetId;
    std::string m_characterId;
    std::string m_sequenceId;
    std::string m_error;
};

class CharacterPreviewSession
{
public:
    CharacterPreviewSession();
    ~CharacterPreviewSession();
    CharacterPreviewSession( CharacterPreviewSession const& )            = delete;
    CharacterPreviewSession& operator=( CharacterPreviewSession const& ) = delete;

    void                             PrepareFrame( bool hasGame );
    void                             SetVisible( bool visible );
    bool                             IsVisible() const;
    void                             RequestShow( CharacterPreviewRequest const& request );
    void                             RequestAnimation( std::string const& sequenceId );
    void                             RequestPlay();
    void                             RequestPause();
    void                             RequestReplay();
    void                             Orbit( float yawDelta, float pitchDelta );
    void                             Zoom( float wheelDelta );
    void                             ResetCamera();
    void                             Update( bool hasGame );
    void                             Render() const;
    void                             Stop();
    CharacterPreviewStatus const&    GetStatus() const;
    std::vector< std::string > const& GetAnimations() const;
    ID3D11ShaderResourceView*         GetImage() const;
    float                            GetImageAspect() const;

private:
    struct State;
    std::unique_ptr< State > m_state;
};
