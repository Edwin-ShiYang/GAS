#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerAbilityPreviewPanel.hpp"
#include "Game/AbilityPreviewSession.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/DesignerAbilityDocument.hpp"
#include "Game/DesignerUI.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"
#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <cmath>
#include <vector>

//-----------------------------------------------------------------------------------------------
static bool IsPreviewModel( CharacterDefinition const* model )
{
	return model && !model->m_id.empty() && !model->m_skeletalMesh.empty() && model->m_ascDef &&
		model->m_animationGraphDef && model->m_animationSetDef;
}

//-----------------------------------------------------------------------------------------------
static CharacterDefinition const& ChooseTargetModel( CharacterDefinition const& caster )
{
	CharacterDefinition const* target = &caster;
	for ( CharacterDefinition const* model : CharacterDefinition::s_definitions )
	{
		if ( !IsPreviewModel( model ) || model == &caster )
		{
			continue;
		}
		if ( model->m_factionTag != caster.m_factionTag )
		{
			if ( model->m_id == "Skeleton" || model->m_id == "Player" )
			{
				return *model;
			}
			if ( target->m_factionTag == caster.m_factionTag )
			{
				target = model;
			}
		}
		else if ( target == &caster )
		{
			target = model;
		}
	}
	return *target;
}

//-----------------------------------------------------------------------------------------------
static int GetCasterPreference( CharacterDefinition const& model, std::string const& ability, GameplayTag const& tag )
{
	bool const isPlayer = model.m_id == "Player";
	if ( !ability.empty() && model.m_primaryAbility == ability )
	{
		return isPlayer ? 0 : 1;
	}
	if ( tag.IsValid() )
	{
		for ( GrantedAbilityDefinition const& grant : model.m_ascDef->m_grantedAbilityDefs )
		{
			if ( grant.m_abilityDef && grant.m_abilityDef->m_tag == tag )
			{
				return isPlayer ? 0 : 2;
			}
		}
	}
	return isPlayer ? 3 : 4;
}

//-----------------------------------------------------------------------------------------------
static std::vector< std::string > GetModelChoices( std::string const& ability, std::string& casterId, std::string& targetId )
{
	std::vector< std::string > choices;
	CharacterDefinition const* caster        = nullptr;
	CharacterDefinition const* defaultCaster = nullptr;
	int                        bestRank      = 5;
	GameplayTag const          tag           = GameplayTagManager::Get().RequestTag( ability );
	for ( CharacterDefinition const* model : CharacterDefinition::s_definitions )
	{
		if ( !IsPreviewModel( model ) )
		{
			continue;
		}
		choices.push_back( model->m_id );
		int const rank = GetCasterPreference( *model, ability, tag );
		if ( rank < bestRank )
		{
			defaultCaster = model;
			bestRank      = rank;
		}
		if ( model->m_id == casterId )
		{
			caster = model;
		}
	}
	if ( !caster )
	{
		caster   = defaultCaster;
		casterId = caster ? caster->m_id : "";
	}
	if ( std::find( choices.begin(), choices.end(), targetId ) == choices.end() )
	{
		targetId = caster ? ChooseTargetModel( *caster ).m_id : "";
	}
	return choices;
}

//-----------------------------------------------------------------------------------------------
static char const* GetPreviewIssue( AbilityEditorDocument const& document, bool hasInvalidEdits, bool hasModels, float distance )
{
	if ( hasInvalidEdits )
	{
		return "Correct the highlighted fields before previewing.";
	}
	if ( !document.IsNewAbility() && !document.GetSavedDraft() )
	{
		return "Select an ability to preview.";
	}
	if ( document.m_draft.m_type != "Configured" )
	{
		return "Preview requires a Configured ability.";
	}
	if ( !hasModels )
	{
		return "No character models are available for preview.";
	}
	if ( !std::isfinite( distance ) || distance <= 0.f )
	{
		return "Enter a finite target distance greater than zero.";
	}
	return nullptr;
}

