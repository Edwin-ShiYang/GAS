#include "Game/CharacterDefinition.hpp"

#include "Game/AbilityAssetLibrary.hpp"
#include "Game/CharacterAssetLibrary.hpp"
#include "Game/EquipmentDefinition.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Core/StringUtils.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <set>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	bool IsCompleteNumber( char const* text, char const* end )
	{
		if ( end == text )
		{
			return false;
		}

		while ( std::isspace( static_cast< unsigned char >( *end ) ) )
		{
			++end;
		}
		return *end == '\0';
	}

	float ReadAIDistance( XmlElement const& aiElement, char const* attribute, std::string const& characterId )
	{
		char const* text = aiElement.Attribute( attribute );
		if ( !text )
		{
			return 0.f;
		}

		char* end = nullptr;
		float const value = std::strtof( text, &end );
		GUARANTEE_OR_DIE( IsCompleteNumber( text, end ) && std::isfinite( value ) && value >= 0.f, Stringf( "Character '%s' AI '%s' must be a finite nonnegative number", characterId.c_str(), attribute ) );
		return value;
	}

	float ReadEliteNumber( XmlElement const& element, char const* attribute, float defaultValue, std::string const& characterId )
	{
		char const* text = element.Attribute( attribute );
		if ( !text )
		{
			return defaultValue;
		}

		char* end = nullptr;
		errno = 0;
		float const value = std::strtof( text, &end );
		GUARANTEE_OR_DIE( errno != ERANGE && IsCompleteNumber( text, end ) && std::isfinite( value ) && value >= 0.f, Stringf( "Character '%s' Elite '%s' must be a finite nonnegative number", characterId.c_str(), attribute ) );
		return value;
	}

	Rgba8 ReadEliteColor( XmlElement const& element, Rgba8 const& defaultValue, std::string const& characterId )
	{
		char const* text = element.Attribute( "glowColor" );
		if ( !text )
		{
			return defaultValue;
		}

		Strings const channels = SplitStringOnDelimiter( text, ',' );
		std::string const error = Stringf( "Character '%s' Elite glowColor must have three or four channels from 0 to 255", characterId.c_str() );
		GUARANTEE_OR_DIE( channels.size() == 3 || channels.size() == 4, error );
		unsigned char rgba[] = { 255, 255, 255, 255 };
		for ( std::size_t index = 0; index < channels.size(); ++index )
		{
			char const* start = channels[ index ].c_str();
			char* end = nullptr;
			long const channel = std::strtol( start, &end, 10 );
			GUARANTEE_OR_DIE( IsCompleteNumber( start, end ) && channel >= 0 && channel <= 255, error );
			rgba[ index ] = static_cast< unsigned char >( channel );
		}
		return Rgba8( rgba[ 0 ], rgba[ 1 ], rgba[ 2 ], rgba[ 3 ] );
	}

	bool ReadHitReactBool( XmlElement const& element, char const* attribute, bool defaultValue, std::string const& characterId )
	{
		char const* text = element.Attribute( attribute );
		if ( !text )
		{
			return defaultValue;
		}

		std::string_view const value( text );
		GUARANTEE_OR_DIE( value == "true" || value == "false", Stringf( "Character '%s' HitReact '%s' must be true or false", characterId.c_str(), attribute ) );
		return value == "true";
	}

	double ReadHitReactNumber( XmlElement const& element, char const* attribute, float defaultValue, std::string const& characterId )
	{
		char const* text = element.Attribute( attribute );
		if ( !text )
		{
			return defaultValue;
		}

		char* end = nullptr;
		errno = 0;
		double const value = std::strtod( text, &end );
		GUARANTEE_OR_DIE( errno != ERANGE && IsCompleteNumber( text, end ) && std::isfinite( value ), Stringf( "Character '%s' HitReact '%s' must be a finite number", characterId.c_str(), attribute ) );
		return value;
	}

	HitReactionInterruptPolicy ReadHitReactPolicy( XmlElement const& element, HitReactionInterruptPolicy defaultValue, std::string const& characterId )
	{
		char const* text = element.Attribute( "interruptPolicy" );
		if ( !text )
		{
			return defaultValue;
		}

		std::string_view const value( text );
		if ( value == "Never" )
		{
			return HitReactionInterruptPolicy::Never;
		}
		if ( value == "Cancelable" )
		{
			return HitReactionInterruptPolicy::Cancelable;
		}
		if ( value == "Always" )
		{
			return HitReactionInterruptPolicy::Always;
		}

		ERROR_AND_DIE( Stringf( "Character '%s' HitReact interruptPolicy must be Never, Cancelable or Always", characterId.c_str() ) );
	}

	HitReactionSettings ReadHitReactSettings( XmlElement const& characterElement, std::string const& characterId )
	{
		HitReactionSettings settings;
		XmlElement const* hitReact = characterElement.FirstChildElement( "HitReact" );
		if ( !hitReact )
		{
			return settings;
		}

		GUARANTEE_OR_DIE( !hitReact->NextSiblingElement( "HitReact" ), Stringf( "Character '%s' may contain only one HitReact element", characterId.c_str() ) );
		GUARANTEE_OR_DIE( !hitReact->FirstChild(), Stringf( "Character '%s' HitReact element must be empty", characterId.c_str() ) );
		for ( XmlAttribute const* attribute = hitReact->FirstAttribute(); attribute; attribute = attribute->Next() )
		{
			std::string_view const name( attribute->Name() );
			bool const supported = name == "enabled" || name == "interruptPolicy" || name == "minIntervalSeconds" || name == "recoverySeconds" || name == "animationTrigger" || name == "cueTag" || name == "reactToPeriodicDamage";
			GUARANTEE_OR_DIE( supported, Stringf( "Character '%s' HitReact has unknown attribute '%s'", characterId.c_str(), attribute->Name() ) );
		}

		settings.m_enabled = ReadHitReactBool( *hitReact, "enabled", settings.m_enabled, characterId );
		settings.m_reactToPeriodicDamage = ReadHitReactBool( *hitReact, "reactToPeriodicDamage", settings.m_reactToPeriodicDamage, characterId );
		settings.m_interruptPolicy = ReadHitReactPolicy( *hitReact, settings.m_interruptPolicy, characterId );

		double const intervalSeconds = ReadHitReactNumber( *hitReact, "minIntervalSeconds", settings.m_minIntervalSeconds, characterId );
		double const recoverySeconds = ReadHitReactNumber( *hitReact, "recoverySeconds", settings.m_recoverySeconds, characterId );
		GUARANTEE_OR_DIE( intervalSeconds >= 0.0 && intervalSeconds <= 60.0, Stringf( "Character '%s' HitReact minIntervalSeconds must be in [0, 60]", characterId.c_str() ) );
		GUARANTEE_OR_DIE( recoverySeconds > 0.0 && recoverySeconds <= 5.0, Stringf( "Character '%s' HitReact recoverySeconds must be in (0, 5]", characterId.c_str() ) );
		settings.m_minIntervalSeconds = static_cast< float >( intervalSeconds );
		settings.m_recoverySeconds = static_cast< float >( recoverySeconds );
		GUARANTEE_OR_DIE( settings.m_recoverySeconds > 0.f, Stringf( "Character '%s' HitReact recoverySeconds is too small", characterId.c_str() ) );

		settings.m_animationTrigger = ParseXmlAttribute( *hitReact, "animationTrigger", settings.m_animationTrigger );
		settings.m_cueTag = ParseXmlAttribute( *hitReact, "cueTag", settings.m_cueTag );
		return settings;
	}

	//-----------------------------------------------------------------------------------------------
	void AppendCharacterDefinition( XmlElement const& element, AbilityAssetLibrary const& abilityAssets,
		std::string const& assetId, std::string const& sourcePath,
		std::vector< std::unique_ptr< CharacterDefinition > >& definitions, std::set< std::string >& characterIds )
	{
		std::string const id = ParseXmlAttribute( element, "id", "" );
		GUARANTEE_OR_DIE( !id.empty(), Stringf( "CharacterDefinition requires a non-empty id in '%s'", sourcePath.c_str() ) );
		GUARANTEE_OR_DIE( characterIds.insert( id ).second, Stringf( "Duplicate CharacterDefinition id '%s' while loading '%s'", id.c_str(), sourcePath.c_str() ) );

		auto definition = std::make_unique< CharacterDefinition >();
		definition->LoadFromXmlElement( element, abilityAssets );
		definition->m_assetId = assetId;
		definition->m_sourcePath = sourcePath;
		definitions.push_back( std::move( definition ) );
	}
}

