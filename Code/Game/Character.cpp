#include "Game/Character.hpp"

#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Controller.hpp"
#include "Game/Equipment.hpp"
#include "Game/Game.hpp"
#include "Game/GameDamageRules.hpp"
#include "Game/GameHitReaction.hpp"
#include "Game/GameTargeting.hpp"
#include "Game/GameplayAbility_Configured.hpp"
#include "Game/SkeletalMeshDefinition.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"

#include "Engine/Animation/Animator.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Core/VertexUtils.hpp"

#include "Engine/GameFramework/CylinderComponent.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include "Engine/Math/MathUtils.hpp"
#include "Engine/Math/Vec4.hpp"

#include "Engine/Model/ModelAssets.hpp"
#include "Engine/Model/ModelImporter.hpp"

#include "Engine/Renderer/BitmapFont.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

static float CalculateCharacterAbilityCooldown( AbilitySystemComponent const& asc, GameplayAbilitySpec const& spec )
{
	double cooldownDuration = spec.m_cooldownDuration;
	if ( auto const* ability = dynamic_cast< GameplayAbility_Configured const* >( spec.m_instance ) )
	{
		float const rate = ability->GetLastActivationPlaybackRate();
		if ( ConfiguredAbilityDefinition::IsValidAnimationPlaybackRate( rate ) )
		{
			cooldownDuration /= rate;
		}
	}

	static GameplayAttribute const cooldownReductionAttribute( "CooldownReduction" );
	float const reduction = asc.GetNumericAttribute( cooldownReductionAttribute );
	if ( !std::isfinite( reduction ) || reduction <= 0.f )
	{
		return static_cast< float >( cooldownDuration );
	}

	double const multiplier = 1.0 - static_cast< double >( ( std::min )( reduction, 1.f ) );
	return static_cast< float >( cooldownDuration * multiplier );
}

Character::Character( Game* game, CharacterDefinition const& definition )
	: m_game( game )
	, m_definition( definition )
	, m_primaryAbility( definition.m_primaryAbility )
	, m_healthBarVisibleUntil( -std::numeric_limits< double >::infinity() )
{
	m_skeletalMeshDef = SkeletalMeshDefinition::GetDefinitionById( m_definition.m_skeletalMesh );

	GUARANTEE_OR_DIE( m_skeletalMeshDef != nullptr, "SkeletalMeshDefinition is not found" );

	for ( EquipmentDefinition const* weaponDef : m_definition.m_weaponDefs )
	{
		if ( !weaponDef )
		{
			continue;
		}

		m_equipments.push_back( new Equipment( this, *weaponDef ) );
	}

	GUARANTEE_OR_DIE( m_definition.m_ascDef != nullptr, "AbilitySystemComponentDefinition is not found" );
	GUARANTEE_OR_DIE( m_definition.m_factionTag.IsValid(), "Character requires a valid faction tag" );

	GameplayTagManager& tagManager = GameplayTagManager::Get();
	if ( m_definition.m_factionTag == tagManager.RequestTag( "Faction.Enemy" ) &&
		 ( m_definition.m_aiEnabled || !m_primaryAbility.empty() ) )
	{

		AbilitySystemComponentDefinition ascDefinition = *m_definition.m_ascDef;
		GameplayTag const primaryAbilityTag = tagManager.RequestTag( m_primaryAbility );
		GameplayAbilityDefinition const* primaryAbilityDefinition = GameplayAbilityDefinition::GetDefinitionByTag( primaryAbilityTag );
		GUARANTEE_OR_DIE( primaryAbilityDefinition != nullptr, "Enemy primary ability definition is not loaded" );

		bool hasPrimaryAbility = false;
		for ( GrantedAbilityDefinition const& grant : ascDefinition.m_grantedAbilityDefs )
		{
			if ( grant.m_abilityDef && grant.m_abilityDef->m_tag == primaryAbilityTag )
			{
				hasPrimaryAbility = true;
				break;
			}
		}
		if ( !hasPrimaryAbility )
		{
			GrantedAbilityDefinition primaryGrant;
			primaryGrant.m_abilityDef = primaryAbilityDefinition;
			ascDefinition.m_grantedAbilityDefs.push_back( primaryGrant );
		}

		m_asc = new AbilitySystemComponent( this, ascDefinition );
	}
	else
	{
		m_asc = new AbilitySystemComponent( this, *m_definition.m_ascDef );
	}
	AddComponent( m_asc );
	m_asc->SetAbilityCooldownCallback( CalculateCharacterAbilityCooldown );

	m_asc->AddTag( m_definition.m_factionTag );

	SkeletalModel const& skeletalModel = g_engine->m_modelAssets->CreateOrGetSkeletalModel( m_skeletalMeshDef->m_filePath );

	SkeletalMeshComponent* skeletalMeshComponent = new SkeletalMeshComponent( this, skeletalModel );
	skeletalMeshComponent->m_animator->Initialize( m_definition.m_animationGraphDef, m_definition.m_animationSetDef );
	AddComponent( skeletalMeshComponent );

	m_toEngineMatrix = ModelImporter::MakeToEngineMatrix( m_skeletalMeshDef->m_axes.at( "x" ), m_skeletalMeshDef->m_axes.at( "y" ), m_skeletalMeshDef->m_axes.at( "z" ) );

	CylinderComponent* cylinderComponent = new CylinderComponent( this, 0.f, 1.8f, 0.5f );
	AddComponent( cylinderComponent );

	MovementComponent* movementComponent = new MovementComponent( this );
	AddComponent( movementComponent );

	m_projectileSpawnPoint.m_position = m_definition.m_projectileSpawnOffset;

	m_hitReaction = std::make_unique< GameHitReaction >( *this );
	GameDamageRules::Bind( *m_asc, GameAttributes::Health, [ this ] ( GameDamageResult const& result )
		{
			if ( m_game )
			{
				if ( m_game->m_clock && std::isfinite( result.m_actualDamage ) && result.m_actualDamage > 0.f &&
					 result.m_targetActorHandle == m_handle && m_game->GetActorByHandle( m_handle ) == this )
				{
					double const now = m_game->m_clock->GetTotalSeconds();
					if ( std::isfinite( now ) )
					{
						m_healthBarVisibleUntil = now + 2.0;
					}
				}

				float height = 1.8f;
				if ( CylinderComponent const* cylinder = GetComponentByClass< CylinderComponent >() )
				{
					height = (std::max)( cylinder->m_start * cylinder->m_scale.z, cylinder->m_end * cylinder->m_scale.z );
				}
				m_game->QueueDamageNumber( m_position + Vec3( 0.f, 0.f, height + 0.2f ), result );
			}
			if ( m_hitReaction )
			{
				m_hitReaction->QueueDamage( result );
			}
			if ( m_game )
			{
				m_game->HandleResolvedDamage( result );
			}
		} );
}

