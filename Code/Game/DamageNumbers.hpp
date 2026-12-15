#pragma once

#include "Engine/Math/Vec3.hpp"

#include <cstddef>
#include <deque>
#include <string>
#include <vector>

class BitmapFont;
class Camera;
struct GameDamageResult;
struct Mat44;
struct Vec2;
struct Vertex;

class DamageNumbers
{
public:
	void Add( Vec3 const& worldPosition, GameDamageResult const& result );
	void Update( float deltaSeconds );
	void Clear();
	void Render( Camera const& worldCamera, Camera const& screenCamera ) const;

private:
	struct Entry
	{
		Vec3 m_worldPosition;
		float m_actualDamage;
		bool m_isCritical;
		bool m_isPeriodic;
		float m_ageSeconds;
		std::size_t m_lane;
	};

	static std::string FormatDamage( float actualDamage, bool isCritical );
	static bool ProjectToScreen( Vec3 const& worldPosition, Mat44 const& worldToClip, Vec2 const& screenMins, Vec2 const& screenSize, Vec2& screenPosition );
	void BuildVertices( BitmapFont& font, Camera const& worldCamera, Camera const& screenCamera, std::vector< Vertex >& vertices ) const;

	std::deque< Entry > m_entries;
	std::size_t m_nextLane = 0;
};
