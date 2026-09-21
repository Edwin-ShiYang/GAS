#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"

//-----------------------------------------------------------------------------------------------
class ParticleEmitter;

//-----------------------------------------------------------------------------------------------
class GameplayCue_PoisonProjectile : public GameplayCueNotify_Actor
{
public:
	GameplayCue_PoisonProjectile() = default;
	~GameplayCue_PoisonProjectile() override = default;

	void Update() override;
	void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
	void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

private:
	void StartPoisonProjectile( Actor* targetActor );
	void StopPoisonProjectile();

private:
	Actor* m_projectile = nullptr;
	ParticleEmitter* m_coreEmitter = nullptr;
	ParticleEmitter* m_venomEmitter = nullptr;
	ParticleEmitter* m_fumeEmitter = nullptr;
	ParticleEmitter* m_bubbleEmitter = nullptr;
	bool             m_isActive = false;
};