//-----------------------------------------------------------------------------------------------
Character::~Character()
{
	ReleaseLocomotionBlend();
	ReleaseLocomotionPlaybackRate();
	StopKnockback();
	m_hitReaction.reset();
	m_asc->SetGameplayEffectExecutionCallbacks( {}, {} );
	m_asc->SetAbilityCooldownCallback( {} );

	for ( Equipment* equipment : m_equipments )
	{
		delete equipment;
	}

	m_equipments.clear();
}

//-----------------------------------------------------------------------------------------------
void Character::Update()
{
	UpdateDeathState();
	m_hitReaction->Update();
	UpdateLocomotionBlend();

	if ( m_isDead )
	{
		ReleaseLocomotionPlaybackRate();
		StopKnockback();
		return;
	}

	Vec2 const positionBeforeUpdate = m_position.GetXY();
	UpdateLocomotionPlaybackRate();
	Actor::Update();

	UpdateDeathState();
	if ( m_deathStarted && m_hitReaction )
	{
		m_hitReaction->StopForDeath();
	}

	SkeletalMeshComponent* skeletalMeshComponent = GetComponentByClass< SkeletalMeshComponent >();
	MovementComponent* movementComponent = GetComponentByClass< MovementComponent >();
	CylinderComponent* cylinderComponent = GetComponentByClass< CylinderComponent >();

	if ( cylinderComponent )
	{
		cylinderComponent->m_debugRender = m_game && m_game->m_showDebugRender;
	}

	if ( skeletalMeshComponent && skeletalMeshComponent->m_animator )
	{
		Vec3 const localRootMotion = skeletalMeshComponent->m_animator->ConsumeRootMotionDelta();

		if ( !m_deathStarted && !m_isDead && !IsKnockedBack() )
		{
			Vec3 const engineRootMotion = m_toEngineMatrix.TransformVectorQuantity3D( localRootMotion );
			Mat44 const characterRotation = m_orientation.GetAsMatrix_IFwd_JLeft_KUp();

			Vec3 worldRootMotion = characterRotation.TransformVectorQuantity3D( engineRootMotion );
			worldRootMotion.z = 0.f;

			m_position += worldRootMotion;
		}
	}

	if ( IsKnockedBack() )
	{
		UpdateKnockback( positionBeforeUpdate, movementComponent );
		return;
	}

	if ( !movementComponent )
	{
		return;
	}

	if ( m_deathStarted || m_isDead || ( m_asc && m_asc->HasActiveAbility() && !AllowsMovementWhileCasting() ) )
	{
		movementComponent->m_velocity = Vec3::ZERO;
		return;
	}

	float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );

	m_position += movementComponent->m_velocity * deltaSeconds;
}

//-----------------------------------------------------------------------------------------------
GameplayAbility_Configured* Character::GetMovementCast() const
{
	if ( m_deathStarted || m_isDead || IsKnockedBack() || !m_game || m_game->GetActorByHandle( m_handle ) != this ||
		 !m_asc || m_asc->GetOwner() != this || !m_asc->m_attributeSet )
	{
		return nullptr;
	}
	float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
	GameplayTagManager& tags = GameplayTagManager::Get();
	if ( !std::isfinite( health ) || health <= 0.f || m_asc->HasTag( tags.RequestTag( "State.Stunned" ) ) || m_asc->HasTag( tags.RequestTag( "State.Displaced" ) ) )
	{
		return nullptr;
	}
	GameplayAbility_Configured* active = nullptr;
	for ( GameplayAbilitySpec const& spec : m_asc->m_grantedAbilitySpecs )
	{
		if ( !spec.m_instance || !spec.m_instance->m_isActive )
		{
			continue;
		}
		if ( spec.m_instance->m_ownerASC != m_asc || !spec.m_definition || spec.m_instance->m_definition != spec.m_definition )
		{
			return nullptr;
		}
		if ( active )
		{
			return nullptr;
		}
		active = dynamic_cast< GameplayAbility_Configured* >( spec.m_instance );
		if ( !active )
		{
			return nullptr;
		}
	}
	return active;
}

