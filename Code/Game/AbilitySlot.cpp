#include "Game/AbilitySlot.hpp"
#include "Game/CombatHUDLayout.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Input/InputSystem.hpp"
#include "Engine/Core/StringUtils.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/Renderer/BitmapFont.hpp"

#include <cmath>
#include <vector>

//-----------------------------------------------------------------------------------------------
namespace
{
	std::string GetAbilityKeyLabel( unsigned char keyCode )
	{
		if ( keyCode == 0 )
		{
			return "--";
		}

		if ( ( keyCode >= '0' && keyCode <= '9' ) || ( keyCode >= 'A' && keyCode <= 'Z' ) )
		{
			return std::string( 1, static_cast< char >( keyCode ) );
		}

		if ( keyCode == KEYCODE_SPACE )
		{
			return "SPACE";
		}

		if ( keyCode >= KEYCODE_F1 && keyCode <= KEYCODE_F11 )
		{
			return "F" + std::to_string( static_cast< int >( keyCode - KEYCODE_F1 ) + 1 );
		}

		return "KEY " + std::to_string( static_cast< int >( keyCode ) );
	}


	void DrawSlotBox( std::vector< Vertex >& vertices, AABB2 const& bounds, Rgba8 const& color, Texture const* texture = nullptr )
	{
		vertices.clear();

		AddVertsForAABB2D( vertices, bounds, color, AABB2::ZERO_TO_ONE );

		g_engine->m_render->BindTexture( texture );
		g_engine->m_render->DrawVertexArray( vertices );
	}
}

//-----------------------------------------------------------------------------------------------
AbilitySlot::AbilitySlot( int slotIndex )
	: m_slotIndex( slotIndex )
{
}

//-----------------------------------------------------------------------------------------------
void AbilitySlot::UpdateBinding( std::array< PlayerAbilityBinding, PLAYER_ABILITY_SLOT_COUNT > const& bindings )
{
	if ( m_slotIndex < 0 || m_slotIndex >= PLAYER_ABILITY_SLOT_COUNT )
	{
		return;
	}

	PlayerAbilityBinding const& binding = bindings [ m_slotIndex ];

	if ( m_keyCode == binding.m_keyCode && m_abilityTag == binding.m_abilityTag && m_displayName == binding.m_displayName && m_iconPath == binding.m_iconPath )
	{
		return;
	}

	m_keyCode = binding.m_keyCode;
	m_abilityTag = binding.m_abilityTag;
	m_keyLabel = GetAbilityKeyLabel( m_keyCode );
	m_displayName = binding.m_displayName;
	m_iconPath = binding.m_iconPath;

	m_isUnlocked = false;
	m_isOnCooldown = false;
	m_hasCooldownTime = false;
	m_cooldownRemainingSeconds = 0.f;
}


//-----------------------------------------------------------------------------------------------
void AbilitySlot::UpdateFromAbilitySystem( AbilitySystemComponent const* asc )
{
	m_isUnlocked = false;
	m_isOnCooldown = false;
	m_hasCooldownTime = false;
	m_cooldownRemainingSeconds = 0.f;

	if ( !asc || !m_abilityTag.IsValid() )
	{
		return;
	}

	GameplayAbilityDefinition const* definition = nullptr;

	for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
	{
		if ( spec.m_definition && spec.m_definition->m_tag == m_abilityTag )
		{
			definition = spec.m_definition;
			break;
		}
	}

	if ( !definition )
	{
		return;
	}

	m_isUnlocked = true;

	GameplayTag const cooldownTag = definition->m_cooldownTag;
	m_isOnCooldown = cooldownTag.IsValid() && asc->HasTag( cooldownTag );

	if ( !m_isOnCooldown )
	{
		return;
	}

	bool allTimesKnown = true;
	int matchingGrantCount = 0;
	float longestRemaining = 0.f;

	for ( GameplayEffect const& effect : asc->GetActiveGameplayEffects() )
	{
		bool const instanceGrantsTag = effect.m_tag == cooldownTag;
		bool const definitionGrantsTag = effect.m_definition && effect.m_definition->m_grantedTag == cooldownTag;

		if ( !instanceGrantsTag && !definitionGrantsTag )
		{
			continue;
		}

		matchingGrantCount += static_cast< int >( instanceGrantsTag ) + static_cast< int >( definitionGrantsTag );

		if ( !effect.m_definition || effect.m_definition->m_durationPolicy != GameplayEffectDurationPolicy::Duration || !std::isfinite( effect.m_duration ) || !std::isfinite( effect.m_elapsedSeconds ) || effect.m_duration < 0.f || effect.m_elapsedSeconds < 0.f )
		{
			allTimesKnown = false;
			continue;
		}

		GameplayEffectStackingExpirationPolicy const expirationPolicy = effect.m_definition->m_stackExpirationPolicy;

		if ( expirationPolicy == GameplayEffectStackingExpirationPolicy::RefreshDuration )
		{
			allTimesKnown = false;
			continue;
		}

		float remaining = effect.m_duration - effect.m_elapsedSeconds;

		if ( remaining < 0.f )
		{
			remaining = 0.f;
		}

		if ( expirationPolicy == GameplayEffectStackingExpirationPolicy::RemoveSingleStackAndRefreshDuration && effect.m_stackCount > 1 )
		{
			remaining += effect.m_duration * static_cast< float >( effect.m_stackCount - 1 );
		}

		if ( !std::isfinite( remaining ) )
		{
			allTimesKnown = false;
			continue;
		}

		if ( remaining > longestRemaining )
		{
			longestRemaining = remaining;
		}
	}

	auto const& ownedTags = asc->GetOwnedTags();
	auto const tagCount = ownedTags.find( cooldownTag );

	if ( !allTimesKnown || matchingGrantCount == 0 || tagCount == ownedTags.end() || tagCount->second != matchingGrantCount )
	{
		return;
	}

	m_hasCooldownTime = true;
	m_cooldownRemainingSeconds = longestRemaining;
}

