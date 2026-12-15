#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/GameDebugTools.hpp"

#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/Equipment.hpp"
#include "Game/Game.hpp"
#include "Game/PlayerController.hpp"
#include "Game/Projectile.hpp"
#include "Game/StaticMeshDefinition.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/UpgradeOption.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AttributeSet.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayAbilitySpec.hpp"
#include "Engine/AbilitySystem/GameplayAttribute.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayModifierDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Animation/AnimationSequence.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Model/ModelAssets.hpp"

#include "ThirdParty/imGUI/imgui.h"
#include "ThirdParty/imGUI/imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
	constexpr ImGuiTableFlags DEBUG_TABLE_FLAGS = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;
	constexpr ImGuiTableFlags GAS_BROWSER_TABLE_FLAGS = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;

	bool CanSpawnDebugEnemy( Game const& game )
	{
		if ( game.GetCurrentState() != GameState::Playing )
		{
			return false;
		}

		Character const* player = game.m_playerCharacer;
		if ( !player || std::find( game.m_actors.begin(), game.m_actors.end(), player ) == game.m_actors.end() ||
			game.GetActorByHandle( player->m_handle ) != player || player->IsDead() || player->HasStartedDeath() )
		{
			return false;
		}

		AbilitySystemComponent const* asc = player->GetAbilitySystemComponent();
		if ( !asc || !player->GetAttributeSet() )
		{
			return false;
		}

		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f && !asc->HasTag( GameplayTagManager::Get().RequestTag( "State.Dead" ) );
	}

	bool IsLivingDebugEnemy( Game const& game, Character const* enemy, GameplayTag const& enemyTag )
	{
		if ( !enemy || enemy == game.m_playerCharacer ||
			std::find( game.m_actors.begin(), game.m_actors.end(), enemy ) == game.m_actors.end() ||
			game.GetActorByHandle( enemy->m_handle ) != enemy || enemy->IsDead() || enemy->HasStartedDeath() )
		{
			return false;
		}

		AbilitySystemComponent const* asc = enemy->GetAbilitySystemComponent();
		AttributeSet const* attributes = asc ? asc->m_attributeSet : nullptr;
		if ( !asc || !attributes || !enemyTag.IsValid() || !asc->HasTag( enemyTag ) ||
			attributes->m_attributes.find( GameAttributes::Health ) == attributes->m_attributes.end() )
		{
			return false;
		}

		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f;
	}

	bool IsEnemyDefinition( CharacterDefinition const* definition, GameplayTag const& enemyTag )
	{
		return enemyTag.IsValid() && definition && definition->m_factionTag == enemyTag;
	}

	struct AbilityDebugInfo
	{
		bool m_isActive = false;
		bool m_hasCooldownTag = false;
		bool m_infiniteCooldown = false;
		bool m_unknownCooldown = false;
		float m_cooldownRemaining = 0.f;
		std::string m_blockReasons;
	};

	AbilityDebugInfo GetAbilityDebugInfo( AbilitySystemComponent const& asc, GameplayAbilitySpec const& spec )
	{
		AbilityDebugInfo info;
		auto addReason = [ &info ] ( std::string const& reason )
			{
				if ( !info.m_blockReasons.empty() )
				{
					info.m_blockReasons += '\n';
				}
				info.m_blockReasons += reason;
			};

		GameplayAbilityDefinition const* definition = spec.m_definition;
		if ( !definition )
		{
			addReason( "Missing ability definition" );
			return info;
		}

		GameplayAbility const* ability = spec.m_instance;
		info.m_isActive = ability && ability->m_isActive;
		if ( !ability )
		{
			addReason( "Missing ability instance" );
		}
		else
		{
			if ( info.m_isActive )
			{
				addReason( "Already executing" );
			}
			if ( !ability->m_ownerASC || !ability->m_ownerASC->GetOwner() )
			{
				addReason( "Missing ability owner" );
			}
			if ( ability->m_tag != definition->m_tag )
			{
				addReason( "Ability instance tag does not match definition" );
			}
		}

		GameplayTagManager const& tagManager = GameplayTagManager::Get();
		for ( GameplayAbilitySpec const& otherSpec : asc.m_grantedAbilitySpecs )
		{
			GameplayAbility const* otherAbility = otherSpec.m_instance;
			if ( otherAbility && otherAbility != ability && otherAbility->m_isActive )
			{
				std::string const name = otherAbility->m_tag.IsValid() ? tagManager.GetTagName( otherAbility->m_tag ) : "<unnamed ability>";
				addReason( "Other ability executing: " + name );
			}
		}

		for ( GameplayTag const& blockedTag : definition->m_activationBlockedTags )
		{
			if ( asc.HasTag( blockedTag ) )
			{
				addReason( "Blocked by tag: " + tagManager.GetTagName( blockedTag ) );
			}
		}

		GameplayTag const cooldownTag = definition->m_cooldownTag;
		info.m_hasCooldownTag = cooldownTag.IsValid() && asc.HasTag( cooldownTag );
		if ( info.m_hasCooldownTag )
		{
			addReason( "Cooldown tag: " + tagManager.GetTagName( cooldownTag ) );
			int matchingGrantCount = 0;
			for ( GameplayEffect const& effect : asc.GetActiveGameplayEffects() )
			{
				bool const instanceGrantsTag = effect.m_tag == cooldownTag;
				bool const definitionGrantsTag = effect.m_definition && effect.m_definition->m_grantedTag == cooldownTag;
				if ( !instanceGrantsTag && !definitionGrantsTag )
				{
					continue;
				}

				matchingGrantCount += static_cast< int >( instanceGrantsTag ) + static_cast< int >( definitionGrantsTag );
				if ( !effect.m_definition )
				{
					info.m_unknownCooldown = true;
				}
				else if ( effect.m_definition->m_durationPolicy == GameplayEffectDurationPolicy::Infinite )
				{
					info.m_infiniteCooldown = true;
				}
				else if ( effect.m_definition->m_durationPolicy == GameplayEffectDurationPolicy::Duration )
				{
					GameplayEffectStackingExpirationPolicy const expirationPolicy = effect.m_definition->m_stackExpirationPolicy;
					if ( expirationPolicy == GameplayEffectStackingExpirationPolicy::RefreshDuration )
					{
						info.m_infiniteCooldown = true;
					}
					float remaining = Math::Max( effect.m_duration - effect.m_elapsedSeconds, 0.f );
					if ( expirationPolicy == GameplayEffectStackingExpirationPolicy::RemoveSingleStackAndRefreshDuration && effect.m_stackCount > 1 )
					{
						remaining += Math::Max( effect.m_duration, 0.f ) * static_cast< float >( effect.m_stackCount - 1 );
					}
					info.m_cooldownRemaining = Math::Max( info.m_cooldownRemaining, remaining );
				}
				else
				{
					info.m_unknownCooldown = true;
				}
			}

			auto const tagCount = asc.GetOwnedTags().find( cooldownTag );
			if ( matchingGrantCount == 0 || ( tagCount != asc.GetOwnedTags().end() && tagCount->second != matchingGrantCount ) )
			{
				info.m_unknownCooldown = true;
			}
		}

		return info;
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DetachSession()
{
	m_selectedDebugActor = ActorHandle::INVALID;
	m_selectedUpgradeID.clear();
	m_upgradeError.clear();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::Draw( Game* game, bool isOpen )
{
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 12.f, 12.f ) );
	ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 6.f, 4.f ) );
	ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( 8.f, 6.f ) );
	ImGui::PushStyleVar( ImGuiStyleVar_CellPadding, ImVec2( 6.f, 4.f ) );

	DrawDockSpace( isOpen );

	if ( isOpen )
	{
		if ( game && m_showActors )
		{
			DrawActorBrowser( *game );
		}

		if ( game && m_showInspector )
		{
			Actor* selectedActor = game->GetActorByHandle( m_selectedDebugActor );
			DrawActorInspector( dynamic_cast< Character* >( selectedActor ) );
		}

		if ( game && m_showWaveManager )
		{
			DrawWaveMannagerPanel( *game );
		}

		if ( game && m_showUpgradeCards )
		{
			DrawUpgradeCards( *game );
		}

		DrawGASBrowser();

		if ( m_showHelp )
		{
			DrawHelpPanel();
		}
	}

	ImGui::PopStyleVar( 4 );
}

//-----------------------------------------------------------------------------------------------
static void DrawToolbarMetricValue( ImDrawList& drawList, ImVec2 const& position, float width, ImU32 color, char const* text, bool alignRight = true )
{
	if ( ImGui::CalcTextSize( text ).x > width )
	{
		text = "...";
	}

	float const textWidth = ImGui::CalcTextSize( text ).x;
	float const textOffset = alignRight ? width - textWidth : 0.f;
	drawList.AddText( ImVec2( position.x + textOffset, position.y ), color, text );
}

//-----------------------------------------------------------------------------------------------
struct ToolbarMetricsLayout
{
	float m_frameRateWidth;
	float m_frameRateLabelX;
	float m_frameTimeX;
	float m_frameTimeY;
	float m_frameTimeWidth;
	float m_frameTimeLabelX;
	float m_actorLabelX;
	float m_actorY;
	float m_actorCountX;
	float m_actorCountWidth;
	float m_width;
	float m_height;
};

