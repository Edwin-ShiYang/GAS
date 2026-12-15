#include "Game/DesignerUI.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>

namespace
{
	ImVec4 Color( unsigned int rgb, float alpha = 1.f )
	{
		return ImVec4( static_cast< float >( ( rgb >> 16 ) & 0xffu ) / 255.f, static_cast< float >( ( rgb >> 8 ) & 0xffu ) / 255.f, static_cast< float >( rgb & 0xffu ) / 255.f, alpha );
	}

	ImVec4 const BASE = Color( 0x1e1e2e );
	ImVec4 const MANTLE = Color( 0x181825 );
	ImVec4 const CRUST = Color( 0x11111b );
	ImVec4 const FIELD = Color( 0x171723 );
	ImVec4 const PANEL = Color( 0x242435 );
	ImVec4 const SURFACE_0 = Color( 0x313244 );
	ImVec4 const SURFACE_1 = Color( 0x45475a );
	ImVec4 const SURFACE_2 = Color( 0x585b70 );
	ImVec4 const OVERLAY_0 = Color( 0x6c7086 );
	ImVec4 const OVERLAY_1 = Color( 0x7f849c );
	ImVec4 const OVERLAY_2 = Color( 0x9399b2 );
	ImVec4 const TEXT = Color( 0xcdd6f4 );
	ImVec4 const SUBTEXT_1 = Color( 0xbac2de );
	ImVec4 const SUBTEXT_0 = Color( 0xa6adc8 );
	ImVec4 const LAVENDER = Color( 0xb4befe );
	ImVec4 const BLUE = Color( 0x89b4fa );
	ImVec4 const MAUVE = Color( 0xcba6f7 );
	ImVec4 const TEAL = Color( 0x94e2d5 );
	ImVec4 const GREEN = Color( 0xa6e3a1 );
	ImVec4 const YELLOW = Color( 0xf9e2af );
	ImVec4 const PEACH = Color( 0xfab387 );
	ImVec4 const RED = Color( 0xf38ba8 );

	ImVec4 WithAlpha( ImVec4 color, float alpha )
	{
		color.w = alpha;
		return color;
	}

	void PushColor( int& count, ImGuiCol index, ImVec4 const& color )
	{
		ImGui::PushStyleColor( index, color );
		++count;
	}

	void PushVar( int& count, ImGuiStyleVar index, float value )
	{
		ImGui::PushStyleVar( index, value );
		++count;
	}

	void PushVar( int& count, ImGuiStyleVar index, ImVec2 const& value )
	{
		ImGui::PushStyleVar( index, value );
		++count;
	}

	ImVec4 const& ToneColor( DesignerUI::Tone tone )
	{
		switch ( tone )
		{
			case DesignerUI::Tone::Muted: return SUBTEXT_0;
			case DesignerUI::Tone::Accent: return BLUE;
			case DesignerUI::Tone::Success: return GREEN;
			case DesignerUI::Tone::Warning: return YELLOW;
			case DesignerUI::Tone::Error: return RED;
			case DesignerUI::Tone::Text: return TEXT;
		}

		return TEXT;
	}

	//-----------------------------------------------------------------------------------------------
	float GetPropertyLabelWidth( char const* label )
	{
		float const textWidth = ImGui::CalcTextSize( label ? label : "" ).x;
		float const preferredWidth = std::max( ImGui::GetFontSize() * 12.f, textWidth + ImGui::GetStyle().CellPadding.x * 2.f );
		float const maximumWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x * 0.45f );
		return std::min( preferredWidth, maximumWidth );
	}

	//-----------------------------------------------------------------------------------------------
	void DrawPropertyLabel( char const* label )
	{
		char const* text = label ? label : "";
		float const availableWidth = ImGui::GetContentRegionAvail().x;
		ImGui::PushTextWrapPos( -1.f );
		ImGui::TextUnformatted( text );
		ImGui::PopTextWrapPos();
		if ( ImGui::CalcTextSize( text ).x > availableWidth && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
		{
			ImGui::SetTooltip( "%s", text );
		}
	}
}

