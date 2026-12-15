#include "Game/ORCAAgent.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Math/MathUtils.hpp"

#include <cmath>
#include <cstddef>
#include <vector>

//-----------------------------------------------------------------------------------------------
bool BuildORCALine( ORCAAgent const& agent, ORCAAgent const& neighbor, float timeHorizon, float deltaSeconds, float responsibility, Vec2 const& overlapNormal, ORCALine& outLine )
{
	constexpr float epsilon = 0.000001f;

	if ( timeHorizon <= 0.f || deltaSeconds <= 0.f || agent.m_radius <= 0.f || neighbor.m_radius <= 0.f )
	{
		return false;
	}

	if ( responsibility < 0.f || responsibility > 1.f )
	{
		return false;
	}

	Vec2 const relativePosition = neighbor.m_position - agent.m_position;
	Vec2 const relativeVelocity = agent.m_velocity - neighbor.m_velocity;

	float const distanceSquared = relativePosition.GetLengthSquared();
	float const combinedRadius = agent.m_radius + neighbor.m_radius;
	float const combinedRadiusSquared = combinedRadius * combinedRadius;

	ORCALine line;
	Vec2 correction = Vec2( 0.f, 0.f );

	if ( distanceSquared > combinedRadiusSquared )
	{
		// Characters are not currently overlapping.
		float const inverseTimeHorizon = 1.f / timeHorizon;
		Vec2 const  velocityCircleCenter = relativePosition * inverseTimeHorizon;
		Vec2 const  offset = relativeVelocity - velocityCircleCenter;

		float const offsetLengthSquared = offset.GetLengthSquared();
		float const projection = DotProduct2D( offset, relativePosition );

		if ( projection < 0.f && projection * projection > combinedRadiusSquared * offsetLengthSquared )
		{
			// Project onto the near circular arc.
			float const offsetLength = std::sqrt( offsetLengthSquared );
			Vec2 const normal = offset / offsetLength;

			line.m_direction = Vec2( normal.y, -normal.x );
			correction = normal * ( combinedRadius * inverseTimeHorizon - offsetLength );
		}
		else
		{
			// Project onto one of the tangent rays.
			float const tangentLength = std::sqrt( distanceSquared - combinedRadiusSquared );

			if ( CrossProduct2D( relativePosition, offset ) > 0.f )
			{
				line.m_direction = Vec2( relativePosition.x * tangentLength - relativePosition.y * combinedRadius, relativePosition.x * combinedRadius + relativePosition.y * tangentLength ) / distanceSquared;
			}
			else
			{
				line.m_direction = -Vec2( relativePosition.x * tangentLength + relativePosition.y * combinedRadius, -relativePosition.x * combinedRadius + relativePosition.y * tangentLength ) / distanceSquared;
			}

			float const distanceAlongLine = DotProduct2D( relativeVelocity, line.m_direction );
			Vec2 const nearestBoundaryVelocity = line.m_direction * distanceAlongLine;

			correction = nearestBoundaryVelocity - relativeVelocity;
		}
	}
	else
	{
		// Characters already overlap: resolve over this frame's duration.
		float const inverseDeltaSeconds = 1.f / deltaSeconds;
		Vec2 const offset = relativeVelocity - relativePosition * inverseDeltaSeconds;
		float const offsetLength = offset.GetLength();

		Vec2 normal = Vec2( 0.f, 0.f );

		if ( offsetLength > epsilon )
		{
			normal = offset / offsetLength;
		}
		else if ( distanceSquared > epsilon * epsilon )
		{
			normal = -relativePosition / std::sqrt( distanceSquared );
		}
		else
		{
			// The caller supplies opposite normals for the two members of a pair.
			float const normalLength = overlapNormal.GetLength();

			if ( normalLength <= epsilon )
			{
				return false;
			}

			normal = overlapNormal / normalLength;
		}

		line.m_direction = Vec2( normal.y, -normal.x );
		correction = normal * ( combinedRadius * inverseDeltaSeconds - offsetLength );
	}

	line.m_point = agent.m_velocity + correction * responsibility;
	outLine = line;

	return true;
}

