#include "Game/Hotbar.hpp"
#include "Game/CombatHUDLayout.hpp"

#include "Engine/Core/Engine.hpp"
#include "Engine/Core/StringUtils.hpp"
#include "Engine/Core/VertexUtils.hpp"

#include <cmath>

//-----------------------------------------------------------------------------------------------
namespace
{
	void DrawHUDQuad( std::vector< Vertex >& vertices, AABB2 const& bounds, Rgba8 const& tint, char const* path = nullptr, AABB2 const& uvs = AABB2::ZERO_TO_ONE )
	{
		vertices.clear();

		AddVertsForAABB2D( vertices, bounds, tint, uvs );

		Texture* texture = path ? g_engine->m_render->CreateOrGetTextureFromFile( path ) : nullptr;

		g_engine->m_render->BindTexture( texture );
		g_engine->m_render->DrawVertexArray( vertices );
	}

	//-------------------------------------------------------------------------------------------
	void DrawHUDOuterFrame( std::vector< Vertex >& vertices, AABB2 const& bounds, float cornerSize )
	{
		float const x [] = { bounds.m_mins.x, bounds.m_mins.x + cornerSize, bounds.m_maxs.x - cornerSize, bounds.m_maxs.x };
		float const y [] = { bounds.m_mins.y, bounds.m_mins.y + cornerSize, bounds.m_maxs.y - cornerSize, bounds.m_maxs.y };
		float const uv [] = { 0.f, 0.0625f, 0.9375f, 1.f };

		vertices.clear();

		for ( int row = 0; row < 3; ++row )
		{
			for ( int column = 0; column < 3; ++column )
			{
				if ( row == 1 && column == 1 )
				{
					continue;
				}

				AABB2 const partBounds( x [ column ], y [ row ], x [ column + 1 ], y [ row + 1 ] );
				AABB2 const partUVs( uv [ column ], uv [ row ], uv [ column + 1 ], uv [ row + 1 ] );

				AddVertsForAABB2D( vertices, partBounds, Rgba8::WHITE, partUVs );
			}
		}

		Texture* frame = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/SPR_DarkFantasy_Frame_Box_Large_07.png" );

		g_engine->m_render->BindTexture( frame );
		g_engine->m_render->DrawVertexArray( vertices );
	}
}

//-----------------------------------------------------------------------------------------------
void Hotbar::SetHealth( float health, float maxHealth )
{
	m_health = 0.f;
	m_maxHealth = 0.f;

	m_hasValidHealth = std::isfinite( health ) && std::isfinite( maxHealth ) && maxHealth > 0.f;

	if ( !m_hasValidHealth )
	{
		return;
	}

	m_maxHealth = maxHealth;
	m_health = health;

	if ( m_health < 0.f )
	{
		m_health = 0.f;
	}
	else if ( m_health > m_maxHealth )
	{
		m_health = m_maxHealth;
	}
}

