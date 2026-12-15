#include "Game/WaveManager.hpp"

#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/Game.hpp"
#include "Game/GameCommon.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Math/RandomNumberGenerator.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

//-----------------------------------------------------------------------------------------------
namespace
{
	constexpr double PREPARATION_SECONDS = 3.0;
	constexpr int MAX_ENEMIES_PER_WAVE = 12;
	constexpr std::size_t ENEMY_RULE_COUNT = 7;
	constexpr int MAX_WAVE_RANDOM_WEIGHT = static_cast< int >( ( std::min< std::int64_t > )(
		( std::numeric_limits< int >::max )(), static_cast< std::int64_t >( RAND_MAX ) + 1 ) );

	enum EnemyRole
	{
		ROLE_FRONTLINE,
		ROLE_CLOSE_SUPPORT,
		ROLE_RANGED,
		ROLE_HEAVY,
		ENEMY_ROLE_COUNT
	};

	struct EnemyRule
	{
		char const* m_characterId;
		EnemyRole m_role;
		int m_cost;
		int m_unlockWave;
		int m_weight;
		int m_maxPerWave;
		CharacterDefinition const* m_definition = nullptr;
	};

	using EnemyRules = std::array< EnemyRule, ENEMY_RULE_COUNT >;
	using RoleCounts = std::array< int, ENEMY_ROLE_COUNT >;
	constexpr RoleCounts MIXED_ROLE_CAPS = { MAX_ENEMIES_PER_WAVE, MAX_ENEMIES_PER_WAVE, MAX_ENEMIES_PER_WAVE, MAX_ENEMIES_PER_WAVE };

	struct WaveRoster
	{
		std::int64_t m_remainingBudget;
		int m_spawnedCount = 0;
		std::array< int, ENEMY_RULE_COUNT > m_ruleCounts {};
		RoleCounts m_roleCounts {};
	};

	struct WaveComposition
	{
		RoleCounts m_roleCaps;
		EnemyRole m_coreRole;
		int m_minCore;
	};

	struct WaveCore
	{
		std::size_t m_ruleIndices [ MAX_ENEMIES_PER_WAVE ] {};
		int m_count = 0;
	};

	struct WaveScaling
	{
		double m_healthMultiplier = 1.0;
		double m_attackMultiplier = 1.0;
	};

	template< typename Number >
	Number ReadWaveConfigValue( char const* key, Number defaultValue, Number minimum, Number maximum = ( std::numeric_limits< Number >::max )() )
	{
		std::string const text = g_gameConfigBlackboard.GetValue( key, std::string() );
		std::string_view value( text );
		std::size_t const first = value.find_first_not_of( " \t\r\n\v\f" );
		if ( first == std::string_view::npos )
		{
			return defaultValue;
		}
		value.remove_prefix( first );
		value = value.substr( 0, value.find_last_not_of( " \t\r\n\v\f" ) + 1 );
		Number number {};
		char const* end = value.data() + value.size();
		auto const result = std::from_chars( value.data(), end, number );
		return result.ec == std::errc() && result.ptr == end && std::isfinite( static_cast< double >( number ) ) && number >= minimum && number <= maximum ? number : defaultValue;
	}

	std::int64_t ReadWaveBudget( int wave )
	{
		std::int64_t const initialBudget = ReadWaveConfigValue( "waveInitialBudget", 3, 1 );
		std::int64_t const earlyGrowth = ReadWaveConfigValue( "waveBudgetGrowthPerWave", 2, 0 );
		std::int64_t const lateGrowthStartWave = ReadWaveConfigValue( "waveLateGrowthStartWave", 9, 2 );
		std::int64_t const lateGrowth = ReadWaveConfigValue( "waveLateBudgetGrowthPerWave", 2, 0 );
		std::int64_t const waveNumber = wave;
		std::int64_t const earlySteps = ( std::min )( waveNumber - 1, lateGrowthStartWave - 2 );
		std::int64_t const lateSteps = ( std::max< std::int64_t > )( 0, waveNumber - lateGrowthStartWave + 1 );
		return initialBudget + earlySteps * earlyGrowth + lateSteps * lateGrowth;
	}

	int ReadWaveEnemyCap( char const* key, int defaultValue )
	{
		return ( std::min )( ReadWaveConfigValue( key, defaultValue, 0 ), MAX_ENEMIES_PER_WAVE );
	}