std::vector< CharacterDefinition* > CharacterDefinition::s_definitions;

//-----------------------------------------------------------------------------------------------
void CharacterDefinition::LoadFromXmlElement( XmlElement const& element, AbilityAssetLibrary const& assets )
{
	m_id = ParseXmlAttribute( element, "id", m_id );

	GUARANTEE_OR_DIE( !m_id.empty(), "CharacterDefinition requires a non-empty id" );
	m_hitReaction = ReadHitReactSettings( element, m_id );
	if ( !m_hitReaction.m_cueTag.empty() )
	{
		std::string const& name = m_hitReaction.m_cueTag;
		GameplayTag const tag = GameplayTagManager::Get().RequestTag( name );
		auto const& cues = GameplayCueManager::Get().m_staticCues;
		auto const cue = cues.find( tag );
		GUARANTEE_OR_DIE( name.compare( 0, 12, "GameplayCue." ) == 0 && tag.IsValid() && cue != cues.end() && cue->second, Stringf( "Character '%s' HitReact cueTag '%s' must name a registered static GameplayCue", m_id.c_str(), name.c_str() ) );
	}

	std::string const factionTagName = ParseXmlAttribute( element, "factionTag", "" );

	GUARANTEE_OR_DIE( !factionTagName.empty(), Stringf( "Character '%s' requires factionTag", m_id.c_str() ) );

	bool const supportedFaction = factionTagName == "Faction.Player" || factionTagName == "Faction.Enemy" || factionTagName == "Faction.Neutral";

	GUARANTEE_OR_DIE( supportedFaction, Stringf( "Character '%s' has unsupported factionTag '%s'", m_id.c_str(), factionTagName.c_str() ) );

	m_factionTag = GameplayTagManager::Get().RequestTag( factionTagName );

	GUARANTEE_OR_DIE( m_factionTag.IsValid(), Stringf( "Character '%s' uses unregistered factionTag '%s'", m_id.c_str(), factionTagName.c_str() ) );

	m_skeletalMesh = ParseXmlAttribute( element, "skeletalMesh", m_skeletalMesh );

	GUARANTEE_OR_DIE( !m_skeletalMesh.empty(), Stringf( "Character '%s' requires skeletalMesh", m_id.c_str() ) );

	std::string const animationSetId = ParseXmlAttribute( element, "animationSet", "" );

	GUARANTEE_OR_DIE( !animationSetId.empty(), Stringf( "Character '%s' requires animationSet", m_id.c_str() ) );

	m_animationSetDef = AnimationSetDefinition::GetDefinitionById( animationSetId );

	GUARANTEE_OR_DIE( m_animationSetDef != nullptr, Stringf( "Character '%s' references unknown animationSet '%s'", m_id.c_str(), animationSetId.c_str() ) );

	std::string const animationGraphId = ParseXmlAttribute( element, "animationGraph", "" );

	GUARANTEE_OR_DIE( !animationGraphId.empty(), Stringf( "Character '%s' requires animationGraph", m_id.c_str() ) );

	m_animationGraphDef = AnimationGraphDefinition::GetDefinitionById( animationGraphId );

	GUARANTEE_OR_DIE( m_animationGraphDef != nullptr, Stringf( "Character '%s' references unknown animationGraph '%s'", m_id.c_str(), animationGraphId.c_str() ) );

	LoadMovementCastingFromXmlElement( element );
	LoadLocomotionFromXmlElement( element );

	std::string const ascName = ParseXmlAttribute( element, "asc", "" );

	GUARANTEE_OR_DIE( !ascName.empty(), Stringf( "Character '%s' requires asc", m_id.c_str() ) );

	m_ascDef = AbilitySystemComponentDefinition::GetDefinitionByName( ascName );

	GUARANTEE_OR_DIE( m_ascDef != nullptr, Stringf( "Character '%s' references unknown asc '%s'", m_id.c_str(), ascName.c_str() ) );

	char const* primaryAssetId = element.Attribute( "primaryAbilityAsset" );
	m_primaryAbilityAssetId.clear();
	if ( primaryAssetId )
	{
		GUARANTEE_OR_DIE( !element.Attribute( "primaryAbility" ), Stringf( "Character '%s' cannot specify both primaryAbilityAsset and primaryAbility", m_id.c_str() ) );
		std::string const id = primaryAssetId;
		bool validId = id.size() == 36;
		for ( size_t index = 0; validId && index < id.size(); ++index )
		{
			char const character = id [ index ];
			bool const separator = index == 8 || index == 13 || index == 18 || index == 23;
			validId = separator ? character == '-' : ( character >= '0' && character <= '9' ) || ( character >= 'a' && character <= 'f' ) || ( character >= 'A' && character <= 'F' );
		}
		GUARANTEE_OR_DIE( validId, Stringf( "Character '%s' primaryAbilityAsset '%s' must be a non-empty GUID", m_id.c_str(), primaryAssetId ) );
		AbilityAssetEntry const* asset = assets.FindById( id );
		GUARANTEE_OR_DIE( asset != nullptr, Stringf( "Character '%s' references unknown primaryAbilityAsset '%s'", m_id.c_str(), primaryAssetId ) );
		std::string const& abilityTagName = asset->m_asset.GetAbilityTag();
		GameplayTag const abilityTag = GameplayTagManager::Get().RequestTag( abilityTagName );
		GameplayAbilityDefinition const* ability = abilityTag.IsValid() ? GameplayAbilityDefinition::GetDefinitionByTag( abilityTag ) : nullptr;
		GUARANTEE_OR_DIE( ability && ability->m_tag == abilityTag && !ability->m_type.empty(), Stringf( "Character '%s' primaryAbilityAsset '%s' resolves to unloaded ability '%s'", m_id.c_str(), primaryAssetId, abilityTagName.c_str() ) );
		m_primaryAbilityAssetId = asset->m_asset.GetId();
		m_primaryAbility = abilityTagName;
	}
	else
	{
		m_primaryAbility = ParseXmlAttribute( element, "primaryAbility", std::string() );
	}
	m_projectileSpawnOffset = ParseXmlAttribute( element, "projectileSpawnOffset", m_projectileSpawnOffset );
	m_breathOriginOffset = ParseXmlAttribute( element, "breathOriginOffset", m_breathOriginOffset );

	XmlElement const* eliteElement = element.FirstChildElement( "Elite" );
	m_isElite = eliteElement != nullptr;
	if ( eliteElement )
	{
		GUARANTEE_OR_DIE( !eliteElement->NextSiblingElement( "Elite" ), Stringf( "Character '%s' may contain only one Elite element", m_id.c_str() ) );
		GUARANTEE_OR_DIE( !eliteElement->Attribute( "glowWidth" ), Stringf( "Character '%s' Elite glowWidth is no longer supported; use dimensionless rimWidth in [0, 1]", m_id.c_str() ) );
		m_eliteDisplayName = ParseXmlAttribute( *eliteElement, "name", m_eliteDisplayName );
		GUARANTEE_OR_DIE( m_eliteDisplayName.find_first_not_of( " \t\r\n" ) != std::string::npos, Stringf( "Character '%s' Elite name must be non-empty", m_id.c_str() ) );
		m_eliteColor = ReadEliteColor( *eliteElement, m_eliteColor, m_id );
		m_eliteRimWidth = ReadEliteNumber( *eliteElement, "rimWidth", m_eliteRimWidth, m_id );
		GUARANTEE_OR_DIE( m_eliteRimWidth <= 1.f, Stringf( "Character '%s' Elite rimWidth must be in [0, 1]", m_id.c_str() ) );
		m_eliteGlowIntensity = ReadEliteNumber( *eliteElement, "glowIntensity", m_eliteGlowIntensity, m_id );
		m_eliteHudHeight = ReadEliteNumber( *eliteElement, "hudHeight", m_eliteHudHeight, m_id );
	}

	if ( XmlElement const* aiElement = element.FirstChildElement( "AI" ) )
	{
		m_aiEnabled = ParseXmlAttribute( *aiElement, "aiEnabled", m_aiEnabled );
		m_sightRadius = ParseXmlAttribute( *aiElement, "sightRadius", m_sightRadius );
		m_attackRange = ParseXmlAttribute( *aiElement, "attackRange", m_attackRange );
		m_combatDistance = ReadAIDistance( *aiElement, "combatDistance", m_id );
		m_resumeDistance = ReadAIDistance( *aiElement, "resumeDistance", m_id );
		m_slowdownDistance = ReadAIDistance( *aiElement, "slowdownDistance", m_id );

		float const combatDistance = m_combatDistance > 0.f ? m_combatDistance : m_attackRange;
		float const resumeDistance = m_resumeDistance > 0.f ? m_resumeDistance : m_attackRange;
		GUARANTEE_OR_DIE( combatDistance <= m_attackRange, Stringf( "Character '%s' AI combatDistance must be at most attackRange", m_id.c_str() ) );
		GUARANTEE_OR_DIE( resumeDistance >= combatDistance, Stringf( "Character '%s' AI resumeDistance must be at least combatDistance", m_id.c_str() ) );
	}

	if ( XmlElement const* physicsElement = element.FirstChildElement( "Physics" ) )
	{
		m_runSpeed = ParseXmlAttribute( *physicsElement, "runSpeed", m_runSpeed );
		m_turnSpeed = ParseXmlAttribute( *physicsElement, "turnSpeed", m_turnSpeed );
		m_physicsRadius = ParseXmlAttribute( *physicsElement, "physicsRadius", m_physicsRadius );
		m_physicsHeight = ParseXmlAttribute( *physicsElement, "physicsHeight", m_physicsHeight );
	}

	LoadWeaponDefsFromXmlElement( element.FirstChildElement( "Weapon" ) );
}

