#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/UIWidget.hpp"
#include "Game/UpgradeCard.hpp"

//-----------------------------------------------------------------------------------------------
#include <string>
#include <vector>

//-----------------------------------------------------------------------------------------------
class UpgradeSelectionPanel : public UIWidget
{
public:
	UpgradeSelectionPanel() = default;
	virtual ~UpgradeSelectionPanel() = default;

	void Update( Vec2 const& cursorPosition );
	void Render() const override;

	void SetBounds( AABB2 const& bounds );
	void SetTitle( std::string const& title );
	void SetOptions( std::vector< UpgradeOption > const& options );
	void SetRerollState( int remaining, bool enabled, std::string const& reason );
	void ClearSelection();

	bool HasSelection() const;
	bool WasRerollRequested() const;
	UpgradeOption const* GetSelectedOption() const;

private:
	void UpdateCardBounds();

private:
	std::string                m_title;
	AABB2                      m_bounds;
	std::vector< UpgradeCard > m_cards;
	int                        m_selectedCardIndex = -1;
	AABB2                      m_rerollBounds;
	int                        m_rerollsRemaining = 0;
	bool                       m_rerollEnabled = false;
	bool                       m_rerollHovered = false;
	bool                       m_rerollRequested = false;
	std::string                m_rerollReason;
};