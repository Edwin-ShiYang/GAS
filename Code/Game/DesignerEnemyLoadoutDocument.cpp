#include "Game/DesignerEnemyLoadoutDocument.hpp"

#include "Game/AbilityAssetLibrary.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/DesignerXmlFile.hpp"
#include "Game/EquipmentDefinition.hpp"
#include "Game/Game.hpp"
#include "Game/SkeletalMeshDefinition.hpp"
#include "Game/StaticMeshDefinition.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <utility>

namespace
{
	struct EnemyAIAttribute
	{
		char const*                      m_element;
		char const*                      m_name;
		float DesignerEnemyAISettings::* m_value;
	};

	constexpr EnemyAIAttribute ENEMY_AI_ATTRIBUTES[] = {
		{ "AI",      "sightRadius",      &DesignerEnemyAISettings::m_sightRadius },
		{ "AI",      "attackRange",      &DesignerEnemyAISettings::m_attackRange },
		{ "AI",      "combatDistance",   &DesignerEnemyAISettings::m_combatDistance },
		{ "AI",      "resumeDistance",   &DesignerEnemyAISettings::m_resumeDistance },
		{ "AI",      "slowdownDistance", &DesignerEnemyAISettings::m_slowdownDistance },
		{ "Physics", "turnSpeed",        &DesignerEnemyAISettings::m_turnSpeed }
	};

	//-----------------------------------------------------------------------------------------------
	std::string AttributeText( tinyxml2::XMLElement const& element, char const* attribute )
	{
		char const* value = element.Attribute( attribute );
		return value ? value : "";
	}

	//-----------------------------------------------------------------------------------------------
	std::string ReadPrimaryAbilityAssetId( tinyxml2::XMLElement const& element, AbilityAssetLibrary const& assets )
	{
		char const* id = element.Attribute( "primaryAbilityAsset" );
		AbilityAssetEntry const* asset = id ? assets.FindById( id ) : assets.FindByTag( AttributeText( element, "primaryAbility" ) );
		return asset ? asset->m_asset.GetId() : id ? id : "";
	}

	//-----------------------------------------------------------------------------------------------
	bool CompareAbilityChoices( DesignerEnemyAbilityChoice const& first, DesignerEnemyAbilityChoice const& second )
	{
		return first.m_label == second.m_label ? first.m_assetId < second.m_assetId : first.m_label < second.m_label;
	}

	CharacterDefinition* FindLoadedCharacter( std::string const& id )
	{
		CharacterDefinition* result = nullptr;
		for ( CharacterDefinition* definition : CharacterDefinition::s_definitions )
		{
			if ( definition && definition->m_id == id )
			{
				if ( result )
				{
					return nullptr;
				}
				result = definition;
			}
		}
		return result;
	}

	bool IsEnemy( CharacterDefinition const& definition )
	{
		GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
		return enemyTag.IsValid() && definition.m_factionTag == enemyTag && definition.m_aiEnabled;
	}

	//-----------------------------------------------------------------------------------------------
	std::size_t AfterCharacterTag( std::string const& source, std::size_t cursor )
	{
		while ( ( cursor = source.find_first_of( "'\">", cursor ) ) != std::string::npos )
		{
			if ( source [ cursor ] == '>' )
			{
				return cursor + 1;
			}
			cursor = source.find( source [ cursor ], cursor + 1 );
			if ( cursor == std::string::npos )
			{
				return cursor;
			}
			++cursor;
		}
		return std::string::npos;
	}

	//-----------------------------------------------------------------------------------------------
	bool FindCharacterDefinitionSpan( std::string const& source, std::string const& id, std::size_t& begin, std::size_t& end )
	{
		std::size_t cursor = 0;
		std::size_t candidateBegin = std::string::npos;
		int depth = 0;
		while ( ( cursor = source.find( '<', cursor ) ) != std::string::npos )
		{
			std::size_t terminator = std::string::npos;
			std::size_t terminatorLength = 0;
			if ( source.compare( cursor, 4, "<!--" ) == 0 )
			{
				terminator = source.find( "-->", cursor + 4 );
				terminatorLength = 3;
			}
			else if ( source.compare( cursor, 9, "<![CDATA[" ) == 0 )
			{
				terminator = source.find( "]]>", cursor + 9 );
				terminatorLength = 3;
			}
			else if ( source.compare( cursor, 2, "<?" ) == 0 )
			{
				terminator = source.find( "?>", cursor + 2 );
				terminatorLength = 2;
			}
			if ( terminatorLength != 0 )
			{
				if ( terminator == std::string::npos )
				{
					return false;
				}
				cursor = terminator + terminatorLength;
				continue;
			}
			if ( source.compare( cursor, 2, "<!" ) == 0 )
			{
				return false;
			}
			std::size_t const tagEnd = AfterCharacterTag( source, cursor + 1 );
			if ( tagEnd == std::string::npos )
			{
				return false;
			}
			bool const closing = source.compare( cursor, 2, "</" ) == 0;
			bool const empty = tagEnd >= 2 && source [ tagEnd - 2 ] == '/';
			if ( closing )
			{
				--depth;
			}
			else
			{
				if ( depth == 1 )
				{
					candidateBegin = cursor;
				}
				if ( !empty )
				{
					++depth;
				}
			}
			if ( depth == 1 && ( closing || empty ) && candidateBegin != std::string::npos )
			{
				tinyxml2::XMLDocument candidate;
				if ( candidate.Parse( source.data() + candidateBegin, tagEnd - candidateBegin ) != tinyxml2::XML_SUCCESS )
				{
					return false;
				}
				tinyxml2::XMLElement const* element = candidate.RootElement();
				if ( element && std::string( element->Name() ) == "CharacterDefinition" && AttributeText( *element, "id" ) == id )
				{
					begin = candidateBegin;
					end = tagEnd;
					return true;
				}
				candidateBegin = std::string::npos;
			}
			cursor = tagEnd;
		}
		return false;
	}