//-----------------------------------------------------------------------------------------------
static float ReadAnimationSettingNumber( XmlElement const& element, char const* name, float fallback, float maximum, std::string const& characterId )
{
	char const* text = element.Attribute( name );
	if ( !text )
	{
		return fallback;
	}
	char* end = nullptr;
	errno = 0;
	float const value = std::strtof( text, &end );
	GUARANTEE_OR_DIE( errno != ERANGE && IsCompleteNumber( text, end ) && std::isfinite( value ) && value >= 0.f && value <= maximum,
		Stringf( "Character '%s' %s %s must be a finite number in [0, %g]", characterId.c_str(), element.Name(), name, maximum ) );
	return value;
}

//-----------------------------------------------------------------------------------------------
static bool HasInPlaceSequence( AnimationSetDefinition const& set, std::string const& id )
{
	for ( AnimationSequenceDefinition const& sequence : set.m_sequenceDefs )
	{
		if ( sequence.m_id == id )
		{
			return !sequence.m_rootMotion;
		}
	}
	return false;
}

//-----------------------------------------------------------------------------------------------
static MovementCastBoneWeight ReadMovementCastBoneWeight( XmlElement const& element, std::set< std::string >& bones, std::string const& characterId )
{
	GUARANTEE_OR_DIE( !element.FirstChild(), Stringf( "Character '%s' BoneWeight must be empty", characterId.c_str() ) );
	for ( auto const* attribute = element.FirstAttribute(); attribute; attribute = attribute->Next() )
	{
		std::string_view const name = attribute->Name();
		GUARANTEE_OR_DIE( name == "bone" || name == "weight",
			Stringf( "Character '%s' BoneWeight has unknown attribute '%s'", characterId.c_str(), attribute->Name() ) );
	}
	MovementCastBoneWeight weight;
	weight.m_bone = ParseXmlAttribute( element, "bone", "" );
	GUARANTEE_OR_DIE( weight.m_bone.find_first_not_of( " \t\r\n" ) != std::string::npos && bones.insert( weight.m_bone ).second && element.Attribute( "weight" ),
		Stringf( "Character '%s' BoneWeight requires a unique bone and weight", characterId.c_str() ) );
	weight.m_weight = ReadAnimationSettingNumber( element, "weight", 1.f, 1.f, characterId );
	return weight;
}

