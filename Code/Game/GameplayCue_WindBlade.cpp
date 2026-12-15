#include "Game/GameplayCue_WindBlade.hpp"

#include "Game/Game.hpp"
#include "Game/Projectile.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindBlade::WhileActive( Actor* targetActor, GameplayCueParameters const& params )
{
    if ( m_active )
    {
        return;
    }
    m_active = true;
    Projectile const* projectile = dynamic_cast< Projectile const* >( targetActor );
    float const radius = params.m_magnitude;
    if ( !projectile || projectile != m_owner || !g_engine || !g_engine->m_particleSystem ||
        !std::isfinite( radius ) || radius <= 0.f )
    {
        return;
    }
    m_game = projectile->m_game;
    m_projectileHandle = projectile->m_handle;
    m_radius = params.m_magnitude;
    auto const* definition = ParticleEffectDefinition::FindById( WIND_BLADE_PARTICLE_EFFECT_ID );
    ParticleEffectInputs inputs;
    inputs.m_areaRadius = m_radius;
    inputs.m_localToWorldTransform.SetTranslation3D( projectile->m_position );
    if ( projectile->m_movementComponent ) inputs.m_velocity = projectile->m_movementComponent->m_velocity;
    if ( ResolveProjectile() != projectile || !definition || !m_effect.Start( *g_engine->m_particleSystem, *definition, inputs, m_error ) )
    {
        m_game = nullptr;
        return;
    }
    m_particles = g_engine->m_particleSystem;
}

