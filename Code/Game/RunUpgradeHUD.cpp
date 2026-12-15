#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/RunUpgradeHUD.hpp"

#include "Game/CombatHUDLayout.hpp"
#include "Game/RunUpgradeSystem.hpp"

#include "Engine/Core/Engine.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/Renderer/BitmapFont.hpp"
#include "Engine/Renderer/Renderer.hpp"
#include "Engine/Window/Window.hpp"
#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

static AABB2 GetRunUpgradeTileBounds( std::size_t index, std::size_t columns, Vec2 const& firstTileTopLeft, float tileSize, float stride )
{
	float const left = firstTileTopLeft.x + static_cast< float >( index % columns ) * stride;
	float const top = firstTileTopLeft.y - static_cast< float >( index / columns ) * stride;
	return AABB2( left, top - tileSize, left + tileSize, top );
}

static std::string WrapRunUpgradeTooltipText( std::string const& text, std::size_t columns, std::size_t maxLines )
{
	if ( columns == 0 || maxLines == 0 )
	{
		return std::string();
	}

	std::vector< std::string > lines;
	std::size_t start = 0;

	while ( start < text.size() && lines.size() < maxLines )
	{
		start = text.find_first_not_of( " \t\r", start );

		if ( start == std::string::npos )
		{
			break;
		}

		std::size_t end = start;
		std::size_t lastSpace = std::string::npos;

		while ( end < text.size() && text[ end ] != '\n' && end - start < columns )
		{
			if ( text[ end ] == ' ' || text[ end ] == '\t' || text[ end ] == '\r' )
			{
				lastSpace = end;
			}

			++end;
		}

		if ( end < text.size() && text[ end ] != '\n' && lastSpace != std::string::npos )
		{
			end = lastSpace;
		}

		std::string line = text.substr( start, end - start );
		std::replace( line.begin(), line.end(), '\t', ' ' );
		std::replace( line.begin(), line.end(), '\r', ' ' );
		std::size_t const lastCharacter = line.find_last_not_of( ' ' );
		line.resize( lastCharacter == std::string::npos ? 0 : lastCharacter + 1 );
		lines.push_back( line );
		start = end + ( end < text.size() && text[ end ] == '\n' ? 1 : 0 );
	}

	if ( !lines.empty() && start != std::string::npos && text.find_first_not_of( " \t\r\n", start ) != std::string::npos )
	{
		std::size_t const dots = std::min( columns, std::size_t( 3 ) );
		lines.back().resize( std::min( lines.back().size(), columns - dots ) );
		lines.back().append( dots, '.' );
	}

	std::string wrapped;

	for ( std::size_t index = 0; index < lines.size(); ++index )
	{
		if ( index > 0 )
		{
			wrapped += '\n';
		}

		wrapped += lines[ index ];
	}

	return wrapped;
}

