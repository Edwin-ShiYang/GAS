#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/DesignerConfiguredAbilityPanel.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTuningSession.hpp"
#include "Game/DesignerAbilityActions.hpp"
#include "Game/DesignerAbilityDocument.hpp"
#include "Game/DesignerUI.hpp"
#include "Game/GameHitResponse.hpp"

#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"
#include "ThirdParty/imGUI/imgui.h"

#include <algorithm>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <locale>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace
{
	using Element = tinyxml2::XMLElement;
	using Document = tinyxml2::XMLDocument;

	struct ChoiceCatalog
	{
		std::vector< std::string > const& m_effects;
		std::vector< std::string > const& m_tags;
		std::vector< std::string > const& m_events;
		std::vector< std::string > const& m_projectiles;
		std::vector< std::string > const& m_actorCues;
		std::vector< std::string > const& m_gameplayCues;
		std::vector< std::string > const& m_indicators;
	};

	std::vector< std::string > const& FieldChoices( AbilityBehaviorField const& field, ChoiceCatalog const& catalog )
	{
		if ( !field.m_choices.empty() )
		{
			return field.m_choices;
		}
		switch ( field.m_choiceSource )
		{
			case AbilityBehaviorChoices::Effects:
				return catalog.m_effects;
			case AbilityBehaviorChoices::GameplayTags:
				return catalog.m_tags;
			case AbilityBehaviorChoices::AnimationEvents:
				return catalog.m_events;
			case AbilityBehaviorChoices::ActorCues:
				return catalog.m_actorCues;
			case AbilityBehaviorChoices::GameplayCues:
				return catalog.m_gameplayCues;
			case AbilityBehaviorChoices::Projectiles:
				return catalog.m_projectiles;
			case AbilityBehaviorChoices::IndicatorTextures:
				return catalog.m_indicators;
			default:
				return field.m_choices;
		}
	}

	AbilityBehaviorValue DefaultValue( AbilityBehaviorField const& field, ChoiceCatalog const& catalog )
	{
		if ( field.m_defaultValue )
		{
			return *field.m_defaultValue;
		}
		AbilityBehaviorValue value;
		double const numericDefault = field.m_minValue.value_or( std::min( 0.0, field.m_maxValue.value_or( 0.0 ) ) );
		switch ( field.m_type )
		{
			case AbilityBehaviorFieldType::Float:
				value = static_cast< float >( numericDefault );
				break;
			case AbilityBehaviorFieldType::Int:
				value = static_cast< int >( numericDefault );
				break;
			case AbilityBehaviorFieldType::Bool:
				value = false;
				break;
			default:
				value = std::string();
				break;
		}
		if ( field.m_type == AbilityBehaviorFieldType::Text )
		{
			auto const& choices = FieldChoices( field, catalog );
			std::string& text = std::get< std::string >( value );
			if ( !field.m_allowEmpty && !choices.empty() )
			{
				text = choices.front();
			}
		}
		return value;
	}

	void WriteValue( Element& element, std::string const& attribute, AbilityBehaviorValue const& value )
	{
		if ( auto const* number = std::get_if< float >( &value ) )
		{
			element.SetAttribute( attribute.c_str(), *number );
		}
		else if ( auto const* integer = std::get_if< int >( &value ) )
		{
			element.SetAttribute( attribute.c_str(), *integer );
		}
		else if ( auto const* boolean = std::get_if< bool >( &value ) )
		{
			element.SetAttribute( attribute.c_str(), *boolean );
		}
		else if ( auto const* text = std::get_if< std::string >( &value ) )
		{
			element.SetAttribute( attribute.c_str(), text->c_str() );
		}
	}

	bool FindTarget( Document& document, Element& root, AbilityBehaviorField const& field, bool create, Element*& target, std::string& error )
	{
		target = &root;
		for ( std::string const& name : field.m_xmlElementPath )
		{
			Element* child = target->FirstChildElement( name.c_str() );
			if ( child && child->NextSiblingElement( name.c_str() ) )
			{
				error = "Repeated element path for field: " + field.m_label;
				return false;
			}
			if ( !child )
			{
				if ( !create )
				{
					target = nullptr;
					return true;
				}
				child = document.NewElement( name.c_str() );
				target->InsertEndChild( child );
			}
			target = child;
		}
		return true;
	}

	using Field = AbilityBehaviorField;
	using Fields = std::vector< Field >;
	using Path = std::vector< std::string >;

	bool IsList( Field const& field )
	{
		return field.m_type == AbilityBehaviorFieldType::Collection || field.m_type == AbilityBehaviorFieldType::BehaviorList;
	}

	Field const* FindChild( Field const& field, std::string const& id )
	{
		for ( Field const& child : field.m_children )
		{
			if ( child.m_id == id )
			{
				return &child;
			}
		}
		return nullptr;
	}

	std::string TextValue( Element const& entry, Field const& field )
	{
		Element const* target = &entry;
		for ( std::string const& name : field.m_xmlElementPath )
		{
			target = target->FirstChildElement( name.c_str() );
			if ( !target )
			{
				return {};
			}
		}
		char const* value = target->Attribute( field.m_xmlAttribute.c_str() );
		return value ? value : "";
	}

	bool HasCatalog( Field const& field )
	{
		return field.m_choiceSource != AbilityBehaviorChoices::None || !field.m_choices.empty();
	}

	std::set< std::string > UsedKeys( Element const* wrapper, Field const& list, Field const& key, Element const* except = nullptr )
	{
		std::set< std::string > used;
		for ( auto const* row = wrapper ? wrapper->FirstChildElement( list.m_entryElement.c_str() ) : nullptr; row; row = row->NextSiblingElement( list.m_entryElement.c_str() ) )
		{
			if ( row != except )
			{
				used.insert( TextValue( *row, key ) );
			}
		}
		return used;
	}

	std::vector< std::string > AvailableKeys( Field const& key, ChoiceCatalog const& catalog, std::set< std::string > const& used )
	{
		std::vector< std::string > available;
		for ( std::string const& choice : FieldChoices( key, catalog ) )
		{
			if ( !choice.empty() && used.count( choice ) == 0 )
			{
				available.push_back( choice );
			}
		}
		return available;
	}

	bool PopulateDefaults( Document& document, Element& root, Fields const& fields, ChoiceCatalog const& catalog, std::string& error );

	bool AppendEntry( Document& document, Element& owner, Field const& list, AbilityBehaviorEntrySchema const* type, std::string const* requestedKey, ChoiceCatalog const& catalog, std::string& error, Element* replace = nullptr )
	{
		Element* wrapper = nullptr;
		if ( !FindTarget( document, owner, list, false, wrapper, error ) )
		{
			return false;
		}
		Field const* key = FindChild( list, list.m_uniqueEntryFieldId );
		std::string value;
		if ( key )
		{
			auto const used = UsedKeys( wrapper, list, *key );
			auto const available = AvailableKeys( *key, catalog, used );
			if ( requestedKey )
			{
				value = *requestedKey;
			}
			else if ( key->m_defaultValue )
			{
				value = std::get< std::string >( *key->m_defaultValue );
			}
			bool const allowed = !value.empty() && !used.count( value ) && ( !HasCatalog( *key ) || std::find( available.begin(), available.end(), value ) != available.end() );
			if ( !allowed )
			{
				if ( requestedKey || available.empty() )
				{
					error = list.m_label + " needs an unused " + key->m_label + ".";
					return false;
				}
				value = available.front();
			}
		}
		Element* entry = document.NewElement( type ? type->m_typeName.c_str() : list.m_entryElement.c_str() );
		if ( !PopulateDefaults( document, *entry, type ? type->m_fields : list.m_children, catalog, error ) )
		{
			document.DeleteNode( entry );
			return false;
		}
		if ( key )
		{
			Element* target = nullptr;
			if ( !FindTarget( document, *entry, *key, true, target, error ) )
			{
				document.DeleteNode( entry );
				return false;
			}
			target->SetAttribute( key->m_xmlAttribute.c_str(), value.c_str() );
		}
		if ( !FindTarget( document, owner, list, true, wrapper, error ) )
		{
			document.DeleteNode( entry );
			return false;
		}
		if ( replace )
		{
			wrapper->InsertAfterChild( replace, entry );
			wrapper->DeleteChild( replace );
		}
		else
		{
			wrapper->InsertEndChild( entry );
		}
		return true;
	}

	bool PopulateDefaults( Document& document, Element& root, Fields const& fields, ChoiceCatalog const& catalog, std::string& error )
	{
		for ( AbilityBehaviorField const& field : fields )
		{
			if ( !field.m_required && !field.m_defaultValue && ( !IsList( field ) || field.m_minEntries == 0 ) )
			{
				continue;
			}
			Element* target = nullptr;
			if ( !FindTarget( document, root, field, true, target, error ) )
			{
				return false;
			}
			if ( IsList( field ) )
			{
				if ( field.m_type == AbilityBehaviorFieldType::BehaviorList && field.m_minEntries > 0 && field.m_entryTypes.empty() )
				{
					error = "No registered type is available for required list: " + field.m_label;
					return false;
				}
				for ( std::size_t index = 0; index < field.m_minEntries; ++index )
				{
					auto const* type = field.m_type == AbilityBehaviorFieldType::BehaviorList ? &field.m_entryTypes.front() : nullptr;
					if ( !AppendEntry( document, root, field, type, nullptr, catalog, error ) )
					{
						return false;
					}
				}
			}
			else
			{
				WriteValue( *target, field.m_xmlAttribute, DefaultValue( field, catalog ) );
			}
		}
		return true;
	}

	std::string Serialize( tinyxml2::XMLNode const& element )
	{
		tinyxml2::XMLPrinter printer( nullptr, true );
		element.Accept( &printer );
		return printer.CStr();
	}

	//-----------------------------------------------------------------------------------------------
	bool BeginProperty( char const* label, float widestLabelTextWidth = 0.f )
	{
		float const labelTextWidth = ImGui::CalcTextSize( label ).x;
		float const preferredLabelWidth = std::max( labelTextWidth, widestLabelTextWidth ) + ImGui::GetStyle().CellPadding.x * 2.f;
		float const defaultLabelWidth = ImGui::GetFontSize() * 12.f;
		float const maxLabelWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x ) * 0.45f;
		float const labelWidth = std::min( std::max( defaultLabelWidth, preferredLabelWidth ), maxLabelWidth );
		ImGui::PushID( label );
		if ( !ImGui::BeginTable( "Property", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH ) )
		{
			ImGui::PopID();
			return false;
		}
		ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthFixed, labelWidth );
		ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		float const availableLabelWidth = ImGui::GetContentRegionAvail().x;
		ImGui::AlignTextToFramePadding();
		ImGui::PushTextWrapPos( -1.f );
		ImGui::TextUnformatted( label );
		ImGui::PopTextWrapPos();
		if ( labelTextWidth > availableLabelWidth )
		{
			ImGui::SetItemTooltip( "%s", label );
		}
		ImGui::TableSetColumnIndex( 1 );
		ImGui::SetNextItemWidth( -1.f );
		return true;
	}

	void EndProperty()
	{
		ImGui::EndTable();
		ImGui::PopID();
	}

	int ResizeTextBuffer( ImGuiInputTextCallbackData* data )
	{
		if ( data->EventFlag == ImGuiInputTextFlags_CallbackResize )
		{
			auto* buffer = static_cast< std::vector< char >* >( data->UserData );
			buffer->resize( static_cast< std::size_t >( data->BufSize ) );
			data->Buf = buffer->data();
		}
		return 0;
	}

	bool TextProperty( char const* label, std::string& value )
	{
		if ( !BeginProperty( label ) )
		{
			return false;
		}
		std::vector< char > buffer( value.begin(), value.end() );
		buffer.resize( std::max< std::size_t >( value.size() + 1, 128 ), '\0' );
		bool const changed = ImGui::InputText( "##Value", buffer.data(), buffer.size(), ImGuiInputTextFlags_CallbackResize, ResizeTextBuffer, &buffer );
		if ( changed )
		{
			value = buffer.data();
		}
		EndProperty();
		return changed;
	}

	bool ChoiceControl( std::string& value, std::vector< std::string > const& choices, bool allowEmpty )
	{
		bool changed = false;
		char const* preview = value.empty() ? ( allowEmpty ? "None" : "Choose..." ) : value.c_str();
		if ( ImGui::BeginCombo( "##Value", preview, ImGuiComboFlags_HeightLarge ) )
		{
			if ( !value.empty() && std::find( choices.begin(), choices.end(), value ) == choices.end() )
			{
				ImGui::Selectable( value.c_str(), true, ImGuiSelectableFlags_Disabled );
			}
			if ( allowEmpty && ImGui::Selectable( "None", value.empty() ) )
			{
				value.clear();
				changed = true;
			}
			for ( std::size_t index = 0; index < choices.size(); ++index )
			{
				std::string const& choice = choices [ index ];
				if ( choice.empty() )
				{
					continue;
				}
				ImGui::PushID( static_cast< int >( index ) );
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
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		else if ( ImGui::IsItemHovered() && !value.empty() )
		{
			ImGui::SetTooltip( "%s", value.c_str() );
		}
		return changed;
	}

	//-----------------------------------------------------------------------------------------------
	float ValueWidthWithReset()
	{
		ImGuiStyle const& style = ImGui::GetStyle();
		float const resetWidth = ImGui::CalcTextSize( "Reset" ).x + 2.f * style.FramePadding.x;
		return std::max( 1.f, ImGui::GetContentRegionAvail().x - resetWidth - style.ItemSpacing.x );
	}

	template< typename Number >
	bool ParseNumber( char const* text, Number& value )
	{
		std::istringstream stream( text );
		stream.imbue( std::locale::classic() );
		if ( !( stream >> value ) )
		{
			return false;
		}
		stream >> std::ws;
		return stream.eof();
	}

	bool ReadValue( char const* text, AbilityBehaviorField const& field, ChoiceCatalog const& catalog, AbilityBehaviorValue& value )
	{
		if ( !text )
		{
			value = field.m_required && field.m_type == AbilityBehaviorFieldType::Text ? AbilityBehaviorValue( std::string() ) : DefaultValue( field, catalog );
			return !field.m_required || field.m_type == AbilityBehaviorFieldType::Text;
		}
		switch ( field.m_type )
		{
			case AbilityBehaviorFieldType::Float:
			{
				float number = 0.f;
				if ( !ParseNumber( text, number ) || !std::isfinite( number ) )
				{
					return false;
				}
				value = number;
				return true;
			}
			case AbilityBehaviorFieldType::Int:
			{
				int number = 0;
				if ( !ParseNumber( text, number ) )
				{
					return false;
				}
				value = number;
				return true;
			}
			case AbilityBehaviorFieldType::Bool:
			{
				std::string const boolean = text;
				if ( boolean != "true" && boolean != "false" && boolean != "1" && boolean != "0" )
				{
					return false;
				}
				value = boolean == "true" || boolean == "1";
				return true;
			}
			case AbilityBehaviorFieldType::Text:
				value = std::string( text );
				return true;
			default:
				return false;
		}
	}

	bool HasGroup( std::vector< AbilityActionDraft > const& actions, std::string const& group )
	{
		if ( group.empty() )
		{
			return false;
		}
		for ( AbilityActionDraft const& action : actions )
		{
			AbilityBehaviorDescriptor const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
			if ( descriptor && descriptor->GetExclusiveGroup() == group )
			{
				return true;
			}
		}
		return false;
	}

	bool CreateAction( AbilityBehaviorDescriptor const& descriptor, ChoiceCatalog const& catalog, AbilityActionDraft& action, std::string& error )
	{
		Document document;
		Element* root = document.NewElement( descriptor.GetTypeName().c_str() );
		document.InsertEndChild( root );
		if ( !PopulateDefaults( document, *root, descriptor.GetFields(), catalog, error ) )
		{
			return false;
		}
		AbilityActionDraft candidate;
		candidate.m_type = descriptor.GetTypeName();
		candidate.m_xml = Serialize( *root );
		action = std::move( candidate );
		return true;
	}

	bool FindTagName( GameplayTagNode const* node, int id, std::string const& prefix, std::string& name )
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
			std::string const path = prefix.empty() ? child->m_tag : prefix + "." + child->m_tag;
			if ( child->m_id == id )
			{
				name = path;
				return true;
			}
			if ( FindTagName( child, id, path, name ) )
			{
				return true;
			}
		}
		return false;
	}
}