//-----------------------------------------------------------------------------------------------
bool Character::AllowsMovementWhileCasting() const
{
	GameplayAbility_Configured const* active = GetMovementCast();
	return active && active->AllowsMovementWhileCasting();
}

//-----------------------------------------------------------------------------------------------
static bool CalculateLocomotionWeights( Vec3 const& velocity, EulerAngles const& orientation, std::vector< float >& weights )
{
	double const cosYaw = CosDegrees( orientation.m_yawDegrees );
	double const sinYaw = SinDegrees( orientation.m_yawDegrees );
	double const x = velocity.x;
	double const y = velocity.y;
	double const longitudinal = x * cosYaw + y * sinYaw;
	double const lateral = -x * sinYaw + y * cosYaw;
	double const sum = std::abs( longitudinal ) + std::abs( lateral );
	if ( !std::isfinite( sum ) || sum <= 0.0 )
	{
		return false;
	}
	weights.resize( 4 );
	weights[ 0 ] = static_cast< float >( ( std::max )(  longitudinal, 0.0 ) / sum );
	weights[ 1 ] = static_cast< float >( ( std::max )( -longitudinal, 0.0 ) / sum );
	weights[ 2 ] = static_cast< float >( ( std::max )(  lateral, 0.0 ) / sum );
	weights[ 3 ] = static_cast< float >( ( std::max )( -lateral, 0.0 ) / sum );
	return true;
}

//-----------------------------------------------------------------------------------------------
void Character::ReleaseLocomotionBlend()
{
	auto const lifetime = m_directionalBlendLifetime.lock();
	if ( lifetime && lifetime->m_animator && lifetime->m_handle == m_directionalBlendHandle )
	{
		lifetime->m_animator->UnbindStateBlend( lifetime->m_handle );
	}
	m_directionalBlendLifetime.reset();
	m_directionalBlendHandle = 0;
}

//-----------------------------------------------------------------------------------------------
void Character::UpdateLocomotionBlend()
{
	LocomotionAnimationSettings const& settings = m_definition.m_locomotion;
	if ( settings.m_stateId.empty() )
	{
		ReleaseLocomotionBlend();
		return;
	}
	auto const* mesh = GetComponentByClass< SkeletalMeshComponent >();
	auto const* movement = GetComponentByClass< MovementComponent >();
	if ( !m_asc || m_asc->GetOwner() != this || !mesh || mesh->GetOwner() != this || !mesh->m_animator ||
		!movement || movement->GetOwner() != this || !m_game || m_game->GetActorByHandle( m_handle ) != this )
	{
		ReleaseLocomotionBlend();
		return;
	}
	Animator& animator = *mesh->m_animator;
	if ( animator.m_animationSetDef != m_definition.m_animationSetDef || !animator.m_stateMachine.m_graphDef ||
		animator.m_stateMachine.m_graphDef != m_definition.m_animationGraphDef || animator.m_skeletalModel != &mesh->m_skeletalModel )
	{
		ReleaseLocomotionBlend();
		return;
	}
	auto const lifetime = m_directionalBlendLifetime.lock();
	if ( !lifetime || lifetime->m_animator != &animator || lifetime->m_handle != m_directionalBlendHandle )
	{
		ReleaseLocomotionBlend();
		std::vector< AnimStateBlendSample > samples;
		samples.reserve( settings.m_samples.size() );
		for ( LocomotionAnimationSample const& sample : settings.m_samples )
		{
			samples.push_back( { sample.m_sequenceId, sample.m_phaseOffset } );
		}
		int const stateIndex = animator.m_stateMachine.m_graphDef->GetAnimationStateDefinitionIndexById( settings.m_stateId );
		m_directionalBlendHandle = animator.BindStateBlend( stateIndex, samples, settings.m_blendSeconds );
		if ( m_directionalBlendHandle == 0 )
		{
			return;
		}
		m_directionalBlendLifetime = animator.GetStateBlendLifetime( m_directionalBlendHandle );
		if ( !m_directionalWeights.empty() )
		{
			animator.SetStateBlendWeights( m_directionalBlendHandle, m_directionalWeights );
		}
	}
	if ( m_isDead || m_deathStarted || IsKnockedBack() || ( m_asc->HasActiveAbility() && !AllowsMovementWhileCasting() ) )
	{
		return;
	}
	if ( CalculateLocomotionWeights( movement->m_velocity, m_orientation, m_directionalWeights ) )
	{
		animator.SetStateBlendWeights( m_directionalBlendHandle, m_directionalWeights );
	}
}

//-----------------------------------------------------------------------------------------------
void Character::ReleaseLocomotionPlaybackRate()
{
	SkeletalMeshComponent* mesh = GetComponentByClass< SkeletalMeshComponent >();
	if ( mesh && mesh->GetOwner() == this && mesh->m_animator == m_locomotionAnimator && m_locomotionPlaybackRateHandle != 0 )
	{
		m_locomotionAnimator->UnbindStatePlaybackRate( m_locomotionPlaybackRateHandle );
	}
	m_locomotionAnimator = nullptr;
	m_locomotionPlaybackRateHandle = 0;
}

