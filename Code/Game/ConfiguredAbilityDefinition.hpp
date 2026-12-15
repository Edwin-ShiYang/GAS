#pragma once

#include "Game/AbilityBehavior.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"

#include <string>
#include <vector>

class AbilityBehaviorDescriptor;

struct AbilityActionDefinition
{
	AbilityBehaviorDescriptor const* m_descriptor = nullptr;
	AbilityBehaviorDefinitionPtr m_definition;
	std::string m_sourceXml;

	bool IsEquivalent( AbilityActionDefinition const& other ) const;
	bool operator==( AbilityActionDefinition const& other ) const;
	bool operator!=( AbilityActionDefinition const& other ) const;
};

class ConfiguredAbilityDefinition : public GameplayAbilityDefinition
{
public:
	void LoadFromXmlElement( XmlElement const& element ) override;
	static bool ParseActions( XmlElement const& abilityElement, std::vector< AbilityActionDefinition >& actions, std::string& error );
	static bool ValidateActions( std::vector< AbilityActionDefinition > const& actions, std::string& error );
	static bool IsValidAnimationPlaybackRate( double rate ) noexcept;
	bool RequiresDyingSource() const noexcept;
	bool RequiresTarget() const noexcept;
	bool ReplacesMovementCommand() const noexcept;
	bool AllowsAutoCast() const noexcept;
	std::optional< float > GetStartFacingToleranceDegrees() const noexcept;

	float m_animationPlaybackRate     = 1.f;
	bool  m_useAttackSpeed            = false;
	bool  m_allowMovementWhileCasting = false;
	bool  m_allowAutoCast             = true;
	std::vector< AbilityActionDefinition > m_actions;
};
