#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerTools.hpp"
#include "Game/DesignerAssetBrowser.hpp"
#include "Game/DesignerAnimationGraphPanel.hpp"
#include "Game/AbilityAssetLoader.hpp"
#include "Game/GameplayEffectAssetLibrary.hpp"
#include "Game/AbilityPreviewSession.hpp"
#include "Game/DesignerAbilityGraphPanel.hpp"
#include "Game/DesignerAbilityPreviewPanel.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/DesignerWorkspaceRegion.hpp"
#include "Game/DesignerEffectPanel.hpp"
#include "Game/DesignerParticlePanel.hpp"
#include "Game/DesignerKeyBindingsPanel.hpp"
#include "Game/PlayerAbilityBinding.hpp"
#include "Game/DesignerAbilityDetailsPanel.hpp"
#include "Game/DesignerAbilitySchema.hpp"
#include "Game/DesignerConfiguredAbilityPanel.hpp"
#include "Game/DesignerAbilityTimelinePanel.hpp"
#include "Game/DesignerAbilityEquipmentPanel.hpp"
#include "Game/DesignerEnemyLoadoutPanel.hpp"
#include "Game/DesignerAttributePanel.hpp"
#include "Game/DesignerCharacterPanel.hpp"
#include "Game/PlayerController.hpp"
#include "Game/AbilityTuningSession.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/DesignerAbilityDocument.hpp"
#include "Game/GameCommon.hpp"

#include "Engine/Core/Engine.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/Core/Vertex.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"
#include "ThirdParty/imGUI/imgui.h"
#include "ThirdParty/imGUI/imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <charconv>
#include <system_error>
#include <memory>
#include <string>
#include <variant>
#include <utility>
#include <vector>

namespace
{
	using XmlDocument = tinyxml2::XMLDocument;
	using XmlElement = tinyxml2::XMLElement;

	constexpr char TAG_FILE [] = "Data/Definitions/GameplayTagDefinitions.xml";

	//-----------------------------------------------------------------------------------------------
	AbilityTuningValues GetDraftTuningValues( AbilityDraft const& draft )
	{
		AbilityTuningValues values;
		values.m_tag = draft.m_tag;
		values.m_type = draft.m_type;
		values.m_cooldownDuration = draft.m_cooldownDuration;
		values.m_canBeCanceled = draft.m_canBeCanceled;
		values.m_cancelAbilitiesWithTags.reserve( draft.m_cancelAbilitiesWithTags.size() );
		for ( std::string const& tagName : draft.m_cancelAbilitiesWithTags )
		{
			values.m_cancelAbilitiesWithTags.push_back( GameplayTagManager::Get().RequestTag( tagName ) );
		}
		values.m_animationTrigger = draft.m_animationTrigger;
		values.m_allowMovementWhileCasting = draft.m_allowMovementWhileCasting;
		return values;
	}


	GameplayAbilityDefinition const* FindLoadedAbility( std::string const& tagName )
	{
		GameplayTag const tag = GameplayTagManager::Get().RequestTag( tagName );
		if ( !tag.IsValid() )
		{
			return nullptr;
		}
		for ( GameplayAbilityDefinition const* definition : GameplayAbilityDefinition::s_definitions )
		{
			if ( definition && definition->m_tag == tag )
			{
				return definition;
			}
		}
		return nullptr;
	}

	bool FindTagLabel( GameplayTagNode const* node, int tagId, std::string& label )
	{
		if ( !node )
		{
			return false;
		}
		for ( GameplayTagNode const* child : node->m_children )
		{
			if ( !child )
			{
				continue;
			}
			if ( child->m_id == tagId )
			{
				label = child->m_tag;
				return true;
			}
			if ( FindTagLabel( child, tagId, label ) )
			{
				label = child->m_tag + "." + label;
				return true;
			}
		}
		return false;
	}

	std::string GetLiveTagLabel( GameplayTag const& tag )
	{
		if ( !tag.IsValid() )
		{
			return "None";
		}
		std::string label;
		return FindTagLabel( GameplayTagManager::Get().GetRootNode(), tag.m_id, label ) ? label : "Unknown";
	}

	//-----------------------------------------------------------------------------------------------
	char const* GetUnloadedAbilityMessage( AbilityEditorDocument const& document )
	{
		return document.GetSource().m_isAsset ? "Save this asset and restart the application to load it." : "Save and restart the application to load this skill.";
	}