//-----------------------------------------------------------------------------------------------
void Character::UpdateLocomotionPlaybackRate()
{
	MovementCastAnimationSettings const& settings = m_definition.m_movementCasting;
	SkeletalMeshComponent* mesh = GetComponentByClass< SkeletalMeshComponent >();
	MovementComponent const* movement = GetComponentByClass< MovementComponent >();
	if ( !m_asc || m_asc->GetOwner() != this || !m_asc->m_attributeSet || m_deathStarted || m_isDead || IsKnockedBack() ||
		 !mesh || mesh->GetOwner() != this || !mesh->m_animator || !movement || movement->GetOwner() != this ||
		 !std::isfinite( settings.m_referenceSpeed ) || settings.m_referenceSpeed <= 0.f ||
		 !m_game || m_game->GetActorByHandle( m_handle ) != this )
	{
		ReleaseLocomotionPlaybackRate();
		return;
	}
	float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
	GameplayTagManager& tags = GameplayTagManager::Get();
	if ( !std::isfinite( health ) || health <= 0.f || m_asc->HasTag( tags.RequestTag( "State.Stunned" ) ) ||
		 m_asc->HasTag( tags.RequestTag( "State.Displaced" ) ) || ( m_asc->HasActiveAbility() && !AllowsMovementWhileCasting() ) ||
		 !ConfiguredAbilityAnimation::CanPlayIndependent( *mesh->m_animator, settings ) )
	{
		ReleaseLocomotionPlaybackRate();
		return;
	}
	double const speed = std::hypot( static_cast< double >( movement->m_velocity.x ), static_cast< double >( movement->m_velocity.y ) );
	if ( !std::isfinite( speed ) || speed <= 0.0001 )
	{
		ReleaseLocomotionPlaybackRate();
		return;
	}
	float const rate = static_cast< float >( ( std::clamp )( speed / settings.m_referenceSpeed, 0.1, 4.0 ) );
	Animator& animator = *mesh->m_animator;
	if ( m_locomotionAnimator != &animator )
	{
		ReleaseLocomotionPlaybackRate();
		m_locomotionAnimator = &animator;
	}
	if ( m_locomotionPlaybackRateHandle != 0 && animator.SetStatePlaybackRate( m_locomotionPlaybackRateHandle, rate ) )
	{
		return;
	}
	int const stateIndex = animator.m_stateMachine.m_graphDef->GetAnimationStateDefinitionIndexById( settings.m_locomotionSequenceId );
	m_locomotionPlaybackRateHandle = animator.TryBindStatePlaybackRate( stateIndex, rate );
}

void Character::Render() const
{
	g_engine->m_render->BindShader( ShaderType::PBRLitSkinned );
	g_engine->m_render->SetMaterialConstants( m_skeletalMeshDef->m_metallic, m_skeletalMeshDef->m_roughness, m_skeletalMeshDef->m_ambientOcclusion, m_skeletalMeshDef->m_emissiveIntensity );

	Actor::Render();

	g_engine->m_render->UnbindPBRTextures();

	if ( m_game && m_game->m_showDebugRender && m_asc )
	{
		m_asc->DebugRender();
	}
}

float Character::GetEliteHealth() const
{
	if ( !m_definition.m_isElite || m_deathStarted || m_isDead || !m_asc )
	{
		return 0.f;
	}

	float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) ? health : 0.f;
}

void Character::RenderEliteGlow() const
{
	if ( m_definition.m_isElite )
	{
		RenderRimGlow( m_definition.m_eliteColor, m_definition.m_eliteRimWidth, m_definition.m_eliteGlowIntensity );
	}
}

void Character::RenderHoverGlow() const
{
	if ( m_definition.m_isElite )
	{
		RenderRimGlow( m_definition.m_eliteColor, 0.24f, 1.10f );
		return;
	}

	RenderRimGlow( Rgba8( 255, 64, 64 ), 0.58f, 3.00f );
}

void Character::RenderRimGlow( Rgba8 const& color, float width, float intensity ) const
{
	if ( m_deathStarted || m_isDead || !m_asc || !g_engine || !g_engine->m_render ||
		 !std::isfinite( width ) || width <= 0.f || !std::isfinite( intensity ) || intensity <= 0.f )
	{
		return;
	}

	float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
	if ( !std::isfinite( health ) || health <= 0.f )
	{
		return;
	}

	SkeletalMeshComponent const* mesh = GetComponentByClass< SkeletalMeshComponent >();
	if ( !mesh || mesh->GetOwner() != this )
	{
		return;
	}

	Renderer& renderer = *g_engine->m_render;
	BlendMode const previousBlend = renderer.m_desiredBlendMode;
	DepthMode const previousDepth = renderer.m_desiredDepthMode;
	RasterizerMode const previousRasterizer = renderer.m_desiredRasterizerMode;

	renderer.BindShader( renderer.CreateOrGetShader( "Data/Shaders/EliteGlowSkinned", VertexLayoutType::Skinned ) );
	renderer.SetMaterialConstants( width, 0.f, 0.f, intensity, color );
	renderer.SetBlendMode( BlendMode::ADDITIVE );
	renderer.SetDepthMode( DepthMode::READ_ONLY_LESS_EQUAL );
	renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_BACK );
	mesh->Render();

	renderer.SetBlendMode( previousBlend );
	renderer.SetDepthMode( previousDepth );
	renderer.SetRasterizerMode( previousRasterizer );
	renderer.UnbindPBRTextures();
	renderer.SetMaterialConstants();
	renderer.SetModelConstants();
	renderer.BindShader( ShaderType::Default );
}