	double GetWaveMultiplier( double steps, double growth, double maximum )
	{
		if ( steps <= 0.0 || growth <= 0.0 || maximum <= 1.0 )
		{
			return 1.0;
		}
		if ( growth >= ( maximum - 1.0 ) / steps )
		{
			return maximum;
		}
		return 1.0 + steps * growth;
	}

	WaveScaling ReadWaveScaling( int wave )
	{
		int const start = ReadWaveConfigValue( "enemyScalingStartWave", 8, 1 );
		double const healthGrowth = ReadWaveConfigValue( "enemyHealthGrowthPerWave", 0.08, 0.0 );
		double const attackGrowth = ReadWaveConfigValue( "enemyAttackGrowthPerWave", 0.04, 0.0 );
		double const maxHealth = ReadWaveConfigValue( "enemyMaxHealthMultiplier", 3.0, 1.0 );
		double const maxAttack = ReadWaveConfigValue( "enemyMaxAttackMultiplier", 2.0, 1.0 );
		double const steps = static_cast< double >( static_cast< std::int64_t >( wave ) - start + 1 );
		return { GetWaveMultiplier( steps, healthGrowth, maxHealth ), GetWaveMultiplier( steps, attackGrowth, maxAttack ) };
	}

	float ScaleWaveAttribute( float base, double multiplier )
	{
		double constexpr maximum = ( std::numeric_limits< float >::max )();
		return multiplier >= maximum / base ? static_cast< float >( maximum ) : static_cast< float >( base * multiplier );
	}

	void ApplyWaveScaling( Character* enemy, WaveScaling const& scaling )
	{
		AbilitySystemComponent* asc = enemy ? enemy->GetAbilitySystemComponent() : nullptr;
		if ( !asc || !asc->m_attributeSet )
		{
			return;
		}
		static GameplayAttribute const maxHealthAttribute( "MaxHealth" );
		static GameplayAttribute const attackAttribute( "AttackPower" );
		if ( scaling.m_healthMultiplier > 1.0 )
		{
			float const maxHealth = asc->GetNumericAttributeBase( maxHealthAttribute );
			float const health = asc->GetNumericAttributeBase( GameAttributes::Health );
			if ( std::isfinite( maxHealth ) && maxHealth > 0.f && std::isfinite( health ) && health > 0.f && health <= maxHealth )
			{
				float const scaledMaxHealth = ScaleWaveAttribute( maxHealth, scaling.m_healthMultiplier );
				double const appliedMultiplier = static_cast< double >( scaledMaxHealth ) / maxHealth;
				float const scaledHealth = ( std::min )( scaledMaxHealth, ScaleWaveAttribute( health, appliedMultiplier ) );
				asc->SetNumericAttributeBase( maxHealthAttribute, scaledMaxHealth );
				asc->SetNumericAttributeBase( GameAttributes::Health, scaledHealth );
			}
		}
		if ( scaling.m_attackMultiplier > 1.0 )
		{
			float const attack = asc->GetNumericAttributeBase( attackAttribute );
			if ( std::isfinite( attack ) && attack > 0.f )
			{
				asc->SetNumericAttributeBase( attackAttribute, ScaleWaveAttribute( attack, scaling.m_attackMultiplier ) );
			}
		}
	}

	bool IsEliteWaveScheduled( int wave )
	{
		int const firstWave = ReadWaveConfigValue( "eliteFirstWave", 10, 0 );
		int const interval = ReadWaveConfigValue( "eliteWaveInterval", 5, 0 );
		return firstWave > 0 && interval > 0 && wave >= firstWave && ( wave - firstWave ) % interval == 0;
	}

	CharacterDefinition const* FindWaveCharacter( std::string_view id, GameplayTag enemyTag, bool elite )
	{
		for ( CharacterDefinition const* definition : CharacterDefinition::s_definitions )
		{
			if ( definition && definition->m_id == id && definition->m_factionTag == enemyTag && definition->m_isElite == elite )
			{
				return definition;
			}
		}
		return nullptr;
	}

	CharacterDefinition const* FindElitePartyMember( char const* key, char const* defaultId, bool elite )
	{
		std::string const id = g_gameConfigBlackboard.GetValue( key, defaultId );
		GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
		return FindWaveCharacter( id, enemyTag, elite );
	}