	//-----------------------------------------------------------------------------------------------
	bool ValidateConfiguredMetadata( AbilityEditorDocument const& document, GameplayAbilityDefinition const& loaded, std::string& error )
	{
		if ( document.IsNewAbility() || document.m_selected < 0 || document.m_selected >= static_cast< int >( document.m_abilities.size() ) )
		{
			error = GetUnloadedAbilityMessage( document );
			return false;
		}
		AbilityDraft const& draft = document.m_draft;
		AbilityDraft const& saved = document.m_abilities [ document.m_selected ];
		if ( draft.m_tag != saved.m_tag || draft.m_type != saved.m_type || draft.m_cooldownTag != saved.m_cooldownTag || draft.m_blockedTags != saved.m_blockedTags )
		{
			error = "Apply keeps the skill identity, cooldown tag and activation blocked tags. Restore those fields first.";
			return false;
		}
		if ( loaded.m_type != "Configured" || !dynamic_cast< ConfiguredAbilityDefinition const* >( &loaded ) )
		{
			error = "The draft type must match the running skill before applying.";
			return false;
		}
		GameplayTagManager& tags = GameplayTagManager::Get();
		GameplayTag const cooldownTag = draft.m_cooldownTag.empty() ? GameplayTag() : tags.RequestTag( draft.m_cooldownTag );
		if ( ( !draft.m_cooldownTag.empty() && !cooldownTag.IsValid() ) || cooldownTag != loaded.m_cooldownTag || draft.m_blockedTags.size() != loaded.m_activationBlockedTags.size() )
		{
			error = "Cooldown and activation tags must match the running skill before applying.";
			return false;
		}
		for ( std::size_t index = 0; index < draft.m_blockedTags.size(); ++index )
		{
			GameplayTag const blockedTag = tags.RequestTag( draft.m_blockedTags [ index ] );
			if ( !blockedTag.IsValid() || blockedTag != loaded.m_activationBlockedTags [ index ] )
			{
				error = "Activation blocked tags must match the running skill before applying.";
				return false;
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool TryBuildTuningValues( AbilityEditorDocument const& document, AbilityTuningValues& values, std::string& error )
	{
		error.clear();
		AbilityTuningValues candidate = GetDraftTuningValues( document.m_draft );
		for ( std::size_t index = 0; index < candidate.m_cancelAbilitiesWithTags.size(); ++index )
		{
			if ( !candidate.m_cancelAbilitiesWithTags [ index ].IsValid() )
			{
				error = "Cancellation target is not loaded: " + document.m_draft.m_cancelAbilitiesWithTags [ index ];
				return false;
			}
		}
		if ( candidate.m_type == "Configured" )
		{
			GameplayAbilityDefinition const* loaded = FindLoadedAbility( candidate.m_tag );
			if ( !loaded )
			{
				error = GetUnloadedAbilityMessage( document );
				return false;
			}
			if ( !ValidateConfiguredMetadata( document, *loaded, error ) )
			{
				return false;
			}
			XmlDocument xml;
			XmlElement* element = document.Patch( xml );
			if ( !element )
			{
				error = "Cannot build the current skill draft. Reload XML after saving or discarding edits.";
				return false;
			}
			if ( element->Attribute( "effect" ) )
			{
				error = "Configured effects belong inside Behaviors, not on the skill root.";
				return false;
			}
			if ( !ConfiguredAbilityDefinition::ParseActions( *element, candidate.m_actions, error ) )
			{
				return false;
			}
		}
		values = std::move( candidate );
		return true;
	}

	struct DraftRuntimeView
	{
		AbilityTuningValues m_values;
		AbilityTuningStatus m_runtime;
		std::string m_conversionError;
		bool m_hasValues = false;
	};

	bool SupportsRegisteredTuning( AbilityEditorDocument const& document )
	{
		DesignerAbilitySchema const* schema = document.GetSchema();
		if ( !schema )
		{
			return true;
		}
		for ( DesignerField const& field : schema->m_fields )
		{
			bool const isRootField = field.m_xmlElementPath.empty();
			bool const supportsCooldown = isRootField && field.GetType() == DesignerFieldType::Float && field.m_xmlAttribute == "cooldownDuration";
			bool const supportsAnimation = isRootField && document.m_draft.m_type == "Configured" && field.GetType() == DesignerFieldType::Text && field.m_xmlAttribute == "animationTrigger";
			if ( !supportsCooldown && !supportsAnimation )
			{
				return false;
			}
		}
		return true;
	}


	std::string ShortAbilityName( std::string const& tag )
	{
		return tag.compare( 0, 8, "Ability." ) == 0 ? tag.substr( 8 ) : tag;
	}

	//-----------------------------------------------------------------------------------------------
	std::string GetAbilityName( AbilityDraft const& ability, AbilityEditorSource const& source )
	{
		return source.m_isAsset && !source.m_displayName.empty() ? source.m_displayName : ShortAbilityName( ability.m_tag );
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawAbilityRow( std::string const& name, char const* id, bool selected )
	{
		if ( name.find( "##" ) == std::string::npos )
		{
			return ImGui::Selectable( ( name + id ).c_str(), selected );
		}
		ImVec2 const position = ImGui::GetCursorScreenPos();
		bool const pressed    = ImGui::Selectable( id, selected, 0, ImVec2( 0.f, ImGui::GetTextLineHeight() ) );
		ImGui::RenderText( position, name.c_str(), nullptr, false );
		return pressed;
	}

	float ToolbarButtonWidth( char const* label )
	{
		return std::ceil( ImGui::CalcTextSize( label, nullptr, true ).x + ImGui::GetStyle().FramePadding.x * 2.f );
	}

	void ContinueToolbar( float width )
	{
		float const right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		if ( ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right )
		{
			ImGui::SameLine();
		}
	}

	void ItemTooltip( char const* message )
	{
		if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) && ImGui::BeginTooltip() )
		{
			ImGui::PushTextWrapPos( ImGui::GetFontSize() * 45.f );
			ImGui::TextUnformatted( message );
			ImGui::PopTextWrapPos();
			ImGui::EndTooltip();
		}
	}

	struct Issue
	{
		std::string m_message;
		bool m_focusDraft = false;
	};


	std::string SourceIssueMessage( std::string const& message )
	{
		constexpr char runtimePrefix [] = "Behavior #";
		constexpr std::size_t numberStart = sizeof( runtimePrefix ) - 1;
		if ( message.compare( 0, numberStart, runtimePrefix ) != 0 )
		{
			return message;
		}
		std::size_t const end = message.find_first_not_of( "0123456789", numberStart );
		if ( end == numberStart || end == std::string::npos || message.compare( end, 2, ": " ) != 0 )
		{
			return message;
		}
		std::string result = "Action #" + message.substr( numberStart, end - numberStart ) + ": ";
		std::string detail = message.substr( end + 2 );
		if ( detail.find( "type is not registered: " ) == 0 )
		{
			result += "Behavior ";
		}
		constexpr char exclusivePrefix [] = "only one behavior in exclusive group '";
		constexpr char exclusiveSuffix [] = "' is allowed.";
		std::size_t constexpr suffixLength = sizeof( exclusiveSuffix ) - 1;
		if ( detail.compare( 0, sizeof( exclusivePrefix ) - 1, exclusivePrefix ) == 0 && detail.size() >= suffixLength && detail.compare( detail.size() - suffixLength, suffixLength, exclusiveSuffix ) == 0 )
		{
			detail [ 0 ] = 'O';
			detail.replace( detail.size() - suffixLength, suffixLength, "' is allowed per skill." );
		}
		return result + detail;
	}

	bool IsDerivedDraftFailure( std::string const& message, bool hasSourceIssues )
	{
		return hasSourceIssues && message == "Cannot build the current skill draft. Reload XML after saving or discarding edits.";
	}

	void AddIssue( std::vector< Issue >& issues, std::string const& message, bool focusDraft = false )
	{
		if ( message.empty() )
		{
			return;
		}
		std::string const sourceMessage = SourceIssueMessage( message );
		for ( Issue& issue : issues )
		{
			if ( issue.m_message == sourceMessage )
			{
				issue.m_focusDraft = issue.m_focusDraft || focusDraft;
				return;
			}
		}
		issues.push_back( { sourceMessage, focusDraft } );
	}

	bool IsPreviewActorAlive( Actor const* actor, std::vector<Actor*> const& actors )
	{
		return actor && std::find( actors.begin(), actors.end(), actor ) != actors.end() && !actor->m_isDead;
	}

	void BuildRangePreview( std::vector<Vertex>& vertices, float range, float angle )
	{
		vertices.clear();
		if ( !std::isfinite( range ) || range <= 0.f || range > 1000.f || !std::isfinite( angle ) || angle <= 0.f || angle > 360.f )
		{
			return;
		}
		constexpr int SEGMENTS = 64;
		vertices.reserve( SEGMENTS * 27 + 48 );
		AddVertsForSector( vertices, Vec3::ZERO, range, 0.f, angle, Rgba8( 60, 190, 230, 45 ), SEGMENTS + 1 );
		Rgba8 const outline( 100, 225, 255, 220 );
		Vec3 previous( range * CosDegrees( -angle * 0.5f ), range * SinDegrees( -angle * 0.5f ), 0.f );
		if ( angle < 360.f )
		{
			AddVertsForLineSegment3D( vertices, Vec3::ZERO, previous, 0.035f, outline );
		}
		for ( int segment = 1; segment <= SEGMENTS; ++segment )
		{
			float const degrees = -angle * 0.5f + angle * static_cast< float >( segment ) / static_cast< float >( SEGMENTS );
			Vec3 next( range * CosDegrees( degrees ), range * SinDegrees( degrees ), 0.f );
			AddVertsForLineSegment3D( vertices, previous, next, 0.035f, outline );
			previous = next;
		}
		if ( angle < 360.f )
		{
			AddVertsForLineSegment3D( vertices, Vec3::ZERO, previous, 0.035f, outline );
		}
	}

}


namespace
{
	std::string ValueText( DesignerFieldValue const& value )
	{
		if ( float const* number = std::get_if<float>( &value ) )
		{
			char buffer [ 64 ] = {};
			auto const converted = std::to_chars( buffer, buffer + sizeof( buffer ), *number == 0.f ? 0.f : *number );
			return converted.ec == std::errc() ? std::string( buffer, converted.ptr ) : "Invalid";
		}
		if ( int const* number = std::get_if<int>( &value ) )
		{
			return std::to_string( *number );
		}
		if ( bool const* flag = std::get_if<bool>( &value ) )
		{
			return *flag ? "Yes" : "No";
		}
		std::string const& text = std::get<std::string>( value );
		return text.empty() ? "None" : text;
	}

	std::string JoinLabels( std::vector<std::string> const& labels )
	{
		std::string text;
		for ( std::string const& label : labels )
		{
			if ( !text.empty() )
			{
				text += ", ";
			}
			text += ShortAbilityName( label );
		}
		return text.empty() ? "None" : text;
	}

	struct RootChange
	{
		std::string m_id;
		std::string m_label;
		std::string m_saved;
		std::string m_draft;
		std::string m_live;
	};
}

//-----------------------------------------------------------------------------------------------
static DesignerAssetBrowserDirectories GetDesignerAssetDirectories()
{
	DesignerAssetBrowserDirectories directories;
	directories.m_abilities       = AbilityAssetLoader::DIRECTORY;
	directories.m_effects         = g_gameConfigBlackboard.GetValue( "gameplayEffectAssets", directories.m_effects );
	directories.m_characters      = g_gameConfigBlackboard.GetValue( "characterAssets", directories.m_characters );
	directories.m_asc             = g_gameConfigBlackboard.GetValue( "abilitySystemComponentAssets", directories.m_asc );
	directories.m_animationGraphs = g_gameConfigBlackboard.GetValue( "animationGraphAssets", "" );
	return directories;
}

struct DesignerTools::State
{
	//-----------------------------------------------------------------------------------------------
	explicit State( AbilityAssetLibrary const& assets )
		: m_assetBrowser( GetDesignerAssetDirectories() )
		, m_equipmentPanel( assets )
		, m_enemyLoadoutPanel( assets )
	{
	}

	enum class Domain { Abilities, Effects, Player, Enemies, Input, Particles, Attributes, Characters, AnimationGraphs };
	enum class Drawer { None, Assets, Changes, Issues, Runtime, XML };
	enum class Action { None, Apply, Save, Discard, Reload, RefreshEffects, Select, New };

	DesignerAssetBrowser m_assetBrowser;
	std::optional<DesignerAssetKey> m_pendingAssetOpen;
	std::string m_assetError;
	bool m_refreshBrowser = true;
	Domain m_lastAssetDomain = Domain::Abilities;
	AbilityEditorDocument m_document;
	DesignerAbilityDetailsPanel m_detailsPanel;
	DesignerConfiguredAbilityPanel m_configuredPanel;
	DesignerAbilityGraphPanel    m_graphPanel;
	DesignerAbilityTimelinePanel m_timelinePanel;
	DesignerAbilityPreviewPanel  m_previewPanel;
	AbilityPreviewSession*       m_preview = nullptr;
	DesignerAbilityEquipmentPanel m_equipmentPanel;
	DesignerEnemyLoadoutPanel m_enemyLoadoutPanel;
	AbilityTuningSession m_runtime;
	DesignerEffectPanel m_effectPanel;
	DesignerParticlePanel m_particlePanel;
	DesignerAttributePanel m_attributePanel;
	DesignerCharacterPanel m_characterPanel;
	DesignerAnimationGraphPanel      m_standaloneGraphPanel;
	std::optional<DesignerAssetEntry> m_openAnimationGraph;
	DesignerKeyBindingsPanel m_keyBindingsPanel;
	ImGuiTextFilter m_filter;
	std::string m_error;
	std::string m_status;
	bool m_hasSession    = false;
	bool m_loadAttempted = false;
	bool m_showRangePreview = true;
	bool m_abilityTabActive = true;
	bool m_graphDrawn       = false;
	mutable float m_previewRange = -1.f;
	mutable float m_previewAngle = -1.f;
	mutable std::vector<Vertex> m_previewVertices;
	bool m_confirmRequested = false;
	bool m_pendingReload = false;
	std::string m_pendingSelection;
	Action m_requestedAction = Action::None;
	int m_requestedSelection = -1;
	bool m_focusPlayer = false;
	Drawer m_drawer = Drawer::Assets;
	std::optional<Drawer> m_requestedDrawer;
	bool m_revealDetails = false;
	Domain m_domain = Domain::Abilities;
	bool m_resetLayout = false;
	float m_outputHeight = 0.f;
	float m_outputMax = 240.f;
	std::string m_rootFocus;


	bool HasDraftChanges() const
	{
		return m_document.HasChanges() || ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() );
	}

	//-----------------------------------------------------------------------------------------------
	DraftRuntimeView InspectDraft( std::vector< Actor* > const& actors ) const
	{
		DraftRuntimeView view;
		if ( !m_hasSession || !HasSelection() )
		{
			return view;
		}
		view.m_hasValues = TryBuildTuningValues( m_document, view.m_values, view.m_conversionError );
		if ( view.m_hasValues )
		{
			view.m_runtime = m_runtime.Inspect( view.m_values, actors );
		}
		else
		{
			view.m_runtime = m_runtime.Inspect( GetDraftTuningValues( m_document.m_draft ), actors );
			view.m_runtime.m_matchesRuntime = false;
			view.m_runtime.m_pendingMatchesDraft = false;
		}
		return view;
	}

	//-----------------------------------------------------------------------------------------------
	bool Reload( bool discardDraft = false )
	{
		m_loadAttempted = true;
		if ( !discardDraft && ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) )
		{
			m_error = "Discard or fix the highlighted field edits before reloading.";
			return false;
		}
		AbilityEditorDocument candidate = m_document;
		if ( discardDraft )
		{
			candidate.Discard();
		}
		std::string const effectDirectory = g_gameConfigBlackboard.GetValue( "gameplayEffectAssets", GameplayEffectAssetLibrary::DIRECTORY );
		if ( !candidate.LoadAssets( AbilityAssetLoader::DIRECTORY, effectDirectory, TAG_FILE, m_error ) )
		{
			return false;
		}
		m_document = std::move( candidate );
		m_runtime.CancelAllPending();
		m_detailsPanel.Reset();
		m_configuredPanel.Reset();
		m_graphPanel.Reset();
		m_status = "Abilities loaded.";
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool Save()
	{
		if ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() )
		{
			m_error = "Fix or discard the highlighted field edits before saving.";
			return false;
		}
		if ( !m_document.Save( m_error ) )
		{
			return false;
		}
		m_detailsPanel.Reset();
		m_graphPanel.Reset();
		m_status = m_document.GetSource().m_isAsset ? "Ability asset saved." : "Ability definitions saved.";
		m_refreshBrowser = true;
		if ( !m_document.GetSource().m_isAsset && !SupportsRegisteredTuning( m_document ) )
		{
			m_status = "XML saved. Restart to load registered fields.";
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void Apply( std::vector<Actor*> const& actors )
	{
		if ( !m_hasSession )
		{
			m_error = "No active session.";
			return;
		}
		if ( !HasSelection() )
		{
			m_error = "Select a skill first.";
			return;
		}
		if ( m_document.IsNewAbility() || !FindLoadedAbility( m_document.m_draft.m_tag ) )
		{
			m_error = GetUnloadedAbilityMessage( m_document );
			return;
		}
		if ( ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) || !SupportsRegisteredTuning( m_document ) )
		{
			m_error = ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) ? "Fix or discard the highlighted field edits before applying." : "Apply to Game cannot update these registered fields.";
			return;
		}
		if ( !m_document.RefreshEffects( m_error ) )
		{
			return;
		}
		std::vector<std::string> const errors = m_document.Validate();
		if ( !errors.empty() )
		{
			m_error = errors.front();
			return;
		}

		DraftRuntimeView const view = InspectDraft( actors );
		if ( !view.m_hasValues )
		{
			m_error = view.m_conversionError;
			return;
		}
		if ( !view.m_runtime.m_found )
		{
			m_error = GetUnloadedAbilityMessage( m_document );
			return;
		}
		if ( m_runtime.RequestApply( view.m_values, actors, m_error ) )
		{
			AbilityTuningStatus const applied = m_runtime.Inspect( view.m_values, actors );
			m_status = applied.m_hasPending ? "Apply queued. Resume play to finish current casts; XML unchanged." : "Applied to game. XML unchanged.";
		}
	}

	//-----------------------------------------------------------------------------------------------
	void Discard()
	{
		m_runtime.CancelPending( m_document.m_draft.m_tag );
		m_document.Discard();
		m_detailsPanel.Reset();
		m_configuredPanel.Reset();
		m_graphPanel.Reset();
		m_error.clear();
		m_status = "Draft discarded; queued apply canceled. Applied values stay active.";
	}

	//-----------------------------------------------------------------------------------------------
	std::string const& GetSelectionKey( int index ) const
	{
		AbilityEditorSource const& source = *m_document.GetSource( index );
		return source.m_isAsset ? source.m_assetId : m_document.m_abilities [ index ].m_tag;
	}

	//-----------------------------------------------------------------------------------------------
	bool CompletePendingAction( bool discardDraft )
	{
		if ( m_pendingReload )
		{
			if ( !Reload( discardDraft ) )
			{
				return false;
			}
		}
		else
		{
			int index = 0;
			while ( index < static_cast< int >( m_document.m_abilities.size() ) && GetSelectionKey( index ) != m_pendingSelection )
			{
				++index;
			}
			if ( index == static_cast< int >( m_document.m_abilities.size() ) )
			{
				m_error = "The selected ability is no longer available.";
				return false;
			}
			if ( discardDraft )
			{
				Discard();
			}
			if ( !m_document.Select( index ) )
			{
				m_error = "Unable to select the ability.";
				return false;
			}
			m_detailsPanel.Reset();
			m_configuredPanel.Reset();
			m_graphPanel.Reset();
			m_error.clear();
			m_status.clear();
		}
		m_pendingReload = false;
		m_pendingSelection.clear();
		return true;
	}

	bool HasSelection() const
	{
		return m_document.IsNewAbility() || ( m_document.m_selected >= 0 && m_document.m_selected < static_cast< int >( m_document.m_abilities.size() ) );
	}