static void RenderRunUpgradeTooltip( Renderer& renderer, BitmapFont& font, RunUpgradeSystem::AcquiredUpgradeView const& upgrade, AABB2 const& tile, AABB2 const& screen )
{
	float const scale = std::max( screen.GetDimensions().y / 720.f, 0.85f );
	float const margin = 4.f * scale;
	float const padding = 8.f * scale;
	float const gap = 5.f * scale;
	float const titleCellHeight = 14.f * scale;
	float const bodyCellHeight = 12.f * scale;
	float const countCellHeight = 11.f * scale;
	float const aspect = 0.7f;
	float const width = std::min( 260.f * scale, screen.GetDimensions().x - 2.f * margin );
	float const textWidth = width - 2.f * padding;
	float const availableHeight = screen.GetDimensions().y - 2.f * margin;

	if ( textWidth < font.GetTextWidth( titleCellHeight, "M", aspect ) )
	{
		return;
	}

	std::size_t const titleColumns = static_cast< std::size_t >( std::floor( textWidth / font.GetTextWidth( titleCellHeight, "M", aspect ) ) );
	std::size_t const bodyColumns = static_cast< std::size_t >( std::floor( textWidth / font.GetTextWidth( bodyCellHeight, "M", aspect ) ) );
	std::size_t const countColumns = static_cast< std::size_t >( std::floor( textWidth / font.GetTextWidth( countCellHeight, "M", aspect ) ) );
	std::string const acquired = "Acquired x" + std::to_string( upgrade.m_pickCount );
	std::string const count = WrapRunUpgradeTooltipText( acquired, countColumns, acquired.size() );
	float const countHeight = static_cast< float >( 1 + std::count( count.begin(), count.end(), '\n' ) ) * countCellHeight;
	float const textHeight = availableHeight - 2.f * padding - 2.f * gap - countHeight;

	if ( textHeight < titleCellHeight + bodyCellHeight )
	{
		return;
	}

	std::size_t const maxTitleLines = static_cast< std::size_t >( std::max( 1.f, std::floor( textHeight / ( 3.f * titleCellHeight ) ) ) );
	std::string const title = WrapRunUpgradeTooltipText( upgrade.m_option->m_title, titleColumns, maxTitleLines );
	float const titleHeight = static_cast< float >( 1 + std::count( title.begin(), title.end(), '\n' ) ) * titleCellHeight;
	std::size_t const maxBodyLines = static_cast< std::size_t >( std::floor( ( textHeight - titleHeight ) / bodyCellHeight ) );
	std::string const description = WrapRunUpgradeTooltipText( upgrade.m_option->m_description, bodyColumns, maxBodyLines );
	float const bodyHeight = static_cast< float >( 1 + std::count( description.begin(), description.end(), '\n' ) ) * bodyCellHeight;
	float const height = 2.f * padding + titleHeight + bodyHeight + countHeight + 2.f * gap;

	if ( height > availableHeight )
	{
		return;
	}

	float const left = std::clamp( tile.m_mins.x, screen.m_mins.x + margin, screen.m_maxs.x - margin - width );
	float const top = std::clamp( tile.m_mins.y - gap, screen.m_mins.y + margin + height, screen.m_maxs.y - margin );
	AABB2 const panel( left, top - height, left + width, top );
	float const border = std::max( 1.f, scale );
	AABB2 const face( panel.m_mins.x + border, panel.m_mins.y + border, panel.m_maxs.x - border, panel.m_maxs.y - border );
	std::vector< Vertex > vertices;

	AddVertsForAABB2D( vertices, panel, Rgba8( 120, 112, 87 ) );
	AddVertsForAABB2D( vertices, face, Rgba8( 10, 17, 15 ) );
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.BindTexture( nullptr );
	renderer.DrawVertexArray( vertices );
	vertices.clear();

	float const textLeft = left + padding;
	float const textRight = left + width - padding;
	float const titleTop = top - padding;
	float const bodyTop = titleTop - titleHeight - gap;
	float const countTop = bodyTop - bodyHeight - gap;

	font.AddVertsForTextInBox2D( vertices, title, AABB2( textLeft, titleTop - titleHeight, textRight, titleTop ), titleCellHeight, Rgba8( 245, 226, 175 ), aspect, Vec2( 0.f, 1.f ), TextDrawMode::OVERRUN );
	font.AddVertsForTextInBox2D( vertices, description, AABB2( textLeft, bodyTop - bodyHeight, textRight, bodyTop ), bodyCellHeight, Rgba8( 220, 220, 205 ), aspect, Vec2( 0.f, 1.f ), TextDrawMode::OVERRUN );
	font.AddVertsForTextInBox2D( vertices, count, AABB2( textLeft, countTop - countHeight, textRight, countTop ), countCellHeight, Rgba8( 177, 174, 150 ), aspect, Vec2( 0.f, 1.f ), TextDrawMode::OVERRUN );
	renderer.SetSamplerMode( SamplerMode::POINT_CLAMP, ShaderResourceSlot::DIFFUSE );
	renderer.BindTexture( &font.GetTexture() );
	renderer.DrawVertexArray( vertices );
	renderer.SetSamplerMode( SamplerMode::BILINEAR_CLAMP, ShaderResourceSlot::DIFFUSE );
	renderer.BindTexture( nullptr );
}

