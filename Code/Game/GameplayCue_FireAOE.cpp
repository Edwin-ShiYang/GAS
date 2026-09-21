#include "GameplayCue_FireAOE.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/ParticleSystem/ParticleEmitter.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/VFX/SpriteSheetEffect.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_FireAOE::OnExecute( Actor* targetActor, [[ maybe_unused ]] GameplayCueParameters const& params )
{
	if ( !targetActor )
	{
		return;
	}

	Vec3 const         position = targetActor->m_position;
	Vec3 const         explosionOffsets [] = { Vec3( 0.8f, 0.f, 0.f ), Vec3( -0.8f, 0.f, 0.f ), Vec3( 0.4f, 0.7f, 0.f ), Vec3( -0.4f, 0.7f, 0.f ), Vec3( 0.4f, -0.7f, 0.f ), Vec3( -0.4f, -0.7f, 0.f ) };

	SpriteSheetEffect* groundCircle = new SpriteSheetEffect( "Data/Textures/VFX/PolygonParticles_RitualCircle_01.png", IntVec2( 1, 1 ), 0, 0, 1.f, SpriteAnimPlaybackType::ONCE );
	groundCircle->m_position = position + Vec3( 0.f, 0.f, 0.03f );
	groundCircle->m_size = Vec2( 5.f, 5.f );
	groundCircle->m_tint = Rgba8( 255, 65, 8, 170 );
	groundCircle->m_lifeSpan = 1.6f;
	groundCircle->m_emissiveIntensity = 0.65f;
	groundCircle->m_renderMode = SpriteSheetEffectRenderMode::GROUND_PLANE;
	groundCircle->m_blendMode = SpriteSheetEffectBlendMode::ALPHA;
	g_engine->m_vfxSystem->SpawnSpriteSheetEffect( groundCircle );

	ParticleEmitterConfig flashConfig;
	flashConfig.m_position = position + Vec3( 0.f, 0.f, 1.f );
	flashConfig.m_spawnOffsetXRange = FloatRange( -0.25f, 0.25f );
	flashConfig.m_spawnOffsetYRange = FloatRange( -0.25f, 0.25f );
	flashConfig.m_spawnOffsetZRange = FloatRange( -0.2f, 0.3f );
	flashConfig.m_yawRange = FloatRange( 0.f, 360.f );
	flashConfig.m_pitchRange = FloatRange( -50.f, 20.f );
	flashConfig.m_rollRange = FloatRange( 0.f, 360.f );
	flashConfig.m_speedRange = FloatRange( 0.f, 0.8f );
	flashConfig.m_lifetimeRange = FloatRange( 0.18f, 0.3f );
	flashConfig.m_startSizeRange = FloatRange( 0.8f, 1.2f );
	flashConfig.m_endSizeRange = FloatRange( 2.6f, 3.4f );
	flashConfig.m_startColor = Rgba8( 255, 220, 120, 235 );
	flashConfig.m_endColor = Rgba8( 255, 60, 5, 0 );
	flashConfig.m_texturePath = "Data/Textures/VFX/effect_01_a.png";
	flashConfig.m_blendMode = BlendMode::ADDITIVE;
	flashConfig.m_emissiveIntensity = 1.35f;

	ParticleEmitter* flash = new ParticleEmitter( flashConfig );
	flash->SpawnBurst( 3 );
	g_engine->m_particleSystem->Spawn( flash );

	ParticleEmitterConfig hotCoreConfig;
	hotCoreConfig.m_yawRange = FloatRange( 0.f, 360.f );
	hotCoreConfig.m_pitchRange = FloatRange( -75.f, -30.f );
	hotCoreConfig.m_rollRange = FloatRange( 0.f, 360.f );
	hotCoreConfig.m_speedRange = FloatRange( 0.7f, 2.f );
	hotCoreConfig.m_lifetimeRange = FloatRange( 0.65f, 1.05f );
	hotCoreConfig.m_startSizeRange = FloatRange( 0.55f, 0.85f );
	hotCoreConfig.m_endSizeRange = FloatRange( 1.3f, 1.9f );
	hotCoreConfig.m_startColor = Rgba8( 255, 175, 45, 225 );
	hotCoreConfig.m_endColor = Rgba8( 210, 30, 0, 0 );
	hotCoreConfig.m_texturePath = "Data/Textures/VFX/fire_01_a.png";
	hotCoreConfig.m_blendMode = BlendMode::ALPHA;
	hotCoreConfig.m_emissiveIntensity = 0.95f;

	for ( Vec3 const& offset : explosionOffsets )
	{
		ParticleEmitterConfig localCoreConfig = hotCoreConfig;
		localCoreConfig.m_position = position + offset + Vec3( 0.f, 0.f, 0.5f );

		ParticleEmitter* hotCore = new ParticleEmitter( localCoreConfig );
		hotCore->SpawnBurst( 2 );
		g_engine->m_particleSystem->Spawn( hotCore );
	}

	ParticleEmitterConfig outerExplosionConfig;
	outerExplosionConfig.m_position = position + Vec3( 0.f, 0.f, 0.45f );
	outerExplosionConfig.m_spawnOffsetXRange = FloatRange( -0.8f, 0.8f );
	outerExplosionConfig.m_spawnOffsetYRange = FloatRange( -0.8f, 0.8f );
	outerExplosionConfig.m_spawnOffsetZRange = FloatRange( 0.f, 0.45f );
	outerExplosionConfig.m_yawRange = FloatRange( 0.f, 360.f );
	outerExplosionConfig.m_pitchRange = FloatRange( -65.f, -20.f );
	outerExplosionConfig.m_rollRange = FloatRange( 0.f, 360.f );
	outerExplosionConfig.m_speedRange = FloatRange( 1.8f, 4.f );
	outerExplosionConfig.m_lifetimeRange = FloatRange( 0.7f, 1.2f );
	outerExplosionConfig.m_startSizeRange = FloatRange( 0.35f, 0.65f );
	outerExplosionConfig.m_endSizeRange = FloatRange( 0.9f, 1.5f );
	outerExplosionConfig.m_startColor = Rgba8( 255, 95, 8, 205 );
	outerExplosionConfig.m_endColor = Rgba8( 125, 5, 0, 0 );
	outerExplosionConfig.m_texturePath = "Data/Textures/VFX/fire_02_a.png";
	outerExplosionConfig.m_blendMode = BlendMode::ALPHA;
	outerExplosionConfig.m_emissiveIntensity = 0.8f;

	ParticleEmitter* outerExplosion = new ParticleEmitter( outerExplosionConfig );
	outerExplosion->SpawnBurst( 18 );
	g_engine->m_particleSystem->Spawn( outerExplosion );

	ParticleEmitterConfig fireWaveConfig;
	fireWaveConfig.m_position = position + Vec3( 0.f, 0.f, 0.12f );
	fireWaveConfig.m_spawnOffsetXRange = FloatRange( -0.2f, 0.2f );
	fireWaveConfig.m_spawnOffsetYRange = FloatRange( -0.2f, 0.2f );
	fireWaveConfig.m_spawnOffsetZRange = FloatRange( 0.f, 0.1f );
	fireWaveConfig.m_yawRange = FloatRange( 0.f, 360.f );
	fireWaveConfig.m_pitchRange = FloatRange( -7.f, 5.f );
	fireWaveConfig.m_rollRange = FloatRange( 0.f, 360.f );
	fireWaveConfig.m_speedRange = FloatRange( 4.f, 7.f );
	fireWaveConfig.m_lifetimeRange = FloatRange( 0.5f, 0.85f );
	fireWaveConfig.m_startSizeRange = FloatRange( 0.2f, 0.4f );
	fireWaveConfig.m_endSizeRange = FloatRange( 0.7f, 1.2f );
	fireWaveConfig.m_startColor = Rgba8( 255, 105, 10, 200 );
	fireWaveConfig.m_endColor = Rgba8( 130, 5, 0, 0 );
	fireWaveConfig.m_texturePath = "Data/Textures/VFX/FireCloudParticle.png";
	fireWaveConfig.m_blendMode = BlendMode::ALPHA;
	fireWaveConfig.m_emissiveIntensity = 0.8f;

	ParticleEmitter* fireWave = new ParticleEmitter( fireWaveConfig );
	fireWave->SpawnBurst( 24 );
	g_engine->m_particleSystem->Spawn( fireWave );

	ParticleEmitterConfig sparkConfig;
	sparkConfig.m_position = position + Vec3( 0.f, 0.f, 0.6f );
	sparkConfig.m_spawnOffsetXRange = FloatRange( -0.4f, 0.4f );
	sparkConfig.m_spawnOffsetYRange = FloatRange( -0.4f, 0.4f );
	sparkConfig.m_spawnOffsetZRange = FloatRange( 0.f, 0.35f );
	sparkConfig.m_yawRange = FloatRange( 0.f, 360.f );
	sparkConfig.m_pitchRange = FloatRange( -60.f, 5.f );
	sparkConfig.m_rollRange = FloatRange( 0.f, 360.f );
	sparkConfig.m_speedRange = FloatRange( 6.f, 11.f );
	sparkConfig.m_lifetimeRange = FloatRange( 0.45f, 1.f );
	sparkConfig.m_startSizeRange = FloatRange( 0.04f, 0.12f );
	sparkConfig.m_endSizeRange = FloatRange( 0.01f, 0.025f );
	sparkConfig.m_startColor = Rgba8( 255, 225, 100, 240 );
	sparkConfig.m_endColor = Rgba8( 255, 40, 0, 0 );
	sparkConfig.m_texturePath = "Data/Textures/VFX/PolygonParticles_Sparkle.png";
	sparkConfig.m_blendMode = BlendMode::ADDITIVE;
	sparkConfig.m_emissiveIntensity = 1.8f;

	ParticleEmitter* sparks = new ParticleEmitter( sparkConfig );
	sparks->SpawnBurst( 38 );
	g_engine->m_particleSystem->Spawn( sparks );

	ParticleEmitterConfig smokeBurstConfig;
	smokeBurstConfig.m_position = position + Vec3( 0.f, 0.f, 0.55f );
	smokeBurstConfig.m_spawnOffsetXRange = FloatRange( -0.9f, 0.9f );
	smokeBurstConfig.m_spawnOffsetYRange = FloatRange( -0.9f, 0.9f );
	smokeBurstConfig.m_spawnOffsetZRange = FloatRange( 0.f, 0.5f );
	smokeBurstConfig.m_yawRange = FloatRange( 0.f, 360.f );
	smokeBurstConfig.m_pitchRange = FloatRange( -85.f, -55.f );
	smokeBurstConfig.m_rollRange = FloatRange( 0.f, 360.f );
	smokeBurstConfig.m_speedRange = FloatRange( 0.5f, 1.3f );
	smokeBurstConfig.m_lifetimeRange = FloatRange( 1.4f, 2.4f );
	smokeBurstConfig.m_startSizeRange = FloatRange( 0.5f, 0.85f );
	smokeBurstConfig.m_endSizeRange = FloatRange( 1.4f, 2.4f );
	smokeBurstConfig.m_startColor = Rgba8( 70, 52, 42, 145 );
	smokeBurstConfig.m_endColor = Rgba8( 18, 14, 12, 0 );
	smokeBurstConfig.m_texturePath = "Data/Textures/VFX/smoke_07_strong_a.png";
	smokeBurstConfig.m_blendMode = BlendMode::ALPHA;
	smokeBurstConfig.m_emissiveIntensity = 0.15f;

	ParticleEmitter* smokeBurst = new ParticleEmitter( smokeBurstConfig );
	smokeBurst->SpawnBurst( 10 );
	g_engine->m_particleSystem->Spawn( smokeBurst );

	ParticleEmitterConfig smokeConfig;
	smokeConfig.m_position = position + Vec3( 0.f, 0.f, 0.45f );
	smokeConfig.m_spawnOffsetXRange = FloatRange( -1.25f, 1.25f );
	smokeConfig.m_spawnOffsetYRange = FloatRange( -1.25f, 1.25f );
	smokeConfig.m_spawnOffsetZRange = FloatRange( 0.f, 0.5f );
	smokeConfig.m_yawRange = FloatRange( 0.f, 360.f );
	smokeConfig.m_pitchRange = FloatRange( -88.f, -65.f );
	smokeConfig.m_rollRange = FloatRange( 0.f, 360.f );
	smokeConfig.m_speedRange = FloatRange( 0.35f, 1.f );
	smokeConfig.m_lifetimeRange = FloatRange( 1.8f, 3.f );
	smokeConfig.m_startSizeRange = FloatRange( 0.45f, 0.8f );
	smokeConfig.m_endSizeRange = FloatRange( 1.4f, 2.5f );
	smokeConfig.m_spawnRate = 7.f;
	smokeConfig.m_emissionDuration = 1.5f;
	smokeConfig.m_startColor = Rgba8( 60, 46, 38, 120 );
	smokeConfig.m_endColor = Rgba8( 15, 12, 10, 0 );
	smokeConfig.m_texturePath = "Data/Textures/VFX/smoke_07_strong_a.png";
	smokeConfig.m_blendMode = BlendMode::ALPHA;
	smokeConfig.m_emissiveIntensity = 0.1f;

	ParticleEmitter* smoke = new ParticleEmitter( smokeConfig );
	g_engine->m_particleSystem->Spawn( smoke );
}