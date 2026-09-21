#include "GameplayCue_WindProjectile.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindProjectile::WhileActive( Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
	StartWindProjectile( targetActor );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindProjectile::OnRemove( [[maybe_unused]] Actor* targetActor, [[maybe_unused]] GameplayCueParameters const& params )
{
	StopWindProjectile();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindProjectile::StartWindProjectile( Actor* targetActor )
{
	if ( m_isActive || !targetActor ) return;

	m_projectile = targetActor;
	m_previousPosition = targetActor->m_position;
	m_isActive = true;

	Vec3 const position = targetActor->m_position;

	//-------------------------------------------------------------------------------------------
	// Main rotating wind shell
	ParticleEmitterConfig shellConfig;
	shellConfig.m_position = position;
	shellConfig.m_useLocalSpace = true;
	shellConfig.m_spawnOffsetXRange = FloatRange( -0.02f, 0.02f );
	shellConfig.m_spawnOffsetYRange = FloatRange( -0.02f, 0.02f );
	shellConfig.m_spawnOffsetZRange = FloatRange( -0.02f, 0.02f );
	shellConfig.m_speedRange = FloatRange( 0.f, 0.f );
	shellConfig.m_rotationDegreesRange = FloatRange( 0.f, 360.f );
	shellConfig.m_angularVelocityRange = FloatRange( 180.f, 260.f );
	shellConfig.m_lifetimeRange = FloatRange( 0.3f, 0.4f );

	shellConfig.m_startSizeRange = FloatRange( 2.0f, 2.5f );
	shellConfig.m_endSizeRange = FloatRange( 2.f, 2.f );

	shellConfig.m_spawnRate = 12.f;
	shellConfig.m_emissionDuration = 9999.f;
	shellConfig.m_startColor = Rgba8( 255, 230, 105, 255 );
	shellConfig.m_endColor = Rgba8( 255, 165, 35, 0 );
	shellConfig.m_texturePath = "Data/Textures/VFX/18.png";
	shellConfig.m_blendMode = BlendMode::ALPHA;
	shellConfig.m_emissiveIntensity = 1.8f;

	m_shellEmitter = new ParticleEmitter( shellConfig );
	g_engine->m_particleSystem->Spawn( m_shellEmitter );

	//-------------------------------------------------------------------------------------------
	// Wind fragments
	ParticleEmitterConfig fragmentConfig;
	fragmentConfig.m_position = position;
	fragmentConfig.m_useLocalSpace = true;
	fragmentConfig.m_spawnOffsetXRange = FloatRange( -0.075f, 0.075f );
	fragmentConfig.m_spawnOffsetYRange = FloatRange( -0.075f, 0.075f );
	fragmentConfig.m_spawnOffsetZRange = FloatRange( -0.075f, 0.075f );
	fragmentConfig.m_yawRange = FloatRange( 0.f, 360.f );
	fragmentConfig.m_pitchRange = FloatRange( -22.f, 22.f );
	fragmentConfig.m_speedRange = FloatRange( 0.06f, 0.14f );
	fragmentConfig.m_rotationDegreesRange = FloatRange( 0.f, 360.f );
	fragmentConfig.m_angularVelocityRange = FloatRange( -320.f, -240.f );
	fragmentConfig.m_lifetimeRange = FloatRange( 0.2f, 0.3f );
	fragmentConfig.m_startSizeRange = FloatRange( 0.46f, 0.62f );
	fragmentConfig.m_endSizeRange = FloatRange( 0.72f, 0.95f );
	fragmentConfig.m_sizeAspect = Vec2( 1.15f, 0.85f );
	fragmentConfig.m_spawnRate = 10.f;
	fragmentConfig.m_emissionDuration = 9999.f;
	fragmentConfig.m_startColor = Rgba8( 255, 240, 170, 220 );
	fragmentConfig.m_endColor = Rgba8( 255, 190, 70, 0 );
	fragmentConfig.m_texturePath = "Data/Textures/VFX/7.png";
	fragmentConfig.m_blendMode = BlendMode::ALPHA;
	fragmentConfig.m_emissiveIntensity = 1.35f;

	m_fragmentEmitter = new ParticleEmitter( fragmentConfig );
	g_engine->m_particleSystem->Spawn( m_fragmentEmitter );

	//-------------------------------------------------------------------------------------------
	// Projectile trail
	ParticleEmitterConfig trailConfig;
	trailConfig.m_position = position;
	trailConfig.m_useLocalSpace = false;
	trailConfig.m_spawnOffsetXRange = FloatRange( -0.05f, 0.05f );
	trailConfig.m_spawnOffsetYRange = FloatRange( -0.05f, 0.05f );
	trailConfig.m_spawnOffsetZRange = FloatRange( -0.05f, 0.05f );
	trailConfig.m_speedRange = FloatRange( 0.f, 0.f );
	trailConfig.m_rotationDegreesRange = FloatRange( 0.f, 360.f );
	trailConfig.m_angularVelocityRange = FloatRange( -45.f, 45.f );
	trailConfig.m_lifetimeRange = FloatRange( 0.24f, 0.38f );
	trailConfig.m_startSizeRange = FloatRange( 0.34f, 0.48f );
	trailConfig.m_endSizeRange = FloatRange( 0.72f, 0.95f );
	trailConfig.m_sizeAspect = Vec2( 1.18f, 0.88f );
	trailConfig.m_spawnRate = 0.f;
	trailConfig.m_emissionDuration = 9999.f;
	trailConfig.m_startColor = Rgba8( 245, 205, 95, 185 );
	trailConfig.m_endColor = Rgba8( 190, 130, 35, 0 );
	trailConfig.m_texturePath = "Data/Textures/VFX/smoke_08_a.png";
	trailConfig.m_blendMode = BlendMode::ALPHA;
	trailConfig.m_emissiveIntensity = 1.05f;

	m_trailEmitter = new ParticleEmitter( trailConfig );
	g_engine->m_particleSystem->Spawn( m_trailEmitter );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindProjectile::Update()
{
	if ( !m_isActive || !m_projectile ) return;

	Vec3 const position = m_projectile->m_position;
	float const distance = ( position - m_previousPosition ).GetLength();
	float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );

	if ( m_shellEmitter )
	{
		m_shellEmitter->m_config.m_position = position;
	}

	if ( m_fragmentEmitter )
	{
		m_fragmentEmitter->m_config.m_position = position;
	}

	if ( m_trailEmitter )
	{
		m_trailEmitter->m_config.m_position = position;
		m_trailEmitter->m_config.m_spawnRate = 0.f;

		if ( distance > 0.001f && deltaSeconds > 0.f )
		{
			float const projectileSpeed = distance / deltaSeconds;
			float trailSpawnRate = projectileSpeed / 0.18f;

			if ( trailSpawnRate < 14.f ) trailSpawnRate = 14.f;
			if ( trailSpawnRate > 52.f ) trailSpawnRate = 52.f;

			m_trailEmitter->m_config.m_spawnRate = trailSpawnRate;
		}
	}

	m_previousPosition = position;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindProjectile::StopWindProjectile()
{
	if ( m_shellEmitter ) m_shellEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_fragmentEmitter ) m_fragmentEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_trailEmitter ) m_trailEmitter->m_config.m_emissionDuration = 0.f;

	m_shellEmitter = nullptr;
	m_fragmentEmitter = nullptr;
	m_trailEmitter = nullptr;
	m_projectile = nullptr;
	m_previousPosition = Vec3::ZERO;
	m_isActive = false;
}