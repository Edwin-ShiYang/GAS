#pragma once

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/Math/Vec3.hpp"

class ParticleEmitter;

class GameplayCue_WindProjectile : public GameplayCueNotify_Actor
{
public:
	GameplayCue_WindProjectile() = default;
	~GameplayCue_WindProjectile() override = default;

	void Update() override;
	void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
	void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
	void StartWindProjectile( Actor* targetActor );
	void StopWindProjectile();

private:
	Actor* m_projectile = nullptr;

	ParticleEmitter* m_shellEmitter = nullptr;
	ParticleEmitter* m_fragmentEmitter = nullptr;
	ParticleEmitter* m_trailEmitter = nullptr;

	Vec3 m_previousPosition = Vec3::ZERO;
	bool m_isActive = false;
};