static bool TryProjectOverlayAnchor( Camera const& worldCamera, Camera const& screenCamera, Vec3 const& worldPosition,
	Vec2& screenMins, Vec2& screenMaxs, Vec2& anchor )
{
	if ( !std::isfinite( worldPosition.x ) || !std::isfinite( worldPosition.y ) || !std::isfinite( worldPosition.z ) )
	{
		return false;
	}

	Mat44 worldToClip = worldCamera.GetRenderToClipTransform();
	worldToClip.Append( worldCamera.GetCameraToRenderTransform() );
	worldToClip.Append( worldCamera.GetWorldToCameraTransform() );
	Vec4 const clip = worldToClip.TransformHomogeneous3D( Vec4( worldPosition.x, worldPosition.y, worldPosition.z, 1.f ) );
	if ( !std::isfinite( clip.x ) || !std::isfinite( clip.y ) || !std::isfinite( clip.z ) || !std::isfinite( clip.w ) ||
		clip.w <= 0.f || clip.z < 0.f || clip.z > clip.w ||
		clip.x < -clip.w || clip.x > clip.w || clip.y < -clip.w || clip.y > clip.w )
	{
		return false;
	}

	screenMins = screenCamera.GetOrthographicBottomLeft();
	screenMaxs = screenCamera.GetOrthographicTopRight();
	Vec2 const screenSize = screenMaxs - screenMins;
	if ( !std::isfinite( screenSize.x ) || !std::isfinite( screenSize.y ) || screenSize.x <= 0.f || screenSize.y <= 0.f )
	{
		return false;
	}
	Vec2 const uv( 0.5f + 0.5f * ( clip.x / clip.w ), 0.5f + 0.5f * ( clip.y / clip.w ) );
	anchor = screenMins + uv * screenSize;
	return std::isfinite( anchor.x ) && std::isfinite( anchor.y );
}

void Character::RenderEliteOverlay( Camera const& worldCamera, Camera const& screenCamera ) const
{
	float const health = GetEliteHealth();
	if ( health <= 0.f )
	{
		return;
	}

	float const maxHealth = m_asc->GetNumericAttribute( GameAttributes::MaxHealth );
	if ( !std::isfinite( maxHealth ) || maxHealth <= 0.f )
	{
		return;
	}
	float const healthFraction = ( std::min )( health, maxHealth ) / maxHealth;

	Vec2 screenMins;
	Vec2 screenMaxs;
	Vec2 anchor;
	Vec3 const worldPosition( m_position.x, m_position.y, m_position.z + m_definition.m_eliteHudHeight );
	if ( !TryProjectOverlayAnchor( worldCamera, screenCamera, worldPosition, screenMins, screenMaxs, anchor ) )
	{
		return;
	}
	Vec2 const screenSize = screenMaxs - screenMins;
	float const scale = screenSize.y / 720.f;
	float const halfWidth = ( std::min )( 50.f * scale, screenSize.x * 0.45f );
	if ( halfWidth <= 3.f * scale || scale <= 0.f )
	{
		return;
	}

	float const centerX = std::clamp( anchor.x, screenMins.x + halfWidth, screenMaxs.x - halfWidth );
	float const bottom = std::clamp( anchor.y + 3.5f * scale, screenMins.y, screenMaxs.y - 20.5f * scale );
	AABB2 const bar( centerX - halfWidth, bottom, centerX + halfWidth, bottom + 5.5f * scale );
	AABB2 const track( bar.m_mins + Vec2( 1.f, 1.f ) * scale, bar.m_maxs - Vec2( 1.f, 1.f ) * scale );
	AABB2 const fill( track.m_mins, Vec2( track.m_mins.x + track.GetDimensions().x * healthFraction, track.m_maxs.y ) );
	AABB2 const namePlate( bar.m_mins.x, bar.m_maxs.y, bar.m_maxs.x, bottom + 20.5f * scale );

	std::vector< Vertex > vertices;
	AddVertsForAABB2D( vertices, namePlate, Rgba8( 22, 16, 10, 224 ) );
	AddVertsForAABB2D( vertices, bar, m_definition.m_eliteColor );
	AddVertsForAABB2D( vertices, track, Rgba8( 39, 29, 17 ) );
	AddVertsForAABB2D( vertices, fill, m_definition.m_eliteColor );

	Renderer& renderer = *g_engine->m_render;
	BlendMode const previousBlend = renderer.m_desiredBlendMode;
	DepthMode const previousDepth = renderer.m_desiredDepthMode;
	RasterizerMode const previousRasterizer = renderer.m_desiredRasterizerMode;
	renderer.BeginCamera( screenCamera );
	renderer.BindShader( ShaderType::Default );
	renderer.SetMaterialConstants();
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.SetDepthMode( DepthMode::DISABLED );
	renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_BACK );
	renderer.BindTexture( nullptr );
	renderer.DrawVertexArray( vertices );

	auto const fontEntry = renderer.m_loadedFontsByName.find( "DefaultFont" );
	if ( fontEntry != renderer.m_loadedFontsByName.end() && fontEntry->second )
	{
		BitmapFont& font = *fontEntry->second;
		AABB2 const textBounds( namePlate.m_mins + Vec2( 2.1f, 0.f ) * scale, namePlate.m_maxs - Vec2( 2.1f, 0.f ) * scale );
		vertices.clear();
		font.AddVertsForTextInBox2D( vertices, m_definition.m_eliteDisplayName, textBounds, 10.5f * scale, m_definition.m_eliteColor, 0.85f );
		renderer.BindTexture( &font.GetTexture() );
		renderer.DrawVertexArray( vertices );
		renderer.BindTexture( nullptr );
	}

	renderer.EndCamera( screenCamera );
	renderer.SetRasterizerMode( previousRasterizer );
	renderer.SetDepthMode( previousDepth );
	renderer.SetBlendMode( previousBlend );
}