namespace DesignerUI
{
	ScopedTheme::ScopedTheme()
	{

		PushColor( m_colorCount, ImGuiCol_Text, TEXT );
		PushColor( m_colorCount, ImGuiCol_TextDisabled, SUBTEXT_0 );
		PushColor( m_colorCount, ImGuiCol_WindowBg, BASE );
		PushColor( m_colorCount, ImGuiCol_ChildBg, MANTLE );
		PushColor( m_colorCount, ImGuiCol_PopupBg, MANTLE );
		PushColor( m_colorCount, ImGuiCol_Border, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_BorderShadow, WithAlpha( CRUST, 0.f ) );
		PushColor( m_colorCount, ImGuiCol_FrameBg, FIELD );
		PushColor( m_colorCount, ImGuiCol_FrameBgHovered, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_FrameBgActive, SURFACE_2 );
		PushColor( m_colorCount, ImGuiCol_TitleBg, MANTLE );
		PushColor( m_colorCount, ImGuiCol_TitleBgActive, MANTLE );
		PushColor( m_colorCount, ImGuiCol_TitleBgCollapsed, CRUST );
		PushColor( m_colorCount, ImGuiCol_MenuBarBg, MANTLE );
		PushColor( m_colorCount, ImGuiCol_ScrollbarBg, CRUST );
		PushColor( m_colorCount, ImGuiCol_ScrollbarGrab, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_ScrollbarGrabHovered, SURFACE_2 );
		PushColor( m_colorCount, ImGuiCol_ScrollbarGrabActive, OVERLAY_0 );
		PushColor( m_colorCount, ImGuiCol_CheckMark, BLUE );
		PushColor( m_colorCount, ImGuiCol_CheckboxSelectedBg, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_SliderGrab, BLUE );
		PushColor( m_colorCount, ImGuiCol_SliderGrabActive, LAVENDER );
		PushColor( m_colorCount, ImGuiCol_Button, PANEL );
		PushColor( m_colorCount, ImGuiCol_ButtonHovered, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_ButtonActive, SURFACE_2 );
		PushColor( m_colorCount, ImGuiCol_Header, WithAlpha( BLUE, 0.16f ) );
		PushColor( m_colorCount, ImGuiCol_HeaderHovered, WithAlpha( BLUE, 0.23f ) );
		PushColor( m_colorCount, ImGuiCol_HeaderActive, WithAlpha( BLUE, 0.32f ) );
		PushColor( m_colorCount, ImGuiCol_Separator, SURFACE_0 );
		PushColor( m_colorCount, ImGuiCol_SeparatorHovered, OVERLAY_0 );
		PushColor( m_colorCount, ImGuiCol_SeparatorActive, BLUE );
		PushColor( m_colorCount, ImGuiCol_ResizeGrip, WithAlpha( SURFACE_1, 0.6f ) );
		PushColor( m_colorCount, ImGuiCol_ResizeGripHovered, OVERLAY_1 );
		PushColor( m_colorCount, ImGuiCol_ResizeGripActive, BLUE );
		PushColor( m_colorCount, ImGuiCol_InputTextCursor, TEXT );
		PushColor( m_colorCount, ImGuiCol_TabHovered, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_Tab, MANTLE );
		PushColor( m_colorCount, ImGuiCol_TabSelected, SURFACE_0 );
		PushColor( m_colorCount, ImGuiCol_TabSelectedOverline, BLUE );
		PushColor( m_colorCount, ImGuiCol_TabDimmed, MANTLE );
		PushColor( m_colorCount, ImGuiCol_TabDimmedSelected, BASE );
		PushColor( m_colorCount, ImGuiCol_TabDimmedSelectedOverline, OVERLAY_0 );
		PushColor( m_colorCount, ImGuiCol_DockingPreview, WithAlpha( BLUE, 0.24f ) );
		PushColor( m_colorCount, ImGuiCol_DockingEmptyBg, CRUST );
		PushColor( m_colorCount, ImGuiCol_PlotLines, TEAL );
		PushColor( m_colorCount, ImGuiCol_PlotLinesHovered, PEACH );
		PushColor( m_colorCount, ImGuiCol_PlotHistogram, MAUVE );
		PushColor( m_colorCount, ImGuiCol_PlotHistogramHovered, YELLOW );
		PushColor( m_colorCount, ImGuiCol_TableHeaderBg, SURFACE_0 );
		PushColor( m_colorCount, ImGuiCol_TableBorderStrong, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_TableBorderLight, SURFACE_0 );
		PushColor( m_colorCount, ImGuiCol_TableRowBg, WithAlpha( BASE, 0.f ) );
		PushColor( m_colorCount, ImGuiCol_TableRowBgAlt, WithAlpha( SURFACE_0, 0.3f ) );
		PushColor( m_colorCount, ImGuiCol_TextLink, BLUE );
		PushColor( m_colorCount, ImGuiCol_TextSelectedBg, WithAlpha( BLUE, 0.28f ) );
		PushColor( m_colorCount, ImGuiCol_TreeLines, SURFACE_1 );
		PushColor( m_colorCount, ImGuiCol_DragDropTarget, YELLOW );
		PushColor( m_colorCount, ImGuiCol_DragDropTargetBg, WithAlpha( YELLOW, 0.14f ) );
		PushColor( m_colorCount, ImGuiCol_UnsavedMarker, PEACH );
		PushColor( m_colorCount, ImGuiCol_NavCursor, BLUE );
		PushColor( m_colorCount, ImGuiCol_NavWindowingHighlight, WithAlpha( OVERLAY_2, 0.8f ) );
		PushColor( m_colorCount, ImGuiCol_NavWindowingDimBg, WithAlpha( CRUST, 0.66f ) );
		PushColor( m_colorCount, ImGuiCol_ModalWindowDimBg, WithAlpha( CRUST, 0.72f ) );

		PushVar( m_varCount, ImGuiStyleVar_DisabledAlpha, 0.55f );
		PushVar( m_varCount, ImGuiStyleVar_WindowPadding, ImVec2( 10.f, 8.f ) );
		PushVar( m_varCount, ImGuiStyleVar_WindowRounding, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_WindowBorderSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_ChildRounding, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_ChildBorderSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_PopupRounding, 3.f );
		PushVar( m_varCount, ImGuiStyleVar_PopupBorderSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_FramePadding, ImVec2( 6.f, 3.f ) );
		PushVar( m_varCount, ImGuiStyleVar_FrameRounding, 2.f );
		PushVar( m_varCount, ImGuiStyleVar_FrameBorderSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_ItemSpacing, ImVec2( 6.f, 4.f ) );
		PushVar( m_varCount, ImGuiStyleVar_ItemInnerSpacing, ImVec2( 5.f, 3.f ) );
		PushVar( m_varCount, ImGuiStyleVar_IndentSpacing, 13.f );
		PushVar( m_varCount, ImGuiStyleVar_CellPadding, ImVec2( 5.f, 3.f ) );
		PushVar( m_varCount, ImGuiStyleVar_ScrollbarSize, 10.f );
		PushVar( m_varCount, ImGuiStyleVar_ScrollbarRounding, 3.f );
		PushVar( m_varCount, ImGuiStyleVar_GrabMinSize, 10.f );
		PushVar( m_varCount, ImGuiStyleVar_GrabRounding, 3.f );
		PushVar( m_varCount, ImGuiStyleVar_TabRounding, 0.f );
		PushVar( m_varCount, ImGuiStyleVar_TabBorderSize, 0.f );
		PushVar( m_varCount, ImGuiStyleVar_TabBarBorderSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_TabBarOverlineSize, 2.f );
		PushVar( m_varCount, ImGuiStyleVar_TreeLinesSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_MenuItemRounding, 2.f );
		PushVar( m_varCount, ImGuiStyleVar_SelectableRounding, 2.f );
		PushVar( m_varCount, ImGuiStyleVar_SeparatorTextBorderSize, 1.f );
		PushVar( m_varCount, ImGuiStyleVar_SeparatorTextAlign, ImVec2( 0.f, 0.5f ) );
		PushVar( m_varCount, ImGuiStyleVar_SeparatorTextPadding, ImVec2( 0.f, 2.f ) );
	}

