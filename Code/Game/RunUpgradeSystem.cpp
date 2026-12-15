#include "Game/RunUpgradeSystem.hpp"

#include "Game/AbilityAssetLibrary.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/Character.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/Game.hpp"
#include "Game/GameTargeting.hpp"
#include "Game/PlayerController.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilitySystemUtils.hpp"
#include "Engine/AbilitySystem/AttributeSet.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/Core/XmlUtils.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <utility>

static GameplayAttribute const HEALTH( "Health" );
static GameplayAttribute const MAX_HEALTH( "MaxHealth" );
static GameplayAttribute const MOVEMENT_SPEED( "MovementSpeed" );
static GameplayAttribute const ATTACK_POWER( "AttackPower" );
static GameplayAttribute const ATTACK_SPEED( "AttackSpeed" );
static GameplayAttribute const CRITICAL_CHANCE( "CriticalChance" );
static GameplayAttribute const CRITICAL_MULTIPLIER( "CriticalMultiplier" );
static GameplayAttribute const LIFE_STEAL( "LifeSteal" );
static GameplayAttribute const COOLDOWN_REDUCTION( "CooldownReduction" );

static GameplayEffectDefinition const* FindUpgradeEffect( std::string const& effectId )
{
	GameplayEffectDefinition const* result = nullptr;
	for ( GameplayEffectDefinition const* effect : GameplayEffectDefinition::s_definitions )
	{
		if ( effect && effect->m_id == effectId )
		{
			if ( result ) return nullptr;
			result = effect;
		}
	}
	return result;
}

static GameplayEffectDefinition const* FindOnHitEffect( std::string const& effectId )
{
	GameplayEffectDefinition const* effect = FindUpgradeEffect( effectId );
	if ( !effect || effect->m_durationPolicy != GameplayEffectDurationPolicy::Duration ||
		!std::isfinite( effect->m_durationSeconds ) || effect->m_durationSeconds <= 0.f ||
		!std::isfinite( effect->m_periodSeconds ) ||
		( effect->m_periodSeconds != 0.f && ( effect->m_periodSeconds < 0.01f || effect->m_periodSeconds > effect->m_durationSeconds ) ) )
	{
		return nullptr;
	}
	return effect;
}

static GameplayEffectDefinition const* FindSelfUpgradeEffect( std::string const& effectId )
{
	if ( effectId.empty() ) return nullptr;
	GameplayEffectDefinition const* effect = FindUpgradeEffect( effectId );
	if ( !effect || effect->m_durationPolicy != GameplayEffectDurationPolicy::Infinite ||
		effect->m_durationSeconds != 0.f || effect->m_periodSeconds != 0.f || !effect->m_grantedTag.IsValid() )
	{
		return nullptr;
	}
	return effect;
}

static GameplayEffectDefinition const* FindSelfUpgradeDamageEffect( std::string const& effectId )
{
	if ( effectId.empty() ) return nullptr;
	GameplayEffectDefinition const* effect = FindUpgradeEffect( effectId );
	GameplayTagManager& tags = GameplayTagManager::Get();
	if ( !effect || effect->m_durationPolicy != GameplayEffectDurationPolicy::Instant ||
		effect->m_durationSeconds != 0.f || effect->m_periodSeconds != 0.f || effect->m_grantedTag.IsValid() ||
		effect->m_gameplayCueTag.IsValid() || !effect->m_removeGameplayEffectsWithGrantedTags.empty() ||
		!effect->HasEffectTag( tags.RequestTag( "Effect.Damage" ) ) ||
		effect->HasEffectTag( tags.RequestTag( "Effect.CanTriggerOnHit" ) ) || effect->m_modifiers.size() != 1 )
	{
		return nullptr;
	}
	GameplayModifierDefinition const* modifier = effect->m_modifiers.front();
	return modifier && modifier->m_attribute == HEALTH && modifier->m_operation == GameplayModifierOperation::Add &&
		std::isfinite( modifier->m_magnitude ) && modifier->m_magnitude < 0.f ? effect : nullptr;
}

static bool ValidateUpgradeEffect( GameplayEffectDefinition const& effect, GameplayAttribute const& cappedAttribute, std::string& error )
{
	GameplayTag damageTag = GameplayTagManager::Get().RequestTag( "Effect.Damage" );
	if ( effect.m_durationPolicy != GameplayEffectDurationPolicy::Instant || effect.m_durationSeconds != 0.f || effect.m_periodSeconds != 0.f ||
		effect.m_grantedTag.IsValid() || effect.m_gameplayCueTag.IsValid() || !effect.m_removeGameplayEffectsWithGrantedTags.empty() ||
		effect.HasEffectTag( damageTag ) || effect.m_modifiers.empty() )
	{
		error = "Upgrade effect '" + effect.m_id + "' must be instant and attribute-only.";
		return false;
	}

	bool foundHealth = false;
	bool foundCappedAttribute = !cappedAttribute.IsValid();
	for ( GameplayModifierDefinition const* modifier : effect.m_modifiers )
	{
		if ( !modifier || !modifier->m_attribute.IsValid() || modifier->m_operation != GameplayModifierOperation::Add ||
			!std::isfinite( modifier->m_magnitude ) || modifier->m_magnitude <= 0.f )
		{
			error = "Upgrade effect '" + effect.m_id + "' must use finite, positive attribute additions.";
			return false;
		}
		if ( foundHealth && modifier->m_attribute == MAX_HEALTH )
		{
			error = "Upgrade effect '" + effect.m_id + "' must increase MaxHealth before Health.";
			return false;
		}
		foundHealth = foundHealth || modifier->m_attribute == HEALTH;
		foundCappedAttribute = foundCappedAttribute || modifier->m_attribute == cappedAttribute;
	}
	if ( !foundCappedAttribute )
	{
		error = "Upgrade effect '" + effect.m_id + "' must increase the capped attribute.";
		return false;
	}
	return true;
}

static bool HasCatalogText( std::string_view value )
{
	return value.find_first_not_of( " \t\r\n" ) != std::string_view::npos;
}

static bool HasUnexpectedCatalogText( tinyxml2::XMLNode const& parent )
{
	for ( tinyxml2::XMLNode const* node = parent.FirstChild(); node; node = node->NextSibling() )
	{
		if ( node->ToText() && HasCatalogText( node->Value() ) ) return true;
	}
	return false;
}

static ConfiguredAbilityDefinition const* FindUpgradeAbility( GameplayTag const& tag )
{
	if ( !tag.IsValid() ) return nullptr;
	GameplayAbilityDefinition const* result = nullptr;
	for ( GameplayAbilityDefinition const* definition : GameplayAbilityDefinition::s_definitions )
	{
		if ( definition && definition->m_tag == tag )
		{
			if ( result ) return nullptr;
			result = definition;
		}
	}
	return result && result->m_type == "Configured" ? dynamic_cast< ConfiguredAbilityDefinition const* >( result ) : nullptr;
}

static ConfiguredAbilityDefinition const* FindNewAbility( GameplayTag const& tag )
{
	ConfiguredAbilityDefinition const* definition = FindUpgradeAbility( tag );
	return definition && !definition->RequiresDyingSource() ? definition : nullptr;
}

static AbilityBehaviorField const* FindUpgradeField( AbilityParameterUpgrade const& upgrade )
{
	AbilityBehaviorDescriptor const* descriptor = AbilityBehaviorRegistry::Find( upgrade.m_behaviorType );
	if ( !descriptor ) return nullptr;
	for ( AbilityBehaviorField const& field : descriptor->GetFields() )
	{
		if ( field.m_id == upgrade.m_fieldId && !field.m_xmlAttribute.empty() &&
			( field.m_type == AbilityBehaviorFieldType::Float || field.m_type == AbilityBehaviorFieldType::Int ) )
		{
			return &field;
		}
	}
	return nullptr;
}

template < typename T >
static bool ParseCatalogNumber( std::string_view text, T& value )
{
	if ( text.empty() ) return false;
	char const* end = text.data() + text.size();
	auto const parsed = std::from_chars( text.data(), end, value );
	return parsed.ec == std::errc{} && parsed.ptr == end;
}

static void AppendUpgradeNumber( double value, std::string& description )
{
	char magnitude[ std::numeric_limits< double >::max_exponent10 + 8 ];
	auto const formatted = std::to_chars( magnitude, magnitude + sizeof( magnitude ), value, std::chars_format::fixed, 2 );
	description.append( magnitude, formatted.ptr );
}

static void AppendOnHitSummary( double procChance, float durationSeconds, std::string& description, std::string_view effectName = {} )
{
	description += '\n';
	AppendUpgradeNumber( procChance * 100.0, description );
	description += "% ";
	if ( !effectName.empty() )
	{
		description += effectName;
		description += ' ';
	}
	description += "on hit, ";
	AppendUpgradeNumber( durationSeconds, description );
	description += "s.";
}

static void AppendParameterSummary( AbilityBehaviorField const& field, AbilityParameterUpgrade const& upgrade, std::string& description )
{
	description += ' ';
	description += field.m_label;
	bool const adds = upgrade.m_operation == AbilityParameterUpgradeOperation::Add;
	description += adds ? " +" : " x";
	AppendUpgradeNumber( upgrade.m_magnitude, description );
	if ( adds && !field.m_unit.empty() ) description += ' ' + field.m_unit;
	description += '.';
}

