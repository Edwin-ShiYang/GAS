#pragma once

#include "Engine/AbilitySystem/GameplayAttribute.hpp"
#include "Engine/Core/XmlUtils.hpp"
#include "Game/GameplayAbility_Configured.hpp"
#include "Game/UpgradeOption.hpp"

#include <cstddef>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

class AbilityAssetLibrary;
class AbilitySystemComponent;
class Game;
class GameplayEffectDefinition;
class PlayerController;
struct ActorHandle;
struct PreparedAttributeUpgrade;
struct UpgradeOfferCandidate;

class RunUpgradeSystem
{
public:
	struct AcquiredUpgradeView
	{
		UpgradeOption const* m_option = nullptr;
		std::size_t m_pickCount = 0;
	};

	bool Initialize( std::string const& filePath, AbilityAssetLibrary const& abilityAssets, std::string& error );
	std::vector< UpgradeOption > GetCatalogOptions() const;
	std::size_t GetAcquiredUpgradeCount() const;
	AcquiredUpgradeView GetAcquiredUpgrade( std::size_t index ) const;
	std::vector< UpgradeOption > CreateOptions( PlayerController const& player, bool guaranteeNewAbility, std::string& error );
	bool CanRerollOptions( PlayerController const& player, std::vector< UpgradeOption > const& currentOptions, bool guaranteeNewAbility, std::string& error );
	std::vector< UpgradeOption > CreateRerollOptions( PlayerController const& player, std::vector< UpgradeOption > const& currentOptions, bool guaranteeNewAbility, std::string& error );
	bool ApplyUpgrade( UpgradeOption const& option, PlayerController& player, std::string& error );
	void ApplyOnHitEffects( AbilitySystemComponent& source, AbilitySystemComponent& target, double timeSeconds );
	void ApplyOnKillEffects( Game& game, ActorHandle sourceHandle, ActorHandle victimHandle );

private:
	struct CatalogEntry
	{
		UpgradeOption m_option;
		double m_weight = 1.0;
		std::string m_effectId;
		std::string m_damageEffectId;
		std::string m_onHitEffectId;
		GameplayTag m_elementTag;
		GameplayTag m_requiredElementTag;
		std::string m_requiredUpgradeId;
		GameplayTag m_requiredTargetTag;
		double m_radius = 0.0;
		std::size_t m_maxTargets = 0;
		double m_procChance = 0.0;
		double m_procCooldownSeconds = 0.0;
		std::unordered_map< unsigned int, double > m_lastProcTimeByTarget;
		AbilityParameterUpgrade m_parameterUpgrade;
		GameplayAttribute m_requiresPositiveAttribute;
		GameplayAttribute m_cappedAttribute;
		float m_maxAttributeValue = 0.f;
		std::size_t m_maxPicks = 0;
		std::size_t m_pickCount = 0;
	};

	std::vector< UpgradeOfferCandidate > CollectEligibleOptions( PlayerController const& player, std::vector< UpgradeOption > const& excludedOptions, std::string& error );
	std::vector< UpgradeOfferCandidate > CollectRerollCandidates( PlayerController const& player, std::vector< UpgradeOption > const& currentOptions, bool guaranteeNewAbility, std::string& error );
	CatalogEntry* FindEntry( std::string const& id );
	CatalogEntry const* FindAcquiredEntry( std::string const& id ) const;
	void RecordUpgrade( CatalogEntry& entry );
	bool HasAcquiredElementSkill( GameplayTag const& elementTag ) const;
	bool HasAcquiredSelfEffect( std::string const& effectId ) const;
	static bool ReadSelfEffectUpgrade( XmlElement const& element, CatalogEntry& entry, std::string& error );
	GameplayEffectDefinition const* FindEligibleSelfEffect( CatalogEntry const& entry, AbilitySystemComponent const& target, std::string& error ) const;
	bool ApplySelfEffectUpgrade( CatalogEntry& entry, AbilitySystemComponent& target, PlayerController const& player, std::string& error );
	GameplayEffectDefinition const* FindEligibleOnHitEffect( CatalogEntry const& entry, std::string& error ) const;
	GameplayEffectDefinition const* FindEligibleOnKillEffect( CatalogEntry const& entry, std::string& error );
	GameplayEffectDefinition const* PrepareOnHitProc( CatalogEntry& entry, AbilitySystemComponent const& target, unsigned int targetHandle,
		double timeSeconds, bool pruneCooldowns );
	GameplayAbility_Configured* FindEligibleAbility( CatalogEntry const& entry, AbilitySystemComponent const& target, std::vector< GameplayTag > const& equippedAbilities, std::string& error ) const;
	static bool PrepareAttributeUpgrade( CatalogEntry const& entry, AbilitySystemComponent const& target, PreparedAttributeUpgrade& prepared, std::string& error );

	std::vector< CatalogEntry > m_catalog;
	std::vector< std::size_t > m_acquiredUpgradeIndices;
	std::size_t m_catalogGeneration = 0;
	double m_repeatCategoryMultiplier = 1.0;
	std::mt19937 m_random{ std::random_device{}() };
	std::mt19937 m_procRandom{ std::random_device{}() };
	double m_lastCooldownPruneTime = 0.0;
};
