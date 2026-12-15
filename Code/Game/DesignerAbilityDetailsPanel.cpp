#include "Game/DesignerAbilityDetailsPanel.hpp"
#include "Game/DesignerUI.hpp"

#include "Game/DesignerAbilityDocument.hpp"
#include "Game/DesignerAbilitySchema.hpp"

#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <locale>
#include <map>
#include <sstream>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace
{
	struct FieldEdit
	{
		DesignerFieldValue m_acceptedValue;
		std::vector< char > m_buffer;
		std::string m_error;
		bool m_hasRejectedEdit = false;
	};

	bool MatchesLocation( DesignerField const& field, std::initializer_list< char const* > elementPath, char const* attribute )
	{
		if ( !attribute || field.m_xmlAttribute != attribute || field.m_xmlElementPath.size() != elementPath.size() )
		{
			return false;
		}

		return std::equal( field.m_xmlElementPath.begin(), field.m_xmlElementPath.end(), elementPath.begin() );
	}

	std::string FormatValue( DesignerFieldValue const& value )
	{
		if ( std::string const* text = std::get_if< std::string >( &value ) )
		{
			return *text;
		}

		char buffer [ 64 ] {};
		std::to_chars_result result {};

		if ( float const* floatNumber = std::get_if< float >( &value ) )
		{
			result = std::to_chars( buffer, buffer + sizeof( buffer ), *floatNumber );
		}
		else if ( int const* intNumber = std::get_if< int >( &value ) )
		{
			result = std::to_chars( buffer, buffer + sizeof( buffer ), *intNumber );
		}
		else
		{
			return std::get< bool >( value ) ? "true" : "false";
		}

		return result.ec == std::errc() ? std::string( buffer, result.ptr ) : std::string();
	}

	void SetBuffer( FieldEdit& edit, std::string const& text )
	{
		edit.m_buffer.assign( std::max< std::size_t >( 64, text.size() + 1 ), '\0' );
		std::copy( text.begin(), text.end(), edit.m_buffer.begin() );
	}

	void SynchronizeEdit( FieldEdit& edit, DesignerField const& field, DesignerFieldValue const& value )
	{
		edit.m_acceptedValue = value;
		SetBuffer( edit, FormatValue( value ) );
		field.ValidateValue( value, edit.m_error );
		edit.m_hasRejectedEdit = false;
	}

	int ResizeTextBuffer( ImGuiInputTextCallbackData* data )
	{
		if ( data->EventFlag == ImGuiInputTextFlags_CallbackResize )
		{
			auto& buffer = *static_cast< std::vector< char >* >( data->UserData );
			buffer.resize( static_cast< std::size_t >( data->BufSize ) );
			data->Buf = buffer.data();
		}

		return 0;
	}

	template< typename ValueType >
	bool ParseNumber( char const* text, ValueType& value )
	{
		std::istringstream stream( text );
		stream.imbue( std::locale::classic() );
		ValueType parsed {};

		if ( !( stream >> parsed ) )
		{
			return false;
		}

		stream >> std::ws;

		if ( !stream.eof() )
		{
			return false;
		}

		value = parsed;
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	std::string GetFieldLabelWithUnit( DesignerField const& field )
	{
		if ( field.m_unit.empty() )
		{
			return field.m_label;
		}
		return field.m_label + " (" + field.m_unit + ")";
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawField( DesignerField const& field, FieldEdit& edit, DesignerFieldValue& candidate, float inputWidth )
	{
		if ( field.GetType() == DesignerFieldType::Bool )
		{
			bool value = std::get< bool >( edit.m_acceptedValue );

			if ( ImGui::Checkbox( "##Value", &value ) )
			{
				candidate = value;
				return true;
			}

			return false;
		}

		if ( field.GetType() == DesignerFieldType::Text && !field.m_choices.empty() )
		{
			bool changed = false;
			std::string const selected = edit.m_buffer.data();
			ImGui::SetNextItemWidth( inputWidth );

			if ( ImGui::BeginCombo( "##Value", selected.c_str() ) )
			{
				for ( std::string const& choice : field.m_choices )
				{
					bool const isSelected = choice == selected;

					if ( ImGui::Selectable( choice.c_str(), isSelected ) )
					{
						candidate = choice;
						changed = true;
					}

					if ( isSelected )
					{
						ImGui::SetItemDefaultFocus();
					}
				}

				ImGui::EndCombo();
			}

			return changed;
		}

		ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackResize;

		if ( field.GetType() == DesignerFieldType::Float )
		{
			flags |= ImGuiInputTextFlags_CharsScientific;
		}
		else if ( field.GetType() == DesignerFieldType::Int )
		{
			flags |= ImGuiInputTextFlags_CharsDecimal;
		}

		if ( field.GetType() == DesignerFieldType::Float || field.GetType() == DesignerFieldType::Int )
		{
			ImGui::SetNextItemWidth( std::min( inputWidth, ImGui::GetFontSize() * 10.f ) );
		}
		else
		{
			ImGui::SetNextItemWidth( inputWidth );
		}
		ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
		bool const changed = ImGui::InputText( "##Value", edit.m_buffer.data(), edit.m_buffer.size(), flags, ResizeTextBuffer, &edit.m_buffer );
		ImGui::PopItemFlag();

		if ( !changed )
		{
			return false;
		}

		if ( field.GetType() == DesignerFieldType::Float )
		{
			float value = 0.f;

			if ( !ParseNumber( edit.m_buffer.data(), value ) || !std::isfinite( value ) )
			{
				edit.m_error = "Enter a finite number.";
				edit.m_hasRejectedEdit = true;
				return false;
			}

			candidate = value;
		}
		else if ( field.GetType() == DesignerFieldType::Int )
		{
			int value = 0;

			if ( !ParseNumber( edit.m_buffer.data(), value ) )
			{
				edit.m_error = "Enter a whole number within the int range.";
				edit.m_hasRejectedEdit = true;
				return false;
			}

			candidate = value;
		}
		else
		{
			candidate = std::string( edit.m_buffer.data() );
		}

		return true;
	}
}

struct DesignerAbilityDetailsPanel::State
{
	AbilityEditorDocument const* m_document = nullptr;
	std::string m_tag;
	std::string m_type;
	int m_selection = -2;
	std::map< std::string, FieldEdit > m_edits;
	bool m_readable = false;
	std::string m_focusField;

	bool Matches( AbilityEditorDocument const& document ) const
	{
		return m_document == &document && m_selection == document.m_selected && m_tag == document.m_draft.m_tag && m_type == document.m_draft.m_type;
	}
};

DesignerAbilityDetailsPanel::DesignerAbilityDetailsPanel() : m_state( std::make_unique< State >() )
{
}

DesignerAbilityDetailsPanel::~DesignerAbilityDetailsPanel() = default;

//-----------------------------------------------------------------------------------------------
bool DesignerAbilityDetailsPanel::Draw( AbilityEditorDocument& document, std::string& error )
{
	if ( !m_state->Matches( document ) )
	{
		Reset();
		m_state->m_document = &document;
		m_state->m_selection = document.m_selected;
		m_state->m_tag = document.m_draft.m_tag;
		m_state->m_type = document.m_draft.m_type;
	}

	m_state->m_readable = false;
	DesignerAbilitySchema const* schema = document.GetSchema();

	if ( !schema )
	{
		return false;
	}

	DesignerFieldValues values;
	std::string readError;

	if ( !document.ReadRegisteredValues( values, readError ) )
	{
		error = std::move( readError );
		return false;
	}

	m_state->m_readable = true;
	DesignerFieldValues savedValues;
	std::string savedError;
	bool const hasSaved = document.ReadSavedRegisteredValues( savedValues, savedError );
	std::vector< std::string > groups;

	for ( DesignerField const& field : schema->m_fields )
	{
		auto entry = m_state->m_edits.try_emplace( field.m_id );
		DesignerFieldValue const& value = values.at( field.m_id );

		if ( entry.second || entry.first->second.m_acceptedValue != value )
		{
			SynchronizeEdit( entry.first->second, field, value );
		}

		if ( std::find( groups.begin(), groups.end(), field.m_group ) == groups.end() )
		{
			groups.push_back( field.m_group );
		}
	}

	bool acceptedChange = false;
	ImGui::PushID( &document );
	ImGui::PushID( m_state->m_tag.c_str() );
	ImGui::PushID( m_state->m_type.c_str() );

	for ( std::string const& group : groups )
	{
		ImGui::PushID( group.c_str() );

		float preferredLabelWidth = ImGui::GetFontSize() * 12.f;
		for ( DesignerField const& field : schema->m_fields )
		{
			if ( field.m_group != group )
			{
				continue;
			}
			std::string const label = GetFieldLabelWithUnit( field );
			float const textWidth = ImGui::CalcTextSize( label.c_str() ).x + ImGui::GetStyle().CellPadding.x * 2.f;
			preferredLabelWidth = std::max( preferredLabelWidth, textWidth );
			if ( field.m_id == m_state->m_focusField )
			{
				ImGui::SetNextItemOpen( true, ImGuiCond_Always );
			}
		}
		float const maximumLabelWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x * 0.45f );
		float const labelWidth = std::min( preferredLabelWidth, maximumLabelWidth );
		if ( ImGui::CollapsingHeader( group.empty() ? "General" : group.c_str(), ImGuiTreeNodeFlags_DefaultOpen ) && ImGui::BeginTable( "Properties", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH ) )
		{
			ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, labelWidth );
			ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch );

			for ( DesignerField const& field : schema->m_fields )
			{
				if ( field.m_group != group )
				{
					continue;
				}

				FieldEdit& edit = m_state->m_edits.at( field.m_id );
				ImGui::PushID( field.m_id.c_str() );
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex( 0 );
				ImGui::AlignTextToFramePadding();
				std::string const label = GetFieldLabelWithUnit( field );
				float const availableLabelWidth = ImGui::GetContentRegionAvail().x;
				ImGui::PushTextWrapPos( -1.f );
				DesignerUI::Text( DesignerUI::Tone::Text, label.c_str() );
				ImGui::PopTextWrapPos();
				if ( ImGui::CalcTextSize( label.c_str() ).x > availableLabelWidth && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
				{
					ImGui::SetTooltip( "%s", label.c_str() );
				}
				auto const saved = savedValues.find( field.m_id );
				bool const modified = hasSaved && saved != savedValues.end() && saved->second != values.at( field.m_id );
				if ( modified )
				{
					DesignerUI::Text( DesignerUI::Tone::Warning, "Modified from Saved" );
				}
				ImGui::TableSetColumnIndex( 1 );
				DesignerFieldValue candidate;
				ImGuiStyle const& style = ImGui::GetStyle();
				float const resetButtonWidth = ImGui::CalcTextSize( "Reset" ).x + style.FramePadding.x * 2.f;
				float const inputWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x - resetButtonWidth - style.ItemSpacing.x );

				bool const focused = m_state->m_focusField == field.m_id;
				if ( focused )
				{
					ImGui::SetKeyboardFocusHere();
				}
				bool const edited = DrawField( field, edit, candidate, inputWidth );
				if ( focused )
				{
					ImGui::SetScrollHereY();
					m_state->m_focusField.clear();
				}

				if ( ImGui::IsItemHovered() && ( field.m_minValue || field.m_maxValue ) )
				{
					if ( field.m_minValue && field.m_maxValue )
					{
						ImGui::SetTooltip( "Min: %g | Max: %g", *field.m_minValue, *field.m_maxValue );
					}
					else if ( field.m_minValue )
					{
						ImGui::SetTooltip( "Min: %g", *field.m_minValue );
					}
					else
					{
						ImGui::SetTooltip( "Max: %g", *field.m_maxValue );
					}
				}

				if ( edited )
				{
					if ( document.SetRegisteredValue( field.m_id, candidate, edit.m_error ) )
					{
						edit.m_acceptedValue = candidate;
						edit.m_hasRejectedEdit = false;

						if ( field.GetType() == DesignerFieldType::Bool || !field.m_choices.empty() )
						{
							SetBuffer( edit, FormatValue( candidate ) );
						}

						acceptedChange = true;
						error.clear();
					}
					else
					{
						edit.m_hasRejectedEdit = true;
					}
				}

				ImGui::SameLine();
				ImGui::BeginDisabled( !hasSaved || ( !modified && !edit.m_hasRejectedEdit ) );
				bool const reset = ImGui::SmallButton( "Reset" );
				ImGui::EndDisabled();
				if ( reset && document.ResetRegisteredValue( field.m_id, edit.m_error ) )
				{
					SynchronizeEdit( edit, field, saved->second );
					acceptedChange = true;
					error.clear();
				}
				if ( !edit.m_error.empty() )
				{
					DesignerUI::WrappedText( DesignerUI::Tone::Error, edit.m_error.c_str() );
				}

				ImGui::PopID();
			}

			ImGui::EndTable();
		}

		ImGui::PopID();
	}

	ImGui::PopID();
	ImGui::PopID();
	ImGui::PopID();
	return acceptedChange;
}

