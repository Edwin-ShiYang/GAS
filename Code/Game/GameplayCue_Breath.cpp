#include "GameplayCue_Breath.hpp"

#include "Character.hpp"
#include "CharacterDefinition.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"
#include "App.hpp"
#include "Game.hpp"

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::WhileActive(
	[[maybe_unused]] Actor* targetActor,
	GameplayCueParameters const& params )
{
	StartBreath( params );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::OnRemove(
	[[maybe_unused]] Actor* targetActor,
	[[maybe_unused]] GameplayCueParameters const& params )
{
	StopBreath();
}

//-----------------------------------------------------------------------------------------------
//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::StartBreath( GameplayCueParameters const& params )
{
	if ( m_fireBreathEmitter )
	{
		return;
	}

	m_ownerCharacter = dynamic_cast< Character* >( params.m_instigator );
	if ( !m_ownerCharacter )
	{
		return;
	}

	SkeletalMeshComponent* skeletalMesh = m_ownerCharacter->GetComponentByClass< SkeletalMeshComponent >();
	if ( !skeletalMesh )
	{
		m_ownerCharacter = nullptr;
		return;
	}

	m_elapsedSeconds = 0.f;

	Vec3 const  breathOrigin = GetBreathOrigin();
	float const initialYaw = m_ownerCharacter->m_orientation.m_yawDegrees + m_startYawOffset;

	ParticleEmitterConfig breathConfig;
	breathConfig.m_position = breathOrigin;

	breathConfig.m_spawnOffsetXRange = FloatRange( 0.f, 0.f );
	breathConfig.m_spawnOffsetYRange = FloatRange( 0.f, 0.f );
	breathConfig.m_spawnOffsetZRange = FloatRange( 0.f, 0.f );

	breathConfig.m_yawRange = FloatRange( initialYaw - 2.f, initialYaw + 2.f );
	breathConfig.m_pitchRange = FloatRange( -3.f, 3.f );
	breathConfig.m_rollRange = FloatRange( 0.f, 360.f );
	breathConfig.m_speedRange = FloatRange( 6.f, 9.f );

	breathConfig.m_lifetimeRange = FloatRange( 0.3f, 0.5f );
	breathConfig.m_startSizeRange = FloatRange( 0.4f, 0.6f );
	breathConfig.m_endSizeRange = FloatRange( 1.f, 1.5f );
	breathConfig.m_sizeAspect = Vec2( 1.5f, 0.75f );

	breathConfig.m_billboardType = BillboardType::FULL_FACING;
	breathConfig.m_spawnRate = 18.f;
	breathConfig.m_emissionDuration = 9999.f;

	switch ( g_app->m_game->m_waveType )
	{
		case 0: // Physical
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/smoke_08_a.png";
			breathConfig.m_startColor = Rgba8( 220, 220, 210, 190 );
			breathConfig.m_endColor = Rgba8( 70, 65, 60, 0 );
			breathConfig.m_blendMode = BlendMode::ALPHA;
			breathConfig.m_emissiveIntensity = 0.25f;
			break;
		}

		case 1: // Fire
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/flame_01_a.png";

			breathConfig.m_startColor = Rgba8( 255, 135, 20, 245 );
			breathConfig.m_endColor = Rgba8( 255, 25, 0, 0 );

			breathConfig.m_startSizeRange = FloatRange( 0.25f, 0.4f );
			breathConfig.m_endSizeRange = FloatRange( 0.5f, 0.85f );
			breathConfig.m_sizeAspect = Vec2( 0.7f, 1.25f );

			breathConfig.m_lifetimeRange = FloatRange( 0.25f, 0.4f );
			breathConfig.m_spawnRate = 30.f;

			breathConfig.m_yawRange = FloatRange( initialYaw - 5.f, initialYaw + 5.f );
			breathConfig.m_pitchRange = FloatRange( -5.f, 5.f );
			breathConfig.m_rollRange = FloatRange( -25.f, 25.f );

			breathConfig.m_billboardType = BillboardType::WORLD_UP_FACING;
			breathConfig.m_blendMode = BlendMode::ADDITIVE;
			breathConfig.m_emissiveIntensity = 2.f;
			break;
		}

		case 2: // Poison
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/PoisonCloudParticle.png";
			breathConfig.m_startColor = Rgba8( 175, 255, 65, 210 );
			breathConfig.m_endColor = Rgba8( 65, 15, 105, 0 );
			breathConfig.m_blendMode = BlendMode::ALPHA;
			breathConfig.m_emissiveIntensity = 0.65f;
			break;
		}

		case 3: // Wind
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/3.png";

			breathConfig.m_startColor = Rgba8( 255, 255, 195, 225 );
			breathConfig.m_endColor = Rgba8( 220, 190, 65, 0 );

			breathConfig.m_startSizeRange = FloatRange( 0.35f, 0.55f );
			breathConfig.m_endSizeRange   = FloatRange( 0.8f, 1.25f );
			breathConfig.m_sizeAspect     = Vec2( 1.2f, 0.8f );

			breathConfig.m_lifetimeRange = FloatRange( 0.35f, 0.55f );
			breathConfig.m_spawnRate     = 24.f;

			breathConfig.m_yawRange   = FloatRange( initialYaw - 4.f, initialYaw + 4.f );
			breathConfig.m_pitchRange = FloatRange( -4.f, 4.f );
			breathConfig.m_rollRange  = FloatRange( 0.f, 360.f );

			breathConfig.m_billboardType     = BillboardType::FULL_FACING;
			breathConfig.m_blendMode         = BlendMode::ALPHA;
			breathConfig.m_emissiveIntensity = 3.5f;
			break;
		}

		case 4: // Frost
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/44.png";
			breathConfig.m_startColor = Rgba8( 225, 250, 255, 235 );
			breathConfig.m_endColor = Rgba8( 40, 100, 255, 0 );
			breathConfig.m_blendMode = BlendMode::ADDITIVE;
			breathConfig.m_emissiveIntensity = 1.15f;
			break;
		}

		case 5: // Lightning
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/scorch_01_a.png";
			breathConfig.m_startColor = Rgba8( 250, 240, 255, 255 );
			breathConfig.m_endColor = Rgba8( 105, 25, 255, 0 );
			breathConfig.m_blendMode = BlendMode::ADDITIVE;
			breathConfig.m_emissiveIntensity = 1.8f;
			break;
		}

		default:
		{
			breathConfig.m_texturePath = "Data/Textures/VFX/flame_01_a.png";
			breathConfig.m_startColor = Rgba8( 255, 135, 20, 245 );
			breathConfig.m_endColor = Rgba8( 255, 25, 0, 0 );
			breathConfig.m_blendMode = BlendMode::ADDITIVE;
			breathConfig.m_emissiveIntensity = 2.f;
			break;
		}
	}

	m_fireBreathEmitter = new ParticleEmitter( breathConfig );
	g_engine->m_particleSystem->Spawn( m_fireBreathEmitter );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::Update()
{
	if ( !m_ownerCharacter || !m_fireBreathEmitter )
	{
		return;
	}

	float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );
	m_elapsedSeconds += deltaSeconds;
	float const fraction = GetClampedZeroToOne( m_elapsedSeconds / m_duration );

	float const angularDisplacement = GetShortestAngularDispDegrees( m_startYawOffset, m_endYawOffset );

	float const sweepOffset = m_startYawOffset + angularDisplacement * fraction;
	float const currentYaw = m_ownerCharacter->m_orientation.m_yawDegrees + sweepOffset;
	m_fireBreathEmitter->m_config.m_position = GetBreathOrigin();
	m_fireBreathEmitter->m_config.m_yawRange = FloatRange( currentYaw - 2.f, currentYaw + 2.f );
}

//-----------------------------------------------------------------------------------------------
Vec3 GameplayCue_Breath::GetBreathOrigin() const
{
	if ( !m_ownerCharacter )
	{
		return Vec3::ZERO;
	}

	SkeletalMeshComponent* skeletalMesh = m_ownerCharacter->GetComponentByClass<SkeletalMeshComponent>();

	if ( !skeletalMesh )
	{
		return m_ownerCharacter->m_position;
	}

	Mat44 finalTransform = m_ownerCharacter->GetModelToWorldTransform();
	Mat44 const& headToModelTransform = skeletalMesh->GetJointToModelTransform("mixamorig:Head" );

	Mat44 offsetTransform;
	offsetTransform.SetTranslation3D( m_ownerCharacter->m_characterDef.m_breathOriginOffset );

	finalTransform.Append( headToModelTransform );
	finalTransform.Append( offsetTransform );

	return finalTransform.GetTranslation3D();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::StopBreath()
{
	if ( m_fireBreathEmitter )
	{
		m_fireBreathEmitter->m_config.m_emissionDuration = 0.f;
	}

	m_fireBreathEmitter = nullptr;
	m_ownerCharacter = nullptr;
	m_elapsedSeconds = 0.f;
}