//-----------------------------------------------------------------------------------------------
void DesignerConfiguredAbilityPanel::RefreshResources( AbilityEditorDocument const& document )
{
	m_choicesLoaded = false;
	LoadChoices( document );
}

void DesignerConfiguredAbilityPanel::LoadChoices( AbilityEditorDocument const& document )
{
	if ( m_choicesLoaded )
	{
		return;
	}
	std::set< std::string > animations;
	std::set< std::string > events = { "Activate", "AnimEnd" };
	for ( auto const& entry : AnimationGraphDefinition::s_definitions )
	{
		if ( !entry.second )
		{
			continue;
		}
		for ( AnimationParameterDefinition const& parameter : entry.second->m_animationParameterDefs )
		{
			if ( parameter.m_type == AnimationParameterType::Trigger )
			{
				animations.insert( parameter.m_id );
			}
		}
	}
	for ( AbilityDraft const& ability : document.m_abilities )
	{
		if ( !ability.m_animationTrigger.empty() )
		{
			animations.insert( ability.m_animationTrigger );
		}
	}
	if ( !document.m_draft.m_animationTrigger.empty() )
	{
		animations.insert( document.m_draft.m_animationTrigger );
	}
	for ( AnimationSetDefinition const* definition : AnimationSetDefinition::s_definitions )
	{
		if ( !definition )
		{
			continue;
		}
		for ( AnimationSequenceDefinition const& sequence : definition->m_sequenceDefs )
		{
			for ( AnimationNotifyDefinition const& notify : sequence.m_notifyDefs )
			{
				events.insert( notify.m_name );
			}
		}
	}
	m_animations.assign( animations.begin(), animations.end() );
	m_events.assign( events.begin(), events.end() );
	DesignerAbilityActions::GetProjectileChoices( m_projectiles, m_actorCues );
	std::set< std::string > cues( m_actorCues.begin(), m_actorCues.end() );
	GameplayTagManager& tags = GameplayTagManager::Get();
	for ( auto const& entry : GameplayCueManager::Get().m_staticCues )
	{
		std::string name;
		if ( entry.second && entry.first.IsValid() && FindTagName( tags.GetRootNode(), entry.first.m_id, "", name ) && tags.RequestTag( name ) == entry.first && name.compare( 0, 12, "GameplayCue." ) == 0 )
		{
			cues.insert( std::move( name ) );
		}
	}
	m_gameplayCues.assign( cues.begin(), cues.end() );
	m_indicators.clear();
	try
	{
		std::error_code iterationError;
		std::filesystem::directory_iterator iterator( "Data/Textures/VFX", iterationError );
		std::filesystem::directory_iterator end;
		while ( !iterationError && iterator != end )
		{
			std::filesystem::path const path = iterator->path();
			std::string const name = path.filename().u8string();
			std::error_code entryError;
			if ( path.extension() == ".png" && name.find( "Indicator" ) != std::string::npos && iterator->is_regular_file( entryError ) && !entryError )
			{
				m_indicators.push_back( path.generic_u8string() );
			}
			iterator.increment( iterationError );
		}
	}
	catch ( std::exception const& )
	{

	}
	std::sort( m_indicators.begin(), m_indicators.end() );
	m_choicesLoaded = true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerConfiguredAbilityPanel::RequestCreate( AbilityEditorDocument const& document )
{
	LoadChoices( document );
	if ( !document.IsLoaded() || document.HasChanges() )
	{
		return false;
	}
	m_newDisplayName.clear();
	m_abilityTag [ 0 ] = 0;
	m_cooldownTag [ 0 ] = 0;
	m_creationError.clear();
	m_animationTrigger = std::find( m_animations.begin(), m_animations.end(), "HeavyAttackTrigger" ) != m_animations.end() ? "HeavyAttackTrigger" : ( m_animations.empty() ? std::string() : m_animations.front() );
	m_openRequested = true;
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerConfiguredAbilityPanel::DrawCreateDialog( AbilityEditorDocument& document, std::string& error, std::string& status )
{
	if ( m_openRequested )
	{
		ImGui::OpenPopup( "New Ability" );
		m_openRequested = false;
	}
	ImGui::SetNextWindowSize( ImVec2( 520.f, 0.f ), ImGuiCond_Appearing );
	if ( !ImGui::BeginPopupModal( "New Ability", nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
	{
		return false;
	}
	bool created = false;
	if ( TextProperty( "Name", m_newDisplayName ) )
	{
		m_creationError.clear();
	}
	ImGui::SetNextItemWidth( -FLT_MIN );
	if ( ImGui::InputTextWithHint( "##NewAbilityTag", "Ability.MySkill", m_abilityTag, IM_ARRAYSIZE( m_abilityTag ) ) )
	{
		m_creationError.clear();
	}
	ImGui::TextDisabled( "Ability tag" );
	ImGui::SetNextItemWidth( -FLT_MIN );
	if ( ImGui::InputTextWithHint( "##NewCooldownTag", "Cooldown.MySkill", m_cooldownTag, IM_ARRAYSIZE( m_cooldownTag ) ) )
	{
		m_creationError.clear();
	}
	ImGui::TextDisabled( "Independent cooldown tag" );
	DesignerUI::ChoiceProperty( "Animation", m_animationTrigger, m_animations );
	if ( !m_creationError.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Error, m_creationError.c_str() );
	}
	if ( ImGui::Button( "Create draft" ) && document.CreateAsset( m_newDisplayName, m_abilityTag, m_cooldownTag, m_animationTrigger, m_creationError ) )
	{
		error.clear();
		status = "Ability asset draft created. Add behaviors, then Save.";
		created = true;
		ImGui::CloseCurrentPopup();
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Cancel" ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
	return created;
}

//-----------------------------------------------------------------------------------------------
void DesignerConfiguredAbilityPanel::DrawAssetName( AbilityEditorDocument& document )
{
	if ( document.GetSource().m_isAsset )
	{
		std::string name = document.GetSource().m_displayName;
		if ( TextProperty( "Name", name ) )
		{
			document.SetDisplayName( name );
		}
	}
}

namespace
{
	enum class NodeKind { Action, Group, List, Entry };

	struct Node
	{
		NodeKind kind = NodeKind::Action;
		Path path;
		std::string title;
		Element* object = nullptr;
		Field const* list = nullptr;
		Element* wrapper = nullptr;
		std::vector< Field const* > scalars;
		std::vector< Node > children;
		std::string warning;
		bool duplicate = false;
		bool unknown = false;
		std::size_t index = 0;
	};

	Node MakeChild( Node const& parent, NodeKind kind, std::string token, std::string title, Element* object )
	{
		Node child;
		child.kind = kind;
		child.path = parent.path;
		child.path.push_back( std::move( token ) );
		child.title = std::move( title );
		child.object = object;
		return child;
	}

	Node& FieldParent( Node& object, Field const& field )
	{
		if ( field.m_group.empty() )
		{
			return object;
		}
		for ( Node& child : object.children )
		{
			if ( child.kind == NodeKind::Group && child.title == field.m_group )
			{
				return child;
			}
		}
		object.children.push_back( MakeChild( object, NodeKind::Group, "g:" + field.m_group, field.m_group, object.object ) );
		object.children.back().list = object.list;
		object.children.back().wrapper = object.wrapper;
		return object.children.back();
	}

	Field const* EntryLabelField( Field const& field )
	{
		Field const* label = FindChild( field, field.m_entryLabelFieldId );
		if ( label )
		{
			return label;
		}
		for ( Field const& child : field.m_children )
		{
			if ( child.m_type == AbilityBehaviorFieldType::Text )
			{
				return &child;
			}
		}
		return nullptr;
	}

	std::string EntryTitle( Field const& field, Element const& entry, AbilityBehaviorEntrySchema const* type, std::size_t index )
	{
		if ( type )
		{
			return type->m_displayName;
		}
		if ( Field const* label = EntryLabelField( field ) )
		{
			auto name = TextValue( entry, *label );
			if ( !name.empty() )
			{
				return name;
			}
		}
		return std::string( entry.Name() ) + " " + std::to_string( index + 1 );
	}

	void BuildFields( Node& object, Fields const& fields )
	{
		for ( Field const& field : fields )
		{
			Node& parent = FieldParent( object, field );
			if ( !IsList( field ) )
			{
				parent.scalars.push_back( &field );
				continue;
			}
			Node list = MakeChild( parent, NodeKind::List, "f:" + field.m_id, field.m_label, object.object );
			list.list = &field;
			if ( FindTarget( *object.object->GetDocument(), *object.object, field, false, list.wrapper, list.warning ) && list.wrapper )
			{
				bool const typed = field.m_type == AbilityBehaviorFieldType::BehaviorList;
				char const* filter = typed ? nullptr : field.m_entryElement.c_str();
				Field const* key = FindChild( field, field.m_uniqueEntryFieldId );
				std::set< std::string > seen;
				for ( Element* xml = list.wrapper->FirstChildElement( filter ); xml; xml = xml->NextSiblingElement( filter ) )
				{
					std::size_t const index = list.children.size();
					auto const* type = typed ? AbilityBehaviorSchema::FindEntrySchema( field, xml->Name() ) : nullptr;
					Node row = MakeChild( list, NodeKind::Entry, "i:" + std::to_string( index ), EntryTitle( field, *xml, type, index ), xml );
					row.list = &field;
					row.wrapper = list.wrapper;
					row.index = index;
					row.unknown = typed && !type;
					if ( key )
					{
						std::string const value = TextValue( *xml, *key );
						row.duplicate = !value.empty() && !seen.insert( value ).second;
					}
					if ( !row.unknown )
					{
						BuildFields( row, type ? type->m_fields : field.m_children );
					}
					list.children.push_back( std::move( row ) );
				}
			}
			parent.children.push_back( std::move( list ) );
		}
	}

	Node BuildAction( AbilityActionDraft const& action, Document& xml )
	{
		auto const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
		Node root;
		root.title = descriptor ? descriptor->GetDisplayName() : action.m_type;
		if ( xml.Parse( action.m_xml.c_str(), action.m_xml.size() ) != tinyxml2::XML_SUCCESS || !xml.RootElement() || xml.RootElement()->NextSiblingElement() || action.m_type != xml.RootElement()->Name() )
		{
			root.warning = "Stored behavior XML cannot be read.";
			return root;
		}
		root.object = xml.RootElement();
		if ( descriptor )
		{
			BuildFields( root, descriptor->GetFields() );
		}
		else
		{
			root.unknown = true;
			root.warning = "Unregistered behavior type.";
		}
		return root;
	}

	Node const* DirectChild( Node const& parent, std::string const& token )
	{
		for ( Node const& child : parent.children )
		{
			if ( child.path.back() == token )
			{
				return &child;
			}
		}
		return nullptr;
	}

	std::string ListContents( Node const& list )
	{
		std::string result;
		for ( Node const& row : list.children )
		{
			std::string const xml = Serialize( *row.object );
			result += std::to_string( xml.size() ) + ":" + xml + ";";
		}
		return result;
	}

	template< typename GetIdentity >
	Node const* UniqueEntry( Node const& list, std::string const& identity, GetIdentity getIdentity )
	{
		Node const* match = nullptr;
		for ( Node const& row : list.children )
		{
			if ( getIdentity( row ) == identity )
			{
				if ( match )
				{
					return nullptr;
				}
				match = &row;
			}
		}
		return match;
	}

	Node const* EntryCounterpart( Node const& list, Node const& other, Node const& row )
	{
		std::string const type = row.object->Name();
		if ( Field const* key = FindChild( *list.list, list.list->m_uniqueEntryFieldId ) )
		{
			auto getKey = [ key ] ( Node const& entry ) { return TextValue( *entry.object, *key ); };
			std::string const value = getKey( row );
			if ( value.empty() || UniqueEntry( list, value, getKey ) != &row )
			{
				return nullptr;
			}
			Node const* match = UniqueEntry( other, value, getKey );
			return match && type == match->object->Name() ? match : nullptr;
		}
		if ( list.list->m_type == AbilityBehaviorFieldType::BehaviorList && !row.unknown )
		{
			auto getType = [] ( Node const& entry ) { return entry.object->Name(); };
			if ( UniqueEntry( list, type, getType ) == &row )
			{
				return UniqueEntry( other, type, getType );
			}
		}
		if ( list.list->m_type == AbilityBehaviorFieldType::Collection && list.children.size() == 1 && other.children.size() == 1 )
		{
			return &other.children.front();
		}
		return ListContents( list ) == ListContents( other ) ? DirectChild( other, row.path.back() ) : nullptr;
	}

	bool SameListStructure( Node const& list, Node const& other )
	{
		if ( ( list.wrapper != nullptr ) != ( other.wrapper != nullptr ) || list.children.size() != other.children.size() )
		{
			return false;
		}
		for ( std::size_t index = 0; index < list.children.size(); ++index )
		{
			Node const& row = list.children [ index ];
			Node const& otherRow = other.children [ index ];
			Node const* match = EntryCounterpart( list, other, row );
			if ( match != &otherRow && ( match || Serialize( *row.object ) != Serialize( *otherRow.object ) ) )
			{
				return false;
			}
		}
		return true;
	}

	Node const* Counterpart( Node const& currentRoot, Node const* otherRoot, Path const& path )
	{
		Node const* current = &currentRoot;
		Node const* other = otherRoot;
		for ( std::string const& token : path )
		{
			if ( !other )
			{
				return nullptr;
			}
			Node const* next = DirectChild( *current, token );
			if ( !next )
			{
				return nullptr;
			}
			if ( next->kind == NodeKind::Entry )
			{
				other = EntryCounterpart( *current, *other, *next );
			}
			else
			{
				other = DirectChild( *other, token );
			}
			current = next;
		}
		return other;
	}

	struct ScalarValue
	{
		bool present = false;
		bool readable = true;
		std::string text;

		bool operator==( ScalarValue const& other ) const
		{
			return present == other.present && readable == other.readable && text == other.text;
		}
		bool operator!=( ScalarValue const& other ) const
		{
			return !( *this == other );
		}
		std::string Label() const
		{
			return !readable ? "Ambiguous XML" : ( !present ? "Absent" : ( text.empty() ? "(empty)" : text ) );
		}
	};

	ScalarValue ReadScalar( Node const* owner, Field const& field )
	{
		ScalarValue value;
		Element const* target = owner ? owner->object : nullptr;
		for ( std::string const& name : field.m_xmlElementPath )
		{
			Element const* child = target ? target->FirstChildElement( name.c_str() ) : nullptr;
			if ( child && child->NextSiblingElement( name.c_str() ) )
			{
				value.readable = false;
				return value;
			}
			target = child;
		}
		char const* attribute = target ? target->Attribute( field.m_xmlAttribute.c_str() ) : nullptr;
		value.present = attribute != nullptr;
		value.text = attribute ? attribute : "";
		return value;
	}

	void PruneAbsentContainers( Element& object, Element const* saved, Path const& path )
	{
		std::vector< std::pair< Element*, Element const* > > chain;
		Element* current = &object;
		for ( std::string const& name : path )
		{
			Element* child = current->FirstChildElement( name.c_str() );
			Element const* original = saved ? saved->FirstChildElement( name.c_str() ) : nullptr;
			if ( !child || child->NextSiblingElement( name.c_str() ) || ( original && original->NextSiblingElement( name.c_str() ) ) )
			{
				return;
			}
			chain.emplace_back( child, original );
			current = child;
			saved = original;
		}
		for ( auto entry = chain.rbegin(); entry != chain.rend(); ++entry )
		{
			Element* target = entry->first;
			if ( entry->second || target->FirstAttribute() || target->FirstChild() )
			{
				break;
			}
			target->Parent()->DeleteChild( target );
		}
	}

	bool RestoreScalar( Node const& owner, Node const& saved, Field const& field, std::string& error )
	{
		ScalarValue const value = ReadScalar( &saved, field );
		if ( !value.readable )
		{
			error = "Saved field has an ambiguous XML path.";
			return false;
		}
		Element* target = nullptr;
		if ( !FindTarget( *owner.object->GetDocument(), *owner.object, field, value.present, target, error ) )
		{
			return false;
		}
		if ( target )
		{
			if ( value.present )
			{
				target->SetAttribute( field.m_xmlAttribute.c_str(), value.text.c_str() );
			}
			else
			{
				target->DeleteAttribute( field.m_xmlAttribute.c_str() );
				PruneAbsentContainers( *owner.object, saved.object, field.m_xmlElementPath );
			}
		}
		return true;
	}

	bool IsEntryElement( tinyxml2::XMLNode const& node, char const* filter )
	{
		Element const* element = node.ToElement();
		return element && ( !filter || std::string( element->Name() ) == filter );
	}

	std::vector< tinyxml2::XMLNode* > NonEntryChildren( Element* wrapper, char const* filter )
	{
		std::vector< tinyxml2::XMLNode* > siblings;
		for ( auto* child = wrapper ? wrapper->FirstChild() : nullptr; child; child = child->NextSibling() )
		{
			if ( !IsEntryElement( *child, filter ) )
			{
				siblings.push_back( child );
			}
		}
		return siblings;
	}

	bool RestoreList( Node const& list, Node const* saved, std::string& error )
	{
		if ( saved && !saved->warning.empty() )
		{
			error = "Saved collection has an ambiguous XML path.";
			return false;
		}
		Element* wrapper = nullptr;
		if ( !FindTarget( *list.object->GetDocument(), *list.object, *list.list, saved && saved->wrapper, wrapper, error ) )
		{
			return false;
		}
		if ( !wrapper )
		{
			return true;
		}
		char const* filter = list.list->m_type == AbilityBehaviorFieldType::BehaviorList ? nullptr : list.list->m_entryElement.c_str();
		Element const* savedWrapper = saved ? saved->wrapper : nullptr;
		auto const draftSiblings = NonEntryChildren( wrapper, filter );
		auto const savedSiblings = NonEntryChildren( saved ? saved->wrapper : nullptr, filter );
		bool const sameSiblings = std::equal( draftSiblings.begin(), draftSiblings.end(), savedSiblings.begin(), savedSiblings.end(), [] ( auto const* draft, auto const* original )
											  {
												  return Serialize( *draft ) == Serialize( *original );
											  } );
		auto const insertEntry = [ wrapper ] ( tinyxml2::XMLNode* anchor, tinyxml2::XMLNode const& entry )
			{
				auto* copy = entry.DeepClone( wrapper->GetDocument() );
				return anchor ? wrapper->InsertAfterChild( anchor, copy ) : wrapper->InsertFirstChild( copy );
			};
		if ( sameSiblings )
		{
			for ( Node const& row : list.children )
			{
				wrapper->DeleteChild( row.object );
			}
			auto sibling = draftSiblings.begin();
			tinyxml2::XMLNode* anchor = nullptr;
			for ( auto const* child = savedWrapper ? savedWrapper->FirstChild() : nullptr; child; child = child->NextSibling() )
			{
				anchor = IsEntryElement( *child, filter ) ? insertEntry( anchor, *child ) : *sibling++;
			}
		}
		else
		{
			tinyxml2::XMLNode* anchor = wrapper->LastChild();
			std::size_t const savedCount = saved ? saved->children.size() : 0;
			std::size_t const sharedCount = std::min( list.children.size(), savedCount );
			for ( std::size_t index = 0; index < sharedCount; ++index )
			{
				Element* previous = list.children [ index ].object;
				anchor = insertEntry( previous, *saved->children [ index ].object );
				wrapper->DeleteChild( previous );
			}
			for ( std::size_t index = sharedCount; index < savedCount; ++index )
			{
				anchor = insertEntry( anchor, *saved->children [ index ].object );
			}
			for ( std::size_t index = sharedCount; index < list.children.size(); ++index )
			{
				wrapper->DeleteChild( list.children [ index ].object );
			}
		}
		PruneAbsentContainers( *list.object, saved ? saved->object : nullptr, list.list->m_xmlElementPath );
		return true;
	}

	Node const& Resolve( Node const& root, Path const& path )
	{
		Node const* current = &root;
		for ( std::string const& token : path )
		{
			Node const* next = nullptr;
			for ( Node const& child : current->children )
			{
				if ( child.path.back() == token )
				{
					next = &child;
					break;
				}
			}
			if ( !next )
			{
				break;
			}
			current = next;
		}
		return *current;
	}

	std::string Caption( Node const& node )
	{
		if ( node.kind == NodeKind::List )
		{
			return node.title + " (" + std::to_string( node.children.size() ) + ")";
		}
		if ( node.duplicate )
		{
			return node.title + " (duplicate)";
		}
		return node.title;
	}

	struct Cursor
	{
		int& action;
		Path& path;
		std::string& error;
		std::string& buffer;
		bool& reveal;
		Node const* root = nullptr;
		Node const* savedRoot = nullptr;
		std::string* focusField = nullptr;
		bool* detailsFocus = nullptr;
		std::map< std::string, std::string >* scalarBuffers = nullptr;
		std::map< std::string, std::string >* scalarAccepted = nullptr;
		std::map< std::string, std::string >* scalarErrors = nullptr;
		std::string cachePrefix;

		bool HasInvalid() const
		{
			return scalarErrors && !scalarErrors->empty();
		}

		std::string FieldKey( Node const& owner, Field const& field ) const
		{
			std::string key = cachePrefix;
			for ( std::string const& token : owner.path )
			{
				key += "/" + token;
			}
			return key + "/" + field.m_id;
		}

		void Select( int index, Path const& next, bool scroll = true )
		{
			action = index;
			path = next;
			error.clear();
			buffer.clear();
			reveal = scroll;
			if ( detailsFocus )
			{
				*detailsFocus = true;
			}
			if ( focusField )
			{
				focusField->clear();
			}
		}
	};

	bool FocusRejectedField( Node const& node, int index, Cursor& cursor )
	{
		for ( Field const* field : node.scalars )
		{
			if ( cursor.scalarErrors->count( cursor.FieldKey( node, *field ) ) )
			{
				cursor.Select( index, node.path );
				*cursor.focusField = field->m_id;
				return true;
			}
		}
		for ( Node const& child : node.children )
		{
			if ( FocusRejectedField( child, index, cursor ) )
			{
				return true;
			}
		}
		return false;
	}

	void ClearCache( std::map< std::string, std::string >& cache, std::string const& prefix )
	{
		for ( auto entry = cache.begin(); entry != cache.end(); )
		{
			if ( entry->first.compare( 0, prefix.size(), prefix ) == 0 )
			{
				entry = cache.erase( entry );
			}
			else
			{
				++entry;
			}
		}
	}

	void ClearCachedBranch( Cursor& cursor, Path const& path )
	{
		std::string prefix = cursor.cachePrefix;
		for ( std::string const& token : path )
		{
			prefix += "/" + token;
		}
		prefix += "/";
		ClearCache( *cursor.scalarBuffers, prefix );
		ClearCache( *cursor.scalarAccepted, prefix );
		ClearCache( *cursor.scalarErrors, prefix );
	}

	struct SelectedRowStyle
	{
		explicit SelectedRowStyle( bool selected ) : active( selected )
		{
			if ( active )
			{
				ImVec4 accent = ImGui::GetStyleColorVec4( ImGuiCol_TabSelectedOverline );
				ImGui::PushStyleColor( ImGuiCol_Text, accent );
				accent.w *= 0.18f;
				ImGui::PushStyleColor( ImGuiCol_Header, accent );
			}
		}
		~SelectedRowStyle()
		{
			if ( active )
			{
				ImGui::PopStyleColor( 2 );
			}
		}
		bool active;
	};

	//-----------------------------------------------------------------------------------------------
	bool HasStructureContent( Node const& node, Cursor const& cursor )
	{
		if ( !node.warning.empty() || node.unknown || node.duplicate || node.kind == NodeKind::Action || node.kind == NodeKind::Entry )
		{
			return true;
		}
		if ( node.kind == NodeKind::List )
		{
			if ( !node.children.empty() || node.list->m_required || node.list->m_minEntries > 0 )
			{
				return true;
			}
			if ( node.wrapper && !node.list->m_xmlElementPath.empty() )
			{
				if ( node.wrapper->FirstAttribute() )
				{
					return true;
				}
				for ( auto const* child = node.wrapper->FirstChild(); child; child = child->NextSibling() )
				{
					if ( !child->ToComment() && ( !child->ToText() || std::string( child->Value() ).find_first_not_of( " \t\r\n\v\f" ) != std::string::npos ) )
					{
						return true;
					}
				}
			}
		}
		for ( Field const* field : node.scalars )
		{
			ScalarValue const value = ReadScalar( &node, *field );
			if ( field->m_required || value.present || !value.readable || ( cursor.scalarErrors && cursor.scalarErrors->count( cursor.FieldKey( node, *field ) ) ) )
			{
				return true;
			}
		}
		for ( Node const& child : node.children )
		{
			if ( HasStructureContent( child, cursor ) )
			{
				return true;
			}
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	void DrawTree( Node const& node, int index, Cursor& cursor )
	{
		bool const inBranch = cursor.action == index && cursor.path.size() >= node.path.size() && std::equal( node.path.begin(), node.path.end(), cursor.path.begin() );
		bool const selected = inBranch && node.path.size() == cursor.path.size();
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DrawLinesToNodes;
		if ( node.kind == NodeKind::Action || node.kind == NodeKind::Group || ( node.kind == NodeKind::List && ( node.list->m_type == AbilityBehaviorFieldType::BehaviorList || !node.list->m_uniqueEntryFieldId.empty() ) ) )
		{
			flags |= ImGuiTreeNodeFlags_DefaultOpen;
		}
		if ( node.children.empty() )
		{
			flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		}
		else if ( cursor.reveal && inBranch && !selected )
		{
			ImGui::SetNextItemOpen( true, ImGuiCond_Always );
		}
		if ( selected )
		{
			flags |= ImGuiTreeNodeFlags_Selected;
		}
		std::string const title = Caption( node );
		bool opened = false;
		{
			SelectedRowStyle style( selected );
			opened = ImGui::TreeNodeEx( node.path.empty() ? "action" : node.path.back().c_str(), flags, "%s", title.c_str() );
		}
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( "%s", title.c_str() );
		}
		if ( cursor.reveal && selected )
		{
			ImGui::SetScrollHereY();
			cursor.reveal = false;
		}
		if ( ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen() )
		{
			cursor.Select( index, node.path, false );
		}
		if ( opened && !node.children.empty() )
		{
			std::vector< Node const* > optional;
			bool                      revealOptional = false;
			for ( Node const& child : node.children )
			{
				if ( HasStructureContent( child, cursor ) )
				{
					DrawTree( child, index, cursor );
				}
				else
				{
					optional.push_back( &child );
					revealOptional = revealOptional || ( cursor.action == index && cursor.path.size() >= child.path.size() && std::equal( child.path.begin(), child.path.end(), cursor.path.begin() ) );
				}
			}
			if ( !optional.empty() )
			{
				if ( cursor.reveal && revealOptional )
				{
					ImGui::SetNextItemOpen( true, ImGuiCond_Always );
				}
				ImGuiTreeNodeFlags const optionalFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen;
				if ( ImGui::TreeNodeEx( "optional", optionalFlags, "Optional (%zu)", optional.size() ) )
				{
					ImGui::Indent();
					for ( Node const* child : optional )
					{
						DrawTree( *child, index, cursor );
					}
					ImGui::Unindent();
				}
			}
			ImGui::TreePop();
		}
	}

	struct IssueMatch
	{
		std::string message;
		Path best;
		std::size_t length = 0;

		void Consider( Node const& node, std::string const& prefix )
		{
			if ( prefix.size() < length || message.compare( 0, prefix.size(), prefix ) != 0 )
			{
				return;
			}
			if ( prefix.size() > length )
			{
				best = node.path;
				length = prefix.size();
			}
			else
			{

				auto const common = std::mismatch( best.begin(), best.end(), node.path.begin(), node.path.end() );
				best.erase( common.first, best.end() );
			}
		}
	};

	std::string XmlFieldPath( std::string path, Field const& field )
	{
		for ( auto const& name : field.m_xmlElementPath )
		{
			path += "." + name;
		}
		return path;
	}

	void LocateIssue( Node const& object, std::string const& schemaPrefix, std::string const& catalogPrefix, std::string const& xmlPrefix, IssueMatch& match )
	{
		for ( Field const* scalar : object.scalars )
		{
			match.Consider( object, schemaPrefix + "." + scalar->m_id + ": " );
			match.Consider( object, catalogPrefix + scalar->m_label + ": " );
			match.Consider( object, XmlFieldPath( xmlPrefix, *scalar ) + "." + scalar->m_xmlAttribute + " " );
		}
		for ( Node const& list : object.children )
		{
			if ( list.kind == NodeKind::Group )
			{
				LocateIssue( list, schemaPrefix, catalogPrefix, xmlPrefix, match );
				continue;
			}
			Field const& field = *list.list;
			std::string const schema = schemaPrefix + "." + field.m_id;
			std::string const catalog = catalogPrefix + field.m_label;
			std::string const xml = XmlFieldPath( xmlPrefix, field );
			match.Consider( list, schema + ": " );
			match.Consider( list, catalog + ": " );
			if ( !field.m_xmlElementPath.empty() )
			{
				match.Consider( list, xml + " " );
			}
			bool const typed = field.m_type == AbilityBehaviorFieldType::BehaviorList;
			bool foundUnknown = false;
			for ( Node const& row : list.children )
			{
				std::string const name = row.object->Name();
				std::string const number = std::to_string( row.index + 1 );
				std::string const bracket = "[" + number + "]";
				if ( row.unknown )
				{
					if ( !foundUnknown )
					{
						match.Consider( row, schema + ": unknown behavior entry type '" + name + "'." );
						foundUnknown = true;
					}
					continue;
				}
				std::string const rowSchema = schema + bracket + ( typed ? "." + name : "" );
				std::string const rowCatalog = catalog + " #" + number + ( typed ? " " + row.title : "" ) + ": ";
				std::string const rowXml = typed ? xml + bracket + "." + name : xml + "." + name + bracket;
				if ( row.duplicate )
				{
					match.Consider( row, rowSchema + "." + field.m_uniqueEntryFieldId + ": " );
				}
				match.Consider( row, rowXml + " " );
				if ( typed )
				{
					match.Consider( row, std::string( list.wrapper->Name() ) + bracket + "." + name + ": " );
				}
				LocateIssue( row, rowSchema, rowCatalog, rowXml, match );
			}
		}
	}
}

void DesignerConfiguredAbilityPanel::Reset()
{
	m_document = nullptr;
	m_documentSelection = -2;
	m_documentType.clear();
	m_skillTag.clear();
	m_actionIndex = -1;
	m_path.clear();
	m_choicesLoaded = false;
	m_formError.clear();
	m_editBuffer.clear();
	m_creationError.clear();
	m_revealSelection = false;
	m_detailsFocusRequested = false;
	m_focusField.clear();
	m_scalarBuffers.clear();
	m_scalarAccepted.clear();
	m_scalarErrors.clear();
}

void DesignerConfiguredAbilityPanel::Synchronize( AbilityEditorDocument const& document )
{
	if ( m_document != &document || m_documentSelection != document.m_selected || m_skillTag != document.m_draft.m_tag || m_documentType != document.m_draft.m_type )
	{
		Reset();
		m_document = &document;
		m_documentSelection = document.m_selected;
		m_documentType = document.m_draft.m_type;
		m_skillTag = document.m_draft.m_tag;
	}
	if ( m_actionIndex >= 0 && static_cast< std::size_t >( m_actionIndex ) >= document.m_draft.m_actions.size() )
	{
		m_actionIndex = -1;
		m_path.clear();
		m_formError.clear();
		m_editBuffer.clear();
	}
	LoadChoices( document );
}

bool DesignerConfiguredAbilityPanel::IsAbilitySettingsSelected() const
{
	return m_actionIndex < 0;
}

bool DesignerConfiguredAbilityPanel::FocusIssue( AbilityEditorDocument const& document, std::string const& message )
{
	auto const& actions = document.m_draft.m_actions;
	std::vector< std::string > projectiles;
	std::vector< std::string > cues;
	DesignerAbilityActions::GetProjectileChoices( projectiles, cues );
	auto const errors = DesignerAbilityActions::Validate( actions, document.m_effectNames, document.m_tagNames, projectiles, cues );
	if ( std::find( errors.begin(), errors.end(), message ) == errors.end() )
	{
		return false;
	}
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		std::string const prefix = "Action #" + std::to_string( index + 1 ) + ": ";
		if ( message.compare( 0, prefix.size(), prefix ) != 0 )
		{
			continue;
		}
		Document xml;
		Node const root = BuildAction( actions [ index ], xml );
		IssueMatch match;
		match.message = message.substr( prefix.size() );
		LocateIssue( root, actions [ index ].m_type, "", actions [ index ].m_type, match );
		Synchronize( document );
		Cursor cursor { m_actionIndex, m_path, m_formError, m_editBuffer, m_revealSelection };
		cursor.focusField = &m_focusField;
		cursor.detailsFocus = &m_detailsFocusRequested;
		cursor.Select( static_cast< int >( index ), match.best );
		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
void DesignerConfiguredAbilityPanel::DrawStructure( AbilityEditorDocument& document )
{
	Synchronize( document );
	Cursor cursor { m_actionIndex, m_path, m_formError, m_editBuffer, m_revealSelection };
	cursor.focusField = &m_focusField;
	cursor.detailsFocus = &m_detailsFocusRequested;
	cursor.scalarErrors = &m_scalarErrors;
	{
		bool const selected = IsAbilitySettingsSelected();
		SelectedRowStyle style( selected );
		if ( ImGui::Selectable( "Ability settings", selected ) )
		{
			cursor.Select( -1, {}, false );
		}
	}
	auto& actions = document.m_draft.m_actions;
	ImGui::PushID( m_skillTag.c_str() );
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		Document xml;
		Node const root = BuildAction( actions [ index ], xml );
		ImGui::PushID( static_cast< int >( index ) );
		cursor.cachePrefix = std::to_string( actions [ index ].m_sourceIndex );
		DrawTree( root, static_cast< int >( index ), cursor );
		ImGui::PopID();
	}
	ImGui::PopID();
}

namespace
{
	bool SetTextValue( Element& object, Field const& field, std::string const& value, std::string& error )
	{
		Element* target = nullptr;
		if ( !FindTarget( *object.GetDocument(), object, field, true, target, error ) )
		{
			return false;
		}
		target->SetAttribute( field.m_xmlAttribute.c_str(), value.c_str() );
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool EditUniqueText( Field const& field, std::string& value, std::set< std::string > const& used, Cursor& cursor, float valueWidth )
	{
		std::string const caption = ( value.empty() ? "Choose..." : value ) + "###Edit";
		if ( ImGui::Button( caption.c_str(), ImVec2( valueWidth, 0.f ) ) )
		{
			cursor.buffer = value;
			ImGui::OpenPopup( "Edit key" );
		}
		bool commit = false;
		if ( ImGui::BeginPopup( "Edit key" ) )
		{
			TextProperty( field.m_label.c_str(), cursor.buffer );
			bool const available = !cursor.buffer.empty() && used.count( cursor.buffer ) == 0;
			ImGui::BeginDisabled( !available );
			if ( ImGui::Button( "Use value" ) )
			{
				value = cursor.buffer;
				commit = true;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			if ( !available && !cursor.buffer.empty() )
			{
				ImGui::TextDisabled( "Already used in this list." );
			}
			ImGui::EndPopup();
		}
		return commit;
	}

	std::string FormatBehaviorValue( AbilityBehaviorValue const& value )
	{
		if ( auto const* text = std::get_if< std::string >( &value ) )
		{
			return *text;
		}
		if ( auto const* boolean = std::get_if< bool >( &value ) )
		{
			return *boolean ? "true" : "false";
		}
		std::ostringstream stream;
		stream.imbue( std::locale::classic() );
		stream.precision( 9 );
		if ( auto const* number = std::get_if< float >( &value ) )
		{
			stream << *number;
		}
		else
		{
			stream << std::get< int >( value );
		}
		return stream.str();
	}

	//-----------------------------------------------------------------------------------------------
	bool SafeScalar( Node const& owner, Field const& field, ChoiceCatalog const& catalog, Cursor& cursor, ScalarValue const& stored )
	{
		std::string const key = cursor.FieldKey( owner, field );
		std::string const accepted = stored.present ? "1:" + stored.text : "0:";
		AbilityBehaviorValue value;
		bool const valid = ReadValue( stored.present ? stored.text.c_str() : nullptr, field, catalog, value );
		auto& buffers = *cursor.scalarBuffers;
		auto& previous = *cursor.scalarAccepted;
		auto& errors = *cursor.scalarErrors;
		if ( !previous.count( key ) || previous.at( key ) != accepted )
		{
			previous [ key ] = accepted;
			buffers [ key ] = valid ? FormatBehaviorValue( value ) : stored.text;
			errors.erase( key );
		}
		if ( cursor.focusField && *cursor.focusField == field.m_id )
		{
			ImGui::SetKeyboardFocusHere();
		}
		bool changed = false;
		if ( valid && field.m_type == AbilityBehaviorFieldType::Bool )
		{
			changed = ImGui::Checkbox( "##Value", &std::get< bool >( value ) );
		}
		else if ( field.m_type == AbilityBehaviorFieldType::Text && HasCatalog( field ) )
		{
			std::string text = buffers [ key ];
			changed = ChoiceControl( text, FieldChoices( field, catalog ), field.m_allowEmpty );
			if ( changed )
			{
				buffers [ key ] = text;
			}
		}
		else
		{
			std::vector< char > buffer( buffers [ key ].begin(), buffers [ key ].end() );
			buffer.resize( std::max< std::size_t >( buffer.size() + 1, 128 ), '\0' );
			ImGui::PushItemFlag( ImGuiItemFlags_LiveEditOnInputText, true );
			changed = ImGui::InputText( "##Value", buffer.data(), buffer.size(), ImGuiInputTextFlags_CallbackResize, ResizeTextBuffer, &buffer );
			ImGui::PopItemFlag();
			if ( changed )
			{
				buffers [ key ] = buffer.data();
			}
		}
		if ( cursor.focusField && *cursor.focusField == field.m_id )
		{
			ImGui::SetScrollHereY();
			cursor.focusField->clear();
		}
		bool committed = false;
		if ( changed )
		{
			if ( field.m_type != AbilityBehaviorFieldType::Bool || !valid )
			{
				if ( !ReadValue( buffers [ key ].c_str(), field, catalog, value ) )
				{
					errors [ key ] = field.m_type == AbilityBehaviorFieldType::Int ? "Enter a whole number within the int range." : "Enter a valid finite value.";
				}
				else
				{
					errors.erase( key );
				}
			}
			if ( !errors.count( key ) && ( field.m_type == AbilityBehaviorFieldType::Float || field.m_type == AbilityBehaviorFieldType::Int ) )
			{
				double const number = field.m_type == AbilityBehaviorFieldType::Float ? static_cast< double >( std::get< float >( value ) ) : static_cast< double >( std::get< int >( value ) );
				if ( ( field.m_minValue && number < *field.m_minValue ) || ( field.m_maxValue && number > *field.m_maxValue ) )
				{
					errors [ key ] = "Value is outside the registered range.";
				}
			}
			Element* target = nullptr;
			if ( !errors.count( key ) && FindTarget( *owner.object->GetDocument(), *owner.object, field, true, target, cursor.error ) )
			{
				WriteValue( *target, field.m_xmlAttribute, value );
				previous [ key ] = "1:" + ReadScalar( &owner, field ).text;
				committed = true;
			}
		}
		return committed;
	}

	//-----------------------------------------------------------------------------------------------
	bool EditChoiceScalar( Node const& owner, Field const& field, ChoiceCatalog const& catalog, Cursor& cursor, bool unique, float valueWidth )
	{
		std::string value = TextValue( *owner.object, field );
		bool changed = false;
		if ( unique )
		{
			auto const used = UsedKeys( owner.wrapper, *owner.list, field, owner.object );
			if ( HasCatalog( field ) )
			{
				auto const choices = AvailableKeys( field, catalog, used );
				changed = ChoiceControl( value, choices, false );
			}
			else
			{
				changed = EditUniqueText( field, value, used, cursor, valueWidth );
			}
		}
		else
		{
			changed = ChoiceControl( value, FieldChoices( field, catalog ), field.m_allowEmpty );
		}
		return changed && SetTextValue( *owner.object, field, value, cursor.error );
	}

	//-----------------------------------------------------------------------------------------------
	bool IsUniqueEntryField( Node const& owner, Field const& field )
	{
		return owner.list && owner.list->m_uniqueEntryFieldId == field.m_id;
	}

	//-----------------------------------------------------------------------------------------------
	std::string ScalarPropertyLabel( Node const& owner, Field const& field )
	{
		if ( !field.m_unit.empty() && !IsUniqueEntryField( owner, field ) )
		{
			return field.m_label + " (" + field.m_unit + ")";
		}
		return field.m_label;
	}

	//-----------------------------------------------------------------------------------------------
	bool EditScalar( Node const& owner, Field const& field, ChoiceCatalog const& catalog, Cursor& cursor, bool inlineChoice, float widestLabelTextWidth = 0.f )
	{
		bool const unique = IsUniqueEntryField( owner, field );
		bool const usesSafeScalar = !unique && !inlineChoice;
		if ( !inlineChoice )
		{
			std::string const label = ScalarPropertyLabel( owner, field );
			if ( !BeginProperty( label.c_str(), widestLabelTextWidth ) )
			{
				return false;
			}
		}

		ScalarValue const stored = ReadScalar( &owner, field );
		bool const showValueControl = !usesSafeScalar || stored.readable;
		bool changed = false;
		if ( showValueControl )
		{
			float const valueWidth = ValueWidthWithReset();
			ImGui::SetNextItemWidth( valueWidth );
			if ( usesSafeScalar )
			{
				changed = SafeScalar( owner, field, catalog, cursor, stored );
			}
			else
			{
				changed = EditChoiceScalar( owner, field, catalog, cursor, unique, valueWidth );
			}
			ImGui::SameLine();
		}

		Node const* saved = cursor.root ? Counterpart( *cursor.root, cursor.savedRoot, owner.path ) : nullptr;
		ScalarValue const current = ReadScalar( &owner, field );
		ScalarValue const original = ReadScalar( saved, field );
		bool modified = saved && current != original;
		std::string const key = cursor.FieldKey( owner, field );
		bool const rejected = cursor.scalarErrors && cursor.scalarErrors->count( key );
		ImGui::BeginDisabled( !saved || !original.readable || ( !modified && !rejected ) );
		bool const reset = ImGui::SmallButton( "Reset" );
		ImGui::EndDisabled();
		if ( !saved && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
		{
			ImGui::SetTooltip( "%s", cursor.savedRoot ? "Entry identity changed. Reset its collection to Saved." : "This behavior has no Saved version." );
		}
		if ( reset && saved && RestoreScalar( owner, *saved, field, cursor.error ) )
		{
			cursor.scalarBuffers->erase( key );
			cursor.scalarAccepted->erase( key );
			cursor.scalarErrors->erase( key );
			modified = false;
			changed = true;
		}

		if ( usesSafeScalar )
		{
			if ( !stored.readable )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, "Repeated XML path. Repair the stored XML before editing this field." );
			}
			else if ( cursor.scalarErrors->count( key ) )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, cursor.scalarErrors->at( key ).c_str() );
			}
		}
		if ( modified )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Modified from Saved" );
			ImGui::SetItemTooltip( "Saved: %s", original.Label().c_str() );
		}
		if ( !inlineChoice )
		{
			EndProperty();
		}
		if ( cursor.focusField && *cursor.focusField == field.m_id )
		{
			ImGui::SetScrollHereY();
			cursor.focusField->clear();
		}
		return changed;
	}

	enum class RowCommand { None, Remove, Earlier, Later, Repair };

	struct RowEdit
	{
		RowCommand command = RowCommand::None;
		AbilityBehaviorEntrySchema const* replacement = nullptr;
	};

	RowEdit Options( Node const& row, std::size_t index, std::size_t count, std::size_t minimum, AbilityBehaviorDescriptor const* descriptor = nullptr )
	{
		if ( ImGui::SmallButton( "...###options" ) )
		{
			ImGui::OpenPopup( "Row options" );
		}
		ImGui::SetItemTooltip( "Options" );
		RowEdit result;
		if ( ImGui::BeginPopup( "Row options" ) )
		{
			if ( ImGui::MenuItem( "Move earlier", nullptr, false, index > 0 ) )
			{
				result.command = RowCommand::Earlier;
			}
			if ( ImGui::MenuItem( "Move later", nullptr, false, index + 1 < count ) )
			{
				result.command = RowCommand::Later;
			}
			if ( ImGui::MenuItem( "Remove", nullptr, false, count > minimum ) )
			{
				result.command = RowCommand::Remove;
			}
			std::string validation;
			bool const canRepair = descriptor && ( !row.object || !descriptor->ValidateXml( *row.object, validation ) );
			if ( canRepair && ImGui::MenuItem( "Repair stored XML..." ) )
			{
				result.command = RowCommand::Repair;
			}
			if ( row.unknown && row.list && ImGui::BeginMenu( "Replace with", !row.list->m_entryTypes.empty() ) )
			{
				for ( auto const& type : row.list->m_entryTypes )
				{
					ImGui::PushID( type.m_typeName.c_str() );
					if ( ImGui::MenuItem( type.m_displayName.c_str() ) )
					{
						result.replacement = &type;
					}
					ImGui::PopID();
				}
				ImGui::EndMenu();
			}
			ImGui::EndPopup();
		}
		return result;
	}

	bool ApplyEntryCommand( Node const& list, std::size_t index, RowEdit const& edit, ChoiceCatalog const& catalog, Cursor& cursor )
	{
		Node const& row = list.children [ index ];
		if ( edit.replacement )
		{
			cursor.error.clear();
			if ( !AppendEntry( *list.object->GetDocument(), *list.object, *list.list, edit.replacement, nullptr, catalog, cursor.error, row.object ) )
			{
				return false;
			}
			cursor.Select( cursor.action, row.path );
			return true;
		}
		RowCommand const command = edit.command;
		if ( command == RowCommand::None )
		{
			return false;
		}
		if ( command == RowCommand::Remove )
		{
			list.wrapper->DeleteChild( row.object );
			cursor.Select( cursor.action, list.path );
			return true;
		}
		std::size_t const destination = command == RowCommand::Earlier ? index - 1 : index + 1;
		Element* neighbor = list.children [ destination ].object;
		if ( command == RowCommand::Earlier )
		{
			if ( auto* before = neighbor->PreviousSibling() )
			{
				list.wrapper->InsertAfterChild( before, row.object );
			}
			else
			{
				list.wrapper->InsertFirstChild( row.object );
			}
		}
		else
		{
			list.wrapper->InsertAfterChild( neighbor, row.object );
		}
		if ( cursor.path == row.path )
		{
			cursor.Select( cursor.action, list.children [ destination ].path );
		}
		return true;
	}

	bool IsChoiceList( Field const& field )
	{
		if ( field.m_type != AbilityBehaviorFieldType::Collection || field.m_children.size() != 1 )
		{
			return false;
		}
		Field const& child = field.m_children.front();
		return child.m_group.empty() && child.m_type == AbilityBehaviorFieldType::Text && HasCatalog( child );
	}

	bool DrawAddEntry( Node const& list, ChoiceCatalog const& catalog, Cursor& cursor )
	{
		Field const& field = *list.list;
		Field const* key = FindChild( field, field.m_uniqueEntryFieldId );
		bool const typed = field.m_type == AbilityBehaviorFieldType::BehaviorList;
		bool const full = field.m_maxEntries && list.children.size() >= *field.m_maxEntries;
		std::set< std::string > used;
		std::vector< std::string > available;
		if ( key )
		{
			used = UsedKeys( list.wrapper, field, *key );
			available = AvailableKeys( *key, catalog, used );
		}
		bool const noKeys = key && HasCatalog( *key ) && available.empty();
		bool const disabled = full || noKeys || !list.warning.empty() || ( typed && field.m_entryTypes.empty() );
		ImGui::BeginDisabled( disabled );
		bool const clicked = ImGui::SmallButton( "Add entry" );
		ImGui::EndDisabled();
		if ( disabled && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
		{
			char const* reason = full ? "Maximum entry count reached." : ( noKeys ? "No unused choices remain." : "No entry can be added here." );
			ImGui::SetTooltip( "%s", reason );
		}
		bool add = clicked && !key && !typed;
		std::string chosen;
		AbilityBehaviorEntrySchema const* type = nullptr;
		if ( clicked && ( key || typed ) )
		{
			cursor.buffer.clear();
			ImGui::OpenPopup( "Add list entry" );
		}
		if ( ImGui::BeginPopup( "Add list entry" ) )
		{
			if ( typed )
			{
				for ( auto const& candidate : field.m_entryTypes )
				{
					ImGui::PushID( candidate.m_typeName.c_str() );
					if ( ImGui::MenuItem( candidate.m_displayName.c_str(), nullptr, false, !disabled ) )
					{
						type = &candidate;
						add = true;
					}
					ImGui::PopID();
				}
			}
			else if ( key && HasCatalog( *key ) )
			{
				for ( std::string const& value : available )
				{
					if ( ImGui::MenuItem( value.c_str(), nullptr, false, !disabled ) )
					{
						chosen = value;
						add = true;
					}
				}
			}
			else if ( key )
			{
				TextProperty( key->m_label.c_str(), cursor.buffer );
				bool const taken = used.count( cursor.buffer ) != 0;
				ImGui::BeginDisabled( disabled || cursor.buffer.empty() || taken );
				if ( ImGui::Button( "Add" ) )
				{
					chosen = cursor.buffer;
					add = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndDisabled();
				if ( taken )
				{
					ImGui::TextDisabled( "Already used in this list." );
				}
			}
			ImGui::EndPopup();
		}
		if ( !add || disabled )
		{
			return false;
		}
		cursor.error.clear();
		if ( !AppendEntry( *list.object->GetDocument(), *list.object, field, type, key ? &chosen : nullptr, catalog, cursor.error ) )
		{
			return false;
		}
		if ( !IsChoiceList( field ) )
		{
			Path next = list.path;
			next.push_back( "i:" + std::to_string( list.children.size() ) );
			cursor.Select( cursor.action, next );
		}
		return true;
	}

	bool NodeLink( Node const& node )
	{
		std::string const text = Caption( node );
		std::string const label = text + "###link";
		bool const click = ImGui::Selectable( label.c_str() );
		ImGui::SetItemTooltip( "%s", text.c_str() );
		return click;
	}

	bool BeginOptionRow()
	{
		if ( !ImGui::BeginTable( "Entry", 2, ImGuiTableFlags_SizingStretchProp ) )
		{
			return false;
		}
		ImGui::TableSetupColumn( "Entry", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableSetupColumn( "Options", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize( "..." ).x + ImGui::GetStyle().FramePadding.x * 2.f );
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		return true;
	}

	RowEdit HeadingOptions( Node const& node, std::size_t index, std::size_t count, std::size_t minimum, AbilityBehaviorDescriptor const* descriptor = nullptr )
	{
		RowEdit edit;
		if ( BeginOptionRow() )
		{
			ImGui::AlignTextToFramePadding();
			DesignerUI::WrappedText( DesignerUI::Tone::Text, Caption( node ).c_str() );
			ImGui::TableSetColumnIndex( 1 );
			edit = Options( node, index, count, minimum, descriptor );
			ImGui::EndTable();
		}
		return edit;
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawListInspector( Node const& list, ChoiceCatalog const& catalog, Cursor& cursor )
	{
		bool changed = false;
		for ( std::size_t index = 0; index < list.children.size(); ++index )
		{
			Node const& row = list.children [ index ];
			ImGui::PushID( row.path.back().c_str() );
			RowEdit edit;
			if ( BeginOptionRow() )
			{
				if ( IsChoiceList( *list.list ) )
				{
					changed = EditScalar( row, *row.scalars.front(), catalog, cursor, true ) || changed;
					if ( row.duplicate )
					{
						DesignerUI::Text( DesignerUI::Tone::Warning, "Duplicate value" );
					}
				}
				else if ( NodeLink( row ) )
				{
					cursor.Select( cursor.action, row.path );
				}
				ImGui::TableSetColumnIndex( 1 );
				ImGui::BeginDisabled( cursor.HasInvalid() );
				edit = Options( row, index, list.children.size(), list.list->m_minEntries );
				ImGui::EndDisabled();
				ImGui::EndTable();
			}
			ImGui::PopID();
			if ( ApplyEntryCommand( list, index, edit, catalog, cursor ) )
			{
				return true;
			}
		}
		ImGui::BeginDisabled( cursor.HasInvalid() );
		bool const added = DrawAddEntry( list, catalog, cursor );
		ImGui::EndDisabled();
		return added || changed;
	}

	bool IsRootListGroup( Node const& node )
	{
		if ( node.kind != NodeKind::Group || node.path.size() != 1 || !node.scalars.empty() || node.children.empty() )
		{
			return false;
		}
		for ( Node const& child : node.children )
		{
			if ( child.kind != NodeKind::List )
			{
				return false;
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool DrawObjectInspector( Node const& node, ChoiceCatalog const& catalog, Cursor& cursor )
	{
		float widestLabelTextWidth = 0.f;
		for ( Field const* field : node.scalars )
		{
			std::string const label = ScalarPropertyLabel( node, *field );
			widestLabelTextWidth = std::max( widestLabelTextWidth, ImGui::CalcTextSize( label.c_str() ).x );
		}

		bool changed = false;
		for ( Field const* field : node.scalars )
		{
			ImGui::PushID( field->m_id.c_str() );
			changed = EditScalar( node, *field, catalog, cursor, false, widestLabelTextWidth ) || changed;
			ImGui::PopID();
		}
		bool const showLists = IsRootListGroup( node );
		for ( Node const& child : node.children )
		{
			ImGui::PushID( child.path.back().c_str() );
			bool childChanged = false;
			if ( IsRootListGroup( child ) )
			{
				if ( ImGui::CollapsingHeader( child.title.c_str() ) )
				{
					childChanged = DrawObjectInspector( child, catalog, cursor );
				}
			}
			else
			{
				if ( NodeLink( child ) )
				{
					cursor.Select( cursor.action, child.path );
				}
				if ( child.kind == NodeKind::List && ( showLists || IsChoiceList( *child.list ) ) )
				{
					childChanged = DrawListInspector( child, catalog, cursor );
				}
			}
			ImGui::PopID();
			if ( childChanged )
			{
				return true;
			}
		}
		return changed;
	}

	void DrawBreadcrumb( Node const& root, Node const& selected )
	{
		if ( selected.path.empty() )
		{
			return;
		}
		std::string trail = root.title;
		Path prefix;
		for ( std::size_t i = 0; i + 1 < selected.path.size(); ++i )
		{
			prefix.push_back( selected.path [ i ] );
			trail += " / " + Resolve( root, prefix ).title;
		}
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, trail.c_str() );
	}

	bool RepairPopup( AbilityActionDraft& action, Cursor& cursor )
	{
		bool replaced = false;
		if ( ImGui::BeginPopup( "Repair stored XML" ) )
		{
			std::vector< char > buffer( cursor.buffer.begin(), cursor.buffer.end() );
			buffer.resize( std::max< std::size_t >( buffer.size() + 1, 256 ), '\0' );
			float const width = std::min( ImGui::GetFontSize() * 35.f, ImGui::GetIO().DisplaySize.x * .8f );
			if ( ImGui::InputTextMultiline( "##Source", buffer.data(), buffer.size(), ImVec2( width, ImGui::GetTextLineHeightWithSpacing() * 10.f ), ImGuiInputTextFlags_CallbackResize, ResizeTextBuffer, &buffer ) )
			{
				cursor.buffer = buffer.data();
				cursor.error.clear();
			}
			if ( ImGui::Button( "Use repaired XML" ) )
			{
				Document xml;
				auto const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
				if ( xml.Parse( cursor.buffer.c_str(), cursor.buffer.size() ) != tinyxml2::XML_SUCCESS || !xml.RootElement() || xml.RootElement()->PreviousSibling() || xml.RootElement()->NextSibling() || action.m_type != xml.RootElement()->Name() )
				{
					cursor.error = "Enter one " + action.m_type + " element, with any comments inside it.";
				}
				else if ( descriptor && descriptor->ValidateXml( *xml.RootElement(), cursor.error ) )
				{
					action.m_xml = Serialize( *xml.RootElement() );
					cursor.Select( cursor.action, {} );
					replaced = true;
					ImGui::CloseCurrentPopup();
				}
			}
			if ( !cursor.error.empty() )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Error, cursor.error.c_str() );
			}
			ImGui::EndPopup();
		}
		return replaced;
	}

	struct DetailsFocusConsumption
	{
		explicit DetailsFocusConsumption( bool& pending ) : requested( pending )
		{
		}
		~DetailsFocusConsumption()
		{
			requested = false;
		}
		bool& requested;
	};

	struct InspectorIds
	{
		explicit InspectorIds( std::string const& skill, int action, Path const& path ) : count( path.size() + 2 )
		{
			ImGui::PushID( skill.c_str() );
			ImGui::PushID( action );
			for ( std::string const& token : path )
			{
				ImGui::PushID( token.c_str() );
			}
		}
		~InspectorIds()
		{
			for ( std::size_t i = 0; i < count; ++i )
			{
				ImGui::PopID();
			}
		}
		std::size_t count;
	};
}

//-----------------------------------------------------------------------------------------------
void DesignerConfiguredAbilityPanel::DrawSelection( AbilityEditorDocument& document, bool showAnimation )
{
	Synchronize( document );
	DetailsFocusConsumption consumeFocus( m_detailsFocusRequested );
	Cursor cursor { m_actionIndex, m_path, m_formError, m_editBuffer, m_revealSelection };
	cursor.focusField = &m_focusField;
	cursor.detailsFocus = &m_detailsFocusRequested;
	if ( IsAbilitySettingsSelected() )
	{
		bool const focusAnimation = m_focusField == "animationTrigger";
		if ( showAnimation && BeginProperty( "Animation" ) )
		{
			std::string& trigger = document.m_draft.m_animationTrigger;
			ImGui::SetNextItemWidth( ValueWidthWithReset() );
			if ( focusAnimation )
			{
				ImGui::SetKeyboardFocusHere();
			}
			ChoiceControl( trigger, m_animations, false );
			if ( focusAnimation )
			{
				ImGui::SetScrollHereY();
			}

			AbilityDraft const* saved = document.GetSavedDraft();
			bool const modified = saved && trigger != saved->m_animationTrigger;
			ImGui::SameLine();
			ImGui::BeginDisabled( !modified );
			bool const reset = ImGui::SmallButton( "Reset##Animation" );
			ImGui::EndDisabled();
			if ( reset && saved )
			{
				trigger = saved->m_animationTrigger;
			}
			else if ( modified )
			{
				DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Modified from Saved" );
			}
			EndProperty();
		}
		bool const focusMovement = m_focusField == "allowMovementWhileCasting";
		if ( BeginProperty( "Allow movement" ) )
		{
			bool& allowMovement = document.m_draft.m_allowMovementWhileCasting;
			if ( focusMovement )
			{
				ImGui::SetKeyboardFocusHere();
			}
			ImGui::Checkbox( "##Allow movement", &allowMovement );
			if ( focusMovement )
			{
				ImGui::SetScrollHereY();
			}
			AbilityDraft const* saved = document.GetSavedDraft();
			bool const modified = saved && allowMovement != saved->m_allowMovementWhileCasting;
			ImGui::SameLine();
			ImGui::BeginDisabled( !modified );
			bool const reset = ImGui::SmallButton( "Reset" );
			ImGui::EndDisabled();
			if ( reset && saved )
			{
				allowMovement = saved->m_allowMovementWhileCasting;
			}
			EndProperty();
		}
		if ( focusAnimation || focusMovement )
		{
			m_focusField.clear();
		}
		if ( !m_formError.empty() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Error, m_formError.c_str() );
		}
		return;
	}
	auto& actions = document.m_draft.m_actions;
	std::size_t const index = static_cast< std::size_t >( m_actionIndex );
	auto& action = actions [ index ];
	Document xml;
	Node const root = BuildAction( action, xml );
	Document savedXml;
	Node savedRoot;
	AbilityDraft const* savedDraft = document.GetSavedDraft();
	AbilityActionDraft const* savedAction = nullptr;
	if ( savedDraft && action.m_sourceIndex >= 0 )
	{
		for ( AbilityActionDraft const& candidate : savedDraft->m_actions )
		{
			if ( candidate.m_sourceIndex == action.m_sourceIndex && candidate.m_type == action.m_type )
			{
				if ( savedAction )
				{
					savedAction = nullptr;
					break;
				}
				savedAction = &candidate;
			}
		}
	}
	if ( savedAction )
	{
		savedRoot = BuildAction( *savedAction, savedXml );
	}
	cursor.root = &root;
	cursor.savedRoot = savedAction && savedRoot.object ? &savedRoot : nullptr;
	cursor.focusField = &m_focusField;
	cursor.detailsFocus = &m_detailsFocusRequested;
	cursor.scalarBuffers = &m_scalarBuffers;
	cursor.scalarAccepted = &m_scalarAccepted;
	cursor.scalarErrors = &m_scalarErrors;
	cursor.cachePrefix = std::to_string( action.m_sourceIndex );
	Node const& node = Resolve( root, m_path );
	if ( node.path != m_path )
	{
		cursor.Select( m_actionIndex, node.path );
	}
	InspectorIds ids( m_skillTag, m_actionIndex, node.path );
	ChoiceCatalog catalog { document.m_effectNames, document.m_tagNames, m_events, m_projectiles, m_actorCues, m_gameplayCues, m_indicators };
	DrawBreadcrumb( root, node );
	if ( m_detailsFocusRequested && m_focusField.empty() )
	{
		ImGui::SetScrollHereY( 0.f );
	}
	bool changed = false;
	if ( node.kind == NodeKind::Action )
	{
		auto const* descriptor = AbilityBehaviorRegistry::Find( action.m_type );
		ImGui::BeginDisabled( cursor.HasInvalid() );
		RowCommand const command = HeadingOptions( node, index, actions.size(), 0, descriptor ).command;
		ImGui::EndDisabled();
		if ( command == RowCommand::Remove )
		{
			actions.erase( actions.begin() + index );
			cursor.Select( -1, {} );
			return;
		}
		if ( command == RowCommand::Earlier || command == RowCommand::Later )
		{
			std::size_t const next = command == RowCommand::Earlier ? index - 1 : index + 1;
			std::swap( actions [ index ], actions [ next ] );
			cursor.Select( static_cast< int >( next ), {} );
			return;
		}
		if ( command == RowCommand::Repair )
		{
			m_editBuffer = action.m_xml;
			m_formError.clear();
			ImGui::OpenPopup( "Repair stored XML" );
		}
		if ( RepairPopup( action, cursor ) )
		{
			return;
		}
	}
	else if ( node.kind == NodeKind::Entry )
	{
		Path parent = node.path;
		parent.pop_back();
		Node const& list = Resolve( root, parent );
		ImGui::BeginDisabled( cursor.HasInvalid() );
		RowEdit const edit = HeadingOptions( node, node.index, list.children.size(), list.list->m_minEntries );
		ImGui::EndDisabled();
		if ( ApplyEntryCommand( list, node.index, edit, catalog, cursor ) )
		{
			action.m_xml = Serialize( *root.object );
			return;
		}
	}
	else
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Text, Caption( node ).c_str() );
	}
	Path listPath = node.path;
	Node const* resetList = nullptr;
	while ( !listPath.empty() )
	{
		Node const& candidate = Resolve( root, listPath );
		if ( candidate.kind == NodeKind::List && cursor.savedRoot && Counterpart( root, cursor.savedRoot, candidate.path ) )
		{
			resetList = &candidate;
			break;
		}
		listPath.pop_back();
	}
	if ( resetList && cursor.savedRoot )
	{
		Node const* original = Counterpart( root, cursor.savedRoot, resetList->path );
		bool const different = !original || ( resetList->wrapper != nullptr ) != ( original->wrapper != nullptr ) || ListContents( *resetList ) != ListContents( *original );
		std::string branchPrefix = cursor.cachePrefix;
		for ( std::string const& token : resetList->path )
		{
			branchPrefix += "/" + token;
		}
		branchPrefix += "/";
		bool rejected = false;
		for ( auto const& entry : m_scalarErrors )
		{
			rejected = rejected || entry.first.compare( 0, branchPrefix.size(), branchPrefix ) == 0;
		}
		ImGui::BeginDisabled( !original || !original->warning.empty() || ( !different && !rejected ) );
		std::string const resetLabel = "Reset " + resetList->title + " to Saved";
		bool const reset = ImGui::SmallButton( resetLabel.c_str() );
		ImGui::EndDisabled();
		if ( reset && RestoreList( *resetList, original, m_formError ) )
		{
			action.m_xml = Serialize( *root.object );
			ClearCachedBranch( cursor, resetList->path );
			cursor.Select( m_actionIndex, resetList->path );
			return;
		}
	}
	if ( !node.warning.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Warning, node.warning.c_str() );
	}
	if ( node.unknown )
	{
		if ( node.kind == NodeKind::Entry )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, "Unregistered entry type." );
		}
		std::string const stored = node.object ? Serialize( *node.object ) : action.m_xml;
		ImGui::TextWrapped( "%s", stored.c_str() );
	}
	else if ( node.object )
	{
		if ( node.kind == NodeKind::List )
		{
			changed = DrawListInspector( node, catalog, cursor );
		}
		else
		{
			changed = DrawObjectInspector( node, catalog, cursor );
		}
		if ( changed )
		{
			action.m_xml = Serialize( *root.object );
		}
	}
	if ( !m_formError.empty() && !ImGui::IsPopupOpen( "Repair stored XML" ) )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Error, m_formError.c_str() );
	}
}

