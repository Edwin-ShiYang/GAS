#include "Game/CombatGeometry.hpp"
#include "Engine/Math/FloatRange.hpp"
#include "Engine/Math/MathUtils.hpp"

#include <algorithm>
#include <cmath>

namespace
{
	bool IsFinite( Vec2 const& point )
	{
		return std::isfinite( point.x ) && std::isfinite( point.y );
	}
}

bool DoesDiscOverlapMeleeSector( Vec2 const& targetCenter, float targetRadius, Vec2 const& origin, Vec2 const& forward, float range, float angleDegrees )
{
	if ( !IsFinite( targetCenter ) || !IsFinite( origin ) || !IsFinite( forward )
		 || !std::isfinite( targetRadius ) || targetRadius < 0.f
		 || !std::isfinite( range ) || range < 0.f
		 || !std::isfinite( angleDegrees ) || angleDegrees < 0.f || angleDegrees > 360.f )
	{
		return false;
	}

	double const forwardLength = std::hypot( static_cast< double >( forward.x ), static_cast< double >( forward.y ) );
	if ( forwardLength == 0.0 )
	{
		return false;
	}

	double const offsetX = static_cast< double >( targetCenter.x ) - origin.x;
	double const offsetY = static_cast< double >( targetCenter.y ) - origin.y;
	double const centerDistance = std::hypot( offsetX, offsetY );
	if ( centerDistance > static_cast< double >( range ) + targetRadius )
	{
		return false;
	}
	if ( centerDistance <= targetRadius || angleDegrees == 360.f )
	{
		return true;
	}

	double const centerAhead = ( offsetX * forward.x + offsetY * forward.y ) / forwardLength;
	double const centerOffAxis = std::abs( offsetY * forward.x - offsetX * forward.y ) / forwardLength;
	constexpr double APERTURE_DEGREES_TO_HALF_RADIANS = 3.14159265358979323846 / 360.0;
	double const halfAngle = angleDegrees * APERTURE_DEGREES_TO_HALF_RADIANS;
	if ( std::atan2( centerOffAxis, centerAhead ) <= halfAngle )
	{
		return true;
	}

	double const edgeAhead = std::sin( ( 180.0 - angleDegrees ) * APERTURE_DEGREES_TO_HALF_RADIANS );
	double const edgeOffAxis = std::sin( halfAngle );
	double const projectionOnEdge = centerAhead * edgeAhead + centerOffAxis * edgeOffAxis;
	double const distanceAlongEdge = std::clamp( projectionOnEdge, 0.0, static_cast< double >( range ) );
	double const distanceAcrossEdge = centerOffAxis * edgeAhead - centerAhead * edgeOffAxis;
	return std::hypot( projectionOnEdge - distanceAlongEdge, distanceAcrossEdge ) <= targetRadius;
}

bool DoesHorizontalSphereSweepOverlapZCylinder( Vec3 const& start, Vec3 const& end, float sphereRadius, Vec2 const& cylinderCenter, float cylinderRadius, float cylinderMinZ, float cylinderMaxZ )
{
	if ( !IsFinite( start.GetXY() ) || !IsFinite( end.GetXY() ) || !IsFinite( cylinderCenter )
		|| !std::isfinite( start.z ) || start.z != end.z || !std::isfinite( sphereRadius ) || sphereRadius <= 0.f
		|| !std::isfinite( cylinderRadius ) || cylinderRadius < 0.f || !std::isfinite( cylinderMinZ )
		|| !std::isfinite( cylinderMaxZ ) || cylinderMaxZ < cylinderMinZ )
	{
		return false;
	}
	double const dx = static_cast< double >( end.x ) - start.x;
	double const dy = static_cast< double >( end.y ) - start.y;
	double const lengthSquared = dx * dx + dy * dy;
	double const offsetX = static_cast< double >( cylinderCenter.x ) - start.x;
	double const offsetY = static_cast< double >( cylinderCenter.y ) - start.y;
	double const fraction = lengthSquared > 0.0 ? std::clamp( ( offsetX * dx + offsetY * dy ) / lengthSquared, 0.0, 1.0 ) : 0.0;
	Vec3 const nearest = fraction == 1.0 ? end : Vec3( static_cast< float >( start.x + fraction * dx ), static_cast< float >( start.y + fraction * dy ), start.z );
	return DoZCylinderAndSphereOverlap3D( cylinderCenter, cylinderRadius, FloatRange( cylinderMinZ, cylinderMaxZ ), nearest, sphereRadius );
}
