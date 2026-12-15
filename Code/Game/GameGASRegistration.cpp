#include "Game/GameGASRegistration.hpp"

#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/MeleeAbilityBehavior.hpp"
#include "Game/ProjectileAbilityBehavior.hpp"
#include "Game/AOEAbilityBehavior.hpp"
#include "Game/AOEImpactBehavior.hpp"
#include "Game/BreathAbilityBehavior.hpp"
#include "Game/FacingAbilityBehavior.hpp"
#include "Game/ChargeAbilityBehavior.hpp"
#include "Game/ChainAbilityBehavior.hpp"
#include "Game/SpawnEnemyAbilityBehavior.hpp"
#include "Game/DeathAbilityBehavior.hpp"

#include "Game/GameplayAbility_Configured.hpp"

#include "Game/GameplayCue_Breath.hpp"
#include "Game/GameplayCue_Burning.hpp"
#include "Game/GameplayCue_EnemyBirth.hpp"
#include "Game/GameplayCue_FireAOE.hpp"
#include "Game/GameplayCue_FireProjectile.hpp"
#include "Game/GameplayCue_Frost.hpp"
#include "Game/GameplayCue_FrostAOE.hpp"
#include "Game/GameplayCue_FrostProjectile.hpp"
#include "Game/GameplayCue_HitImpact.hpp"
#include "Game/GameplayCue_LightningAOE.hpp"
#include "Game/GameplayCue_LightningArc.hpp"
#include "Game/GameplayCue_LightningProjectile.hpp"
#include "Game/GameplayCue_PoisonAOE.hpp"
#include "Game/GameplayCue_Poisoned.hpp"
#include "Game/GameplayCue_PoisonProjectile.hpp"
#include "Game/GameplayCue_Shock.hpp"
#include "Game/GameplayCue_WeaponFire.hpp"
#include "Game/GameplayCue_WeaponFrost.hpp"
#include "Game/GameplayCue_WeaponLightning.hpp"
#include "Game/GameplayCue_WeaponPoison.hpp"
#include "Game/GameplayCue_WeaponWind.hpp"
#include "Game/GameplayCue_WindAOE.hpp"
#include "Game/GameplayCue_WindBlade.hpp"
#include "Game/GameplayCue_WindDisplacement.hpp"
#include "Game/GameplayCue_WindProjectile.hpp"

#include "Engine/AbilitySystem/GameplayAbilityRegistry.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"

#include <memory>
#include <string>

namespace GameGAS
{
	void RegisterAbilityTypes()
	{
		GameplayAbilityRegistry::Register<GameplayAbility_Configured, ConfiguredAbilityDefinition>( "Configured" );

		std::string error;
		bool const meleeRegistered = RegisterMeleeAbilityBehavior( error );
		GUARANTEE_OR_DIE( meleeRegistered, error );
		bool const impactAOERegistered = RegisterAOEImpactBehavior( error );
		GUARANTEE_OR_DIE( impactAOERegistered, error );
		bool const projectileRegistered = RegisterProjectileAbilityBehavior( error );
		GUARANTEE_OR_DIE( projectileRegistered, error );
		bool const aoeRegistered = RegisterAOEAbilityBehavior( error );
		GUARANTEE_OR_DIE( aoeRegistered, error );
		bool const breathRegistered = RegisterBreathAbilityBehavior( error );
		GUARANTEE_OR_DIE( breathRegistered, error );
		bool const facingRegistered = RegisterFacingAbilityBehavior( error );
		GUARANTEE_OR_DIE( facingRegistered, error );
		bool const chainRegistered = RegisterChainAbilityBehavior( error );
		GUARANTEE_OR_DIE( chainRegistered, error );
		bool const chargeRegistered = RegisterChargeAbilityBehavior( error );
		GUARANTEE_OR_DIE( chargeRegistered, error );
		bool const spawnEnemyRegistered = RegisterSpawnEnemyAbilityBehavior( error );
		GUARANTEE_OR_DIE( spawnEnemyRegistered, error );
		bool const deathRegistered = RegisterDeathAbilityBehavior( error );
		GUARANTEE_OR_DIE( deathRegistered, error );
	}

