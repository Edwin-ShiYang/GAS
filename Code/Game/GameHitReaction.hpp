#pragma once

#include <cstddef>
#include <string>

#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

class AbilitySystemComponent;
class AnimationGraphDefinition;
class Animator;
class Character;
class Game;
struct GameDamageResult;

enum class HitReactionInterruptPolicy { Never, Cancelable, Always };

struct HitReactionSettings
{
	bool m_enabled = true;
	bool m_reactToPeriodicDamage = false;
	HitReactionInterruptPolicy m_interruptPolicy = HitReactionInterruptPolicy::Never;
	float m_minIntervalSeconds = 0.25f;
	float m_recoverySeconds = 0.20f;
	std::string m_animationTrigger;
	std::string m_cueTag = "GameplayCue.VFX.HitImpact";
};

class GameHitReaction
{
public:
	explicit GameHitReaction( Character& owner );
	~GameHitReaction();
	GameHitReaction( GameHitReaction const& ) = delete;
	GameHitReaction& operator=( GameHitReaction const& ) = delete;
	GameHitReaction( GameHitReaction&& ) = delete;
	GameHitReaction& operator=( GameHitReaction&& ) = delete;

	void QueueDamage( GameDamageResult const& result );
	void Update();
	void StopForDeath();
	void Stop() noexcept;

private:
	bool ExecuteImpactCue( std::string const& cueTag, float damage, ActorHandle instigator, bool isCritical ) const;
	void PlayPendingLethalImpact( double now, int frame );
	void StartRecovery( bool canceledCast, double now, int frame );
	void UpdateRecovery( double now, int frame );
	void ReleaseTrigger() noexcept;
	void EndRecovery() noexcept;

	Character& m_owner;
	Game* const m_game;
	AbilitySystemComponent* const m_asc;
	ActorHandle m_targetHandle = ActorHandle::INVALID;
	ActorHandle m_pendingInstigator = ActorHandle::INVALID;
	float m_pendingDamage = 0.f;
	bool m_pendingCritical = false;
	bool m_pendingLethalImpact = false;
	bool m_pendingCanInterrupt = false;
	int m_lastFeedbackFrame = -1;
	double m_nextFeedbackTime = 0.0;

	GameplayTag m_ownedStun;
	double m_interruptEndTime = 0.0;
	double m_lastProgressTime = 0.0;
	float m_lastAnimationTime = -1.f;
	float m_animationDuration = 0.f;
	Animator* m_animator = nullptr;
	AnimationGraphDefinition const* m_graph = nullptr;
	int m_animationState = -1;
	int m_recoveryState = -1;
	int m_triggerFrame = -1;
	std::string m_ownedTrigger;
};
