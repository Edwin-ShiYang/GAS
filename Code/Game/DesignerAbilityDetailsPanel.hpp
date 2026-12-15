#pragma once

#include <initializer_list>
#include <memory>
#include <string>

class AbilityEditorDocument;

class DesignerAbilityDetailsPanel
{
public:
	DesignerAbilityDetailsPanel();
	~DesignerAbilityDetailsPanel();
	DesignerAbilityDetailsPanel( DesignerAbilityDetailsPanel const& ) = delete;
	DesignerAbilityDetailsPanel& operator=( DesignerAbilityDetailsPanel const& ) = delete;

	bool Draw( AbilityEditorDocument& document, std::string& error );
	bool FocusField( AbilityEditorDocument const& document, std::string const& fieldId );
	bool FocusInvalidEdit( AbilityEditorDocument const& document );
	bool HasField( AbilityEditorDocument const& document, std::initializer_list< char const* > elementPath, char const* attribute ) const;
	bool HasInvalidEdits() const;
	void Reset();

private:
	struct State;
	std::unique_ptr< State > m_state;
};