	//-----------------------------------------------------------------------------------------------
	bool ParseCharacterDefinition( CharacterAssetEntry const& source, tinyxml2::XMLDocument& document, std::string& error )
	{
		if ( document.Parse( source.m_definitionXml.c_str(), source.m_definitionXml.size() ) != tinyxml2::XML_SUCCESS )
		{
			error = "Cannot parse the selected character XML snapshot: " + source.m_path;
			return false;
		}
		tinyxml2::XMLElement const* element = document.RootElement();
		if ( !element || std::string( element->Name() ) != "CharacterDefinition" || element->NextSiblingElement() || AttributeText( *element, "id" ) != source.m_characterId )
		{
			error = "Character XML snapshot identity differs from its source: " + source.m_path;
			return false;
		}
		return true;
	}

	bool SourceMismatch( std::string const& id, std::string& error )
	{
		error = "Character '" + id + "' XML source profile differs from its loaded definition. Restart the application to load character, ASC, model and animation changes.";
		return false;
	}

	bool MatchesFloat( tinyxml2::XMLElement const* element, char const* attribute, float loadedValue )
	{
		float value = 0.f;
		if ( element && element->Attribute( attribute ) && element->QueryFloatAttribute( attribute, &value ) != tinyxml2::XML_SUCCESS )
		{
			return false;
		}
		return std::isfinite( value ) && value == loadedValue;
	}

	bool MatchesVector( tinyxml2::XMLElement const& element, char const* attribute, Vec3 const& loadedValue )
	{
		char const* text = element.Attribute( attribute );
		Vec3 value = Vec3::ZERO;
		if ( text )
		{
			float* components [] = { &value.x, &value.y, &value.z };
			for ( int index = 0; index < 3; ++index )
			{
				char* end = nullptr;
				*components [ index ] = std::strtof( text, &end );
				if ( end == text || !std::isfinite( *components [ index ] ) )
				{
					return false;
				}
				while ( std::isspace( static_cast< unsigned char >( *end ) ) )
				{
					++end;
				}
				if ( ( index < 2 && *end != ',' ) || ( index == 2 && *end != '\0' ) )
				{
					return false;
				}
				text = index < 2 ? end + 1 : end;
			}
		}
		return value == loadedValue;
	}

