#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/Rgba8.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
enum class UpgradeType
{
	Ability,
	Attribute,
	OnHitEffect,
	Survival,
	NewAbility,
	OnKillEffect,
	SelfEffect
};

//-----------------------------------------------------------------------------------------------
struct UpgradeOption
{
	GameplayTag m_tag;
	UpgradeType m_type = UpgradeType::Ability;

	std::string m_title;
	std::string m_description;
	std::string m_iconPath;

	Rgba8       m_accentColor = Rgba8::WHITE;
	bool        m_useAdditiveIcon = false;
	std::string m_upgradeId;
};
