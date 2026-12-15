#pragma once

#include "Game/DesignerEnemyLoadoutDocument.hpp"
#include "Game/DesignerWorkspaceRegion.hpp"

#include <array>
#include <string>
#include <vector>

class DesignerEnemyLoadoutPanel
{
public:
	explicit DesignerEnemyLoadoutPanel( AbilityAssetLibrary const& assets );

	void         DetachSession();
	void         RefreshResources();
	void         BeginFrame( bool hasSession );
	void         DrawRegion( DesignerWorkspaceRegion region );
	void         EndFrame();
	bool         WantsDetailsFocus() const;
	int          GetIssueCount() const;
	int          GetChangeCount() const;
	std::string  GetObjectName() const;
	void         Draw( bool hasSession );
	bool         HasChanges() const;

private:
	enum class Action
	{
		None,
		Apply,
		Save,
		Discard,
		Check,
		Select,
		Reload
	};

	void         Load();
	void         CheckCompatibility();
	void         CheckEdits();
	bool         HasRejectedAIInput() const;
	void         SynchronizeAIInputs();
	void         SynchronizeAIInput( int field );
	bool         Save();
	void         Discard();
	void         SelectEnemy( int index );
	void         CompletePendingAction( bool discard );
	void         ProcessAction();
	void         DrawActions();
	void         DrawObjectPicker();
	void         DrawStructure();
	void         DrawComposition();
	void         DrawDetails();
	void         DrawPrimaryAbility();
	void         DrawAISettings();
	void         DrawAIField( int field );
	void         DrawChanges();
	void         DrawIssues();
	void         DrawRuntime();
	void         DrawXml();
	void         DrawStatus();
	void         DrawConfirmation();
	void         RefreshCounts();

private:
	struct AINumberEdit
	{
		char         m_buffer [ 64 ] = {};
		std::string  m_error;
		unsigned int m_generation = 0;
	};

	DesignerEnemyLoadoutDocument               m_document;
	std::array< AINumberEdit, 6 >              m_aiNumberEdits {};
	int                                        m_focusAIField = -1;
	bool                                       m_canSave = false;
	std::string                                m_editValidationError;
	bool                                       m_hasSession    = false;
	bool                                       m_loadAttempted = false;
	bool                                       m_compatible = false;
	bool                                       m_confirmRequested = false;
	bool                                       m_focusPrimary = false;
	bool                                       m_detailsFocusRequested = false;
	char                                       m_filter [ 128 ] = {};
	std::vector< DesignerEnemyAbilityChoice >  m_abilityChoices;
	std::string                                m_validationError;
	std::string                                m_error;
	std::string                                m_status;
	Action                                     m_requestedAction = Action::None;
	Action                                     m_pendingAction = Action::None;
	int                                        m_requestedSelection = -1;
	int                                        m_pendingSelection = -1;
	int                                        m_branch = 0;
	int                                        m_issueCount = 0;
	int                                        m_changeCount = 0;
};
