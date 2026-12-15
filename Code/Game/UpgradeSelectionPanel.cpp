#include "Game/UpgradeSelectionPanel.hpp"

#include "Engine/Core/Engine.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/Input/InputSystem.hpp"
#include "Engine/Renderer/BitmapFont.hpp"
#include "Engine/Renderer/Texture.hpp"

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::Update( Vec2 const& cursorPosition )
{
	m_rerollHovered = m_rerollBounds.IsPointInside( cursorPosition );
	if ( m_rerollHovered && m_rerollEnabled && !HasSelection() && g_engine->m_input->WasKeyJustPressed( KEYCODE_LEFT_MOUSE ) )
	{
		m_rerollRequested = true;
	}

	for ( int cardIndex = 0; cardIndex < static_cast< int >( m_cards.size() ); ++cardIndex )
	{
		m_cards [ cardIndex ].Update( cursorPosition );

		if ( !m_rerollRequested && m_cards [ cardIndex ].WasClicked() )
		{
			m_selectedCardIndex = cardIndex;
		}
	}
}

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::Render() const
{
	std::vector< Vertex > verts;

	AddVertsForAABB2D( verts, m_bounds, Rgba8( 4, 10, 8, 185 ) );
	g_engine->m_render->BindTexture( nullptr );
	g_engine->m_render->DrawVertexArray( verts );

	Vec2 dimensions = m_bounds.GetDimensions();

	AABB2 dividerBounds( m_bounds.m_mins.x + dimensions.x * 0.25f, m_bounds.m_mins.y + dimensions.y * 0.77f, m_bounds.m_maxs.x - dimensions.x * 0.25f, m_bounds.m_mins.y + dimensions.y * 0.88f );
	Texture* dividerTexture = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/UI_AbilitySelection_Divider.png" );

	verts.clear();
	AddVertsForAABB2D( verts, dividerBounds, Rgba8::WHITE, AABB2::ZERO_TO_ONE );
	g_engine->m_render->BindTexture( dividerTexture );
	g_engine->m_render->DrawVertexArray( verts );

	AABB2 titleBounds( m_bounds.m_mins.x + dimensions.x * 0.20f, m_bounds.m_mins.y + dimensions.y * 0.84f, m_bounds.m_maxs.x - dimensions.x * 0.20f, m_bounds.m_mins.y + dimensions.y * 0.96f );
	auto const fontEntry = g_engine->m_render->m_loadedFontsByName.find( "DefaultFont" );
	BitmapFont* const font = fontEntry == g_engine->m_render->m_loadedFontsByName.end() ? nullptr : fontEntry->second;
	if ( font )
	{
		verts.clear();
		font->AddVertsForTextInBox2D( verts, m_title, titleBounds, 42.f, Rgba8( 232, 214, 166 ), 1.f, Vec2( 0.5f, 0.5f ), TextDrawMode::SHRINK_TO_FIT );
		g_engine->m_render->BindTexture( &font->GetTexture() );
		g_engine->m_render->DrawVertexArray( verts );

		for ( UpgradeCard const& card : m_cards )
		{
			card.Render();
		}
	}

	Rgba8 borderColor( 151, 125, 78 );
	Rgba8 faceColor( 16, 23, 18 );
	Rgba8 textColor( 232, 214, 166 );
	if ( !m_rerollEnabled )
	{
		borderColor = Rgba8( 94, 86, 64 );
		faceColor = Rgba8( 14, 18, 16 );
		textColor = Rgba8( 172, 161, 132 );
	}
	else if ( m_rerollHovered )
	{
		borderColor = Rgba8( 235, 190, 125 );
		faceColor = Rgba8( 44, 37, 24 );
		textColor = Rgba8( 255, 235, 181 );
	}

	float const borderWidth = dimensions.y * 0.0024f;
	AABB2 faceBounds = m_rerollBounds;
	faceBounds.SetPadding( borderWidth, borderWidth );
	verts.clear();
	AddVertsForAABB2D( verts, m_rerollBounds, borderColor );
	AddVertsForAABB2D( verts, faceBounds, faceColor );
	g_engine->m_render->BindTexture( nullptr );
	g_engine->m_render->DrawVertexArray( verts );

	if ( font )
	{
		std::string const label = "REROLL (" + std::to_string( m_rerollsRemaining ) + ")";
		verts.clear();
		font->AddVertsForTextInBox2D( verts, label, faceBounds, dimensions.y * 0.028f, textColor, 0.8f, Vec2( 0.5f, 0.5f ), TextDrawMode::SHRINK_TO_FIT );
		if ( !m_rerollEnabled && m_rerollHovered && !m_rerollReason.empty() )
		{
			AABB2 const reasonBounds( m_bounds.GetPointAtUV( Vec2( 0.615f, 0.075f ) ), m_bounds.GetPointAtUV( Vec2( 0.975f, 0.115f ) ) );
			font->AddVertsForTextInBox2D( verts, m_rerollReason, reasonBounds, dimensions.y * 0.02f, textColor, 0.8f, Vec2( 0.f, 0.5f ), TextDrawMode::SHRINK_TO_FIT );
		}
		g_engine->m_render->BindTexture( &font->GetTexture() );
		g_engine->m_render->DrawVertexArray( verts );
	}

	g_engine->m_render->BindTexture( nullptr );
}

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::SetBounds( AABB2 const& bounds )
{
	m_bounds = bounds;
	m_rerollBounds = AABB2( m_bounds.GetPointAtUV( Vec2( 0.4f, 0.075f ) ), m_bounds.GetPointAtUV( Vec2( 0.6f, 0.115f ) ) );
	UpdateCardBounds();
}

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::SetTitle( std::string const& title )
{
	m_title = title;
}

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::SetOptions( std::vector< UpgradeOption > const& options )
{
	std::vector< UpgradeCard > cards;
	cards.reserve( options.size() );

	for ( UpgradeOption const& option : options )
	{
		cards.emplace_back( option );
	}

	m_cards.swap( cards );
	ClearSelection();
	UpdateCardBounds();
}

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::SetRerollState( int remaining, bool enabled, std::string const& reason )
{
	m_rerollsRemaining = remaining;
	m_rerollEnabled = enabled;
	m_rerollReason = reason;
}