RunUpgradeHUD::RunUpgradeHUD( RunUpgradeSystem const& upgrades )
	: m_upgrades( upgrades )
{
}

void RunUpgradeHUD::Render() const
{
	if ( !g_engine || !g_engine->m_window || !g_engine->m_render )
	{
		return;
	}

	std::size_t const upgradeCount = m_upgrades.GetAcquiredUpgradeCount();

	if ( upgradeCount == 0 )
	{
		return;
	}

	AABB2 const screen = g_engine->m_window->GetClientBounds();
	Vec2 const size = screen.GetDimensions();

	if ( !std::isfinite( size.x ) || !std::isfinite( size.y ) || size.x <= 0.f || size.y <= 0.f )
	{
		return;
	}

	CombatHUDLayout const layout = GetCombatHUDLayout( screen );
	float const unit = size.y / 720.f;
	float const tileSize = 26.f * unit;
	float const gap = 6.f * unit;
	float const padding = 4.f * unit;
	float const inset = unit;
	float const stride = tileSize + gap;
	float const rightLimit = screen.m_maxs.x - 12.f * unit;
	float const bottomLimit = layout.GetBounds( 0.f, 0.f, 0.f, 158.f ).m_maxs.y + gap;

	float left = screen.m_mins.x + 364.f * layout.m_scale + 12.f * unit;
	float top = screen.m_maxs.y - std::max( 32.f * unit, 32.f );
	float columnsFit = std::floor( ( rightLimit - left - 2.f * padding + gap ) / stride );

	if ( columnsFit < 1.f )
	{
		left = screen.m_mins.x + 12.f * unit;
		top = std::min( top, screen.m_maxs.y - 104.f * layout.m_scale - gap );
		columnsFit = std::floor( ( rightLimit - left - 2.f * padding + gap ) / stride );
	}

	float const rowsFit = std::floor( ( top - bottomLimit - 2.f * padding + gap ) / stride );

	if ( columnsFit < 1.f || rowsFit < 1.f )
	{
		return;
	}

	std::size_t const columns = static_cast< std::size_t >( std::min( static_cast< double >( columnsFit ), static_cast< double >( upgradeCount ) ) );
	std::size_t const maxRows = static_cast< std::size_t >( rowsFit );
	std::size_t const neededRows = 1 + ( upgradeCount - 1 ) / columns;
	std::size_t const rows = std::min( neededRows, maxRows );
	std::size_t const visibleCount = rows < neededRows ? columns * rows : upgradeCount;

	float const backingWidth = 2.f * padding + static_cast< float >( columns ) * stride - gap;
	float const backingHeight = 2.f * padding + static_cast< float >( rows ) * stride - gap;
	Vec2 const firstTileTopLeft( left + padding, top - padding );
	std::vector< Vertex > flatVertices;
	flatVertices.reserve( 6 + 12 * visibleCount );

	AddVertsForAABB2D( flatVertices, AABB2( left, top - backingHeight, left + backingWidth, top ), Rgba8( 10, 17, 15, 220 ) );

	for ( std::size_t index = 0; index < visibleCount; ++index )
	{
		AABB2 const tile = GetRunUpgradeTileBounds( index, columns, firstTileTopLeft, tileSize, stride );
		AABB2 const face( tile.m_mins.x + inset, tile.m_mins.y + inset, tile.m_maxs.x - inset, tile.m_maxs.y - inset );

		AddVertsForAABB2D( flatVertices, tile, Rgba8( 120, 112, 87 ) );
		AddVertsForAABB2D( flatVertices, face, Rgba8( 8, 13, 12 ) );
	}

	Renderer& renderer = *g_engine->m_render;
	renderer.SetSamplerMode( SamplerMode::BILINEAR_CLAMP, ShaderResourceSlot::DIFFUSE );
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.BindTexture( nullptr );
	renderer.DrawVertexArray( flatVertices );
	flatVertices.clear();

	auto const fontEntry = renderer.m_loadedFontsByName.find( "DefaultFont" );
	BitmapFont* font = fontEntry == renderer.m_loadedFontsByName.end() ? nullptr : fontEntry->second;
	bool canHover = font && g_engine->m_input && g_engine->m_window->GetHwnd() && g_engine->m_window->HasFocus()
		&& ( !ImGui::GetCurrentContext() || !ImGui::GetIO().WantCaptureMouse );
	Vec2 cursor;

	if ( canHover )
	{
		Vec2 const uv = g_engine->m_window->GetNormalizedMouseUV();
		canHover = std::isfinite( uv.x ) && std::isfinite( uv.y ) && uv.x >= 0.f && uv.x <= 1.f && uv.y >= 0.f && uv.y <= 1.f;

		if ( canHover )
		{
			cursor = screen.GetPointAtUV( uv );
		}
	}

	RunUpgradeSystem::AcquiredUpgradeView hoveredUpgrade;
	AABB2 hoveredTile;
	bool hasHoveredUpgrade = false;
	std::vector< Vertex > iconVertices;
	iconVertices.reserve( 6 );
	std::vector< Vertex > textVertices;

	for ( std::size_t index = 0; index < visibleCount; ++index )
	{
		RunUpgradeSystem::AcquiredUpgradeView const upgrade = m_upgrades.GetAcquiredUpgrade( index );

		if ( !upgrade.m_option )
		{
			continue;
		}

		AABB2 const tile = GetRunUpgradeTileBounds( index, columns, firstTileTopLeft, tileSize, stride );
		AABB2 const iconBounds( tile.m_mins.x + inset, tile.m_mins.y + inset, tile.m_maxs.x - inset, tile.m_maxs.y - inset );

		if ( canHover && tile.IsPointInside( cursor ) )
		{
			hoveredUpgrade = upgrade;
			hoveredTile = tile;
			hasHoveredUpgrade = true;
		}

		if ( !upgrade.m_option->m_iconPath.empty() )
		{
			Texture const* icon = renderer.CreateOrGetTextureFromFile( upgrade.m_option->m_iconPath.c_str() );

			iconVertices.clear();
			AddVertsForAABB2D( iconVertices, iconBounds, Rgba8::WHITE );
			renderer.SetBlendMode( upgrade.m_option->m_useAdditiveIcon ? BlendMode::ADDITIVE : BlendMode::ALPHA );
			renderer.BindTexture( icon );
			renderer.DrawVertexArray( iconVertices );
		}

		if ( font && upgrade.m_pickCount > 1 )
		{
			std::string const count = std::to_string( upgrade.m_pickCount );
			float const countHeight = 10.f * unit;
			float const countAspect = 0.75f;
			float const countPadding = 2.f * unit;
			float const badgeWidth = std::min( iconBounds.GetDimensions().x, font->GetTextWidth( countHeight, count, countAspect ) + 2.f * countPadding );
			AABB2 const badge( iconBounds.m_maxs.x - badgeWidth, iconBounds.m_mins.y, iconBounds.m_maxs.x, iconBounds.m_mins.y + 12.f * unit );
			AABB2 const textBounds( badge.m_mins.x + countPadding, badge.m_mins.y + inset, badge.m_maxs.x - countPadding, badge.m_maxs.y - inset );

			AddVertsForAABB2D( flatVertices, badge, Rgba8( 12, 17, 15, 240 ) );
			font->AddVertsForTextInBox2D( textVertices, count, textBounds, countHeight, Rgba8( 245, 226, 175 ), countAspect );
		}
	}

	renderer.SetBlendMode( BlendMode::ALPHA );

	if ( !flatVertices.empty() )
	{
		renderer.BindTexture( nullptr );
		renderer.DrawVertexArray( flatVertices );
	}

	if ( !textVertices.empty() )
	{
		renderer.BindTexture( &font->GetTexture() );
		renderer.DrawVertexArray( textVertices );
	}

	renderer.BindTexture( nullptr );

	if ( hasHoveredUpgrade )
	{
		RenderRunUpgradeTooltip( renderer, *font, hoveredUpgrade, hoveredTile, screen );
	}
}
