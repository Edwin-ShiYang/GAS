#pragma once

#include "Game/AbilityBehavior.hpp"
#include "Game/BreathState.hpp"

#include "Engine/AbilitySystem/GameplayAbility.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class Character;
class ConfiguredAbilityDefinition;
enum class GameplayTaskEndReason;

enum class AbilityParameterUpgradeOperation
{
	Add,
	Multiply
};

struct AbilityParameterUpgrade
{
	std::size_t m_actionIndex = 0;
	std::string m_behaviorType;
	std::string m_fieldId;
	AbilityParameterUpgradeOperation m_operation = AbilityParameterUpgradeOperation::Add;
	double m_magnitude = 0.0;
};

class GameplayAbility_Configured : public GameplayAbility, public BreathStateProvider
{
public:
	GameplayAbility_Configured();
	~GameplayAbility_Configured() override;
	GameplayAbility_Configured( GameplayAbility_Configured const& ) = delete;
	GameplayAbility_Configured& operator=( GameplayAbility_Configured const& ) = delete;

	bool CanActivateAbility() const;
	bool CanApplyParameterUpgrade( AbilityParameterUpgrade const& upgrade, std::string& error ) const;
	bool ApplyParameterUpgrade( AbilityParameterUpgrade const& upgrade, std::string& error );
	bool ActivateAbility() override;
	void UpdateAbility() override;
	bool CanCancelRecovery() const;
	bool TryFinishRecovery();
	bool AllowsMovementWhileCasting() const;
	void EndAbility() override;
	void CancelAbility() override;
	void DebugRender() const override;
	void CollectWarnings( std::vector< AbilityWarning >& warnings ) const;
	std::function< void() > MakeAfterMovementUpdate() const;

	void SetTargetActor( ActorHandle const& target );
	std::string const& GetLastError() const;
	float GetLastActivationPlaybackRate() const noexcept;
	BreathState const& GetBreathState() const override;

private:
	struct CallbackGate;
	struct CastState;
	using Cast = std::shared_ptr< CastState >;

	bool PrepareParameterUpgrade( AbilityParameterUpgrade const& upgrade, std::vector< std::string >& shape, std::string& error ) const;
	bool BuildUpgradedSnapshot( ConfiguredAbilityDefinition& snapshot, Character const& source, AbilityParameterUpgrade const* pending, std::vector< std::string >& shape, std::string& error ) const;
	bool HasRetiringCast() const;
	bool IsCurrentCast( Cast const& cast ) const;
	Character* GetLiveSource( Cast const& cast ) const;
	bool CheckCast( Cast const& cast, std::string& error, bool layerCompleted = false );
	AbilityBehaviorContext MakeContext( Cast const& cast ) const;
	bool SendSignal( Cast const& cast, AbilityBehaviorSignal const& signal, std::size_t row );
	bool Broadcast( Cast const& cast, AbilityBehaviorSignal const& signal );
	bool AdvanceActions( Cast const& cast, double animationSeconds );
	void DispatchThrough( Cast const& cast, double seconds );
	bool FinishIfReady( Cast const& cast );
	void UpdateAfterMovement( Cast const& cast );
	void AnimationFinished( Cast const& cast, GameplayTaskEndReason reason );
	void CleanupCast( AbilityBehaviorStopReason reason, bool stopAnimation );
	void FailCast( Cast const& cast, std::string const& error );

private:
	std::vector< AbilityParameterUpgrade > m_parameterUpgrades;
	std::vector< std::string > m_parameterShape;
	Cast m_cast;
	std::vector< std::weak_ptr< CastState > > m_retiringCasts;
	std::shared_ptr< CallbackGate > m_callbackGate;
	ActorHandle m_nextTarget = ActorHandle::INVALID;
	std::string m_lastError;
	float m_lastActivationPlaybackRate = 1.f;
	std::uint64_t m_generation = 0;
	bool m_activationInProgress = false;
	bool m_destroying = false;
};