namespace
{
	struct CompositionValue
	{
		std::string label;
		std::optional< AbilityBehaviorValue > value;
		std::string issue;
	};

	std::string FormatCompositionValue( AbilityBehaviorValue const& value, std::string const& unit )
	{
		if ( auto const* text = std::get_if< std::string >( &value ) )
		{
			return text->empty() ? "None" : *text;
		}
		if ( auto const* boolean = std::get_if< bool >( &value ) )
		{
			return *boolean ? "On" : "Off";
		}
		std::string text;
		if ( auto const* number = std::get_if< float >( &value ) )
		{
			char buffer [ 32 ];
			auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), *number == 0.f ? 0.f : *number );
			text.assign( buffer, result.ptr );
		}
		else
		{
			text = std::to_string( std::get< int >( value ) );
		}
		return unit.empty() ? text : text + " " + ( unit == "animation s" ? "s" : unit );
	}

	CompositionValue ReadCompositionValue( Node const& node, Field const& field, ChoiceCatalog const& catalog, Cursor const& cursor, bool checkCatalog = true )
	{
		auto const rejected = cursor.scalarErrors->find( cursor.FieldKey( node, field ) );
		if ( rejected != cursor.scalarErrors->end() )
		{
			return { "Invalid edit", {}, rejected->second };
		}
		ScalarValue const stored = ReadScalar( &node, field );
		if ( !stored.readable )
		{
			return { "Ambiguous XML", {}, "This field's XML element path occurs more than once." };
		}
		AbilityBehaviorValue value;
		if ( stored.present )
		{
			if ( !ReadValue( stored.text.c_str(), field, catalog, value ) )
			{
				return { "Invalid: " + stored.Label(), {}, "The stored value does not match the registered field type." };
			}
		}
		else
		{
			if ( field.m_required )
			{
				return { "Needs value", {}, "This field is required." };
			}
			if ( !field.m_defaultValue )
			{
				return { "Unset", {}, {} };
			}
			value = *field.m_defaultValue;
		}
		if ( auto const* text = std::get_if< std::string >( &value ) )
		{
			if ( text->empty() && !field.m_allowEmpty )
			{
				return { "Needs value", {}, "This field does not accept empty text." };
			}
			auto const& choices = checkCatalog ? FieldChoices( field, catalog ) : field.m_choices;
			if ( !text->empty() && !choices.empty() && std::find( choices.begin(), choices.end(), *text ) == choices.end() )
			{
				return { "Unknown: " + *text, {}, "Choose a value from the available options." };
			}
		}
		if ( field.m_minValue || field.m_maxValue )
		{
			bool const floating = field.m_type == AbilityBehaviorFieldType::Float;
			double const number = floating ? static_cast< double >( std::get< float >( value ) ) : static_cast< double >( std::get< int >( value ) );
			double const minimum = field.m_minValue.value_or( number );
			double const maximum = field.m_maxValue.value_or( number );
			if ( number < ( floating ? static_cast< double >( static_cast< float >( minimum ) ) : minimum ) ||
				number > ( floating ? static_cast< double >( static_cast< float >( maximum ) ) : maximum ) )
			{
				return { "Invalid: " + FormatCompositionValue( value, field.m_unit ), {}, "The value is outside the registered range." };
			}
		}
		return { FormatCompositionValue( value, field.m_unit ), std::move( value ), {} };
	}

	struct CompositionRows
	{
		int actionIndex;
		Cursor& cursor;
		ChoiceCatalog const& catalog;

		void Draw( Node const& node, std::string const& label, std::string const& value, Field const* field = nullptr, std::string const& issue = {}, bool group = false ) const
		{
			ImGui::PushID( group || !field ? 0 : 1 );
			if ( field && !group )
			{
				ImGui::PushID( field->m_id.c_str() );
			}
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 1 );
			float const valueWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x );
			ImGui::TableSetColumnIndex( 0 );
			float const labelWidth = std::max( 1.f, ImGui::GetContentRegionAvail().x );
			float const indent = std::min( labelWidth * 0.2f, ImGui::GetFontSize() * 0.6f * static_cast< float >( node.path.size() > 0 ? node.path.size() - 1 : 0 ) );
			float const labelHeight = ImGui::CalcTextSize( label.c_str(), nullptr, false, labelWidth - indent ).y;
			float const valueHeight = ImGui::CalcTextSize( value.c_str(), nullptr, false, valueWidth ).y;
			ImVec2 const labelPos = ImGui::GetCursorScreenPos();
			bool const selected = cursor.action == actionIndex && cursor.path == node.path && ( group || !field || *cursor.focusField == field->m_id );
			{
				SelectedRowStyle style( selected );
				if ( ImGui::Selectable( "##CompositionRow", selected, ImGuiSelectableFlags_SpanAllColumns, ImVec2( 0.f, std::max( labelHeight, valueHeight ) ) ) )
				{
					cursor.Select( actionIndex, node.path );
					if ( field )
					{
						*cursor.focusField = field->m_id;
					}
				}
			}
			if ( !issue.empty() )
			{
				ImGui::SetItemTooltip( "%s", issue.c_str() );
			}
			ImGui::SetCursorScreenPos( ImVec2( labelPos.x + indent, labelPos.y ) );
			DesignerUI::WrappedText( !field || group ? DesignerUI::Tone::Text : DesignerUI::Tone::Muted, label.c_str() );
			ImGui::TableSetColumnIndex( 1 );
			DesignerUI::WrappedText( issue.empty() ? DesignerUI::Tone::Text : DesignerUI::Tone::Warning, value.c_str() );
			if ( field && !group )
			{
				ImGui::PopID();
			}
			ImGui::PopID();
		}

		CompositionValue Read( Node const& node, Field const& field, bool checkCatalog = true ) const
		{
			return ReadCompositionValue( node, field, catalog, cursor, checkCatalog );
		}
	};

	Field const* FindCompositionField( Node const& node, Field const& anchor, std::string const& attribute, AbilityBehaviorFieldType type )
	{
		for ( Field const* field : node.scalars )
		{
			if ( field->m_xmlAttribute == attribute && field->m_xmlElementPath == anchor.m_xmlElementPath && field->m_type == type )
			{
				return field;
			}
		}
		return nullptr;
	}

	struct CompositionTrigger
	{
		Field const* mode;
		Field const* event;
		Field const* time;
		Field const* enabled;
		bool warning;
	};

	std::optional< CompositionTrigger > FindCompositionTrigger( Node const& node )
	{
		for ( Field const* mode : node.scalars )
		{
			auto const& choices = mode->m_choices;
			auto const& attribute = mode->m_xmlAttribute;
			if ( mode->m_type != AbilityBehaviorFieldType::Text || attribute.size() < 4 || attribute.compare( attribute.size() - 4, 4, "Mode" ) != 0 ||
				choices.size() != 2 || std::find( choices.begin(), choices.end(), "Event" ) == choices.end() || std::find( choices.begin(), choices.end(), "Time" ) == choices.end() )
			{
				continue;
			}
			std::string const prefix = attribute.substr( 0, attribute.size() - 4 );
			auto const* event = FindCompositionField( node, *mode, prefix + "Event", AbilityBehaviorFieldType::Text );
			auto const* time = FindCompositionField( node, *mode, prefix + "Time", AbilityBehaviorFieldType::Float );
			if ( event && time && event->m_choiceSource == AbilityBehaviorChoices::AnimationEvents )
			{
				bool const warning = prefix == "warning" || node.title == "Warning";
				auto const* enabled = warning ? FindCompositionField( node, *mode, prefix + "Enabled", AbilityBehaviorFieldType::Bool ) : nullptr;
				return CompositionTrigger { mode, event, time, enabled, warning };
			}
		}
		return std::nullopt;
	}

	Field const* ActiveCompositionTriggerField( CompositionTrigger const& trigger, CompositionValue const& mode )
	{
		if ( !mode.value )
		{
			return trigger.mode;
		}
		return std::get< std::string >( *mode.value ) == "Event" ? trigger.event : trigger.time;
	}

	CompositionValue ReadActiveCompositionTrigger( Node const& node, Field const& field, CompositionTrigger const& trigger, CompositionRows const& rows )
	{
		CompositionValue value = rows.Read( node, field );
		if ( &field == trigger.event && value.value && std::get< std::string >( *value.value ).empty() )
		{
			return { "Needs event", {}, "Event mode requires an animation event." };
		}
		return value;
	}

	Node const* FindHitWindowBoundary( Node const& node, char const* modeAttribute, char const* defaultEvent )
	{
		for ( Node const& child : node.children )
		{
			auto const trigger = FindCompositionTrigger( child );
			if ( trigger && trigger->mode->m_xmlAttribute == modeAttribute && trigger->event->m_defaultValue == AbilityBehaviorValue( std::string( defaultEvent ) ) )
			{
				return &child;
			}
		}
		return nullptr;
	}

	void DrawCompositionTrigger( Node const& node, CompositionTrigger const& trigger, CompositionRows const& rows, Node const* hitStart, Node const* hitEnd )
	{
		CompositionValue const mode = rows.Read( node, *trigger.mode );
		Field const* active = ActiveCompositionTriggerField( trigger, mode );
		CompositionValue const enabled = trigger.enabled ? rows.Read( node, *trigger.enabled ) : CompositionValue {};
		bool const off = enabled.value && !std::get< bool >( *enabled.value );
		CompositionValue const value = off ? CompositionValue {} : ReadActiveCompositionTrigger( node, *active, trigger, rows );
		std::string const label = &node == hitStart ? "Hit start" : ( &node == hitEnd ? "Hit end" : node.title );
		std::string summary = value.label;
		if ( trigger.warning && value.value )
		{
			summary = "On at " + summary;
			if ( hitStart )
			{
				auto const start = FindCompositionTrigger( *hitStart );
				auto const* startField = ActiveCompositionTriggerField( *start, rows.Read( *hitStart, *start->mode ) );
				CompositionValue const startValue = ReadActiveCompositionTrigger( *hitStart, *startField, *start, rows );
				if ( startValue.value )
				{
					summary += " -> " + startValue.label;
				}
			}
		}
		if ( trigger.enabled && ( off || !enabled.issue.empty() ) )
		{
			rows.Draw( node, label, enabled.label, trigger.enabled, enabled.issue, true );
		}
		else
		{
			rows.Draw( node, label, summary, active, value.issue, true );
		}
		for ( Field const* field : node.scalars )
		{
			if ( field == trigger.enabled || ( field == active && !off && enabled.issue.empty() ) )
			{
				continue;
			}
			bool const triggerField = field == trigger.mode || field == trigger.event || field == trigger.time;
			CompositionValue const extra = field == active && !off ? value : rows.Read( node, *field, !triggerField );
			if ( ( !off && !triggerField ) || !extra.issue.empty() )
			{
				rows.Draw( node, field->m_label, extra.label, field, extra.issue );
			}
		}
	}

	bool DrawCompositionKnockback( Node const& node, CompositionRows const& rows )
	{
		for ( Field const* distance : node.scalars )
		{
			if ( distance->m_type != AbilityBehaviorFieldType::Float || distance->m_xmlAttribute != "knockbackDistance" )
			{
				continue;
			}
			auto const* duration = FindCompositionField( node, *distance, "knockbackDuration", AbilityBehaviorFieldType::Float );
			auto const* policy = FindCompositionField( node, *distance, "knockbackTriggerPolicy", AbilityBehaviorFieldType::Text );
			auto const* interrupt = FindCompositionField( node, *distance, "knockbackInterruptAbilities", AbilityBehaviorFieldType::Bool );
			if ( !duration || !policy || !interrupt )
			{
				continue;
			}
			for ( Field const* field : { distance, duration, policy, interrupt } )
			{
				if ( !rows.Read( node, *field ).issue.empty() )
				{
					return false;
				}
			}
			Element* target = nullptr;
			std::string issue;
			KnockbackSettings settings;
			if ( !FindTarget( *node.object->GetDocument(), *node.object, *distance, false, target, issue ) )
			{
				return false;
			}
			if ( target && !GameHitResponse::ReadKnockbackSettings( *target, settings, issue ) )
			{
				bool const distancePresent = target->Attribute( distance->m_xmlAttribute.c_str() ) != nullptr;
				bool const durationPresent = target->Attribute( duration->m_xmlAttribute.c_str() ) != nullptr;
				CompositionValue const distanceValue = rows.Read( node, *distance );
				CompositionValue const durationValue = rows.Read( node, *duration );
				std::string const summary = "Invalid: " + ( distancePresent ? distanceValue.label : "missing distance" ) + " / " +
					( durationPresent ? durationValue.label : "missing duration" );
				Field const* repair = !distancePresent || ( durationPresent && std::get< float >( *distanceValue.value ) == 0.f ) ? distance : duration;
				rows.Draw( node, node.title, summary, repair, issue, true );
			}
			else
			{
				std::string summary = "Off";
				if ( settings.m_distance > 0.f )
				{
					summary = FormatCompositionValue( settings.m_distance, distance->m_unit ) + " / " + FormatCompositionValue( settings.m_durationSeconds, duration->m_unit );
					summary += settings.m_triggerPolicy == KnockbackTriggerPolicy::EveryHit ? " / Every hit" : " / First hit";
				}
				rows.Draw( node, node.title, summary, distance, {}, true );
			}
			for ( Field const* field : node.scalars )
			{
				if ( field != distance && field != duration && field != policy && field != interrupt )
				{
					CompositionValue const value = rows.Read( node, *field );
					rows.Draw( node, field->m_label, value.label, field, value.issue );
				}
			}
			return true;
		}
		return false;
	}

	Field const* RedundantEntryLabel( Node const& node, CompositionRows const& rows )
	{
		if ( node.list->m_type != AbilityBehaviorFieldType::Collection )
		{
			return nullptr;
		}
		Field const* field = EntryLabelField( *node.list );
		if ( !field )
		{
			return nullptr;
		}
		ScalarValue const stored = ReadScalar( &node, *field );
		if ( !stored.present || stored.text.empty() || stored.text != node.title )
		{
			return nullptr;
		}
		Node const* owner = field->m_group.empty() ? &node : DirectChild( node, "g:" + field->m_group );
		return owner && rows.Read( *owner, *field ).issue.empty() ? field : nullptr;
	}

	bool HasInvalidBehaviorListContent( Node const& node )
	{
		if ( node.list->m_type != AbilityBehaviorFieldType::BehaviorList || !node.wrapper )
		{
			return false;
		}
		for ( auto const* child = node.wrapper->FirstChild(); child; child = child->NextSibling() )
		{
			if ( !child->ToElement() && !child->ToComment() &&
				( !child->ToText() || std::string( child->Value() ).find_first_not_of( " \t\r\n\v\f" ) != std::string::npos ) )
			{
				return true;
			}
		}
		return false;
	}

	void DrawCompositionNode( Node const& node, CompositionRows const& rows, Field const* entryLabel = nullptr, Node const* hitStart = nullptr, Node const* hitEnd = nullptr )
	{
		if ( node.kind == NodeKind::List )
		{
			std::size_t const count = node.children.size();
			if ( !node.warning.empty() )
			{
				rows.Draw( node, node.title, "Ambiguous XML", nullptr, node.warning );
				return;
			}
			if ( HasInvalidBehaviorListContent( node ) )
			{
				rows.Draw( node, node.title, "Invalid XML", nullptr, "This list accepts behavior elements, comments and formatting whitespace." );
			}
			else if ( count < node.list->m_minEntries || ( !node.wrapper && node.list->m_required ) )
			{
				rows.Draw( node, node.title, "Needs entries", nullptr, "This collection has too few entries." );
			}
			else if ( node.list->m_maxEntries && count > *node.list->m_maxEntries )
			{
				rows.Draw( node, node.title, "Too many entries", nullptr, "This collection exceeds its registered entry limit." );
			}
			else if ( count == 0 )
			{
				rows.Draw( node, node.title, "None" );
			}
			else
			{
				Node const& first = node.children.front();
				if ( count == 1 && first.scalars.size() == 1 && first.children.empty() && RedundantEntryLabel( first, rows ) == first.scalars.front() )
				{
					rows.Draw( node, node.title, first.title );
					return;
				}
				rows.Draw( node, node.title, std::to_string( count ) + ( count == 1 ? " entry" : " entries" ) );
			}
		}
		else if ( node.kind == NodeKind::Entry )
		{
			entryLabel = RedundantEntryLabel( node, rows );
			std::string const issue = node.unknown ? "Unregistered entry type." : ( node.duplicate ? "Duplicate entry key." : "" );
			rows.Draw( node, node.title, issue, nullptr, issue );
		}
		if ( node.kind == NodeKind::Action || node.kind == NodeKind::Entry )
		{
			hitStart = FindHitWindowBoundary( node, "startMode", "HitStart" );
			hitEnd = hitStart ? FindHitWindowBoundary( node, "endMode", "HitEnd" ) : nullptr;
			if ( !hitEnd )
			{
				hitStart = nullptr;
			}
		}
		auto const trigger = node.kind == NodeKind::Group ? FindCompositionTrigger( node ) : std::nullopt;
		if ( trigger )
		{
			DrawCompositionTrigger( node, *trigger, rows, hitStart, hitEnd );
		}
		else if ( node.kind != NodeKind::Group || !DrawCompositionKnockback( node, rows ) )
		{
			if ( node.kind == NodeKind::Group )
			{
				rows.Draw( node, node.title, "" );
			}
			for ( Field const* field : node.scalars )
			{
				if ( field != entryLabel )
				{
					CompositionValue const value = rows.Read( node, *field );
					rows.Draw( node, field->m_label, value.label, field, value.issue );
				}
			}
		}
		for ( Node const& child : node.children )
		{
			ImGui::PushID( child.path.back().c_str() );
			DrawCompositionNode( child, rows, entryLabel, hitStart, hitEnd );
			ImGui::PopID();
		}
	}

	struct ChangeRow
	{
		std::string field;
		std::string saved;
		std::string draft;
		std::string game;
		int actionIndex = -1;
		Path path;
		std::string fieldId;
	};

	AbilityActionDraft const* SavedAction( AbilityDraft const* saved, AbilityActionDraft const& action )
	{
		if ( !saved || action.m_sourceIndex < 0 )
		{
			return nullptr;
		}
		AbilityActionDraft const* match = nullptr;
		for ( AbilityActionDraft const& candidate : saved->m_actions )
		{
			if ( candidate.m_sourceIndex == action.m_sourceIndex && candidate.m_type == action.m_type )
			{
				if ( match )
				{
					return nullptr;
				}
				match = &candidate;
			}
		}
		return match;
	}

	std::string CanonicalXml( std::string const& source )
	{
		Document document;
		return document.Parse( source.c_str(), source.size() ) == tinyxml2::XML_SUCCESS && document.RootElement() ? Serialize( *document.RootElement() ) : source;
	}

	std::vector< AbilityActionDraft > RuntimeActions( AbilityTuningStatus const& status )
	{
		std::vector< AbilityActionDraft > actions;
		if ( !status.m_found )
		{
			return actions;
		}
		for ( AbilityActionDefinition const& definition : status.m_liveValues.m_actions )
		{
			AbilityActionDraft action;
			action.m_xml = definition.m_sourceXml;
			action.m_sourceIndex = static_cast< int >( actions.size() );
			if ( definition.m_descriptor )
			{
				action.m_type = definition.m_descriptor->GetTypeName();
			}
			else
			{
				Document xml;
				if ( xml.Parse( action.m_xml.c_str(), action.m_xml.size() ) == tinyxml2::XML_SUCCESS && xml.RootElement() )
				{
					action.m_type = xml.RootElement()->Name();
				}
			}
			actions.push_back( std::move( action ) );
		}
		return actions;
	}

	AbilityActionDraft const* FindExactAction( std::vector< AbilityActionDraft > const& actions, AbilityActionDraft const& action )
	{
		AbilityActionDraft const* match = nullptr;
		std::string const xml = CanonicalXml( action.m_xml );
		for ( AbilityActionDraft const& candidate : actions )
		{
			if ( candidate.m_type == action.m_type && CanonicalXml( candidate.m_xml ) == xml )
			{
				if ( match )
				{
					return nullptr;
				}
				match = &candidate;
			}
		}
		return match;
	}

	bool SameActionSnapshot( std::vector< AbilityActionDraft > const& first, std::vector< AbilityActionDraft > const& second )
	{
		return std::equal( first.begin(), first.end(), second.begin(), second.end(), [] ( AbilityActionDraft const& left, AbilityActionDraft const& right )
						   {
							   return left.m_type == right.m_type && CanonicalXml( left.m_xml ) == CanonicalXml( right.m_xml );
						   } );
	}

	AbilityActionDraft const* RuntimeAction( std::vector< AbilityActionDraft > const& live, std::vector< AbilityActionDraft > const& drafts, AbilityActionDraft const& action, AbilityDraft const* savedDraft, AbilityActionDraft const* saved )
	{
		if ( saved && FindExactAction( savedDraft->m_actions, *saved ) == saved )
		{
			if ( AbilityActionDraft const* exact = FindExactAction( live, *saved ) )
			{
				return exact;
			}
		}
		auto const sameType = [ &action ] ( AbilityActionDraft const& candidate ) { return candidate.m_type == action.m_type; };
		if ( std::count_if( drafts.begin(), drafts.end(), sameType ) != 1 )
		{
			return nullptr;
		}
		if ( savedDraft && std::count_if( savedDraft->m_actions.begin(), savedDraft->m_actions.end(), sameType ) > 1 )
		{
			return nullptr;
		}
		AbilityActionDraft const* match = nullptr;
		for ( AbilityActionDraft const& candidate : live )
		{
			if ( sameType( candidate ) )
			{
				if ( match )
				{
					return nullptr;
				}
				match = &candidate;
			}
		}
		return match;
	}

	std::string ListSummary( Node const* list )
	{
		if ( !list )
		{
			return "Not present";
		}
		std::string result = std::to_string( list->children.size() ) + " entries";
		for ( Node const& child : list->children )
		{
			result += " / " + child.title;
		}
		return result;
	}

	void CollectNodeChanges( Node const& node, Node const& root, Node const* savedRoot, Node const* liveRoot, bool hasSaved, bool loaded, int actionIndex, std::string const& prefix, std::vector< ChangeRow >& rows )
	{
		Node const* saved = Counterpart( root, savedRoot, node.path );
		Node const* live = Counterpart( root, liveRoot, node.path );
		std::string const label = prefix.empty() ? node.title : prefix + " / " + node.title;
		if ( node.kind == NodeKind::List )
		{
			bool const savedDifferent = !saved || !SameListStructure( node, *saved );
			bool const liveDifferent = loaded && ( !live || !SameListStructure( node, *live ) );
			if ( savedDifferent || liveDifferent )
			{
				rows.push_back( { label + " (structure)", !hasSaved ? "No Saved version" : ListSummary( saved ), ListSummary( &node ), !loaded ? "Not loaded" : ListSummary( live ), actionIndex, node.path, "" } );
			}
		}
		if ( node.unknown || !node.object )
		{
			std::string const current = node.object ? Serialize( *node.object ) : "Unreadable XML";
			std::string const savedXml = saved && saved->object ? Serialize( *saved->object ) : "Not present";
			std::string const liveXml = live && live->object ? Serialize( *live->object ) : "Not present";
			if ( !saved || current != savedXml || ( loaded && ( !live || current != liveXml ) ) )
			{
				rows.push_back( { label + " / Stored XML", !hasSaved ? "No Saved version" : savedXml, current, !loaded ? "Not loaded" : liveXml, actionIndex, node.path, "" } );
			}
			return;
		}
		for ( Field const* field : node.scalars )
		{
			ScalarValue const current = ReadScalar( &node, *field );
			ScalarValue const original = ReadScalar( saved, *field );
			ScalarValue const game = ReadScalar( live, *field );
			bool const savedDifferent = !saved || current != original;
			bool const liveDifferent = loaded && live && current != game;
			if ( savedDifferent || liveDifferent )
			{
				rows.push_back( { label + " / " + field->m_label, !hasSaved ? "No Saved version" : ( saved ? original.Label() : "Not present" ), current.Label(), !loaded ? "Not loaded" : ( live ? game.Label() : "No matching behavior" ), actionIndex, node.path, field->m_id } );
			}
		}
		for ( Node const& child : node.children )
		{
			if ( child.kind == NodeKind::Entry && !Counterpart( root, savedRoot, child.path ) && ( !loaded || !Counterpart( root, liveRoot, child.path ) ) )
			{
				continue;
			}
			CollectNodeChanges( child, root, savedRoot, liveRoot, hasSaved, loaded, actionIndex, label, rows );
		}
	}

	std::string ActionOrder( std::vector< AbilityActionDraft > const& actions )
	{
		std::string text;
		for ( std::size_t index = 0; index < actions.size(); ++index )
		{
			if ( !text.empty() )
			{
				text += " / ";
			}
			auto const* descriptor = AbilityBehaviorRegistry::Find( actions [ index ].m_type );
			text += std::to_string( index + 1 ) + ". " + ( descriptor ? descriptor->GetDisplayName() : actions [ index ].m_type );
		}
		return text.empty() ? "No behaviors" : text;
	}

	std::vector< ChangeRow > BuildChanges( AbilityEditorDocument const& document, AbilityTuningStatus const& status )
	{
		struct ActionVersions
		{
			AbilityActionDraft const* saved = nullptr;
			AbilityActionDraft const* game = nullptr;
		};
		std::vector< ChangeRow > rows;
		auto const& actions = document.m_draft.m_actions;
		AbilityDraft const* saved = document.GetSavedDraft();
		auto const live = RuntimeActions( status );
		bool const gameMatchesDraft = status.m_found && SameActionSnapshot( actions, live );
		bool const gameMatchesSaved = status.m_found && saved && SameActionSnapshot( saved->m_actions, live );
		std::vector< ActionVersions > versions;
		versions.reserve( actions.size() );
		bool sameSavedOrder = saved && actions.size() == saved->m_actions.size();
		bool sameGameOrder = actions.size() == live.size();
		for ( std::size_t index = 0; index < actions.size(); ++index )
		{
			AbilityActionDraft const& action = actions [ index ];
			AbilityActionDraft const* original = SavedAction( saved, action );
			AbilityActionDraft const* game = nullptr;
			if ( gameMatchesDraft )
			{
				game = &live [ index ];
			}
			else if ( gameMatchesSaved )
			{
				if ( original )
				{
					std::size_t const savedIndex = static_cast< std::size_t >( original - saved->m_actions.data() );
					game = &live [ savedIndex ];
				}
			}
			else if ( status.m_found )
			{
				game = RuntimeAction( live, actions, action, saved, original );
			}
			versions.push_back( { original, game } );
			sameSavedOrder = sameSavedOrder && original == &saved->m_actions [ index ];
			sameGameOrder = sameGameOrder && game == &live [ index ];
		}
		if ( !sameSavedOrder || ( status.m_found && !sameGameOrder ) )
		{
			rows.push_back( { "Behavior order / structure", saved ? ActionOrder( saved->m_actions ) : "No Saved version", ActionOrder( actions ), status.m_found ? ActionOrder( live ) : "Not loaded", actions.empty() ? -1 : 0, {}, "" } );
		}
		for ( std::size_t index = 0; index < actions.size(); ++index )
		{
			AbilityActionDraft const& action = actions [ index ];
			AbilityActionDraft const* original = versions [ index ].saved;
			AbilityActionDraft const* game = versions [ index ].game;
			Document draftXml;
			Document savedXml;
			Document liveXml;
			Node const root = BuildAction( action, draftXml );
			Node savedRoot;
			Node liveRoot;
			if ( original )
			{
				savedRoot = BuildAction( *original, savedXml );
			}
			if ( game )
			{
				liveRoot = BuildAction( *game, liveXml );
			}
			if ( status.m_found && !game )
			{
				rows.push_back( { root.title + " / Game identity", original ? "Saved behavior" : "Not present", "Draft behavior", "Missing or ambiguous; review behavior structure", static_cast< int >( index ), {}, "" } );
			}
			if ( !root.object )
			{
				if ( !original || action.m_xml != original->m_xml || ( status.m_found && ( !game || action.m_xml != game->m_xml ) ) )
				{
					rows.push_back( { root.title + " / Stored XML", !saved ? "No Saved version" : ( original ? original->m_xml : "Not present" ), action.m_xml, !status.m_found ? "Not loaded" : ( game ? game->m_xml : "Not present" ), static_cast< int >( index ), {}, "" } );
				}
				continue;
			}
			if ( game && !liveRoot.object )
			{
				rows.push_back( { root.title + " / Game XML", original ? "Saved behavior" : "Not present", "Draft behavior", "Source XML unavailable", static_cast< int >( index ), {}, "" } );
			}
			std::size_t const before = rows.size();
			CollectNodeChanges( root, root, original && savedRoot.object ? &savedRoot : nullptr, game && liveRoot.object ? &liveRoot : nullptr, saved != nullptr, status.m_found, static_cast< int >( index ), "", rows );
			bool const savedXmlDifferent = !original || CanonicalXml( action.m_xml ) != CanonicalXml( original->m_xml );
			bool const gameXmlDifferent = status.m_found && game && CanonicalXml( action.m_xml ) != CanonicalXml( game->m_xml );
			if ( rows.size() == before && ( savedXmlDifferent || gameXmlDifferent ) )
			{
				rows.push_back( { root.title + " / Stored XML", !saved ? "No Saved version" : ( original ? original->m_xml : "Not present" ), action.m_xml, !status.m_found ? "Not loaded" : ( game ? game->m_xml : "No matching behavior" ), static_cast< int >( index ), {}, "" } );
			}
		}
		return rows;
	}
}

