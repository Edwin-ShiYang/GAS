#pragma once

#include "Game/GameCommon.hpp"
#include "Game/ProjectileSpawnPoint.hpp"

#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/Math/Vec2.hpp"

#include <memory>
#include <cstdint>
#include <string>
#include <vector>

class AbilitySystemComponent;
class AttributeSet;
class Animator;
class Camera;
class CharacterDefinition;
class Controller;
class Equipment;
class Game;
class GameHitReaction;
class GameplayAbility_Configured;
class MovementComponent;
class SkeletalMeshDefinition;
struct AnimStateBlendLifetime;
struct Rgba8;

class Character : public Actor
{
public:
	Character( Game* game, CharacterDefinition const& definition );
	~Character() override;

	Character( Character const& ) = delete;
	Character& operator=( Character const& ) = delete;

	void Update() override;
	void Render() const override;
	void RenderShadow() const;
	void RenderEliteGlow() const;
	void RenderHoverGlow() const;
	void RenderEliteOverlay( Camera const& worldCamera, Camera const& screenCamera ) const;
	void RenderHealthBar( Camera const& worldCamera, Camera const& screenCamera, bool hovered ) const;

	Mat44 GetModelToWorldTransform() const override;

	void PossessedBy( Controller* controller );
	Vec2 GetPositionXY();
	void SetPositionXY( Vec2 positionXY );
	bool IsDead() const;
	bool HasStartedDeath() const;
	bool AllowsMovementWhileCasting() const;
	bool TryApplyKnockback( Vec3 const& direction, float distance, float durationSeconds, bool interruptAbilities );
	bool IsKnockedBack() const noexcept;
	std::string const& GetPrimaryAbility() const;

	AbilitySystemComponent* GetAbilitySystemComponent() const;
	AttributeSet* GetAttributeSet() const;
	bool                    ApplyWeaponEnchant( GameplayTag const& elementTag );

public:
	Game* m_game = nullptr;
	AbilitySystemComponent* m_asc = nullptr;
	CharacterDefinition const& m_definition;
	ActorHandle m_summonerHandle = ActorHandle::INVALID;
	SkeletalMeshDefinition const* m_skeletalMeshDef = nullptr;

	Mat44                         m_toEngineMatrix;
	Controller* m_controller = nullptr;
	std::vector< Equipment* >     m_equipments;
	ProjectileSpawnPoint          m_projectileSpawnPoint;

private:
	GameplayAbility_Configured* GetMovementCast() const;
	void                        UpdateLocomotionBlend();
	void                        ReleaseLocomotionBlend();
	void                        UpdateLocomotionPlaybackRate();
	void                        ReleaseLocomotionPlaybackRate();
	static bool IsRepresentableKnockbackPosition( double x, double y ) noexcept;
	bool CanReceiveKnockback() const;
	void UpdateKnockback( Vec2 const& positionBeforeUpdate, MovementComponent* movement );
	void StopKnockback();
	void UpdateDeathState();
	float GetEliteHealth() const;
	void RenderRimGlow( Rgba8 const& color, float width, float intensity ) const;
	std::string m_primaryAbility;
	double m_healthBarVisibleUntil;
	bool m_deathStarted = false;
	std::unique_ptr< GameHitReaction > m_hitReaction;
	Vec3 m_knockbackInitialVelocity = Vec3::ZERO;
	double m_knockbackDisplacementX = 0.0;
	double m_knockbackDisplacementY = 0.0;
	double m_knockbackRoundingResidualX = 0.0;
	double m_knockbackRoundingResidualY = 0.0;
	double m_knockbackDurationSeconds = 0.0;
	double m_knockbackRemainingSeconds = 0.0;
	GameplayTag m_knockbackTag;
	std::weak_ptr< AnimStateBlendLifetime const > m_directionalBlendLifetime;
	std::uint64_t                                 m_directionalBlendHandle = 0;
	std::vector< float >                          m_directionalWeights;
	Animator*                                     m_locomotionAnimator = nullptr;
	std::uint64_t                                 m_locomotionPlaybackRateHandle = 0;
};
