#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerAbilityTimelinePanel.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/DesignerAbilityActions.hpp"
#include "Game/DesignerAbilityDocument.hpp"
#include "Game/DesignerConfiguredAbilityPanel.hpp"
#include "Game/DesignerUI.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Animation/AnimationSequence.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
	enum class MarkerKind
	{
		Time,
		Event,
		ScheduledPoint
	};

	struct Marker
	{
		AbilityBehaviorTimelineMarker m_description;
		double m_seconds = 0.0;
		MarkerKind m_kind = MarkerKind::Time;
	};

	struct Span
	{
		std::string m_label;
		double m_start = 0.0;
		double m_end = 0.0;
	};

	struct Track
	{
		std::string m_label;
		std::vector< Marker > m_markers;
		std::vector< Span > m_spans;
		std::vector< int > m_markerChoices;
	};

	struct Timeline
	{
		std::string m_sequence;
		double m_duration = 0.0;
		double m_animEnd = 0.0;
		double m_executionEnd = 0.0;
		bool m_hasScheduledPoints = false;
		std::vector< Track > m_tracks;
	};

	bool HasScalarField( AbilityBehaviorDescriptor const& descriptor, std::string const& id )
	{
		for ( AbilityBehaviorField const& field : descriptor.GetFields() )
		{
			if ( field.m_id == id )
				return field.m_type != AbilityBehaviorFieldType::Collection && field.m_type != AbilityBehaviorFieldType::BehaviorList;
		}
		return false;
	}

	std::string BuildTrack( AbilityActionDefinition const& action, ConfiguredAnimationPlan const& plan, size_t index, Track& track )
	{
		track.m_label = std::to_string( index + 1 ) + ". " + action.m_descriptor->GetDisplayName();
		auto const& points = plan.m_behaviorTimelines [ index ];
		auto const description = action.m_definition->DescribeTimeline();
		bool const useRawPoints = description.m_markers.empty() && description.m_spans.empty();
		std::map< std::uint32_t, std::vector< double > > times;
		for ( AbilityBehaviorTimedEvent const& point : points )
		{
			if ( !std::isfinite( point.m_animationSeconds ) || point.m_animationSeconds < 0.0 || point.m_animationSeconds > plan.m_executionEndSeconds )
				return "A scheduled point has an invalid time.";
			if ( useRawPoints )
				track.m_markers.push_back( { { point.m_token, "Point " + std::to_string( point.m_token ), {}, {} }, point.m_animationSeconds, MarkerKind::ScheduledPoint } );
			else
				times [ point.m_token ].push_back( point.m_animationSeconds );
		}
		std::map< std::uint32_t, double > marked;
		for ( AbilityBehaviorTimelineMarker const& marker : description.m_markers )
		{
			auto const found = times.find( marker.m_token );
			if ( found == times.end() || found->second.size() != 1 )
				return "Marker '" + marker.m_label + "' needs one scheduled point for its token.";
			double const seconds = found->second.front();
			if ( marker.m_label.empty() || !marked.emplace( marker.m_token, seconds ).second )
				return "Timeline markers need labels and unique tokens.";
			if ( !marker.m_fieldId.empty() && !HasScalarField( *action.m_descriptor, marker.m_fieldId ) )
				return "Timeline field '" + marker.m_fieldId + "' must name a registered scalar.";
			bool const isEvent = !marker.m_eventName.empty();
			if ( isEvent )
			{
				auto const event = plan.m_eventTimes.find( marker.m_eventName );
				if ( event == plan.m_eventTimes.end() || event->second != seconds )
					return "Marker '" + marker.m_label + "' does not match its animation event.";
			}
			track.m_markers.push_back( { marker, seconds, isEvent ? MarkerKind::Event : MarkerKind::Time } );
		}
		for ( AbilityBehaviorTimelineSpan const& span : description.m_spans )
		{
			auto const start = marked.find( span.m_startToken );
			auto const end = marked.find( span.m_endToken );
			if ( span.m_label.empty() || start == marked.end() || end == marked.end() || start->second > end->second )
				return "Timeline span '" + span.m_label + "' needs labeled markers in time order.";
			track.m_spans.push_back( { span.m_label, start->second, end->second } );
		}
		return {};
	}

	std::string BuildTimelineView( Animator const& animator, ConfiguredAbilityDefinition const& definition, Timeline& result )
	{
		ConfiguredAnimationPlan plan;
		std::string error;
		if ( !ConfiguredAbilityAnimation::BuildPreviewPlan( animator, definition, plan, error ) )
			return error.empty() ? "Cannot resolve the authored animation." : error;
		auto const end = plan.m_eventTimes.find( "AnimEnd" );
		if ( end == plan.m_eventTimes.end() || !std::isfinite( end->second ) || end->second <= 0.f ||
			 !std::isfinite( plan.m_animationDurationSeconds ) || plan.m_animationDurationSeconds <= 0.0 ||
			 !std::isfinite( plan.m_executionEndSeconds ) || plan.m_executionEndSeconds < end->second ||
			 plan.m_behaviorTimelines.size() != definition.m_actions.size() )
			return "The authored plan has incomplete timing information.";
		Timeline candidate;
		candidate.m_sequence = plan.m_sequenceId;
		candidate.m_duration = plan.m_animationDurationSeconds;
		candidate.m_animEnd = end->second;
		candidate.m_executionEnd = plan.m_executionEndSeconds;
		for ( size_t i = 0; i < definition.m_actions.size(); ++i )
		{
			Track track;
			error = BuildTrack( definition.m_actions [ i ], plan, i, track );
			if ( !error.empty() )
				return track.m_label + ": " + error;
			if ( !track.m_markers.empty() && track.m_markers.front().m_kind == MarkerKind::ScheduledPoint )
				candidate.m_hasScheduledPoints = true;
			candidate.m_tracks.push_back( std::move( track ) );
		}
		result = std::move( candidate );
		return {};
	}

	struct Source
	{
		std::string m_profile;
		unsigned int m_handle;
		Animator const* m_animator;
		int m_rank;
	};

	bool HoldsAbility( Character const& character, GameplayTag const& tag )
	{
		auto const* asc = character.GetAbilitySystemComponent();
		if ( tag.IsValid() && asc )
		{
			for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
			{
				if ( ( spec.m_definition && spec.m_definition->m_tag == tag ) ||
					 ( spec.m_instance && spec.m_instance->m_definition && spec.m_instance->m_definition->m_tag == tag ) )
					return true;
			}
		}
		return false;
	}

	bool PreferredSource( Source const& left, Source const& right )
	{
		return std::tie( left.m_rank, left.m_profile, left.m_handle ) < std::tie( right.m_rank, right.m_profile, right.m_handle );
	}

	std::vector< Source > CollectSources( std::vector< Actor* > const& actors, Actor const* player, std::string const& tagName )
	{
		std::map< std::string, Source > profiles;
		GameplayTag const tag = GameplayTagManager::Get().RequestTag( tagName );
		for ( Actor const* actor : actors )
		{
			auto const* character = dynamic_cast< Character const* >( actor );
			if ( !character || character->IsDead() || !character->m_handle.IsValid() )
				continue;
			auto const* mesh = character->GetComponentByClass< SkeletalMeshComponent >();
			auto const* animator = mesh ? mesh->m_animator : nullptr;
			if ( !animator || !animator->m_stateMachine.m_graphDef || !animator->m_animationSetDef )
				continue;
			bool const holder = HoldsAbility( *character, tag );
			int const rank = ( holder ? 0 : 2 ) + ( actor == player ? 0 : 1 );
			Source source { character->m_definition.m_id, character->m_handle.GetData(), animator, rank };
			auto [it, inserted] = profiles.try_emplace( source.m_profile, source );
			if ( !inserted && PreferredSource( source, it->second ) )
				it->second = std::move( source );
		}
		std::vector< Source > sources;
		sources.reserve( profiles.size() );
		for ( auto& entry : profiles )
			sources.push_back( std::move( entry.second ) );
		std::sort( sources.begin(), sources.end(), PreferredSource );
		return sources;
	}

	using ClipKey = std::tuple< std::string, std::uintptr_t, float >;
	struct ResourceKey
	{
		std::tuple< std::uintptr_t, std::uintptr_t, std::uintptr_t, bool > m_identity {};
		std::vector< ClipKey > m_clips;

		bool Refresh( Animator const& animator, std::string const& trigger )
		{
			bool hasTrigger = false;
			for ( auto const& parameter : animator.m_parameters )
			{
				if ( parameter.m_type == AnimationParameterType::Trigger && parameter.m_name == trigger )
				{
					hasTrigger = true;
					break;
				}
			}
			auto const identity = std::make_tuple( reinterpret_cast< std::uintptr_t >( &animator ),
												   reinterpret_cast< std::uintptr_t >( animator.m_stateMachine.m_graphDef ),
												   reinterpret_cast< std::uintptr_t >( animator.m_animationSetDef ), hasTrigger );
			bool changed = identity != m_identity || m_clips.size() != animator.m_sequences.size();
			m_identity = identity;
			m_clips.resize( animator.m_sequences.size() );
			size_t index = 0;
			for ( auto const& entry : animator.m_sequences )
			{
				float duration = entry.second ? entry.second->m_durationSeconds : 0.f;
				if ( !std::isfinite( duration ) )
					duration = -1.f;
				auto const address = reinterpret_cast< std::uintptr_t >( entry.second );
				auto const clip = std::tie( entry.first, address, duration );
				if ( m_clips [ index ] != clip )
				{
					m_clips [ index ] = clip;
					changed = true;
				}
				++index;
			}
			return changed;
		}
	};

	struct Preview
	{
		ResourceKey m_key;
		Timeline m_timeline;
		std::string m_error;
		unsigned int m_revision = 0;
	};

	void DrawSourceChooser( std::vector< Source > const& sources, std::string& profile )
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted( "Source" );
		if ( ImGui::GetContentRegionAvail().x >= 8.f * ImGui::GetFontSize() )
			ImGui::SameLine();
		ImGui::SetNextItemWidth( -1.f );
		std::string const selected = profile.empty() ? "Automatic" : profile + " (profile)";
		if ( ImGui::BeginCombo( "##PreviewSource", selected.c_str() ) )
		{
			if ( ImGui::Selectable( "Automatic", profile.empty() ) )
				profile.clear();
			ImGui::PushID( "Profiles" );
			for ( Source const& source : sources )
			{
				std::string const label = source.m_profile + " (profile)";
				if ( ImGui::Selectable( label.c_str(), source.m_profile == profile ) )
					profile = source.m_profile;
			}
			ImGui::PopID();
			ImGui::EndCombo();
		}
	}

	std::string Seconds( double seconds, bool precise = false )
	{
		char text [ 48 ];
		std::snprintf( text, sizeof( text ), precise ? "%.9g s" : "%.4g s", seconds );
		return text;
	}

	std::string MarkerText( Marker const& marker )
	{
		auto const& description = marker.m_description;
		std::string text = description.m_label + "  " + Seconds( marker.m_seconds, true );
		if ( marker.m_kind == MarkerKind::ScheduledPoint )
			text += "  (scheduled point)";
		else
			text += marker.m_kind == MarkerKind::Event ? "  (event: " + description.m_eventName + ")" : "  (time)";
		if ( !description.m_fieldId.empty() )
			text += "  /  " + description.m_fieldId;
		return text;
	}

	void DrawMarkerChoice( Marker const& marker, int index, AbilityEditorDocument const& document, int action, DesignerConfiguredAbilityPanel& details )
	{
		ImGui::PushID( index );
		std::string const text = MarkerText( marker );
		if ( ImGui::Selectable( text.c_str() ) )
			details.FocusBehaviorField( document, action, marker.m_description.m_fieldId );
		if ( ImGui::IsItemHovered() )
			ImGui::SetTooltip( "%s", text.c_str() );
		ImGui::PopID();
	}

	struct Axis
	{
		float m_left;
		float m_right;
		double m_end;

		float At( double seconds ) const
		{
			return m_left + static_cast< float >( seconds / m_end ) * ( m_right - m_left );
		}
	};

	void DrawMarkerShape( ImDrawList& draw, float x, float y, float radius, MarkerKind kind )
	{
		if ( kind == MarkerKind::ScheduledPoint )
			draw.AddRect( { x - radius, y - radius }, { x + radius, y + radius }, ImGui::GetColorU32( ImGuiCol_TextDisabled ) );
		else if ( kind == MarkerKind::Event )
			draw.AddQuadFilled( { x, y - radius }, { x + radius, y }, { x, y + radius }, { x - radius, y }, ImGui::GetColorU32( ImGuiCol_PlotHistogram ) );
		else
			draw.AddCircleFilled( { x, y }, radius, ImGui::GetColorU32( ImGuiCol_PlotLines ) );
	}

	void DrawRuler( Axis const& axis, double animEnd, bool hasScheduledPoints, float width )
	{
		float const font = ImGui::GetFontSize();
		ImVec2 const pos = ImGui::GetCursorScreenPos();
		float const y = pos.y + font * 1.4f;
		float const endX = axis.At( animEnd );
		std::string const endLabel = "AnimEnd " + Seconds( animEnd );
		float const labelWidth = ImGui::CalcTextSize( endLabel.c_str() ).x;
		float const endLabelX = std::min( axis.m_right - labelWidth, endX );
		bool const stacked = endLabelX < axis.m_left + ImGui::CalcTextSize( "Activate" ).x + font * 0.5f;
		ImGui::Dummy( ImVec2( width, font * ( stacked || hasScheduledPoints ? 3.9f : 2.8f ) ) );
		auto* draw = ImGui::GetWindowDrawList();
		ImU32 const text = ImGui::GetColorU32( ImGuiCol_TextDisabled );
		ImU32 const line = ImGui::GetColorU32( ImGuiCol_Border );
		float const legendX = pos.x + font * 0.45f;
		DrawMarkerShape( *draw, legendX, pos.y + font * 0.5f, font * 0.25f, MarkerKind::Time );
		draw->AddText( { legendX + font * 0.55f, pos.y }, text, "Time" );
		DrawMarkerShape( *draw, legendX, y + font * 0.5f, font * 0.25f, MarkerKind::Event );
		draw->AddText( { legendX + font * 0.55f, y }, text, "Event" );
		if ( hasScheduledPoints )
		{
			float const legendY = pos.y + font * 2.8f;
			DrawMarkerShape( *draw, legendX, legendY + font * 0.5f, font * 0.25f, MarkerKind::ScheduledPoint );
			draw->AddText( { legendX + font * 0.55f, legendY }, text, "Point" );
		}
		draw->AddLine( { axis.m_left, y }, { axis.m_right, y }, line );
		float const count = std::clamp( ( axis.m_right - axis.m_left ) / ( 5.f * font ), 1.f, 12.f );
		double const stepGoal = axis.m_end / count;
		double const power = std::pow( 10.0, std::floor( std::log10( stepGoal ) ) );
		double const fraction = stepGoal / power;
		double const step = power * ( fraction <= 1.0 ? 1.0 : fraction <= 2.0 ? 2.0 : fraction <= 5.0 ? 5.0 : 10.0 );
		float nextLabelX = axis.m_left;
		for ( int i = 0; i <= 12 && i * step <= axis.m_end; ++i )
		{
			double const time = i * step;
			float const x = axis.At( time );
			std::string const label = Seconds( time );
			float const left = std::min( x, axis.m_right - ImGui::CalcTextSize( label.c_str() ).x );
			draw->AddLine( { x, y - 3.f }, { x, y + 3.f }, line );
			if ( left >= nextLabelX )
			{
				draw->AddText( { left, pos.y }, text, label.c_str() );
				nextLabelX = left + ImGui::CalcTextSize( label.c_str() ).x + font * 0.4f;
			}
		}
		float const endLabelY = y + 3.f + ( stacked ? font * 1.1f : 0.f );
		draw->AddLine( { endX, y }, { endX, endLabelY }, ImGui::GetColorU32( ImGuiCol_PlotHistogram ) );
		draw->AddText( { axis.m_left, y + 3.f }, text, "Activate" );
		draw->AddText( { endLabelX, endLabelY }, ImGui::GetColorU32( ImGuiCol_PlotHistogram ), endLabel.c_str() );
	}

	void DrawTrack( Axis const& axis, double animEnd, double executionEnd, Track& track, float width, AbilityEditorDocument const& document, int action, DesignerConfiguredAbilityPanel& details )
	{
		ImVec2 const pos = ImGui::GetCursorScreenPos();
		float const font = ImGui::GetFontSize();
		float const height = ImGui::GetFrameHeight() + 2.f;
		float const center = pos.y + height * 0.5f;
		float const radius = font * 0.34f;
		bool const clicked = ImGui::InvisibleButton( "##Track", { width, height } );
		bool const hovered = ImGui::IsItemHovered();
		auto* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled( pos, { pos.x + width, pos.y + height }, ImGui::GetColorU32( hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg ), 3.f );
		float const endX = axis.At( animEnd );
		if ( executionEnd > animEnd )
			draw->AddRectFilled( { endX, pos.y }, { axis.At( executionEnd ), pos.y + height }, ImGui::GetColorU32( ImGuiCol_PlotHistogram, 0.10f ) );
		draw->PushClipRect( pos, { axis.m_left - radius, pos.y + height }, true );
		draw->AddText( { pos.x + 3.f, center - font * 0.5f }, ImGui::GetColorU32( ImGuiCol_Text ), track.m_label.c_str() );
		draw->PopClipRect();
		draw->AddLine( { axis.m_left, center }, { axis.m_right, center }, ImGui::GetColorU32( ImGuiCol_Border ) );
		draw->AddLine( { endX, pos.y }, { endX, pos.y + height }, ImGui::GetColorU32( ImGuiCol_PlotHistogram, 0.5f ) );
		float const mouseX = ImGui::GetMousePos().x;
		Span const* hoveredSpan = nullptr;
		for ( Span const& span : track.m_spans )
		{
			float const left = axis.At( span.m_start );
			float const right = axis.At( span.m_end );
			draw->AddRectFilled( { left, center - font * 0.55f }, { right, center + font * 0.55f }, ImGui::GetColorU32( ImGuiCol_HeaderActive ), 2.f );
			ImVec2 const size = ImGui::CalcTextSize( span.m_label.c_str() );
			if ( right - left > size.x + 4.f * radius )
				draw->AddText( { ( left + right - size.x ) * 0.5f, center - font * 0.5f }, ImGui::GetColorU32( ImGuiCol_Text ), span.m_label.c_str() );
			if ( hovered && mouseX >= left && mouseX <= right )
				hoveredSpan = &span;
		}
		float const hitDistance = radius + 3.f;
		if ( track.m_markers.empty() )
			draw->AddText( { axis.m_left + radius, center - font * 0.5f }, ImGui::GetColorU32( ImGuiCol_TextDisabled ), "No scheduled points" );
		int hit = -1;
		int hitCount = 0;
		if ( clicked )
			track.m_markerChoices.clear();
		for ( size_t i = 0; i < track.m_markers.size(); ++i )
		{
			Marker const& marker = track.m_markers [ i ];
			float const x = axis.At( marker.m_seconds );
			DrawMarkerShape( *draw, x, center, radius, marker.m_kind );
			if ( track.m_markers.size() == 1 )
			{
				auto const& label = marker.m_description.m_label;
				float const labelWidth = ImGui::CalcTextSize( label.c_str() ).x;
				float const gap = radius + 3.f;
				float const labelX = x + gap + labelWidth < axis.m_right ? x + gap : x - gap - labelWidth;
				if ( labelX >= axis.m_left )
					draw->AddText( { labelX, center - font * 0.5f }, ImGui::GetColorU32( ImGuiCol_TextDisabled ), label.c_str() );
			}
			if ( hovered && std::fabs( mouseX - x ) <= hitDistance )
			{
				hit = static_cast< int >( i );
				++hitCount;
				if ( clicked )
					track.m_markerChoices.push_back( hit );
			}
		}
		if ( hovered )
		{
			if ( hitCount > 1 )
				ImGui::SetTooltip( "%d markers here. Click to choose.", hitCount );
			else if ( hitCount == 1 )
				ImGui::SetTooltip( "%s", MarkerText( track.m_markers [ hit ] ).c_str() );
			else if ( hoveredSpan )
				ImGui::SetTooltip( "%s  %s - %s", hoveredSpan->m_label.c_str(), Seconds( hoveredSpan->m_start, true ).c_str(), Seconds( hoveredSpan->m_end, true ).c_str() );
			else
				ImGui::SetTooltip( "%s", track.m_label.c_str() );
		}
		if ( clicked )
		{
			if ( hitCount > 1 )
				ImGui::OpenPopup( "Markers" );
			else
				details.FocusBehaviorField( document, action, hitCount == 1 ? track.m_markers [ hit ].m_description.m_fieldId : "" );
		}
		if ( ImGui::BeginPopup( "Markers" ) )
		{
			for ( int choice : track.m_markerChoices )
				DrawMarkerChoice( track.m_markers [ choice ], choice, document, action, details );
			ImGui::EndPopup();
		}
	}

	void DrawTimeline( Preview& preview, std::string const& profile, AbilityEditorDocument const& document, DesignerConfiguredAbilityPanel& details )
	{
		Timeline& timeline = preview.m_timeline;
		std::string summary = profile + " / " + timeline.m_sequence + "   Clip " + Seconds( timeline.m_duration );
		if ( timeline.m_executionEnd > timeline.m_animEnd )
			summary += "   Tail to " + Seconds( timeline.m_executionEnd );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, summary.c_str() );
		float const width = ImGui::GetContentRegionAvail().x;
		float const font = ImGui::GetFontSize();
		bool const compact = width < 16.f * font;
		float const left = ImGui::GetCursorScreenPos().x;
		Axis const axis { left + std::min( 10.f * font, width * 0.31f ), left + width - font * 0.55f, std::max( timeline.m_duration, timeline.m_executionEnd ) };
		if ( compact )
			ImGui::TextWrapped( "Activate 0 s   AnimEnd %s", Seconds( timeline.m_animEnd ).c_str() );
		else
			DrawRuler( axis, timeline.m_animEnd, timeline.m_hasScheduledPoints, width );
		for ( size_t i = 0; i < timeline.m_tracks.size(); ++i )
		{
			Track& track = timeline.m_tracks [ i ];
			int const action = static_cast< int >( i );
			ImGui::PushID( action );
			if ( compact )
			{
				if ( ImGui::Selectable( track.m_label.c_str() ) )
					details.FocusBehaviorField( document, action, "" );
				for ( Span const& span : track.m_spans )
				{
					ImGui::TextWrapped( "%s  %s - %s", span.m_label.c_str(), Seconds( span.m_start ).c_str(), Seconds( span.m_end ).c_str() );
					if ( ImGui::IsItemClicked() )
						details.FocusBehaviorField( document, action, "" );
					if ( ImGui::IsItemHovered() )
						ImGui::SetMouseCursor( ImGuiMouseCursor_Hand );
				}
				for ( size_t j = 0; j < track.m_markers.size(); ++j )
					DrawMarkerChoice( track.m_markers [ j ], static_cast< int >( j ), document, action, details );
			}
			else
				DrawTrack( axis, timeline.m_animEnd, timeline.m_executionEnd, track, width, document, action, details );
			ImGui::PopID();
		}
	}
}

