#include "Game/GameplayCue_Burning.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/Game.hpp"
#include "Game/ParticleEffectDefinition.hpp"

#include "Engine/Core/Engine.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
void GameplayCue_Burning::WhileActive( Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    StartBurning( targetActor );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Burning::OnRemove( [[maybe_unused]] Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    StopBurning();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Burning::StartBurning( Actor* targetActor )
{
    if ( m_isActive || !targetActor || !g_engine || !g_engine->m_particleSystem )
    {
        return;
    }

    ParticleEffectAttachmentInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( targetActor->m_position );
    Character const* character = dynamic_cast< Character const* >( targetActor );
    if ( character )
    {
        inputs.m_physicsRadius = character->m_definition.m_physicsRadius;
        inputs.m_physicsHeight = character->m_definition.m_physicsHeight;
    }

    std::string error;
    if ( !m_effect.Start( *g_engine->m_particleSystem, BURNING_PARTICLE_EFFECT_ID, inputs, error ) )
    {
        return;
    }

    m_inputs       = inputs;
    m_targetActor  = targetActor;
    m_targetGame   = character ? character->m_game : nullptr;
    m_targetHandle = targetActor->m_handle;
    m_isActive     = true;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Burning::Update()
{
    if ( !m_isActive || !m_effect.IsBound() )
    {
        return;
    }

    Actor* targetActor = ResolveTarget();
    if ( !targetActor )
    {
        StopBurning();
        return;
    }

    ParticleEffectAttachmentInputs inputs = m_inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( targetActor->m_position );
    std::string error;
    if ( !m_effect.SetInputs( inputs, error ) )
    {
        StopBurning();
        return;
    }
    m_inputs = inputs;
}

//-----------------------------------------------------------------------------------------------
Actor* GameplayCue_Burning::ResolveTarget()
{
    if ( !m_targetGame )
    {
        return m_targetActor;
    }
    if ( m_targetHandle != ActorHandle::INVALID )
    {
        return m_targetGame->GetActorByHandle( m_targetHandle );
    }
    if ( !m_targetActor )
    {
        return nullptr;
    }

    ActorHandle const assignedHandle = m_targetActor->m_handle;
    if ( assignedHandle != ActorHandle::INVALID )
    {
        if ( m_targetGame->GetActorByHandle( assignedHandle ) != m_targetActor )
        {
            return nullptr;
        }
        m_targetHandle = assignedHandle;
    }
    return m_targetActor;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Burning::StopBurning()
{
    m_effect.Stop();
    m_inputs       = {};
    m_targetActor  = nullptr;
    m_targetGame   = nullptr;
    m_targetHandle = ActorHandle::INVALID;
    m_isActive     = false;
}
