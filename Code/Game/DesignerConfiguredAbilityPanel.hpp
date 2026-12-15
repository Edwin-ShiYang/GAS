#pragma once

#include <map>
#include <string>
#include <vector>

class AbilityEditorDocument;
struct AbilityTuningStatus;

class DesignerConfiguredAbilityPanel
{
public:
	bool RequestCreate( AbilityEditorDocument const& document );
	bool DrawCreateDialog( AbilityEditorDocument& document, std::string& error, std::string& status );
	void DrawAssetName( AbilityEditorDocument& document );
	void Reset();
	void RefreshResources( AbilityEditorDocument const& document );
	void DrawComposition( AbilityEditorDocument& document );
	void DrawChanges( AbilityEditorDocument& document, AbilityTuningStatus const& status );
	int GetChangeCount( AbilityEditorDocument const& document, AbilityTuningStatus const& status ) const;
	bool FocusField( AbilityEditorDocument const& document, int actionIndex, std::vector< std::string > const& path, std::string const& fieldId );
	bool FocusBehaviorField( AbilityEditorDocument const& document, int actionIndex, std::string const& fieldId );
	bool FocusInvalidEdit( AbilityEditorDocument const& document );
	bool HasInvalidEdits() const;
	bool WantsDetailsFocus() const;
	void DrawStructure( AbilityEditorDocument& document );
	void DrawSelection( AbilityEditorDocument& document, bool showAnimation = true );
	bool IsAbilitySettingsSelected() const;
	bool FocusIssue( AbilityEditorDocument const& document, std::string const& message );

private:
	void Synchronize( AbilityEditorDocument const& document );
	void LoadChoices( AbilityEditorDocument const& document );

	AbilityEditorDocument const* m_document = nullptr;
	int m_documentSelection = -2;
	std::string m_documentType;
	bool m_choicesLoaded = false;
	bool m_openRequested = false;
	std::string m_newDisplayName;
	char m_abilityTag [ 256 ] = {};
	char m_cooldownTag [ 256 ] = {};
	std::string m_animationTrigger;
	std::string m_creationError;
	std::string m_formError;
	std::string m_skillTag;
	int m_actionIndex = -1;
	std::vector< std::string > m_path;
	std::string m_editBuffer;
	std::string m_focusField;
	std::map< std::string, std::string > m_scalarBuffers;
	std::map< std::string, std::string > m_scalarAccepted;
	std::map< std::string, std::string > m_scalarErrors;
	bool m_revealSelection = false;
	bool m_detailsFocusRequested = false;
	std::vector< std::string > m_animations;
	std::vector< std::string > m_events;
	std::vector< std::string > m_projectiles;
	std::vector< std::string > m_actorCues;
	std::vector< std::string > m_gameplayCues;
	std::vector< std::string > m_indicators;
};