//-----------------------------------------------------------------------------------------------
static bool SolveORCAOnLine( std::vector< ORCALine > const& lines, std::size_t lineIndex, float maxSpeed, Vec2 const& preferredVelocity, bool optimizeDirection, Vec2& result )
{
	constexpr float epsilon = 0.000001f;

	ORCALine const& line = lines [ lineIndex ];

	float const projection = DotProduct2D( line.m_point, line.m_direction );
	float const discriminant = projection * projection + maxSpeed * maxSpeed - line.m_point.GetLengthSquared();

	if ( discriminant < 0.f )
	{
		return false;
	}

	float const root = std::sqrt( discriminant );
	float minimumT = -projection - root;
	float maximumT = -projection + root;

	for ( std::size_t index = 0; index < lineIndex; ++index )
	{
		ORCALine const& previousLine = lines [ index ];

		float const denominator = CrossProduct2D( line.m_direction, previousLine.m_direction );
		float const numerator = CrossProduct2D( previousLine.m_direction, line.m_point - previousLine.m_point );

		if ( std::fabs( denominator ) <= epsilon )
		{
			if ( numerator < 0.f )
			{
				return false;
			}

			continue;
		}

		float const t = numerator / denominator;

		if ( denominator >= 0.f )
		{
			maximumT = std::fmin( maximumT, t );
		}
		else
		{
			minimumT = std::fmax( minimumT, t );
		}

		if ( minimumT > maximumT )
		{
			return false;
		}
	}

	if ( optimizeDirection )
	{
		float const directionProjection = DotProduct2D( preferredVelocity, line.m_direction );
		float const t = directionProjection > 0.f ? maximumT : minimumT;

		result = line.m_point + line.m_direction * t;
	}
	else
	{
		float t = DotProduct2D( line.m_direction, preferredVelocity - line.m_point );
		t = std::fmax( minimumT, std::fmin( maximumT, t ) );

		result = line.m_point + line.m_direction * t;
	}

	return true;
}

//-----------------------------------------------------------------------------------------------
static std::size_t SolveORCALines( std::vector< ORCALine > const& lines, float maxSpeed, Vec2 const& preferredVelocity, bool optimizeDirection, Vec2& result )
{
	if ( optimizeDirection )
	{
		result = preferredVelocity * maxSpeed;
	}
	else if ( preferredVelocity.GetLengthSquared() > maxSpeed * maxSpeed )
	{
		result = preferredVelocity.GetNormalized() * maxSpeed;
	}
	else
	{
		result = preferredVelocity;
	}

	for ( std::size_t index = 0; index < lines.size(); ++index )
	{
		ORCALine const& line = lines [ index ];
		float const violation = CrossProduct2D( line.m_direction, line.m_point - result );

		if ( violation > 0.f )
		{
			Vec2 const previousResult = result;

			if ( !SolveORCAOnLine( lines, index, maxSpeed, preferredVelocity, optimizeDirection, result ) )
			{
				result = previousResult;
				return index;
			}
		}
	}

	return lines.size();
}

//-----------------------------------------------------------------------------------------------
static void RepairORCAVelocity( std::vector< ORCALine > const& lines, std::size_t firstFailedLine, float maxSpeed, Vec2& result )
{
	constexpr float epsilon = 0.000001f;
	float worstViolation = 0.f;

	for ( std::size_t index = firstFailedLine; index < lines.size(); ++index )
	{
		ORCALine const& currentLine = lines [ index ];
		float const violation = CrossProduct2D( currentLine.m_direction, currentLine.m_point - result );

		if ( violation <= worstViolation )
		{
			continue;
		}

		std::vector< ORCALine > projectedLines;
		projectedLines.reserve( index );

		for ( std::size_t previousIndex = 0; previousIndex < index; ++previousIndex )
		{
			ORCALine const& previousLine = lines [ previousIndex ];
			ORCALine projectedLine;

			float const determinant = CrossProduct2D( currentLine.m_direction, previousLine.m_direction );

			if ( std::fabs( determinant ) <= epsilon )
			{
				if ( DotProduct2D( currentLine.m_direction, previousLine.m_direction ) > 0.f )
				{
					continue;
				}

				projectedLine.m_point = ( currentLine.m_point + previousLine.m_point ) * 0.5f;
			}
			else
			{
				float const numerator = CrossProduct2D( previousLine.m_direction, currentLine.m_point - previousLine.m_point );
				projectedLine.m_point = currentLine.m_point + currentLine.m_direction * ( numerator / determinant );
			}

			projectedLine.m_direction = ( previousLine.m_direction - currentLine.m_direction ).GetNormalized();
			projectedLines.push_back( projectedLine );
		}

		Vec2 const previousResult = result;
		Vec2 const preferredDirection = Vec2( -currentLine.m_direction.y, currentLine.m_direction.x );

		std::size_t const failedLine = SolveORCALines( projectedLines, maxSpeed, preferredDirection, true, result );

		if ( failedLine < projectedLines.size() )
		{
			result = previousResult;
		}

		worstViolation = CrossProduct2D( currentLine.m_direction, currentLine.m_point - result );
	}
}

//-----------------------------------------------------------------------------------------------
Vec2 SolveORCAVelocity( std::vector< ORCALine > const& lines, Vec2 const& preferredVelocity, float maxSpeed )
{
	if ( maxSpeed <= 0.f )
	{
		return Vec2( 0.f, 0.f );
	}

	Vec2 result = Vec2( 0.f, 0.f );

	std::size_t const failedLine = SolveORCALines( lines, maxSpeed, preferredVelocity, false, result );

	if ( failedLine < lines.size() )
	{
		RepairORCAVelocity( lines, failedLine, maxSpeed, result );
	}

	return result;
}