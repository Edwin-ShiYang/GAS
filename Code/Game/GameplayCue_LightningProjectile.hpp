#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/Math/Vec3.hpp"

//-----------------------------------------------------------------------------------------------
class ParticleEmitter;

//-----------------------------------------------------------------------------------------------
class GameplayCue_LightningProjectile : public GameplayCueNotify_Actor
{
public:
	GameplayCue_LightningProjectile() = default;
	~GameplayCue_LightningProjectile() override = default;

	void Update() override;
	void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
	void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
	void StartLightningProjectile( Actor* targetActor );
	void StopLightningProjectile();

private:
	Actor* m_projectile = nullptr;

	ParticleEmitter* m_haloEmitter = nullptr;
	ParticleEmitter* m_coreEmitter = nullptr;
	ParticleEmitter* m_flashEmitter = nullptr;
	ParticleEmitter* m_sparkEmitter = nullptr;

	Vec3 m_previousPosition = Vec3::ZERO;
	bool m_isActive = false;
};