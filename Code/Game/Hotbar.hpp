#pragma once

#include "Game/UIWidget.hpp"

//-----------------------------------------------------------------------------------------------
class Hotbar : public UIWidget
{
public:
	Hotbar() = default;
	~Hotbar() override = default;

	void SetHealth( float health, float maxHealth );
	void Render() const override;

private:
	float m_health = 0.f;
	float m_maxHealth = 0.f;
	bool m_hasValidHealth = false;
};