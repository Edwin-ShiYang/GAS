#pragma once

#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
constexpr int PLAYER_ABILITY_SLOT_COUNT = 4;

//-----------------------------------------------------------------------------------------------
struct PlayerAbilityBinding
{
	unsigned char m_keyCode = 0;
	GameplayTag m_abilityTag;

	std::string m_displayName;
	std::string m_iconPath;

	bool  m_autoCastEnabled = true;
	float m_autoTargetRange = 10.f;
};