	bool SpawnEliteWaveParty( Game& game, WaveScaling const& scaling )
	{
		int const eliteCount = ReadWaveEnemyCap( "eliteWaveCharacterCount", 1 );
		int const escortCount = ( std::min )( ReadWaveEnemyCap( "eliteWaveEscortCount", 2 ), MAX_ENEMIES_PER_WAVE - eliteCount );
		if ( eliteCount == 0 )
		{
			return false;
		}
		CharacterDefinition const* elite = FindElitePartyMember( "eliteWaveCharacterId", "EliteGoatDemon", true );
		CharacterDefinition const* escort = escortCount > 0 ? FindElitePartyMember( "eliteWaveEscortId", "Skeleton", false ) : nullptr;
		if ( !elite || ( escortCount > 0 && !escort ) )
		{
			return false;
		}
		for ( int index = 0; index < eliteCount; ++index )
		{
			ApplyWaveScaling( game.SpawnEnemy( *elite ), scaling );
		}
		for ( int index = 0; index < escortCount; ++index )
		{
			ApplyWaveScaling( game.SpawnEnemy( *escort ), scaling );
		}
		return true;
	}

	bool CanSpawnWaveEnemy( EnemyRules const& rules, std::size_t ruleIndex, int wave, WaveRoster const& roster )
	{
		EnemyRule const& rule = rules [ ruleIndex ];
		return rule.m_definition && rule.m_unlockWave <= wave && rule.m_cost <= roster.m_remainingBudget
			&& roster.m_spawnedCount < MAX_ENEMIES_PER_WAVE && roster.m_ruleCounts [ ruleIndex ] < rule.m_maxPerWave;
	}

	void RecordWaveEnemy( EnemyRules const& rules, std::size_t ruleIndex, WaveRoster& roster )
	{
		EnemyRule const& rule = rules [ ruleIndex ];
		roster.m_remainingBudget -= rule.m_cost;
		++roster.m_spawnedCount;
		++roster.m_ruleCounts [ ruleIndex ];
		++roster.m_roleCounts [ rule.m_role ];
	}

	void SpawnWaveEnemy( Game& game, WaveScaling const& scaling, EnemyRules const& rules, std::size_t ruleIndex, WaveRoster& roster )
	{
		ApplyWaveScaling( game.SpawnEnemy( *rules [ ruleIndex ].m_definition ), scaling );
		RecordWaveEnemy( rules, ruleIndex, roster );
	}

	bool PlanWaveCore( EnemyRules const& rules, int wave, WaveRoster roster, WaveComposition const& composition, WaveCore& core )
	{
		for ( std::size_t role = 0; role < composition.m_roleCaps.size(); ++role )
		{
			if ( roster.m_roleCounts [ role ] > composition.m_roleCaps [ role ] )
			{
				return false;
			}
		}

		if ( composition.m_minCore > composition.m_roleCaps [ composition.m_coreRole ] )
		{
			return false;
		}

		while ( roster.m_roleCounts [ composition.m_coreRole ] < composition.m_minCore )
		{
			std::size_t cheapest = rules.size();
			for ( std::size_t ruleIndex = 0; ruleIndex < rules.size(); ++ruleIndex )
			{
				EnemyRule const& rule = rules [ ruleIndex ];
				if ( rule.m_role == composition.m_coreRole && rule.m_weight > 0
					&& CanSpawnWaveEnemy( rules, ruleIndex, wave, roster )
					&& ( cheapest == rules.size() || rule.m_cost < rules [ cheapest ].m_cost ) )
				{
					cheapest = ruleIndex;
				}
			}

			if ( cheapest == rules.size() )
			{
				return false;
			}
			core.m_ruleIndices [ core.m_count++ ] = cheapest;
			RecordWaveEnemy( rules, cheapest, roster );
		}

		return true;
	}