	//-----------------------------------------------------------------------------------------------
	bool ReadEnemyAISettings( tinyxml2::XMLElement const& element, DesignerEnemyAISettings& settings, std::string& error )
	{
		DesignerEnemyAISettings parsed;
		for ( EnemyAIAttribute const& attribute : ENEMY_AI_ATTRIBUTES )
		{
			tinyxml2::XMLElement const* child = element.FirstChildElement( attribute.m_element );
			char const* text = child ? child->Attribute( attribute.m_name ) : nullptr;
			if ( !text )
			{
				continue;
			}
			char* end = nullptr;
			errno = 0;
			float const value = std::strtof( text, &end );
			bool const hasValue = end != text && !( errno == ERANGE && value == 0.f );
			while ( std::isspace( static_cast< unsigned char >( *end ) ) )
			{
				++end;
			}
			if ( !hasValue || *end != '\0' )
			{
				error = "Enemy '" + AttributeText( element, "id" ) + "' has an invalid " + attribute.m_name + ".";
				return false;
			}
			parsed.*attribute.m_value = value;
		}
		if ( !parsed.Validate( error ) )
		{
			error = "Enemy '" + AttributeText( element, "id" ) + "': " + error;
			return false;
		}
		settings = parsed;
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	void WriteEnemyAIChanges( tinyxml2::XMLElement& element, DesignerEnemyAISettings const& saved, DesignerEnemyAISettings const& draft )
	{
		for ( EnemyAIAttribute const& attribute : ENEMY_AI_ATTRIBUTES )
		{
			float const value = draft.*attribute.m_value;
			if ( value == saved.*attribute.m_value )
			{
				continue;
			}
			tinyxml2::XMLElement* child = element.FirstChildElement( attribute.m_element );
			if ( !child )
			{
				child = element.GetDocument()->NewElement( attribute.m_element );
				element.InsertEndChild( child );
			}
			char text[64] = {};
			auto const converted = std::to_chars( text, text + sizeof( text ) - 1, value );
			*converted.ptr = '\0';
			child->SetAttribute( attribute.m_name, text );
		}
	}

	//-----------------------------------------------------------------------------------------------
	bool MatchesLoadedProfile( tinyxml2::XMLElement const& element, CharacterDefinition const& definition, std::string& error )
	{
		if ( !IsEnemy( definition ) || AttributeText( element, "id" ) != definition.m_id || AttributeText( element, "factionTag" ) != "Faction.Enemy" )
		{
			return SourceMismatch( definition.m_id, error );
		}
		if ( !definition.m_ascDef || !definition.m_animationSetDef || !definition.m_animationGraphDef )
		{
			return SourceMismatch( definition.m_id, error );
		}
		if ( AttributeText( element, "asc" ) != definition.m_ascDef->m_name || AttributeText( element, "skeletalMesh" ) != definition.m_skeletalMesh || AttributeText( element, "animationSet" ) != definition.m_animationSetDef->m_id || AttributeText( element, "animationGraph" ) != definition.m_animationGraphDef->m_id )
		{
			return SourceMismatch( definition.m_id, error );
		}
		tinyxml2::XMLElement const* ai = element.FirstChildElement( "AI" );
		tinyxml2::XMLElement const* physics = element.FirstChildElement( "Physics" );
		bool aiEnabled = false;
		if ( !ai || ai->NextSiblingElement( "AI" ) || ai->QueryBoolAttribute( "aiEnabled", &aiEnabled ) != tinyxml2::XML_SUCCESS || !aiEnabled || ( physics && physics->NextSiblingElement( "Physics" ) ) )
		{
			return SourceMismatch( definition.m_id, error );
		}
		if ( !MatchesFloat( physics, "runSpeed", definition.m_runSpeed ) || !MatchesFloat( physics, "physicsRadius", definition.m_physicsRadius ) || !MatchesFloat( physics, "physicsHeight", definition.m_physicsHeight ) )
		{
			return SourceMismatch( definition.m_id, error );
		}
		if ( !MatchesVector( element, "projectileSpawnOffset", definition.m_projectileSpawnOffset ) || !MatchesVector( element, "breathOriginOffset", definition.m_breathOriginOffset ) )
		{
			return SourceMismatch( definition.m_id, error );
		}
		size_t weaponIndex = 0;
		for ( tinyxml2::XMLElement const* weapon = element.FirstChildElement( "Weapon" ); weapon; weapon = weapon->NextSiblingElement( "Weapon" ) )
		{
			if ( weaponIndex >= definition.m_weaponDefs.size() || !definition.m_weaponDefs [ weaponIndex ] || AttributeText( *weapon, "id" ) != definition.m_weaponDefs [ weaponIndex ]->m_id )
			{
				return SourceMismatch( definition.m_id, error );
			}
			++weaponIndex;
		}
		if ( weaponIndex != definition.m_weaponDefs.size() )
		{
			return SourceMismatch( definition.m_id, error );
		}
		return true;
	}

	bool CanReadFile( std::string const& path )
	{
		std::ifstream file( std::filesystem::u8path( path ), std::ios::binary );
		return file.good();
	}

	bool CheckAsset( std::string const& path, char const* cacheSuffix, std::string& error )
	{
		if ( path.empty() || ( !CanReadFile( path + cacheSuffix ) && !CanReadFile( path + ".fbx" ) ) )
		{
			error = "Character resource is missing or unreadable: " + path + ". Restore its source or cache file, then restart the application.";
			return false;
		}
		return true;
	}

	bool HasAxes( std::map< std::string, Axis > const& axes )
	{
		return axes.find( "x" ) != axes.end() && axes.find( "y" ) != axes.end() && axes.find( "z" ) != axes.end();
	}

	bool CheckProbePrerequisites( CharacterDefinition const& definition, std::string& error )
	{
		if ( !g_engine || !g_engine->m_modelAssets || !g_engine->m_render || !GameAttributes::Health.IsValid() || !GameplayTagManager::Get().RequestTag( "Effect.Damage" ).IsValid() || !GameplayTagManager::Get().RequestTag( "State.Dead" ).IsValid() )
		{
			error = "Character validation requires initialized model, renderer, Health and gameplay tags. Restart the application after loading definitions.";
			return false;
		}
		if ( !definition.m_ascDef || std::find( AbilitySystemComponentDefinition::s_definitions.begin(), AbilitySystemComponentDefinition::s_definitions.end(), definition.m_ascDef ) == AbilitySystemComponentDefinition::s_definitions.end() || !definition.m_animationSetDef || std::find( AnimationSetDefinition::s_definitions.begin(), AnimationSetDefinition::s_definitions.end(), definition.m_animationSetDef ) == AnimationSetDefinition::s_definitions.end() )
		{
			error = "The character ASC or animation set is not loaded. Restart the application.";
			return false;
		}
		auto const graphEntry = AnimationGraphDefinition::s_definitions.find( definition.m_animationGraphDef ? definition.m_animationGraphDef->m_id : "" );
		if ( graphEntry == AnimationGraphDefinition::s_definitions.end() || !definition.m_animationGraphDef || graphEntry->second != definition.m_animationGraphDef )
		{
			error = "The character animation graph is not loaded. Restart the application.";
			return false;
		}
		SkeletalMeshDefinition const* mesh = SkeletalMeshDefinition::GetDefinitionById( definition.m_skeletalMesh );
		if ( !mesh || mesh->m_id != definition.m_skeletalMesh || !HasAxes( mesh->m_axes ) )
		{
			error = "The character requires a loaded skeletal mesh with all coordinate axes. Restart the application.";
			return false;
		}
		if ( !CheckAsset( mesh->m_filePath, ".skmesh", error ) )
		{
			return false;
		}
		for ( GrantedAbilityDefinition const& grant : definition.m_ascDef->m_grantedAbilityDefs )
		{
			if ( !grant.m_abilityDef || !grant.m_abilityDef->m_tag.IsValid() || GameplayAbilityDefinition::GetDefinitionByTag( grant.m_abilityDef->m_tag ) != grant.m_abilityDef || grant.m_abilityDef->m_type.empty() )
			{
				error = "The character ASC contains an invalid or unloaded ability grant. Restart the application.";
				return false;
			}
		}
		GameplayTag const currentPrimaryTag = GameplayTagManager::Get().RequestTag( definition.m_primaryAbility );
		GameplayAbilityDefinition const* currentPrimary = currentPrimaryTag.IsValid() ? GameplayAbilityDefinition::GetDefinitionByTag( currentPrimaryTag ) : nullptr;
		if ( !currentPrimary || currentPrimary->m_tag != currentPrimaryTag || currentPrimary->m_type.empty() )
		{
			error = "The loaded enemy primary is unavailable. Correct its saved definition and restart before validating a replacement.";
			return false;
		}
		std::set< std::string > sequences;
		for ( AnimationSequenceDefinition const& sequence : definition.m_animationSetDef->m_sequenceDefs )
		{
			if ( sequence.m_id.empty() || !sequences.insert( sequence.m_id ).second )
			{
				error = "The loaded animation set contains an empty or duplicate sequence id. Restart the application.";
				return false;
			}
			if ( !CheckAsset( sequence.m_animation, ".anim", error ) )
			{
				return false;
			}
		}
		int defaultStates = 0;
		std::set< std::string > states;
		for ( AnimationStateDefinition const& state : definition.m_animationGraphDef->m_animationStateDefs )
		{
			defaultStates += state.m_isDefaultState ? 1 : 0;
			if ( state.m_id.empty() || !states.insert( state.m_id ).second || sequences.find( state.m_id ) == sequences.end() )
			{
				error = "The loaded animation graph needs unique states with available animation sequences. Restart the application.";
				return false;
			}
		}
		if ( defaultStates != 1 )
		{
			error = "The loaded animation graph requires one default state. Restart the application.";
			return false;
		}
		for ( EquipmentDefinition const* weapon : definition.m_weaponDefs )
		{
			if ( !weapon || std::find( EquipmentDefinition::s_definitions.begin(), EquipmentDefinition::s_definitions.end(), weapon ) == EquipmentDefinition::s_definitions.end() )
			{
				error = "The character equipment definition is not loaded. Restart the application.";
				return false;
			}
			auto const staticMesh = StaticMeshDefinition::s_definitions.find( weapon->m_staticMeshId );
			if ( staticMesh == StaticMeshDefinition::s_definitions.end() || !staticMesh->second || !HasAxes( staticMesh->second->m_axes ) )
			{
				error = "The character equipment requires a loaded static mesh with all coordinate axes. Restart the application.";
				return false;
			}
			if ( !CheckAsset( staticMesh->second->m_filePath, ".mesh", error ) )
			{
				return false;
			}
		}
		return true;
	}
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyAISettings::operator==( DesignerEnemyAISettings const& other ) const
{
	return m_sightRadius == other.m_sightRadius && m_attackRange == other.m_attackRange &&
	       m_combatDistance == other.m_combatDistance && m_resumeDistance == other.m_resumeDistance &&
	       m_slowdownDistance == other.m_slowdownDistance && m_turnSpeed == other.m_turnSpeed;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyAISettings::operator!=( DesignerEnemyAISettings const& other ) const
{
	return !( *this == other );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyAISettings::Validate( std::string& error ) const
{
	error.clear();
	for ( EnemyAIAttribute const& attribute : ENEMY_AI_ATTRIBUTES )
	{
		float const value = this->*attribute.m_value;
		if ( !std::isfinite( value ) || value < 0.f )
		{
			error = std::string( attribute.m_name ) + " must be a finite nonnegative number.";
			return false;
		}
	}
	float const combat = m_combatDistance > 0.f ? m_combatDistance : m_attackRange;
	float const resume = m_resumeDistance > 0.f ? m_resumeDistance : m_attackRange;
	if ( combat > m_attackRange )
	{
		error = "Effective combatDistance must be at most attackRange.";
		return false;
	}
	if ( resume < combat )
	{
		error = "Effective resumeDistance must be at least effective combatDistance.";
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
DesignerEnemyLoadoutDocument::DesignerEnemyLoadoutDocument( AbilityAssetLibrary const& assets )
	: m_abilityAssets( assets )
	, m_characterAssets( g_gameConfigBlackboard.GetValue( "characterAssets", CharacterAssetLibrary::DIRECTORY ) )
{
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEnemyLoadoutDocument::GetSelectedFilePath() const
{
	return HasSelection() ? m_sourceSnapshots [ m_selected ].m_asset.m_path : "";
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::Load( std::string& error )
{
	error.clear();
	CharacterAssetLibrary assets( g_gameConfigBlackboard.GetValue( "characterAssets", CharacterAssetLibrary::DIRECTORY ) );
	if ( !assets.Refresh( error ) )
	{
		return false;
	}
	std::set< std::string > ids;
	std::vector< DesignerEnemyLoadoutEntry > entries;
	std::vector< SourceSnapshot > snapshots;
	for ( CharacterAssetEntry const& source : assets.GetAssets() )
	{
		std::string const& id = source.m_characterId;
		if ( !ids.insert( id ).second )
		{
			error = "Character id '" + id + "' occurs in multiple asset sources.";
			return false;
		}
		tinyxml2::XMLDocument document;
		if ( !ParseCharacterDefinition( source, document, error ) )
		{
			return false;
		}
		tinyxml2::XMLElement const* element = document.RootElement();
		CharacterDefinition const* definition = FindLoadedCharacter( id );
		if ( definition && definition->m_assetId != source.m_assetId )
		{
			return SourceMismatch( id, error );
		}
		tinyxml2::XMLElement const* ai = element->FirstChildElement( "AI" );
		bool const xmlEnemy = AttributeText( *element, "factionTag" ) == "Faction.Enemy";
		bool xmlAIEnabled = false;
		bool const aiValid = !ai || !ai->Attribute( "aiEnabled" ) || ai->QueryBoolAttribute( "aiEnabled", &xmlAIEnabled ) == tinyxml2::XML_SUCCESS;
		if ( xmlEnemy && !aiValid )
		{
			error = "Character '" + id + "' has an invalid AI aiEnabled value.";
			return false;
		}
		if ( ( definition && IsEnemy( *definition ) ) || ( xmlEnemy && xmlAIEnabled ) )
		{
			if ( !definition )
			{
				error = "Enemy '" + id + "' is not uniquely loaded. Restart the application to load new or changed character definitions.";
				return false;
			}
			if ( !MatchesLoadedProfile( *element, *definition, error ) )
			{
				return false;
			}
			DesignerEnemyLoadoutEntry entry;
			if ( !ReadEnemyAISettings( *element, entry.m_savedAISettings, error ) )
			{
				return false;
			}
			entry.m_id = id;
			entry.m_ascId = AttributeText( *element, "asc" );
			if ( element->Attribute( "primaryAbilityAsset" ) && element->Attribute( "primaryAbility" ) )
			{
				error = "Enemy '" + id + "' cannot specify both primaryAbilityAsset and primaryAbility.";
				return false;
			}
			entry.m_savedPrimaryAbilityAssetId = ReadPrimaryAbilityAssetId( *element, m_abilityAssets );
			entries.push_back( entry );
			snapshots.push_back( { std::move( entry ), source } );
		}
	}
	for ( CharacterDefinition const* definition : CharacterDefinition::s_definitions )
	{
		if ( definition && IsEnemy( *definition ) && ids.find( definition->m_id ) == ids.end() )
		{
			return SourceMismatch( definition->m_id, error );
		}
	}
	std::string const previousId = HasSelection() ? m_sourceSnapshots [ m_selected ].m_entry.m_id : "";
	int selected = entries.empty() ? -1 : 0;
	for ( size_t index = 0; index < entries.size(); ++index )
	{
		if ( entries [ index ].m_id == previousId )
		{
			selected = static_cast< int >( index );
			break;
		}
	}
	std::string primary = selected >= 0 ? entries [ selected ].m_savedPrimaryAbilityAssetId : "";
	DesignerEnemyAISettings const settings = selected >= 0 ? entries [ selected ].m_savedAISettings : DesignerEnemyAISettings{};
	m_entries.swap( entries );
	m_sourceSnapshots.swap( snapshots );
	m_characterAssets = std::move( assets );
	m_primaryAbilityAssetId.swap( primary );
	m_aiSettings = settings;
	m_selected = selected;
	m_backupPath.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::Select( int index, std::string& error )
{
	error.clear();
	if ( index < 0 || index >= static_cast< int >( m_entries.size() ) || index >= static_cast< int >( m_sourceSnapshots.size() ) )
	{
		error = "Select a valid enemy.";
		return false;
	}
	if ( index == m_selected )
	{
		return true;
	}
	if ( IsModified() )
	{
		error = "The selected enemy has unsaved changes. Save or confirm Discard before switching enemies.";
		return false;
	}
	m_primaryAbilityAssetId = m_sourceSnapshots [ index ].m_entry.m_savedPrimaryAbilityAssetId;
	m_aiSettings = m_sourceSnapshots [ index ].m_entry.m_savedAISettings;
	m_selected = index;
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::HasSelection() const
{
	return m_selected >= 0 && m_selected < static_cast< int >( m_entries.size() ) && m_selected < static_cast< int >( m_sourceSnapshots.size() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::IsModified() const
{
	return IsPrimaryModified() || IsAISettingsModified();
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::IsPrimaryModified() const
{
	return HasSelection() && m_primaryAbilityAssetId != m_sourceSnapshots [ m_selected ].m_entry.m_savedPrimaryAbilityAssetId;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::IsAISettingsModified() const
{
	return HasSelection() && m_aiSettings != m_sourceSnapshots [ m_selected ].m_entry.m_savedAISettings;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::RequiresRestart() const
{
	DesignerEnemyAISettings loaded;
	return TryGetRuntimeAISettings( loaded ) && m_sourceSnapshots [ m_selected ].m_entry.m_savedAISettings != loaded;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::TryGetRuntimeAISettings( DesignerEnemyAISettings& settings ) const
{
	if ( !HasSelection() )
	{
		return false;
	}
	SourceSnapshot const& snapshot = m_sourceSnapshots [ m_selected ];
	CharacterDefinition const* definition = FindLoadedCharacter( snapshot.m_entry.m_id );
	if ( !definition || !IsEnemy( *definition ) || definition->m_assetId != snapshot.m_asset.m_assetId )
	{
		return false;
	}
	settings = { definition->m_sightRadius, definition->m_attackRange, definition->m_combatDistance,
	             definition->m_resumeDistance, definition->m_slowdownDistance, definition->m_turnSpeed };
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::MatchesRuntime() const
{
	CharacterDefinition const* definition = HasSelection() ? FindLoadedCharacter( m_sourceSnapshots [ m_selected ].m_entry.m_id ) : nullptr;
	AbilityAssetEntry const* asset = m_abilityAssets.FindById( m_primaryAbilityAssetId );
	return definition && IsEnemy( *definition ) && asset && asset->m_asset.GetId() == definition->m_primaryAbilityAssetId && asset->m_asset.GetAbilityTag() == definition->m_primaryAbility;
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEnemyLoadoutDocument::GetRuntimePrimaryAbility() const
{
	CharacterDefinition const* definition = HasSelection() ? FindLoadedCharacter( m_sourceSnapshots [ m_selected ].m_entry.m_id ) : nullptr;
	return definition && IsEnemy( *definition ) ? definition->m_primaryAbility : "";
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEnemyLoadoutDocument::GetRuntimePrimaryAbilityAssetId() const
{
	CharacterDefinition const* definition = HasSelection() ? FindLoadedCharacter( m_sourceSnapshots [ m_selected ].m_entry.m_id ) : nullptr;
	return definition && IsEnemy( *definition ) ? definition->m_primaryAbilityAssetId : "";
}

//-----------------------------------------------------------------------------------------------
std::string DesignerEnemyLoadoutDocument::GetAbilityLabel( std::string const& assetId ) const
{
	AbilityAssetEntry const* asset = m_abilityAssets.FindById( assetId );
	if ( !asset )
	{
		return assetId.empty() ? "Choose an ability..." : "Missing ability asset: " + assetId;
	}
	std::string const& name = asset->m_asset.GetDisplayName();
	int duplicates = 0;
	for ( AbilityAssetEntry const& candidate : m_abilityAssets.GetAssets() )
	{
		duplicates += candidate.m_asset.GetDisplayName() == name ? 1 : 0;
	}
	return duplicates > 1 ? name + " (" + asset->m_asset.GetAbilityTag() + ")" : name;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerEnemyAbilityChoice > DesignerEnemyLoadoutDocument::GetAbilityChoices() const
{
	std::vector< DesignerEnemyAbilityChoice > choices;
	std::set< std::string > ids;
	for ( AbilityAssetEntry const& entry : m_abilityAssets.GetAssets() )
	{
		GameplayTag const tag = GameplayTagManager::Get().RequestTag( entry.m_asset.GetAbilityTag() );
		auto const* configured = tag.IsValid() ? dynamic_cast< ConfiguredAbilityDefinition const* >( GameplayAbilityDefinition::GetDefinitionByTag( tag ) ) : nullptr;
		if ( configured && configured->m_type == "Configured" && !configured->RequiresDyingSource() )
		{
			choices.push_back( { entry.m_asset.GetId(), entry.m_asset.GetDisplayName(), entry.m_asset.GetAbilityTag(), GetAbilityLabel( entry.m_asset.GetId() ) } );
			ids.insert( entry.m_asset.GetId() );
		}
	}
	std::string const retained [] = { m_primaryAbilityAssetId, HasSelection() ? m_sourceSnapshots [ m_selected ].m_entry.m_savedPrimaryAbilityAssetId : "", GetRuntimePrimaryAbilityAssetId() };
	for ( std::string const& id : retained )
	{
		if ( !id.empty() && ids.insert( id ).second )
		{
			AbilityAssetEntry const* asset = m_abilityAssets.FindById( id );
			choices.push_back( { id, asset ? asset->m_asset.GetDisplayName() : "", asset ? asset->m_asset.GetAbilityTag() : "", GetAbilityLabel( id ) } );
		}
	}
	std::sort( choices.begin(), choices.end(), CompareAbilityChoices );
	return choices;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::ValidateSelection( std::string& error ) const
{
	if ( !HasSelection() )
	{
		error = "Select a valid enemy.";
		return false;
	}
	DesignerEnemyLoadoutEntry const& entry = m_entries [ m_selected ];
	DesignerEnemyLoadoutEntry const& snapshot = m_sourceSnapshots [ m_selected ].m_entry;
	if ( entry.m_id != snapshot.m_id || entry.m_ascId != snapshot.m_ascId ||
	     entry.m_savedPrimaryAbilityAssetId != snapshot.m_savedPrimaryAbilityAssetId || entry.m_savedAISettings != snapshot.m_savedAISettings )
	{
		error = "The selected enemy differs from its private XML snapshot. Draft retained; Reload XML before continuing.";
		return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
CharacterDefinition const* DesignerEnemyLoadoutDocument::GetValidatedSource( std::string& error ) const
{
	error.clear();
	if ( !ValidateSelection( error ) )
	{
		return nullptr;
	}
	SourceSnapshot const& snapshot = m_sourceSnapshots [ m_selected ];
	DesignerEnemyLoadoutEntry const& entry = snapshot.m_entry;
	CharacterDefinition const* character = FindLoadedCharacter( entry.m_id );
	if ( !character || !IsEnemy( *character ) )
	{
		error = "The selected AI enemy is no longer uniquely loaded. Restart the application.";
		return nullptr;
	}
	if ( character->m_assetId != snapshot.m_asset.m_assetId )
	{
		SourceMismatch( entry.m_id, error );
		return nullptr;
	}
	std::string current;
	if ( !DesignerXmlFile::Read( snapshot.m_asset.m_path, current, error ) )
	{
		return nullptr;
	}
	if ( current != snapshot.m_asset.m_source )
	{
		error = "Character XML changed outside this editor. Draft retained; resolve the conflict and Reload XML. Source profile changes require an application restart.";
		return nullptr;
	}
	tinyxml2::XMLDocument document;
	if ( !ParseCharacterDefinition( snapshot.m_asset, document, error ) )
	{
		return nullptr;
	}
	tinyxml2::XMLElement const* element = document.RootElement();
	DesignerEnemyAISettings saved;
	if ( !MatchesLoadedProfile( *element, *character, error ) || !ReadEnemyAISettings( *element, saved, error ) )
	{
		return nullptr;
	}
	if ( AttributeText( *element, "asc" ) != entry.m_ascId || ReadPrimaryAbilityAssetId( *element, m_abilityAssets ) != entry.m_savedPrimaryAbilityAssetId || saved != entry.m_savedAISettings )
	{
		error = "The selected enemy does not match the loaded XML document. Reload XML before continuing.";
		return nullptr;
	}
	return character;
}

//-----------------------------------------------------------------------------------------------
AbilityAssetEntry const* DesignerEnemyLoadoutDocument::GetValidatedPrimary( std::string& error ) const
{
	AbilityAssetEntry const* asset = m_abilityAssets.FindById( m_primaryAbilityAssetId );
	if ( !asset )
	{
		error = "Enemy '" + m_sourceSnapshots [ m_selected ].m_entry.m_id + "' primary ability asset '" + m_primaryAbilityAssetId + "' is missing from the loaded asset library. Choose an available ability or restore the asset and restart the application.";
	}
	return asset;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::ValidateEdits( std::string& error ) const
{
	return GetValidatedSource( error ) && m_aiSettings.Validate( error ) && GetValidatedPrimary( error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::Validate( std::string& error ) const
{
	CharacterDefinition const* character = GetValidatedSource( error );
	if ( !character || !CheckProbePrerequisites( *character, error ) )
	{
		return false;
	}
	DesignerEnemyLoadoutEntry const& entry = m_sourceSnapshots [ m_selected ].m_entry;
	AbilityAssetEntry const* asset = GetValidatedPrimary( error );
	if ( !asset )
	{
		return false;
	}
	GameplayTag const tag = GameplayTagManager::Get().RequestTag( asset->m_asset.GetAbilityTag() );
	GameplayAbilityDefinition const* ability = tag.IsValid() ? GameplayAbilityDefinition::GetDefinitionByTag( tag ) : nullptr;
	if ( !ability || !ability->m_tag.IsValid() || ability->m_tag != tag )
	{
		error = "Enemy '" + entry.m_id + "' primary ability asset '" + asset->m_asset.GetId() + "' resolves to unloaded ability '" + asset->m_asset.GetAbilityTag() + "'. Save new definitions in the ability editor and restart the application before selecting them.";
		return false;
	}
	ConfiguredAbilityDefinition const* configured = dynamic_cast< ConfiguredAbilityDefinition const* >( ability );
	if ( !configured )
	{
		error = "Choose an ability asset with a loaded Configured ability definition.";
		return false;
	}
	if ( configured->m_type != "Configured" || !ConfiguredAbilityDefinition::ValidateActions( configured->m_actions, error ) )
	{
		if ( error.empty() )
		{
			error = "The loaded primary is not a valid Configured ability.";
		}
		return false;
	}
	if ( configured->RequiresDyingSource() )
	{
		error = "A death lifecycle skill cannot be selected as an enemy primary attack.";
		return false;
	}
	for ( size_t index = 0; index < configured->m_actions.size(); ++index )
	{
		if ( !configured->m_actions [ index ].m_definition->ValidateResources( error ) )
		{
			error = "Action #" + std::to_string( index + 1 ) + ": " + ( error.empty() ? "Required loaded resources are unavailable." : error );
			return false;
		}
	}
	Character probe( nullptr, *character );
	for ( size_t index = 0; index < configured->m_actions.size(); ++index )
	{
		if ( !configured->m_actions [ index ].m_definition->ValidateSource( probe, error ) )
		{
			error = "Action #" + std::to_string( index + 1 ) + ": " + ( error.empty() ? "The behavior is incompatible with this enemy source." : error );
			return false;
		}
	}
	SkeletalMeshComponent const* mesh = probe.GetComponentByClass< SkeletalMeshComponent >();
	if ( !mesh || !mesh->m_animator )
	{
		error = "The enemy validation source has no initialized Animator.";
		return false;
	}
	return ConfiguredAbilityAnimation::ValidateDefinition( *mesh->m_animator, *configured, error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::BuildPreviewXml( std::string& preview, std::string& error ) const
{
	preview.clear();
	error.clear();
	if ( !ValidateSelection( error ) || !m_aiSettings.Validate( error ) )
	{
		return false;
	}
	SourceSnapshot const& snapshot = m_sourceSnapshots [ m_selected ];
	tinyxml2::XMLDocument document;
	if ( !ParseCharacterDefinition( snapshot.m_asset, document, error ) )
	{
		return false;
	}
	tinyxml2::XMLElement* element = document.RootElement();
	if ( AttributeText( *element, "asc" ) != snapshot.m_entry.m_ascId || ReadPrimaryAbilityAssetId( *element, m_abilityAssets ) != snapshot.m_entry.m_savedPrimaryAbilityAssetId )
	{
		error = "The selected enemy differs from its XML snapshot. Reload XML before previewing.";
		return false;
	}
	if ( !IsModified() )
	{
		preview = snapshot.m_asset.m_definitionXml;
		return true;
	}
	if ( IsPrimaryModified() )
	{
		AbilityAssetEntry const* asset = m_abilityAssets.FindById( m_primaryAbilityAssetId );
		std::string const& id = asset ? asset->m_asset.GetId() : m_primaryAbilityAssetId;
		element->SetAttribute( "primaryAbilityAsset", id.c_str() );
		element->DeleteAttribute( "primaryAbility" );
	}
	WriteEnemyAIChanges( *element, snapshot.m_entry.m_savedAISettings, m_aiSettings );
	tinyxml2::XMLPrinter printer;
	element->Accept( &printer );
	preview = printer.CStr();
	while ( !preview.empty() && ( preview.back() == '\r' || preview.back() == '\n' ) )
	{
		preview.pop_back();
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::Apply( std::string& error )
{
	if ( !Validate( error ) )
	{
		return false;
	}
	CharacterDefinition* definition = FindLoadedCharacter( m_sourceSnapshots [ m_selected ].m_entry.m_id );
	if ( !definition || !IsEnemy( *definition ) )
	{
		error = "The selected enemy definition is unavailable. Restart the application.";
		return false;
	}
	AbilityAssetEntry const* asset = m_abilityAssets.FindById( m_primaryAbilityAssetId );
	definition->m_primaryAbilityAssetId = asset->m_asset.GetId();
	definition->m_primaryAbility = asset->m_asset.GetAbilityTag();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerEnemyLoadoutDocument::Save( std::string& error )
{
	if ( !ValidateEdits( error ) || ( IsPrimaryModified() && !Validate( error ) ) )
	{
		return false;
	}
	std::string definitionXml;
	if ( !BuildPreviewXml( definitionXml, error ) )
	{
		return false;
	}
	SourceSnapshot const& snapshot = m_sourceSnapshots [ m_selected ];
	std::size_t begin = 0;
	std::size_t end = 0;
	if ( !FindCharacterDefinitionSpan( snapshot.m_asset.m_source, snapshot.m_entry.m_id, begin, end ) )
	{
		error = "The selected enemy XML element is missing. Draft retained.";
		return false;
	}
	std::string serialized = snapshot.m_asset.m_source;
	serialized.replace( begin, end - begin, definitionXml );
	std::vector< SourceSnapshot > snapshots = m_sourceSnapshots;
	std::vector< DesignerEnemyLoadoutEntry > entries = m_entries;
	std::string primary = m_abilityAssets.FindById( m_primaryAbilityAssetId )->m_asset.GetId();
	SourceSnapshot& selected = snapshots [ m_selected ];
	selected.m_asset.m_source = serialized;
	selected.m_asset.m_definitionXml = definitionXml;
	selected.m_entry.m_savedPrimaryAbilityAssetId = primary;
	selected.m_entry.m_savedAISettings = m_aiSettings;
	entries [ m_selected ] = selected.m_entry;
	std::string backup;
	CharacterAssetLibrary assets = m_characterAssets;
	if ( !assets.SaveDefinition( snapshot.m_asset, definitionXml, backup, error ) )
	{
		return false;
	}
	m_characterAssets = std::move( assets );
	m_sourceSnapshots.swap( snapshots );
	m_entries.swap( entries );
	m_primaryAbilityAssetId.swap( primary );
	m_backupPath.swap( backup );
	return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerEnemyLoadoutDocument::Discard()
{
	if ( HasSelection() )
	{
		m_primaryAbilityAssetId = m_sourceSnapshots [ m_selected ].m_entry.m_savedPrimaryAbilityAssetId;
		m_aiSettings = m_sourceSnapshots [ m_selected ].m_entry.m_savedAISettings;
	}
}
