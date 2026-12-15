#pragma once

#include "Engine/Math/AABB2.hpp"

//-----------------------------------------------------------------------------------------------
struct CombatHUDLayout
{
	static constexpr int SLOT_COUNT = 4;
	static constexpr float FRAME_HALF_WIDTH = 164.f;
	static constexpr float FRAME_CORNER_SIZE = 10.f;

	Vec2 m_origin;
	float m_scale = 0.f;

	AABB2 GetBounds( float left, float bottom, float right, float top ) const
	{
		return AABB2( m_origin.x + left * m_scale, m_origin.y + bottom * m_scale, m_origin.x + right * m_scale, m_origin.y + top * m_scale );
	}

	AABB2 GetSlotBounds( int index ) const
	{
		float const left = -153.f + 78.f * static_cast< float >( index );

		return GetBounds( left, 56.f, left + 72.f, 128.f );
	}
};

//-----------------------------------------------------------------------------------------------
inline CombatHUDLayout GetCombatHUDLayout( AABB2 const& screenBounds )
{
	CombatHUDLayout layout;
	Vec2 const size = screenBounds.GetDimensions();

	if ( size.x <= 0.f || size.y <= 0.f )
	{
		return layout;
	}

	float screenScale = size.x / 1280.f;

	if ( size.y / 720.f < screenScale )
	{
		screenScale = size.y / 720.f;
	}

	layout.m_scale = screenScale * 0.8f;
	layout.m_origin = Vec2( screenBounds.GetCenter().x, screenBounds.m_mins.y + 18.f * screenScale );

	return layout;
}