void Character::RenderHealthBar( Camera const& worldCamera, Camera const& screenCamera, bool hovered ) const
{
	if ( m_definition.m_isElite || IsDead() || HasStartedDeath() || !m_game ||
		 m_game->GetActorByHandle( m_handle ) != this )
	{
		return;
	}
	if ( !hovered )
	{
		if ( !m_game->m_clock )
		{
			return;
		}
		double const now = m_game->m_clock->GetTotalSeconds();
		if ( !std::isfinite( now ) || now >= m_healthBarVisibleUntil )
		{
			return;
		}
	}

	Character const* player = m_game->m_playerCharacer;
	if ( !player || player == this || player->m_game != m_game ||
		 m_game->GetActorByHandle( player->m_handle ) != player ||
		 !player->m_asc || player->GetComponentByClass< AbilitySystemComponent >() != player->m_asc ||
		 player->m_asc->GetOwner() != player || !player->m_asc->m_attributeSet ||
		 !m_asc || GetComponentByClass< AbilitySystemComponent >() != m_asc ||
		 m_asc->GetOwner() != this || !m_asc->m_attributeSet )
	{
		return;
	}

	GameplayTagManager& tagManager = GameplayTagManager::Get();
	if ( !m_asc->HasTag( tagManager.RequestTag( "Faction.Enemy" ) ) ||
		 m_asc->HasTag( tagManager.RequestTag( "State.Dead" ) ) || !GameTargeting::AreEnemies( *player, *this ) )
	{
		return;
	}

	float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
	float const maxHealth = m_asc->GetNumericAttribute( GameAttributes::MaxHealth );
	if ( !std::isfinite( health ) || health <= 0.f || !std::isfinite( maxHealth ) || maxHealth <= 0.f )
	{
		return;
	}

	CylinderComponent const* cylinder = GetComponentByClass< CylinderComponent >();
	if ( !cylinder || cylinder->GetOwner() != this )
	{
		return;
	}
	float const startHeight = cylinder->m_start * cylinder->m_scale.z;
	float const endHeight = cylinder->m_end * cylinder->m_scale.z;
	if ( !std::isfinite( startHeight ) || !std::isfinite( endHeight ) )
	{
		return;
	}

	Vec2 screenMins;
	Vec2 screenMaxs;
	Vec2 anchor;
	float const height = ( std::max )( startHeight, endHeight ) + 0.2f;
	Vec3 const worldPosition = m_position + Vec3( 0.f, 0.f, height );
	if ( !TryProjectOverlayAnchor( worldCamera, screenCamera, worldPosition, screenMins, screenMaxs, anchor ) )
	{
		return;
	}

	Vec2 const screenSize = screenMaxs - screenMins;
	float const scale = screenSize.y / 720.f;
	float const halfWidth = ( std::min )( 28.f * scale, screenSize.x * 0.45f );
	if ( scale <= 0.f || halfWidth <= scale || !g_engine || !g_engine->m_render )
	{
		return;
	}

	float const barHeight = 5.5f * scale;
	float const centerX = std::clamp( anchor.x, screenMins.x + halfWidth, screenMaxs.x - halfWidth );
	float const bottom = std::clamp( anchor.y + 3.5f * scale, screenMins.y, screenMaxs.y - barHeight );
	AABB2 const bar( ( std::max )( screenMins.x, centerX - halfWidth ), bottom,
		( std::min )( screenMaxs.x, centerX + halfWidth ), ( std::min )( screenMaxs.y, bottom + barHeight ) );
	Vec2 const border( scale, scale );
	AABB2 const track( bar.m_mins + border, bar.m_maxs - border );
	if ( track.m_mins.x >= track.m_maxs.x || track.m_mins.y >= track.m_maxs.y )
	{
		return;
	}

	float const healthFraction = ( std::min )( health, maxHealth ) / maxHealth;
	float const fillRight = ( std::min )( track.m_maxs.x, track.m_mins.x + track.GetDimensions().x * healthFraction );
	AABB2 const fill( track.m_mins, Vec2( fillRight, track.m_maxs.y ) );

	std::vector< Vertex > vertices;
	vertices.reserve( 18 );
	AddVertsForAABB2D( vertices, bar, Rgba8( 18, 10, 12 ) );
	AddVertsForAABB2D( vertices, track, Rgba8( 54, 22, 25 ) );
	AddVertsForAABB2D( vertices, fill, Rgba8( 255, 64, 64 ) );

	Renderer& renderer = *g_engine->m_render;
	BlendMode const previousBlend = renderer.m_desiredBlendMode;
	DepthMode const previousDepth = renderer.m_desiredDepthMode;
	RasterizerMode const previousRasterizer = renderer.m_desiredRasterizerMode;
	renderer.BeginCamera( screenCamera );
	renderer.BindShader( ShaderType::Default );
	renderer.SetModelConstants();
	renderer.SetMaterialConstants();
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.SetDepthMode( DepthMode::DISABLED );
	renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_BACK );
	renderer.BindTexture( nullptr );
	renderer.DrawVertexArray( vertices );
	renderer.EndCamera( screenCamera );
	renderer.SetRasterizerMode( previousRasterizer );
	renderer.SetDepthMode( previousDepth );
	renderer.SetBlendMode( previousBlend );
}