struct DesignerAbilityTimelinePanel::State
{
	int m_selection = -2;
	std::string m_tag;
	std::string m_type;
	std::vector< AbilityActionDraft > m_actions;
	ConfiguredAbilityDefinition m_definition;
	std::string m_draftError;
	std::string m_profile;
	std::map< unsigned int, Preview > m_previews;
	unsigned int m_nextRevision = 0;

	void ReadDraft( AbilityEditorDocument const& document )
	{
		auto const& draft = document.m_draft;
		if ( m_selection == document.m_selected && m_tag == draft.m_tag && m_type == draft.m_type &&
			 m_definition.m_animationTrigger == draft.m_animationTrigger && m_actions == draft.m_actions )
			return;
		m_previews.clear();
		m_selection = document.m_selected;
		m_tag = draft.m_tag;
		m_type = draft.m_type;
		m_actions = draft.m_actions;
		m_definition.m_animationTrigger = draft.m_animationTrigger;
		m_definition.m_actions.clear();
		if ( !DesignerAbilityActions::Resolve( draft.m_actions, m_definition.m_actions, m_draftError ) && m_draftError.empty() )
			m_draftError = "Cannot read the draft behaviors.";
	}

	void DrawPreview( std::vector< Source > const& sources, AbilityEditorDocument const& document, DesignerConfiguredAbilityPanel& details )
	{
		std::vector< unsigned int > live;
		live.reserve( sources.size() );
		for ( Source const& source : sources )
			live.push_back( source.m_handle );
		for ( auto it = m_previews.begin(); it != m_previews.end(); )
		{
			if ( std::find( live.begin(), live.end(), it->first ) == live.end() )
				it = m_previews.erase( it );
			else
				++it;
		}
		std::string error;
		for ( Source const& source : sources )
		{
			if ( !m_profile.empty() && source.m_profile != m_profile )
				continue;
			auto& preview = m_previews [ source.m_handle ];
			if ( preview.m_key.Refresh( *source.m_animator, m_definition.m_animationTrigger ) )
			{
				preview.m_revision = ++m_nextRevision;
				preview.m_timeline = {};
				preview.m_error = BuildTimelineView( *source.m_animator, m_definition, preview.m_timeline );
			}
			if ( preview.m_error.empty() )
			{
				ImGui::PushID( static_cast< int >( preview.m_revision ) );
				DrawTimeline( preview, source.m_profile, document, details );
				ImGui::PopID();
				return;
			}
			if ( error.empty() )
				error = source.m_profile + ": " + preview.m_error;
		}
		if ( error.empty() )
			error = m_profile.empty() ? "No live character has an initialized Animator." : "No live character with this animation profile is available.";
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, error.c_str() );
	}
};