//-----------------------------------------------------------------------------------------------
static MovementCastRotationReference ReadMovementCastRotationReference( XmlElement const& element, std::string const& characterId )
{
	for ( auto const* attribute = element.FirstAttribute(); attribute; attribute = attribute->Next() )
	{
		std::string_view const name = attribute->Name();
		GUARANTEE_OR_DIE( name == "sequence" || name == "reference" || name == "bone" || name == "blendSeconds" || name == "mode",
			Stringf( "Character '%s' RotationReference has unknown attribute '%s'", characterId.c_str(), attribute->Name() ) );
	}

	MovementCastRotationReference profile;
	profile.m_sequenceId = ParseXmlAttribute( element, "sequence", "" );
	profile.m_referenceSequenceId = ParseXmlAttribute( element, "reference", "" );
	profile.m_rootBone = ParseXmlAttribute( element, "bone", "" );
	GUARANTEE_OR_DIE( profile.m_sequenceId.find_first_not_of( " \t\r\n" ) != std::string::npos
		&& profile.m_referenceSequenceId.find_first_not_of( " \t\r\n" ) != std::string::npos
		&& profile.m_rootBone.find_first_not_of( " \t\r\n" ) != std::string::npos,
		Stringf( "Character '%s' RotationReference requires sequence, reference and bone", characterId.c_str() ) );
	std::string const mode = ParseXmlAttribute( element, "mode", "Moving" );
	GUARANTEE_OR_DIE( mode == "Moving" || mode == "Always",
		Stringf( "Character '%s' RotationReference mode must be Moving or Always", characterId.c_str() ) );
	profile.m_mode = mode == "Always" ? MovementCastRotationReferenceMode::Always : MovementCastRotationReferenceMode::Moving;
	profile.m_blendSeconds = ReadAnimationSettingNumber( element, "blendSeconds", profile.m_blendSeconds, 1.f, characterId );
	std::set< std::string > bones;
	for ( auto const* node = element.FirstChild(); node; node = node->NextSibling() )
	{
		if ( node->ToComment() )
		{
			continue;
		}
		XmlElement const* child = node->ToElement();
		GUARANTEE_OR_DIE( child && std::string_view( child->Name() ) == "BoneWeight",
			Stringf( "Character '%s' RotationReference only accepts BoneWeight entries", characterId.c_str() ) );
		profile.m_boneWeights.push_back( ReadMovementCastBoneWeight( *child, bones, characterId ) );
	}
	return profile;
}

