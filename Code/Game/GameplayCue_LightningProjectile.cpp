#include "Game/GameplayCue_LightningProjectile.hpp"
#include "Game/Game.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/Projectile.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::WhileActive( Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    if ( m_isActive )
    {
        return;
    }
    m_isActive = true;

    Projectile const* projectile = dynamic_cast< Projectile const* >( targetActor );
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
    Vec3 const position = projectile->m_position;
    ParticleEffectAttachmentInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( position );
    if ( !m_effect.Start( *particles, LIGHTNING_PROJECTILE_PARTICLE_EFFECT_ID, inputs, m_effectError ) ) return;

    m_projectile       = projectile;
    m_projectileGame   = game;
    m_projectileHandle = handle;
    m_particles        = particles;
    m_previousPosition = position;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::OnRemove( [[maybe_unused]] Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
    StopProjectileEffect();
    m_isActive = false;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::Update()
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

    Vec3 const position = owner->m_position;
    if ( !UpdateEffectInputs( position ) )
    {
        StopProjectileEffect();
        return;
    }
    m_previousPosition = position;
}

//-----------------------------------------------------------------------------------------------
bool GameplayCue_LightningProjectile::UpdateEffectInputs( Vec3 const& position )
{
    Vec3 const displacement = position - m_previousPosition;
    float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );
    ParticleEffectAttachmentInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( position );
    if ( deltaSeconds > 0.f ) inputs.m_motionSample = ParticleMotionSample{ displacement, deltaSeconds };
    return m_effect.SetInputs( inputs, m_effectError );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::StopProjectileEffect()
{
    m_effect.Stop();
    m_projectile       = nullptr;
    m_projectileGame   = nullptr;
    m_projectileHandle = ActorHandle::INVALID;
    m_particles        = nullptr;
    m_previousPosition = Vec3::ZERO;
}
