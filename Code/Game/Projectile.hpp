#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/GameHitResponse.hpp"
#include "Game/ProjectileDefinition.hpp"
#include "Game/ImpactBehavior.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Core/Timer.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

//-----------------------------------------------------------------------------------------------
class AbilitySystemComponent;
class Character;
class Game;
class GameplayEffectDefinition;
class MovementComponent;
class SpriteSheet;
class SpriteAnimDefinition;
class StaticMeshDefinition;

//-----------------------------------------------------------------------------------------------
enum class ProjectileFlightMode
{
	Straight,
	ReturnToSource
};

struct ProjectileFlightSettings
{
	static constexpr int MAX_PIERCE_COUNT = 32;

	ProjectileFlightMode m_mode = ProjectileFlightMode::Straight;
	float m_outboundDistance = 6.f;
	float m_outboundSpeed = 10.f;
	float m_returnSpeed = 14.f;
	float m_collisionRadius = .35f;
	float m_maxFlightSeconds = 3.f;
	int m_pierceCount = 0;
};

struct ProjectileHitPayload
{
	std::vector< GameplayEffectDefinition const* > m_onHitEffects;
	std::vector< ImpactActionDefinition > m_onImpactBehaviors;
	KnockbackSettings m_knockback;
};

class ProjectileVolleyState
{
public:
	ProjectileVolleyState( int maxDirectHitsPerTarget, int maxImpactsPerVolley );

	bool TryClaimDirectHit( ActorHandle const& target );
	bool TryClaimImpact();

private:
	int const m_maxDirectHitsPerTarget;
	int const m_maxImpactsPerVolley;
	std::unordered_map< unsigned int, int > m_directHits;
	int m_impactCount = 0;
};

struct ProjectileLaunchTransform
{
	Vec3 m_position;
	Vec3 m_direction;
};

struct ProjectileLaunchParameters
{
	ProjectileFlightSettings m_flight;
	ProjectileHitPayload m_outboundHit;
	ProjectileHitPayload m_returnHit;
	GameplayTag m_cueTag;
	Actor* m_instigator = nullptr;
	std::optional< ProjectileLaunchTransform > m_transform;
	std::shared_ptr< ProjectileVolleyState > m_volley;
};

class Projectile : public Actor
{
public:
	Projectile( ProjectileDefinition const& projectileDef, Game* game );
	~Projectile() override;

	static bool Launch( Character& source, ProjectileDefinition const& definition, ProjectileLaunchParameters const& parameters, std::string& error );

	void Update() override;
	void Render() const override;
	Mat44 GetModelToWorldTransform() const override;

public:
	MovementComponent* m_movementComponent = nullptr;
	SpriteSheet* m_spriteSheet = nullptr;
	SpriteAnimDefinition* m_spriteAnimDefinition = nullptr;
	Game* m_game = nullptr;

	StaticMeshDefinition const* m_staticMeshDef = nullptr;
	ProjectileDefinition const& m_projectileDef;
	Mat44 m_toEngineMatrix;

	Timer m_deathTimer;
	GameplayTag m_gameplayCueTag;

	ActorHandle m_sourceActorHandle = ActorHandle::INVALID;

private:
	void UpdateFlight();
	Character* ResolveSource() const;
	ActorHandle FindFirstHitTarget( Character const& source ) const;
	void AdvancePiercingFlight( Vec3 const& end, Vec3 const& direction );
	void AdvanceReturnFlight( float deltaSeconds );
	bool SweepSegment( Vec3 const& end, Vec3 const& direction, ProjectileHitPayload const& payload, std::vector< ActorHandle >& hitTargets );
	void StopProjectile();
	void HandleHit( ActorHandle const& targetHandle, ProjectileHitPayload const& payload, Vec3 const& direction, bool triggerImpact, bool stopOnHit );

	ProjectileFlightSettings m_flight;
	ProjectileHitPayload m_outboundHit;
	ProjectileHitPayload m_returnHit;
	std::shared_ptr< ProjectileVolleyState > m_volley;
	AbilitySystemComponent const* m_sourceASC = nullptr;
	Vec3 m_outboundDirection = Vec3::ZERO;
	float m_outboundRemaining = 0.f;
	double m_flightSecondsRemaining = 0.0;
	bool m_isUpdating = false;
	std::vector< ActorHandle > m_outboundTargets;
	std::vector< ActorHandle > m_returnTargets;
};