//-----------------------------------------------------------------------------------------------
void CharacterDefinition::LoadMovementCastingFromXmlElement( XmlElement const& element )
{
	m_movementCasting = {};
	XmlElement const* settings = element.FirstChildElement( "MovementCasting" );
	if ( !settings )
	{
		return;
	}
	GUARANTEE_OR_DIE( !settings->NextSiblingElement( "MovementCasting" ), Stringf( "Character '%s' requires at most one MovementCasting element", m_id.c_str() ) );
	for ( auto const* attribute = settings->FirstAttribute(); attribute; attribute = attribute->Next() )
	{
		std::string_view const name = attribute->Name();
		bool const known = name == "idle" || name == "locomotion" || name == "upperBodyRoot" || name == "blendSeconds" || name == "blendOutSeconds" || name == "referenceSpeed";
		GUARANTEE_OR_DIE( known, Stringf( "Character '%s' MovementCasting has unknown attribute '%s'", m_id.c_str(), attribute->Name() ) );
	}

	m_movementCasting.m_idleSequenceId = ParseXmlAttribute( *settings, "idle", "" );
	m_movementCasting.m_locomotionSequenceId = ParseXmlAttribute( *settings, "locomotion", "" );
	m_movementCasting.m_upperBodyRoot = ParseXmlAttribute( *settings, "upperBodyRoot", "" );
	GUARANTEE_OR_DIE( !m_movementCasting.m_locomotionSequenceId.empty() && m_movementCasting.m_upperBodyRoot.find_first_not_of( " \t\r\n" ) != std::string::npos,
		Stringf( "Character '%s' MovementCasting requires locomotion and upperBodyRoot", m_id.c_str() ) );
	GUARANTEE_OR_DIE( m_movementCasting.m_idleSequenceId.empty() || m_movementCasting.m_idleSequenceId != m_movementCasting.m_locomotionSequenceId,
		Stringf( "Character '%s' MovementCasting idle and locomotion must be distinct", m_id.c_str() ) );

	std::vector< std::string > const baseSequences{ m_movementCasting.m_idleSequenceId, m_movementCasting.m_locomotionSequenceId };
	for ( std::string const& id : baseSequences )
	{
		if ( id.empty() )
		{
			continue;
		}
		bool found = false;
		for ( AnimationSequenceDefinition const& sequence : m_animationSetDef->m_sequenceDefs )
		{
			if ( sequence.m_id == id )
			{
				GUARANTEE_OR_DIE( !sequence.m_rootMotion, Stringf( "Character '%s' MovementCasting base animations must be in place", m_id.c_str() ) );
				found = true;
				break;
			}
		}
		GUARANTEE_OR_DIE( found, Stringf( "Character '%s' MovementCasting references unknown animation '%s'", m_id.c_str(), id.c_str() ) );
	}
	m_movementCasting.m_blendSeconds = ReadAnimationSettingNumber( *settings, "blendSeconds", m_movementCasting.m_blendSeconds, 1.f, m_id );
	m_movementCasting.m_blendOutSeconds = ReadAnimationSettingNumber( *settings, "blendOutSeconds", m_movementCasting.m_blendOutSeconds, 1.f, m_id );
	m_movementCasting.m_referenceSpeed = ReadAnimationSettingNumber( *settings, "referenceSpeed", 0.f, 100.f, m_id );

	std::set< std::string > bones;
	std::set< std::string > rotationSequences;
	for ( XmlElement const* child = settings->FirstChildElement(); child; child = child->NextSiblingElement() )
	{
		std::string_view const name = child->Name();
		if ( name == "RotationReference" )
		{
			MovementCastRotationReference profile = ReadMovementCastRotationReference( *child, m_id );
			GUARANTEE_OR_DIE( rotationSequences.insert( profile.m_sequenceId ).second,
				Stringf( "Character '%s' repeats RotationReference for sequence '%s'", m_id.c_str(), profile.m_sequenceId.c_str() ) );
			int const stateIndex = m_animationGraphDef->GetAnimationStateDefinitionIndexById( profile.m_sequenceId );
			GUARANTEE_OR_DIE( stateIndex >= 0 && !m_animationGraphDef->m_animationStateDefs[ stateIndex ].m_isLoop
				&& HasInPlaceSequence( *m_animationSetDef, profile.m_sequenceId ),
				Stringf( "Character '%s' RotationReference sequence '%s' requires a registered non-looping, in-place animation state", m_id.c_str(), profile.m_sequenceId.c_str() ) );
			GUARANTEE_OR_DIE( HasInPlaceSequence( *m_animationSetDef, profile.m_referenceSequenceId ),
				Stringf( "Character '%s' RotationReference reference '%s' requires a registered in-place sequence", m_id.c_str(), profile.m_referenceSequenceId.c_str() ) );
			m_movementCasting.m_rotationReferences.push_back( std::move( profile ) );
			continue;
		}
		GUARANTEE_OR_DIE( name == "BoneWeight",
			Stringf( "Character '%s' MovementCasting only accepts BoneWeight and RotationReference entries", m_id.c_str() ) );
		m_movementCasting.m_boneWeights.push_back( ReadMovementCastBoneWeight( *child, bones, m_id ) );
	}
}

