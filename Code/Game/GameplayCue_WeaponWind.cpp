#include "Game/GameplayCue_WeaponWind.hpp"
#include "Game/Character.hpp"
#include "Game/Equipment.hpp"
#include "Game/Game.hpp"
#include "Game/ParticleEffectDefinition.hpp"

#include "Engine/Core/Engine.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
void GameplayCue_WeaponWind::WhileActive( Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    if ( m_isActive )
    {
        return;
    }

    Character const* character = dynamic_cast< Character const* >( targetActor );
    if ( !character )
    {
        return;
    }

    m_targetCharacter  = character;
    m_targetGame       = character->m_game;
    m_targetHandle     = character->m_handle;
    m_isActive         = true;
    m_waitingForWeapon = true;
    Update();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WeaponWind::OnRemove( [[maybe_unused]] Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    StopWeaponWind();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WeaponWind::Update()
{
    if ( !m_isActive || ( !m_waitingForWeapon && !m_effect.IsBound() ) )
    {
        return;
    }

    Character const* character = ResolveTarget();
    if ( !character )
    {
        StopWeaponWind();
        return;
    }

    Equipment const* weapon = FindRightHandWeapon( *character );
    if ( !weapon )
    {
        m_effect.Stop();
        m_waitingForWeapon = true;
        return;
    }

    ParticleEffectAttachmentInputs inputs;
    inputs.m_localToWorldTransform = weapon->GetModelToWorldTransform();

    std::string error;
    if ( m_waitingForWeapon )
    {
        if ( g_engine && g_engine->m_particleSystem )
        {
            m_waitingForWeapon = !m_effect.Start( *g_engine->m_particleSystem, WEAPON_WIND_PARTICLE_EFFECT_ID, inputs, error );
        }
        return;
    }

    if ( !m_effect.SetInputs( inputs, error ) )
    {
        m_effect.Stop();
        m_waitingForWeapon = true;
    }
}

//-----------------------------------------------------------------------------------------------
Character const* GameplayCue_WeaponWind::ResolveTarget()
{
    if ( !m_targetGame )
    {
        return m_targetCharacter;
    }
    if ( m_targetHandle == ActorHandle::INVALID )
    {
        m_targetHandle = m_targetCharacter->m_handle;
        if ( m_targetHandle == ActorHandle::INVALID )
        {
            return m_targetCharacter;
        }
    }

    if ( m_targetGame->GetActorByHandle( m_targetHandle ) != m_targetCharacter )
    {
        return nullptr;
    }
    return m_targetCharacter;
}

//-----------------------------------------------------------------------------------------------
Equipment const* GameplayCue_WeaponWind::FindRightHandWeapon( Character const& character )
{
    for ( Equipment const* equipment : character.m_equipments )
    {
        if ( equipment && equipment->m_socketName == "mixamorig:RightHand" )
        {
            return equipment;
        }
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WeaponWind::StopWeaponWind()
{
    m_effect.Stop();
    m_targetCharacter  = nullptr;
    m_targetGame       = nullptr;
    m_targetHandle     = ActorHandle::INVALID;
    m_isActive         = false;
    m_waitingForWeapon = false;
}