void Character::RenderShadow() const
{
	g_engine->m_render->BindShader( ShaderType::ShadowMapSkinned );

	if ( SkeletalMeshComponent* skeletalMeshComponent = GetComponentByClass< SkeletalMeshComponent >() )
	{
		skeletalMeshComponent->Render();
	}

	g_engine->m_render->BindShader( ShaderType::Default );
}

Mat44 Character::GetModelToWorldTransform() const
{
	Mat44 modelToWorldTransform = Actor::GetModelToWorldTransform();
	modelToWorldTransform.Append( m_toEngineMatrix );

	return modelToWorldTransform;
}

void Character::PossessedBy( Controller* controller )
{
	if ( !m_definition.m_aiEnabled )
	{
		m_controller = controller;
	}
}

Vec2 Character::GetPositionXY()
{
	return Vec2( m_position.x, m_position.y );
}

void Character::SetPositionXY( Vec2 positionXY )
{
	m_position.x = positionXY.x;
	m_position.y = positionXY.y;
}

bool Character::HasStartedDeath() const
{
	return m_deathStarted;
}

bool Character::IsDead() const
{
	return m_isDead;
}

bool Character::TryApplyKnockback( Vec3 const& direction, float distance, float durationSeconds, bool interruptAbilities )
{
	if ( !std::isfinite( distance ) || distance <= 0.f || !std::isfinite( durationSeconds ) || durationSeconds < ( std::numeric_limits< float >::min )() || !std::isfinite( direction.z ) )
	{
		return false;
	}

	double const directionLength = std::hypot( static_cast< double >( direction.x ), static_cast< double >( direction.y ) );
	double const initialSpeed = 2.0 * distance / durationSeconds;
	if ( !std::isfinite( directionLength ) || directionLength <= 0.0 || !std::isfinite( initialSpeed ) || initialSpeed > ( std::numeric_limits< float >::max )() )
	{
		return false;
	}

	double const directionX = direction.x / directionLength;
	double const directionY = direction.y / directionLength;
	double const displacementX = directionX * distance;
	double const displacementY = directionY * distance;
	Vec3 const initialVelocity( static_cast< float >( directionX * initialSpeed ), static_cast< float >( directionY * initialSpeed ), 0.f );
	GameplayTag const displacedTag = GameplayTagManager::Get().RequestTag( "State.Displaced" );
	if ( initialVelocity == Vec3::ZERO || !displacedTag.IsValid() || !CanReceiveKnockback() )
	{
		return false;
	}
	if ( !IsRepresentableKnockbackPosition( m_position.x + displacementX, m_position.y + displacementY ) )
	{
		return false;
	}

	if ( !IsKnockedBack() )
	{
		m_asc->AddTag( displacedTag );
		m_knockbackTag = displacedTag;
	}
	m_knockbackInitialVelocity = initialVelocity;
	m_knockbackDisplacementX = displacementX;
	m_knockbackDisplacementY = displacementY;
	m_knockbackRoundingResidualX = 0.0;
	m_knockbackRoundingResidualY = 0.0;
	m_knockbackDurationSeconds = durationSeconds;
	m_knockbackRemainingSeconds = durationSeconds;

	if ( interruptAbilities )
	{
		Game* const game = m_game;
		ActorHandle const handle = m_handle;
		m_asc->CancelActiveAbility();
		if ( game->GetActorByHandle( handle ) != this )
		{
			return false;
		}
		if ( !CanReceiveKnockback() )
		{
			StopKnockback();
			return false;
		}
	}

	if ( IsKnockedBack() )
	{
		if ( MovementComponent* movement = GetComponentByClass< MovementComponent >() )
		{
			movement->SetVelocity( m_knockbackInitialVelocity * static_cast< float >( m_knockbackRemainingSeconds / m_knockbackDurationSeconds ) );
		}
	}
	return IsKnockedBack();
}

bool Character::IsKnockedBack() const noexcept
{
	return m_knockbackTag.IsValid();
}

bool Character::IsRepresentableKnockbackPosition( double x, double y ) noexcept
{
	double constexpr maxCoordinate = ( std::numeric_limits< float >::max )();
	return std::abs( x ) <= maxCoordinate && std::abs( y ) <= maxCoordinate;
}

bool Character::CanReceiveKnockback() const
{
	if ( !m_game || !m_game->m_clock || m_game->GetActorByHandle( m_handle ) != this || m_deathStarted || m_isDead || !m_asc || GetComponentByClass< AbilitySystemComponent >() != m_asc || m_asc->GetOwner() != this )
	{
		return false;
	}
	if ( !std::isfinite( m_position.x ) || !std::isfinite( m_position.y ) || !std::isfinite( m_position.z ) )
	{
		return false;
	}
	float const health = m_asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) && health > 0.f && !m_asc->HasTag( GameplayTagManager::Get().RequestTag( "State.Dead" ) );
}

