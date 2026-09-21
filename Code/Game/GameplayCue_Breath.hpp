#pragma once

#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/Math/Vec3.hpp"

class Character;
class ParticleEmitter;

class GameplayCue_Breath : public GameplayCueNotify_Actor
{
public:
	GameplayCue_Breath() = default;
	~GameplayCue_Breath() override = default;

	void Update() override;

private:
	void WhileActive( Actor* targetActor, GameplayCueParameters const& params ) override;
	void OnRemove( Actor* targetActor, GameplayCueParameters const& params ) override;

	void StartBreath( GameplayCueParameters const& params );
	void StopBreath();

	Vec3 GetBreathOrigin() const;

private:
	Character* m_ownerCharacter = nullptr;
	ParticleEmitter* m_fireBreathEmitter = nullptr;

	float m_elapsedSeconds = 0.f;
	float m_duration = 5.f;
	float m_startYawOffset = 45.f;
	float m_endYawOffset = -45.f;
};