//-----------------------------------------------------------------------------------------------
void Hotbar::Render() const
{
	CombatHUDLayout const layout = GetCombatHUDLayout( g_engine->m_window->GetClientBounds() );

	if ( layout.m_scale <= 0.f )
	{
		return;
	}

	std::vector< Vertex > vertices;
	vertices.reserve( 96 );

	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->SetSamplerMode( SamplerMode::BILINEAR_CLAMP, ShaderResourceSlot::DIFFUSE );

	// Skill row.
	float const halfWidth = CombatHUDLayout::FRAME_HALF_WIDTH;

	DrawHUDQuad( vertices, layout.GetBounds( -halfWidth + 2.f, 48.f, halfWidth - 2.f, 134.f ), Rgba8( 10, 15, 14, 220 ) );
	DrawHUDOuterFrame( vertices, layout.GetBounds( -halfWidth, 46.f, halfWidth, 138.f ), CombatHUDLayout::FRAME_CORNER_SIZE * layout.m_scale );

	float const visibleHalfWidth = halfWidth - CombatHUDLayout::FRAME_CORNER_SIZE * 0.125f;
	float const capSize = 60.f;

	float const leftEdge = -visibleHalfWidth - capSize * 45.f / 256.f;
	float const rightEdge = visibleHalfWidth + capSize * 48.f / 256.f;

	AABB2 const barBounds = layout.GetBounds( -halfWidth - 2.f, 16.f, halfWidth + 2.f, 42.f );
	AABB2 const backgroundUVs( 0.f, 0.25f, 1.f, 0.640625f );

	char const* backgroundPath = "Data/UI/SPR_DarkFantasy_Frame_Bar_16_Background.png";

	DrawHUDQuad( vertices, barBounds, Rgba8( 34, 34, 34 ), backgroundPath, backgroundUVs );

	float const fraction = m_hasValidHealth ? m_health / m_maxHealth : 0.f;

	if ( fraction > 0.f )
	{
		float const right = barBounds.m_mins.x + barBounds.GetDimensions().x * fraction;

		AABB2 const fillBounds( barBounds.m_mins.x, barBounds.m_mins.y, right, barBounds.m_maxs.y );
		AABB2 const fillUVs( 0.f, 0.25f, fraction, 0.640625f );

		DrawHUDQuad( vertices, fillBounds, Rgba8( 185, 35, 46 ), backgroundPath, fillUVs );
	}

	DrawHUDQuad( vertices, layout.GetBounds( leftEdge, 1.5f, leftEdge + capSize, 61.5f ), Rgba8::WHITE, "Data/UI/SPR_DarkFantasy_Frame_Bar_16_Left.png" );
	DrawHUDQuad( vertices, layout.GetBounds( leftEdge + capSize, 1.5f, rightEdge - capSize, 61.5f ), Rgba8::WHITE, "Data/UI/SPR_DarkFantasy_Frame_Bar_16_Variant_02.png" );
	DrawHUDQuad( vertices, layout.GetBounds( rightEdge - capSize, 1.5f, rightEdge, 61.5f ), Rgba8::WHITE, "Data/UI/SPR_DarkFantasy_Frame_Bar_16_Right.png" );

	float const leftWidth = 150.f * 701.f / 982.f;
	float const rightWidth = 150.f * 767.f / 959.f;

	AABB2 const leftStatueBounds = layout.GetBounds( -157.f - leftWidth, 8.f, -157.f, 158.f );
	AABB2 const rightStatueBounds = layout.GetBounds( 157.f, 8.f, 157.f + rightWidth, 158.f );

	AABB2 const leftStatueUVs( 208.f / 1024.f, 0.f, 909.f / 1024.f, 982.f / 1024.f );
	AABB2 const rightStatueUVs( 64.f / 1024.f, 22.f / 1024.f, 831.f / 1024.f, 981.f / 1024.f );

	DrawHUDQuad( vertices, leftStatueBounds, Rgba8::WHITE, "Data/UI/SPR_DarkFantasy_Greeble_Statue_05_Left.png", leftStatueUVs );
	DrawHUDQuad( vertices, rightStatueBounds, Rgba8::WHITE, "Data/UI/SPR_DarkFantasy_Greeble_Statue_06_Right.png", rightStatueUVs );

	auto const fontEntry = g_engine->m_render->m_loadedFontsByName.find( "DefaultFont" );

	if ( fontEntry != g_engine->m_render->m_loadedFontsByName.end() && fontEntry->second )
	{
		BitmapFont* font = fontEntry->second;

		std::string const text = m_hasValidHealth ? Stringf( "HP %.0f / %.0f", m_health, m_maxHealth ) : "HP -- / --";

		vertices.clear();

		font->AddVertsForTextInBox2D( vertices, text, layout.GetBounds( -130.f, 16.f, 130.f, 41.f ), 17.f * layout.m_scale, Rgba8( 245, 235, 215 ), 0.75f );

		g_engine->m_render->BindTexture( &font->GetTexture() );
		g_engine->m_render->DrawVertexArray( vertices );
	}

	g_engine->m_render->BindTexture( nullptr );
}