void DesignerConfiguredAbilityPanel::DrawComposition( AbilityEditorDocument& document )
{
	Synchronize( document );
	Cursor cursor { m_actionIndex, m_path, m_formError, m_editBuffer, m_revealSelection };
	cursor.focusField = &m_focusField;
	cursor.detailsFocus = &m_detailsFocusRequested;
	cursor.scalarErrors = &m_scalarErrors;
	ChoiceCatalog const catalog { document.m_effectNames, document.m_tagNames, m_events, m_projectiles, m_actorCues, m_gameplayCues, m_indicators };
	if ( ImGui::Selectable( "Ability settings###CompositionSettings", IsAbilitySettingsSelected() ) )
	{
		cursor.Select( -1, {} );
	}
	std::size_t const behaviorCount = document.m_draft.m_actions.size();
	std::string const overview = document.m_draft.m_animationTrigger + " / " + std::to_string( behaviorCount ) + ( behaviorCount == 1 ? " behavior" : " behaviors" );
	DesignerUI::WrappedText( DesignerUI::Tone::Muted, overview.c_str() );
	ImGui::Separator();
	for ( std::size_t index = 0; index < document.m_draft.m_actions.size(); ++index )
	{
		AbilityActionDraft const& action = document.m_draft.m_actions [ index ];
		Document xml;
		Node const root = BuildAction( action, xml );
		int const actionIndex = static_cast< int >( index );
		cursor.cachePrefix = std::to_string( action.m_sourceIndex );
		ImGui::PushID( actionIndex );
		bool const selected = cursor.action == actionIndex && cursor.path.empty();
		std::string const label = root.title + "###CompositionBehavior";
		{
			SelectedRowStyle style( selected );
			if ( ImGui::Selectable( label.c_str(), selected ) )
			{
				cursor.Select( actionIndex, {} );
			}
		}
		if ( !root.warning.empty() )
		{
			DesignerUI::WrappedText( DesignerUI::Tone::Warning, root.warning.c_str() );
		}
		if ( ( !root.scalars.empty() || !root.children.empty() ) && ImGui::BeginTable( "CompositionRows", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH ) )
		{
			ImGui::TableSetupColumn( "Property", ImGuiTableColumnFlags_WidthStretch, 0.4f );
			ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch, 0.6f );
			DrawCompositionNode( root, CompositionRows { actionIndex, cursor, catalog } );
			ImGui::EndTable();
		}
		ImGui::PopID();
		ImGui::Separator();
	}
	if ( document.m_draft.m_actions.empty() )
	{
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, "Add a behavior to build this ability." );
	}
	auto& actions = document.m_draft.m_actions;
	ImGui::BeginDisabled( HasInvalidEdits() );
	ImGui::Spacing();
	if ( ImGui::Button( "Add behavior" ) )
	{
		ImGui::OpenPopup( "Add cast behavior" );
	}
	if ( ImGui::BeginPopup( "Add cast behavior" ) )
	{
		for ( auto const* descriptor : AbilityBehaviorRegistry::GetAll() )
		{
			bool const used = HasGroup( actions, descriptor->GetExclusiveGroup() );
			ImGui::PushID( descriptor->GetTypeName().c_str() );
			if ( ImGui::MenuItem( descriptor->GetDisplayName().c_str(), nullptr, false, !used ) )
			{
				AbilityActionDraft action;
				m_formError.clear();
				if ( CreateAction( *descriptor, catalog, action, m_formError ) )
				{
					int identity = -2;
					for ( AbilityActionDraft const& existing : actions )
					{
						identity = std::min( identity, existing.m_sourceIndex - 1 );
					}
					action.m_sourceIndex = identity;
					actions.push_back( std::move( action ) );
					cursor.Select( static_cast< int >( actions.size() - 1 ), {} );
				}
			}
			if ( used && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
			{
				ImGui::SetTooltip( "This skill already contains a behavior in the %s group.", descriptor->GetExclusiveGroup().c_str() );
			}
			ImGui::PopID();
		}
		ImGui::EndPopup();
	}
	ImGui::EndDisabled();
}

