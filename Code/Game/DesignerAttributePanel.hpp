#pragma once

#include "Game/DesignerAttributeDocument.hpp"
#include "Game/DesignerWorkspaceRegion.hpp"

#include <string>
#include <vector>

class DesignerAttributePanel
{
public:
    explicit DesignerAttributePanel( std::string const& characterDirectory = "", std::string const& attributeDirectory = "" );

    void        BeginFrame();
    void        DrawRegion( DesignerWorkspaceRegion region );
    void        EndFrame();
    void        DetachSession();
    void        RefreshResources();
    bool        HasChanges() const;
    bool        RequestSelectASC( std::string const& expectedAssetId, std::string const& definitionName );
    std::string GetSelectedAssetId() const;
    bool        WantsDetailsFocus() const;
    int         GetChangeCount() const;
    int         GetIssueCount() const;
    std::string GetObjectName() const;

private:
    enum class Action { None, Save, Discard, Select, Reload };

    struct NumberEdit
    {
        char         m_buffer[128] = {};
        std::string  m_error;
        unsigned int m_generation = 0;
    };

    int         FindASCSelection( std::string const& expectedAssetId, std::string const& definitionName, std::string& error ) const;
    bool        Load();
    bool        Save();
    bool        HasInvalidInput() const;
    void        Discard();
    void        SynchronizeInputs();
    void        SynchronizeInput( int index );
    void        EditValue( int index );
    void        CompletePendingAction( bool discard );
    void        ProcessAction();
    void        DrawConfirmation();
    void        DrawActions();
    void        DrawObjectPicker();
    void        DrawStructure();
    void        DrawComposition();
    void        DrawDetails();
    void        DrawChanges();
    void        DrawIssues();
    void        DrawRuntime();
    void        DrawXml();
    void        DrawStatus();
    void        DrawValueTable( bool changesOnly );

    DesignerAttributeDocument m_document;
    std::vector< NumberEdit > m_numberEdits;
    std::string               m_error;
    std::string               m_status;
    std::string               m_pendingCharacterId;
    std::string               m_requestedAssetId;
    std::string               m_requestedDefinitionName;
    std::string               m_pendingExpectedAssetId;
    Action                    m_requestedAction       = Action::None;
    Action                    m_pendingAction         = Action::None;
    int                       m_requestedSelection    = -1;
    int                       m_pendingSelection      = -1;
    int                       m_selectedValue         = -1;
    unsigned int              m_inputGeneration       = 0;
    bool                      m_loadAttempted         = false;
    bool                      m_confirmRequested      = false;
    bool                      m_detailsFocusRequested = false;
};
