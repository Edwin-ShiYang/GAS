#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/UIWidget.hpp"
#include "Game/PlayerAbilityBinding.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include <array>
#include <string>

//-----------------------------------------------------------------------------------------------
class AbilitySystemComponent;

//-----------------------------------------------------------------------------------------------
class AbilitySlot : public UIWidget
{
public:
	explicit AbilitySlot( int slotIndex );
	~AbilitySlot() override = default;

	void UpdateBinding( std::array< PlayerAbilityBinding, PLAYER_ABILITY_SLOT_COUNT > const& bindings );
	void UpdateFromAbilitySystem( AbilitySystemComponent const* asc );

	void Render() const override;

private:
	int         m_slotIndex = 0;

	unsigned char m_keyCode = 0;
	GameplayTag m_abilityTag;
	std::string m_keyLabel = "--";
	std::string m_displayName;
	std::string m_iconPath;

	bool        m_isUnlocked = false;
	bool        m_isOnCooldown = false;
	bool        m_hasCooldownTime = false;
	float       m_cooldownRemainingSeconds = 0.f;
};
