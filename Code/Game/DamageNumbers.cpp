#include "Game/DamageNumbers.hpp"

#include "Game/GameDamageRules.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/Vertex.hpp"
#include "Engine/Math/Vec4.hpp"
#include "Engine/Renderer/BitmapFont.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

static std::size_t constexpr MAX_DAMAGE_NUMBERS = 256;
static float constexpr DAMAGE_NUMBER_LIFETIME = 0.8f;
static float constexpr DAMAGE_NUMBER_FADE_DURATION = 0.52f;
static float constexpr CRITICAL_POP_DURATION = 0.14f;
static std::array< Vec2, 7 > const DAMAGE_NUMBER_LANES = {
	Vec2( 0.f, 0.f ), Vec2( -28.f, 14.f ), Vec2( 28.f, 14.f ),
	Vec2( -52.f, 26.f ), Vec2( 52.f, 26.f ), Vec2( -20.f, 39.f ), Vec2( 20.f, 39.f )
};

void DamageNumbers::Add( Vec3 const& worldPosition, GameDamageResult const& result )
{
	if ( !std::isfinite( result.m_actualDamage ) || result.m_actualDamage <= 0.f ||
		!std::isfinite( worldPosition.x ) || !std::isfinite( worldPosition.y ) || !std::isfinite( worldPosition.z ) )
	{
		return;
	}

	if ( m_entries.size() == MAX_DAMAGE_NUMBERS )
	{
		m_entries.pop_front();
	}

	m_entries.push_back( Entry{ worldPosition, result.m_actualDamage, result.m_isCritical, result.m_isPeriodic, 0.f, m_nextLane } );
	m_nextLane = ( m_nextLane + 1 ) % DAMAGE_NUMBER_LANES.size();
}

void DamageNumbers::Update( float deltaSeconds )
{
	if ( !std::isfinite( deltaSeconds ) || deltaSeconds <= 0.f )
	{
		return;
	}

	for ( Entry& entry : m_entries )
	{
		entry.m_ageSeconds += deltaSeconds;
	}
	while ( !m_entries.empty() && m_entries.front().m_ageSeconds >= DAMAGE_NUMBER_LIFETIME )
	{
		m_entries.pop_front();
	}
	if ( m_entries.empty() )
	{
		m_nextLane = 0;
	}
}

void DamageNumbers::Clear()
{
	m_entries.clear();
	m_nextLane = 0;
}

void DamageNumbers::Render( Camera const& worldCamera, Camera const& screenCamera ) const
{
	Renderer* renderer = g_engine ? g_engine->m_render : nullptr;
	if ( m_entries.empty() || !renderer )
	{
		return;
	}

	auto const fontEntry = renderer->m_loadedFontsByName.find( "DefaultFont" );
	if ( fontEntry == renderer->m_loadedFontsByName.end() || !fontEntry->second )
	{
		return;
	}

	BitmapFont& font = *fontEntry->second;
	std::vector< Vertex > vertices;
	BuildVertices( font, worldCamera, screenCamera, vertices );
	if ( vertices.empty() )
	{
		return;
	}

	renderer->BeginCamera( screenCamera );
	renderer->BindShader( ShaderType::Default );
	renderer->SetModelConstants();
	renderer->SetMaterialConstants();
	renderer->SetDepthMode( DepthMode::DISABLED );
	renderer->SetBlendMode( BlendMode::ALPHA );
	renderer->SetSamplerMode( SamplerMode::POINT_CLAMP, ShaderResourceSlot::DIFFUSE );
	renderer->BindTexture( &font.GetTexture() );
	renderer->DrawVertexArray( vertices );
	renderer->BindTexture( nullptr );
	renderer->EndCamera( screenCamera );
	renderer->SetBlendMode( BlendMode::OPAQUE );
	renderer->SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
}

std::string DamageNumbers::FormatDamage( float actualDamage, bool isCritical )
{
	char digits[ 32 ];
	bool const useFixed = actualDamage >= 0.01f && actualDamage < 1000000.f;
	auto const formatted = std::to_chars( digits, digits + sizeof( digits ), actualDamage,
		useFixed ? std::chars_format::fixed : std::chars_format::general, useFixed ? 2 : 3 );
	if ( formatted.ec != std::errc{} )
	{
		return {};
	}

	char* end = formatted.ptr;
	if ( useFixed )
	{
		while ( end[ -1 ] == '0' )
		{
			--end;
		}
		if ( end[ -1 ] == '.' )
		{
			--end;
		}
	}

	std::string text( digits, end );
	if ( isCritical )
	{
		text.push_back( '!' );
	}
	return text;
}