void DesignerConfiguredAbilityPanel::DrawChanges( AbilityEditorDocument& document, AbilityTuningStatus const& status )
{
	Synchronize( document );
	auto const rows = BuildChanges( document, status );
	if ( rows.empty() )
	{
		return;
	}
	if ( !ImGui::BeginTable( "BehaviorChanges", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable ) )
	{
		return;
	}
	ImGui::TableSetupColumn( "Field", ImGuiTableColumnFlags_WidthStretch, 1.4f );
	ImGui::TableSetupColumn( "Saved" );
	ImGui::TableSetupColumn( "Draft" );
	ImGui::TableSetupColumn( "Game" );
	ImGui::TableHeadersRow();
	for ( std::size_t index = 0; index < rows.size(); ++index )
	{
		ChangeRow const& row = rows [ index ];
		ImGui::PushID( static_cast< int >( index ) );
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex( 0 );
		if ( ImGui::Selectable( row.field.c_str(), false, ImGuiSelectableFlags_SpanAllColumns ) )
		{
			FocusField( document, row.actionIndex, row.path, row.fieldId );
		}
		ImGui::SetItemTooltip( "%s", row.field.c_str() );
		ImGui::TableSetColumnIndex( 1 );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, row.saved.c_str() );
		ImGui::TableSetColumnIndex( 2 );
		DesignerUI::WrappedText( DesignerUI::Tone::Text, row.draft.c_str() );
		ImGui::TableSetColumnIndex( 3 );
		DesignerUI::WrappedText( DesignerUI::Tone::Muted, row.game.c_str() );
		ImGui::PopID();
	}
	ImGui::EndTable();
}

