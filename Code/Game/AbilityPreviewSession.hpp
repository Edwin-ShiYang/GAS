#pragma once

#include <memory>
#include <string>
#include <vector>

class Actor;
class Character;
class GameEditor;
struct ID3D11ShaderResourceView;

struct AbilityPreviewStatus
{
    bool        m_hasWorld        = false;
    bool        m_casting         = false;
    bool        m_targetAlive     = false;
    float       m_targetHealth    = 0.f;
    float       m_targetMaxHealth = 0.f;
    std::string m_abilityTag;
    std::string m_error;
};

class AbilityPreviewSession
{
public:
    explicit AbilityPreviewSession( GameEditor& editor );
    ~AbilityPreviewSession();
    AbilityPreviewSession( AbilityPreviewSession const& )            = delete;
    AbilityPreviewSession& operator=( AbilityPreviewSession const& ) = delete;

    void                         PrepareFrame( bool hasGame );
    void                         SetVisible( bool visible );
    void                         RequestPlay( std::string const& xml, std::string const& casterId, std::string const& targetId, float targetDistance );
    void                         RequestResetTargets();
    void                         RequestStop();
    void                         Update( bool hasGame );
    void                         Render() const;
    void                         Stop();
    AbilityPreviewStatus const&  GetStatus() const;
    ID3D11ShaderResourceView*    GetImage() const;
    float                        GetImageAspect() const;
    Character const*             GetCaster() const;
    std::vector< Actor* > const& GetActors() const;

private:
    struct State;
    std::unique_ptr< State > m_state;
};
