#pragma once

#include "Game/ConfiguredAbilityDefinition.hpp"

#include <map>
#include <string>
#include <vector>

class Actor;

struct AbilityTuningValues
{
	std::string m_tag;
	std::string m_type;
	float m_cooldownDuration = 0.f;
	bool m_canBeCanceled = false;
	std::vector<GameplayTag> m_cancelAbilitiesWithTags;

	// Rows share immutable behavior data; loaded ability identity and activation tags stay fixed.
	std::string m_animationTrigger;
	std::vector<AbilityActionDefinition> m_actions;
	bool                                 m_allowMovementWhileCasting = false;

	bool operator==( AbilityTuningValues const& other ) const;
};

struct AbilityTuningStatus
{
	bool m_found = false;
	bool m_matchesRuntime = false;
	bool m_hasPending = false;
	bool m_pendingMatchesDraft = false;
	bool m_requiresHolderValidation = false;
	int m_grantedInstances = 0;
	int m_activeInstances = 0;
	AbilityTuningValues m_liveValues;
	std::string m_effectId;
	std::string m_error;
};

struct DamageTuningStatus
{
	bool m_found = false;
	bool m_editable = false;
	float m_liveDamage = 0.f;
	std::string m_error;
};

class AbilityTuningSession
{
public:
	bool RequestApply( AbilityTuningValues const& values, std::vector<Actor*> const& actors, std::string& error );
	void Update( std::vector<Actor*> const& actors );
	AbilityTuningStatus Inspect( AbilityTuningValues const& values, std::vector<Actor*> const& actors ) const;
	DamageTuningStatus InspectDamage( std::string const& effectId ) const;
	bool ApplyDamage( std::string const& effectId, float damage, std::string& error );
	void CancelPending( std::string const& tag );
	void CancelAllPending();

	size_t GetPendingCount() const;

private:
	std::map<std::string, AbilityTuningValues> m_pending;
	std::map<std::string, std::string> m_errors;
};
