#pragma once

#include "Game/DesignerAnimationGraphPanel.hpp"
#include "Game/DesignerCharacterDocument.hpp"
#include "Game/DesignerWorkspaceRegion.hpp"

#include <string>

class CharacterPreviewSession;

class DesignerCharacterPanel
{
public:
    explicit DesignerCharacterPanel( std::string const& characterDirectory = "", std::string const& ascDirectory = "" );

    void        BeginFrame( bool hasSession = false, CharacterPreviewSession* preview = nullptr );
    void        DrawRegion( DesignerWorkspaceRegion region );
    void        EndFrame();
    void        DetachSession();
    void        RefreshResources();
    bool        HasChanges() const;
    bool        RequestSelectAsset( std::string const& assetId );
    std::string GetSelectedAssetId() const;
    bool        WantsDetailsFocus() const;
    int         GetChangeCount() const;
    int         GetIssueCount() const;
    std::string GetObjectName() const;

private:
    enum class Action { None, Save, Discard, Select, Reload };

    int         FindAssetIndexById( std::string const& assetId ) const;
    bool        Load();
    bool        Save();
    void        Discard();
    void        CompletePendingAction();
    void        ProcessAction();
    void        DrawConfirmation();
    void        DrawActions();
    void        DrawObjectPicker();
    void        DrawStructure();
    void        DrawComposition();
    void        DrawAnimationGraph();
    void        DrawPreview();
    void        DrawDetails();
    void        DrawASC();
    void        DrawReferences();
    void        DrawProfile();
    void        DrawBindingTable();
    void        DrawChanges();
    void        DrawIssues();
    void        DrawRuntime();
    void        DrawXml();
    void        DrawStatus();
    std::string GetProfileLabel( std::string const& assetId ) const;
    std::string GetLoadedLabel() const;

    DesignerCharacterDocument   m_document;
    DesignerAnimationGraphPanel m_animationGraph;

    CharacterPreviewSession*  m_preview               = nullptr;
    std::string               m_error;
    std::string               m_status;
    std::string               m_pendingCharacterAssetId;
    std::string               m_requestedAssetId;
    Action                    m_requestedAction       = Action::None;
    Action                    m_pendingAction         = Action::None;
    int                       m_requestedSelection    = -1;
    int                       m_branch                = 3;
    unsigned int              m_selectionGeneration   = 0;
    bool                      m_loadAttempted         = false;
    bool                      m_confirmRequested      = false;
    bool                      m_detailsFocusRequested = false;
    bool                      m_hasSession            = false;
};
