#include "Game/GameplayCue_FireProjectile.hpp"
#include "Game/Game.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/Projectile.hpp"

#include "Engine/Core/Engine.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::WhileActive( [[maybe_unused]] Actor* targetActor, GameplayCueParameters const& params )
{
    if ( m_isActive )
    {
        return;
    }
    m_isActive = true;

    Projectile const* projectile = dynamic_cast< Projectile const* >( params.m_effectCauser );
    if ( !projectile || !projectile->m_game || !g_engine || !g_engine->m_particleSystem )
    {
        return;
    }

    Game const* game = projectile->m_game;
    ActorHandle const handle = projectile->m_handle;
    if ( !handle.IsValid() || game->GetActorByHandle( handle ) != projectile || projectile->m_isDead )
    {
        return;
    }

    ParticleSystem* particles = g_engine->m_particleSystem;
    ParticleEffectAttachmentInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( projectile->m_position );
    std::string error;
    if ( !m_effect.Start( *particles, FIRE_PROJECTILE_PARTICLE_EFFECT_ID, inputs, error ) )
    {
        return;
    }

    m_projectile       = projectile;
    m_projectileGame   = game;
    m_projectileHandle = handle;
    m_particles        = particles;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::OnRemove( [[maybe_unused]] Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    StopProjectileEffect();
    m_isActive = false;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::Update()
{
    if ( !m_projectile )
    {
        return;
    }

    if ( !m_effect.IsBound() || !g_engine || g_engine->m_particleSystem != m_particles )
    {
        StopProjectileEffect();
        return;
    }

    Actor const* owner = m_projectileGame->GetActorByHandle( m_projectileHandle );
    if ( owner != m_projectile || owner->m_isDead )
    {
        StopProjectileEffect();
        return;
    }

    ParticleEffectAttachmentInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( owner->m_position );
    std::string error;
    if ( !m_effect.SetInputs( inputs, error ) )
    {
        StopProjectileEffect();
    }
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::StopProjectileEffect()
{
    m_effect.Stop();
    m_projectile       = nullptr;
    m_projectileGame   = nullptr;
    m_projectileHandle = ActorHandle::INVALID;
    m_particles        = nullptr;
}
