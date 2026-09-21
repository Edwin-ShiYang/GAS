#include "GameplayAbility_Breath.hpp"
#include "Character.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/AbilitySystem/GameplayTask_PlayAnimationAndWait.hpp"
#include "Engine/AbilitySystem/GameplayTask_WaitGameplayEvent.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

//-----------------------------------------------------------------------------------------------
bool GameplayAbility_Breath::ActivateAbility()
{
    if ( !GameplayAbility::ActivateAbility() )
    {
        return false;
    }

    m_isBreathCueActive = false;

    Character* ownerCharacter = dynamic_cast< Character* >( m_ownerASC->m_owner );
    GUARANTEE_OR_DIE( ownerCharacter, "GameplayAbility_Breath owner is not a Character!" );

    SkeletalMeshComponent* skeletalMeshComponent = ownerCharacter->GetComponentByClass< SkeletalMeshComponent >();
    GUARANTEE_OR_DIE( skeletalMeshComponent && skeletalMeshComponent->m_animator, "SkeletalMeshComponent or Animator is not found!" );

    GameplayTag                     breathEventTag = GameplayTagManager::Get().RequestTag( "Event.Breath" );

    GameplayTask_WaitGameplayEvent& waitGameplayTask = m_ownerASC->CreateGameplayTask< GameplayTask_WaitGameplayEvent >( *this, breathEventTag );
    waitGameplayTask.OnEvent( this, &GameplayAbility_Breath::HandleBreathGameplayEvent );
    waitGameplayTask.Activate();

    skeletalMeshComponent->m_animator->BindNotify( "Breath", [ asc = m_ownerASC, breathEventTag ]() {
        GameplayEventData data;
        data.m_instigator = asc->m_owner;
        asc->SendGameplayEvent( breathEventTag, data );
    } );

    GameplayTask_PlayAnimationAndWait& animationTask = m_ownerASC->CreateGameplayTask< GameplayTask_PlayAnimationAndWait >( *this, *skeletalMeshComponent->m_animator, m_definition->m_animationTrigger, "AnimEnd" );
    animationTask.OnFinished( [ this ]( GameplayTaskEndReason reason ) {
        if ( reason == GameplayTaskEndReason::Succeeded )
        {
            EndAbility();
        }
    } );
    animationTask.Activate();

    return true;
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Breath::HandleBreathGameplayEvent( GameplayEventData const& data )
{
    if ( !m_isActive || m_isBreathCueActive )
    {
        return;
    }

    GameplayCueParameters parameters;
    parameters.m_instigator =  data.m_instigator;

    GameplayTag breathCueTag = GameplayTagManager::Get().RequestTag( "GameplayCue.VFX.Breath" );
    m_ownerASC->AddGameplayCue( breathCueTag, parameters );
    m_isBreathCueActive = true;
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Breath::EndAbility()
{
    if ( !m_isActive )
    {
        return;
    }

	GameplayCueParameters parameters;
    parameters.m_instigator = m_ownerASC->GetOwner();
    m_ownerASC->RemoveGameplayCue( GameplayTagManager::Get().RequestTag( "GameplayCue.VFX.Breath" ), parameters );
    GameplayAbility::EndAbility();
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Breath::CancelAbility()
{
    if ( !m_isActive )
    {
        return;
    }
    GameplayAbility::CancelAbility();
}