#include "GameplayCue_LightningProjectile.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::WhileActive( Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
	StartLightningProjectile( targetActor );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::OnRemove( [[maybe_unused]] Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
	StopLightningProjectile();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::StartLightningProjectile(
	Actor* targetActor )
{
	if ( m_isActive || !targetActor ) return;

	m_projectile = targetActor;
	m_previousPosition = targetActor->m_position;
	m_isActive = true;

	Vec3 const position = m_projectile->m_position;

	ParticleEmitterConfig shellConfig;
	shellConfig.m_position = position;
	shellConfig.m_spawnOffsetXRange = FloatRange( -0.04f, 0.04f );
	shellConfig.m_spawnOffsetYRange = FloatRange( -0.04f, 0.04f );
	shellConfig.m_spawnOffsetZRange = FloatRange( -0.04f, 0.04f );
	shellConfig.m_yawRange = FloatRange( 0.f, 0.f );
	shellConfig.m_pitchRange = FloatRange( 0.f, 0.f );
	shellConfig.m_rollRange = FloatRange( 0.f, 360.f );
	shellConfig.m_speedRange = FloatRange( 0.f, 0.f );
	shellConfig.m_lifetimeRange = FloatRange( 0.035f, 0.07f );
	shellConfig.m_startSizeRange = FloatRange( 0.72f, 1.02f );
	shellConfig.m_endSizeRange = FloatRange( 0.52f, 0.78f );
	shellConfig.m_spawnRate = 48.f;
	shellConfig.m_emissionDuration = 9999.f;
	shellConfig.m_startColor = Rgba8( 160, 210, 255, 235 );
	shellConfig.m_endColor = Rgba8( 65, 95, 255, 0 );
	shellConfig.m_texturePath = "Data/Textures/VFX/PurpleLightningParticle.png";
	shellConfig.m_blendMode = BlendMode::ADDITIVE;
	shellConfig.m_emissiveIntensity = 1.1f;

	m_haloEmitter = new ParticleEmitter( shellConfig );
	g_engine->m_particleSystem->Spawn( m_haloEmitter );

	ParticleEmitterConfig coreConfig;
	coreConfig.m_position = position;
	coreConfig.m_spawnOffsetXRange = FloatRange( -0.015f, 0.015f );
	coreConfig.m_spawnOffsetYRange = FloatRange( -0.015f, 0.015f );
	coreConfig.m_spawnOffsetZRange = FloatRange( -0.015f, 0.015f );
	coreConfig.m_yawRange = FloatRange( 0.f, 0.f );
	coreConfig.m_pitchRange = FloatRange( 0.f, 0.f );
	coreConfig.m_rollRange = FloatRange( 0.f, 360.f );
	coreConfig.m_speedRange = FloatRange( 0.f, 0.f );
	coreConfig.m_lifetimeRange = FloatRange( 0.03f, 0.055f );
	coreConfig.m_startSizeRange = FloatRange( 0.28f, 0.38f );
	coreConfig.m_endSizeRange = FloatRange( 0.16f, 0.24f );
	coreConfig.m_spawnRate = 70.f;
	coreConfig.m_emissionDuration = 9999.f;
	coreConfig.m_startColor = Rgba8( 255, 255, 255, 255 );
	coreConfig.m_endColor = Rgba8( 90, 190, 255, 0 );
	coreConfig.m_texturePath = "Data/Textures/VFX/light_01_a.png";
	coreConfig.m_blendMode = BlendMode::ADDITIVE;
	coreConfig.m_emissiveIntensity = 1.8f;

	m_coreEmitter = new ParticleEmitter( coreConfig );
	g_engine->m_particleSystem->Spawn( m_coreEmitter );

	ParticleEmitterConfig trailConfig;
	trailConfig.m_position = position;
	trailConfig.m_spawnOffsetXRange = FloatRange( -0.1f, 0.1f );
	trailConfig.m_spawnOffsetYRange = FloatRange( -0.1f, 0.1f );
	trailConfig.m_spawnOffsetZRange = FloatRange( -0.1f, 0.1f );
	trailConfig.m_yawRange = FloatRange( 0.f, 360.f );
	trailConfig.m_pitchRange = FloatRange( 0.f, 0.f );
	trailConfig.m_rollRange = FloatRange( 0.f, 360.f );
	trailConfig.m_speedRange = FloatRange( 0.f, 0.f );
	trailConfig.m_lifetimeRange = FloatRange( 0.20f, 0.32f );
	trailConfig.m_startSizeRange = FloatRange( 0.62f, 0.85f );
	trailConfig.m_endSizeRange = FloatRange( 0.18f, 0.3f );
	trailConfig.m_spawnRate = 20.f;
	trailConfig.m_emissionDuration = 9999.f;
	trailConfig.m_startColor = Rgba8( 135, 170, 255, 190 );
	trailConfig.m_endColor = Rgba8( 55, 45, 220, 0 );
	trailConfig.m_texturePath = "Data/Textures/VFX/PurpleLightningParticle.png";
	trailConfig.m_blendMode = BlendMode::ADDITIVE;
	trailConfig.m_emissiveIntensity = 0.85f;


	m_flashEmitter = new ParticleEmitter( trailConfig );
	g_engine->m_particleSystem->Spawn( m_flashEmitter );

	ParticleEmitterConfig sparkConfig;
	sparkConfig.m_position = position;
	sparkConfig.m_spawnOffsetXRange = FloatRange( -0.16f, 0.16f );
	sparkConfig.m_spawnOffsetYRange = FloatRange( -0.16f, 0.16f );
	sparkConfig.m_spawnOffsetZRange = FloatRange( -0.16f, 0.16f );
	sparkConfig.m_yawRange = FloatRange( 0.f, 360.f );
	sparkConfig.m_pitchRange = FloatRange( -70.f, 70.f );
	sparkConfig.m_rollRange = FloatRange( 0.f, 360.f );
	sparkConfig.m_speedRange = FloatRange( 1.4f, 3.2f );
	sparkConfig.m_lifetimeRange = FloatRange( 0.06f, 0.13f );
	sparkConfig.m_startSizeRange = FloatRange( 0.035f, 0.075f );
	sparkConfig.m_endSizeRange = FloatRange( 0.003f, 0.012f );
	sparkConfig.m_spawnRate = 15.f;
	sparkConfig.m_emissionDuration = 9999.f;
	sparkConfig.m_startColor = Rgba8( 225, 245, 255, 255 );
	sparkConfig.m_endColor = Rgba8( 65, 95, 255, 0 );
	sparkConfig.m_texturePath = "Data/Textures/VFX/spark_02_a.png";
	sparkConfig.m_blendMode = BlendMode::ADDITIVE;
	sparkConfig.m_emissiveIntensity = 1.4f;

	m_sparkEmitter = new ParticleEmitter( sparkConfig );
	g_engine->m_particleSystem->Spawn( m_sparkEmitter );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::Update()
{
	if ( !m_isActive || !m_projectile ) return;

	Vec3 const position = m_projectile->m_position;
	Vec3 const displacement = position - m_previousPosition;
	float const distance = displacement.GetLength();
	float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );

	if ( distance > 0.f && deltaSeconds > 0.f )
	{
		float const projectileYaw = displacement.GetOrientationAboutZDegrees();
		float const projectileSpeed = distance / deltaSeconds;

		if ( m_haloEmitter )
		{
			m_haloEmitter->m_config.m_yawRange = FloatRange( projectileYaw, projectileYaw );
			m_haloEmitter->m_config.m_pitchRange = FloatRange( 0.f, 0.f );
			m_haloEmitter->m_config.m_speedRange = FloatRange( projectileSpeed, projectileSpeed );
		}

		if ( m_coreEmitter )
		{
			m_coreEmitter->m_config.m_yawRange = FloatRange( projectileYaw, projectileYaw );
			m_coreEmitter->m_config.m_pitchRange = FloatRange( 0.f, 0.f );
			m_coreEmitter->m_config.m_speedRange = FloatRange( projectileSpeed, projectileSpeed );
		}
	}

	if ( m_haloEmitter )
	{
		m_haloEmitter->m_config.m_position = position;
	}

	if ( m_coreEmitter )
	{
		m_coreEmitter->m_config.m_position = position;
	}

	if ( m_flashEmitter )
	{
		m_flashEmitter->m_config.m_position = position;
	}

	if ( m_sparkEmitter )
	{
		m_sparkEmitter->m_config.m_position = position;
	}

	m_previousPosition = position;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningProjectile::StopLightningProjectile()
{
	if ( m_haloEmitter )
	{
		m_haloEmitter->m_config.m_emissionDuration = 0.f;
	}

	if ( m_coreEmitter )
	{
		m_coreEmitter->m_config.m_emissionDuration = 0.f;
	}

	if ( m_flashEmitter )
	{
		m_flashEmitter->m_config.m_emissionDuration = 0.f;
	}

	if ( m_sparkEmitter )
	{
		m_sparkEmitter->m_config.m_emissionDuration = 0.f;
	}

	m_haloEmitter = nullptr;
	m_coreEmitter = nullptr;
	m_flashEmitter = nullptr;
	m_sparkEmitter = nullptr;

	m_projectile = nullptr;
	m_previousPosition = Vec3::ZERO;
	m_isActive = false;
}