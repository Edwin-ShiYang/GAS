#pragma once

#include <memory>

class DesignerParticleDocument;

enum class ParticleGraphModule
{
    System,
    Emitter,
    Spawn,
    Initialize,
    Update,
    Render,
    Parameters
};

struct ParticleGraphSelection
{
    int                 m_layerIndex = -1;
    ParticleGraphModule m_module     = ParticleGraphModule::System;
};

class DesignerParticleGraphPanel
{
public:
    DesignerParticleGraphPanel();
    ~DesignerParticleGraphPanel();

    DesignerParticleGraphPanel( DesignerParticleGraphPanel const& )            = delete;
    DesignerParticleGraphPanel& operator=( DesignerParticleGraphPanel const& ) = delete;

    bool Draw( DesignerParticleDocument const& document, bool allowSelection, ParticleGraphSelection& selection );

private:
    struct State;
    std::unique_ptr< State > m_state;
};
