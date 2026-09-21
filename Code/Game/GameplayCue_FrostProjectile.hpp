#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"

//-----------------------------------------------------------------------------------------------
class ParticleEmitter;

//-----------------------------------------------------------------------------------------------
class GameplayCue_FrostProjectile : public GameplayCueNotify_Actor
{
public:
	GameplayCue_FrostProjectile() = default;
	~GameplayCue_FrostProjectile() override = default;

	void Update() override;
	void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
	void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
	void StartFrostProjectile( Actor* targetActor );
	void StopFrostProjectile();

private:
	Actor* m_projectile = nullptr;
	ParticleEmitter* m_coreEmitter = nullptr;
	ParticleEmitter* m_auraEmitter = nullptr;
	ParticleEmitter* m_shardEmitter = nullptr;
	ParticleEmitter* m_mistEmitter = nullptr;
	bool             m_isActive = false;
};