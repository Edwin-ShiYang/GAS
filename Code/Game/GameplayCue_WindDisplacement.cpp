#include "Game/GameplayCue_WindDisplacement.hpp"
#include "Game/Game.hpp"
#include "Game/Character.hpp"
#include "Game/Projectile.hpp"
#include "Engine/Core/Engine.hpp"
#include "Game/Prop.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindDisplacement::WhileActive( Actor* targetActor, GameplayCueParameters const& )
{
    if ( m_active ) return;
    m_active = true;
    Actor* actor = targetActor;
    if ( !actor || !g_engine || !g_engine->m_particleSystem ) return;
    if ( auto const* character = dynamic_cast< Character const* >( actor ) ) m_game = character->m_game;
    else if ( auto const* projectile = dynamic_cast< Projectile const* >( actor ) ) m_game = projectile->m_game;
    else if ( auto const* prop = dynamic_cast< Prop const* >( actor ) ) m_game = prop->m_game;
    if ( !m_game || !actor->m_handle.IsValid() || m_game->GetActorByHandle( actor->m_handle ) != actor || actor->m_isDead ) return;
    auto const* definition = ParticleEffectDefinition::FindById( WIND_DISPLACEMENT_PARTICLE_EFFECT_ID );
    ParticleEffectInputs inputs;
    if ( !definition || !ReadInputs( *actor, inputs ) || !m_effect.Start( *g_engine->m_particleSystem, *definition, inputs, m_error ) ) return;
    m_target = actor;
    m_handle = actor->m_handle;
    m_particles = g_engine->m_particleSystem;
}

//-----------------------------------------------------------------------------------------------
bool GameplayCue_WindDisplacement::ReadInputs( Actor const& owner, ParticleEffectInputs& inputs ) const
{
    inputs.m_localToWorldTransform.SetTranslation3D( owner.m_position );
    if ( auto const* character = dynamic_cast< Character const* >( &owner ) )
    {
        inputs.m_actorRadius = character->m_definition.m_physicsRadius;
        inputs.m_actorHeight = character->m_definition.m_physicsHeight;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindDisplacement::Update()
{
    if ( !m_target ) return;
    if ( !m_effect.IsBound() || !g_engine || g_engine->m_particleSystem != m_particles )
    {
        Stop();
        return;
    }
    auto const* owner = m_game->GetActorByHandle( m_handle );
    if ( owner != m_target || owner->m_isDead )
    {
        Stop();
        return;
    }
    ParticleEffectInputs inputs;
    if ( !ReadInputs( *owner, inputs ) || !m_effect.Advance( inputs, 0.0, m_error ) ) Stop();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindDisplacement::Stop()
{
    m_effect.Stop();
    m_target = nullptr;
    m_game = nullptr;
    m_handle = ActorHandle::INVALID;
    m_particles = nullptr;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindDisplacement::OnRemove( Actor*, GameplayCueParameters const& )
{
    Stop();
    m_active = false;
}