bool DamageNumbers::ProjectToScreen( Vec3 const& worldPosition, Mat44 const& worldToClip, Vec2 const& screenMins, Vec2 const& screenSize, Vec2& screenPosition )
{
	Vec4 const clip = worldToClip.TransformHomogeneous3D( Vec4( worldPosition.x, worldPosition.y, worldPosition.z, 1.f ) );
	if ( !std::isfinite( clip.x ) || !std::isfinite( clip.y ) || !std::isfinite( clip.z ) || !std::isfinite( clip.w ) ||
		clip.w <= 0.f || clip.z < 0.f || clip.z > clip.w ||
		clip.x < -clip.w || clip.x > clip.w || clip.y < -clip.w || clip.y > clip.w )
	{
		return false;
	}

	Vec2 const uv( 0.5f + 0.5f * ( clip.x / clip.w ), 0.5f + 0.5f * ( clip.y / clip.w ) );
	screenPosition = screenMins + uv * screenSize;
	return true;
}

void DamageNumbers::BuildVertices( BitmapFont& font, Camera const& worldCamera, Camera const& screenCamera, std::vector< Vertex >& vertices ) const
{
	Vec2 const screenMins = screenCamera.GetOrthographicBottomLeft();
	Vec2 const screenSize = screenCamera.GetOrthographicTopRight() - screenMins;
	if ( !std::isfinite( screenSize.x ) || !std::isfinite( screenSize.y ) || screenSize.x <= 0.f || screenSize.y <= 0.f )
	{
		return;
	}

	Mat44 worldToClip = worldCamera.GetRenderToClipTransform();
	worldToClip.Append( worldCamera.GetCameraToRenderTransform() );
	worldToClip.Append( worldCamera.GetWorldToCameraTransform() );
	float const uiScale = screenSize.y / 720.f;
	float const cellAspect = 0.85f;
	float const outline = 1.8f * uiScale;
	Vec2 const outlineOffsets[] = {
		Vec2( -outline, 0.f ), Vec2( outline, 0.f ), Vec2( 0.f, -outline ), Vec2( 0.f, outline ),
		Vec2( -outline, -outline ), Vec2( -outline, outline ), Vec2( outline, -outline ), Vec2( outline, outline )
	};

	for ( Entry const& entry : m_entries )
	{
		Vec2 anchor;
		if ( !ProjectToScreen( entry.m_worldPosition, worldToClip, screenMins, screenSize, anchor ) )
		{
			continue;
		}

		float const fade = ( std::min )( 1.f, ( DAMAGE_NUMBER_LIFETIME - entry.m_ageSeconds ) / DAMAGE_NUMBER_FADE_DURATION );
		unsigned char const alpha = static_cast< unsigned char >( 255.f * fade );
		float height = 22.f;
		Rgba8 color( 255, 250, 240, alpha );
		if ( entry.m_isCritical )
		{
			float const pop = ( std::max )( 0.f, 1.f - entry.m_ageSeconds / CRITICAL_POP_DURATION );
			height = 32.f * ( 1.f + 0.24f * pop * pop );
			color = Rgba8( 255, 210, 94, alpha );
		}
		else if ( entry.m_isPeriodic )
		{
			height = 18.f;
			color = Rgba8( 166, 205, 158, alpha );
		}

		height *= uiScale;
		anchor += ( DAMAGE_NUMBER_LANES[ entry.m_lane ] + Vec2( 0.f, 46.f * entry.m_ageSeconds / DAMAGE_NUMBER_LIFETIME ) ) * uiScale;
		std::string const text = FormatDamage( entry.m_actualDamage, entry.m_isCritical );
		anchor.x -= 0.5f * font.GetTextWidth( height, text, cellAspect );
		Rgba8 const outlineColor( 0, 0, 0, static_cast< unsigned char >( 225.f * fade ) );
		for ( Vec2 const& offset : outlineOffsets )
		{
			int glyphCount = static_cast< int >( text.size() );
			font.AddVertsForText2D( vertices, anchor + offset, height, text, glyphCount, outlineColor, cellAspect );
		}
		int glyphCount = static_cast< int >( text.size() );
		font.AddVertsForText2D( vertices, anchor, height, text, glyphCount, color, cellAspect );
	}
}
