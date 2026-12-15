#pragma once

#include <string>

class AbilityEditorDocument;
class AbilityPreviewSession;

class DesignerAbilityPreviewPanel
{
public:
	void Draw( AbilityEditorDocument const& document, AbilityPreviewSession& session, bool hasGame, bool hasInvalidEdits );
	void DetachSession();

private:
	std::string m_selectedAbility;
	std::string m_casterId;
	std::string m_targetId;
	std::string m_error;
	float       m_targetDistance = 1.25f;
};
