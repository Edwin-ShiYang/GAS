#pragma once

#include "Engine/Core/Vertex.hpp"
#include "Engine/Math/Vec3.hpp"

#include <vector>

struct AbilityWarning
{
	enum class Shape
	{
		Circle,
		Lane,
		Sector
	};

	Shape m_shape = Shape::Circle;
	Vec3 m_position = Vec3::ZERO;
	Vec3 m_direction = Vec3( 1.f, 0.f, 0.f );
	float m_radius = 0.f;
	float m_length = 0.f;
	float m_width = 0.f;
	bool m_isHostile = false;
	float m_angleDegrees = 360.f;

	static void AppendVertices( std::vector< Vertex >& vertices, AbilityWarning const& warning );
	static void Render( std::vector< Vertex > const& vertices );
};