int DesignerConfiguredAbilityPanel::GetChangeCount( AbilityEditorDocument const& document, AbilityTuningStatus const& status ) const
{
	return static_cast< int >( BuildChanges( document, status ).size() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerConfiguredAbilityPanel::FocusField( AbilityEditorDocument const& document, int actionIndex, std::vector< std::string > const& path, std::string const& fieldId )
{
	Synchronize( document );
	if ( actionIndex < 0 )
	{
		m_actionIndex = -1;
		m_path.clear();
		m_focusField = fieldId == "animationTrigger" || fieldId == "allowMovementWhileCasting" ? fieldId : "";
		m_revealSelection = true;
		m_detailsFocusRequested = true;
		return true;
	}
	if ( actionIndex >= static_cast< int >( document.m_draft.m_actions.size() ) )
	{
		return false;
	}
	Document xml;
	Node const root = BuildAction( document.m_draft.m_actions [ actionIndex ], xml );
	Node const& selected = Resolve( root, path );
	if ( selected.path != path )
	{
		return false;
	}
	if ( !fieldId.empty() )
	{
		bool found = false;
		for ( Field const* field : selected.scalars )
		{
			found = found || field->m_id == fieldId;
		}
		if ( !found )
		{
			return false;
		}
	}
	m_actionIndex = actionIndex;
	m_path = path;
	m_focusField = fieldId;
	m_revealSelection = true;
	m_detailsFocusRequested = true;
	return true;
}

bool DesignerConfiguredAbilityPanel::FocusBehaviorField( AbilityEditorDocument const& document, int actionIndex, std::string const& fieldId )
{
	auto const& actions = document.m_draft.m_actions;
	if ( actionIndex < 0 || actionIndex >= static_cast< int >( actions.size() ) )
	{
		return false;
	}
	if ( fieldId.empty() )
	{
		return FocusField( document, actionIndex, {}, fieldId );
	}
	AbilityBehaviorDescriptor const* descriptor = AbilityBehaviorRegistry::Find( actions [ actionIndex ].m_type );
	if ( !descriptor )
	{
		return false;
	}
	for ( Field const& field : descriptor->GetFields() )
	{
		if ( field.m_id == fieldId )
		{
			Path path;
			if ( !field.m_group.empty() )
			{
				path.push_back( "g:" + field.m_group );
			}
			return FocusField( document, actionIndex, path, fieldId );
		}
	}
	return false;
}

bool DesignerConfiguredAbilityPanel::FocusInvalidEdit( AbilityEditorDocument const& document )
{
	Synchronize( document );
	if ( !HasInvalidEdits() )
	{
		return false;
	}
	Cursor cursor { m_actionIndex, m_path, m_formError, m_editBuffer, m_revealSelection };
	cursor.focusField = &m_focusField;
	cursor.detailsFocus = &m_detailsFocusRequested;
	cursor.scalarErrors = &m_scalarErrors;
	auto const& actions = document.m_draft.m_actions;
	for ( std::size_t index = 0; index < actions.size(); ++index )
	{
		AbilityActionDraft const& action = actions [ index ];
		Document xml;
		Node const root = BuildAction( action, xml );
		cursor.cachePrefix = std::to_string( action.m_sourceIndex );
		if ( FocusRejectedField( root, static_cast< int >( index ), cursor ) )
		{
			return true;
		}
	}
	return false;
}

bool DesignerConfiguredAbilityPanel::HasInvalidEdits() const
{
	return !m_scalarErrors.empty();
}

bool DesignerConfiguredAbilityPanel::WantsDetailsFocus() const
{
	return m_detailsFocusRequested;
}