//-----------------------------------------------------------------------------------------------
static ToolbarMetricsLayout GetToolbarMetricsLayout()
{
	constexpr float labelGap  = 5.f;
	constexpr float metricGap = 12.f;

	float const frameRateWidth  = ImGui::CalcTextSize( "0000" ).x;
	float const frameTimeWidth  = ImGui::CalcTextSize( "000.00" ).x;
	float const actorCountWidth = ImGui::CalcTextSize( "0000" ).x;
	float const frameRateSpan   = frameRateWidth + labelGap + ImGui::CalcTextSize( "FPS" ).x;
	float const frameTimeSpan   = frameTimeWidth + labelGap + ImGui::CalcTextSize( "ms" ).x;
	float const actorSpan       = ImGui::CalcTextSize( "Actors" ).x + labelGap + actorCountWidth;
	float const inlineWidth     = frameRateSpan + metricGap + frameTimeSpan + metricGap + actorSpan;

	ImGuiStyle const& style = ImGui::GetStyle();
	float const popupInsets = 2.f * ( style.WindowPadding.x + style.DisplaySafeAreaPadding.x + style.PopupBorderSize );
	bool const stackMetrics = inlineWidth + popupInsets > ImGui::GetMainViewport()->Size.x;
	float const rowSpacing  = stackMetrics ? ImGui::GetTextLineHeightWithSpacing() : 0.f;

	ToolbarMetricsLayout layout;
	layout.m_frameRateWidth  = frameRateWidth;
	layout.m_frameRateLabelX = frameRateWidth + labelGap;
	layout.m_frameTimeX      = stackMetrics ? 0.f : frameRateSpan + metricGap;
	layout.m_frameTimeY      = rowSpacing;
	layout.m_frameTimeWidth  = frameTimeWidth;
	layout.m_frameTimeLabelX = layout.m_frameTimeX + frameTimeWidth + labelGap;
	layout.m_actorLabelX     = stackMetrics ? 0.f : layout.m_frameTimeX + frameTimeSpan + metricGap;
	layout.m_actorY          = rowSpacing * 2.f;
	layout.m_actorCountX     = layout.m_actorLabelX + actorSpan - actorCountWidth;
	layout.m_actorCountWidth = actorCountWidth;
	layout.m_width           = stackMetrics ? std::max( { frameRateSpan, frameTimeSpan, actorSpan } ) : inlineWidth;
	layout.m_height          = ImGui::GetFrameHeight() + layout.m_actorY;
	return layout;
}

