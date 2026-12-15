#pragma once

#include "Game/DesignerWorkspaceRegion.hpp"

#include <memory>
#include <string>

class ParticlePreviewSession;

class DesignerParticlePanel
{
public:
    DesignerParticlePanel();
    ~DesignerParticlePanel();
    DesignerParticlePanel( DesignerParticlePanel const& )            = delete;
    DesignerParticlePanel& operator=( DesignerParticlePanel const& ) = delete;

    bool        HasChanges() const;
    bool        RequestSelectAsset( std::string const& assetId );
    std::string GetSelectedAssetId() const;
    void        BeginFrame( bool hasSession, ParticlePreviewSession* preview );
    void        DrawRegion( DesignerWorkspaceRegion region );
    void        EndFrame();
    void        RefreshResources();
    void        DetachSession();
    bool        WantsDetailsFocus() const;
    int         GetIssueCount() const;
    int         GetChangeCount() const;
    std::string GetObjectName() const;

private:
    struct State;
    std::unique_ptr< State > m_state;
};
