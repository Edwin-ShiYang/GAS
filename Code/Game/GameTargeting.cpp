#include "Game/GameTargeting.hpp"
#include "Game/Character.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

//-----------------------------------------------------------------------------------------------
bool GameTargeting::AreEnemies( Character const& source, Character const& target )
{
	if ( &source == &target )
	{
		return false;
	}

	AbilitySystemComponent const* sourceASC = source.GetAbilitySystemComponent();
	AbilitySystemComponent const* targetASC = target.GetAbilitySystemComponent();

	if ( !sourceASC || !targetASC )
	{
		return false;
	}

	GameplayTagManager& tagManager = GameplayTagManager::Get();

	GameplayTag const playerTag = tagManager.RequestTag( "Faction.Player" );
	GameplayTag const enemyTag = tagManager.RequestTag( "Faction.Enemy" );
	GameplayTag const neutralTag = tagManager.RequestTag( "Faction.Neutral" );

	if ( !playerTag.IsValid() || !enemyTag.IsValid() || !neutralTag.IsValid() )
	{
		return false;
	}

	bool const sourceIsPlayer = sourceASC->HasTag( playerTag );
	bool const sourceIsEnemy = sourceASC->HasTag( enemyTag );
	bool const sourceIsNeutral = sourceASC->HasTag( neutralTag );

	bool const targetIsPlayer = targetASC->HasTag( playerTag );
	bool const targetIsEnemy = targetASC->HasTag( enemyTag );
	bool const targetIsNeutral = targetASC->HasTag( neutralTag );

	if ( sourceIsNeutral || targetIsNeutral )
	{
		return false;
	}

	if ( sourceIsPlayer == sourceIsEnemy || targetIsPlayer == targetIsEnemy )
	{
		return false;
	}

	return ( sourceIsPlayer && targetIsEnemy ) || ( sourceIsEnemy && targetIsPlayer );
}