//-----------------------------------------------------------------------------------------------
float GameDebugTools::GetToolbarMetricsWidth() const
{
	return GetToolbarMetricsLayout().m_width;
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawToolbarMetrics( Game const* game )
{
	float frameRate                 = 0.f;
	float frameMilliseconds         = 0.f;
	int   actorCount                = 0;
	char  frameRateText[32]         = "-";
	char  frameMillisecondsText[32] = "-";
	char  actorCountText[32]        = "-";
	if ( game )
	{
		frameRate         = ImGui::GetIO().Framerate;
		frameMilliseconds = frameRate > 0.f ? 1000.f / frameRate : 0.f;
		actorCount        = GetAliveActorCount( game->m_actors );
		ImFormatString( frameRateText, IM_ARRAYSIZE( frameRateText ), "%.0f", frameRate );
		ImFormatString( frameMillisecondsText, IM_ARRAYSIZE( frameMillisecondsText ), "%.2f", frameMilliseconds );
		ImFormatString( actorCountText, IM_ARRAYSIZE( actorCountText ), "%d", actorCount );
	}

	ToolbarMetricsLayout const layout = GetToolbarMetricsLayout();
	ImVec2 const origin               = ImGui::GetCursorScreenPos();
	float const  textY                = origin.y + ( ImGui::GetFrameHeight() - ImGui::GetTextLineHeight() ) * 0.5f;
	ImU32 const  textColor            = ImGui::GetColorU32( ImGuiCol_Text );
	ImU32 const  mutedColor           = ImGui::GetColorU32( IM_COL32( 186, 194, 222, 255 ) );
	ImDrawList&  drawList             = *ImGui::GetWindowDrawList();

	ImGui::Dummy( ImVec2( layout.m_width, layout.m_height ) );
	if ( !ImGui::IsItemVisible() )
	{
		return;
	}
	DrawToolbarMetricValue( drawList, ImVec2( origin.x, textY ), layout.m_frameRateWidth, textColor, frameRateText );
	drawList.AddText( ImVec2( origin.x + layout.m_frameRateLabelX, textY ), mutedColor, "FPS" );
	DrawToolbarMetricValue( drawList, ImVec2( origin.x + layout.m_frameTimeX, textY + layout.m_frameTimeY ), layout.m_frameTimeWidth, textColor, frameMillisecondsText );
	drawList.AddText( ImVec2( origin.x + layout.m_frameTimeLabelX, textY + layout.m_frameTimeY ), mutedColor, "ms" );
	drawList.AddText( ImVec2( origin.x + layout.m_actorLabelX, textY + layout.m_actorY ), mutedColor, "Actors" );
	DrawToolbarMetricValue( drawList, ImVec2( origin.x + layout.m_actorCountX, textY + layout.m_actorY ), layout.m_actorCountWidth, textColor, actorCountText, false );

	if ( game && ImGui::IsItemHovered() && ImGui::BeginTooltip() )
	{
		ImGui::Text( "FPS: %.0f", frameRate );
		ImGui::Text( "Frame: %.2f ms", frameMilliseconds );
		ImGui::Text( "Actors: %d", actorCount );
		ImGui::Text( "ORCA CPU: %.3f ms", game->m_orcaMilliseconds );
		ImGui::Text( "Actors Update CPU: %.3f ms", game->m_actorUpdateMilliseconds );
		ImGui::Text( "Average FPS: %.0f", Clock::GetSystemClock().GetFrameRate() );
		ImGui::Text( "Camera: %s", game->m_cameraMode == CameraMode::TopDown ? "Top Down" : "Free Fly" );
		ImGui::Text( "AI Debug: %s", game->m_showAiDebug ? "Enabled" : "Disabled" );
		ImGui::Text( "Debug Rendering: %s", game->m_showDebugRender ? "Enabled" : "Disabled" );
		ImGui::EndTooltip();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawWaveMannagerPanel( Game& game )
{
	if ( !ImGui::Begin( "Wave Manager", &m_showWaveManager ) )
	{
		ImGui::End();
		return;
	}

	ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;

	if ( ImGui::BeginTable( "WaveManagerTable", 2, flags ) )
	{
		ImGui::TableSetupColumn( "Label", ImGuiTableColumnFlags_WidthStretch, 1.f );
		ImGui::TableSetupColumn( "Control", ImGuiTableColumnFlags_WidthStretch );

		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( "Enable AI" );
		ImGui::TableSetColumnIndex( 1 );
		ImGui::Checkbox( "##EnableAI", &game.m_enableAI );

		char const* elements [] = { "Physical", "Fire", "Poison", "Wind", "Frost", "Lightning" };

		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( "Wave Type" );
		ImGui::TableSetColumnIndex( 1 );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::Combo( "##WaveType", &game.m_waveType, elements, IM_ARRAYSIZE( elements ) );

		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		ImGui::AlignTextToFramePadding();
		ImGui::TextWrapped( "Indicator Intensity" );
		ImGui::TableSetColumnIndex( 1 );
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::DragFloat( "##IndicatorIntensity", &game.m_indicatorIntensity, 0.01f, 0.f, 100.f, "%.2f" );

		ImGui::EndTable();
	}

	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawUpgradeCards( Game& game )
{
	ImGui::SetNextWindowSize( ImVec2( 340.f, 105.f ), ImGuiCond_FirstUseEver );
	if ( !ImGui::Begin( "Cards", &m_showUpgradeCards ) )
	{
		ImGui::End();
		return;
	}

	std::vector< UpgradeOption > const options = game.GetRunUpgradeOptions();
	UpgradeOption const* selectedOption = nullptr;
	for ( UpgradeOption const& option : options )
	{
		if ( option.m_upgradeId == m_selectedUpgradeID )
		{
			selectedOption = &option;
			break;
		}
	}

	if ( !selectedOption )
	{
		selectedOption = options.empty() ? nullptr : &options.front();
		m_selectedUpgradeID = selectedOption ? selectedOption->m_upgradeId : "";
		m_upgradeError.clear();
	}

	ImGuiStyle const& style = ImGui::GetStyle();
	float const buttonWidth = ImGui::CalcTextSize( "Add" ).x + style.FramePadding.x * 2.f;
	ImGui::SetNextItemWidth( Math::Max( ImGui::GetContentRegionAvail().x - buttonWidth - style.ItemSpacing.x, 1.f ) );
	char const* previewText = selectedOption ? selectedOption->m_title.c_str() : "No cards available";

	ImGui::BeginDisabled( !selectedOption );
	if ( ImGui::BeginCombo( "##UpgradeCard", previewText, ImGuiComboFlags_HeightLargest ) )
	{
		for ( UpgradeOption const& option : options )
		{
			ImGui::PushID( option.m_upgradeId.c_str() );
			bool const isSelected = &option == selectedOption;
			if ( ImGui::Selectable( option.m_title.c_str(), isSelected ) && !isSelected )
			{
				selectedOption = &option;
				m_selectedUpgradeID = option.m_upgradeId;
				m_upgradeError.clear();
			}
			if ( isSelected )
			{
				ImGui::SetItemDefaultFocus();
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}

	ImGui::SameLine();
	if ( ImGui::Button( "Add" ) && selectedOption && game.ApplyRunUpgrade( *selectedOption, m_upgradeError ) )
	{
		m_upgradeError.clear();
	}
	ImGui::EndDisabled();

	if ( !m_upgradeError.empty() )
	{
		ImGui::TextWrapped( "%s", m_upgradeError.c_str() );
	}
	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawMenu( Game* game, bool isOpen )
{
	if ( isOpen )
	{
		if ( ImGui::BeginMenu( "Windows" ) )
		{
			ImGui::MenuItem( "Actors", nullptr, &m_showActors, game != nullptr );
			ImGui::MenuItem( "Inspector", nullptr, &m_showInspector, game != nullptr );
			ImGui::MenuItem( "Cards", nullptr, &m_showUpgradeCards, game != nullptr );
			ImGui::Separator();
			if ( ImGui::BeginMenu( "Definitions" ) )
			{
				ImGui::MenuItem( "Effects", nullptr, &m_showEffectDefinitions );
				ImGui::MenuItem( "Abilities", nullptr, &m_showAbilityDefinitions );
				ImGui::MenuItem( "Tags", nullptr, &m_showTagDefinitions );
				ImGui::MenuItem( "Cues", nullptr, &m_showCueBrowser );
				ImGui::EndMenu();
			}
			ImGui::MenuItem( "Wave Controls", nullptr, &m_showWaveManager, game != nullptr );
			ImGui::Separator();
			if ( ImGui::MenuItem( "Reset Layout" ) )
			{
				m_resetLayout            = true;
				m_showActors             = true;
				m_showInspector          = true;
				m_showUpgradeCards       = true;
				m_showWaveManager        = false;
				m_showEffectDefinitions  = false;
				m_showTagDefinitions     = false;
				m_showAbilityDefinitions = false;
				m_showCueBrowser         = false;
				m_showHelp               = false;
			}
			ImGui::EndMenu();
		}

		if ( game && ImGui::BeginMenu( "Settings" ) )
		{
			if ( ImGui::BeginMenu( "Light" ) )
			{
				ImGui::Text( "Sun Direction" );

				ImGui::Text( "X" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##sunX", &game->m_sunDirection.x, 1.f, -180.f, 180.f );

				ImGui::Text( "Y" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##sunY", &game->m_sunDirection.y, 1.f, -180.f, 180.f );

				ImGui::Text( "Z" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##sunZ", &game->m_sunDirection.z, 1.f, -180.f, 180.f );

				ImGui::Text( "Intensity" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##sunIntensity", &game->m_sunIntensity, 0.05f, 0.f, 10.f );

				ImGui::Text( "Sun Color" );
				ImGui::SameLine( IMGUI_LINEWIDTH );

				float colorFloat [ 3 ] = { game->m_sunColor.x, game->m_sunColor.y, game->m_sunColor.z };

				if ( ImGui::ColorEdit3( "##sunColor", colorFloat, ImGuiColorEditFlags_DisplayRGB ) )
				{
					game->m_sunColor = Vec3( colorFloat [ 0 ], colorFloat [ 1 ], colorFloat [ 2 ] );
				}

				ImGui::EndMenu();
			}

			if ( ImGui::BeginMenu( "Shadow" ) )
			{
				ImGui::Text( "HalfSize" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##HalfSize", &game->m_shadowHalfSize, 0.1f, 0.1f, 100.0f );

				ImGui::Text( "Near" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##Near", &game->m_shadowNear, 0.1f, 0.1f, 500.0f );

				ImGui::Text( "Far" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##Far", &game->m_shadowFar, 0.1f, 0.1f, 500.0f );

				ImGui::Text( "ViewDistance" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##ViewDistance", &game->m_lightViewDistance, 0.1f, 0.1f, 100.0f );

				ImGui::EndMenu();
			}

			if ( ImGui::BeginMenu( "Camera", game->m_playerController != nullptr ) )
			{
				ImGui::Text( "Position" );

				ImGui::Text( "X" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##playerPosX", &game->m_playerController->m_position.x, 1.f, -500.f, 500.f );

				ImGui::Text( "Y" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##playerPosY", &game->m_playerController->m_position.y, 1.f, -500.f, 500.f );

				ImGui::Text( "Z" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##playerPosZ", &game->m_playerController->m_position.z, 1.f, -500.f, 500.f );

				ImGui::Text( "Rotation" );

				ImGui::Text( "Yaw" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##Yaw", &game->m_playerController->m_orientation.m_yawDegrees, 1.f, -180.f, 180.f );

				ImGui::Text( "Pitch" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##Pitch", &game->m_playerController->m_orientation.m_pitchDegrees, 1.f, -180.f, 180.f );

				ImGui::Text( "Roll" );
				ImGui::SameLine( IMGUI_LINEWIDTH );
				ImGui::DragFloat( "##Roll", &game->m_playerController->m_orientation.m_rollDegrees, 1.f, -180.f, 180.f );

				ImGui::EndMenu();
			}

			if ( ImGui::BeginMenu( "Render" ) )
			{
				GamePostProcessSettings& settings = game->GetPostProcessSettings();
				ImGui::AlignTextToFramePadding();
				ImGui::Text( "BloomThreshold" );
				ImGui::SameLine( 200.f );
				ImGui::DragFloat( "##BloomThreshold", &settings.m_bloomThreshold, 0.01f, 0.f, 100.f );

				ImGui::AlignTextToFramePadding();
				ImGui::Text( "Exposure" );
				ImGui::SameLine( 200.f );
				ImGui::DragFloat( "##Exposure", &settings.m_exposure, 0.01f, 0.f, 100.f );

				ImGui::AlignTextToFramePadding();
				ImGui::Text( "BloomIntensity" );
				ImGui::SameLine( 200.f );
				ImGui::DragFloat( "##BloomIntensity", &settings.m_bloomIntensity, 0.01f, 0.f, 100.f );

				ImGui::EndMenu();
			}

			ImGui::EndMenu();
		}

		if ( ImGui::BeginMenu( "Help" ) )
		{
			ImGui::MenuItem( "Keyboard Shortcuts", nullptr, &m_showHelp );
			ImGui::TextDisabled( "F3 shows or hides the debug workspace." );
			ImGui::EndMenu();
		}
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawDockSpace( bool visible )
{
	ImGuiID const dockSpaceID = ImHashStr( "GameDebugTools.Workspace.v1" );
	ImGuiViewport const* viewport = ImGui::GetMainViewport();
	ImGuiDockNodeFlags const dockFlags = ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoDockingOverCentralNode;

	if ( !visible )
	{
		if ( ImGui::DockBuilderGetNode( dockSpaceID ) )
		{
			ImGui::DockSpaceOverViewport( dockSpaceID, viewport, dockFlags | ImGuiDockNodeFlags_KeepAliveOnly );
		}
		return;
	}

	if ( m_resetLayout || !ImGui::DockBuilderGetNode( dockSpaceID ) )
	{
		ImGui::DockBuilderRemoveNode( dockSpaceID );
		ImGui::DockBuilderAddNode( dockSpaceID, dockFlags | ImGuiDockNodeFlags_DockSpace );
		ImGui::DockBuilderSetNodePos( dockSpaceID, viewport->WorkPos );
		ImGui::DockBuilderSetNodeSize( dockSpaceID, viewport->WorkSize );

		float const width = Math::Max( viewport->WorkSize.x, 1.f );
		float const leftWidth = std::clamp( width * 0.17f, 220.f, 300.f );
		float const rightWidth = std::clamp( width * 0.30f, 360.f, 560.f );
		float const leftRatio = Math::Min( leftWidth / width, 0.25f );
		float const rightRatio = Math::Min( rightWidth / Math::Max( width - leftWidth, 1.f ), 0.48f );

		ImGuiID centerID = dockSpaceID;
		ImGuiID leftID = 0;
		ImGuiID rightID = 0;
		ImGui::DockBuilderSplitNode( centerID, ImGuiDir_Left, leftRatio, &leftID, &centerID );
		ImGui::DockBuilderSplitNode( centerID, ImGuiDir_Right, rightRatio, &rightID, &centerID );

		ImGui::DockBuilderDockWindow( "Actors", leftID );
		ImGui::DockBuilderDockWindow( "Cards", leftID );
		ImGui::DockBuilderDockWindow( "Wave Manager", leftID );
		ImGui::DockBuilderDockWindow( "Inspector", rightID );
		ImGui::DockBuilderDockWindow( "GameplayEffect", rightID );
		ImGui::DockBuilderDockWindow( "GameplayTags", rightID );
		ImGui::DockBuilderDockWindow( "GameplayAbilities", rightID );
		ImGui::DockBuilderDockWindow( "GameplayCues", rightID );
		ImGui::DockBuilderDockWindow( "Keyboard Shortcuts", rightID );
		ImGui::DockBuilderFinish( dockSpaceID );
		m_resetLayout = false;
	}

	ImGui::DockSpaceOverViewport( dockSpaceID, viewport, dockFlags );
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawHelpPanel()
{
	if ( !ImGui::Begin( "Keyboard Shortcuts", &m_showHelp ) )
	{
		ImGui::End();
		return;
	}

	ImGui::TextWrapped( "Use Windows to reopen panels. Drag panel tabs to rearrange them, or choose Windows > Reset Layout to restore the workspace." );
	ImGui::Spacing();
	ImGuiTableFlags const tableFlags = DEBUG_TABLE_FLAGS;

	DrawGASSectionHeader( "Debug Controls" );

	if ( ImGui::BeginTable( "DebugControlsTable", 2, tableFlags ) )
	{
		ImGui::TableSetupColumn( "Key", ImGuiTableColumnFlags_WidthFixed, 100.f );
		ImGui::TableSetupColumn( "Action", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableHeadersRow();

		char const* debugControls [][ 2 ] =
		{
			{ "F1", "Toggle Camera Mode" },
			{ "F3", "Toggle Debug Windows" },
			{ "F4", "Toggle Designer Tools" },
			{ "F5", "Toggle AI Debug" },
			{ "F6", "Toggle Debug Rendering" }
		};

		for ( auto const& control : debugControls )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( control [ 0 ] );
			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextUnformatted( control [ 1 ] );
		}

		ImGui::EndTable();
	}

	ImGui::Spacing();
	DrawGASSectionHeader( "Gameplay Controls" );

	if ( ImGui::BeginTable( "GameplayControlsTable", 2, tableFlags ) )
	{
		ImGui::TableSetupColumn( "Input", ImGuiTableColumnFlags_WidthFixed, 100.f );
		ImGui::TableSetupColumn( "Action", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableHeadersRow();

		char const* gameplayControls [][ 2 ] =
		{
			{ "LMB", "Ground: move / Enemy: approach and Light Attack" },
			{ "Hold LMB", "Keep moving toward the cursor on the ground" },
			{ "Hotbar keys", "Use equipped skills" }
		};

		for ( auto const& control : gameplayControls )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( control [ 0 ] );
			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextUnformatted( control [ 1 ] );
		}

		ImGui::EndTable();
	}

	ImGui::Spacing();
	DrawGASSectionHeader( "Free Fly Controls" );

	if ( ImGui::BeginTable( "FreeFlyControlsTable", 2, tableFlags ) )
	{
		ImGui::TableSetupColumn( "Input", ImGuiTableColumnFlags_WidthFixed, 100.f );
		ImGui::TableSetupColumn( "Action", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableHeadersRow();

		char const* freeFlyControls [][ 2 ] =
		{
			{ "W/A/S/D", "Move Camera" },
			{ "Mouse",   "Rotate Camera" },
			{ "Shift",   "Increase Movement Speed" }
		};

		for ( auto const& control : freeFlyControls )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( control [ 0 ] );
			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextUnformatted( control [ 1 ] );
		}

		ImGui::EndTable();
	}


	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
int GameDebugTools::GetAliveActorCount( std::vector< Actor* > const& actors ) const
{
	int activeActorCount = 0;
	for ( Actor const* actor : actors )
	{
		if ( actor && !actor->m_isDead )
		{
			++activeActorCount;
		}
	}

	return activeActorCount;
}

//-----------------------------------------------------------------------------------------------
bool GameDebugTools::DrawActorSpawnControls( Game& game )
{
	GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
	bool hasEnemyDefinitions = false;
	for ( CharacterDefinition const* definition : CharacterDefinition::s_definitions )
	{
		if ( IsEnemyDefinition( definition, enemyTag ) )
		{
			hasEnemyDefinitions = true;
			break;
		}
	}

	bool const canSpawnEnemy = CanSpawnDebugEnemy( game );
	bool const canOpenPopup = canSpawnEnemy && hasEnemyDefinitions;
	ImGui::BeginDisabled( !canOpenPopup );
	if ( ImGui::Button( "Spawn enemy" ) )
	{
		ImGui::OpenPopup( "Spawn enemy" );
	}
	ImGui::EndDisabled();
	if ( !canOpenPopup && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
	{
		ImGui::SetTooltip( "%s", canSpawnEnemy ? "No enemy definitions are loaded." : "Spawning requires active play and a living player." );
	}

	bool canKillEnemies = false;
	if ( game.GetCurrentState() == GameState::Playing )
	{
		for ( Character const* enemy : game.m_enemies )
		{
			if ( IsLivingDebugEnemy( game, enemy, enemyTag ) )
			{
				canKillEnemies = true;
				break;
			}
		}
	}

	ImGui::SameLine();
	ImGui::BeginDisabled( !canKillEnemies );
	if ( ImGui::Button( "Kill all enemies" ) )
	{
		for ( Character* enemy : game.m_enemies )
		{
			if ( IsLivingDebugEnemy( game, enemy, enemyTag ) )
			{
				enemy->GetAbilitySystemComponent()->SetNumericAttributeBase( GameAttributes::Health, 0.f );
			}
		}
	}
	ImGui::EndDisabled();

	if ( !ImGui::BeginPopup( "Spawn enemy" ) )
	{
		return false;
	}

	bool spawnedEnemy = false;
	if ( !canOpenPopup )
	{
		ImGui::CloseCurrentPopup();
	}
	else
	{
		for ( CharacterDefinition const* definition : CharacterDefinition::s_definitions )
		{
			if ( IsEnemyDefinition( definition, enemyTag ) && ImGui::Selectable( definition->m_id.c_str() ) && CanSpawnDebugEnemy( game ) )
			{
				if ( Character const* spawned = game.SpawnEnemy( *definition ) )
				{
					m_selectedDebugActor = spawned->m_handle;
					m_actorSearch [ 0 ] = '\0';
					spawnedEnemy = true;
				}
				break;
			}
		}
	}
	ImGui::EndPopup();
	return spawnedEnemy;
}

void GameDebugTools::DrawActorBrowser( Game& game )
{
	if ( !ImGui::Begin( "Actors", &m_showActors ) )
	{
		ImGui::End();
		return;
	}

	bool const spawnedEnemy = DrawActorSpawnControls( game );

	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##ActorSearch", "Search...", m_actorSearch, IM_ARRAYSIZE( m_actorSearch ) );

	ImGuiTextFilter actorFilter( m_actorSearch );

	ImGuiTableFlags flags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
	if ( ImGui::BeginTable( "ActorTable", 1, flags, ImVec2( 0.f, 0.f ) ) )
	{
		ImGui::TableSetupColumn( "##Actor" );

		for ( Actor* actor : game.m_actors )
		{
			Character* character = dynamic_cast< Character* >( actor );
			if ( !character )
			{
				continue;
			}

			std::string label = character->m_definition.m_id + " [ID " + std::to_string( character->m_handle.GetData() ) + "]";
			if ( !actorFilter.PassFilter( label.c_str() ) )
			{
				continue;
			}

			bool isSelected = character->m_handle == m_selectedDebugActor;
			ImGui::PushID( character );

			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );

			if ( ImGui::Selectable( label.c_str(), isSelected, ImGuiSelectableFlags_SpanAllColumns ) )
			{
				m_selectedDebugActor = character->m_handle;
			}
			if ( spawnedEnemy && isSelected )
			{
				ImGui::SetScrollHereY();
			}
			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", label.c_str() );
			}

			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawActorInspector( Character* selectedCharacter )
{
	if ( !ImGui::Begin( "Inspector", &m_showInspector ) )
	{
		ImGui::End();
		return;
	}

	if ( !selectedCharacter )
	{
		if ( m_selectedDebugActor.IsValid() )
		{
			ImGui::TextDisabled( "Selected actor is no longer available." );
		}
		else
		{
			ImGui::TextDisabled( "Select an actor from the Actors window." );
		}

		ImGui::End();
		return;
	}

	bool const isAlive = !selectedCharacter->m_isDead;
	ImGui::TextUnformatted( selectedCharacter->m_definition.m_id.c_str() );
	ImGui::SameLine();
	ImGui::TextColored( isAlive ? ImVec4( 0.65f, 0.85f, 0.58f, 1.f ) : ImVec4( 0.93f, 0.45f, 0.48f, 1.f ), "%s", isAlive ? "Alive" : "Dead" );
	ImGui::TextDisabled( "Actor ID: %u", selectedCharacter->m_handle.GetData() );

	ImGui::Separator();
	ImGui::Spacing();

	if ( ImGui::BeginTabBar( "InspectorTabs" ) )
	{
		if ( ImGui::BeginTabItem( "Overview" ) )
		{
			ImGuiTableFlags overviewFlags =
				ImGuiTableFlags_BordersInnerV |
				ImGuiTableFlags_SizingStretchProp |
				ImGuiTableFlags_NoSavedSettings;

			ImGui::PushID( selectedCharacter );

			DrawGASSectionHeader( "Transform" );

			if ( ImGui::BeginTable( "TransformTable", 4, overviewFlags ) )
			{
				ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, 100.f );
				ImGui::TableSetupColumn( "X", ImGuiTableColumnFlags_WidthStretch );
				ImGui::TableSetupColumn( "Y", ImGuiTableColumnFlags_WidthStretch );
				ImGui::TableSetupColumn( "Z", ImGuiTableColumnFlags_WidthStretch );

				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex( 0 );
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( "Position" );

				ImGui::TableSetColumnIndex( 1 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##PositionX", &selectedCharacter->m_position.x, 0.01f, -100.f, 100.f, "X: %.2f" );

				ImGui::TableSetColumnIndex( 2 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##PositionY", &selectedCharacter->m_position.y, 0.01f, -100.f, 100.f, "Y: %.2f" );

				ImGui::TableSetColumnIndex( 3 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##PositionZ", &selectedCharacter->m_position.z, 0.01f, -100.f, 100.f, "Z: %.2f" );

				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex( 0 );
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( "Rotation" );

				ImGui::TableSetColumnIndex( 1 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##RotationYaw", &selectedCharacter->m_orientation.m_yawDegrees, 0.25f, 0.f, 360.f, "Yaw: %.2f" );

				ImGui::TableSetColumnIndex( 2 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##RotationPitch", &selectedCharacter->m_orientation.m_pitchDegrees, 0.25f, 0.f, 360.f, "Pitch: %.2f" );

				ImGui::TableSetColumnIndex( 3 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##RotationRoll", &selectedCharacter->m_orientation.m_rollDegrees, 0.25f, 0.f, 360.f, "Roll: %.2f" );

				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex( 0 );
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( "Scale" );

				ImGui::TableSetColumnIndex( 1 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##ScaleX", &selectedCharacter->m_scale.x, 0.01f, 0.01f, 100.f, "X: %.2f" );

				ImGui::TableSetColumnIndex( 2 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##ScaleY", &selectedCharacter->m_scale.y, 0.01f, 0.01f, 100.f, "Y: %.2f" );

				ImGui::TableSetColumnIndex( 3 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##ScaleZ", &selectedCharacter->m_scale.z, 0.01f, 0.01f, 100.f, "Z: %.2f" );

				ImGui::EndTable();
			}

			ImGui::Spacing();
			DrawGASSectionHeader( "Equipment" );

			if ( selectedCharacter->m_equipments.empty() )
			{
				ImGui::TextDisabled( "No equipment." );
			}

			for ( int equipmentIndex = 0; equipmentIndex < static_cast< int >( selectedCharacter->m_equipments.size() ); ++equipmentIndex )
			{
				Equipment* equipment = selectedCharacter->m_equipments [ equipmentIndex ];
				if ( !equipment )
				{
					continue;
				}

				ImGui::PushID( equipmentIndex );

				ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.80f, 0.65f, 0.99f, 1.f ) );
				ImGui::TextUnformatted( equipment->m_staticMeshDef.m_id.c_str() );
				ImGui::PopStyleColor();

				if ( ImGui::BeginTable( "EquipmentTransformTable", 4, overviewFlags ) )
				{
					ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, 100.f );
					ImGui::TableSetupColumn( "X", ImGuiTableColumnFlags_WidthStretch );
					ImGui::TableSetupColumn( "Y", ImGuiTableColumnFlags_WidthStretch );
					ImGui::TableSetupColumn( "Z", ImGuiTableColumnFlags_WidthStretch );

					ImGui::TableNextRow();

					ImGui::TableSetColumnIndex( 0 );
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted( "Position" );

					ImGui::TableSetColumnIndex( 1 );
					ImGui::SetNextItemWidth( -FLT_MIN );
					ImGui::DragFloat( "##PositionX", &equipment->m_position.x, 0.01f, -100.f, 100.f, "X: %.2f" );

					ImGui::TableSetColumnIndex( 2 );
					ImGui::SetNextItemWidth( -FLT_MIN );
					ImGui::DragFloat( "##PositionY", &equipment->m_position.y, 0.01f, -100.f, 100.f, "Y: %.2f" );

					ImGui::TableSetColumnIndex( 3 );
					ImGui::SetNextItemWidth( -FLT_MIN );
					ImGui::DragFloat( "##PositionZ", &equipment->m_position.z, 0.01f, -100.f, 100.f, "Z: %.2f" );

					ImGui::TableNextRow();

					ImGui::TableSetColumnIndex( 0 );
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted( "Rotation" );

					ImGui::TableSetColumnIndex( 1 );
					ImGui::SetNextItemWidth( -FLT_MIN );
					ImGui::DragFloat( "##RotationYaw", &equipment->m_orientation.m_yawDegrees, 0.25f, 0.f, 360.f, "Yaw: %.2f" );

					ImGui::TableSetColumnIndex( 2 );
					ImGui::SetNextItemWidth( -FLT_MIN );
					ImGui::DragFloat( "##RotationPitch", &equipment->m_orientation.m_pitchDegrees, 0.25f, 0.f, 360.f, "Pitch: %.2f" );

					ImGui::TableSetColumnIndex( 3 );
					ImGui::SetNextItemWidth( -FLT_MIN );
					ImGui::DragFloat( "##RotationRoll", &equipment->m_orientation.m_rollDegrees, 0.25f, 0.f, 360.f, "Roll: %.2f" );

					ImGui::EndTable();
				}

				ImGui::Spacing();
				ImGui::PopID();
			}

			ImGui::Spacing();
			DrawGASSectionHeader( "Projectile Spawn Point" );

			if ( ImGui::BeginTable( "ProjectileSpawnPointTable", 4, overviewFlags ) )
			{
				ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, 100.f );
				ImGui::TableSetupColumn( "X", ImGuiTableColumnFlags_WidthStretch );
				ImGui::TableSetupColumn( "Y", ImGuiTableColumnFlags_WidthStretch );
				ImGui::TableSetupColumn( "Z", ImGuiTableColumnFlags_WidthStretch );

				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex( 0 );
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( "Position" );

				ImGui::TableSetColumnIndex( 1 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##ProjectileSpawnX", &selectedCharacter->m_projectileSpawnPoint.m_position.x, 0.01f, -100.f, 100.f, "X: %.2f" );

				ImGui::TableSetColumnIndex( 2 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##ProjectileSpawnY", &selectedCharacter->m_projectileSpawnPoint.m_position.y, 0.01f, -100.f, 100.f, "Y: %.2f" );

				ImGui::TableSetColumnIndex( 3 );
				ImGui::SetNextItemWidth( -FLT_MIN );
				ImGui::DragFloat( "##ProjectileSpawnZ", &selectedCharacter->m_projectileSpawnPoint.m_position.z, 0.01f, -100.f, 100.f, "Z: %.2f" );

				ImGui::EndTable();
			}

			ImGui::PopID();
			ImGui::EndTabItem();
		}

		if ( ImGui::BeginTabItem( "GAS" ) )
		{
			AbilitySystemComponent* asc = selectedCharacter->GetAbilitySystemComponent();

			if ( !asc )
			{
				ImGui::TextDisabled( "This actor does not have an Ability System Component." );
			}
			else if ( ImGui::BeginTabBar( "ActorGASSections", ImGuiTabBarFlags_FittingPolicyScroll ) )
			{
				if ( ImGui::BeginTabItem( "Attributes" ) )
				{
					DrawGASAttributes( *asc );
					ImGui::EndTabItem();
				}
				if ( ImGui::BeginTabItem( "Abilities" ) )
				{
					DrawGASGrantedAbilities( *asc );
					ImGui::EndTabItem();
				}
				if ( ImGui::BeginTabItem( "Effects" ) )
				{
					DrawGASGameplayEffects( *asc );
					ImGui::EndTabItem();
				}
				if ( ImGui::BeginTabItem( "Cues" ) )
				{
					DrawGASActiveGameplayCues( *selectedCharacter );
					ImGui::EndTabItem();
				}
				if ( ImGui::BeginTabItem( "Tags" ) )
				{
					DrawGASOwnedTags( *asc );
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}

			ImGui::EndTabItem();
		}

		if ( ImGui::BeginTabItem( "Animation" ) )
		{
			AnimationSetDefinition* animationSetDef = selectedCharacter->m_definition.m_animationSetDef;

			if ( !animationSetDef )
			{
				ImGui::TextDisabled( "This actor does not have an Animation Set." );
			}
			else
			{
				DrawGASSectionHeader( "Animation Set" );

				ImGuiTableFlags animationFlags =
					ImGuiTableFlags_BordersInnerH |
					ImGuiTableFlags_BordersInnerV |
					ImGuiTableFlags_RowBg |
					ImGuiTableFlags_Resizable |
					ImGuiTableFlags_SizingStretchProp |
					ImGuiTableFlags_NoSavedSettings;

				if ( ImGui::BeginTable( "AnimationSetTable", 2, animationFlags ) )
				{
					ImGui::TableSetupColumn( "Animation", ImGuiTableColumnFlags_WidthStretch, 2.f );
					ImGui::TableSetupColumn( "Duration", ImGuiTableColumnFlags_WidthStretch, 1.f );
					ImGui::TableHeadersRow();

					for ( AnimationSequenceDefinition const& animationSequenceDef : animationSetDef->m_sequenceDefs )
					{
						AnimationSequence const& sequence = g_engine->m_modelAssets->CreateOrGetAnimation( animationSequenceDef.m_animation );

						ImGui::TableNextRow();

						ImGui::TableSetColumnIndex( 0 );
						ImGui::TextUnformatted( animationSequenceDef.m_id.c_str() );

						ImGui::TableSetColumnIndex( 1 );
						ImGui::Text( "%.2f s", sequence.m_durationSeconds );
					}

					ImGui::EndTable();
				}
			}

			ImGui::EndTabItem();
		}


		ImGui::EndTabBar();
	}
	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGameplayTagList( std::vector< GameplayTag > const& tags )
{
	std::string tagList;

	for ( GameplayTag const& tag : tags )
	{
		if ( !tag.IsValid() )
		{
			continue;
		}

		if ( !tagList.empty() )
		{
			tagList += ", ";
		}

		tagList += GameplayTagManager::Get().GetTagName( tag );
	}

	if ( tagList.empty() )
	{
		ImGui::TextDisabled( "--" );
	}
	else
	{
		ImGui::TextUnformatted( tagList.c_str() );
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASAttributes( AbilitySystemComponent const& asc )
{
	AttributeSet const* attributeSet = asc.m_attributeSet;
	if ( !attributeSet )
	{
		ImGui::TextDisabled( "No attribute set." );
		return;
	}


	if ( ImGui::BeginTable( "AttributesTable", 3, DEBUG_TABLE_FLAGS ) )
	{
		ImGui::TableSetupColumn( "Attribute", ImGuiTableColumnFlags_WidthStretch, 2.f );
		ImGui::TableSetupColumn( "Base", ImGuiTableColumnFlags_WidthStretch, 1.f );
		ImGui::TableSetupColumn( "Current", ImGuiTableColumnFlags_WidthStretch, 1.f );
		ImGui::TableHeadersRow();

		if ( attributeSet->m_attributes.empty() )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextDisabled( "No attributes." );
		}
		else
		{
			for ( auto const& [gameplayAttribute, attributeData] : attributeSet->m_attributes )
			{
				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex( 0 );
				ImGui::TextUnformatted( gameplayAttribute.GetName().c_str() );

				ImGui::TableSetColumnIndex( 1 );
				ImGui::Text( "%.2f", attributeData.m_baseValue );

				ImGui::TableSetColumnIndex( 2 );
				ImGui::Text( "%.2f", attributeData.m_currentValue );
			}
		}

		ImGui::EndTable();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASGrantedAbilities( AbilitySystemComponent const& asc )
{
	ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
	ImGui::TextWrapped( "Live prechecks only. This panel does not attempt activation." );
	ImGui::PopStyleColor();

	ImGuiTableFlags const tableFlags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY;
	if ( ImGui::BeginTable( "GrantedAbilitiesTable", 7, tableFlags, ImVec2( 0.f, 0.f ) ) )
	{
		ImGui::TableSetupColumn( "Ability", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 11.f );
		ImGui::TableSetupColumn( "Status", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Remaining", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Current Blockers", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 20.f );
		ImGui::TableSetupColumn( "Cooldown Duration", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Type", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Configured Blocked Tags", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupScrollFreeze( 0, 1 );
		ImGui::TableHeadersRow();

		for ( GameplayAbilitySpec const& abilitySpec : asc.m_grantedAbilitySpecs )
		{
			GameplayAbilityDefinition const* definition = abilitySpec.m_definition;
			AbilityDebugInfo const info = GetAbilityDebugInfo( asc, abilitySpec );
			bool const isBlocked = !info.m_blockReasons.empty();
			ImVec4 const statusColor = info.m_isActive ? ImVec4( 0.65f, 0.85f, 0.58f, 1.f ) : isBlocked ? ImVec4( 1.f, 0.76f, 0.42f, 1.f ) : ImGui::GetStyleColorVec4( ImGuiCol_Text );
			char const* status = info.m_isActive ? "Active" : isBlocked ? "Blocked" : "Clear";

			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			std::string const abilityName = definition && definition->m_tag.IsValid() ? GameplayTagManager::Get().GetTagName( definition->m_tag ) : "<missing definition or tag>";
			ImGui::TextUnformatted( abilityName.c_str() );
			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", abilityName.c_str() );
			}

			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextColored( statusColor, "%s", status );
			if ( ImGui::IsItemHovered() )
			{
				ImGui::BeginTooltip();
				ImGui::PushTextWrapPos( ImGui::GetFontSize() * 30.f );
				ImGui::TextUnformatted( isBlocked ? info.m_blockReasons.c_str() : "No known precheck blockers. Activation can still fail inside the ability." );
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}

			ImGui::TableSetColumnIndex( 2 );
			if ( info.m_infiniteCooldown )
			{
				ImGui::TextUnformatted( "Infinite" );
			}
			else if ( info.m_unknownCooldown )
			{
				ImGui::TextUnformatted( "Unknown" );
				if ( ImGui::IsItemHovered() )
				{
					ImGui::SetTooltip( "Cooldown tag is present, but its expiry cannot be determined from active effects." );
				}
			}
			else
			{
				ImGui::Text( "%.2f s", info.m_cooldownRemaining );
			}
			if ( info.m_hasCooldownTag && !info.m_unknownCooldown && !info.m_infiniteCooldown && ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "Longest remaining matching effect. The tag still blocks until the effect is removed." );
			}

			ImGui::TableSetColumnIndex( 3 );
			ImGui::TextWrapped( "%s", isBlocked ? info.m_blockReasons.c_str() : "--" );

			ImGui::TableSetColumnIndex( 4 );
			ImGui::Text( "%.2f s", abilitySpec.m_cooldownDuration );

			ImGui::TableSetColumnIndex( 5 );
			ImGui::TextUnformatted( definition ? definition->m_type.c_str() : "--" );

			ImGui::TableSetColumnIndex( 6 );
			if ( definition )
			{
				DrawGameplayTagList( definition->m_activationBlockedTags );
			}
			else
			{
				ImGui::TextDisabled( "--" );
			}
		}

		if ( asc.m_grantedAbilitySpecs.empty() )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextDisabled( "No granted abilities." );
		}

		ImGui::EndTable();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASGameplayEffects( AbilitySystemComponent& asc )
{

	std::vector< GameplayEffectDefinition* > const& effectDefinitions = GameplayEffectDefinition::s_definitions;
	GameplayEffectDefinition const* selectedEffectDef = nullptr;

	if ( !effectDefinitions.empty() )
	{
		if ( m_selectedEffectIndex < 0 || m_selectedEffectIndex >= static_cast< int >( effectDefinitions.size() ) )
		{
			m_selectedEffectIndex = 0;
		}

		selectedEffectDef = effectDefinitions [ m_selectedEffectIndex ];
	}

	ImGui::TextDisabled( "Apply Gameplay Effect" );

	float const availableWidth = ImGui::GetContentRegionAvail().x;
	float const buttonWidth = ImGui::CalcTextSize( "Apply" ).x + ImGui::GetStyle().FramePadding.x * 2.f + 24.f;
	float const spacing = ImGui::GetStyle().ItemSpacing.x;
	bool const inlineApply = availableWidth >= 360.f;
	float const comboWidth = inlineApply ? Math::Max( availableWidth - buttonWidth - spacing, 1.f ) : availableWidth;

	ImGui::SetNextItemWidth( comboWidth );

	char const* previewText = selectedEffectDef ? selectedEffectDef->m_id.c_str() : "No effect definitions";

	if ( ImGui::BeginCombo( "##GameplayEffect", previewText ) )
	{
		for ( int effectIndex = 0; effectIndex < static_cast< int >( effectDefinitions.size() ); ++effectIndex )
		{
			GameplayEffectDefinition const* effectDef = effectDefinitions [ effectIndex ];
			if ( !effectDef )
			{
				continue;
			}

			bool const isSelected = m_selectedEffectIndex == effectIndex;

			if ( ImGui::Selectable( effectDef->m_id.c_str(), isSelected ) )
			{
				m_selectedEffectIndex = effectIndex;
				selectedEffectDef = effectDef;
			}

			if ( isSelected )
			{
				ImGui::SetItemDefaultFocus();
			}
		}

		ImGui::EndCombo();
	}

	if ( inlineApply )
	{
		ImGui::SameLine();
	}

	if ( !selectedEffectDef )
	{
		ImGui::BeginDisabled();
	}

	if ( ImGui::Button( "Apply", ImVec2( inlineApply ? buttonWidth : availableWidth, 0.f ) ) && selectedEffectDef )
	{
		GameplayEffect gameplayEffect( *selectedEffectDef );
		asc.ApplyGameplayEffectToSelf( gameplayEffect );

		if ( selectedEffectDef->m_id == "WindDisplacement" )
		{
			Character* character = dynamic_cast< Character* >( asc.GetOwner() );

			if ( character )
			{
				MovementComponent* movementComponent = character->GetComponentByClass< MovementComponent >();

				if ( movementComponent )
				{
					asc.CancelActiveAbility();
					movementComponent->SetVelocity( Vec3( 8.f, 0.f, 0.f ) );
				}
			}
		}
	}

	if ( !selectedEffectDef )
	{
		ImGui::EndDisabled();
	}

	ImGui::Spacing();
	ImGui::TextDisabled( "Active Effects" );

	ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
	ImGui::TextWrapped( "Selected actor only. Changes are not saved to XML." );
	ImGui::PopStyleColor();
	std::vector< GameplayEffect > const& activeEffects = asc.GetActiveGameplayEffects();

	if ( activeEffects.empty() )
	{
		ImGui::TextDisabled( "No active effects." );
		return;
	}

	float const summaryHeight = std::clamp( ImGui::GetContentRegionAvail().y * 0.50f, 96.f, 240.f );
	float const remainingWidth = ImGui::CalcTextSize( "Remaining" ).x;
	float const stacksWidth = ImGui::CalcTextSize( "Stacks" ).x;
	float const policyWidth = ImGui::CalcTextSize( "Infinite" ).x;
	float const summaryInnerWidth = Math::Max( ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 10.f + remainingWidth + stacksWidth + policyWidth + ImGui::GetStyle().CellPadding.x * 8.f + ImGui::GetStyle().ScrollbarSize );
	ImGuiTableFlags const summaryFlags = DEBUG_TABLE_FLAGS | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX;

	if ( ImGui::BeginTable( "ActiveEffectSummary", 4, summaryFlags, ImVec2( 0.f, summaryHeight ), summaryInnerWidth ) )
	{
		ImGui::TableSetupColumn( "Effect", ImGuiTableColumnFlags_WidthStretch, 2.f );
		ImGui::TableSetupColumn( "Remaining", ImGuiTableColumnFlags_WidthFixed, remainingWidth );
		ImGui::TableSetupColumn( "Stacks", ImGuiTableColumnFlags_WidthFixed, stacksWidth );
		ImGui::TableSetupColumn( "Policy", ImGuiTableColumnFlags_WidthFixed, policyWidth );
		ImGui::TableSetupScrollFreeze( 0, 1 );
		ImGui::TableHeadersRow();

		for ( GameplayEffect const& effect : activeEffects )
		{
			if ( !effect.m_definition )
			{
				continue;
			}

			GameplayEffectDefinition const& effectDef = *effect.m_definition;
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( effectDef.m_id.c_str() );
			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", effectDef.m_id.c_str() );
			}

			ImGui::TableSetColumnIndex( 1 );
			if ( effectDef.m_durationPolicy == GameplayEffectDurationPolicy::Infinite )
			{
				ImGui::TextUnformatted( "Infinite" );
			}
			else
			{
				ImGui::Text( "%.2f s", Math::Max( effect.m_duration - effect.m_elapsedSeconds, 0.f ) );
			}

			ImGui::TableSetColumnIndex( 2 );
			if ( effectDef.m_stackingType == GameplayEffectStackingType::None )
			{
				ImGui::TextDisabled( "--" );
			}
			else
			{
				ImGui::Text( "%d", effect.m_stackCount );
			}

			ImGui::TableSetColumnIndex( 3 );
			ImGui::TextUnformatted( effectDef.GetDurationPolicyString() );
		}

		ImGui::EndTable();
	}

	if ( !ImGui::CollapsingHeader( "Detailed policies and tags" ) )
	{
		return;
	}

	float const activeEffectsTableHeight = std::clamp( ImGui::GetContentRegionAvail().y, 96.f, 260.f );
	ImGuiTableFlags const activeEffectsTableFlags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX;
	if ( ImGui::BeginTable( "ActiveEffectsTable", 13, activeEffectsTableFlags, ImVec2( 0.f, activeEffectsTableHeight ) ) )
	{
		ImGui::TableSetupColumn( "Effect", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Policy", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Stacking", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Stacks", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Duration Refresh", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Period Reset", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Expiration", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Duration", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Remaining", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Required Tags", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Blocked Tags", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Granted Tag", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableSetupColumn( "Gameplay Cue", ImGuiTableColumnFlags_WidthFixed );
		ImGui::TableHeadersRow();

		for ( GameplayEffect const& effect : activeEffects )
		{
			if ( !effect.m_definition )
			{
				continue;
			}

			GameplayEffectDefinition const& effectDef = *effect.m_definition;

			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( effectDef.m_id.c_str() );

			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextUnformatted( effectDef.GetDurationPolicyString() );

			ImGui::TableSetColumnIndex( 2 );
			ImGui::TextUnformatted( effectDef.GetStackingTypeString() );

			ImGui::TableSetColumnIndex( 3 );
			if ( effectDef.m_stackingType == GameplayEffectStackingType::None )
			{
				ImGui::TextDisabled( "--" );
			}
			else
			{
				ImGui::Text( "%d / %d", effect.m_stackCount, effectDef.m_stackLimitCount );
			}

			ImGui::TableSetColumnIndex( 4 );
			if ( effectDef.m_stackingType == GameplayEffectStackingType::None )
			{
				ImGui::TextDisabled( "--" );
			}
			else
			{
				ImGui::TextUnformatted( effectDef.GetStackDurationRefreshPolicyString() );
			}

			ImGui::TableSetColumnIndex( 5 );
			if ( effectDef.m_stackingType == GameplayEffectStackingType::None || effectDef.m_periodSeconds <= 0.f )
			{
				ImGui::TextDisabled( "--" );
			}
			else
			{
				ImGui::TextUnformatted( effectDef.GetStackPeriodResetPolicyString() );
			}

			ImGui::TableSetColumnIndex( 6 );
			if ( effectDef.m_stackingType == GameplayEffectStackingType::None ||
				 effectDef.m_durationPolicy != GameplayEffectDurationPolicy::Duration )
			{
				ImGui::TextDisabled( "--" );
			}
			else
			{
				ImGui::TextUnformatted( effectDef.GetStackExpirationPolicyString() );
			}

			ImGui::TableSetColumnIndex( 7 );
			if ( effectDef.m_durationPolicy == GameplayEffectDurationPolicy::Infinite )
			{
				ImGui::TextUnformatted( "Infinite" );
			}
			else
			{
				ImGui::Text( "%.2f s", effect.m_duration );
			}

			ImGui::TableSetColumnIndex( 8 );
			if ( effectDef.m_durationPolicy == GameplayEffectDurationPolicy::Infinite )
			{
				ImGui::TextDisabled( "--" );
			}
			else
			{
				float remainingSeconds = effect.m_duration - effect.m_elapsedSeconds;
				if ( remainingSeconds < 0.f )
				{
					remainingSeconds = 0.f;
				}

				ImGui::Text( "%.2f s", remainingSeconds );
			}

			ImGui::TableSetColumnIndex( 9 );
			DrawGameplayTagList( effectDef.m_applicationRequiredTags );

			ImGui::TableSetColumnIndex( 10 );
			DrawGameplayTagList( effectDef.m_applicationBlockedTags );

			ImGui::TableSetColumnIndex( 11 );
			if ( effect.m_tag.IsValid() )
			{
				ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( effect.m_tag ).c_str() );
			}
			else if ( effectDef.m_grantedTag.IsValid() )
			{
				ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( effectDef.m_grantedTag ).c_str() );
			}
			else
			{
				ImGui::TextDisabled( "--" );
			}

			ImGui::TableSetColumnIndex( 12 );
			if ( effectDef.m_gameplayCueTag.IsValid() )
			{
				ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( effectDef.m_gameplayCueTag ).c_str() );
			}
			else
			{
				ImGui::TextDisabled( "--" );
			}
		}

		ImGui::EndTable();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASActiveGameplayCues( Character const& character )
{
	std::vector< std::unique_ptr< GameplayCueNotify_Actor > > const& activeGameplayCues = GameplayCueManager::Get().GetActiveActorCues();
	if ( ImGui::BeginTable( "ActiveGameplayCuesTable", 2, DEBUG_TABLE_FLAGS ) )
	{
		ImGui::TableSetupColumn( "Gameplay Cue", ImGuiTableColumnFlags_WidthStretch, 3.f );
		ImGui::TableSetupColumn( "State", ImGuiTableColumnFlags_WidthStretch, 1.f );
		ImGui::TableHeadersRow();

		for ( std::unique_ptr< GameplayCueNotify_Actor > const& gameplayCue : activeGameplayCues )
		{
			if ( !gameplayCue || gameplayCue->m_owner != &character )
			{
				continue;
			}

			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex( 0 );

			if ( gameplayCue->m_tag.IsValid() )
			{
				ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( gameplayCue->m_tag ).c_str() );
			}
			else
			{
				ImGui::TextDisabled( "--" );
			}

			ImGui::TableSetColumnIndex( 1 );
			ImGui::TextColored( ImVec4( 0.65f, 0.85f, 0.58f, 1.f ), "Active" );
		}
		ImGui::EndTable();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASOwnedTags( AbilitySystemComponent const& asc )
{
	std::map< GameplayTag, int > const& ownedTags = asc.GetOwnedTags();

	if ( ImGui::BeginTable( "OwnedTagsTable", 3, DEBUG_TABLE_FLAGS ) )
	{
		ImGui::TableSetupColumn( "Tag", ImGuiTableColumnFlags_WidthStretch, 3.f );
		ImGui::TableSetupColumn( "ID", ImGuiTableColumnFlags_WidthFixed, 70.f );
		ImGui::TableSetupColumn( "Count", ImGuiTableColumnFlags_WidthFixed, 70.f );
		ImGui::TableHeadersRow();

		for ( auto const& [tag, count] : ownedTags )
		{
			if ( !tag.IsValid() )
			{
				continue;
			}
			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( tag ).c_str() );

			ImGui::TableSetColumnIndex( 1 );
			ImGui::Text( "%d", tag.m_id );

			ImGui::TableSetColumnIndex( 2 );
			ImGui::Text( "%d", count );
		}

		ImGui::EndTable();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASSectionHeader( char const* title )
{
	ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.80f, 0.65f, 0.99f, 1.f ) );
	ImGui::PushStyleVar( ImGuiStyleVar_SeparatorTextAlign, ImVec2( 0.5f, 0.5f ) );
	ImGui::PushStyleVar( ImGuiStyleVar_SeparatorTextPadding, ImVec2( 12.f, 6.f ) );

	ImGui::SeparatorText( title );

	ImGui::PopStyleVar( 2 );
	ImGui::PopStyleColor();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGASBrowser()
{
	if ( m_showEffectDefinitions )
	{
		DrawEffectDefinitions();
	}
	if ( m_showTagDefinitions )
	{
		DrawGameplayTags();
	}
	if ( m_showAbilityDefinitions )
	{
		DrawAbilityDefinitions();
	}
	if ( m_showCueBrowser )
	{
		DrawGameplayCues();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawEffectDefinitions()
{
	if ( !ImGui::Begin( "GameplayEffect", &m_showEffectDefinitions ) )
	{
		ImGui::End();
		return;
	}

	for ( GameplayEffectDefinition const* effectDef : GameplayEffectDefinition::s_definitions )
	{
		if ( !effectDef )
		{
			continue;
		}

		ImGui::PushID( effectDef );
		ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.80f, 0.65f, 0.99f, 1.f ) );

		if ( effectDef->m_durationPolicy == GameplayEffectDurationPolicy::Duration )
		{
			if ( effectDef->m_periodSeconds > 0.f )
			{
				ImGui::Text( "%s [Duration: %.2fs | Period: %.2fs]", effectDef->m_id.c_str(), effectDef->m_durationSeconds, effectDef->m_periodSeconds );
			}
			else if ( effectDef->m_durationSeconds > 0.f )
			{
				ImGui::Text( "%s [Duration: %.2fs]", effectDef->m_id.c_str(), effectDef->m_durationSeconds );
			}
			else
			{
				ImGui::Text( "%s [Duration: Runtime]", effectDef->m_id.c_str() );
			}
		}
		else
		{
			ImGui::Text( "%s [%s]", effectDef->m_id.c_str(), effectDef->GetDurationPolicyString() );
		}

		ImGui::PopStyleColor();
		ImGui::Separator();

		constexpr ImGuiTableFlags modifierTableFlags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame;

		if ( ImGui::BeginTable( "ModifierTable", 3, modifierTableFlags ) )
		{
			ImGui::TableSetupColumn( "Attribute" );
			ImGui::TableSetupColumn( "Operation" );
			ImGui::TableSetupColumn( "Magnitude" );
			ImGui::TableHeadersRow();

			for ( GameplayModifierDefinition* modifierDef : effectDef->m_modifiers )
			{
				if ( !modifierDef )
				{
					continue;
				}

				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex( 0 );
				ImGui::TextUnformatted( modifierDef->m_attribute.GetName().c_str() );

				ImGui::TableSetColumnIndex( 1 );
				ImGui::TextUnformatted( modifierDef->GetOperationString() );

				ImGui::TableSetColumnIndex( 2 );
				ImGui::Text( "%.2f", modifierDef->m_magnitude );
			}

			ImGui::EndTable();
		}

		ImGui::Spacing();
		ImGui::PopID();
	}

	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGameplayTags()
{
	if ( !ImGui::Begin( "GameplayTags", &m_showTagDefinitions ) )
	{
		ImGui::End();
		return;
	}

	if ( ImGui::BeginTable( "GameplayTagTable", 2, GAS_BROWSER_TABLE_FLAGS ) )
	{
		ImGui::TableSetupColumn( "Tag", ImGuiTableColumnFlags_WidthStretch, 3.f );
		ImGui::TableSetupColumn( "ID", ImGuiTableColumnFlags_WidthFixed, 80.f );
		ImGui::TableHeadersRow();

		GameplayTagNode const* root = GameplayTagManager::Get().GetRootNode();

		if ( root )
		{
			for ( GameplayTagNode const* child : root->m_children )
			{
				DrawGameplayTagTableNode( child );
			}
		}

		ImGui::EndTable();
	}

	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGameplayTagTableNode( GameplayTagNode const* node )
{
	if ( !node )
	{
		return;
	}

	bool const isLeaf = node->m_children.empty();

	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex( 0 );

	ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_DrawLinesToNodes | ImGuiTreeNodeFlags_SpanAllColumns;

	if ( isLeaf )
	{
		nodeFlags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}

	bool const isOpen = ImGui::TreeNodeEx( node, nodeFlags, "%s", node->m_tag.c_str() );

	ImGui::TableSetColumnIndex( 1 );

	if ( node->m_id >= 0 )
	{
		ImGui::Text( "%d", node->m_id );
	}
	else
	{
		ImGui::TextUnformatted( "--" );
	}

	if ( isOpen && !isLeaf )
	{
		for ( GameplayTagNode const* child : node->m_children )
		{
			DrawGameplayTagTableNode( child );
		}

		ImGui::TreePop();
	}
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawAbilityDefinitions()
{
	if ( !ImGui::Begin( "GameplayAbilities", &m_showAbilityDefinitions ) )
	{
		ImGui::End();
		return;
	}

	GameplayTagManager const& tagManager = GameplayTagManager::Get();
	GameplayAbilityDefinition const* selectedDefinition = nullptr;

	for ( GameplayAbilityDefinition const* definition : GameplayAbilityDefinition::s_definitions )
	{
		if ( !definition || !definition->m_tag.IsValid() )
		{
			continue;
		}

		if ( tagManager.GetTagName( definition->m_tag ) == m_selectedAbilityDefinitionTag )
		{
			selectedDefinition = definition;
			break;
		}
	}

	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##AbilityDefinitionSearch", "Search abilities...", m_abilityDefinitionSearch, IM_ARRAYSIZE( m_abilityDefinitionSearch ) );

	ImGuiTextFilter filter( m_abilityDefinitionSearch );
	float const listHeight = std::clamp( ImGui::GetContentRegionAvail().y * 0.35f, 100.f, 240.f );

	if ( ImGui::BeginChild( "AbilityDefinitionList", ImVec2( 0.f, listHeight ), ImGuiChildFlags_Borders ) )
	{
		bool hasVisibleDefinition = false;

		for ( GameplayAbilityDefinition const* definition : GameplayAbilityDefinition::s_definitions )
		{
			if ( !definition || !definition->m_tag.IsValid() )
			{
				continue;
			}

			std::string const& tagName = tagManager.GetTagName( definition->m_tag );

			if ( !filter.PassFilter( tagName.c_str() ) )
			{
				continue;
			}

			hasVisibleDefinition = true;

			bool const isSelected = tagName == m_selectedAbilityDefinitionTag;

			ImGui::PushID( definition );

			if ( ImGui::Selectable( tagName.c_str(), isSelected ) )
			{
				m_selectedAbilityDefinitionTag = tagName;
				selectedDefinition = definition;
			}

			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "%s", tagName.c_str() );
			}

			ImGui::PopID();
		}

		if ( !hasVisibleDefinition )
		{
			ImGui::TextWrapped( "No matching ability definitions." );
		}
	}

	ImGui::EndChild();

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if ( !selectedDefinition )
	{
		ImGui::TextWrapped( "%s", m_selectedAbilityDefinitionTag.empty() ? "Select an ability above to inspect its configuration." : "The selected ability definition is no longer available." );
		ImGui::End();
		return;
	}

	if ( ImGui::BeginChild( "AbilityDefinitionDetails", ImVec2( 0.f, 0.f ) ) )
	{
		GameplayAbilityDefinition const& definition = *selectedDefinition;

		DrawGASSectionHeader( "Common Configuration" );

		ImGui::TextWrapped( "Tag: %s", tagManager.GetTagName( definition.m_tag ).c_str() );
		ImGui::TextWrapped( "Type: %s", definition.m_type.c_str() );
		ImGui::Text( "Cooldown Duration: %.2f s", definition.m_cooldownDuration );
		ImGui::TextWrapped( "Cooldown Tag: %s", definition.m_cooldownTag.IsValid() ? tagManager.GetTagName( definition.m_cooldownTag ).c_str() : "--" );
		ImGui::TextWrapped( "Animation Trigger: %s", definition.m_animationTrigger.empty() ? "--" : definition.m_animationTrigger.c_str() );

		ImGui::Spacing();
		ImGui::TextUnformatted( "Activation Blocked Tags" );
		DrawGameplayTagList( definition.m_activationBlockedTags );

		ImGui::Spacing();

		ConfiguredAbilityDefinition const* configured = dynamic_cast< ConfiguredAbilityDefinition const* >( selectedDefinition );
		if ( configured )
		{
			DrawGASSectionHeader( "Behaviors" );
			ImGui::Text( "Behaviors: %zu", configured->m_actions.size() );
			for ( std::size_t index = 0; index < configured->m_actions.size(); ++index )
			{
				AbilityActionDefinition const& action = configured->m_actions [ index ];
				ImGui::PushID( static_cast< int >( index ) );
				char const* label = action.m_descriptor ? action.m_descriptor->GetDisplayName().c_str() : "Invalid behavior";
				if ( ImGui::TreeNode( "LiveBehavior", "%zu. %s", index + 1, label ) )
				{
					if ( action.m_descriptor && action.m_definition )
					{
						ImGui::Text( "Type: %s", action.m_descriptor->GetTypeName().c_str() );
						ImGui::Text( "Requires target: %s", action.m_definition->RequiresTarget() ? "Yes" : "No" );
						if ( auto const approach = action.m_definition->GetApproach() )
						{
							ImGui::Text( "Approach range: %.3f | Angle: %.2f", approach->m_range, approach->m_angleDegrees );
						}
						std::vector< std::string > events;
						action.m_definition->CollectAnimationEvents( events );
						for ( std::string const& event : events )
						{
							ImGui::BulletText( "Event: %s", event.c_str() );
						}
						ImGui::TextWrapped( "%s", action.m_sourceXml.c_str() );
					}
					else
					{
						ImGui::TextDisabled( "Behavior definition is unavailable." );
					}
					ImGui::TreePop();
				}
				ImGui::PopID();
			}
		}
		else
		{
			DrawGASSectionHeader( "Base Definition Fields" );

			ImGui::TextWrapped( "Effect: %s", definition.m_effectDef ? definition.m_effectDef->m_id.c_str() : "--" );
			ImGui::Text( "Range: %.2f", definition.m_range );
			ImGui::Text( "Radius: %.2f", definition.m_radius );
		}
	}

	ImGui::EndChild();
	ImGui::End();
}

//-----------------------------------------------------------------------------------------------
void GameDebugTools::DrawGameplayCues()
{
	if ( !ImGui::Begin( "GameplayCues", &m_showCueBrowser ) )
	{
		ImGui::End();
		return;
	}

	GameplayCueManager const& cueManager = GameplayCueManager::Get();

	ImGui::TextUnformatted( "Static Cues" );
	ImGui::Separator();

	if ( ImGui::BeginTable( "StaticCueTable", 1, GAS_BROWSER_TABLE_FLAGS ) )
	{
		ImGui::TableSetupColumn( "Tag" );
		ImGui::TableHeadersRow();

		for ( auto const& cueEntry : cueManager.m_staticCues )
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( cueEntry.first ).c_str() );
		}

		ImGui::EndTable();
	}

	ImGui::Spacing();
	ImGui::TextUnformatted( "Active Actor Cues" );
	ImGui::Separator();

	if ( ImGui::BeginTable( "ActorCueTable", 3, GAS_BROWSER_TABLE_FLAGS ) )
	{
		ImGui::TableSetupColumn( "Tag" );
		ImGui::TableSetupColumn( "Owner ID" );
		ImGui::TableSetupColumn( "Owner Type" );
		ImGui::TableHeadersRow();

		for ( auto const& actorCue : cueManager.GetActiveActorCues() )
		{
			if ( !actorCue )
			{
				continue;
			}

			Actor const* owner = actorCue->m_owner;

			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( GameplayTagManager::Get().GetTagName( actorCue->m_tag ).c_str() );

			ImGui::TableSetColumnIndex( 1 );

			if ( owner )
			{
				ImGui::Text( "%u", owner->m_handle.GetData() );
			}
			else
			{
				ImGui::TextDisabled( "None" );
			}

			ImGui::TableSetColumnIndex( 2 );

			if ( Projectile const* projectile = dynamic_cast< Projectile const* >( owner ) )
			{
				ImGui::TextUnformatted( projectile->m_projectileDef.m_id.c_str() );
			}
			else if ( Character const* character = dynamic_cast< Character const* >( owner ) )
			{
				ImGui::TextUnformatted( character->m_definition.m_id.c_str() );
			}
			else
			{
				ImGui::TextDisabled( "None" );
			}
		}

		ImGui::EndTable();
	}

	ImGui::End();
}
