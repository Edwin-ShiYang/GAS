#pragma once

#include "Engine/Math/Vec3.hpp"

//-----------------------------------------------------------------------------------------------
struct BreathState
{
	bool m_isEmitting = false;
	Vec3 m_origin = Vec3::ZERO;
	float m_yawDegrees = 0.f;
	float m_range = 0.f;
	float m_angleDegrees = 0.f;
};

//-----------------------------------------------------------------------------------------------
class BreathStateProvider
{
public:
	virtual ~BreathStateProvider() = default;

	virtual BreathState const& GetBreathState() const = 0;
};