	void FillWave( Game& game, WaveScaling const& scaling, EnemyRules const& rules, int wave, WaveRoster& roster,
		RoleCounts const& roleCaps, RandomNumberGenerator& rng, EnemyRole requiredRole = ENEMY_ROLE_COUNT )
	{
		while ( roster.m_remainingBudget > 0 && roster.m_spawnedCount < MAX_ENEMIES_PER_WAVE )
		{
			int totalWeight = 0;
			std::array< int, ENEMY_RULE_COUNT > weights {};
			for ( std::size_t ruleIndex = 0; ruleIndex < rules.size(); ++ruleIndex )
			{
				EnemyRule const& rule = rules [ ruleIndex ];
				if ( rule.m_weight > 0 && ( requiredRole == ENEMY_ROLE_COUNT || requiredRole == rule.m_role )
					&& roster.m_roleCounts [ rule.m_role ] < roleCaps [ rule.m_role ]
					&& CanSpawnWaveEnemy( rules, ruleIndex, wave, roster ) )
				{
					int const weight = ( std::min )( rule.m_weight, MAX_WAVE_RANDOM_WEIGHT - totalWeight );
					weights [ ruleIndex ] = weight;
					totalWeight += weight;
				}
			}

			if ( totalWeight <= 0 )
			{
				break;
			}

			int selection = rng.RollRandomIntInRange( 0, totalWeight - 1 );
			std::size_t ruleIndex = 0;
			for ( ; ruleIndex < rules.size(); ++ruleIndex )
			{
				if ( selection < weights [ ruleIndex ] )
				{
					break;
				}
				selection -= weights [ ruleIndex ];
			}

			if ( ruleIndex == rules.size() )
			{
				break;
			}
			SpawnWaveEnemy( game, scaling, rules, ruleIndex, roster );
		}
	}
}

//-----------------------------------------------------------------------------------------------
WaveManager::WaveManager( Game* game )
	: m_game( game )
	, m_nextWaveTimer( PREPARATION_SECONDS, game ? game->m_clock : nullptr )
{
	GUARANTEE_OR_DIE( m_game && m_game->m_clock, "WaveManager requires a Game and game clock" );
}

//-----------------------------------------------------------------------------------------------
void WaveManager::Update()
{
	if ( !m_game )
	{
		return;
	}

	if ( m_phase == Phase::Fighting )
	{
		if ( m_game->m_enemies.empty() )
		{
			m_phase = Phase::AwaitingUpgrade;
		}
		return;
	}

	if ( !IsPreparingWave() || !m_game->m_enemies.empty() )
	{
		return;
	}

	if ( m_nextWaveTimer.IsStopped() )
	{
		m_nextWaveTimer.Start();
		return;
	}

	if ( m_nextWaveTimer.HasPeriodElapsed() )
	{
		m_nextWaveTimer.Stop();
		m_phase = Phase::Fighting;
		SpawnNextWave();
	}
}

