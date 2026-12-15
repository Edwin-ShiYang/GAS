#include "Game/UpgradeCard.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/Input/InputSystem.hpp"
#include "Engine/Renderer/BitmapFont.hpp"
#include "Engine/Renderer/Texture.hpp"

//-----------------------------------------------------------------------------------------------
#include <sstream>
#include <string>
#include <vector>

//-----------------------------------------------------------------------------------------------
static std::string WrapTextToWidth( BitmapFont const& font, std::string const& text, float cellHeight, float cellAspectScale, float maxWidth )
{
	std::vector< std::string > wrappedLines;
	std::istringstream paragraphStream( text );
	std::string paragraph;

	while ( std::getline( paragraphStream, paragraph ) )
	{
		std::istringstream wordStream( paragraph );
		std::string currentLine;
		std::string word;

		while ( wordStream >> word )
		{
			std::string candidateLine = currentLine.empty() ? word : currentLine + " " + word;

			if ( !currentLine.empty() && font.GetTextWidth( cellHeight, candidateLine, cellAspectScale ) > maxWidth )
			{
				wrappedLines.push_back( currentLine );
				currentLine = word;
			}
			else
			{
				currentLine = candidateLine;
			}
		}

		wrappedLines.push_back( currentLine );
	}

	std::string wrappedText;

	for ( int lineIndex = 0; lineIndex < static_cast< int >( wrappedLines.size() ); ++lineIndex )
	{
		if ( lineIndex > 0 )
		{
			wrappedText += '\n';
		}

		wrappedText += wrappedLines [ lineIndex ];
	}

	return wrappedText;
}

//-----------------------------------------------------------------------------------------------
UpgradeCard::UpgradeCard( UpgradeOption const& option )
	: m_option( option )
{
}

//-----------------------------------------------------------------------------------------------
void UpgradeCard::Update( Vec2 const& cursorPosition )
{
	m_isHovered = m_bounds.IsPointInside( cursorPosition );
	m_wasClicked = m_isHovered && g_engine->m_input->WasKeyJustPressed( KEYCODE_LEFT_MOUSE );
}

//-----------------------------------------------------------------------------------------------
void UpgradeCard::Render() const
{
	std::vector< Vertex > verts;

	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->SetSamplerMode( SamplerMode::POINT_CLAMP, ShaderResourceSlot::DIFFUSE );

	Texture* frameTexture = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/UI_AbilityCard_Frame.png" );

	AddVertsForAABB2D( verts, m_bounds, Rgba8::WHITE, AABB2::ZERO_TO_ONE );
	g_engine->m_render->BindTexture( frameTexture );
	g_engine->m_render->DrawVertexArray( verts );

	if ( m_isHovered )
	{
		verts.clear();

		Texture* hoverTexture = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/UI_AbilityCard_HoverGlow.png" );

		AddVertsForAABB2D( verts, m_bounds, Rgba8::WHITE, AABB2::ZERO_TO_ONE );
		g_engine->m_render->BindTexture( hoverTexture );
		g_engine->m_render->DrawVertexArray( verts );
	}

	AABB2 iconArea( m_bounds.GetPointAtUV( Vec2( 0.18f, 0.43f ) ), m_bounds.GetPointAtUV( Vec2( 0.82f, 0.86f ) ) );

	Texture* iconTexture = g_engine->m_render->CreateOrGetTextureFromFile( m_option.m_iconPath.c_str() );

	IntVec2 const textureDimensions = iconTexture->GetDimensions();
	float const iconAspect = static_cast< float >( textureDimensions.x ) / static_cast< float >( textureDimensions.y );

	Vec2 iconSize = iconArea.GetDimensions();

	if ( iconSize.x > iconSize.y * iconAspect )
	{
		iconSize.x = iconSize.y * iconAspect;
	}
	else
	{
		iconSize.y = iconSize.x / iconAspect;
	}

	iconSize *= 0.8f;

	Vec2 const iconCenter = iconArea.GetCenter();
	AABB2 iconBounds( iconCenter - iconSize * 0.5f, iconCenter + iconSize * 0.5f );

	verts.clear();
	AddVertsForAABB2D( verts, iconBounds, Rgba8::WHITE, AABB2::ZERO_TO_ONE );

	g_engine->m_render->SetBlendMode( m_option.m_useAdditiveIcon ? BlendMode::ADDITIVE : BlendMode::ALPHA );
	g_engine->m_render->SetSamplerMode( SamplerMode::BILINEAR_CLAMP, ShaderResourceSlot::DIFFUSE );
	g_engine->m_render->BindTexture( iconTexture );
	g_engine->m_render->DrawVertexArray( verts );

	// Restore text rendering states.
	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->SetSamplerMode( SamplerMode::POINT_CLAMP, ShaderResourceSlot::DIFFUSE );

	BitmapFont* font = g_engine->m_render->m_loadedFontsByName [ "DefaultFont" ];

	// Title.
	AABB2 titleBounds( m_bounds.GetPointAtUV( Vec2( 0.04f, 0.28f ) ), m_bounds.GetPointAtUV( Vec2( 0.96f, 0.42f ) ) );

	verts.clear();

	font->AddVertsForTextInBox2D( verts, m_option.m_title, titleBounds, 30.f, Rgba8( 245, 226, 175 ), 0.62f, Vec2( 0.5f, 0.5f ), TextDrawMode::OVERRUN );
	g_engine->m_render->BindTexture( &font->GetTexture() );
	g_engine->m_render->DrawVertexArray( verts );

	// Description.
	AABB2 descriptionBounds( m_bounds.GetPointAtUV( Vec2( 0.17f, 0.11f ) ), m_bounds.GetPointAtUV( Vec2( 0.83f, 0.30f ) ) );

	float const descriptionCellAspect = 0.75f;
	float const fittingCellHeight = descriptionBounds.GetDimensions().x / ( 15.f * descriptionCellAspect );
	float const descriptionCellHeight = fittingCellHeight < 22.f ? fittingCellHeight : 22.f;
	std::string wrappedDescription = WrapTextToWidth( *font, m_option.m_description, descriptionCellHeight, descriptionCellAspect, descriptionBounds.GetDimensions().x );

	verts.clear();

	font->AddVertsForTextInBox2D( verts, wrappedDescription, descriptionBounds, descriptionCellHeight, Rgba8( 220, 220, 205 ), descriptionCellAspect, Vec2( 0.5f, 0.5f ), TextDrawMode::SHRINK_TO_FIT );
	g_engine->m_render->BindTexture( &font->GetTexture() );
	g_engine->m_render->DrawVertexArray( verts );

	g_engine->m_render->BindTexture( nullptr );
}

//-----------------------------------------------------------------------------------------------
void UpgradeCard::SetBounds( AABB2 const& bounds )
{
	m_bounds = bounds;
}

//-----------------------------------------------------------------------------------------------
bool UpgradeCard::IsHovered() const
{
	return m_isHovered;
}

//-----------------------------------------------------------------------------------------------
bool UpgradeCard::WasClicked() const
{
	return m_wasClicked;
}

//-----------------------------------------------------------------------------------------------
UpgradeOption const& UpgradeCard::GetOption() const
{
	return m_option;
}