	//-----------------------------------------------------------------------------------------------
	std::string ApplyDisabledReason( DraftRuntimeView const& view, std::vector< std::string > const& errors ) const
	{
		if ( !m_hasSession )
		{
			return "No active session.";
		}
		if ( !HasSelection() )
		{
			return "Select a skill first.";
		}
		if ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() )
		{
			return "Fix or discard the highlighted field edits.";
		}
		if ( !errors.empty() )
		{
			return "Fix validation errors before applying.";
		}
		if ( m_document.IsNewAbility() || !view.m_runtime.m_found )
		{
			return GetUnloadedAbilityMessage( m_document );
		}
		if ( !SupportsRegisteredTuning( m_document ) )
		{
			return "Apply to Game cannot update these registered fields.";
		}
		if ( !view.m_hasValues )
		{
			return view.m_conversionError;
		}
		AbilityTuningStatus const& runtime = view.m_runtime;
		if ( runtime.m_requiresHolderValidation && runtime.m_grantedInstances == 0 )
		{
			return "Equip or grant this loaded skill to an actor before applying.";
		}
		if ( runtime.m_hasPending ? runtime.m_pendingMatchesDraft : runtime.m_matchesRuntime )
		{
			return runtime.m_hasPending ? "These values are already queued." : "These values are already applied.";
		}
		return {};
	}

	//-----------------------------------------------------------------------------------------------
	void ProcessRequestedAction( std::vector< Actor* > const& actors )
	{
		Action const action = m_requestedAction;
		int const selection = m_requestedSelection;
		m_requestedAction = Action::None;
		m_requestedSelection = -1;
		switch ( action )
		{
			case Action::Apply:
				Apply( actors );
				break;
			case Action::Save:
				Save();
				break;
			case Action::Discard:
				Discard();
				break;
			case Action::Reload:
				if ( HasDraftChanges() )
				{
					m_pendingReload = true;
					m_pendingSelection.clear();
					m_confirmRequested = true;
				}
				else
				{
					Reload();
				}
				break;
			case Action::Select:
				if ( HasDraftChanges() )
				{
					m_pendingReload = false;
					m_pendingSelection = GetSelectionKey( selection );
					m_confirmRequested = true;
				}
				else if ( m_document.Select( selection ) )
				{
					m_detailsPanel.Reset();
					m_configuredPanel.Reset();
					m_graphPanel.Reset();
					m_error.clear();
					m_status.clear();
				}
				break;
			case Action::RefreshEffects:
				if ( m_document.RefreshEffects( m_error ) )
				{
					m_status = "Effect list refreshed.";
				}
				break;
			case Action::New:
				if ( HasDraftChanges() || !m_configuredPanel.RequestCreate( m_document ) )
				{
					m_error = "Load abilities, then save or discard the current draft before creating an asset.";
				}
				break;
			case Action::None:
				break;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawRuntimeValues( AbilityTuningStatus const& runtime ) const
	{
		AbilityTuningValues const& live = runtime.m_liveValues;
		ImGui::Text( "Cooldown: %.3f s", live.m_cooldownDuration );
		ImGui::Text( "Can be canceled: %s", live.m_canBeCanceled ? "Yes" : "No" );
		ImGui::TextUnformatted( "Can cancel" );
		if ( live.m_cancelAbilitiesWithTags.empty() )
		{
			ImGui::TextDisabled( "None" );
		}
		for ( GameplayTag const& tag : live.m_cancelAbilitiesWithTags )
		{
			std::string const label = GetLiveTagLabel( tag );
			DesignerUI::WrappedText( DesignerUI::Tone::Text, label.c_str() );
		}
		if ( live.m_type == "Configured" )
		{
			ImGui::Text( "Animation: %s", live.m_animationTrigger.c_str() );
			ImGui::Text( "Allow movement: %s", live.m_allowMovementWhileCasting ? "Yes" : "No" );
			ImGui::Text( "Behaviors: %zu", live.m_actions.size() );
			for ( std::size_t index = 0; index < live.m_actions.size(); ++index )
			{
				AbilityActionDefinition const& action = live.m_actions [ index ];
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
			return;
		}

		if ( !runtime.m_effectId.empty() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, runtime.m_effectId.c_str() );
		}
	}

	std::vector< Issue > CollectIssues( std::vector< std::string > const& validation, DraftRuntimeView const& view ) const
	{
		std::vector< Issue > issues;
		for ( std::string const& message : validation )
		{
			AddIssue( issues, message, true );
		}
		if ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() )
		{
			AddIssue( issues, "Fix the highlighted field edits.", true );
		}
		if ( !IsDerivedDraftFailure( m_error, !validation.empty() ) )
		{
			AddIssue( issues, m_error );
		}
		if ( !IsDerivedDraftFailure( view.m_runtime.m_error, !validation.empty() ) )
		{
			AddIssue( issues, view.m_runtime.m_error );
		}
		if ( view.m_runtime.m_found && !m_document.IsNewAbility() && !IsDerivedDraftFailure( view.m_conversionError, !validation.empty() ) )
		{
			AddIssue( issues, view.m_conversionError );
		}
		return issues;
	}

	void DrawIssues( std::vector< Issue > const& issues )
	{
		if ( issues.empty() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No issues." );
		}
		for ( Issue const& issue : issues )
		{
			ImGui::PushID( issue.m_message.c_str() );
			bool const canFocus = issue.m_focusDraft && HasSelection();
			bool show = false;
			if ( canFocus )
			{
				show = ImGui::SmallButton( "Show" );
				ImGui::SameLine();
			}
			DesignerUI::WrappedText( DesignerUI::Tone::Error, issue.m_message.c_str() );
			if ( canFocus && ( show || ImGui::IsItemClicked() ) )
			{
				bool focused = false;
				if ( issue.m_message == "Fix the highlighted field edits." )
				{
					focused = m_configuredPanel.FocusInvalidEdit( m_document );
					if ( !focused && m_detailsPanel.FocusInvalidEdit( m_document ) )
					{
						if ( m_document.m_draft.m_type == "Configured" )
						{
							m_configuredPanel.FocusField( m_document, -1, {}, "" );
						}
						focused = true;
					}
				}
				if ( !focused && m_document.m_draft.m_type == "Configured" )
				{
					m_configuredPanel.FocusIssue( m_document, issue.m_message );
				}
				m_revealDetails = true;
			}
			ImGui::PopID();
		}
	}

	void DrawXML( bool valid ) const
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Select a skill to preview its XML." );
			return;
		}
		if ( ImGui::CollapsingHeader( "Source details" ) )
		{
			AbilityDraft const& draft = m_document.m_draft;
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, draft.m_tag.c_str() );
			ImGui::TextUnformatted( "Cooldown tag" );
			DesignerUI::WrappedText( DesignerUI::Tone::Text, draft.m_cooldownTag.empty() ? "--" : draft.m_cooldownTag.c_str() );
			ImGui::TextUnformatted( "Animation trigger" );
			DesignerUI::WrappedText( DesignerUI::Tone::Text, draft.m_animationTrigger.empty() ? "--" : draft.m_animationTrigger.c_str() );
			if ( m_document.m_selected >= 0 && m_document.m_selected < static_cast< int >( m_document.m_abilities.size() ) )
			{
				std::string const& sourceEffect = m_document.m_abilities [ m_document.m_selected ].m_effect;
				if ( !sourceEffect.empty() )
				{
					ImGui::TextUnformatted( "Source XML effect" );
					DesignerUI::WrappedText( DesignerUI::Tone::Text, sourceEffect.c_str() );
				}
			}
			if ( !draft.m_projectile.empty() )
			{
				ImGui::TextUnformatted( "Projectile" );
				DesignerUI::WrappedText( DesignerUI::Tone::Text, draft.m_projectile.c_str() );
			}
			for ( std::string const& tag : draft.m_blockedTags )
			{
				ImGui::BulletText( "%s", tag.c_str() );
			}
		}
		if ( !valid )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Resolve draft issues to preview XML." );
			return;
		}
		XmlDocument xml;
		if ( XmlElement* element = m_document.Patch( xml ) )
		{
			tinyxml2::XMLPrinter printer;
			element->Accept( &printer );
			ImGui::TextUnformatted( printer.CStr() );
		}
		else
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, "The XML preview is unavailable for this draft." );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawFiles() const
	{
		AbilityEditorSource const& source = m_document.GetSource();
		ImGui::TextUnformatted( source.m_isAsset ? "Ability asset" : "Ability definitions" );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, source.m_path.empty() ? AbilityAssetLoader::DIRECTORY : source.m_path.c_str() );
		if ( !source.m_assetId.empty() )
		{
			ImGui::TextUnformatted( "Asset ID" );
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, source.m_assetId.c_str() );
		}
		ImGui::TextUnformatted( "Effect assets" );
		std::string const effectDirectory = m_document.m_effectsDirectory.empty()
			? g_gameConfigBlackboard.GetValue( "gameplayEffectAssets", GameplayEffectAssetLibrary::DIRECTORY )
			: m_document.m_effectsDirectory;
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, effectDirectory.c_str() );
		ImGui::TextUnformatted( "Tag definitions" );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, TAG_FILE );
		if ( !m_document.m_lastBackupPath.empty() )
		{
			ImGui::TextUnformatted( "Last ability backup" );
			DesignerUI::WrappedText( DesignerUI::Tone::Text, m_document.m_lastBackupPath.c_str() );
		}
		if ( !m_document.m_lastTagBackupPath.empty() )
		{
			ImGui::TextUnformatted( "Last tag backup" );
			DesignerUI::WrappedText( DesignerUI::Tone::Text, m_document.m_lastTagBackupPath.c_str() );
		}
		if ( !m_status.empty() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, m_status.c_str() );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawTestPanel( AbilityTuningStatus const& runtime, PlayerController* controller )
	{
		if ( !m_hasSession )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No active session." );
			return;
		}
		if ( !HasSelection() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Select a skill to inspect its runtime state." );
			return;
		}
		AbilityDraft const& draft = m_document.m_draft;
		if ( runtime.m_hasPending )
		{
			if ( !runtime.m_pendingMatchesDraft || ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, "An earlier draft is queued." );
			}
			ImGui::Text( "Waiting for %d active cast(s)", runtime.m_activeInstances );
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Close Designer Tools and resume play to finish current casts." );
		}
		if ( runtime.m_hasPending && ImGui::Button( "Cancel queued apply" ) )
		{
			m_runtime.CancelPending( draft.m_tag );
		}
		if ( m_runtime.GetPendingCount() > 0 )
		{
			ImGui::Text( "Queued across skills: %zu", m_runtime.GetPendingCount() );
		}
		if ( runtime.m_found )
		{
			ImGui::Text( "Granted: %d | Casting: %d", runtime.m_grantedInstances, runtime.m_activeInstances );
		}
		if ( runtime.m_found && ImGui::CollapsingHeader( "Live values" ) )
		{
			DrawRuntimeValues( runtime );
		}
		if ( draft.m_type == "Melee" || draft.m_type == "AOE" )
		{
			ImGui::Checkbox( "Preview range at player", &m_showRangePreview );
			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( "Shows the draft at the player. It does not cast a skill or move an enemy's target." );
			}
			float const range = draft.m_type == "AOE" ? draft.m_radius : draft.m_hitRange;
			if ( range > 1000.f )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Range preview is limited to 1000 units." );
			}
		}
		DesignerUI::SectionTitle( "Player" );
		if ( controller )
		{
			auto const& bindings = controller->GetAbilityBindings();
			for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
			{
				PlayerAbilityBinding const& binding = bindings [ index ];
				bool const matches = binding.m_abilityTag.IsValid() && GameplayTagManager::Get().GetTagName( binding.m_abilityTag ) == draft.m_tag;
				std::string const line = "Slot " + std::to_string( index + 1 ) + ": " + ( binding.m_displayName.empty() ? "Empty" : binding.m_displayName );
				DesignerUI::WrappedText( matches ? DesignerUI::Tone::Accent : DesignerUI::Tone::Muted, line.c_str() );
			}
		}
		else
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Start a run to inspect player slots." );
		}
		if ( ImGui::Button( "Open Player", ImVec2( -1.f, 0.f ) ) )
		{
			m_focusPlayer = true;
		}
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "Configure equipped skills for this run." );
		}
	}

	void DrawStructure()
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Select a skill." );
		}
		else if ( m_document.m_draft.m_type == "Configured" )
		{
			m_configuredPanel.DrawStructure( m_document );
		}
		else
		{
			if ( ImGui::Selectable( "Ability settings", true ) )
			{
				m_revealDetails = true;
			}
			ItemTooltip( m_document.m_draft.m_tag.c_str() );
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawStatuses( DraftRuntimeView const& view ) const
	{
		bool const selected = HasSelection();
		bool const modified = HasDraftChanges();
		DesignerUI::Text( modified ? DesignerUI::Tone::Warning : DesignerUI::Tone::Muted, !selected ? "Draft: --" : ( modified ? "Draft: Modified" : "Draft: Saved" ) );
		ItemTooltip( !selected ? "Select a skill." : ( modified ? "This draft has unsaved edits." : "This draft matches its saved source." ) );
		ImGui::SameLine();
		AbilityTuningStatus const& live = view.m_runtime;
		char const* status = "Runtime: --";
		char const* tip = "Select a skill.";
		DesignerUI::Tone tone = DesignerUI::Tone::Muted;
		if ( !m_hasSession )
		{
			status = "No active session.";
			tip    = "Start a session to inspect or apply runtime values.";
		}
		else if ( selected )
		{
			if ( m_document.IsNewAbility() || !live.m_found )
			{
				status = "Runtime: Not loaded";
				tip = GetUnloadedAbilityMessage( m_document );
			}
			else if ( !SupportsRegisteredTuning( m_document ) )
			{
				status = "Runtime: Unverified";
				tip = "Apply to Game cannot update all registered fields.";
			}
			else if ( view.m_hasValues && !( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) && live.m_hasPending && live.m_pendingMatchesDraft )
			{
				status = "Runtime: Queued";
				tip = "The current draft will apply after active casts finish.";
				tone = DesignerUI::Tone::Warning;
			}
			else if ( live.m_hasPending )
			{
				status = "Runtime: Queue differs";
				tip = live.m_matchesRuntime && !( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) ? "This draft matches the running skill. An earlier draft is queued." : "An earlier draft is queued. Open Runtime to inspect or cancel it.";
				tone = DesignerUI::Tone::Warning;
			}
			else if ( view.m_hasValues && !( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) && live.m_matchesRuntime )
			{
				status = "Runtime: Applied";
				tip = "The current draft matches the running skill.";
				tone = DesignerUI::Tone::Success;
			}
			else
			{
				status = "Runtime: Different";
				tip = "The running skill differs from the draft or the draft contains unapplied edits.";
				tone = DesignerUI::Tone::Warning;
			}
		}
		DesignerUI::Text( tone, status );
		ItemTooltip( tip );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawConfirmation()
	{
		if ( m_confirmRequested )
		{
			ImGui::OpenPopup( "Unsaved ability draft" );
			m_confirmRequested = false;
		}
		if ( ImGui::BeginPopupModal( "Unsaved ability draft", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			if ( !m_pendingReload && m_pendingSelection.empty() )
			{
				ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
				return;
			}
			ImGui::TextUnformatted( "Save or discard your draft before continuing." );
			ImGui::BeginDisabled( ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) || !m_document.Validate().empty() );
			if ( ImGui::Button( "Save and continue" ) && Save() && CompletePendingAction( false ) )
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if ( ImGui::Button( "Discard and continue" ) && CompletePendingAction( true ) )
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if ( ImGui::Button( "Cancel" ) )
			{
				m_pendingReload = false;
				m_pendingSelection.clear();
				ImGui::CloseCurrentPopup();
			}
			if ( !m_error.empty() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, m_error.c_str() );
			}
			ImGui::EndPopup();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAbilityChoices( std::string const& preview )
	{
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( ImGui::InputTextWithHint( "##Search", "Search abilities", m_filter.InputBuf, IM_ARRAYSIZE( m_filter.InputBuf ) ) )
		{
			m_filter.Build();
		}
		if ( m_document.IsNewAbility() && m_filter.PassFilter( ( preview + " " + m_document.m_draft.m_tag ).c_str() ) )
		{
			DrawAbilityRow( preview + " *", "###NewDraft", true );
		}
		for ( int index = 0; index < static_cast< int >( m_document.m_abilities.size() ); ++index )
		{
			AbilityDraft const& ability       = m_document.m_abilities [ index ];
			bool const selected               = !m_document.IsNewAbility() && m_document.m_selected == index;
			AbilityEditorSource const& source = selected ? m_document.GetSource() : *m_document.GetSource( index );
			std::string const name            = GetAbilityName( ability, source );
			if ( !m_filter.PassFilter( ( name + " " + ability.m_tag ).c_str() ) )
			{
				continue;
			}
			ImGui::PushID( GetSelectionKey( index ).c_str() );
			if ( DrawAbilityRow( name, "###Ability", selected ) && !selected )
			{
				m_requestedAction = Action::Select;
				m_requestedSelection = index;
			}
			if ( selected )
			{
				ImGui::SetItemDefaultFocus();
			}
			ItemTooltip( ability.m_tag.c_str() );
			ImGui::PopID();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAbilityPicker()
	{
		ImGui::SetNextItemWidth( std::min( ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 16.f ) );
		std::string const preview = HasSelection() ? GetAbilityName( m_document.m_draft, m_document.GetSource() ) : "Select ability";
		bool const literalPreview = preview.find( "##" ) != std::string::npos;
		ImGuiComboFlags const flags = ImGuiComboFlags_HeightLarge | ( literalPreview ? ImGuiComboFlags_CustomPreview : 0 );
		if ( ImGui::BeginCombo( "##CurrentAbility", literalPreview ? nullptr : preview.c_str(), flags ) )
		{
			DrawAbilityChoices( preview );
			ImGui::EndCombo();
		}
		if ( literalPreview && ImGui::BeginComboPreview() )
		{
			ImGui::RenderText( ImGui::GetCursorScreenPos(), preview.c_str(), nullptr, false );
			ImGui::ItemSize( ImGui::CalcTextSize( preview.c_str() ) );
			ImGui::EndComboPreview();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAbilityActions( std::vector<Actor*> const& actors )
	{
		DraftRuntimeView const view = InspectDraft( actors );
		std::vector<std::string> const errors = m_document.Validate();
		ImGui::BeginDisabled( !m_document.IsLoaded() || HasDraftChanges() );
		if ( ImGui::Button( "New" ) )
		{
			m_requestedAction = Action::New;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled( !HasSelection() || ( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) || !m_document.HasChanges() || !errors.empty() );
		if ( ImGui::Button( "Save XML" ) )
		{
			m_requestedAction = Action::Save;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled( !HasDraftChanges() );
		if ( ImGui::Button( "Discard" ) )
		{
			m_requestedAction = Action::Discard;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if ( ImGui::Button( "More" ) )
		{
			ImGui::OpenPopup( "AbilityActions" );
		}
		if ( ImGui::BeginPopup( "AbilityActions" ) )
		{
			if ( ImGui::MenuItem( "Reload abilities" ) )
			{
				m_requestedAction = Action::Reload;
			}
			if ( ImGui::MenuItem( "Refresh effects" ) )
			{
				m_requestedAction = Action::RefreshEffects;
			}
			if ( ImGui::MenuItem( "Files and backups" ) )
			{
				m_drawer = Drawer::XML;
			}
			ImGui::EndPopup();
		}
		std::string const reason = ApplyDisabledReason( view, errors );
		float const applyWidth = ToolbarButtonWidth( "Apply to Game" );
		float const target = ImGui::GetCursorScreenPos().x - ImGui::GetWindowPos().x + ImGui::GetContentRegionAvail().x - applyWidth;
		if ( ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x < target )
		{
			ImGui::SameLine( target );
		}
		else
		{
			ContinueToolbar( applyWidth );
		}
		ImGui::BeginDisabled( !reason.empty() );
		if ( DesignerUI::PrimaryButton( "Apply to Game" ) )
		{
			m_requestedAction = Action::Apply;
		}
		ImGui::EndDisabled();
		ItemTooltip( reason.empty() ? "Apply to all users after active casts finish. XML is unchanged." : reason.c_str() );
	}

	void DrawCancellationRules()
	{
		AbilityDraft& draft = m_document.m_draft;
		AbilityDraft const* saved = m_document.GetSavedDraft();
		DesignerUI::SectionTitle( "Cancellation" );
		bool const changed = saved && draft.m_canBeCanceled != saved->m_canBeCanceled;
		if ( m_rootFocus == "canBeCanceled" )
		{
			ImGui::SetScrollHereY( 0.35f );
			ImGui::SetKeyboardFocusHere();
			m_rootFocus.clear();
		}
		ImGui::Checkbox( "Can be canceled", &draft.m_canBeCanceled );
		if ( changed )
		{
			ImGui::SameLine();
			DesignerUI::Text( DesignerUI::Tone::Warning, "*" );
			ImGui::SameLine();
			if ( ImGui::SmallButton( "Reset##Cancelable" ) )
			{
				draft.m_canBeCanceled = saved->m_canBeCanceled;
			}
		}
		DesignerUI::Text( DesignerUI::Tone::Muted, "Can cancel" );
		if ( m_rootFocus == "cancelTargets" )
		{
			ImGui::SetScrollHereY( 0.35f );
			ImGui::SetKeyboardFocusHere();
			m_rootFocus.clear();
		}
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( ImGui::BeginCombo( "##CancelTargets", JoinLabels( draft.m_cancelAbilitiesWithTags ).c_str(), ImGuiComboFlags_HeightLarge ) )
		{
			for ( AbilityDraft const& ability : m_document.m_abilities )
			{
				if ( ability.m_tag == draft.m_tag || std::find( m_document.m_tagNames.begin(), m_document.m_tagNames.end(), ability.m_tag ) == m_document.m_tagNames.end() )
				{
					continue;
				}
				auto const position = std::find( draft.m_cancelAbilitiesWithTags.begin(), draft.m_cancelAbilitiesWithTags.end(), ability.m_tag );
				bool const selected = position != draft.m_cancelAbilitiesWithTags.end();
				if ( ImGui::Selectable( ShortAbilityName( ability.m_tag ).c_str(), selected, ImGuiSelectableFlags_NoAutoClosePopups ) )
				{
					if ( selected )
					{
						draft.m_cancelAbilitiesWithTags.erase( position );
					}
					else
					{
						draft.m_cancelAbilitiesWithTags.push_back( ability.m_tag );
					}
				}
			}
			ImGui::EndCombo();
		}
		if ( saved && draft.m_cancelAbilitiesWithTags != saved->m_cancelAbilitiesWithTags )
		{
			DesignerUI::Text( DesignerUI::Tone::Warning, "Modified" );
			ImGui::SameLine();
			if ( ImGui::SmallButton( "Reset##CancelTargets" ) )
			{
				draft.m_cancelAbilitiesWithTags = saved->m_cancelAbilitiesWithTags;
			}
		}
		for ( std::size_t index = 0; index < draft.m_cancelAbilitiesWithTags.size(); )
		{
			ImGui::PushID( static_cast< int >( index ) );
			bool const remove = ImGui::SmallButton( "Remove" );
			ImGui::SameLine();
			DesignerUI::WrappedText( DesignerUI::Tone::Text, ShortAbilityName( draft.m_cancelAbilitiesWithTags [ index ] ).c_str() );
			ImGui::PopID();
			if ( remove )
			{
				draft.m_cancelAbilitiesWithTags.erase( draft.m_cancelAbilitiesWithTags.begin() + static_cast< std::ptrdiff_t >( index ) );
			}
			else
			{
				++index;
			}
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawDetails()
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Select an ability." );
			return;
		}
		bool const configured = m_document.m_draft.m_type == "Configured";
		if ( configured && !m_configuredPanel.IsAbilitySettingsSelected() )
		{
			m_configuredPanel.DrawSelection( m_document );
			return;
		}
		DesignerUI::Text( DesignerUI::Tone::Text, "Ability settings" );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, m_document.m_draft.m_tag.c_str() );
		ImGui::Spacing();
		if ( m_rootFocus == "assetDisplayName" )
		{
			ImGui::SetScrollHereY( 0.35f );
			m_rootFocus.clear();
		}
		m_configuredPanel.DrawAssetName( m_document );
		m_detailsPanel.Draw( m_document, m_error );
		if ( !m_detailsPanel.HasField( m_document, {}, "cooldownDuration" ) )
		{
			if ( m_rootFocus == "cooldownDuration" )
			{
				ImGui::SetScrollHereY( 0.35f );
				m_rootFocus.clear();
			}
			DesignerUI::FloatProperty( "Cooldown (s)", m_document.m_draft.m_cooldownDuration );
			AbilityDraft const* saved = m_document.GetSavedDraft();
			if ( saved && saved->m_cooldownDuration != m_document.m_draft.m_cooldownDuration )
			{
				DesignerUI::Text( DesignerUI::Tone::Warning, "Modified" );
				ImGui::SameLine();
				if ( ImGui::SmallButton( "Reset##Cooldown" ) )
				{
					m_document.m_draft.m_cooldownDuration = saved->m_cooldownDuration;
				}
			}
		}
		DrawCancellationRules();
		if ( configured )
		{
			m_configuredPanel.DrawSelection( m_document, !m_detailsPanel.HasField( m_document, {}, "animationTrigger" ) );
		}
	}

	void AddRootChange( std::vector<RootChange>& rows, std::string const& id, std::string const& label, std::string const& saved, std::string const& draft, std::string const& live, bool hasSaved, bool hasLive, bool savedDifferent, bool liveDifferent ) const
	{
		if ( !hasSaved || savedDifferent || ( hasLive && liveDifferent ) )
		{
			rows.push_back( { id, label, hasSaved ? saved : "New", draft, hasLive ? live : "Not loaded" } );
		}
	}

	//-----------------------------------------------------------------------------------------------
	std::vector<RootChange> GetRootChanges( AbilityTuningStatus const& runtime ) const
	{
		std::vector<RootChange> rows;
		if ( !HasSelection() )
		{
			return rows;
		}
		AbilityDraft const* saved              = m_document.GetSavedDraft();
		AbilityDraft const& draft              = m_document.m_draft;
		AbilityEditorSource const& source      = m_document.GetSource();
		AbilityEditorSource const* savedSource = m_document.GetSource( m_document.m_selected );
		if ( source.m_isAsset && ( !savedSource || savedSource->m_displayName != source.m_displayName ) )
		{
			rows.push_back( { "assetDisplayName", "Name", savedSource ? savedSource->m_displayName : "New", source.m_displayName, "--" } );
		}
		DesignerFieldValues draftFields;
		DesignerFieldValues savedFields;
		DesignerFieldValues liveFields;
		std::string error;
		m_document.ReadRegisteredValues( draftFields, error );
		m_document.ReadSavedRegisteredValues( savedFields, error );
		DesignerAbilitySchema const* schema     = m_document.GetSchema();
		GameplayAbilityDefinition const* loaded = m_hasSession ? FindLoadedAbility( draft.m_tag ) : nullptr;
		if ( schema && loaded )
		{
			schema->ReadValues( *loaded, liveFields, error );
		}
		bool hasCooldown = false;
		bool hasAnimation = false;
		if ( schema )
		{
			for ( DesignerField const& field : schema->m_fields )
			{
				auto const current = draftFields.find( field.m_id );
				if ( current == draftFields.end() )
				{
					continue;
				}
				auto const baseline = savedFields.find( field.m_id );
				auto const live = liveFields.find( field.m_id );
				bool const cooldown = field.m_xmlElementPath.empty() && field.m_xmlAttribute == "cooldownDuration";
				bool const animation = field.m_xmlElementPath.empty() && field.m_xmlAttribute == "animationTrigger";
				hasCooldown = hasCooldown || cooldown;
				hasAnimation = hasAnimation || animation;
				std::string const liveValue = cooldown && runtime.m_found ? ValueText( runtime.m_liveValues.m_cooldownDuration ) : ( animation && runtime.m_found ? ValueText( runtime.m_liveValues.m_animationTrigger ) : ( live == liveFields.end() ? "--" : ValueText( live->second ) ) );
				bool const hasSaved = saved && baseline != savedFields.end();
				bool const hasLive = loaded && ( live != liveFields.end() || ( runtime.m_found && ( cooldown || animation ) ) );
				bool const savedDifferent = !hasSaved || current->second != baseline->second;
				bool liveDifferent = live != liveFields.end() && current->second != live->second;
				if ( runtime.m_found && cooldown )
				{
					liveDifferent = current->second != DesignerFieldValue( runtime.m_liveValues.m_cooldownDuration );
				}
				else if ( runtime.m_found && animation )
				{
					liveDifferent = current->second != DesignerFieldValue( runtime.m_liveValues.m_animationTrigger );
				}
				AddRootChange( rows, field.m_id, field.m_label, hasSaved ? ValueText( baseline->second ) : "New", ValueText( current->second ), liveValue, hasSaved, hasLive, savedDifferent, liveDifferent );
			}
		}
		if ( !hasCooldown )
		{
			AddRootChange( rows, "cooldownDuration", "Cooldown", saved ? ValueText( saved->m_cooldownDuration ) : "", ValueText( draft.m_cooldownDuration ), ValueText( runtime.m_liveValues.m_cooldownDuration ), saved != nullptr, runtime.m_found, !saved || saved->m_cooldownDuration != draft.m_cooldownDuration, runtime.m_liveValues.m_cooldownDuration != draft.m_cooldownDuration );
		}
		if ( !hasAnimation && draft.m_type == "Configured" )
		{
			AddRootChange( rows, "animationTrigger", "Animation", saved ? saved->m_animationTrigger : "", draft.m_animationTrigger, runtime.m_liveValues.m_animationTrigger, saved != nullptr, runtime.m_found, !saved || saved->m_animationTrigger != draft.m_animationTrigger, runtime.m_liveValues.m_animationTrigger != draft.m_animationTrigger );
		}
		if ( draft.m_type == "Configured" )
		{
			AddRootChange( rows, "allowMovementWhileCasting", "Allow movement",
				saved ? ValueText( saved->m_allowMovementWhileCasting ) : "", ValueText( draft.m_allowMovementWhileCasting ), ValueText( runtime.m_liveValues.m_allowMovementWhileCasting ),
				saved != nullptr, runtime.m_found, !saved || saved->m_allowMovementWhileCasting != draft.m_allowMovementWhileCasting,
				runtime.m_liveValues.m_allowMovementWhileCasting != draft.m_allowMovementWhileCasting );
		}
		AddRootChange( rows, "canBeCanceled", "Can be canceled", saved ? ValueText( saved->m_canBeCanceled ) : "", ValueText( draft.m_canBeCanceled ), ValueText( runtime.m_liveValues.m_canBeCanceled ), saved != nullptr, runtime.m_found, !saved || saved->m_canBeCanceled != draft.m_canBeCanceled, runtime.m_liveValues.m_canBeCanceled != draft.m_canBeCanceled );
		std::vector<std::string> liveTags;
		for ( GameplayTag const& tag : runtime.m_liveValues.m_cancelAbilitiesWithTags )
		{
			liveTags.push_back( GetLiveTagLabel( tag ) );
		}
		AddRootChange( rows, "cancelTargets", "Can cancel", saved ? JoinLabels( saved->m_cancelAbilitiesWithTags ) : "", JoinLabels( draft.m_cancelAbilitiesWithTags ), JoinLabels( liveTags ), saved != nullptr, runtime.m_found, !saved || saved->m_cancelAbilitiesWithTags != draft.m_cancelAbilitiesWithTags, liveTags != draft.m_cancelAbilitiesWithTags );
		return rows;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAbilityChanges( AbilityTuningStatus const& runtime )
	{
		if ( !m_hasSession )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No active session. Comparing Draft with saved XML." );
		}
		std::vector<RootChange> const rows = GetRootChanges( runtime );
		if ( !rows.empty() && ImGui::BeginTable( "RootChanges", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp ) )
		{
			ImGui::TableSetupColumn( "Property" );
			ImGui::TableSetupColumn( "Saved" );
			ImGui::TableSetupColumn( "Draft" );
			ImGui::TableSetupColumn( "Game" );
			ImGui::TableHeadersRow();
			for ( RootChange const& row : rows )
			{
				ImGui::PushID( row.m_id.c_str() );
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex( 0 );
				if ( ImGui::Selectable( row.m_label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns ) )
				{
					if ( m_document.m_draft.m_type == "Configured" )
					{
						m_configuredPanel.FocusField( m_document, -1, {}, row.m_id );
					}
					bool const registeredFocus = m_detailsPanel.FocusField( m_document, row.m_id );
					bool const configuredFocus = m_document.m_draft.m_type == "Configured" && ( row.m_id == "animationTrigger" || row.m_id == "allowMovementWhileCasting" );
					m_rootFocus = registeredFocus || configuredFocus ? "" : row.m_id;
					m_revealDetails = true;
				}
				ImGui::TableSetColumnIndex( 1 );
				DesignerUI::WrappedText( DesignerUI::Tone::Muted, row.m_saved.c_str() );
				ImGui::TableSetColumnIndex( 2 );
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, row.m_draft.c_str() );
				ImGui::TableSetColumnIndex( 3 );
				DesignerUI::WrappedText( DesignerUI::Tone::Muted, row.m_live.c_str() );
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		m_configuredPanel.DrawChanges( m_document, runtime );
		if ( rows.empty() && m_configuredPanel.GetChangeCount( m_document, runtime ) == 0 )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "No differences." );
		}
	}

	void DrawAbilityStatus( std::vector<Actor*> const& actors ) const
	{
		DrawStatuses( InspectDraft( actors ) );
		std::string const& message = m_error.empty() ? m_status : m_error;
		if ( message.empty() )
		{
			return;
		}
		ImGui::SameLine();
		float const width = std::max( 1.f, ImGui::GetContentRegionAvail().x );
		std::string caption = message;
		if ( ImGui::CalcTextSize( caption.c_str() ).x > width )
		{
			caption = message.substr( 0, message.find_first_of( ".;" ) );
			while ( !caption.empty() && ImGui::CalcTextSize( ( caption + "..." ).c_str() ).x > width )
			{
				caption.pop_back();
			}
			caption += "...";
		}
		DesignerUI::Text( m_error.empty() ? DesignerUI::Tone::Muted : DesignerUI::Tone::Error, caption.c_str() );
		ItemTooltip( message.c_str() );
	}

	void DrawNativeComposition()
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Select an ability." );
			return;
		}
		AbilityDraft const& draft = m_document.m_draft;
		DesignerUI::Text( DesignerUI::Tone::Muted, draft.m_type.c_str() );
		if ( ImGui::Selectable( "Ability settings###NativeSettings" ) )
		{
			m_revealDetails = true;
		}
		ImGui::Separator();
		DesignerFieldValues values;
		std::string error;
		DesignerAbilitySchema const* schema = m_document.GetSchema();
		m_document.ReadRegisteredValues( values, error );
		if ( schema )
		{
			for ( DesignerField const& field : schema->m_fields )
			{
				auto const value = values.find( field.m_id );
				if ( value == values.end() )
				{
					continue;
				}
				ImGui::PushID( field.m_id.c_str() );
				std::string const label = field.m_label + ": " + ValueText( value->second );
				if ( ImGui::Selectable( label.c_str() ) )
				{
					m_detailsPanel.FocusField( m_document, field.m_id );
					m_revealDetails = true;
				}
				ImGui::PopID();
			}
		}
		ImGui::Text( "Cooldown: %s s", ValueText( draft.m_cooldownDuration ).c_str() );
		XmlDocument xml;
		if ( XmlElement* element = m_document.Patch( xml ) )
		{
			DesignerUI::SectionTitle( "Definition" );
			for ( tinyxml2::XMLAttribute const* attribute = element->FirstAttribute(); attribute; attribute = attribute->Next() )
			{
				std::string const name = attribute->Name();
				if ( name == "tag" || name == "type" || name == "cooldownDuration" || name == "canBeCanceled" || name == "cooldownTag" )
				{
					continue;
				}
				bool registered = false;
				if ( schema )
				{
					for ( DesignerField const& field : schema->m_fields )
					{
						registered = registered || ( field.m_xmlElementPath.empty() && field.m_xmlAttribute == name );
					}
				}
				if ( !registered )
				{
					std::string const label = name + ": " + attribute->Value();
					DesignerUI::WrappedText( DesignerUI::Tone::Text, label.c_str() );
				}
			}
			int childIndex = 0;
			ImGui::PushID( draft.m_tag.c_str() );
			for ( XmlElement const* child = element->FirstChildElement(); child; child = child->NextSiblingElement() )
			{
				ImGui::PushID( childIndex++ );
				tinyxml2::XMLPrinter printer;
				child->Accept( &printer );
				if ( ImGui::TreeNode( child->Name() ) )
				{
					DesignerUI::WrappedText( DesignerUI::Tone::Muted, printer.CStr() );
					ImGui::TreePop();
				}
				ImGui::PopID();
			}
			ImGui::PopID();
		}
		DesignerUI::SectionTitle( "Cancellation" );
		ImGui::Text( "Can be canceled: %s", draft.m_canBeCanceled ? "Yes" : "No" );
		std::string const cancellation = "Can cancel: " + JoinLabels( draft.m_cancelAbilitiesWithTags );
		if ( ImGui::Selectable( cancellation.c_str() ) )
		{
			m_rootFocus = "cancelTargets";
			m_revealDetails = true;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawBehaviors( std::vector<Actor*> const& actors, PlayerController* controller, bool hasInvalidEdits )
	{
		if ( HasSelection() && m_document.m_draft.m_type == "Configured" )
		{
			m_timelinePanel.Draw( m_document, actors, controller ? controller->GetPossessedActor() : nullptr, m_configuredPanel, hasInvalidEdits );
			m_configuredPanel.DrawComposition( m_document );
		}
		else
		{
			DrawNativeComposition();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAbilityGraph( bool hasInvalidEdits )
	{
		if ( !HasSelection() )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Select an ability." );
			return;
		}
		if ( m_document.m_draft.m_type != "Configured" )
		{
			DesignerUI::Text( DesignerUI::Tone::Muted, "Select a configured ability to see its graph." );
			return;
		}

		m_graphDrawn = true;
		AbilityGraphSelection selection;
		if ( !m_graphPanel.Draw( m_document, !hasInvalidEdits, selection ) || hasInvalidEdits )
		{
			return;
		}
		if ( selection.m_actionIndex == -1 )
		{
			m_configuredPanel.FocusField( m_document, -1, {}, selection.m_fieldId );
			m_detailsPanel.FocusField( m_document, selection.m_fieldId );
			m_revealDetails = true;
		}
		else if ( m_configuredPanel.FocusBehaviorField( m_document, selection.m_actionIndex, selection.m_fieldId ) )
		{
			m_revealDetails = true;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAbilityComposition( std::vector<Actor*> const& actors, PlayerController* controller )
	{
		bool const hasInvalidEdits = m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits();
		if ( ImGui::BeginTabBar( "AbilityComposition" ) )
		{
			if ( ImGui::BeginTabItem( "Graph" ) )
			{
				DrawAbilityGraph( hasInvalidEdits );
				ImGui::EndTabItem();
			}
			if ( ImGui::BeginTabItem( "Behaviors" ) )
			{
				DrawBehaviors( actors, controller, hasInvalidEdits );
				ImGui::EndTabItem();
			}
			if ( m_preview && ImGui::BeginTabItem( "Preview" ) )
			{
				m_previewPanel.Draw( m_document, *m_preview, m_hasSession, hasInvalidEdits );
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAnimationGraphRegion( DesignerWorkspaceRegion region )
	{
		if ( !m_openAnimationGraph ) return;
		switch ( region )
		{
			case DesignerWorkspaceRegion::Actions:
				ImGui::AlignTextToFramePadding();
				DesignerUI::Text( DesignerUI::Tone::Muted, "Read-only" );
				break;
			case DesignerWorkspaceRegion::Structure:
				DesignerUI::SectionTitle( "Saved asset source" );
				ImGui::TextWrapped( "%s", m_openAnimationGraph->m_path.c_str() );
				break;
			case DesignerWorkspaceRegion::Composition:
			{
				std::string sequence;
				if ( m_standaloneGraphPanel.Draw( sequence ) ) m_revealDetails = true;
				break;
			}
			case DesignerWorkspaceRegion::Details:
				m_standaloneGraphPanel.DrawDetails();
				break;
			case DesignerWorkspaceRegion::Status:
				if ( m_standaloneGraphPanel.HasGraph() )
				{
					DesignerUI::WrappedText( DesignerUI::Tone::Muted, "The canvas shows the definition loaded at startup for this native graph ID. Restart to load saved asset changes." );
				}
				else
				{
					DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Startup graph definition unavailable for this native graph ID. Restart to load saved asset changes." );
				}
				break;
			default: break;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawRegion( DesignerWorkspaceRegion region, std::vector<Actor*> const& actors, PlayerController* controller )
	{
		switch ( m_domain )
		{
			case Domain::Effects: m_effectPanel.DrawRegion( region, m_runtime, m_document ); return;
			case Domain::Player: m_equipmentPanel.DrawRegion( region, controller ); return;
			case Domain::Enemies: m_enemyLoadoutPanel.DrawRegion( region ); return;
			case Domain::Input: m_keyBindingsPanel.DrawRegion( region, controller ); return;
			case Domain::Particles: m_particlePanel.DrawRegion( region ); return;
			case Domain::Attributes: m_attributePanel.DrawRegion( region ); return;
			case Domain::Characters: m_characterPanel.DrawRegion( region ); return;
			case Domain::AnimationGraphs: DrawAnimationGraphRegion( region ); return;
			case Domain::Abilities: break;
		}
		switch ( region )
		{
			case DesignerWorkspaceRegion::ObjectPicker: DrawAbilityPicker(); break;
			case DesignerWorkspaceRegion::Actions: DrawAbilityActions( actors ); break;
			case DesignerWorkspaceRegion::Structure: DrawStructure(); break;
			case DesignerWorkspaceRegion::Composition: DrawAbilityComposition( actors, controller ); break;
			case DesignerWorkspaceRegion::Details: DrawDetails(); break;
			case DesignerWorkspaceRegion::Changes: DrawAbilityChanges( InspectDraft( actors ).m_runtime ); break;
			case DesignerWorkspaceRegion::Issues:
			{
				DraftRuntimeView const view = InspectDraft( actors );
				DrawIssues( CollectIssues( HasSelection() ? m_document.Validate() : std::vector<std::string>(), view ) );
				break;
			}
			case DesignerWorkspaceRegion::Runtime: DrawTestPanel( InspectDraft( actors ).m_runtime, controller ); break;
			case DesignerWorkspaceRegion::XML:
				DrawXML( m_document.Validate().empty() && !( m_detailsPanel.HasInvalidEdits() || m_configuredPanel.HasInvalidEdits() ) );
				if ( ImGui::CollapsingHeader( "Files and backups" ) )
				{
					DrawFiles();
				}
				break;
			case DesignerWorkspaceRegion::Status: DrawAbilityStatus( actors ); break;
		}
	}

	//-----------------------------------------------------------------------------------------------
	std::string GetObjectName() const
	{
		switch ( m_domain )
		{
			case Domain::Abilities: return HasSelection() ? GetAbilityName( m_document.m_draft, m_document.GetSource() ) : "Ability";
			case Domain::Effects: return m_effectPanel.GetObjectName();
			case Domain::Player: return m_equipmentPanel.GetObjectName();
			case Domain::Enemies: return m_enemyLoadoutPanel.GetObjectName();
			case Domain::Input: return m_keyBindingsPanel.GetObjectName();
			case Domain::Particles: return m_particlePanel.GetObjectName();
			case Domain::Attributes: return m_attributePanel.GetObjectName();
			case Domain::Characters: return m_characterPanel.GetObjectName();
			case Domain::AnimationGraphs: return m_openAnimationGraph ? m_openAnimationGraph->m_displayName : "Animation Graph";
		}
		return {};
	}

	//-----------------------------------------------------------------------------------------------
	bool IsAssetDomain() const
	{
		return m_domain == Domain::Abilities || m_domain == Domain::Effects || m_domain == Domain::Particles ||
			m_domain == Domain::Attributes || m_domain == Domain::Characters || m_domain == Domain::AnimationGraphs;
	}

	//-----------------------------------------------------------------------------------------------
	std::optional<DesignerAssetKey> GetOpenAsset() const
	{
		DesignerAssetKey key;
		switch ( m_domain )
		{
			case Domain::Abilities:
				if ( !HasSelection() || !m_document.GetSource().m_isAsset ) return {};
				key = { DesignerAssetType::Ability, m_document.GetSource().m_assetId };
				break;
			case Domain::Effects: key = { DesignerAssetType::Effect, m_effectPanel.GetSelectedAssetId() }; break;
			case Domain::Particles: key = { DesignerAssetType::Particle, m_particlePanel.GetSelectedAssetId() }; break;
			case Domain::Characters: key = { DesignerAssetType::Character, m_characterPanel.GetSelectedAssetId() }; break;
			case Domain::Attributes: key = { DesignerAssetType::ASC, m_attributePanel.GetSelectedAssetId() }; break;
			case Domain::AnimationGraphs:
				if ( !m_openAnimationGraph ) return {};
				key = m_openAnimationGraph->m_key;
				break;
			default: return {};
		}
		return key.m_id.empty() ? std::optional<DesignerAssetKey>() : key;
	}

	//-----------------------------------------------------------------------------------------------
	std::string GetAssetDisplayName() const
	{
		if ( m_domain == Domain::AnimationGraphs ) return GetObjectName();
		std::optional<DesignerAssetKey> const key = GetOpenAsset();
		DesignerAssetEntry const* entry = key ? m_assetBrowser.FindAsset( *key ) : nullptr;
		if ( entry ) return entry->m_displayName.empty() ? entry->m_name : entry->m_displayName;
		return GetObjectName();
	}

	//-----------------------------------------------------------------------------------------------
	bool RequestAbilityAsset( std::string const& assetId )
	{
		if ( HasSelection() && m_document.GetSource().m_isAsset && m_document.GetSource().m_assetId == assetId ) return true;
		if ( m_confirmRequested || m_pendingReload || !m_pendingSelection.empty() )
		{
			m_assetError = "Finish the current ability confirmation before opening another asset.";
			return false;
		}
		for ( int index = 0; index < static_cast<int>( m_document.m_abilities.size() ); ++index )
		{
			AbilityEditorSource const* source = m_document.GetSource( index );
			if ( source && source->m_isAsset && source->m_assetId == assetId )
			{
				m_requestedSelection = index;
				m_requestedAction = Action::Select;
				return true;
			}
		}
		m_assetError = "This ability is not in the editor catalog. Save or discard its draft, then use More > Reload abilities.";
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	void ProcessAssetOpen()
	{
		if ( !m_pendingAssetOpen ) return;
		DesignerAssetKey const key = *m_pendingAssetOpen;
		m_pendingAssetOpen.reset();
		DesignerAssetEntry const* entry = m_assetBrowser.FindAsset( key );
		if ( !entry )
		{
			m_assetError = "The asset is no longer available. Refresh Assets and try again.";
			return;
		}
		m_assetError.clear();
		Domain target = m_domain;
		bool accepted = false;
		switch ( key.m_type )
		{
			case DesignerAssetType::Ability:
				target = Domain::Abilities;
				accepted = RequestAbilityAsset( key.m_id );
				break;
			case DesignerAssetType::Effect:
				target = Domain::Effects;
				accepted = m_effectPanel.RequestSelectAsset( key.m_id );
				break;
			case DesignerAssetType::Particle:
				target = Domain::Particles;
				accepted = m_particlePanel.RequestSelectAsset( key.m_id );
				break;
			case DesignerAssetType::Character:
				target = Domain::Characters;
				accepted = m_characterPanel.RequestSelectAsset( key.m_id );
				break;
			case DesignerAssetType::ASC:
				target = Domain::Attributes;
				accepted = m_attributePanel.RequestSelectASC( key.m_id, entry->m_definitionName );
				break;
			case DesignerAssetType::AnimationGraph:
				m_openAnimationGraph = *entry;
				m_standaloneGraphPanel.SetStandaloneSource( key.m_id, entry->m_definitionName );
				target = Domain::AnimationGraphs;
				accepted = true;
				break;
		}
		if ( accepted )
		{
			m_domain = target;
			m_lastAssetDomain = target;
		}
		else if ( m_assetError.empty() )
		{
			m_assetError = "Unable to open this asset. Finish any pending confirmation, then refresh the asset list and try again.";
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawAssetContext()
	{
		std::optional<DesignerAssetKey> const openAsset = GetOpenAsset();
		char const* type = "Asset";
		if ( openAsset )
		{
			switch ( openAsset->m_type )
			{
				case DesignerAssetType::Ability: type = "Ability"; break;
				case DesignerAssetType::Effect: type = "Effect"; break;
				case DesignerAssetType::Particle: type = "Particle"; break;
				case DesignerAssetType::Character: type = "Character"; break;
				case DesignerAssetType::ASC: type = "ASC"; break;
				case DesignerAssetType::AnimationGraph: type = "Animation Graph"; break;
			}
		}
		bool changed = false;
		switch ( m_domain )
		{
			case Domain::Abilities: changed = HasDraftChanges(); break;
			case Domain::Effects: changed = m_effectPanel.HasChanges(); break;
			case Domain::Particles: changed = m_particlePanel.HasChanges(); break;
			case Domain::Characters: changed = m_characterPanel.HasChanges(); break;
			case Domain::Attributes: changed = m_attributePanel.HasChanges(); break;
			default: break;
		}
		std::string const label = std::string( type ) + " / " + GetAssetDisplayName() + ( changed ? " *" : "" );
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( label.c_str() );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawNavigation()
	{
		ImGui::PushID( "DesignerNavigation" );
		if ( ImGui::Button( "Asset" ) )
		{
			m_domain = m_lastAssetDomain;
			m_drawer = Drawer::Assets;
		}
		Domain const domains[] = { Domain::Player, Domain::Enemies, Domain::Input };
		char const* const labels[] = { "Player", "Enemies", "Input" };
		bool const dirty[] = { m_equipmentPanel.HasChanges(), m_enemyLoadoutPanel.HasChanges(), m_keyBindingsPanel.HasChanges() };
		for ( int index = 0; index < IM_ARRAYSIZE( domains ); ++index )
		{
			ContinueToolbar( ToolbarButtonWidth( labels[index] ) + ImGui::GetFontSize() );
			std::string const label = std::string( labels[index] ) + ( dirty[index] ? " *###" : "###" ) + labels[index];
			if ( ImGui::Button( label.c_str() ) ) m_domain = domains[index];
		}
		ImGui::PopID();
		if ( m_focusPlayer ) m_domain = Domain::Player;
		m_focusPlayer = false;
		if ( IsAssetDomain() ) m_lastAssetDomain = m_domain;
		m_abilityTabActive = m_domain == Domain::Abilities;
		bool const unsupportedGraphDrawer = m_domain == Domain::AnimationGraphs && m_drawer != Drawer::None && m_drawer != Drawer::Assets;
		if ( unsupportedGraphDrawer || ( ( m_domain == Domain::Player || m_domain == Domain::Input ) && m_drawer == Drawer::XML ) )
		{
			m_drawer = Drawer::None;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void BeginActiveFrame( ParticlePreviewSession* particlePreview, CharacterPreviewSession* characterPreview )
	{
		switch ( m_domain )
		{
			case Domain::Effects: m_effectPanel.BeginFrame( m_hasSession ); break;
			case Domain::Player: m_equipmentPanel.BeginFrame(); break;
			case Domain::Enemies: m_enemyLoadoutPanel.BeginFrame( m_hasSession ); break;
			case Domain::Input: m_keyBindingsPanel.BeginFrame(); break;
			case Domain::Particles: m_particlePanel.BeginFrame( m_hasSession, particlePreview ); break;
			case Domain::Attributes: m_attributePanel.BeginFrame(); break;
			case Domain::Characters: m_characterPanel.BeginFrame( m_hasSession, characterPreview ); break;
			case Domain::AnimationGraphs:
			case Domain::Abilities: break;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void EndActiveFrame( std::vector<Actor*> const& actors, PlayerController* controller )
	{
		ImGui::PushID( "DesignerHostActions" );
		switch ( m_domain )
		{
			case Domain::Effects:
				m_effectPanel.EndFrame( m_runtime );
				if ( m_effectPanel.ConsumeCreatedAsset() && m_document.IsLoaded() )
				{
					m_refreshBrowser = true;
					std::string refreshError;
					if ( !m_document.RefreshEffects( refreshError ) )
					{
						m_effectPanel.ReportCatalogRefreshError( refreshError );
					}
				}
				break;
			case Domain::Player: m_equipmentPanel.EndFrame( controller ); break;
			case Domain::Enemies: m_enemyLoadoutPanel.EndFrame(); break;
			case Domain::Input: m_keyBindingsPanel.EndFrame( controller ); break;
			case Domain::Particles: m_particlePanel.EndFrame(); break;
			case Domain::Attributes: m_attributePanel.EndFrame(); break;
			case Domain::Characters: m_characterPanel.EndFrame(); break;
			case Domain::AnimationGraphs: break;
			case Domain::Abilities:
				ProcessRequestedAction( actors );
				DrawConfirmation();
				if ( m_configuredPanel.DrawCreateDialog( m_document, m_error, m_status ) )
				{
					m_refreshBrowser = true;
					m_detailsPanel.Reset();
					m_configuredPanel.Reset();
					m_graphPanel.Reset();
					m_filter.Clear();
				}
				break;
		}
		ImGui::PopID();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawDockSpace( float height )
	{
		ImGuiID const id = ImHashStr( "DesignerTools.PrivateDockSpace.v3" );
		ImVec2 const size( std::max( 1.f, ImGui::GetContentRegionAvail().x ), std::max( 1.f, height ) );
		ImGuiDockNodeFlags const flags = ImGuiDockNodeFlags_NoWindowMenuButton | ImGuiDockNodeFlags_NoCloseButton;
		if ( m_resetLayout || !ImGui::DockBuilderGetNode( id ) )
		{
			ImGui::DockBuilderRemoveNode( id );
			ImGui::DockBuilderAddNode( id, flags | ImGuiDockNodeFlags_DockSpace );
			ImGui::DockBuilderSetNodePos( id, ImGui::GetCursorScreenPos() );
			ImGui::DockBuilderSetNodeSize( id, size );
			ImGuiID center = id;
			ImGuiID left = 0;
			ImGuiID right = 0;
			ImGui::DockBuilderSplitNode( center, ImGuiDir_Left, 0.17f, &left, &center );
			ImGui::DockBuilderSplitNode( center, ImGuiDir_Right, 0.34f, &right, &center );
			ImGui::DockBuilderDockWindow( "Structure###DesignerStructure", left );
			ImGui::DockBuilderDockWindow( "Object###DesignerComposition", center );
			ImGui::DockBuilderDockWindow( "Details###DesignerDetails", right );
			ImGui::DockBuilderFinish( id );
			m_resetLayout = false;
		}
		ImGuiWindowClass panelClass;
		panelClass.ClassId = ImHashStr( "DesignerTools.PrivatePanels.v3" );
		panelClass.DockingAllowUnclassed = false;
		ImGui::DockSpace( id, size, flags, &panelClass );
	}

	//-----------------------------------------------------------------------------------------------
	bool WantsDetailsFocus() const
	{
		switch ( m_domain )
		{
			case Domain::Abilities: return m_revealDetails || ( m_document.m_draft.m_type == "Configured" && m_configuredPanel.WantsDetailsFocus() );
			case Domain::Effects: return m_effectPanel.WantsDetailsFocus();
			case Domain::Player: return m_equipmentPanel.WantsDetailsFocus();
			case Domain::Enemies: return m_enemyLoadoutPanel.WantsDetailsFocus();
			case Domain::Input: return m_keyBindingsPanel.WantsDetailsFocus();
			case Domain::Particles: return m_particlePanel.WantsDetailsFocus();
			case Domain::Attributes: return m_attributePanel.WantsDetailsFocus();
			case Domain::Characters: return m_characterPanel.WantsDetailsFocus();
			case Domain::AnimationGraphs: return m_revealDetails;
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawDockedRegion( char const* title, DesignerWorkspaceRegion region, std::vector<Actor*> const& actors, PlayerController* controller )
	{
		ImGuiWindowClass panelClass;
		panelClass.ClassId = ImHashStr( "DesignerTools.PrivatePanels.v3" );
		panelClass.DockingAllowUnclassed = false;
		ImGui::SetNextWindowClass( &panelClass );
		ImGui::SetNextWindowSizeConstraints( ImVec2( 140.f, 120.f ), ImVec2( FLT_MAX, FLT_MAX ) );
		if ( region == DesignerWorkspaceRegion::Details && WantsDetailsFocus() )
		{
			ImGui::SetNextWindowFocus();
		}
		if ( ImGui::Begin( title, nullptr, ImGuiWindowFlags_NoCollapse ) )
		{
			ImGui::PushID( static_cast< int >( m_domain ) );
			if ( region == DesignerWorkspaceRegion::Details && m_revealDetails )
			{
				m_revealDetails = false;
			}
			DrawRegion( region, actors, controller );
			ImGui::PopID();
		}
		ImGui::End();
	}

	//-----------------------------------------------------------------------------------------------
	void ToggleDrawer( Drawer drawer, char const* label )
	{
		bool const selected = m_drawer == drawer;
		if ( selected )
		{
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_Header ) );
		}
		if ( ImGui::Button( label ) )
		{
			m_requestedDrawer = selected ? Drawer::None : drawer;
		}
		if ( selected )
		{
			ImGui::PopStyleColor();
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawOutput( std::vector<Actor*> const& actors, PlayerController* controller, float height )
	{
		if ( m_drawer == Drawer::None )
		{
			return;
		}
		ImGui::InvisibleButton( "OutputResize", ImVec2( -FLT_MIN, 5.f ) );
		if ( ImGui::IsItemHovered() || ImGui::IsItemActive() )
		{
			ImGui::SetMouseCursor( ImGuiMouseCursor_ResizeNS );
		}
		if ( ImGui::IsItemActive() )
		{
			float const minimum = m_drawer == Drawer::Assets ? std::min( m_outputMax, ImGui::GetFontSize() * 9.f ) : 60.f;
			m_outputHeight = std::clamp( height - ImGui::GetIO().MouseDelta.y, minimum, m_outputMax );
		}
		ImGui::PushID( m_drawer == Drawer::Assets ? -1 : static_cast< int >( m_domain ) );
		ImGui::PushID( static_cast< int >( m_drawer ) );
		if ( ImGui::BeginChild( "DesignerOutput", ImVec2( 0.f, std::max( 1.f, height ) ), ImGuiChildFlags_Borders, m_drawer == Drawer::XML ? ImGuiWindowFlags_HorizontalScrollbar : ImGuiWindowFlags_None ) )
		{
			if ( m_drawer == Drawer::Assets )
			{
				std::optional<DesignerAssetKey> const requested = m_assetBrowser.Draw( GetOpenAsset() );
				if ( requested ) m_pendingAssetOpen = requested;
			}
			else
			{
				DesignerWorkspaceRegion region = DesignerWorkspaceRegion::Changes;
				switch ( m_drawer )
				{
					case Drawer::Changes: region = DesignerWorkspaceRegion::Changes; break;
					case Drawer::Issues: region = DesignerWorkspaceRegion::Issues; break;
					case Drawer::Runtime: region = DesignerWorkspaceRegion::Runtime; break;
					case Drawer::XML: region = DesignerWorkspaceRegion::XML; break;
					case Drawer::Assets:
					case Drawer::None: break;
				}
				DrawRegion( region, actors, controller );
			}
		}
		ImGui::EndChild();
		ImGui::PopID();
		ImGui::PopID();
	}

	//-----------------------------------------------------------------------------------------------
	void DrawDrawerTabs( std::vector<Actor*> const& actors )
	{
		int changes = 0;
		int issues = 0;
		switch ( m_domain )
		{
			case Domain::Abilities:
			{
				DraftRuntimeView const view = InspectDraft( actors );
				changes = static_cast< int >( GetRootChanges( view.m_runtime ).size() ) + m_configuredPanel.GetChangeCount( m_document, view.m_runtime );
				issues = static_cast< int >( CollectIssues( HasSelection() ? m_document.Validate() : std::vector<std::string>(), view ).size() );
				break;
			}
			case Domain::Effects: changes = m_effectPanel.GetChangeCount(); issues = m_effectPanel.GetIssueCount(); break;
			case Domain::Player: changes = m_equipmentPanel.GetChangeCount(); issues = m_equipmentPanel.GetIssueCount(); break;
			case Domain::Enemies: changes = m_enemyLoadoutPanel.GetChangeCount(); issues = m_enemyLoadoutPanel.GetIssueCount(); break;
			case Domain::Input: changes = m_keyBindingsPanel.GetChangeCount(); issues = m_keyBindingsPanel.GetIssueCount(); break;
			case Domain::Particles: changes = m_particlePanel.GetChangeCount(); issues = m_particlePanel.GetIssueCount(); break;
			case Domain::Attributes: changes = m_attributePanel.GetChangeCount(); issues = m_attributePanel.GetIssueCount(); break;
			case Domain::Characters: changes = m_characterPanel.GetChangeCount(); issues = m_characterPanel.GetIssueCount(); break;
			case Domain::AnimationGraphs: break;
		}
		ToggleDrawer( Drawer::Assets, "Assets" );
		if ( m_domain != Domain::AnimationGraphs )
		{
			std::string const changedLabel = "Changes (" + std::to_string( changes ) + ")###ChangesDrawer";
			std::string const issueLabel = "Issues (" + std::to_string( issues ) + ")###IssuesDrawer";
			ContinueToolbar( ToolbarButtonWidth( changedLabel.c_str() ) );
			ToggleDrawer( Drawer::Changes, changedLabel.c_str() );
			ContinueToolbar( ToolbarButtonWidth( issueLabel.c_str() ) );
			ToggleDrawer( Drawer::Issues, issueLabel.c_str() );
			ContinueToolbar( ToolbarButtonWidth( "Runtime" ) );
			ToggleDrawer( Drawer::Runtime, "Runtime" );
			if ( m_domain != Domain::Player && m_domain != Domain::Input )
			{
				ContinueToolbar( ToolbarButtonWidth( "XML" ) );
				ToggleDrawer( Drawer::XML, "XML" );
			}
		}
		ContinueToolbar( ToolbarButtonWidth( "Window" ) );
		if ( ImGui::Button( "Window" ) )
		{
			ImGui::OpenPopup( "DesignerWindows" );
		}
		if ( ImGui::BeginPopup( "DesignerWindows" ) )
		{
			if ( ImGui::MenuItem( "Reset layout" ) )
			{
				m_resetLayout = true;
			}
			if ( ImGui::MenuItem( "Collapse output", nullptr, false, m_drawer != Drawer::None ) )
			{
				m_requestedDrawer = Drawer::None;
			}
			ImGui::EndPopup();
		}
		if ( m_drawer != Drawer::None )
		{
			ContinueToolbar( ToolbarButtonWidth( "Collapse" ) );
			if ( ImGui::Button( "Collapse" ) ) m_requestedDrawer = Drawer::None;
		}
	}

	//-----------------------------------------------------------------------------------------------
	void DrawWorkspace( std::vector<Actor*> const& actors, PlayerController* controller, ParticlePreviewSession* particlePreview, CharacterPreviewSession* characterPreview )
	{
		if ( m_refreshBrowser )
		{
			std::string error;
			m_assetBrowser.Refresh( error );
			m_refreshBrowser = false;
		}
		ProcessAssetOpen();
		DrawNavigation();
		BeginActiveFrame( particlePreview, characterPreview );
		ImGui::PushID( static_cast< int >( m_domain ) );
		if ( IsAssetDomain() ) DrawAssetContext();
		else DrawRegion( DesignerWorkspaceRegion::ObjectPicker, actors, controller );
		ContinueToolbar( ImGui::GetFontSize() * 23.f );
		DrawRegion( DesignerWorkspaceRegion::Actions, actors, controller );
		ImGui::PopID();
		ImGui::Separator();
		float const available = ImGui::GetContentRegionAvail().y;
		float const errorHeight = m_assetError.empty() ? 0.f : ImGui::CalcTextSize( m_assetError.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x ).y + ImGui::GetStyle().ItemSpacing.y;
		float const strip = ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing() + 8.f + errorHeight;
		m_outputMax = std::max( 60.f, available * 0.42f );
		if ( m_outputHeight <= 0.f || m_resetLayout ) m_outputHeight = available * 0.25f;
		float const minimumOutput = m_drawer == Drawer::Assets ? std::min( m_outputMax, ImGui::GetFontSize() * 9.f ) : 60.f;
		m_outputHeight = std::clamp( m_outputHeight, minimumOutput, m_outputMax );
		float const output = m_drawer == Drawer::None ? 0.f : m_outputHeight;
		float const workspace = std::max( 100.f, available - strip - output - ( output > 0.f ? 10.f : 0.f ) );
		DrawDockSpace( workspace );
		DrawDockedRegion( "Structure###DesignerStructure", DesignerWorkspaceRegion::Structure, actors, controller );
		std::string const compositionTitle = ( IsAssetDomain() ? GetAssetDisplayName() : GetObjectName() ) + "###DesignerComposition";
		DrawDockedRegion( compositionTitle.c_str(), DesignerWorkspaceRegion::Composition, actors, controller );
		DrawDockedRegion( "Details###DesignerDetails", DesignerWorkspaceRegion::Details, actors, controller );
		DrawDrawerTabs( actors );
		DrawOutput( actors, controller, output );
		DrawRegion( DesignerWorkspaceRegion::Status, actors, controller );
		if ( !m_assetError.empty() ) DesignerUI::WrappedText( DesignerUI::Tone::Error, m_assetError.c_str() );
		EndActiveFrame( actors, controller );
		if ( m_requestedDrawer )
		{
			m_drawer = *m_requestedDrawer;
			m_requestedDrawer.reset();
		}
	}
};

//-----------------------------------------------------------------------------------------------
DesignerTools::DesignerTools( AbilityAssetLibrary const& assets )
	: m_abilityAssets( assets )
{
}

//-----------------------------------------------------------------------------------------------
DesignerTools::~DesignerTools() = default;

//-----------------------------------------------------------------------------------------------
void DesignerTools::DetachSession()
{
	if ( !m_state )
	{
		return;
	}

	State& state = *m_state;
	bool const retryInitialLoad = !state.m_document.IsLoaded() && !state.m_error.empty();
	state.m_runtime.CancelAllPending();
	state.m_equipmentPanel   = DesignerAbilityEquipmentPanel( m_abilityAssets );
	state.m_keyBindingsPanel = DesignerKeyBindingsPanel {};
	state.m_graphPanel.Reset();
	state.m_timelinePanel.DetachSession();
	state.m_previewPanel.DetachSession();
	state.m_preview = nullptr;
	state.m_enemyLoadoutPanel.DetachSession();
	state.m_particlePanel.DetachSession();
	state.m_attributePanel.DetachSession();
	state.m_characterPanel.DetachSession();
	state.m_previewVertices.clear();
	state.m_hasSession         = false;
	state.m_previewRange       = -1.f;
	state.m_previewAngle       = -1.f;
	state.m_confirmRequested   = false;
	state.m_pendingReload      = false;
	state.m_pendingSelection.clear();
	state.m_pendingAssetOpen.reset();
	state.m_requestedDrawer.reset();
	state.m_requestedAction    = State::Action::None;
	state.m_requestedSelection = -1;
	state.m_focusPlayer        = false;
	state.m_revealDetails      = false;
	state.m_rootFocus.clear();
	if ( retryInitialLoad )
	{
		state.m_loadAttempted = false;
	}
	else
	{
		state.m_error.clear();
	}
	state.m_status.clear();
}

//-----------------------------------------------------------------------------------------------
void DesignerTools::RefreshResources()
{
	if ( m_state )
	{
		m_state->m_refreshBrowser = true;
		m_state->m_graphPanel.Reset();
		m_state->m_configuredPanel.RefreshResources( m_state->m_document );
		m_state->m_enemyLoadoutPanel.RefreshResources();
		m_state->m_particlePanel.RefreshResources();
		m_state->m_attributePanel.RefreshResources();
		m_state->m_characterPanel.RefreshResources();
	}
}

void DesignerTools::Update( std::vector<Actor*> const& actors )
{
	if ( m_state )
	{
		m_state->m_runtime.Update( actors );
	}
}

void DesignerTools::RenderPreview( std::vector<Actor*> const& actors, Actor const* previewActor, bool isOpen ) const
{
	if ( !isOpen || !m_state || !m_state->m_showRangePreview || !m_state->m_abilityTabActive || !IsPreviewActorAlive( previewActor, actors ) )
	{
		return;
	}
	State const& state = *m_state;
	AbilityDraft const& draft = state.m_document.m_draft;
	if ( state.m_document.m_selected < 0 || ( draft.m_type != "Melee" && draft.m_type != "AOE" ) )
	{
		return;
	}
	float const range = draft.m_type == "AOE" ? draft.m_radius : draft.m_hitRange;
	float const angle = draft.m_type == "AOE" ? 360.f : draft.m_angleDegrees;
	if ( state.m_previewRange != range || state.m_previewAngle != angle )
	{
		BuildRangePreview( state.m_previewVertices, range, angle );
		state.m_previewRange = range;
		state.m_previewAngle = angle;
	}
	if ( state.m_previewVertices.empty() )
	{
		return;
	}
	Mat44 transform;
	transform.AppendTranslation3D( previewActor->m_position + Vec3( 0.f, 0.f, 0.04f ) );
	EulerAngles yawOnly;
	yawOnly.m_yawDegrees = previewActor->m_orientation.m_yawDegrees;
	transform.Append( yawOnly.GetAsMatrix_IFwd_JLeft_KUp() );
	Renderer& renderer = *g_engine->m_render;
	renderer.BindShader( ShaderType::Default );
	renderer.BindTexture( g_defaultWhiteTexture );
	renderer.SetModelConstants( transform );
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.SetDepthMode( DepthMode::READ_ONLY_LESS_EQUAL );
	renderer.DrawVertexArray( state.m_previewVertices );
	renderer.SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
	renderer.SetBlendMode( BlendMode::OPAQUE );
	renderer.SetModelConstants();
}


//-----------------------------------------------------------------------------------------------
void DesignerTools::Draw( std::vector<Actor*> const& actors, PlayerController* playerController, bool& isOpen, bool hasSession, AbilityPreviewSession* preview,
	ParticlePreviewSession* particlePreview, CharacterPreviewSession* characterPreview )
{
	if ( !isOpen )
	{
		if ( m_state )
		{
			m_state->m_graphPanel.Reset();
		}
		if ( ImGui::GetCurrentContext() && ImGui::DockBuilderGetNode( ImHashStr( "DesignerTools.PrivateDockSpace.v3" ) ) )
		{
			ImGui::DockSpace( ImHashStr( "DesignerTools.PrivateDockSpace.v3" ), ImVec2( 0.f, 0.f ), ImGuiDockNodeFlags_KeepAliveOnly );
		}
		return;
	}
	if ( !m_state )
	{
		m_state = std::make_unique<State>( m_abilityAssets );
	}
	State& state       = *m_state;
	state.m_hasSession = hasSession;
	state.m_preview    = preview;
	state.m_graphDrawn = false;
	if ( !state.m_loadAttempted )
	{
		state.Reload();
	}
	DesignerUI::ScopedTheme theme;
	ImGuiViewportP const* viewport = static_cast< ImGuiViewportP const* >( ImGui::GetMainViewport() );
	ImRect const         workArea = viewport->GetBuildWorkRect();
	ImGui::SetNextWindowPos( workArea.Min, ImGuiCond_Always );
	ImGui::SetNextWindowSize( workArea.GetSize(), ImGuiCond_Always );
	ImGui::SetNextWindowViewport( viewport->ID );
	ImGui::SetNextWindowBgAlpha( 1.f );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 0.f );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 0.f );
	ImGuiWindowFlags const flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;
	bool const visible = ImGui::Begin( "Ability Designer###DesignerTools.Workspace.v2", nullptr, flags );
	ImGui::PopStyleVar( 2 );
	if ( visible )
	{
		state.DrawWorkspace( actors, playerController, particlePreview, characterPreview );
	}
	else if ( ImGui::DockBuilderGetNode( ImHashStr( "DesignerTools.PrivateDockSpace.v3" ) ) )
	{
		ImGui::DockSpace( ImHashStr( "DesignerTools.PrivateDockSpace.v3" ), ImVec2( 0.f, 0.f ), ImGuiDockNodeFlags_KeepAliveOnly );
	}
	ImGui::End();
	if ( !state.m_graphDrawn )
	{
		state.m_graphPanel.Reset();
	}
	state.m_preview = nullptr;
}