DesignerAbilityTimelinePanel::DesignerAbilityTimelinePanel() : m_state( std::make_unique< State >() )
{
}

DesignerAbilityTimelinePanel::~DesignerAbilityTimelinePanel() = default;

//-----------------------------------------------------------------------------------------------
void DesignerAbilityTimelinePanel::DetachSession()
{
	m_state->m_previews.clear();
	m_state->m_selection = -2;
	m_state->m_tag.clear();
	m_state->m_type.clear();
	m_state->m_actions.clear();
	m_state->m_definition.m_actions.clear();
	m_state->m_definition.m_animationTrigger.clear();
	m_state->m_draftError.clear();
}

void DesignerAbilityTimelinePanel::Draw( AbilityEditorDocument const& document, std::vector< Actor* > const& actors,
										 Actor const* player, DesignerConfiguredAbilityPanel& details, bool hasInvalidEdits )
{
	ImGui::PushID( this );
	DesignerUI::SectionTitle( "Behavior Timeline" );
	auto const sources = CollectSources( actors, player, document.m_draft.m_tag );
	DrawSourceChooser( sources, m_state->m_profile );
	if ( hasInvalidEdits )
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Correct the highlighted fields to preview this draft." );
	else
	{
		m_state->ReadDraft( document );
		if ( !m_state->m_draftError.empty() )
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, m_state->m_draftError.c_str() );
		else
			m_state->DrawPreview( sources, document, details );
	}
	ImGui::PopID();
}