bool DesignerAbilityDetailsPanel::FocusField( AbilityEditorDocument const& document, std::string const& fieldId )
{
	DesignerAbilitySchema const* schema = document.GetSchema();
	if ( !schema )
	{
		return false;
	}
	for ( DesignerField const& field : schema->m_fields )
	{
		if ( field.m_id == fieldId )
		{
			if ( !m_state->Matches( document ) )
			{
				Reset();
				m_state->m_document = &document;
				m_state->m_selection = document.m_selected;
				m_state->m_tag = document.m_draft.m_tag;
				m_state->m_type = document.m_draft.m_type;
			}
			m_state->m_focusField = fieldId;
			return true;
		}
	}
	return false;
}

bool DesignerAbilityDetailsPanel::FocusInvalidEdit( AbilityEditorDocument const& document )
{
	if ( !m_state->Matches( document ) )
	{
		return false;
	}
	for ( auto const& entry : m_state->m_edits )
	{
		if ( entry.second.m_hasRejectedEdit && FocusField( document, entry.first ) )
		{
			return true;
		}
	}
	return false;
}

bool DesignerAbilityDetailsPanel::HasField( AbilityEditorDocument const& document, std::initializer_list< char const* > elementPath, char const* attribute ) const
{
	DesignerAbilitySchema const* schema = document.GetSchema();

	if ( !schema || !m_state->m_readable || !m_state->Matches( document ) )
	{
		return false;
	}

	return std::any_of( schema->m_fields.begin(), schema->m_fields.end(), [ elementPath, attribute ] ( DesignerField const& field ) { return MatchesLocation( field, elementPath, attribute ); } );
}

bool DesignerAbilityDetailsPanel::HasInvalidEdits() const
{
	return std::any_of( m_state->m_edits.begin(), m_state->m_edits.end(), [] ( auto const& entry ) { return entry.second.m_hasRejectedEdit; } );
}

void DesignerAbilityDetailsPanel::Reset()
{
	*m_state = State();
}
