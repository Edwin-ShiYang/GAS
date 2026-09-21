#include "GameplayCue_FireProjectile.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/Engine.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::WhileActive( [[ maybe_unused ]] Actor* targetActor, GameplayCueParameters const& params )
{
    StartFireProjectile( params );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::OnRemove( [[ maybe_unused ]] Actor* targetActor, [[ maybe_unused ]] GameplayCueParameters const& params )
{
    StopFireProjectile();
}


//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::StartFireProjectile( GameplayCueParameters const& params )
{
    if ( m_isActive )
    {
        return;
    }

    m_projectile = params.m_effectCauser;

    if ( m_projectile == nullptr )
    {
        return;
    }

    m_isActive = true;

    Vec3 const            position = m_projectile->m_position;

    ParticleEmitterConfig tailConfig;
    tailConfig.m_position          = position;
    tailConfig.m_spawnOffsetXRange = FloatRange( -0.08f, 0.08f );
    tailConfig.m_spawnOffsetYRange = FloatRange( -0.08f, 0.08f );
    tailConfig.m_spawnOffsetZRange = FloatRange( -0.08f, 0.08f );
    tailConfig.m_yawRange          = FloatRange( 0.f, 360.f );
    tailConfig.m_pitchRange        = FloatRange( -10.f, 10.f );
    tailConfig.m_rollRange         = FloatRange( 0.f, 360.f );
    tailConfig.m_speedRange        = FloatRange( 0.f, 0.08f );
    tailConfig.m_lifetimeRange     = FloatRange( 0.34f, 0.48f );
    tailConfig.m_startSizeRange    = FloatRange( 0.85f, 1.05f );
    tailConfig.m_endSizeRange      = FloatRange( 0.06f, 0.14f );
    tailConfig.m_spawnRate         = 28.f;
    tailConfig.m_emissionDuration  = 9999.f;
    tailConfig.m_startColor        = Rgba8( 225, 42, 4, 190 );
    tailConfig.m_endColor          = Rgba8( 100, 5, 0, 0 );
    tailConfig.m_texturePath       = "Data/Textures/VFX/fire_02_a.png";
    tailConfig.m_blendMode         = BlendMode::ALPHA;
    tailConfig.m_emissiveIntensity = 0.75f;

    m_smokeEmitter = new ParticleEmitter( tailConfig );
    g_engine->m_particleSystem->Spawn( m_smokeEmitter );

    ParticleEmitterConfig flameConfig;
    flameConfig.m_position          = position;
    flameConfig.m_spawnOffsetXRange = FloatRange( -0.1f, 0.1f );
    flameConfig.m_spawnOffsetYRange = FloatRange( -0.1f, 0.1f );
    flameConfig.m_spawnOffsetZRange = FloatRange( -0.1f, 0.1f );
    flameConfig.m_yawRange          = FloatRange( 0.f, 360.f );
    flameConfig.m_pitchRange        = FloatRange( -10.f, 10.f );
    flameConfig.m_rollRange         = FloatRange( 0.f, 360.f );
    flameConfig.m_speedRange        = FloatRange( 0.f, 0.08f );
    flameConfig.m_lifetimeRange     = FloatRange( 0.18f, 0.28f );
    flameConfig.m_startSizeRange    = FloatRange( 1.1f, 1.35f );
    flameConfig.m_endSizeRange      = FloatRange( 0.2f, 0.38f );
    flameConfig.m_spawnRate         = 40.f;
    flameConfig.m_emissionDuration  = 9999.f;
    flameConfig.m_startColor        = Rgba8( 255, 105, 5, 235 );
    flameConfig.m_endColor          = Rgba8( 210, 22, 0, 0 );
    flameConfig.m_texturePath       = "Data/Textures/VFX/fire_02_a.png";
    flameConfig.m_blendMode         = BlendMode::ALPHA;
    flameConfig.m_emissiveIntensity = 0.9f;

    m_flameEmitter = new ParticleEmitter( flameConfig );
    g_engine->m_particleSystem->Spawn( m_flameEmitter );

    ParticleEmitterConfig coreConfig;
    coreConfig.m_position          = position;
    coreConfig.m_spawnOffsetXRange = FloatRange( -0.04f, 0.04f );
    coreConfig.m_spawnOffsetYRange = FloatRange( -0.04f, 0.04f );
    coreConfig.m_spawnOffsetZRange = FloatRange( -0.04f, 0.04f );
    coreConfig.m_yawRange          = FloatRange( 0.f, 360.f );
    coreConfig.m_pitchRange        = FloatRange( 0.f, 0.f );
    coreConfig.m_rollRange         = FloatRange( 0.f, 360.f );
    coreConfig.m_speedRange        = FloatRange( 0.f, 0.f );
    coreConfig.m_lifetimeRange     = FloatRange( 0.04f, 0.065f );
    coreConfig.m_startSizeRange    = FloatRange( 1.4f, 1.65f );
    coreConfig.m_endSizeRange      = FloatRange( 1.15f, 1.35f );
    coreConfig.m_spawnRate         = 100.f;
    coreConfig.m_emissionDuration  = 9999.f;
    coreConfig.m_startColor        = Rgba8( 255, 245, 115, 255 );
    coreConfig.m_endColor          = Rgba8( 255, 155, 15, 70 );
    coreConfig.m_texturePath       = "Data/Textures/VFX/circle_05_a.png";
    coreConfig.m_blendMode         = BlendMode::ALPHA;
    coreConfig.m_emissiveIntensity = 1.f;

    m_coreEmitter = new ParticleEmitter( coreConfig );
    g_engine->m_particleSystem->Spawn( m_coreEmitter );

    ParticleEmitterConfig sparkConfig;
    sparkConfig.m_position          = position;
    sparkConfig.m_spawnOffsetXRange = FloatRange( -0.48f, 0.48f );
    sparkConfig.m_spawnOffsetYRange = FloatRange( -0.48f, 0.48f );
    sparkConfig.m_spawnOffsetZRange = FloatRange( -0.48f, 0.48f );
    sparkConfig.m_yawRange          = FloatRange( 0.f, 360.f );
    sparkConfig.m_pitchRange        = FloatRange( -50.f, 50.f );
    sparkConfig.m_rollRange         = FloatRange( 0.f, 360.f );
    sparkConfig.m_speedRange        = FloatRange( 0.7f, 1.6f );
    sparkConfig.m_lifetimeRange     = FloatRange( 0.22f, 0.42f );
    sparkConfig.m_startSizeRange    = FloatRange( 0.08f, 0.15f );
    sparkConfig.m_endSizeRange      = FloatRange( 0.015f, 0.03f );
    sparkConfig.m_spawnRate         = 9.f;
    sparkConfig.m_emissionDuration  = 9999.f;
    sparkConfig.m_startColor        = Rgba8( 255, 240, 100, 255 );
    sparkConfig.m_endColor          = Rgba8( 255, 70, 0, 0 );
    sparkConfig.m_texturePath       = "Data/Textures/VFX/PolygonParticles_Sparkle.png";
    sparkConfig.m_blendMode         = BlendMode::ADDITIVE;
    sparkConfig.m_emissiveIntensity = 1.15f;

    m_sparkEmitter = new ParticleEmitter( sparkConfig );
    g_engine->m_particleSystem->Spawn( m_sparkEmitter );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::Update()
{
    if ( !m_isActive || m_projectile == nullptr )
    {
        return;
    }

    Vec3 const position = m_projectile->m_position;

    if ( m_coreEmitter ) m_coreEmitter->m_config.m_position = position;
    if ( m_flameEmitter ) m_flameEmitter->m_config.m_position = position;
    if ( m_sparkEmitter ) m_sparkEmitter->m_config.m_position = position;
    if ( m_smokeEmitter ) m_smokeEmitter->m_config.m_position = position;
}



//-----------------------------------------------------------------------------------------------
void GameplayCue_FireProjectile::StopFireProjectile()
{
    if ( m_coreEmitter )
    {
        m_coreEmitter->m_config.m_emissionDuration = 0.f;
        m_coreEmitter                              = nullptr;
    }

    if ( m_flameEmitter )
    {
        m_flameEmitter->m_config.m_emissionDuration = 0.f;
        m_flameEmitter                              = nullptr;
    }

    if ( m_sparkEmitter )
    {
        m_sparkEmitter->m_config.m_emissionDuration = 0.f;
        m_sparkEmitter                              = nullptr;
    }

    if ( m_smokeEmitter )
    {
        m_smokeEmitter->m_config.m_emissionDuration = 0.f;
        m_smokeEmitter                              = nullptr;
    }

    m_projectile = nullptr;
    m_isActive   = false;
}