//-----------------------------------------------------------------------------------------------
void AbilitySlot::Render() const
{
	if ( m_slotIndex < 0 || m_slotIndex >= CombatHUDLayout::SLOT_COUNT )
	{
		return;
	}

	CombatHUDLayout const layout = GetCombatHUDLayout( g_engine->m_window->GetClientBounds() );
	auto const fontEntry = g_engine->m_render->m_loadedFontsByName.find( "DefaultFont" );

	if ( layout.m_scale <= 0.f || fontEntry == g_engine->m_render->m_loadedFontsByName.end() || !fontEntry->second )
	{
		return;
	}

	BitmapFont* font = fontEntry->second;
	float const s = layout.m_scale;

	AABB2 const bounds = layout.GetSlotBounds( m_slotIndex );

	float const x = bounds.m_mins.x;
	float const y = bounds.m_mins.y;

	AABB2 const iconBounds( x + 7.f * s, y + 7.f * s, x + 65.f * s, y + 65.f * s );
	AABB2 const keyBounds( x + 25.f * s, y + 76.f * s, x + 47.f * s, y + 98.f * s );

	std::vector< Vertex > vertices;
	vertices.reserve( 96 );

	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->SetSamplerMode( SamplerMode::BILINEAR_CLAMP, ShaderResourceSlot::DIFFUSE );

	DrawSlotBox( vertices, iconBounds, Rgba8( 8, 13, 12, 255 ) );

	if ( m_isUnlocked && !m_iconPath.empty() )
	{
		Texture* icon = g_engine->m_render->CreateOrGetTextureFromFile( m_iconPath.c_str() );

		DrawSlotBox( vertices, iconBounds, Rgba8::WHITE, icon );
	}
	else if ( !m_isUnlocked && m_abilityTag.IsValid() )
	{
		Texture* lock = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/ICON_DarkFantasy_Map_Lock_Underlay.png" );

		DrawSlotBox( vertices, iconBounds, Rgba8( 130, 140, 135 ), lock );
	}

	if ( m_isUnlocked && m_isOnCooldown )
	{
		DrawSlotBox( vertices, iconBounds, Rgba8( 0, 0, 0, 175 ) );
	}

	Texture* frame = g_engine->m_render->CreateOrGetTextureFromFile( "Data/UI/SPR_DarkFantasy_Frame_Box_Medium_16.png" );

	DrawSlotBox( vertices, bounds, m_isUnlocked ? Rgba8::WHITE : Rgba8( 130, 135, 130 ), frame );
	DrawSlotBox( vertices, keyBounds, Rgba8( 12, 17, 15, 220 ) );

	vertices.clear();

	font->AddVertsForTextInBox2D( vertices, m_keyLabel, keyBounds, 18.f * s, m_isUnlocked ? Rgba8( 242, 235, 212 ) : Rgba8( 170, 178, 170 ), 0.8f );

	if ( m_isUnlocked && m_isOnCooldown )
	{
		std::string const text = m_hasCooldownTime ? Stringf( "%.1f", std::ceil( static_cast< double >( m_cooldownRemainingSeconds ) * 10.0 ) / 10.0 ) : "CD";

		font->AddVertsForTextInBox2D( vertices, text, iconBounds, 25.f * s, Rgba8::WHITE, 0.8f );
	}

	g_engine->m_render->BindTexture( &font->GetTexture() );
	g_engine->m_render->DrawVertexArray( vertices );
	g_engine->m_render->BindTexture( nullptr );
}