//-----------------------------------------------------------------------------------------------
void WaveManager::SpawnNextWave()
{
	if ( !m_game )
	{
		return;
	}

	++m_currentWave;

	WaveScaling const scaling = ReadWaveScaling( m_currentWave );
	m_isEliteWave = IsEliteWaveScheduled( m_currentWave ) && SpawnEliteWaveParty( *m_game, scaling );
	m_upgradeChoiceCount = m_isEliteWave ? ReadWaveConfigValue( "eliteWaveUpgradePicks", 2, 1 ) : 1;
	m_rerollReward = m_isEliteWave ? ReadWaveConfigValue( "eliteWaveRerollReward", 1, 0 ) : 0;
	if ( m_isEliteWave )
	{
		return;
	}

	m_waveTheme = Theme::Mixed;
	WaveRoster roster { ReadWaveBudget( m_currentWave ) };
	int constexpr skeletonWeight = 3;
	int constexpr standardWeight = 1;
	int constexpr legacySupportWeight = 4 * standardWeight;
	int constexpr legacyBaseWeight = skeletonWeight + legacySupportWeight;
	EnemyRules rules {{
		{ "Skeleton", ROLE_FRONTLINE, 1, 1, skeletonWeight, MAX_ENEMIES_PER_WAVE },
		{ "HornedDemon", ROLE_CLOSE_SUPPORT, 2, ReadWaveConfigValue( "hornedDemonUnlockWave", 2, 1 ), standardWeight,
			ReadWaveEnemyCap( "hornedDemonMaxPerWave", MAX_ENEMIES_PER_WAVE ) },
		{ "Priest", ROLE_RANGED, 2, ReadWaveConfigValue( "priestUnlockWave", 2, 1 ), standardWeight,
			ReadWaveEnemyCap( "priestMaxPerWave", MAX_ENEMIES_PER_WAVE ) },
		{ "SkeletonArcher", ROLE_RANGED, 2, ReadWaveConfigValue( "skeletonArcherUnlockWave", 3, 1 ), standardWeight,
			ReadWaveEnemyCap( "skeletonArcherMaxPerWave", MAX_ENEMIES_PER_WAVE ) },
		{ "GoatDemon", ROLE_RANGED, 3, ReadWaveConfigValue( "goatDemonUnlockWave", 4, 1 ), standardWeight,
			ReadWaveEnemyCap( "goatDemonMaxPerWave", MAX_ENEMIES_PER_WAVE ) },
		{ "SkeletonHeavy", ROLE_HEAVY, ReadWaveConfigValue( "skeletonHeavyCost", 4, 1 ),
			ReadWaveConfigValue( "skeletonHeavyUnlockWave", 5, 1 ),
			ReadWaveConfigValue( "skeletonHeavyWeight", 1, 0, MAX_WAVE_RANDOM_WEIGHT - legacyBaseWeight ),
			ReadWaveEnemyCap( "skeletonHeavyMaxPerWave", 1 ) },
		{ "Summoner", ROLE_CLOSE_SUPPORT, ReadWaveConfigValue( "summonerCost", 4, 1 ),
			ReadWaveConfigValue( "summonerUnlockWave", 8, 1 ), ReadWaveConfigValue( "summonerWeight", 1, 0 ),
			ReadWaveEnemyCap( "summonerMaxPerWave", 1 ) }
	}};
	GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
	for ( EnemyRule& rule : rules )
	{
		if ( enemyTag.IsValid() )
		{
			rule.m_definition = FindWaveCharacter( rule.m_characterId, enemyTag, false );
		}
	}

	// Introduce each new enemy type when it unlocks.
	for ( std::size_t ruleIndex = 0; ruleIndex < rules.size() && roster.m_spawnedCount < MAX_ENEMIES_PER_WAVE; ++ruleIndex )
	{
		EnemyRule const& rule = rules [ ruleIndex ];
		if ( rule.m_unlockWave != m_currentWave || !CanSpawnWaveEnemy( rules, ruleIndex, m_currentWave, roster ) )
		{
			continue;
		}

		SpawnWaveEnemy( *m_game, scaling, rules, ruleIndex, roster );
	}

	struct ThemeOption
	{
		Theme m_theme;
		int m_weight;
		WaveComposition m_composition;
		WaveCore m_core {};
	};

	int constexpr maxThemeWeight = MAX_WAVE_RANDOM_WEIGHT / 3;
	ThemeOption options [] =
	{
		{ Theme::Melee, ReadWaveConfigValue( "meleeWaveWeight", 3, 0, maxThemeWeight ),
			{ { MAX_ENEMIES_PER_WAVE, MAX_ENEMIES_PER_WAVE, ReadWaveConfigValue( "meleeWaveMaxRanged", 1, 0, MAX_ENEMIES_PER_WAVE ), 0 },
				ROLE_FRONTLINE, ReadWaveConfigValue( "meleeWaveMinSkeletons", 2, 1, MAX_ENEMIES_PER_WAVE ) } },
		{ Theme::Ranged, ReadWaveConfigValue( "rangedWaveWeight", 2, 0, maxThemeWeight ),
			{ { ReadWaveConfigValue( "rangedWaveMaxEscorts", 3, 0, MAX_ENEMIES_PER_WAVE ), 0,
				ReadWaveConfigValue( "rangedWaveMaxRanged", 2, 0, MAX_ENEMIES_PER_WAVE ), 0 },
				ROLE_RANGED, ReadWaveConfigValue( "rangedWaveMinRanged", 1, 1, MAX_ENEMIES_PER_WAVE ) } },
		{ Theme::Heavy, ReadWaveConfigValue( "heavyWaveWeight", 1, 0, maxThemeWeight ),
			{ { ReadWaveConfigValue( "heavyWaveMaxEscorts", 4, 0, MAX_ENEMIES_PER_WAVE ), 0, 0,
				ReadWaveConfigValue( "heavyWaveMaxHeavies", 1, 0, MAX_ENEMIES_PER_WAVE ) },
				ROLE_HEAVY, ReadWaveConfigValue( "heavyWaveMinHeavies", 1, 1, MAX_ENEMIES_PER_WAVE ) } }
	};

	ThemeOption* previousOption = nullptr;
	int totalThemeWeight = 0;
	for ( ThemeOption& option : options )
	{
		if ( option.m_weight == 0 || !PlanWaveCore( rules, m_currentWave, roster, option.m_composition, option.m_core ) )
		{
			option.m_weight = 0;
			continue;
		}

		totalThemeWeight += option.m_weight;
		if ( option.m_theme == m_previousNormalTheme )
		{
			previousOption = &option;
		}
	}
	if ( previousOption && totalThemeWeight > previousOption->m_weight )
	{
		totalThemeWeight -= previousOption->m_weight;
		previousOption->m_weight = 0;
	}

	RandomNumberGenerator rng;
	ThemeOption const* selected = nullptr;
	if ( totalThemeWeight > 0 )
	{
		int selection = rng.RollRandomIntInRange( 0, totalThemeWeight - 1 );
		for ( ThemeOption const& option : options )
		{
			if ( selection < option.m_weight )
			{
				selected = &option;
				break;
			}
			selection -= option.m_weight;
		}
	}

	RoleCounts const& roleCaps = selected ? selected->m_composition.m_roleCaps : MIXED_ROLE_CAPS;
	if ( selected )
	{
		m_waveTheme = selected->m_theme;
		m_previousNormalTheme = m_waveTheme;
		for ( int index = 0; index < selected->m_core.m_count; ++index )
		{
			SpawnWaveEnemy( *m_game, scaling, rules, selected->m_core.m_ruleIndices [ index ], roster );
		}

		if ( m_waveTheme == Theme::Melee )
		{
			rules.front().m_weight = ReadWaveConfigValue( "meleeWaveSkeletonWeight", 6, 1, MAX_WAVE_RANDOM_WEIGHT - legacySupportWeight );
		}
		else if ( m_waveTheme == Theme::Ranged )
		{
			FillWave( *m_game, scaling, rules, m_currentWave, roster, roleCaps, rng, ROLE_RANGED );
		}
	}

	FillWave( *m_game, scaling, rules, m_currentWave, roster, roleCaps, rng );
	GUARANTEE_OR_DIE( roster.m_spawnedCount > 0, "Invalid ordinary wave configuration: no valid, affordable enemy can spawn" );
}