//-----------------------------------------------------------------------------------------------
void CharacterDefinition::LoadWeaponDefsFromXmlElement( XmlElement const* element )
{
	m_weaponDefs.clear();

	while ( element )
	{
		std::string const weaponId = ParseXmlAttribute( *element, "id", "" );

		GUARANTEE_OR_DIE( !weaponId.empty(), Stringf( "Character '%s' contains a Weapon without an id", m_id.c_str() ) );

		EquipmentDefinition const& weaponDefinition = EquipmentDefinition::GetDefinitionById( weaponId );

		m_weaponDefs.push_back( &weaponDefinition );
		element = element->NextSiblingElement( "Weapon" );
	}
}

//-----------------------------------------------------------------------------------------------
void CharacterDefinition::InitializeDefinitions( AbilityAssetLibrary const& abilityAssets, CharacterAssetLibrary const& characterAssets )
{
	std::vector< std::unique_ptr< CharacterDefinition > > candidates;
	std::set< std::string > characterIds;
	for ( CharacterAssetEntry const& asset : characterAssets.GetAssets() )
	{
		XmlDocument assetDocument;
		XmlResult const assetResult = assetDocument.Parse( asset.m_definitionXml.c_str(), asset.m_definitionXml.size() );
		XmlElement const* element = assetDocument.RootElement();
		GUARANTEE_OR_DIE( assetResult == XML_SUCCESS && element && std::string( element->Name() ) == "CharacterDefinition" &&
			!element->NextSiblingElement() && ParseXmlAttribute( *element, "id", "" ) == asset.m_characterId,
			Stringf( "Invalid CharacterDefinition in asset '%s'", asset.m_path.c_str() ) );
		AppendCharacterDefinition( *element, abilityAssets, asset.m_assetId, asset.m_path, candidates, characterIds );
	}

	std::vector< CharacterDefinition* > definitions;
	definitions.reserve( candidates.size() );
	for ( auto const& candidate : candidates ) definitions.push_back( candidate.get() );
	s_definitions.swap( definitions );
	for ( auto& candidate : candidates ) candidate.release();
	for ( CharacterDefinition* previous : definitions ) delete previous;
}