	void RegisterGameplayCues()
	{
		GameplayTagManager& tags = GameplayTagManager::Get();
		GameplayCueManager& cues = GameplayCueManager::Get();

		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.HitImpact" ), std::make_unique<GameplayCue_HitImpact>() );
		GameplayTag const criticalImpact = tags.RequestTag( "GameplayCue.VFX.CriticalImpact" );
		if ( criticalImpact.IsValid() )
		{
			cues.RegisterStaticCue( criticalImpact, std::make_unique<GameplayCue_HitImpact>( true ) );
		}
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.FireAOE" ), std::make_unique<GameplayCue_FireAOE>() );
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.PoisonAOE" ), std::make_unique<GameplayCue_PoisonAOE>() );
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.LightningAOE" ), std::make_unique<GameplayCue_LightningAOE>() );
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.LightningArc" ), std::make_unique<GameplayCue_LightningArc>() );
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.WindAOE" ), std::make_unique<GameplayCue_WindAOE>() );
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.FrostAOE" ), std::make_unique<GameplayCue_FrostAOE>() );
		cues.RegisterStaticCue( tags.RequestTag( "GameplayCue.VFX.EnemyBirth" ), std::make_unique<GameplayCue_EnemyBirth>() );

		cues.RegisterActorCue<GameplayCue_Breath>( tags.RequestTag( "GameplayCue.VFX.Breath" ) );
		cues.RegisterActorCue<GameplayCue_FireProjectile>( tags.RequestTag( "GameplayCue.VFX.FireProjectile" ) );
		cues.RegisterActorCue<GameplayCue_PoisonProjectile>( tags.RequestTag( "GameplayCue.VFX.PoisonProjectile" ) );
		cues.RegisterActorCue<GameplayCue_FrostProjectile>( tags.RequestTag( "GameplayCue.VFX.FrostProjectile" ) );
		cues.RegisterActorCue<GameplayCue_LightningProjectile>( tags.RequestTag( "GameplayCue.VFX.LightningProjectile" ) );
		cues.RegisterActorCue<GameplayCue_WindProjectile>( tags.RequestTag( "GameplayCue.VFX.WindProjectile" ) );
		cues.RegisterActorCue<GameplayCue_WindBlade>( tags.RequestTag( "GameplayCue.VFX.WindBlade" ) );

		cues.RegisterActorCue<GameplayCue_Burning>( tags.RequestTag( "GameplayCue.VFX.Burning" ) );
		cues.RegisterActorCue<GameplayCue_Poisoned>( tags.RequestTag( "GameplayCue.VFX.Poisoned" ) );
		cues.RegisterActorCue<GameplayCue_Frost>( tags.RequestTag( "GameplayCue.VFX.Frost" ) );
		cues.RegisterActorCue<GameplayCue_Shock>( tags.RequestTag( "GameplayCue.VFX.Shock" ) );
		cues.RegisterActorCue<GameplayCue_WindDisplacement>( tags.RequestTag( "GameplayCue.VFX.WindDisplacement" ) );

		cues.RegisterActorCue<GameplayCue_WeaponFire>( tags.RequestTag( "GameplayCue.VFX.WeaponFire" ) );
		cues.RegisterActorCue<GameplayCue_WeaponPoison>( tags.RequestTag( "GameplayCue.VFX.WeaponPoison" ) );
		cues.RegisterActorCue<GameplayCue_WeaponLightning>( tags.RequestTag( "GameplayCue.VFX.WeaponLightning" ) );
		cues.RegisterActorCue<GameplayCue_WeaponFrost>( tags.RequestTag( "GameplayCue.VFX.WeaponFrost" ) );
		cues.RegisterActorCue<GameplayCue_WeaponWind>( tags.RequestTag( "GameplayCue.VFX.WeaponWind" ) );
	}
}
