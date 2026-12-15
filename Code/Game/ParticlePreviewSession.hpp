#pragma once

#include <cstddef>
#include <memory>
#include <string>

class ParticleEffectDefinition;
struct ID3D11ShaderResourceView;

struct ParticlePreviewInputs
{
    float m_areaRadius  = 2.5f;
    float m_actorRadius = 0.5f;
    float m_actorHeight = 1.f;
    float m_hitDamage   = 20.f;
    bool  m_critical    = false;
};

struct ParticlePreviewStatus
{
    bool        m_hasSnapshot    = false;
    bool        m_running        = false;
    float       m_elapsedSeconds = 0.f;
    int         m_particleCount  = 0;
    int         m_emitterCount   = 0;
    std::string m_assetName;
    std::string m_error;
};

class ParticlePreviewSession
{
public:
    ParticlePreviewSession();
    ~ParticlePreviewSession();
    ParticlePreviewSession( ParticlePreviewSession const& )            = delete;
    ParticlePreviewSession& operator=( ParticlePreviewSession const& ) = delete;

    void                         PrepareFrame( bool hasGame );
    void                         SetVisible( bool visible );
    bool                         IsVisible() const;
    void                         RequestPlay( ParticleEffectDefinition const& definition );
    void                         RequestPlay( ParticleEffectDefinition const& definition, ParticlePreviewInputs const& inputs );
    void                         RequestPlayLayer( ParticleEffectDefinition const& definition, std::size_t layerIndex );
    void                         RequestPlayLayer( ParticleEffectDefinition const& definition, std::size_t layerIndex, ParticlePreviewInputs const& inputs );
    void                         RequestStop();
    void                         Update( bool hasGame );
    void                         Render() const;
    void                         Stop();
    ParticlePreviewStatus const& GetStatus() const;
    ID3D11ShaderResourceView*    GetImage() const;
    float                        GetImageAspect() const;

private:
    struct State;
    std::unique_ptr< State > m_state;
};