//-----------------------------------------------------------------------------------------------
static bool IsAbilityAssetGuid( std::string_view id )
{
	if ( id.size() != 36 ) return false;
	for ( std::size_t index = 0; index < id.size(); ++index )
	{
		char const character = id[index];
		bool const separator = index == 8 || index == 13 || index == 18 || index == 23;
		bool const hex = ( character >= '0' && character <= '9' ) ||
			( character >= 'a' && character <= 'f' ) || ( character >= 'A' && character <= 'F' );
		if ( separator ? character != '-' : !hex ) return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool ResolveUpgradeAbility( XmlElement const& element, AbilityAssetLibrary const& abilityAssets,
	UpgradeOption& option, std::string& abilityTag, std::string& error )
{
	char const* const assetId    = element.Attribute( "abilityAsset" );
	char const* const legacyTag  = element.Attribute( "abilityTag" );
	std::string const prefix     = "Upgrade '" + option.m_upgradeId + "' ";
	if ( assetId && legacyTag )
	{
		error = prefix + "cannot specify both abilityAsset and abilityTag.";
		return false;
	}
	if ( !assetId && !legacyTag )
	{
		error = prefix + "needs an abilityAsset or abilityTag.";
		return false;
	}

	std::string reference;
	if ( assetId )
	{
		reference = "abilityAsset '" + std::string( assetId ) + "'";
		if ( !IsAbilityAssetGuid( assetId ) )
		{
			error = prefix + reference + " must be a non-empty GUID.";
			return false;
		}
		AbilityAssetEntry const* asset = abilityAssets.FindById( assetId );
		if ( !asset )
		{
			error = prefix + "references unknown " + reference + ".";
			return false;
		}
		abilityTag = asset->m_asset.GetAbilityTag();
		reference += " (ability tag '" + abilityTag + "')";
	}
	else
	{
		abilityTag = legacyTag;
		reference = "abilityTag '" + abilityTag + "'";
	}

	GameplayTag const tag = HasCatalogText( abilityTag ) ? GameplayTagManager::Get().RequestTag( abilityTag ) : GameplayTag{};
	bool const unlock = option.m_type == UpgradeType::NewAbility;
	ConfiguredAbilityDefinition const* definition = unlock ? FindNewAbility( tag ) : FindUpgradeAbility( tag );
	if ( !definition )
	{
		error = prefix + reference + ( unlock ? " must name a unique loaded Configured skill outside the death lifecycle."
			: " must name a unique loaded Configured ability." );
		return false;
	}

	option.m_tag = tag;
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAbilityParameterUpgrade( XmlElement const& element, UpgradeOption& option, AbilityParameterUpgrade& upgrade,
	std::size_t& maxPicks, std::string& error )
{
	std::string const prefix = "Upgrade '" + option.m_upgradeId + "' ";
	if ( !ParseCatalogNumber( ParseXmlAttribute( element, "actionIndex", "" ), upgrade.m_actionIndex ) || upgrade.m_actionIndex == 0 ||
		!ParseCatalogNumber( ParseXmlAttribute( element, "maxPicks", "" ), maxPicks ) || maxPicks == 0 )
	{
		error = prefix + "needs a positive action index and pick limit.";
		return false;
	}
	--upgrade.m_actionIndex;
	upgrade.m_behaviorType = ParseXmlAttribute( element, "behaviorType", "" );
	upgrade.m_fieldId = ParseXmlAttribute( element, "fieldId", "" );
	AbilityBehaviorField const* field = FindUpgradeField( upgrade );
	if ( !field )
	{
		error = prefix + "must name a numeric field on a registered behavior.";
		return false;
	}
	std::string const operation = ParseXmlAttribute( element, "operation", "" );
	if ( operation == "Multiply" ) upgrade.m_operation = AbilityParameterUpgradeOperation::Multiply;
	if ( ( operation != "Add" && operation != "Multiply" ) ||
		!ParseCatalogNumber( ParseXmlAttribute( element, "magnitude", "" ), upgrade.m_magnitude ) || !std::isfinite( upgrade.m_magnitude ) ||
		upgrade.m_magnitude <= ( operation == "Add" ? 0.0 : 1.0 ) )
	{
		error = prefix + "needs a positive Add or a Multiply greater than one.";
		return false;
	}
	if ( field->m_type == AbilityBehaviorFieldType::Int && operation == "Add" && std::trunc( upgrade.m_magnitude ) != upgrade.m_magnitude )
	{
		error = prefix + "needs an integral addition for an integer field.";
		return false;
	}
	AppendParameterSummary( *field, upgrade, option.m_description );
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsAllowedUpgradeField( std::string_view field, UpgradeType type )
{
	if ( field == "id" || field == "type" || field == "title" || field == "description" || field == "icon" || field == "weight" ) return true;
	if ( field == "abilityAsset" || field == "abilityTag" ) return type == UpgradeType::Ability || type == UpgradeType::NewAbility;
	if ( type == UpgradeType::NewAbility ) return field == "elementTag";
	if ( type == UpgradeType::OnHitEffect )
	{
		return field == "effect" || field == "requiredElementTag" || field == "procChance" || field == "procCooldownSeconds" || field == "maxPicks";
	}
	if ( type == UpgradeType::SelfEffect )
	{
		return field == "effect" || field == "requiredElementTag" || field == "damageEffect" || field == "onHitEffect" ||
			field == "procChance" || field == "procCooldownSeconds" || field == "maxPicks";
	}
	if ( type == UpgradeType::OnKillEffect )
	{
		return field == "effect" || field == "requiredUpgradeId" || field == "requiredTargetTag" ||
			field == "radius" || field == "maxTargets" || field == "maxPicks";
	}
	if ( type == UpgradeType::Attribute || type == UpgradeType::Survival )
	{
		return field == "effect" || field == "maxPicks" || field == "requiresPositiveAttribute" ||
			field == "cappedAttribute" || field == "maxAttributeValue";
	}
	return type == UpgradeType::Ability && ( field == "actionIndex" || field == "behaviorType" || field == "fieldId" ||
		field == "operation" || field == "magnitude" || field == "maxPicks" );
}

static GameplayTag RequestUpgradeElementTag( std::string const& name )
{
	constexpr std::string_view prefix = "Element.";
	if ( name.size() <= prefix.size() || name.compare( 0, prefix.size(), prefix ) != 0 ) return {};
	return GameplayTagManager::Get().RequestTag( name );
}

bool RunUpgradeSystem::ReadSelfEffectUpgrade( XmlElement const& element, CatalogEntry& entry, std::string& error )
{
	UpgradeOption& option = entry.m_option;
	std::string const prefix = "Upgrade '" + option.m_upgradeId + "' ";
	entry.m_effectId = ParseXmlAttribute( element, "effect", "" );
	GameplayEffectDefinition const* selfEffect = FindSelfUpgradeEffect( entry.m_effectId );
	if ( !HasCatalogText( entry.m_effectId ) || !selfEffect )
	{
		error = prefix + "needs a unique Infinite effect with a granted tag and no duration or period.";
		return false;
	}
	option.m_tag = selfEffect->m_grantedTag;
	if ( char const* requiredElementTag = element.Attribute( "requiredElementTag" ) )
	{
		entry.m_requiredElementTag = RequestUpgradeElementTag( requiredElementTag );
		if ( !entry.m_requiredElementTag.IsValid() )
		{
			error = prefix + "needs a registered Element.* tag for requiredElementTag.";
			return false;
		}
	}
	if ( char const* maxPicks = element.Attribute( "maxPicks" ); maxPicks && !ParseCatalogNumber( maxPicks, entry.m_maxPicks ) )
	{
		error = prefix + "needs a nonnegative integer pick limit.";
		return false;
	}
	if ( char const* damageEffectId = element.Attribute( "damageEffect" ) )
	{
		entry.m_damageEffectId = damageEffectId;
		GameplayEffectDefinition const* damageEffect = FindSelfUpgradeDamageEffect( entry.m_damageEffectId );
		if ( !HasCatalogText( entry.m_damageEffectId ) || !damageEffect )
		{
			error = prefix + "needs damageEffect to name a unique Instant damage effect with one negative Health addition, no on-hit trigger, and no active effect side effects.";
			return false;
		}
		option.m_description += "\n+";
		AppendUpgradeNumber( -damageEffect->m_modifiers.front()->m_magnitude, option.m_description );
		option.m_description += " damage on hit.";
	}

	char const* const onHitEffectId = element.Attribute( "onHitEffect" );
	char const* const procChance = element.Attribute( "procChance" );
	char const* const procCooldown = element.Attribute( "procCooldownSeconds" );
	if ( !onHitEffectId )
	{
		if ( !procChance && !procCooldown ) return true;
		error = prefix + "needs onHitEffect when procChance or procCooldownSeconds is present.";
		return false;
	}
	entry.m_onHitEffectId = onHitEffectId;
	GameplayEffectDefinition const* onHitEffect = FindOnHitEffect( entry.m_onHitEffectId );
	if ( !HasCatalogText( entry.m_onHitEffectId ) || !onHitEffect )
	{
		error = prefix + "needs onHitEffect to name a unique Duration effect with a finite positive duration and a valid period.";
		return false;
	}
	if ( !procChance || !ParseCatalogNumber( procChance, entry.m_procChance ) ||
		!std::isfinite( entry.m_procChance ) || entry.m_procChance < 0.0 || entry.m_procChance > 1.0 )
	{
		error = prefix + "needs a finite procChance from 0 to 1 with onHitEffect.";
		return false;
	}
	if ( !procCooldown || !ParseCatalogNumber( procCooldown, entry.m_procCooldownSeconds ) ||
		!std::isfinite( entry.m_procCooldownSeconds ) || entry.m_procCooldownSeconds < 0.0 )
	{
		error = prefix + "needs finite nonnegative procCooldownSeconds with onHitEffect.";
		return false;
	}
	AppendOnHitSummary( entry.m_procChance, onHitEffect->m_durationSeconds, option.m_description, onHitEffect->m_id );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool RunUpgradeSystem::Initialize( std::string const& filePath, AbilityAssetLibrary const& abilityAssets, std::string& error )
{
	XmlDocument document;
	if ( document.LoadFile( filePath.c_str() ) != XML_SUCCESS )
	{
		error = "Could not load upgrade catalog '" + filePath + "'.";
		return false;
	}

	XmlElement const* root = document.RootElement();
	if ( !root || std::string_view( root->Name() ) != "Upgrades" || root->NextSiblingElement() ||
		HasUnexpectedCatalogText( document ) || HasUnexpectedCatalogText( *root ) )
	{
		error = "Upgrade catalog needs a single Upgrades root.";
		return false;
	}

	double repeatCategoryMultiplier = 1.0;
	for ( tinyxml2::XMLAttribute const* field = root->FirstAttribute(); field; field = field->Next() )
	{
		if ( std::string_view( field->Name() ) != "repeatCategoryMultiplier" )
		{
			error = "Upgrades root cannot use field '" + std::string( field->Name() ) + "'.";
			return false;
		}
		if ( !ParseCatalogNumber( field->Value(), repeatCategoryMultiplier ) || !std::isfinite( repeatCategoryMultiplier ) ||
			repeatCategoryMultiplier <= 0.0 || repeatCategoryMultiplier > 1.0 )
		{
			error = "Upgrades root needs a finite repeatCategoryMultiplier greater than 0 and at most 1.";
			return false;
		}
	}

	std::vector< CatalogEntry > catalog;
	std::set< std::string > ids;
	std::set< GameplayTag > newAbilities;
	std::set< GameplayTag > newAbilityElements;
	std::set< std::string > onHitEffectIds;
	std::set< std::string > selfEffectIds;
	for ( XmlElement const* element = root->FirstChildElement(); element; element = element->NextSiblingElement() )
	{
		if ( std::string_view( element->Name() ) != "Upgrade" || element->FirstChildElement() || HasUnexpectedCatalogText( *element ) )
		{
			error = "Upgrade catalog contains an invalid entry.";
			return false;
		}

		CatalogEntry entry;
		UpgradeOption& option = entry.m_option;
		option.m_upgradeId = ParseXmlAttribute( *element, "id", "" );
		option.m_title = ParseXmlAttribute( *element, "title", "" );
		option.m_description = ParseXmlAttribute( *element, "description", "" );
		option.m_iconPath = ParseXmlAttribute( *element, "icon", "" );
		if ( !HasCatalogText( option.m_upgradeId ) || !HasCatalogText( option.m_title ) || !HasCatalogText( option.m_description ) ||
			!HasCatalogText( option.m_iconPath ) )
		{
			error = "Upgrade entries need an ID, title, description, and icon.";
			return false;
		}
		if ( !ids.insert( option.m_upgradeId ).second )
		{
			error = "Duplicate upgrade ID '" + option.m_upgradeId + "'.";
			return false;
		}

		std::string type = ParseXmlAttribute( *element, "type", "" );
		if ( type == "Attribute" )
		{
			option.m_type = UpgradeType::Attribute;
		}
		else if ( type == "Survival" )
		{
			option.m_type = UpgradeType::Survival;
		}
		else if ( type == "Ability" )
		{
			option.m_type = UpgradeType::Ability;
		}
		else if ( type == "NewAbility" )
		{
			option.m_type = UpgradeType::NewAbility;
		}
		else if ( type == "OnHitEffect" )
		{
			option.m_type = UpgradeType::OnHitEffect;
		}
		else if ( type == "SelfEffect" )
		{
			option.m_type = UpgradeType::SelfEffect;
		}
		else if ( type == "OnKillEffect" )
		{
			option.m_type = UpgradeType::OnKillEffect;
		}
		else
		{
			error = "Unknown type for upgrade '" + option.m_upgradeId + "'.";
			return false;
		}

		for ( tinyxml2::XMLAttribute const* field = element->FirstAttribute(); field; field = field->Next() )
		{
			if ( !IsAllowedUpgradeField( field->Name(), option.m_type ) )
			{
				error = "Upgrade '" + option.m_upgradeId + "' cannot use field '" + field->Name() + "'.";
				return false;
			}
		}
		char const* const weight = element->Attribute( "weight" );
		if ( weight && ( !ParseCatalogNumber( weight, entry.m_weight ) || !std::isfinite( entry.m_weight ) || entry.m_weight <= 0.0 ) )
		{
			error = "Upgrade '" + option.m_upgradeId + "' needs a finite weight greater than 0.";
			return false;
		}
		std::string abilityTag;
		if ( ( option.m_type == UpgradeType::NewAbility || option.m_type == UpgradeType::Ability ) &&
			!ResolveUpgradeAbility( *element, abilityAssets, option, abilityTag, error ) )
		{
			return false;
		}
		if ( option.m_type == UpgradeType::NewAbility )
		{
			if ( !newAbilities.insert( option.m_tag ).second )
			{
				error = "Duplicate new skill tag '" + abilityTag + "' on upgrade '" + option.m_upgradeId + "'.";
				return false;
			}
			if ( char const* elementTag = element->Attribute( "elementTag" ) )
			{
				entry.m_elementTag = RequestUpgradeElementTag( elementTag );
				if ( !entry.m_elementTag.IsValid() )
				{
					error = "Upgrade '" + option.m_upgradeId + "' needs a registered Element.* tag for elementTag.";
					return false;
				}
				newAbilityElements.insert( entry.m_elementTag );
			}
		}
		else if ( option.m_type == UpgradeType::Ability )
		{
			if ( !ReadAbilityParameterUpgrade( *element, option, entry.m_parameterUpgrade, entry.m_maxPicks, error ) ) return false;
		}
		else if ( option.m_type == UpgradeType::SelfEffect )
		{
			if ( !ReadSelfEffectUpgrade( *element, entry, error ) ) return false;
			if ( !selfEffectIds.insert( entry.m_effectId ).second )
			{
				error = "Duplicate SelfEffect effect '" + entry.m_effectId + "'.";
				return false;
			}
		}
		else if ( option.m_type == UpgradeType::OnHitEffect )
		{
			std::string const prefix = "Upgrade '" + option.m_upgradeId + "' ";
			entry.m_effectId = ParseXmlAttribute( *element, "effect", "" );
			if ( !HasCatalogText( entry.m_effectId ) || !FindOnHitEffect( entry.m_effectId ) )
			{
				error = prefix + "needs a unique Duration effect with a finite positive duration and either no period or a period from 0.01 seconds to its duration.";
				return false;
			}
			if ( !onHitEffectIds.insert( entry.m_effectId ).second )
			{
				error = "Duplicate OnHitEffect effect '" + entry.m_effectId + "'.";
				return false;
			}
			entry.m_requiredElementTag = RequestUpgradeElementTag( ParseXmlAttribute( *element, "requiredElementTag", "" ) );
			if ( !entry.m_requiredElementTag.IsValid() )
			{
				error = prefix + "needs a registered Element.* tag for requiredElementTag.";
				return false;
			}
			if ( !ParseCatalogNumber( ParseXmlAttribute( *element, "procChance", "" ), entry.m_procChance ) ||
				!std::isfinite( entry.m_procChance ) || entry.m_procChance < 0.0 || entry.m_procChance > 1.0 )
			{
				error = prefix + "needs a finite procChance from 0 to 1.";
				return false;
			}
			if ( !ParseCatalogNumber( ParseXmlAttribute( *element, "procCooldownSeconds", "" ), entry.m_procCooldownSeconds ) ||
				!std::isfinite( entry.m_procCooldownSeconds ) || entry.m_procCooldownSeconds < 0.0 )
			{
				error = prefix + "needs finite nonnegative procCooldownSeconds.";
				return false;
			}
			entry.m_maxPicks = 1;
			char const* const maxPicks = element->Attribute( "maxPicks" );
			if ( maxPicks && ( !ParseCatalogNumber( maxPicks, entry.m_maxPicks ) || entry.m_maxPicks != 1 ) )
			{
				error = prefix + "needs maxPicks of 1.";
				return false;
			}
		}
		else if ( option.m_type == UpgradeType::OnKillEffect )
		{
			std::string const prefix = "Upgrade '" + option.m_upgradeId + "' ";
			entry.m_effectId = ParseXmlAttribute( *element, "effect", "" );
			if ( !HasCatalogText( entry.m_effectId ) || !FindOnHitEffect( entry.m_effectId ) )
			{
				error = prefix + "needs a unique Duration effect with a finite positive duration and either no period or a period from 0.01 seconds to its duration.";
				return false;
			}
			entry.m_requiredUpgradeId = ParseXmlAttribute( *element, "requiredUpgradeId", "" );
			entry.m_requiredTargetTag = GameplayTagManager::Get().RequestTag( ParseXmlAttribute( *element, "requiredTargetTag", "" ) );
			if ( !entry.m_requiredTargetTag.IsValid() )
			{
				error = prefix + "needs a registered tag for requiredTargetTag.";
				return false;
			}
			if ( !ParseCatalogNumber( ParseXmlAttribute( *element, "radius", "" ), entry.m_radius ) ||
				!std::isfinite( entry.m_radius ) || entry.m_radius <= 0.0 )
			{
				error = prefix + "needs a finite positive radius.";
				return false;
			}
			if ( !ParseCatalogNumber( ParseXmlAttribute( *element, "maxTargets", "" ), entry.m_maxTargets ) ||
				entry.m_maxTargets < 1 || entry.m_maxTargets > 32 )
			{
				error = prefix + "needs an integer maxTargets from 1 to 32.";
				return false;
			}
			if ( !ParseCatalogNumber( ParseXmlAttribute( *element, "maxPicks", "" ), entry.m_maxPicks ) || entry.m_maxPicks != 1 )
			{
				error = prefix + "needs maxPicks of 1.";
				return false;
			}
			option.m_description += '\n';
			AppendUpgradeNumber( entry.m_radius, option.m_description );
			option.m_description += "m, ";
			AppendUpgradeNumber( static_cast< double >( entry.m_maxTargets ), option.m_description );
			option.m_description += " targets.";
		}
		else
		{
			std::string const prefix = "Upgrade '" + option.m_upgradeId + "' ";
			entry.m_effectId = ParseXmlAttribute( *element, "effect", "" );
			if ( !HasCatalogText( entry.m_effectId ) )
			{
				error = prefix + "needs an effect.";
				return false;
			}
			GameplayEffectDefinition const* definition = FindUpgradeEffect( entry.m_effectId );
			if ( !definition )
			{
				error = prefix + "needs a unique effect named '" + entry.m_effectId + "'.";
				return false;
			}
			char const* const maxPicks = element->Attribute( "maxPicks" );
			if ( maxPicks && !ParseCatalogNumber( maxPicks, entry.m_maxPicks ) )
			{
				error = prefix + "needs a nonnegative integer pick limit.";
				return false;
			}
			char const* const requiresPositive = element->Attribute( "requiresPositiveAttribute" );
			if ( requiresPositive )
			{
				if ( !HasCatalogText( requiresPositive ) )
				{
					error = prefix + "needs a name for its required attribute.";
					return false;
				}
				entry.m_requiresPositiveAttribute = GameplayAttribute( requiresPositive );
			}
			char const* const cappedAttribute = element->Attribute( "cappedAttribute" );
			char const* const maxAttributeValue = element->Attribute( "maxAttributeValue" );
			if ( ( cappedAttribute == nullptr ) != ( maxAttributeValue == nullptr ) ||
				( cappedAttribute && ( !HasCatalogText( cappedAttribute ) || !ParseCatalogNumber( maxAttributeValue, entry.m_maxAttributeValue ) ||
					!std::isfinite( entry.m_maxAttributeValue ) ) ) )
			{
				error = prefix + "needs both a capped attribute and a finite maximum base value.";
				return false;
			}
			if ( cappedAttribute ) entry.m_cappedAttribute = GameplayAttribute( cappedAttribute );
			if ( !ValidateUpgradeEffect( *definition, entry.m_cappedAttribute, error ) ) return false;
		}

		catalog.push_back( std::move( entry ) );
	}

	if ( catalog.empty() )
	{
		error = "Upgrade catalog contains no upgrades.";
		return false;
	}
	std::map< std::string_view, std::string_view > prerequisites;
	for ( CatalogEntry const& entry : catalog )
	{
		if ( entry.m_requiredElementTag.IsValid() && newAbilityElements.find( entry.m_requiredElementTag ) == newAbilityElements.end() )
		{
			error = "Upgrade '" + entry.m_option.m_upgradeId + "' needs a NewAbility upgrade for its requiredElementTag.";
			return false;
		}
		if ( entry.m_option.m_type == UpgradeType::OnKillEffect )
		{
			std::string const& id = entry.m_option.m_upgradeId;
			if ( id == entry.m_requiredUpgradeId || ids.find( entry.m_requiredUpgradeId ) == ids.end() )
			{
				error = "Upgrade '" + id + "' needs an existing, different upgrade for requiredUpgradeId.";
				return false;
			}
			prerequisites.emplace( id, entry.m_requiredUpgradeId );
		}
	}
	for ( auto const& [id, requiredId] : prerequisites )
	{
		std::size_t depth = 0;
		for ( auto link = prerequisites.find( requiredId ); link != prerequisites.end(); link = prerequisites.find( link->second ) )
		{
			if ( ++depth >= prerequisites.size() )
			{
				error = "Upgrade '" + std::string( id ) + "' has a cyclic requiredUpgradeId.";
				return false;
			}
		}
	}

	m_acquiredUpgradeIndices.reserve( catalog.size() );
	m_catalog = std::move( catalog );
	m_acquiredUpgradeIndices.clear();
	++m_catalogGeneration;
	m_repeatCategoryMultiplier = repeatCategoryMultiplier;
	m_lastCooldownPruneTime = 0.0;
	error.clear();
	return true;
}

static std::string_view GetUpgradeAttributeLabel( GameplayAttribute const& attribute )
{
	if ( attribute == HEALTH ) return "health";
	if ( attribute == MAX_HEALTH ) return "max health";
	if ( attribute == MOVEMENT_SPEED ) return "movement speed";
	if ( attribute == ATTACK_POWER ) return "attack power";
	if ( attribute == ATTACK_SPEED ) return "attack speed";
	if ( attribute == CRITICAL_CHANCE ) return "critical chance";
	if ( attribute == CRITICAL_MULTIPLIER ) return "critical multiplier";
	if ( attribute == LIFE_STEAL ) return "life steal";
	if ( attribute == COOLDOWN_REDUCTION ) return "cooldown reduction";
	return attribute.GetName();
}

RunUpgradeSystem::CatalogEntry* RunUpgradeSystem::FindEntry( std::string const& id )
{
	for ( CatalogEntry& entry : m_catalog )
	{
		if ( entry.m_option.m_upgradeId == id ) return &entry;
	}
	return nullptr;
}

RunUpgradeSystem::CatalogEntry const* RunUpgradeSystem::FindAcquiredEntry( std::string const& id ) const
{
	for ( std::size_t index : m_acquiredUpgradeIndices )
	{
		CatalogEntry const& entry = m_catalog[ index ];
		if ( entry.m_option.m_upgradeId == id && entry.m_pickCount > 0 ) return &entry;
	}
	return nullptr;
}

void RunUpgradeSystem::RecordUpgrade( CatalogEntry& entry )
{
	if ( entry.m_pickCount == 0 )
	{
		m_acquiredUpgradeIndices.push_back( static_cast< std::size_t >( &entry - m_catalog.data() ) );
	}
	++entry.m_pickCount;
}

bool RunUpgradeSystem::HasAcquiredElementSkill( GameplayTag const& elementTag ) const
{
	for ( std::size_t index : m_acquiredUpgradeIndices )
	{
		CatalogEntry const& entry = m_catalog[ index ];
		if ( entry.m_option.m_type == UpgradeType::NewAbility && entry.m_pickCount > 0 && entry.m_elementTag == elementTag ) return true;
	}
	return false;
}

bool RunUpgradeSystem::HasAcquiredSelfEffect( std::string const& effectId ) const
{
	for ( std::size_t index : m_acquiredUpgradeIndices )
	{
		CatalogEntry const& entry = m_catalog[ index ];
		if ( entry.m_option.m_type == UpgradeType::SelfEffect && entry.m_pickCount > 0 && entry.m_effectId == effectId ) return true;
	}
	return false;
}

GameplayEffectDefinition const* RunUpgradeSystem::FindEligibleOnHitEffect( CatalogEntry const& entry, std::string& error ) const
{
	if ( entry.m_pickCount >= entry.m_maxPicks )
	{
		error = "This upgrade has reached its limit for this run.";
		return nullptr;
	}
	if ( !HasAcquiredElementSkill( entry.m_requiredElementTag ) )
	{
		error = "Learn a skill of this element through an upgrade first.";
		return nullptr;
	}
	GameplayEffectDefinition const* effect = FindOnHitEffect( entry.m_effectId );
	if ( !effect ) error = "This upgrade's effect is unavailable.";
	return effect;
}

GameplayEffectDefinition const* RunUpgradeSystem::FindEligibleOnKillEffect( CatalogEntry const& entry, std::string& error )
{
	if ( entry.m_pickCount >= entry.m_maxPicks )
	{
		error = "This upgrade has reached its limit for this run.";
		return nullptr;
	}
	CatalogEntry const* prerequisite = FindEntry( entry.m_requiredUpgradeId );
	if ( !prerequisite )
	{
		error = "This upgrade's prerequisite is unavailable.";
		return nullptr;
	}
	if ( prerequisite->m_pickCount == 0 )
	{
		error = "Purchase " + prerequisite->m_option.m_title + " first.";
		return nullptr;
	}
	GameplayEffectDefinition const* effect = FindOnHitEffect( entry.m_effectId );
	if ( !effect ) error = "This upgrade's effect is unavailable.";
	return effect;
}

GameplayAbility_Configured* RunUpgradeSystem::FindEligibleAbility( CatalogEntry const& entry, AbilitySystemComponent const& target,
	std::vector< GameplayTag > const& equippedAbilities, std::string& error ) const
{
	if ( entry.m_pickCount >= entry.m_maxPicks )
	{
		error = "This upgrade has reached its limit for this run.";
		return nullptr;
	}
	GameplayTag const& tag = entry.m_option.m_tag;
	if ( std::find( equippedAbilities.begin(), equippedAbilities.end(), tag ) == equippedAbilities.end() )
	{
		error = "The skill for this upgrade is no longer equipped.";
		return nullptr;
	}
	ConfiguredAbilityDefinition const* definition = FindUpgradeAbility( tag );
	if ( !definition )
	{
		error = "The skill for this upgrade is unavailable.";
		return nullptr;
	}

	GameplayAbility_Configured* result = nullptr;
	for ( GameplayAbilitySpec const& spec : target.m_grantedAbilitySpecs )
	{
		GameplayAbility* instance = spec.m_instance;
		if ( spec.m_definition != definition && ( !instance || ( instance->m_definition != definition && instance->m_tag != tag ) ) ) continue;
		auto* configured = dynamic_cast< GameplayAbility_Configured* >( instance );
		if ( result || !configured || spec.m_definition != definition || configured->m_definition != definition ||
			configured->m_tag != tag || configured->m_ownerASC != &target )
		{
			error = "The equipped skill does not match the player's granted skill.";
			return nullptr;
		}
		result = configured;
	}
	if ( !result ) error = "The equipped skill has not been granted to the player.";
	return result;
}

static bool IsFiniteAttribute( AttributeData const& value )
{
	return std::isfinite( value.m_baseValue ) && std::isfinite( value.m_currentValue );
}

static AbilitySystemComponent* GetRegisteredUpgradeASC( Game const& game, Character const* character )
{
	if ( !character || character->m_game != &game || game.GetActorByHandle( character->m_handle ) != character )
	{
		return nullptr;
	}
	AbilitySystemComponent* asc = character->GetAbilitySystemComponent();
	return asc && character->GetComponentByClass< AbilitySystemComponent >() == asc &&
		asc->GetOwner() == character && asc->m_attributeSet ? asc : nullptr;
}

static AbilitySystemComponent* GetLiveUpgradeTarget( PlayerController const& player, std::string& error )
{
	Character* character = dynamic_cast< Character* >( player.GetPossessedActor() );
	AbilitySystemComponent* target = player.m_game ? GetRegisteredUpgradeASC( *player.m_game, character ) : nullptr;
	if ( !target || character->m_controller != &player )
	{
		error = "The player is unavailable.";
		return nullptr;
	}
	auto const& attributes = target->m_attributeSet->m_attributes;
	auto const health = attributes.find( HEALTH );
	auto const maxHealth = attributes.find( MAX_HEALTH );
	if ( health == attributes.end() || maxHealth == attributes.end() || !IsFiniteAttribute( health->second ) || !IsFiniteAttribute( maxHealth->second ) )
	{
		error = "The player's health is unavailable.";
		return nullptr;
	}
	GameplayTag const deadTag = GameplayTagManager::Get().RequestTag( "State.Dead" );
	if ( character->IsDead() || character->HasStartedDeath() || target->HasTag( deadTag ) ||
		health->second.m_currentValue <= 0.f || maxHealth->second.m_currentValue <= 0.f )
	{
		error = "The player must be alive to take an upgrade.";
		return nullptr;
	}
	return target;
}

static std::vector< GameplayTag > GetEquippedAbilityTags( PlayerController const& player )
{
	std::vector< GameplayTag > equippedAbilities;
	for ( PlayerAbilityBinding const& binding : player.GetAbilityBindings() )
	{
		if ( binding.m_abilityTag.IsValid() ) equippedAbilities.push_back( binding.m_abilityTag );
	}
	return equippedAbilities;
}

static bool PredictCurrentValue( AbilitySystemComponent const& target, GameplayAttribute const& attribute, float baseValue, float& currentValue )
{
	currentValue = baseValue;
	for ( GameplayEffect const& effect : target.GetActiveGameplayEffects() )
	{
		if ( !effect.m_definition ) return false;
		if ( effect.m_definition->m_periodSeconds > 0.f || effect.m_stackCount <= 0 ) continue;

		for ( GameplayModifierDefinition const* modifier : effect.m_definition->m_modifiers )
		{
			if ( !modifier || modifier->m_attribute != attribute ) continue;
			if ( !std::isfinite( modifier->m_magnitude ) || ( modifier->m_operation == GameplayModifierOperation::Divide && modifier->m_magnitude == 0.f ) ) return false;

			for ( int stackIndex = 0; stackIndex < effect.m_stackCount; ++stackIndex )
			{
				currentValue = AbilitySystemUtils::ExecuteModifierOnBaseValue( currentValue, modifier->m_magnitude, modifier->m_operation );
				if ( !std::isfinite( currentValue ) ) return false;
			}
		}
	}
	return true;
}

static bool FindCappedHealth( AbilitySystemComponent const& target, float startingBase, float maxHealth, AttributeData& health )
{
	if ( health.m_currentValue <= maxHealth ) return true;

	float lowerBase = startingBase;
	float upperBase = health.m_baseValue;
	float lowerCurrent = 0.f;
	if ( !PredictCurrentValue( target, HEALTH, lowerBase, lowerCurrent ) || lowerCurrent > maxHealth ) return false;

	while ( lowerBase < upperBase )
	{
		float middleBase = static_cast< float >( ( static_cast< double >( lowerBase ) + upperBase ) * 0.5 );
		if ( middleBase == lowerBase || middleBase == upperBase ) break;

		float middleCurrent = 0.f;
		if ( !PredictCurrentValue( target, HEALTH, middleBase, middleCurrent ) ) return false;
		if ( middleCurrent > maxHealth )
		{
			upperBase = middleBase;
		}
		else
		{
			lowerBase = middleBase;
			lowerCurrent = middleCurrent;
		}
	}
	health = { lowerBase, lowerCurrent };
	return true;
}

static bool CanApplyUpgradeTags( GameplayEffectDefinition const& definition, AbilitySystemComponent const& target )
{
	for ( GameplayTag const& tag : definition.m_applicationRequiredTags )
	{
		if ( !tag.IsValid() || !target.HasTag( tag ) ) return false;
	}
	for ( GameplayTag const& tag : definition.m_applicationBlockedTags )
	{
		if ( !tag.IsValid() || target.HasTag( tag ) ) return false;
	}
	return true;
}

static bool HasActiveSelfUpgradeEffect( AbilitySystemComponent const& target, GameplayEffectDefinition const& definition )
{
	if ( !target.HasTag( definition.m_grantedTag ) ) return false;
	for ( GameplayEffect const& effect : target.GetActiveGameplayEffects() )
	{
		if ( effect.m_definition == &definition && effect.m_sourceASC == &target && effect.m_targetASC == &target && effect.m_stackCount > 0 ) return true;
	}
	return false;
}

static void RemoveInterruptedSelfEffect( Game const& game, ActorHandle actorHandle, AbilitySystemComponent const* expectedTarget,
	GameplayEffectDefinition const* definition, GameplayTag const& grantedTag )
{
	Character const* character = dynamic_cast< Character const* >( game.GetActorByHandle( actorHandle ) );
	AbilitySystemComponent* target = GetRegisteredUpgradeASC( game, character );
	if ( !target || target != expectedTarget ) return;

	bool foundAttempt = false;
	for ( GameplayEffect const& effect : target->GetActiveGameplayEffects() )
	{
		if ( !effect.m_definition ) return;
		if ( effect.m_definition->m_grantedTag != grantedTag && effect.m_tag != grantedTag ) continue;
		if ( foundAttempt || effect.m_definition != definition || effect.m_sourceASC != target || effect.m_targetASC != target ) return;
		foundAttempt = true;
	}
	if ( foundAttempt ) target->RemoveActiveGameplayEffectsWithGrantedTag( grantedTag );
}

GameplayEffectDefinition const* RunUpgradeSystem::FindEligibleSelfEffect( CatalogEntry const& entry, AbilitySystemComponent const& target, std::string& error ) const
{
	if ( entry.m_maxPicks != 0 && entry.m_pickCount >= entry.m_maxPicks )
	{
		error = "This upgrade has reached its limit for this run.";
		return nullptr;
	}
	if ( entry.m_requiredElementTag.IsValid() && !HasAcquiredElementSkill( entry.m_requiredElementTag ) )
	{
		error = "Learn a skill of this element through an upgrade first.";
		return nullptr;
	}
	GameplayEffectDefinition const* effect = FindSelfUpgradeEffect( entry.m_effectId );
	if ( !effect )
	{
		error = "This upgrade's self effect is unavailable.";
		return nullptr;
	}
	if ( HasActiveSelfUpgradeEffect( target, *effect ) )
	{
		error = "This upgrade is already active.";
		return nullptr;
	}
	if ( !CanApplyUpgradeTags( *effect, target ) )
	{
		error = "This upgrade's self effect cannot be applied right now.";
		return nullptr;
	}
	return effect;
}

bool RunUpgradeSystem::ApplySelfEffectUpgrade( CatalogEntry& entry, AbilitySystemComponent& target, PlayerController const& player, std::string& error )
{
	GameplayEffectDefinition const* effect = FindEligibleSelfEffect( entry, target, error );
	if ( !effect ) return false;

	Game const& game = *player.m_game;
	ActorHandle const actorHandle = player.m_actorHandle;
	AbilitySystemComponent const* const originalTarget = &target;
	std::size_t const catalogGeneration = m_catalogGeneration;
	std::size_t const entryIndex = static_cast< std::size_t >( &entry - m_catalog.data() );
	std::size_t const pickCount = entry.m_pickCount;
	std::string const effectId = entry.m_effectId;
	GameplayTag const grantedTag = effect->m_grantedTag;
	target.ApplyGameplayEffectToSelf( GameplayEffect( *effect ) );

	bool const catalogChanged = m_catalogGeneration != catalogGeneration;
	bool const newerPick = catalogChanged ? HasAcquiredSelfEffect( effectId ) : m_catalog[ entryIndex ].m_pickCount != pickCount;
	GameplayEffectDefinition const* currentEffect = FindSelfUpgradeEffect( effectId );
	bool const effectStillLoaded = currentEffect && currentEffect == effect;
	if ( !catalogChanged && !newerPick && effectStillLoaded && player.m_game == &game && player.m_actorHandle == actorHandle &&
		GetLiveUpgradeTarget( player, error ) == originalTarget && HasActiveSelfUpgradeEffect( *originalTarget, *currentEffect ) )
	{
		RecordUpgrade( m_catalog[ entryIndex ] );
		error.clear();
		return true;
	}

	if ( !newerPick && effectStillLoaded ) RemoveInterruptedSelfEffect( game, actorHandle, originalTarget, currentEffect, grantedTag );
	error = catalogChanged ? "The upgrade catalog changed while applying this upgrade." : "The upgrade's self effect did not become active.";
	return false;
}

static Character const* GetLiveOnHitCharacter( AbilitySystemComponent const& asc )
{
	Character const* character = dynamic_cast< Character const* >( asc.GetOwner() );
	if ( !character || !character->m_game || !character->m_handle.IsValid() ||
		character->m_game->GetActorByHandle( character->m_handle ) != character ||
		character->GetAbilitySystemComponent() != &asc || character->GetComponentByClass< AbilitySystemComponent >() != &asc ||
		!asc.m_attributeSet || character->IsDead() || character->HasStartedDeath() ||
		asc.HasTag( GameplayTagManager::Get().RequestTag( "State.Dead" ) ) )
	{
		return nullptr;
	}
	auto const& attributes = asc.m_attributeSet->m_attributes;
	auto const health = attributes.find( HEALTH );
	return health != attributes.end() && IsFiniteAttribute( health->second ) && health->second.m_currentValue > 0.f ? character : nullptr;
}

static bool AreEligibleOnHitCharacters( Character const* source, Character const* target, AbilitySystemComponent const& sourceASC )
{
	if ( !source || !target || source->m_game != target->m_game ) return false;
	Game const& game = *source->m_game;
	return source == game.m_playerCharacer && game.m_playerController && game.m_playerController->GetPossessedActor() == source &&
		sourceASC.HasTag( GameplayTagManager::Get().RequestTag( "Faction.Player" ) ) && GameTargeting::AreEnemies( *source, *target );
}

static bool AreOnHitCharactersStillEligible( Game const& game, ActorHandle sourceHandle, ActorHandle targetHandle,
	AbilitySystemComponent const* sourceASC, AbilitySystemComponent const* targetASC )
{
	Character const* source = dynamic_cast< Character const* >( game.GetActorByHandle( sourceHandle ) );
	Character const* target = dynamic_cast< Character const* >( game.GetActorByHandle( targetHandle ) );
	return GetRegisteredUpgradeASC( game, source ) == sourceASC && GetRegisteredUpgradeASC( game, target ) == targetASC &&
		GetLiveOnHitCharacter( *sourceASC ) == source && GetLiveOnHitCharacter( *targetASC ) == target &&
		sourceASC->m_attributeSet != targetASC->m_attributeSet && AreEligibleOnHitCharacters( source, target, *sourceASC );
}

GameplayEffectDefinition const* RunUpgradeSystem::PrepareOnHitProc( CatalogEntry& entry, AbilitySystemComponent const& target,
	unsigned int targetHandle, double timeSeconds, bool pruneCooldowns )
{
	if ( entry.m_procChance == 0.0 ) return nullptr;
	auto& lastProcTimes = entry.m_lastProcTimeByTarget;
	if ( pruneCooldowns )
	{
		for ( auto it = lastProcTimes.begin(); it != lastProcTimes.end(); )
		{
			if ( timeSeconds - it->second >= entry.m_procCooldownSeconds )
			{
				it = lastProcTimes.erase( it );
			}
			else
			{
				++it;
			}
		}
	}
	auto const lastProc = lastProcTimes.find( targetHandle );
	if ( lastProc != lastProcTimes.end() && timeSeconds - lastProc->second < entry.m_procCooldownSeconds ) return nullptr;
	std::string const& effectId = entry.m_option.m_type == UpgradeType::SelfEffect ? entry.m_onHitEffectId : entry.m_effectId;
	GameplayEffectDefinition const* effect = FindOnHitEffect( effectId );
	if ( !effect || !CanApplyUpgradeTags( *effect, target ) ) return nullptr;
	std::uniform_real_distribution< double > roll( 0.0, 1.0 );
	if ( entry.m_procChance < 1.0 && roll( m_procRandom ) >= entry.m_procChance ) return nullptr;
	if ( entry.m_procCooldownSeconds > 0.0 ) lastProcTimes.insert_or_assign( targetHandle, timeSeconds );
	return effect;
}

void RunUpgradeSystem::ApplyOnHitEffects( AbilitySystemComponent& source, AbilitySystemComponent& target, double timeSeconds )
{
	if ( &source == &target || source.m_attributeSet == target.m_attributeSet || !std::isfinite( timeSeconds ) || timeSeconds < 0.0 ) return;
	Character const* sourceCharacter = GetLiveOnHitCharacter( source );
	Character const* targetCharacter = GetLiveOnHitCharacter( target );
	if ( !AreEligibleOnHitCharacters( sourceCharacter, targetCharacter, source ) ) return;

	Game const& game = *sourceCharacter->m_game;
	ActorHandle const sourceHandle = sourceCharacter->m_handle;
	ActorHandle const targetHandle = targetCharacter->m_handle;
	AbilitySystemComponent const* const expectedSource = &source;
	AbilitySystemComponent const* const expectedTarget = &target;
	std::size_t const catalogGeneration = m_catalogGeneration;
	bool const pruneCooldowns = timeSeconds - m_lastCooldownPruneTime >= 1.0;
	if ( pruneCooldowns ) m_lastCooldownPruneTime = timeSeconds;

	std::vector< std::size_t > hitUpgradeIndices;
	for ( std::size_t index : m_acquiredUpgradeIndices )
	{
		CatalogEntry const& entry = m_catalog[ index ];
		if ( entry.m_option.m_type == UpgradeType::OnHitEffect )
		{
			if ( entry.m_procChance > 0.0 ) hitUpgradeIndices.push_back( index );
		}
		else if ( entry.m_option.m_type == UpgradeType::SelfEffect && ( !entry.m_damageEffectId.empty() || !entry.m_onHitEffectId.empty() ) )
		{
			GameplayEffectDefinition const* effect = FindSelfUpgradeEffect( entry.m_effectId );
			if ( effect && HasActiveSelfUpgradeEffect( source, *effect ) ) hitUpgradeIndices.push_back( index );
		}
	}

	for ( std::size_t index : hitUpgradeIndices )
	{
		if ( m_catalog[ index ].m_option.m_type == UpgradeType::SelfEffect )
		{
			GameplayEffectDefinition const* selfEffect = FindSelfUpgradeEffect( m_catalog[ index ].m_effectId );
			if ( !selfEffect || !HasActiveSelfUpgradeEffect( source, *selfEffect ) ) continue;

			GameplayEffectDefinition const* damageEffect = FindSelfUpgradeDamageEffect( m_catalog[ index ].m_damageEffectId );
			if ( damageEffect && CanApplyUpgradeTags( *damageEffect, target ) )
			{
				source.ApplyGameplayEffectToTarget( GameplayEffect( *damageEffect ), &target );
				if ( m_catalogGeneration != catalogGeneration || !AreOnHitCharactersStillEligible( game, sourceHandle, targetHandle, expectedSource, expectedTarget ) ) return;
				GameplayEffectDefinition const* currentEffect = FindSelfUpgradeEffect( m_catalog[ index ].m_effectId );
				if ( !currentEffect || currentEffect != selfEffect || !HasActiveSelfUpgradeEffect( source, *currentEffect ) ) continue;
			}
		}
		GameplayEffectDefinition const* effect = PrepareOnHitProc( m_catalog[ index ], target, targetHandle.GetData(), timeSeconds, pruneCooldowns );
		if ( !effect ) continue;
		source.ApplyGameplayEffectToTarget( GameplayEffect( *effect ), &target );
		if ( m_catalogGeneration != catalogGeneration || !AreOnHitCharactersStillEligible( game, sourceHandle, targetHandle, expectedSource, expectedTarget ) ) return;
	}
}

struct OnKillEffectCandidate
{
	ActorHandle m_handle;
	AbilitySystemComponent const* m_asc;
	double m_distanceSquared;

	bool operator<( OnKillEffectCandidate const& other ) const
	{
		if ( m_distanceSquared != other.m_distanceSquared ) return m_distanceSquared < other.m_distanceSquared;
		return m_handle.GetData() < other.m_handle.GetData();
	}
};

struct PendingOnKillEffect
{
	std::string m_effectId;
	std::string m_requiredUpgradeId;
	GameplayTag m_requiredTargetTag;
	double m_radiusSquared;
	std::size_t m_maxTargets;
	GameplayEffectDefinition const* m_effect;
	std::vector< OnKillEffectCandidate > m_candidates;
};

static Character const* FindOnKillPlayer( Game const& game, ActorHandle const& sourceHandle )
{
	Character const* source = dynamic_cast< Character const* >( game.GetActorByHandle( sourceHandle ) );
	if ( !source || source != game.m_playerCharacer || !game.m_playerController ||
		game.m_playerController->GetPossessedActor() != source )
	{
		return nullptr;
	}
	AbilitySystemComponent const* asc = GetRegisteredUpgradeASC( game, source );
	return asc && GetLiveOnHitCharacter( *asc ) && asc->HasTag( GameplayTagManager::Get().RequestTag( "Faction.Player" ) ) ? source : nullptr;
}

static AbilitySystemComponent* FindOnKillTargetASC( Game const& game, Character const& source, Character const* target,
	GameplayTag const& requiredTargetTag, GameplayEffectDefinition const& effect )
{
	AbilitySystemComponent* asc = GetRegisteredUpgradeASC( game, target );
	if ( !asc || !GetLiveOnHitCharacter( *asc ) || !GameTargeting::AreEnemies( source, *target ) ||
		asc->HasTag( requiredTargetTag ) || ( effect.m_grantedTag.IsValid() && asc->HasTag( effect.m_grantedTag ) ) ||
		!CanApplyUpgradeTags( effect, *asc ) )
	{
		return nullptr;
	}
	return asc;
}

static double GetOnKillDistanceSquared( Vec3 const& position, Vec2 const& center )
{
	double const x = static_cast< double >( position.x ) - center.x;
	double const y = static_cast< double >( position.y ) - center.y;
	return x * x + y * y;
}

void RunUpgradeSystem::ApplyOnKillEffects( Game& game, ActorHandle sourceHandle, ActorHandle victimHandle )
{
	std::vector< PendingOnKillEffect > pendingEffects;
	AbilitySystemComponent const* expectedSourceASC = nullptr;
	Vec2 center;
	{
		Character const* source = FindOnKillPlayer( game, sourceHandle );
		Character const* victim = dynamic_cast< Character const* >( game.GetActorByHandle( victimHandle ) );
		AbilitySystemComponent const* victimASC = GetRegisteredUpgradeASC( game, victim );
		if ( !source || !victimASC || victim->IsDead() || victim->HasStartedDeath() || !GameTargeting::AreEnemies( *source, *victim ) )
		{
			return;
		}
		auto const& attributes = victimASC->m_attributeSet->m_attributes;
		auto const health = attributes.find( HEALTH );
		if ( health == attributes.end() || !std::isfinite( health->second.m_currentValue ) || health->second.m_currentValue > 0.f ||
			victimASC->HasTag( GameplayTagManager::Get().RequestTag( "State.Dead" ) ) )
		{
			return;
		}

		expectedSourceASC = source->GetAbilitySystemComponent();
		center = Vec2( victim->m_position.x, victim->m_position.y );
		for ( std::size_t index : m_acquiredUpgradeIndices )
		{
			CatalogEntry const& entry = m_catalog[ index ];
			if ( entry.m_option.m_type != UpgradeType::OnKillEffect || !victimASC->HasTag( entry.m_requiredTargetTag ) ||
				!FindAcquiredEntry( entry.m_requiredUpgradeId ) )
			{
				continue;
			}
			GameplayEffectDefinition const* effect = FindOnHitEffect( entry.m_effectId );
			if ( !effect ) continue;

			PendingOnKillEffect pending{ entry.m_effectId, entry.m_requiredUpgradeId, entry.m_requiredTargetTag,
				entry.m_radius * entry.m_radius, entry.m_maxTargets, effect, {} };
			for ( Actor const* actor : game.m_actors )
			{
				if ( actor == source || actor == victim ) continue;
				Character const* target = dynamic_cast< Character const* >( actor );
				if ( !target ) continue;
				double const distanceSquared = GetOnKillDistanceSquared( target->m_position, center );
				if ( !std::isfinite( distanceSquared ) || distanceSquared > pending.m_radiusSquared ) continue;
				AbilitySystemComponent const* targetASC = FindOnKillTargetASC( game, *source, target, pending.m_requiredTargetTag, *effect );
				if ( targetASC ) pending.m_candidates.push_back( { target->m_handle, targetASC, distanceSquared } );
			}
			std::sort( pending.m_candidates.begin(), pending.m_candidates.end() );
			pendingEffects.push_back( std::move( pending ) );
		}
	}

	std::size_t const catalogGeneration = m_catalogGeneration;
	for ( PendingOnKillEffect const& pending : pendingEffects )
	{
		std::size_t applied = 0;
		for ( OnKillEffectCandidate const& candidate : pending.m_candidates )
		{
			if ( applied >= pending.m_maxTargets ) break;
			if ( m_catalogGeneration != catalogGeneration ) return;
			Character const* source = FindOnKillPlayer( game, sourceHandle );
			if ( !source || source->GetAbilitySystemComponent() != expectedSourceASC ) return;

			GameplayEffectDefinition const* effect = FindOnHitEffect( pending.m_effectId );
			if ( !effect || effect != pending.m_effect || !FindAcquiredEntry( pending.m_requiredUpgradeId ) ) break;

			Character const* target = dynamic_cast< Character const* >( game.GetActorByHandle( candidate.m_handle ) );
			AbilitySystemComponent* targetASC = FindOnKillTargetASC( game, *source, target, pending.m_requiredTargetTag, *effect );
			if ( !targetASC || targetASC != candidate.m_asc ) continue;
			double const distanceSquared = GetOnKillDistanceSquared( target->m_position, center );
			if ( !std::isfinite( distanceSquared ) || distanceSquared > pending.m_radiusSquared ) continue;

			source->GetAbilitySystemComponent()->ApplyGameplayEffectToTarget( GameplayEffect( *effect ), targetASC );
			++applied;
		}
	}
}

struct AttributeUpgradeValues
{
	AttributeData m_original;
	AttributeData m_predicted;
};

struct PreparedAttributeUpgrade
{
	GameplayEffectDefinition const* m_effect = nullptr;
	std::map< GameplayAttribute, AttributeUpgradeValues > m_attributes;
	AttributeData m_cappedHealth;
};

static std::string_view GetUpgradePreviewLabel( GameplayAttribute const& attribute )
{
	if ( attribute == HEALTH ) return "HP";
	if ( attribute == MAX_HEALTH ) return "Max HP";
	if ( attribute == MOVEMENT_SPEED ) return "Speed";
	if ( attribute == ATTACK_POWER ) return "Attack";
	if ( attribute == ATTACK_SPEED ) return "Attack Speed";
	if ( attribute == CRITICAL_CHANCE ) return "Crit%";
	if ( attribute == CRITICAL_MULTIPLIER ) return "Crit";
	if ( attribute == LIFE_STEAL ) return "Steal";
	if ( attribute == COOLDOWN_REDUCTION ) return "CDR";
	return attribute.GetName();
}

static void AppendUpgradeAttributeValue( GameplayAttribute const& attribute, double value, std::string& description, std::string_view percentSuffix = "%" )
{
	bool const isFractionalPercentage = attribute == CRITICAL_CHANCE || attribute == LIFE_STEAL || attribute == COOLDOWN_REDUCTION;
	AppendUpgradeNumber( isFractionalPercentage ? value * 100.0 : value, description );
	if ( isFractionalPercentage || attribute == ATTACK_SPEED ) description += percentSuffix;
}

static void AppendUpgradeAttributeDelta( GameplayAttribute const& attribute, float before, float after, std::string& description )
{
	double const delta = static_cast< double >( after ) - before;
	if ( delta >= 0.0 ) description += '+';
	AppendUpgradeAttributeValue( attribute, delta, description, "pp" );
}

static void AppendUpgradeHealthPreview( PreparedAttributeUpgrade const& prepared, std::string& description )
{
	float const before = prepared.m_attributes.at( HEALTH ).m_original.m_currentValue;
	float const after = prepared.m_cappedHealth.m_currentValue;
	AttributeUpgradeValues const& maxHealth = prepared.m_attributes.at( MAX_HEALTH );
	AppendUpgradeAttributeValue( HEALTH, before, description );
	description += '/';
	AppendUpgradeAttributeValue( MAX_HEALTH, maxHealth.m_original.m_currentValue, description );
	description += "\n->";
	AppendUpgradeAttributeValue( HEALTH, after, description );
	description += '/';
	AppendUpgradeAttributeValue( MAX_HEALTH, maxHealth.m_predicted.m_currentValue, description );
	description += '\n';
	AppendUpgradeAttributeDelta( HEALTH, before, after, description );
	description += " HP";
}

static std::string BuildAttributeUpgradePreview( PreparedAttributeUpgrade const& prepared, GameplayAttribute const& cappedAttribute, float maxAttributeValue )
{
	bool modifiesHealth = false;
	for ( GameplayModifierDefinition const* modifier : prepared.m_effect->m_modifiers )
	{
		if ( modifier->m_attribute != HEALTH ) continue;
		modifiesHealth = true;
		break;
	}

	std::string description;
	std::set< GameplayAttribute > displayedAttributes;
	for ( GameplayModifierDefinition const* modifier : prepared.m_effect->m_modifiers )
	{
		GameplayAttribute const& attribute = modifier->m_attribute;
		if ( !displayedAttributes.insert( attribute ).second ) continue;
		if ( !description.empty() ) description += '\n';
		if ( attribute == HEALTH || ( attribute == MAX_HEALTH && modifiesHealth ) )
		{
			displayedAttributes.insert( HEALTH );
			AppendUpgradeHealthPreview( prepared, description );
			continue;
		}

		AttributeUpgradeValues const& values = prepared.m_attributes.at( attribute );
		float const before = values.m_original.m_currentValue;
		float const after = values.m_predicted.m_currentValue;
		description += GetUpgradePreviewLabel( attribute );
		description += ' ';
		AppendUpgradeAttributeDelta( attribute, before, after, description );
		description += '\n';
		AppendUpgradeAttributeValue( attribute, before, description );
		description += "->";
		AppendUpgradeAttributeValue( attribute, after, description );
	}
	if ( cappedAttribute.IsValid() )
	{
		description += "\nMax ";
		AppendUpgradeAttributeValue( cappedAttribute, maxAttributeValue, description );
		if ( displayedAttributes.size() > 1 )
		{
			description += ' ';
			description += GetUpgradePreviewLabel( cappedAttribute );
		}
	}
	return description;
}

bool RunUpgradeSystem::PrepareAttributeUpgrade( CatalogEntry const& entry, AbilitySystemComponent const& target, PreparedAttributeUpgrade& prepared, std::string& error )
{
	if ( entry.m_maxPicks != 0 && entry.m_pickCount >= entry.m_maxPicks )
	{
		error = "This upgrade has reached its limit for this run.";
		return false;
	}
	GameplayEffectDefinition const* definition = FindUpgradeEffect( entry.m_effectId );
	if ( !definition )
	{
		error = "This upgrade's effect is unavailable.";
		return false;
	}
	if ( !ValidateUpgradeEffect( *definition, entry.m_cappedAttribute, error ) ) return false;

	if ( !CanApplyUpgradeTags( *definition, target ) )
	{
		error = "This upgrade cannot be applied right now.";
		return false;
	}

	prepared.m_effect = definition;
	auto const& attributes = target.m_attributeSet->m_attributes;
	if ( entry.m_requiresPositiveAttribute.IsValid() )
	{
		auto const required = attributes.find( entry.m_requiresPositiveAttribute );
		if ( required == attributes.end() || !std::isfinite( required->second.m_currentValue ) || required->second.m_currentValue <= 0.f )
		{
			error = "This upgrade requires a positive " + std::string( GetUpgradeAttributeLabel( entry.m_requiresPositiveAttribute ) ) + ".";
			return false;
		}
	}
	AttributeData const& health = attributes.at( HEALTH );
	AttributeData const& maxHealth = attributes.at( MAX_HEALTH );
	auto& values = prepared.m_attributes;
	values.emplace( HEALTH, AttributeUpgradeValues{ health, health } );
	values.emplace( MAX_HEALTH, AttributeUpgradeValues{ maxHealth, maxHealth } );
	bool addsHealth = false;
	bool addsOtherAttributes = false;
	for ( GameplayModifierDefinition const* modifier : definition->m_modifiers )
	{
		GameplayAttribute const& attribute = modifier->m_attribute;
		auto const original = attributes.find( attribute );
		if ( original == attributes.end() || !IsFiniteAttribute( original->second ) )
		{
			error = "An attribute needed by this upgrade is unavailable.";
			return false;
		}
		AttributeData& previous = values.try_emplace( attribute, AttributeUpgradeValues{ original->second, original->second } ).first->second.m_predicted;
		AttributeData next = previous;
		next.m_baseValue = AbilitySystemUtils::ExecuteModifierOnBaseValue( previous.m_baseValue, modifier->m_magnitude, modifier->m_operation );
		if ( !std::isfinite( next.m_baseValue ) || !PredictCurrentValue( target, attribute, next.m_baseValue, next.m_currentValue ) )
		{
			error = "This upgrade would produce an invalid attribute value.";
			return false;
		}
		if ( next.m_baseValue <= previous.m_baseValue || next.m_currentValue < previous.m_currentValue )
		{
			error = "This upgrade would not increase an attribute as intended.";
			return false;
		}
		previous = next;
		addsHealth = addsHealth || attribute == HEALTH;
		addsOtherAttributes = addsOtherAttributes || attribute != HEALTH;
	}

	if ( entry.m_cappedAttribute.IsValid() && values.at( entry.m_cappedAttribute ).m_predicted.m_baseValue > entry.m_maxAttributeValue )
	{
		error = "This upgrade would exceed its attribute cap.";
		return false;
	}

	AttributeData const& predictedHealth = values.at( HEALTH ).m_predicted;
	AttributeData const& predictedMaxHealth = values.at( MAX_HEALTH ).m_predicted;
	AttributeData& cappedHealth = prepared.m_cappedHealth;
	cappedHealth = predictedHealth;
	if ( addsHealth && !addsOtherAttributes && health.m_currentValue >= predictedMaxHealth.m_currentValue )
	{
		error = "Health is already full.";
		return false;
	}
	if ( addsHealth && !FindCappedHealth( target, health.m_baseValue, predictedMaxHealth.m_currentValue, cappedHealth ) )
	{
		error = "The upgrade could not cap Health at MaxHealth.";
		return false;
	}
	if ( !addsOtherAttributes && cappedHealth.m_currentValue <= health.m_currentValue )
	{
		error = "This upgrade would not restore Health.";
		return false;
	}
	return true;
}

enum class UpgradeOfferCategory
{
	NewAbility,
	Build,
	General,
	Count
};

struct UpgradeOfferCandidate
{
	UpgradeOption m_option;
	double m_weight;
};

static bool HasNewAbilityOffer( std::vector< UpgradeOfferCandidate > const& candidates )
{
	for ( UpgradeOfferCandidate const& candidate : candidates )
	{
		if ( candidate.m_option.m_type == UpgradeType::NewAbility ) return true;
	}
	return false;
}

static bool IsExcludedUpgradeOffer( std::vector< UpgradeOption > const& excludedOptions, std::string const& id )
{
	for ( UpgradeOption const& option : excludedOptions )
	{
		if ( option.m_upgradeId == id ) return true;
	}
	return false;
}

static UpgradeOfferCategory GetUpgradeOfferCategory( UpgradeType type )
{
	if ( type == UpgradeType::NewAbility ) return UpgradeOfferCategory::NewAbility;
	if ( type == UpgradeType::Ability || type == UpgradeType::SelfEffect || type == UpgradeType::OnHitEffect ||
		type == UpgradeType::OnKillEffect ) return UpgradeOfferCategory::Build;
	return UpgradeOfferCategory::General;
}

static std::vector< UpgradeOption > SelectUpgradeOptions( std::vector< UpgradeOfferCandidate > candidates, bool selectNewAbilityFirst,
	double repeatCategoryMultiplier, std::mt19937& random )
{
	std::vector< UpgradeOption > options;
	options.reserve( 3 );
	std::array< std::size_t, static_cast< std::size_t >( UpgradeOfferCategory::Count ) > selectedCounts{};
	double const logRepeatMultiplier = std::log( repeatCategoryMultiplier );
	std::vector< std::size_t > candidateIndices;
	std::vector< double > weights;
	candidateIndices.reserve( candidates.size() );
	weights.reserve( candidates.size() );
	while ( options.size() < 3 && !candidates.empty() )
	{
		candidateIndices.clear();
		weights.clear();
		double maxLogWeight = std::numeric_limits< double >::lowest();
		for ( std::size_t index = 0; index < candidates.size(); ++index )
		{
			UpgradeOfferCandidate const& candidate = candidates[ index ];
			UpgradeOfferCategory const category = GetUpgradeOfferCategory( candidate.m_option.m_type );
			if ( selectNewAbilityFirst && category != UpgradeOfferCategory::NewAbility ) continue;
			std::size_t const categoryIndex = static_cast< std::size_t >( category );
			double const logWeight = std::log( candidate.m_weight ) + static_cast< double >( selectedCounts[ categoryIndex ] ) * logRepeatMultiplier;
			if ( logWeight > maxLogWeight ) maxLogWeight = logWeight;
			candidateIndices.push_back( index );
			weights.push_back( logWeight );
		}
		for ( double& weight : weights )
		{
			weight = std::exp( weight - maxLogWeight );
		}

		std::discrete_distribution< std::size_t > chooseCandidate( weights.begin(), weights.end() );
		auto selected = candidates.begin() + candidateIndices[ chooseCandidate( random ) ];
		UpgradeOfferCategory const category = GetUpgradeOfferCategory( selected->m_option.m_type );
		++selectedCounts[ static_cast< std::size_t >( category ) ];
		options.push_back( std::move( selected->m_option ) );
		candidates.erase( selected );
		selectNewAbilityFirst = false;
	}
	std::shuffle( options.begin(), options.end(), random );
	return options;
}

std::vector< UpgradeOfferCandidate > RunUpgradeSystem::CollectEligibleOptions( PlayerController const& player,
	std::vector< UpgradeOption > const& excludedOptions, std::string& error )
{
	error.clear();
	AbilitySystemComponent const* target = GetLiveUpgradeTarget( player, error );
	if ( !target ) return {};

	std::vector< GameplayTag > const equippedAbilities = GetEquippedAbilityTags( player );
	std::vector< UpgradeOfferCandidate > eligible;
	std::string eligibilityError;
	eligible.reserve( m_catalog.size() );
	for ( CatalogEntry const& entry : m_catalog )
	{
		if ( IsExcludedUpgradeOffer( excludedOptions, entry.m_option.m_upgradeId ) ) continue;
		if ( entry.m_option.m_type == UpgradeType::NewAbility )
		{
			ConfiguredAbilityDefinition const* definition = FindNewAbility( entry.m_option.m_tag );
			if ( definition && player.CanLearnAbility( *definition ) )
			{
				eligible.push_back( { entry.m_option, entry.m_weight } );
			}
			continue;
		}
		if ( entry.m_option.m_type == UpgradeType::Ability )
		{
			GameplayAbility_Configured const* instance = FindEligibleAbility( entry, *target, equippedAbilities, eligibilityError );
			if ( instance && instance->CanApplyParameterUpgrade( entry.m_parameterUpgrade, eligibilityError ) )
			{
				eligible.push_back( { entry.m_option, entry.m_weight } );
			}
			continue;
		}
		if ( entry.m_option.m_type == UpgradeType::OnHitEffect )
		{
			GameplayEffectDefinition const* effect = FindEligibleOnHitEffect( entry, eligibilityError );
			if ( effect )
			{
				eligible.push_back( { entry.m_option, entry.m_weight } );
				UpgradeOption& option = eligible.back().m_option;
				AppendOnHitSummary( entry.m_procChance, effect->m_durationSeconds, option.m_description );
			}
			continue;
		}
		if ( entry.m_option.m_type == UpgradeType::SelfEffect )
		{
			if ( FindEligibleSelfEffect( entry, *target, eligibilityError ) ) eligible.push_back( { entry.m_option, entry.m_weight } );
			continue;
		}

		if ( entry.m_option.m_type == UpgradeType::OnKillEffect )
		{
			if ( FindEligibleOnKillEffect( entry, eligibilityError ) ) eligible.push_back( { entry.m_option, entry.m_weight } );
			continue;
		}

		PreparedAttributeUpgrade prepared;
		if ( !PrepareAttributeUpgrade( entry, *target, prepared, eligibilityError ) ) continue;
		eligible.push_back( { entry.m_option, entry.m_weight } );
		UpgradeOption& option = eligible.back().m_option;
		option.m_description = BuildAttributeUpgradePreview( prepared, entry.m_cappedAttribute, entry.m_maxAttributeValue );
	}

	return eligible;
}

std::vector< UpgradeOfferCandidate > RunUpgradeSystem::CollectRerollCandidates( PlayerController const& player,
	std::vector< UpgradeOption > const& currentOptions, bool guaranteeNewAbility, std::string& error )
{
	if ( currentOptions.size() != 3 )
	{
		error = "Three current cards are required.";
		return {};
	}

	std::vector< UpgradeOfferCandidate > candidates = CollectEligibleOptions( player, currentOptions, error );
	if ( !error.empty() ) return {};
	if ( candidates.size() < 3 )
	{
		error = "Fewer than three eligible alternatives.";
		return {};
	}
	if ( guaranteeNewAbility && !HasNewAbilityOffer( candidates ) )
	{
		error = "No eligible alternative skill.";
		return {};
	}
	return candidates;
}

std::vector< UpgradeOption > RunUpgradeSystem::CreateOptions( PlayerController const& player, bool guaranteeNewAbility, std::string& error )
{
	std::vector< UpgradeOfferCandidate > candidates = CollectEligibleOptions( player, {}, error );
	if ( candidates.empty() ) return {};

	bool const selectNewAbilityFirst = guaranteeNewAbility && HasNewAbilityOffer( candidates );
	return SelectUpgradeOptions( std::move( candidates ), selectNewAbilityFirst, m_repeatCategoryMultiplier, m_random );
}

bool RunUpgradeSystem::CanRerollOptions( PlayerController const& player, std::vector< UpgradeOption > const& currentOptions,
	bool guaranteeNewAbility, std::string& error )
{
	return !CollectRerollCandidates( player, currentOptions, guaranteeNewAbility, error ).empty();
}

std::vector< UpgradeOption > RunUpgradeSystem::CreateRerollOptions( PlayerController const& player, std::vector< UpgradeOption > const& currentOptions,
	bool guaranteeNewAbility, std::string& error )
{
	std::vector< UpgradeOfferCandidate > candidates = CollectRerollCandidates( player, currentOptions, guaranteeNewAbility, error );
	if ( candidates.empty() ) return {};

	return SelectUpgradeOptions( std::move( candidates ), guaranteeNewAbility, m_repeatCategoryMultiplier, m_random );
}

static bool ApplyPreparedAttributeUpgrade( PreparedAttributeUpgrade const& prepared, AbilitySystemComponent& target, std::string& error )
{
	target.ApplyGameplayEffectToSelf( GameplayEffect( *prepared.m_effect ) );
	bool appliedAsExpected = true;
	for ( auto const& [attribute, values] : prepared.m_attributes )
	{
		AttributeData const& expected = values.m_predicted;
		if ( target.GetNumericAttributeBase( attribute ) != expected.m_baseValue || target.GetNumericAttribute( attribute ) != expected.m_currentValue )
		{
			appliedAsExpected = false;
			break;
		}
	}
	AttributeData const& predictedHealth = prepared.m_attributes.at( HEALTH ).m_predicted;
	AttributeData const& cappedHealth = prepared.m_cappedHealth;
	if ( appliedAsExpected && cappedHealth.m_baseValue != predictedHealth.m_baseValue )
	{
		target.SetNumericAttributeBase( HEALTH, cappedHealth.m_baseValue );
		appliedAsExpected = target.GetNumericAttribute( HEALTH ) == cappedHealth.m_currentValue;
	}
	if ( !appliedAsExpected )
	{
		for ( auto const& [attribute, values] : prepared.m_attributes )
		{
			target.SetNumericAttributeBase( attribute, values.m_original.m_baseValue );
		}
		error = "The effect did not apply as expected.";
		return false;
	}

	error.clear();
	return true;
}

bool RunUpgradeSystem::ApplyUpgrade( UpgradeOption const& option, PlayerController& player, std::string& error )
{
	CatalogEntry* entry = FindEntry( option.m_upgradeId );
	if ( !entry )
	{
		error = "This upgrade is unavailable.";
		return false;
	}
	AbilitySystemComponent* target = GetLiveUpgradeTarget( player, error );
	if ( !target ) return false;

	if ( entry->m_option.m_type == UpgradeType::NewAbility )
	{
		ConfiguredAbilityDefinition const* definition = FindNewAbility( entry->m_option.m_tag );
		if ( !definition )
		{
			error = "The skill for this upgrade is unavailable.";
			return false;
		}
		if ( !player.LearnAbility( *definition, entry->m_option.m_title, entry->m_option.m_iconPath, error ) ) return false;
	}
	else if ( entry->m_option.m_type == UpgradeType::Ability )
	{
		std::vector< GameplayTag > const equippedAbilities = GetEquippedAbilityTags( player );
		GameplayAbility_Configured* instance = FindEligibleAbility( *entry, *target, equippedAbilities, error );
		if ( !instance || !instance->ApplyParameterUpgrade( entry->m_parameterUpgrade, error ) ) return false;
	}
	else if ( entry->m_option.m_type == UpgradeType::OnHitEffect )
	{
		if ( !FindEligibleOnHitEffect( *entry, error ) ) return false;
		error.clear();
	}
	else if ( entry->m_option.m_type == UpgradeType::SelfEffect )
	{
		return ApplySelfEffectUpgrade( *entry, *target, player, error );
	}
	else if ( entry->m_option.m_type == UpgradeType::OnKillEffect )
	{
		if ( !FindEligibleOnKillEffect( *entry, error ) ) return false;
		error.clear();
	}
	else
	{
		PreparedAttributeUpgrade prepared;
		if ( !PrepareAttributeUpgrade( *entry, *target, prepared, error ) || !ApplyPreparedAttributeUpgrade( prepared, *target, error ) ) return false;
	}

	RecordUpgrade( *entry );
	return true;
}

std::vector< UpgradeOption > RunUpgradeSystem::GetCatalogOptions() const
{
	std::vector< UpgradeOption > options;
	options.reserve( m_catalog.size() );
	for ( CatalogEntry const& entry : m_catalog )
	{
		options.push_back( entry.m_option );
	}
	return options;
}

std::size_t RunUpgradeSystem::GetAcquiredUpgradeCount() const
{
	return m_acquiredUpgradeIndices.size();
}

RunUpgradeSystem::AcquiredUpgradeView RunUpgradeSystem::GetAcquiredUpgrade( std::size_t index ) const
{
	if ( index >= m_acquiredUpgradeIndices.size() ) return {};
	CatalogEntry const& entry = m_catalog [ m_acquiredUpgradeIndices [ index ] ];
	return { &entry.m_option, entry.m_pickCount };
}
