#include "GameplayCue_FrostProjectile.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/Engine.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_FrostProjectile::WhileActive( Actor* targetActor, [[ maybe_unused ]] GameplayCueParameters const& params )
{
	StartFrostProjectile( targetActor );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FrostProjectile::OnRemove( [[ maybe_unused ]] Actor* targetActor, [[ maybe_unused ]] GameplayCueParameters const& params )
{
	StopFrostProjectile();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FrostProjectile::StartFrostProjectile( Actor* targetActor )
{
	if ( m_isActive || !targetActor ) return;

	m_projectile = targetActor;
	m_isActive = true;

	Vec3 const position = m_projectile->m_position;

	ParticleEmitterConfig coreConfig;
	coreConfig.m_position = position;
	coreConfig.m_spawnOffsetXRange = FloatRange( -0.02f, 0.02f );
	coreConfig.m_spawnOffsetYRange = FloatRange( -0.02f, 0.02f );
	coreConfig.m_spawnOffsetZRange = FloatRange( -0.02f, 0.02f );
	coreConfig.m_yawRange = FloatRange( 0.f, 360.f );
	coreConfig.m_pitchRange = FloatRange( 0.f, 0.f );
	coreConfig.m_rollRange = FloatRange( 0.f, 360.f );
	coreConfig.m_speedRange = FloatRange( 0.f, 0.01f );
	coreConfig.m_lifetimeRange = FloatRange( 0.08f, 0.1f );
	coreConfig.m_startSizeRange = FloatRange( 0.85f, 1.f );
	coreConfig.m_endSizeRange = FloatRange( 0.8f, 0.95f );
	coreConfig.m_spawnRate = 12.f;
	coreConfig.m_emissionDuration = 9999.f;
	coreConfig.m_startColor = Rgba8( 215, 250, 255, 240 );
	coreConfig.m_endColor = Rgba8( 65, 155, 255, 40 );
	coreConfig.m_texturePath = "Data/Textures/VFX/star_04_a.png";
	coreConfig.m_blendMode = BlendMode::ADDITIVE;
	coreConfig.m_emissiveIntensity = 0.85f;

	m_coreEmitter = new ParticleEmitter( coreConfig );
	g_engine->m_particleSystem->Spawn( m_coreEmitter );

	ParticleEmitterConfig auraConfig;
	auraConfig.m_position = position;
	auraConfig.m_spawnOffsetXRange = FloatRange( -0.06f, 0.06f );
	auraConfig.m_spawnOffsetYRange = FloatRange( -0.06f, 0.06f );
	auraConfig.m_spawnOffsetZRange = FloatRange( -0.06f, 0.06f );
	auraConfig.m_yawRange = FloatRange( 0.f, 360.f );
	auraConfig.m_pitchRange = FloatRange( -8.f, 8.f );
	auraConfig.m_rollRange = FloatRange( 0.f, 360.f );
	auraConfig.m_speedRange = FloatRange( 0.f, 0.03f );
	auraConfig.m_lifetimeRange = FloatRange( 0.12f, 0.18f );
	auraConfig.m_startSizeRange = FloatRange( 0.75f, 0.95f );
	auraConfig.m_endSizeRange = FloatRange( 0.95f, 1.15f );
	auraConfig.m_spawnRate = 8.f;
	auraConfig.m_emissionDuration = 9999.f;
	auraConfig.m_startColor = Rgba8( 90, 195, 255, 95 );
	auraConfig.m_endColor = Rgba8( 35, 90, 210, 0 );
	auraConfig.m_texturePath = "Data/Textures/VFX/44.png";
	auraConfig.m_blendMode = BlendMode::ALPHA;
	auraConfig.m_emissiveIntensity = 0.35f;

	m_auraEmitter = new ParticleEmitter( auraConfig );
	g_engine->m_particleSystem->Spawn( m_auraEmitter );

	ParticleEmitterConfig shardConfig;
	shardConfig.m_position = position;
	shardConfig.m_spawnOffsetXRange = FloatRange( -0.25f, 0.25f );
	shardConfig.m_spawnOffsetYRange = FloatRange( -0.25f, 0.25f );
	shardConfig.m_spawnOffsetZRange = FloatRange( -0.25f, 0.25f );
	shardConfig.m_yawRange = FloatRange( 0.f, 360.f );
	shardConfig.m_pitchRange = FloatRange( -65.f, 65.f );
	shardConfig.m_rollRange = FloatRange( 0.f, 360.f );
	shardConfig.m_speedRange = FloatRange( 0.65f, 1.5f );
	shardConfig.m_lifetimeRange = FloatRange( 0.35f, 0.7f );
	shardConfig.m_startSizeRange = FloatRange( 0.07f, 0.15f );
	shardConfig.m_endSizeRange = FloatRange( 0.015f, 0.035f );
	shardConfig.m_spawnRate = 12.f;
	shardConfig.m_emissionDuration = 9999.f;
	shardConfig.m_startColor = Rgba8( 205, 245, 255, 255 );
	shardConfig.m_endColor = Rgba8( 65, 135, 255, 0 );
	shardConfig.m_texturePath = "Data/Textures/VFX/PolygonParticles_Sparkle.png";
	shardConfig.m_blendMode = BlendMode::ADDITIVE;
	shardConfig.m_emissiveIntensity = 1.15f;

	m_shardEmitter = new ParticleEmitter( shardConfig );
	g_engine->m_particleSystem->Spawn( m_shardEmitter );

	ParticleEmitterConfig mistConfig;
	mistConfig.m_position = position;
	mistConfig.m_spawnOffsetXRange = FloatRange( -0.18f, 0.18f );
	mistConfig.m_spawnOffsetYRange = FloatRange( -0.18f, 0.18f );
	mistConfig.m_spawnOffsetZRange = FloatRange( -0.18f, 0.18f );
	mistConfig.m_yawRange = FloatRange( 0.f, 360.f );
	mistConfig.m_pitchRange = FloatRange( -10.f, 10.f );
	mistConfig.m_rollRange = FloatRange( 0.f, 360.f );
	mistConfig.m_speedRange = FloatRange( 0.f, 0.06f );
	mistConfig.m_lifetimeRange = FloatRange( 0.9f, 1.35f );
	mistConfig.m_startSizeRange = FloatRange( 0.45f, 0.7f );
	mistConfig.m_endSizeRange = FloatRange( 1.15f, 1.65f );
	mistConfig.m_spawnRate = 28.f;
	mistConfig.m_emissionDuration = 9999.f;
	mistConfig.m_startColor = Rgba8( 120, 205, 255, 175 );
	mistConfig.m_endColor = Rgba8( 35, 75, 145, 0 );
	mistConfig.m_texturePath = "Data/Textures/VFX/smoke_08_a.png";
	mistConfig.m_blendMode = BlendMode::ALPHA;
	mistConfig.m_emissiveIntensity = 0.45f;

	m_mistEmitter = new ParticleEmitter( mistConfig );
	g_engine->m_particleSystem->Spawn( m_mistEmitter );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FrostProjectile::Update()
{
	if ( !m_isActive || !m_projectile ) return;

	Vec3 const position = m_projectile->m_position;

	if ( m_coreEmitter ) m_coreEmitter->m_config.m_position = position;
	if ( m_auraEmitter ) m_auraEmitter->m_config.m_position = position;
	if ( m_shardEmitter ) m_shardEmitter->m_config.m_position = position;
	if ( m_mistEmitter ) m_mistEmitter->m_config.m_position = position;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_FrostProjectile::StopFrostProjectile()
{
	if ( m_coreEmitter ) m_coreEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_auraEmitter ) m_auraEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_shardEmitter ) m_shardEmitter->m_config.m_emissionDuration = 0.f;
	if ( m_mistEmitter ) m_mistEmitter->m_config.m_emissionDuration = 0.f;

	m_coreEmitter = nullptr;
	m_auraEmitter = nullptr;
	m_shardEmitter = nullptr;
	m_mistEmitter = nullptr;
	m_projectile = nullptr;
	m_isActive = false;
}