//-----------------------------------------------------------------------------------------------
int WaveManager::GetCurrentWave() const
{
	return m_currentWave;
}

//-----------------------------------------------------------------------------------------------
bool WaveManager::IsPreparingWave() const
{
	return m_phase == Phase::Preparing;
}

//-----------------------------------------------------------------------------------------------
float WaveManager::GetPreparationSecondsRemaining() const
{
	if ( !IsPreparingWave() )
	{
		return 0.f;
	}

	double const remainingSeconds = m_nextWaveTimer.m_period - m_nextWaveTimer.GetElapsedTime();

	return remainingSeconds > 0.0 ? static_cast< float >( remainingSeconds ) : 0.f;
}

bool WaveManager::IsAwaitingUpgrade() const
{
	return m_phase == Phase::AwaitingUpgrade;
}

bool WaveManager::IsEliteWave() const
{
	return !IsPreparingWave() && m_isEliteWave;
}

char const* WaveManager::GetWaveThemeName() const
{
	if ( IsPreparingWave() || m_isEliteWave )
	{
		return "";
	}

	switch ( m_waveTheme )
	{
	case Theme::Melee:
		return "MELEE";
	case Theme::Ranged:
		return "RANGED";
	case Theme::Heavy:
		return "HEAVY";
	case Theme::Mixed:
		return "MIXED";
	}
	return "";
}

int WaveManager::GetUpgradeChoiceCount() const
{
	return m_upgradeChoiceCount;
}

int WaveManager::GetRerollReward() const
{
	return m_rerollReward;
}

bool WaveManager::CompleteUpgrade()
{
	if ( !IsAwaitingUpgrade() )
	{
		return false;
	}

	m_phase = Phase::Preparing;
	m_nextWaveTimer.Start();
	return true;
}
