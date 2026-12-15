#pragma once

#include <memory>
#include <string>

class AbilityEditorDocument;

struct AbilityGraphSelection
{
	int         m_actionIndex = -1;
	std::string m_fieldId;
};

class DesignerAbilityGraphPanel
{
public:
	DesignerAbilityGraphPanel();
	~DesignerAbilityGraphPanel();
	DesignerAbilityGraphPanel( DesignerAbilityGraphPanel const& ) = delete;
	DesignerAbilityGraphPanel& operator=( DesignerAbilityGraphPanel const& ) = delete;

	void Reset();
	bool Draw( AbilityEditorDocument const& document, bool allowSelection, AbilityGraphSelection& selection );

private:
	struct State;
	std::unique_ptr< State > m_state;
};