	ScopedTheme::~ScopedTheme()
	{
		ImGui::PopStyleVar( m_varCount );
		ImGui::PopStyleColor( m_colorCount );
	}

	void Text( Tone tone, char const* text )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, ToneColor( tone ) );
		ImGui::TextUnformatted( text ? text : "" );
		ImGui::PopStyleColor();
	}

	void WrappedText( Tone tone, char const* text )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, ToneColor( tone ) );
		ImGui::PushTextWrapPos( 0.f );
		ImGui::TextUnformatted( text ? text : "" );
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
	}

	void SectionTitle( char const* text )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, SUBTEXT_1 );
		ImGui::SeparatorText( text ? text : "" );
		ImGui::PopStyleColor();
	}

	bool PrimaryButton( char const* label, float width, float height )
	{
		ImGui::PushStyleColor( ImGuiCol_Text, CRUST );
		ImGui::PushStyleColor( ImGuiCol_Button, BLUE );
		ImGui::PushStyleColor( ImGuiCol_ButtonHovered, LAVENDER );
		ImGui::PushStyleColor( ImGuiCol_ButtonActive, MAUVE );
		bool const pressed = ImGui::Button( label ? label : "", ImVec2( width, height ) );
		ImGui::PopStyleColor( 4 );
		return pressed;
	}

	//-----------------------------------------------------------------------------------------------
	bool FloatProperty( char const* label, float& value, char const* format, float step )
	{
		float const labelWidth = GetPropertyLabelWidth( label );
		ImGui::PushID( label ? label : "" );

		if ( !ImGui::BeginTable( "Property", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH ) )
		{
			ImGui::PopID();
			return false;
		}

		ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, labelWidth );
		ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		ImGui::AlignTextToFramePadding();
		DrawPropertyLabel( label );
		ImGui::TableSetColumnIndex( 1 );
		ImGui::SetNextItemWidth( std::max( 1.f, std::min( ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 10.f ) ) );
		ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputScalar, true );
		bool const changed = ImGui::InputFloat( "##Value", &value, step, 0.f, format ? format : "%.3f" );
		ImGui::PopItemFlag();
		ImGui::EndTable();
		ImGui::PopID();
		return changed;
	}

	//-----------------------------------------------------------------------------------------------
	bool ChoiceProperty( char const* label, std::string& value, std::vector< std::string > const& choices, char const* emptyLabel )
	{
		float const labelWidth = GetPropertyLabelWidth( label );
		ImGui::PushID( label ? label : "" );

		if ( !ImGui::BeginTable( "Property", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH ) )
		{
			ImGui::PopID();
			return false;
		}

		ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, labelWidth );
		ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		ImGui::AlignTextToFramePadding();
		DrawPropertyLabel( label );
		ImGui::TableSetColumnIndex( 1 );
		ImGui::SetNextItemWidth( -1.f );
		bool changed = false;
		char const* preview = value.empty() ? ( emptyLabel ? emptyLabel : "" ) : value.c_str();

		bool const open = ImGui::BeginCombo( "##Value", preview, ImGuiComboFlags_HeightLarge );
		if ( !open && ImGui::IsItemHovered() && ImGui::CalcTextSize( preview ).x > ImGui::GetItemRectSize().x - ImGui::GetFrameHeight() - 2.f * ImGui::GetStyle().FramePadding.x )
		{
			ImGui::SetTooltip( "%s", preview );
		}
		if ( open )
		{
			for ( std::string const& choice : choices )
			{
				bool const selected = value == choice;

				if ( ImGui::Selectable( choice.c_str(), selected ) )
				{
					value = choice;
					changed = true;
				}

				if ( selected )
				{
					ImGui::SetItemDefaultFocus();
				}
			}

			ImGui::EndCombo();
		}

		ImGui::EndTable();
		ImGui::PopID();
		return changed;
	}
}
