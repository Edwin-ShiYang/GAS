#include "GameplayCue_PoisonProjectile.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/Engine.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_PoisonProjectile::WhileActive( Actor* targetActor, [[ maybe_unused ]] GameplayCueParameters const& params )
{
	StartPoisonProjectile( targetActor );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_PoisonProjectile::OnRemove( [[ maybe_unused ]] Actor* targetActor, [[ maybe_unused ]] GameplayCueParameters const& params )
{
	StopPoisonProjectile();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_PoisonProjectile::StartPoisonProjectile( Actor* targetActor )
{
	if ( m_isActive || !targetActor ) return;

	m_projectile = targetActor;
	m_isActive = true;

	Vec3 const position = m_projectile->m_position;

	ParticleEmitterConfig coreConfig;
	coreConfig.m_position = position;
	coreConfig.m_spawnOffsetXRange = FloatRange( -0.22f, 0.22f );
	coreConfig.m_spawnOffsetYRange = FloatRange( -0.22f, 0.22f );
	coreConfig.m_spawnOffsetZRange = FloatRange( -0.22f, 0.22f );
	coreConfig.m_yawRange = FloatRange( 0.f, 360.f );
	coreConfig.m_pitchRange = FloatRange( 0.f, 0.f );
	coreConfig.m_rollRange = FloatRange( 0.f, 360.f );
	coreConfig.m_speedRange = FloatRange( 0.f, 0.03f );
	coreConfig.m_lifetimeRange = FloatRange( 0.12f, 0.2f );
	coreConfig.m_startSizeRange = FloatRange( 0.5f, 0.85f );
	coreConfig.m_endSizeRange = FloatRange( 0.6f, 0.95f );
	coreConfig.m_spawnRate = 44.f;
	coreConfig.m_emissionDuration = 9999.f;
	coreConfig.m_startColor = Rgba8( 155, 255, 35, 245 );
	coreConfig.m_endColor = Rgba8( 65, 175, 10, 90 );
	coreConfig.m_texturePath = "Data/Textures/VFX/PolygonParticles_Bubble.png";
	coreConfig.m_blendMode = BlendMode::ALPHA;
	coreConfig.m_emissiveIntensity = 0.85f;

	m_coreEmitter = new ParticleEmitter( coreConfig );
	g_engine->m_particleSystem->Spawn( m_coreEmitter );

	ParticleEmitterConfig venomConfig;
	venomConfig.m_position = position;
	venomConfig.m_spawnOffsetXRange = FloatRange( -0.18f, 0.18f );
	venomConfig.m_spawnOffsetYRange = FloatRange( -0.18f, 0.18f );
	venomConfig.m_spawnOffsetZRange = FloatRange( -0.18f, 0.18f );
	venomConfig.m_yawRange = FloatRange( 0.f, 360.f );
	venomConfig.m_pitchRange = FloatRange( -20.f, 20.f );
	venomConfig.m_rollRange = FloatRange( 0.f, 360.f );
	venomConfig.m_speedRange = FloatRange( 0.02f, 0.12f );
	venomConfig.m_lifetimeRange = FloatRange( 0.25f, 0.45f );
	venomConfig.m_startSizeRange = FloatRange( 0.7f, 1.f );
	venomConfig.m_endSizeRange = FloatRange( 1.f, 1.4f );
	venomConfig.m_spawnRate = 22.f;
	venomConfig.m_emissionDuration = 9999.f;
	venomConfig.m_startColor = Rgba8( 95, 210, 20, 185 );
	venomConfig.m_endColor = Rgba8( 35, 55, 20, 0 );
	venomConfig.m_texturePath = "Data/Textures/VFX/PoisonCloudParticle.png";
	venomConfig.m_blendMode = BlendMode::ALPHA;
	venomConfig.m_emissiveIntensity = 0.5f;

	m_venomEmitter = new ParticleEmitter( venomConfig );
	g_engine->m_particleSystem->Spawn( m_venomEmitter );

	ParticleEmitterConfig fumeConfig;
	fumeConfig.m_position = position;
	fumeConfig.m_spawnOffsetXRange = FloatRange( -0.16f, 0.16f );
	fumeConfig.m_spawnOffsetYRange = FloatRange( -0.16f, 0.16f );
	fumeConfig.m_spawnOffsetZRange = FloatRange( -0.16f, 0.16f );
	fumeConfig.m_yawRange = FloatRange( 0.f, 360.f );
	fumeConfig.m_pitchRange = FloatRange( -10.f, 10.f );
	fumeConfig.m_rollRange = FloatRange( 0.f, 360.f );
	fumeConfig.m_speedRange = FloatRange( 0.f, 0.06f );
	fumeConfig.m_lifetimeRange = FloatRange( 0.9f, 1.4f );
	fumeConfig.m_startSizeRange = FloatRange( 0.5f, 0.75f );
	fumeConfig.m_endSizeRange = FloatRange( 1.3f, 1.9f );
	fumeConfig.m_spawnRate = 24.f;
	fumeConfig.m_emissionDuration = 9999.f;
	fumeConfig.m_startColor = Rgba8( 90, 55, 115, 175 );
	fumeConfig.m_endColor = Rgba8( 25, 10, 35, 0 );
	fumeConfig.m_texturePath = "Data/Textures/VFX/PolygonParticles_Fumes_04.png";
	fumeConfig.m_blendMode = BlendMode::ALPHA;
	fumeConfig.m_emissiveIntensity = 0.35f;

	m_fumeEmitter = new ParticleEmitter( fumeConfig );
	g_engine->m_particleSystem->Spawn( m_fumeEmitter );

	ParticleEmitterConfig bubbleConfig;
	bubbleConfig.m_position = position;
	bubbleConfig.m_spawnOffsetXRange = FloatRange( -0.3f, 0.3f );
	bubbleConfig.m_spawnOffsetYRange = FloatRange( -0.3f, 0.3f );
	bubbleConfig.m_spawnOffsetZRange = FloatRange( -0.3f, 0.3f );
	bubbleConfig.m_yawRange = FloatRange( 0.f, 360.f );
	bubbleConfig.m_pitchRange = FloatRange( -60.f, 60.f );
	bubbleConfig.m_rollRange = FloatRange( 0.f, 360.f );
	bubbleConfig.m_speedRange = FloatRange( 0.35f, 1.f );
	bubbleConfig.m_lifetimeRange = FloatRange( 0.4f, 0.75f );
	bubbleConfig.m_startSizeRange = FloatRange( 0.14f, 0.28f );
	bubbleConfig.m_endSizeRange = FloatRange( 0.025f, 0.07f );
	bubbleConfig.m_spawnRate = 18.f;
	bubbleConfig.m_emissionDuration = 9999.f;
	bubbleConfig.m_startColor = Rgba8( 205, 255, 55, 255 );
	bubbleConfig.m_endColor = Rgba8( 65, 185, 10, 0 );
	bubbleConfig.m_texturePath = "Data/Textures/VFX/PolygonParticles_Bubble_02.png";
	bubbleConfig.m_blendMode = BlendMode::ADDITIVE;
	bubbleConfig.m_emissiveIntensity = 1.f;

	m_bubbleEmitter = new ParticleEmitter( bubbleConfig );
	g_engine->m_particleSystem->Spawn( m_bubbleEmitter );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_PoisonProjectile::Update()
{
	if ( !m_isActive || !m_projectile ) return;

	Vec3 const position = m_projectile->m_position;

	if ( m_coreEmitter ) m_coreEmitter->m_config.m_position = position;
	if ( m_venomEmitter ) m_venomEmitter->m_config.m_position = position;
	if ( m_fumeEmitter ) m_fumeEmitter->m_config.m_position = position;
	if ( m_bubbleEmitter ) m_bubbleEmitter->m_config.m_position = position;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_PoisonProjectile::StopPoisonProjectile()
{
	if ( m_coreEmitter ) m_coreEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_venomEmitter ) m_venomEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_fumeEmitter ) m_fumeEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_bubbleEmitter ) m_bubbleEmitter->m_config.m_emissionDuration = 0.f;

	m_coreEmitter = nullptr;
	m_venomEmitter = nullptr;
	m_fumeEmitter = nullptr;
	m_bubbleEmitter = nullptr;
	m_projectile = nullptr;
	m_isActive = false;
}