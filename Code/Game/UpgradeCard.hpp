#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/UIWidget.hpp"
#include "Game/UpgradeOption.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Math/AABB2.hpp"

//-----------------------------------------------------------------------------------------------
class UpgradeCard : public UIWidget
{
public:
	explicit UpgradeCard( UpgradeOption const& option );

	void Update( Vec2 const& cursorPosition );
	void Render() const override;

	void SetBounds( AABB2 const& bounds );

	bool IsHovered() const;
	bool WasClicked() const;

	UpgradeOption const& GetOption() const;

private:
	UpgradeOption m_option;
	AABB2         m_bounds;

	bool m_isHovered = false;
	bool m_wasClicked = false;
};