void UpgradeSelectionPanel::ClearSelection()
{
	m_selectedCardIndex = -1;
	m_rerollHovered = false;
	m_rerollRequested = false;
}

//-----------------------------------------------------------------------------------------------
bool UpgradeSelectionPanel::HasSelection() const
{
	return m_selectedCardIndex >= 0 && m_selectedCardIndex < static_cast< int >( m_cards.size() );
}

//-----------------------------------------------------------------------------------------------
bool UpgradeSelectionPanel::WasRerollRequested() const
{
	return m_rerollRequested;
}

UpgradeOption const* UpgradeSelectionPanel::GetSelectedOption() const
{
	if ( !HasSelection() )
	{
		return nullptr;
	}

	return &m_cards [ m_selectedCardIndex ].GetOption();
}

//-----------------------------------------------------------------------------------------------
void UpgradeSelectionPanel::UpdateCardBounds()
{
	if ( m_cards.empty() )
	{
		return;
	}

	Vec2 dimensions = m_bounds.GetDimensions();

	float cardCount = static_cast< float >( m_cards.size() );
	float spacing = dimensions.x * 0.015f;
	float availableWidth = dimensions.x * 0.90f;
	float cardWidth = ( availableWidth - spacing * ( cardCount - 1.f ) ) / cardCount;
	float maxCardWidth = dimensions.x * 0.20f;

	if ( cardWidth > maxCardWidth )
	{
		cardWidth = maxCardWidth;
	}

	float cardHeight = dimensions.y * 0.60f;
	float totalWidth = cardWidth * cardCount + spacing * ( cardCount - 1.f );
	float startX     = m_bounds.GetCenter().x - totalWidth * 0.5f;
	float cardMinY   = m_bounds.m_mins.y + dimensions.y * 0.12f;

	for ( int cardIndex = 0; cardIndex < static_cast< int >( m_cards.size() ); ++cardIndex )
	{
		float cardMinX = startX + static_cast< float >( cardIndex ) * ( cardWidth + spacing );
		m_cards [ cardIndex ].SetBounds( AABB2( cardMinX, cardMinY, cardMinX + cardWidth, cardMinY + cardHeight ) );
	}
}