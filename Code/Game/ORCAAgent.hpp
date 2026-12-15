#pragma once

//-----------------------------------------------------------------------------------------------
#include "Engine/Math/Vec2.hpp"
#include <vector>

//-----------------------------------------------------------------------------------------------
struct ORCAAgent
{
	Vec2 m_position = Vec2( 0.f, 0.f );
	Vec2 m_velocity = Vec2( 0.f, 0.f );
	Vec2 m_preferredVelocity = Vec2( 0.f, 0.f );

	float m_radius = 0.f;
	float m_maxSpeed = 0.f;
};

//-----------------------------------------------------------------------------------------------
struct ORCALine
{
	Vec2 m_point = Vec2( 0.f, 0.f );
	Vec2 m_direction = Vec2( 0.f, 0.f );
};

//-----------------------------------------------------------------------------------------------
bool BuildORCALine( ORCAAgent const& agent, ORCAAgent const& neighbor, float timeHorizon, float deltaSeconds, float responsibility, Vec2 const& overlapNormal, ORCALine& outLine );

//-----------------------------------------------------------------------------------------------
Vec2 SolveORCAVelocity( std::vector< ORCALine > const& lines, Vec2 const& preferredVelocity, float maxSpeed );