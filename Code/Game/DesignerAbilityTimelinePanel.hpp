#pragma once

#include <memory>
#include <vector>

class AbilityEditorDocument;
class Actor;
class DesignerConfiguredAbilityPanel;

class DesignerAbilityTimelinePanel
{
public:
	DesignerAbilityTimelinePanel();
	~DesignerAbilityTimelinePanel();

	void DetachSession();
	void Draw( AbilityEditorDocument const& document, std::vector< Actor* > const& actors,
			   Actor const* player, DesignerConfiguredAbilityPanel& details, bool hasInvalidEdits );

private:
	struct State;
	std::unique_ptr< State > m_state;
};
