#include "Game/AbilityWarning.hpp"

#include "Engine/Core/Engine.hpp"
#include "Engine/Core/Rgba8.hpp"
#include "Engine/Math/Vec2.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

void AbilityWarning::AppendVertices( std::vector< Vertex >& vertices, AbilityWarning const& warning )
{
	bool const isLane = warning.m_shape == Shape::Lane;
	bool const isSector = warning.m_shape == Shape::Sector;
	if ( isSector && ( !std::isfinite( warning.m_angleDegrees ) || warning.m_angleDegrees <= 0.f || warning.m_angleDegrees > 360.f ) )
	{
		return;
	}

	bool const hasRadialSides = isSector && warning.m_angleDegrees < 360.f;
	Vec3 const& start = warning.m_position;
	if ( ( !isLane && !isSector && warning.m_shape != Shape::Circle ) ||
		!std::isfinite( start.x ) || !std::isfinite( start.y ) || !std::isfinite( start.z ) )
	{
		return;
	}

	double const radius = isLane ? 0.5 * warning.m_width : warning.m_radius;
	if ( !std::isfinite( radius ) || radius <= 0.0 )
	{
		return;
	}

	double length = 0.0;
	double forwardX = 1.0;
	double forwardY = 0.0;
	if ( isLane || isSector )
	{
		length = isLane ? warning.m_length : 0.0;
		double const directionLength = std::hypot( static_cast< double >( warning.m_direction.x ), static_cast< double >( warning.m_direction.y ) );
		if ( !std::isfinite( length ) || length < 0.0 || !std::isfinite( directionLength ) || directionLength == 0.0 )
		{
			return;
		}
		if ( hasRadialSides || length > 0.0 )
		{
			forwardX = warning.m_direction.x / directionLength;
			forwardY = warning.m_direction.y / directionLength;
		}
	}

	double const endX = start.x + length * forwardX;
	double const endY = start.y + length * forwardY;
	double const coordinateLimit = ( std::numeric_limits< float >::max )() - radius;
	if ( std::abs( start.x ) > coordinateLimit || std::abs( start.y ) > coordinateLimit ||
		std::abs( endX ) > coordinateLimit || std::abs( endY ) > coordinateLimit )
	{
		return;
	}

	constexpr int CIRCLE_SEGMENTS = 64;
	constexpr int CAP_SEGMENTS = CIRCLE_SEGMENTS / 2;
	constexpr double PI = 3.14159265358979323846;
	bool const hasStraightSides = length > 0.0;
	int const pointCount = ( hasStraightSides || hasRadialSides ) ? CIRCLE_SEGMENTS + 2 : CIRCLE_SEGMENTS;
	int const arcPointCount = hasRadialSides ? pointCount - 1 : pointCount;
	double const borderWidth = ( std::min )( 0.035, radius * 0.25 );
	double innerRadius = radius - borderWidth;
	Vec3 center( static_cast< float >( ( start.x + endX ) * 0.5 ), static_cast< float >( ( start.y + endY ) * 0.5 ), start.z );
	std::array< Vec3, CIRCLE_SEGMENTS + 2 > outerPoints;
	std::array< Vec3, CIRCLE_SEGMENTS + 2 > innerPoints;
	double sectorHalfAngle = 0.0;
	double innerSectorHalfAngle = 0.0;
	if ( hasRadialSides )
	{
		sectorHalfAngle = PI * warning.m_angleDegrees / 360.0;
		double const sine = std::sin( sectorHalfAngle );
		double const sectorBorderWidth = ( std::min )( borderWidth, radius * sine / ( 1.0 + sine ) * 0.25 );
		innerRadius = radius - sectorBorderWidth;
		innerSectorHalfAngle = sectorHalfAngle - std::asin( sectorBorderWidth / innerRadius );
		double const apexInset = sectorBorderWidth / sine;
		center = Vec3( static_cast< float >( start.x + apexInset * forwardX ), static_cast< float >( start.y + apexInset * forwardY ), start.z );
		outerPoints [ arcPointCount ] = start;
		innerPoints [ arcPointCount ] = center;
	}

	for ( int point = 0; point < arcPointCount; ++point )
	{
		double angle = 2.0 * PI * point / CIRCLE_SEGMENTS;
		double capX = start.x;
		double capY = start.y;
		double const sectorArcFraction = 2.0 * point / CIRCLE_SEGMENTS - 1.0;
		if ( hasRadialSides )
		{
			angle = sectorHalfAngle * sectorArcFraction;
		}
		else if ( hasStraightSides )
		{
			bool const frontCap = point <= CAP_SEGMENTS;
			int const capPoint = frontCap ? point : point - CAP_SEGMENTS - 1;
			angle = PI * ( ( frontCap ? -0.5 : 0.5 ) + static_cast< double >( capPoint ) / CAP_SEGMENTS );
			if ( frontCap )
			{
				capX = endX;
				capY = endY;
			}
		}
		double const cosine = std::cos( angle );
		double const sine = std::sin( angle );
		double const normalX = forwardX * cosine - forwardY * sine;
		double const normalY = forwardY * cosine + forwardX * sine;
		outerPoints [ point ] = Vec3( static_cast< float >( capX + radius * normalX ), static_cast< float >( capY + radius * normalY ), start.z );
		double innerNormalX = normalX;
		double innerNormalY = normalY;
		if ( hasRadialSides )
		{
			double const innerAngle = innerSectorHalfAngle * sectorArcFraction;
			double const innerCosine = std::cos( innerAngle );
			double const innerSine = std::sin( innerAngle );
			innerNormalX = forwardX * innerCosine - forwardY * innerSine;
			innerNormalY = forwardY * innerCosine + forwardX * innerSine;
		}
		innerPoints [ point ] = Vec3( static_cast< float >( capX + innerRadius * innerNormalX ), static_cast< float >( capY + innerRadius * innerNormalY ), start.z );
	}

	Rgba8 const fill = warning.m_isHostile ? Rgba8( 230, 55, 70, 48 ) : Rgba8( 60, 190, 230, 45 );
	Rgba8 const border = warning.m_isHostile ? Rgba8( 255, 85, 95, 210 ) : Rgba8( 100, 225, 255, 220 );
	for ( int point = 0; point < pointCount; ++point )
	{
		int const next = ( point + 1 ) % pointCount;
		if ( !hasRadialSides || point < arcPointCount - 1 )
		{
			vertices.emplace_back( center, fill, Vec2::ZERO );
			vertices.emplace_back( innerPoints [ point ], fill, Vec2::ZERO );
			vertices.emplace_back( innerPoints [ next ], fill, Vec2::ZERO );
		}

		vertices.emplace_back( innerPoints [ point ], border, Vec2::ZERO );
		vertices.emplace_back( outerPoints [ point ], border, Vec2::ZERO );
		vertices.emplace_back( outerPoints [ next ], border, Vec2::ZERO );

		vertices.emplace_back( innerPoints [ point ], border, Vec2::ZERO );
		vertices.emplace_back( outerPoints [ next ], border, Vec2::ZERO );
		vertices.emplace_back( innerPoints [ next ], border, Vec2::ZERO );
	}
}

void AbilityWarning::Render( std::vector< Vertex > const& vertices )
{
	if ( vertices.empty() )
	{
		return;
	}

	Renderer& renderer = *g_engine->m_render;
	renderer.BindShader( ShaderType::Default );
	renderer.BindTexture( g_defaultWhiteTexture );
	renderer.SetModelConstants();
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.SetDepthMode( DepthMode::READ_ONLY_LESS_EQUAL );
	renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
	renderer.DrawVertexArray( vertices );

	renderer.UnbindTexture( ShaderResourceSlot::DIFFUSE );
	renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_BACK );
	renderer.SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
	renderer.SetBlendMode( BlendMode::OPAQUE );
	renderer.BindShader( ShaderType::PBRLitStatic );
}