void Character::UpdateKnockback( Vec2 const& positionBeforeUpdate, MovementComponent* movement )
{
	double const deltaSeconds = m_game->m_clock->GetDeltaSeconds();
	double const stepSeconds = std::isfinite( deltaSeconds ) && deltaSeconds > 0.0 ? ( std::min )( deltaSeconds, m_knockbackRemainingSeconds ) : 0.0;
	double const startFraction = m_knockbackRemainingSeconds / m_knockbackDurationSeconds;
	m_knockbackRemainingSeconds -= stepSeconds;
	double const endFraction = m_knockbackRemainingSeconds / m_knockbackDurationSeconds;
	double const distanceFraction = ( stepSeconds / m_knockbackDurationSeconds ) * ( startFraction + endFraction );
	double const stepX = m_knockbackDisplacementX * distanceFraction + m_knockbackRoundingResidualX;
	double const stepY = m_knockbackDisplacementY * distanceFraction + m_knockbackRoundingResidualY;
	double const nextX = positionBeforeUpdate.x + stepX;
	double const nextY = positionBeforeUpdate.y + stepY;
	if ( !IsRepresentableKnockbackPosition( nextX, nextY ) )
	{
		SetPositionXY( positionBeforeUpdate );
		StopKnockback();
		return;
	}
	SetPositionXY( Vec2( static_cast< float >( nextX ), static_cast< float >( nextY ) ) );
	m_knockbackRoundingResidualX = stepX - ( static_cast< double >( m_position.x ) - positionBeforeUpdate.x );
	m_knockbackRoundingResidualY = stepY - ( static_cast< double >( m_position.y ) - positionBeforeUpdate.y );

	if ( m_knockbackRemainingSeconds == 0.0 )
	{
		StopKnockback();
	}
	else if ( movement )
	{
		movement->SetVelocity( m_knockbackInitialVelocity * static_cast< float >( endFraction ) );
	}
}

void Character::StopKnockback()
{
	if ( !IsKnockedBack() )
	{
		return;
	}
	if ( m_asc && GetComponentByClass< AbilitySystemComponent >() == m_asc )
	{
		m_asc->RemoveTag( m_knockbackTag );
	}
	m_knockbackTag = GameplayTag();
	m_knockbackInitialVelocity = Vec3::ZERO;
	m_knockbackDisplacementX = 0.0;
	m_knockbackDisplacementY = 0.0;
	m_knockbackRoundingResidualX = 0.0;
	m_knockbackRoundingResidualY = 0.0;
	m_knockbackDurationSeconds = 0.0;
	m_knockbackRemainingSeconds = 0.0;
	if ( MovementComponent* movement = GetComponentByClass< MovementComponent >() )
	{
		movement->SetVelocity( Vec3::ZERO );
	}
}

std::string const& Character::GetPrimaryAbility() const
{
	return m_primaryAbility;
}

AbilitySystemComponent* Character::GetAbilitySystemComponent() const
{
	return m_asc;
}

AttributeSet* Character::GetAttributeSet() const
{
	return m_asc->m_attributeSet;
}

bool Character::ApplyWeaponEnchant( GameplayTag const& elementTag )
{
	if ( !m_asc || !elementTag.IsValid() )
	{
		return false;
	}

	GameplayTagManager& tagManager = GameplayTagManager::Get();
	char const* effectName = nullptr;

	if ( elementTag == tagManager.RequestTag( "Element.Fire" ) )
	{
		effectName = "WeaponEnchantFire";
	}
	else if ( elementTag == tagManager.RequestTag( "Element.Poison" ) )
	{
		effectName = "WeaponEnchantPoison";
	}
	else if ( elementTag == tagManager.RequestTag( "Element.Lightning" ) )
	{
		effectName = "WeaponEnchantLightning";
	}
	else if ( elementTag == tagManager.RequestTag( "Element.Frost" ) )
	{
		effectName = "WeaponEnchantFrost";
	}
	else if ( elementTag == tagManager.RequestTag( "Element.Wind" ) )
	{
		effectName = "WeaponEnchantWind";
	}

	if ( !effectName )
	{
		return false;
	}

	GameplayEffectDefinition const* effectDefinition = GameplayEffectDefinition::GetDefinitionByName( effectName );

	if ( !effectDefinition )
	{
		return false;
	}

	GameplayEffect enchantEffect( *effectDefinition );
	m_asc->ApplyGameplayEffectToSelf( enchantEffect );

	return true;
}

void Character::UpdateDeathState()
{
	if ( m_isDead || !m_asc )
	{
		StopKnockback();
		return;
	}

	if ( m_deathStarted )
	{
		if ( !m_asc->HasActiveAbility() )
			m_isDead = true;
		return;
	}

	if ( m_asc->GetNumericAttribute( GameAttributes::Health ) > 0.f )
	{
		return;
	}

	m_deathStarted = true;
	StopKnockback();

	if ( m_controller )
	{
		m_controller->SetEnabled( false );
	}

	if ( MovementComponent* movementComponent = GetComponentByClass< MovementComponent >() )
	{
		movementComponent->m_velocity = Vec3::ZERO;
	}

	m_asc->CancelActiveAbility();

	GameplayTag const deathAbilityTag = GameplayTagManager::Get().RequestTag( "Ability.Death" );

	if ( !m_asc->TryActivateAbility( deathAbilityTag ) )
	{
		m_isDead = true;
	}
}