//-----------------------------------------------------------------------------------------------
Projectile const* GameplayCue_WindBlade::ResolveProjectile() const
{
    if ( !m_game || !m_game->m_clock )
    {
        return nullptr;
    }
    Projectile const* projectile = dynamic_cast< Projectile const* >( m_game->GetActorByHandle( m_projectileHandle ) );
    if ( !projectile || projectile != m_owner || projectile->m_isDead || !projectile->m_movementComponent )
    {
        return nullptr;
    }
    Actor const* source = m_game->GetActorByHandle( projectile->m_sourceActorHandle );
    Vec3 const& position = projectile->m_position;
    Vec3 const& velocity = projectile->m_movementComponent->m_velocity;
    if ( !source || source->m_isDead || !std::isfinite( position.x ) || !std::isfinite( position.y ) || !std::isfinite( position.z ) ||
        !std::isfinite( velocity.x ) || !std::isfinite( velocity.y ) || !std::isfinite( velocity.z ) ||
        ( velocity.x == 0.f && velocity.y == 0.f ) )
    {
        return nullptr;
    }
    return projectile;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindBlade::Update()
{
    if ( !m_game )
    {
        return;
    }
    Projectile const* projectile = m_effect.IsBound() && g_engine && g_engine->m_particleSystem == m_particles ? ResolveProjectile() : nullptr;
    if ( !projectile )
    {
        m_effect.Stop();
        m_game = nullptr;
        return;
    }
    double const seconds = m_game->m_clock->GetDeltaSeconds();
    if ( !std::isfinite( seconds ) || seconds < 0.0 || seconds > (std::numeric_limits<float>::max)() )
    {
        m_effect.Stop();
        m_game = nullptr;
        return;
    }
    float const step = static_cast< float >( seconds );
    int const frame = m_game->m_clock->GetFrameCount();
    if ( step == 0.f || frame == m_lastFrame )
    {
        return;
    }
    m_lastFrame = frame;
    ParticleEffectInputs inputs;
    inputs.m_areaRadius = m_radius;
    inputs.m_velocity = projectile->m_movementComponent->m_velocity;
    inputs.m_localToWorldTransform.SetTranslation3D( projectile->m_position );
    if ( !m_effect.Advance( inputs, seconds, m_error ) ) m_game = nullptr;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindBlade::OnRemove( Actor*, GameplayCueParameters const& )
{
    m_game = nullptr;
    m_projectileHandle = ActorHandle::INVALID;
    m_radius = 0.f;
    m_effect.Stop();
    m_particles = nullptr;
    m_active = false;
    m_lastFrame = -1;
}

//-----------------------------------------------------------------------------------------------
bool ReadWindBladeStyle( ParticleEffectDefinition const& definition, WindBladeStyle& style, std::string& error )
{
    auto const& recipe = definition.GetRecipe();
    if ( !ReadRecipeParameter( recipe, "canvasScale", style.m_canvasScale, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "bodyHeadingOffset", style.m_bodyHeadingOffset, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "tipDepth", style.m_tipDepth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "tipSpan", style.m_tipSpan, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "maxWakeFadeSeconds", style.m_maxWakeFadeSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "wakeTravelScale", style.m_wakeTravelScale, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "wakePeriodFraction", style.m_wakePeriodFraction, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "maxWakeFrequency", style.m_maxWakeFrequency, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "wispHeadingOffset", style.m_wispHeadingOffset, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "wispOffset", style.m_wispOffset, error ) ) return false;
    auto const* glow = FindRecipeLayer( definition, "glowLayer", error );
    auto const* body = FindRecipeLayer( definition, "bodyLayer", error );
    auto const* wake = FindRecipeLayer( definition, "wakeLayer", error );
    if ( !glow || !body || !wake ) return false;
    style.m_glow = *glow;
    style.m_body = *body;
    style.m_wake = *wake;
    return true;
}

//-----------------------------------------------------------------------------------------------
bool StampWindBlade( ParticleSystem& particles, WindBladeStyle const& style, ParticleEffectInputs const& inputs,
                     double seconds, double& wakeSeconds, std::string& error )
{
    if ( !std::isfinite( seconds ) || seconds < 0.0 || seconds > ( std::numeric_limits< float >::max )() )
    {
        error = "Invalid wind blade time step.";
        return false;
    }
    float const step = static_cast< float >( seconds );
    if ( step == 0.f ) return true;
    float const bodyLifetime = std::nextafter( step, std::numeric_limits<float>::infinity() );
    Vec3 const position = inputs.m_localToWorldTransform.GetTranslation3D();
    Vec3 const velocity = inputs.m_velocity;
    double const speed = std::hypot( static_cast< double >( velocity.x ), static_cast< double >( velocity.y ) );
    if ( !std::isfinite( bodyLifetime ) || bodyLifetime - step > .001f || !std::isfinite( speed ) || speed <= 0.0 ||
         !std::isfinite( inputs.m_areaRadius ) || inputs.m_areaRadius <= 0.f )
    {
        error = "Invalid wind blade pose, radius, or time step.";
        return false;
    }
    float const radius = inputs.m_areaRadius;
    float const heading = velocity.GetOrientationAboutZDegrees();
    float const bodyHeading = heading + style.m_bodyHeadingOffset;
    RecipeEmitterBatch batch( inputs.GetSelectedLayer() );
    for ( auto const* layer : { &style.m_glow, &style.m_body } )
    {
        auto config = layer->m_config;
        config.m_position = position + layer->m_offset;
        config.m_rotationDegreesRange.m_min += bodyHeading;
        config.m_rotationDegreesRange.m_max += bodyHeading;
        float const canvasSize = style.m_canvasScale * radius;
        for ( auto* size : { &config.m_startSizeRange, &config.m_endSizeRange } )
        {
            size->m_min *= canvasSize;
            size->m_max *= canvasSize;
        }
        config.m_lifetimeRange = FloatRange( bodyLifetime, bodyLifetime );
        if ( !batch.Add( *layer, config, error ) ) return false;
    }
    double const wakeFade = ( std::min )( static_cast<double>( style.m_maxWakeFadeSeconds ), style.m_wakeTravelScale * static_cast<double>( radius ) / speed );
    double const period = ( std::min )( style.m_wakePeriodFraction * wakeFade, 1.0 / style.m_maxWakeFrequency );
    double nextWake = wakeSeconds + seconds;
    if ( nextWake >= period )
    {
        nextWake = std::fmod( nextWake, period );
        float const lifetime = step + static_cast<float>( wakeFade );
        if ( lifetime > step )
        {
            auto wake = style.m_wake.m_config;
            for ( auto* size : { &wake.m_startSizeRange, &wake.m_endSizeRange } )
            {
                size->m_min *= radius;
                size->m_max *= radius;
            }
            float const birthAge = step / lifetime;
            for ( auto* curve : { &wake.m_sizeOverLifetime, &wake.m_alphaOverLifetime } )
            {
                for ( auto& key : *curve ) key.m_time = key.m_time == 1.f ? 1.f : birthAge + ( 1.f - birthAge ) * key.m_time;
            }
            wake.m_lifetimeRange = FloatRange( lifetime, lifetime );
            Vec3 const forward( CosDegrees( heading ), SinDegrees( heading ), 0.f );
            Vec3 const lateral( -forward.y, forward.x, 0.f );
            Vec3 const tip = position - forward * ( style.m_tipDepth * radius );
            for ( float side : { -1.f, 1.f } )
            {
                float const angle = bodyHeading - side * style.m_wispHeadingOffset;
                Vec3 const rearward( CosDegrees( angle ), SinDegrees( angle ), 0.f );
                wake.m_position = tip + lateral * ( side * ( style.m_tipSpan * radius ) ) + rearward * ( style.m_wispOffset * radius ) + style.m_wake.m_offset;
                wake.m_rotationDegreesRange = FloatRange( angle + style.m_wake.m_config.m_rotationDegreesRange.m_min, angle + style.m_wake.m_config.m_rotationDegreesRange.m_max );
                if ( !batch.Add( style.m_wake, wake, error ) ) return false;
            }
        }
    }
    if ( !batch.Publish( particles, nullptr, error ) ) return false;
    wakeSeconds = nextWake;
    return true;
}