//-----------------------------------------------------------------------------------------------
static std::string QueueDraftPreview( AbilityEditorDocument const& document, AbilityPreviewSession& session,
	std::string const& casterId, std::string const& targetId, float distance )
{
	std::vector< std::string > const issues = document.Validate();
	if ( !issues.empty() )
	{
		return issues.front();
	}
	tinyxml2::XMLDocument xml;
	tinyxml2::XMLElement const* element = document.Patch( xml );
	tinyxml2::XMLPrinter printer;
	if ( !element || !element->Accept( &printer ) )
	{
		return "Cannot build a preview from this ability draft.";
	}
	session.RequestPlay( printer.CStr(), casterId, targetId, distance );
	return {};
}

//-----------------------------------------------------------------------------------------------
static void DrawPreviewImage( AbilityPreviewSession const& session )
{
	ID3D11ShaderResourceView* image     = session.GetImage();
	float const               aspect    = session.GetImageAspect();
	ImVec2 const              available = ImGui::GetContentRegionAvail();
	if ( !image || !std::isfinite( aspect ) || aspect <= 0.f || available.x < 1.f )
	{
		return;
	}
	float const height = std::max( available.y, ImGui::GetFontSize() * 8.f );
	float const width  = std::min( available.x, height * aspect );
	ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ( available.x - width ) * 0.5f );
	ImGui::Image( reinterpret_cast< ImTextureID >( image ), ImVec2( width, width / aspect ) );
}

//-----------------------------------------------------------------------------------------------
static bool DrawNextPreviewButton( char const* label )
{
	ImGuiStyle const& style = ImGui::GetStyle();
	float const       width = ImGui::CalcTextSize( label ).x + 2.f * style.FramePadding.x;
	float const       right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
	if ( ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right )
	{
		ImGui::SameLine();
	}
	return ImGui::Button( label );
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityPreviewPanel::Draw( AbilityEditorDocument const& document, AbilityPreviewSession& session, bool hasGame, bool hasInvalidEdits )
{
	if ( !hasGame )
	{
		session.SetVisible( true );
	}
	if ( m_selectedAbility != document.m_draft.m_tag )
	{
		m_selectedAbility = document.m_draft.m_tag;
		m_casterId.clear();
		m_targetId.clear();
		m_error.clear();
	}
	std::vector< std::string > const choices = GetModelChoices( m_selectedAbility, m_casterId, m_targetId );
	AbilityPreviewStatus const&       status = session.GetStatus();
	ImGui::BeginDisabled( hasGame );
	DesignerUI::ChoiceProperty( "Caster model", m_casterId, choices );
	DesignerUI::ChoiceProperty( "Target model", m_targetId, choices );
	DesignerUI::FloatProperty( "Target distance (m)", m_targetDistance, "%.2f", 0.25f );
	char const* issue = hasGame ? "Stop the game to preview this ability." :
		GetPreviewIssue( document, hasInvalidEdits, !choices.empty(), m_targetDistance );
	ImGui::BeginDisabled( issue != nullptr );
	if ( DesignerUI::PrimaryButton( status.m_hasWorld && status.m_abilityTag == m_selectedAbility ? "Replay" : "Preview" ) )
	{
		m_error = QueueDraftPreview( document, session, m_casterId, m_targetId, m_targetDistance );
	}
	ImGui::EndDisabled();
	ImGui::BeginDisabled( !status.m_hasWorld );
	if ( DrawNextPreviewButton( "Reset targets" ) )
	{
		m_error.clear();
		session.RequestResetTargets();
	}
	if ( DrawNextPreviewButton( "Stop" ) )
	{
		m_error.clear();
		session.RequestStop();
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if ( issue )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, issue );
	}
	if ( hasGame )
	{
		return;
	}
	std::string const& error = m_error.empty() ? status.m_error : m_error;
	if ( !error.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Error, error.c_str() );
	}
	if ( status.m_hasWorld )
	{
		ImGui::TextWrapped( "%s   %s", status.m_abilityTag.c_str(), status.m_casting ? "Active" : "Idle" );
		ImGui::TextWrapped( "Target health %.1f / %.1f%s", status.m_targetHealth, status.m_targetMaxHealth, status.m_targetAlive ? "" : "   Dead" );
		DrawPreviewImage( session );
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerAbilityPreviewPanel::DetachSession()
{
	*this = DesignerAbilityPreviewPanel {};
}
