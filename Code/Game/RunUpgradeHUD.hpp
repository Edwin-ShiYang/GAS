#pragma once

#include "Game/UIWidget.hpp"

class RunUpgradeSystem;

class RunUpgradeHUD final : public UIWidget
{
public:
	explicit RunUpgradeHUD( RunUpgradeSystem const& upgrades );

	void Render() const override;

private:
	RunUpgradeSystem const& m_upgrades;
};