CharacterDefinition const& CharacterDefinition::GetDefinitionById( std::string const& id )
{
	for ( CharacterDefinition const* definition : s_definitions )
	{
		if ( definition && definition->m_id == id )
		{
			return *definition;
		}
	}

	ERROR_AND_DIE( Stringf( "CharacterDefinition '%s' was not found", id.c_str() ) );
}

void CharacterDefinition::ClearDefinitions()
{
	for ( CharacterDefinition* definition : s_definitions )
	{
		delete definition;
	}

	s_definitions.clear();
}

//-----------------------------------------------------------------------------------------------
void CharacterDefinition::LoadLocomotionFromXmlElement( XmlElement const& element )
{
	m_locomotion = {};
	XmlElement const* settings = element.FirstChildElement( "Locomotion" );
	if ( !settings )
	{
		return;
	}
	GUARANTEE_OR_DIE( !settings->NextSiblingElement( "Locomotion" ), Stringf( "Character '%s' has duplicate Locomotion settings", m_id.c_str() ) );
	for ( auto const* attribute = settings->FirstAttribute(); attribute; attribute = attribute->Next() )
	{
		std::string_view const name = attribute->Name();
		GUARANTEE_OR_DIE( name == "state" || name == "blendSeconds", Stringf( "Character '%s' Locomotion has unknown attribute '%s'", m_id.c_str(), attribute->Name() ) );
	}

	m_locomotion.m_stateId = ParseXmlAttribute( *settings, "state", "" );
	std::string const& stateId = m_locomotion.m_stateId;
	int const index = m_animationGraphDef->GetAnimationStateDefinitionIndexById( stateId );
	GUARANTEE_OR_DIE( stateId.find_first_not_of( " \t\r\n" ) != std::string::npos && index >= 0 && m_animationGraphDef->m_animationStateDefs[ index ].m_isLoop &&
		HasInPlaceSequence( *m_animationSetDef, stateId ), Stringf( "Character '%s' Locomotion state '%s' requires a registered looping in-place animation", m_id.c_str(), stateId.c_str() ) );
	GUARANTEE_OR_DIE( m_movementCasting.m_locomotionSequenceId.empty() || m_movementCasting.m_locomotionSequenceId == stateId,
		Stringf( "Character '%s' Locomotion state must match MovementCasting locomotion", m_id.c_str() ) );
	m_locomotion.m_blendSeconds = ReadAnimationSettingNumber( *settings, "blendSeconds", m_locomotion.m_blendSeconds, 1.f, m_id );

	std::array< std::string_view, 4 > const directions{ "Forward", "Backward", "Left", "Right" };
	std::set< std::string > sequences;
	for ( auto const* node = settings->FirstChild(); node; node = node->NextSibling() )
	{
		if ( node->ToComment() )
		{
			continue;
		}
		XmlElement const* child = node->ToElement();
		GUARANTEE_OR_DIE( child && std::string_view( child->Name() ) == "Animation" && !child->FirstChild(),
			Stringf( "Character '%s' Locomotion only accepts empty Animation entries", m_id.c_str() ) );
		for ( auto const* attribute = child->FirstAttribute(); attribute; attribute = attribute->Next() )
		{
			std::string_view const name = attribute->Name();
			GUARANTEE_OR_DIE( name == "direction" || name == "sequence" || name == "phaseOffset",
				Stringf( "Character '%s' Locomotion Animation has unknown attribute '%s'", m_id.c_str(), attribute->Name() ) );
		}
		std::string const direction = ParseXmlAttribute( *child, "direction", "" );
		auto const match = std::find( directions.begin(), directions.end(), direction );
		GUARANTEE_OR_DIE( match != directions.end(), Stringf( "Character '%s' Locomotion has unknown direction '%s'", m_id.c_str(), direction.c_str() ) );
		LocomotionAnimationSample& sample = m_locomotion.m_samples[ match - directions.begin() ];
		GUARANTEE_OR_DIE( sample.m_sequenceId.empty(), Stringf( "Character '%s' Locomotion repeats direction '%s'", m_id.c_str(), direction.c_str() ) );
		sample.m_sequenceId = ParseXmlAttribute( *child, "sequence", "" );
		GUARANTEE_OR_DIE( sample.m_sequenceId.find_first_not_of( " \t\r\n" ) != std::string::npos && sequences.insert( sample.m_sequenceId ).second &&
			HasInPlaceSequence( *m_animationSetDef, sample.m_sequenceId ), Stringf( "Character '%s' Locomotion direction '%s' requires a distinct registered in-place sequence", m_id.c_str(), direction.c_str() ) );
		sample.m_phaseOffset = ReadAnimationSettingNumber( *child, "phaseOffset", 0.f, 1.f, m_id );
	}
	GUARANTEE_OR_DIE( sequences.size() == directions.size(), Stringf( "Character '%s' Locomotion requires Forward, Backward, Left and Right", m_id.c_str() ) );
}
