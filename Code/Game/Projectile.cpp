#include "Game/Projectile.hpp"

#include "Game/Character.hpp"
#include "Game/Game.hpp"
#include "Game/GameTargeting.hpp"
#include "Game/ImpactBehaviorRegistry.hpp"
#include "Game/StaticMeshDefinition.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilitySystemUtils.hpp"
#include "Engine/AbilitySystem/GameplayCueNotify.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"

#include "Engine/GameFramework/CylinderComponent.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/GameFramework/StaticMeshComponent.hpp"

#include "Engine/Math/FloatRange.hpp"
#include "Engine/Math/Mat44.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Math/Vec2.hpp"

#include "Engine/Model/ModelAssets.hpp"
#include "Engine/Model/ModelImporter.hpp"

#include "Engine/Renderer/Renderer.hpp"
#include "Engine/Renderer/SpriteAnimDefinition.hpp"
#include "Engine/Renderer/SpriteSheet.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

//-----------------------------------------------------------------------------------------------
namespace
{
	bool IsLoadedEffect( GameplayEffectDefinition const* effect )
	{
		auto const& definitions = GameplayEffectDefinition::s_definitions;
		return effect && std::find( definitions.begin(), definitions.end(), effect ) != definitions.end();
	}

	AbilitySystemComponent* GetLivingEnemyASC( Character const& source, Character* target )
	{
		if ( !target || target->IsDead() || !GameTargeting::AreEnemies( source, *target ) )
		{
			return nullptr;
		}

		AbilitySystemComponent* targetASC = target->GetAbilitySystemComponent();
		if ( !targetASC || targetASC->GetOwner() != target || target->m_game != source.m_game )
		{
			return nullptr;
		}

		float const health = targetASC->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f ? targetASC : nullptr;
	}

	bool IsPositiveFinite( float value )
	{
		return std::isfinite( value ) && value > 0.f;
	}

	bool ValidateHitPayload( ProjectileHitPayload const& payload, std::string& error )
	{
		if ( payload.m_onHitEffects.empty() )
		{
			error = "Projectile requires at least one on-hit Effect on each active leg.";
			return false;
		}
		for ( GameplayEffectDefinition const* effect : payload.m_onHitEffects )
		{
			if ( !IsLoadedEffect( effect ) )
			{
				error = "Projectile on-hit Effect is missing or no longer loaded.";
				return false;
			}
		}
		if ( !ImpactBehaviorRegistry::ValidateActions( payload.m_onImpactBehaviors, error ) )
		{
			return false;
		}
		for ( ImpactActionDefinition const& action : payload.m_onImpactBehaviors )
		{
			if ( !action.m_definition->ValidateResources( error ) )
			{
				return false;
			}
		}
		return true;
	}

	struct ProjectileSegmentHit
	{
		ActorHandle m_target;
		double m_fraction;
	};

	bool IsEarlierHit( ProjectileSegmentHit const& first, ProjectileSegmentHit const& second )
	{
		return first.m_fraction < second.m_fraction;
	}

	Vec3 InterpolateHorizontalSegment( Vec3 const& start, Vec3 const& end, double fraction )
	{
		double const dx = static_cast< double >( end.x ) - start.x;
		double const dy = static_cast< double >( end.y ) - start.y;
		return Vec3( static_cast< float >( start.x + dx * fraction ), static_cast< float >( start.y + dy * fraction ), start.z );
	}

	Vec3 InterpolateSegment( Vec3 const& start, Vec3 const& end, double fraction )
	{
		Vec3 position = InterpolateHorizontalSegment( start, end, fraction );
		double const dz = static_cast< double >( end.z ) - start.z;
		position.z = static_cast< float >( start.z + dz * fraction );
		return position;
	}

	struct CylinderSweepSample
	{
		double m_distanceSquared;
		double m_halfDerivative;
	};

	struct SpatialCylinderSweep
	{
		double m_offsetX;
		double m_offsetY;
		double m_startZ;
		double m_dx;
		double m_dy;
		double m_dz;
		double m_radius;
		double m_minZ;
		double m_maxZ;

		CylinderSweepSample Sample( double fraction ) const
		{
			double const x = std::fma( m_dx, fraction, m_offsetX );
			double const y = std::fma( m_dy, fraction, m_offsetY );
			double const z = std::fma( m_dz, fraction, m_startZ );
			double const radialDistance = std::sqrt( x * x + y * y );
			double const radialGap = (std::max)( 0.0, radialDistance - m_radius );
			double const heightGap = z - std::clamp( z, m_minZ, m_maxZ );
			double const radialDerivative = radialGap > 0.0 ? radialGap * ( x * m_dx + y * m_dy ) / radialDistance : 0.0;
			return { radialGap * radialGap + heightGap * heightGap, radialDerivative + heightGap * m_dz };
		}
	};

	bool FindSpatialCylinderHit( Vec3 const& start, Vec3 const& end, Vec2 const& center, float radius, FloatRange const& heights, float sphereRadius, double& hitFraction )
	{
		if ( !std::isfinite( center.x ) || !std::isfinite( center.y ) || !std::isfinite( radius ) || radius < 0.f
			|| !std::isfinite( heights.m_min ) || !std::isfinite( heights.m_max ) )
		{
			return false;
		}

		SpatialCylinderSweep const sweep {
			static_cast< double >( start.x ) - center.x,
			static_cast< double >( start.y ) - center.y,
			start.z,
			static_cast< double >( end.x ) - start.x,
			static_cast< double >( end.y ) - start.y,
			static_cast< double >( end.z ) - start.z,
			radius,
			heights.m_min,
			heights.m_max
		};
		double const radiusSquared = static_cast< double >( sphereRadius ) * sphereRadius;
		constexpr double OVERLAP_ROUNDOFF = 16.0 * std::numeric_limits< double >::epsilon();
		double const overlapThreshold = radiusSquared * ( 1.0 - OVERLAP_ROUNDOFF );
		CylinderSweepSample const startSample = sweep.Sample( 0.0 );
		if ( startSample.m_distanceSquared < overlapThreshold )
		{
			hitFraction = 0.0;
			return true;
		}
		if ( startSample.m_halfDerivative >= 0.0 )
		{
			return false;
		}

		constexpr int SEARCH_STEPS = 52;
		double lower = 0.0;
		double nearestFraction = 1.0;
		if ( sweep.Sample( nearestFraction ).m_halfDerivative > 0.0 )
		{
			for ( int step = 0; step < SEARCH_STEPS; ++step )
			{
				double const midpoint = ( lower + nearestFraction ) * 0.5;
				if ( sweep.Sample( midpoint ).m_halfDerivative < 0.0 )
				{
					lower = midpoint;
				}
				else
				{
					nearestFraction = midpoint;
				}
			}
		}
		if ( !( sweep.Sample( nearestFraction ).m_distanceSquared < overlapThreshold ) )
		{
			return false;
		}

		lower = 0.0;
		double upper = nearestFraction;
		for ( int step = 0; step < SEARCH_STEPS; ++step )
		{
			double const midpoint = ( lower + upper ) * 0.5;
			if ( sweep.Sample( midpoint ).m_distanceSquared < radiusSquared )
			{
				upper = midpoint;
			}
			else
			{
				lower = midpoint;
			}
		}
		hitFraction = upper;
		return true;
	}

	bool FindCylinderHit( Character const& target, Vec3 const& start, Vec3 const& end, float sphereRadius, double& hitFraction )
	{
		CylinderComponent const* cylinder = target.GetComponentByClass< CylinderComponent >();
		if ( !cylinder )
		{
			return false;
		}
		Vec2 const center( target.m_position.x, target.m_position.y );
		float const radius = cylinder->m_radius * (std::max)( std::fabs( cylinder->m_scale.x ), std::fabs( cylinder->m_scale.y ) );
		float const startZ = target.m_position.z + cylinder->m_start * cylinder->m_scale.z;
		float const endZ = target.m_position.z + cylinder->m_end * cylinder->m_scale.z;
		FloatRange const heights( (std::min)( startZ, endZ ), (std::max)( startZ, endZ ) );
		if ( start.z != end.z )
		{
			return FindSpatialCylinderHit( start, end, center, radius, heights, sphereRadius, hitFraction );
		}

		double const dx = static_cast< double >( end.x ) - start.x;
		double const dy = static_cast< double >( end.y ) - start.y;
		double const lengthSquared = dx * dx + dy * dy;
		double const offsetX = static_cast< double >( center.x ) - start.x;
		double const offsetY = static_cast< double >( center.y ) - start.y;
		double const projection = lengthSquared > 0.0 ? ( offsetX * dx + offsetY * dy ) / lengthSquared : 0.0;
		double const nearestFraction = std::clamp( projection, 0.0, 1.0 );
		Vec3 const nearest = InterpolateHorizontalSegment( start, end, nearestFraction );
		if ( !DoZCylinderAndSphereOverlap3D( center, radius, heights, nearest, sphereRadius ) )
		{
			return false;
		}
		hitFraction = 0.0;
		if ( lengthSquared > 0.0 )
		{
			double const heightGap = std::fabs( start.z - std::clamp( start.z, heights.m_min, heights.m_max ) );
			double const projectedRadius = radius + std::sqrt( (std::max)( 0.0, static_cast< double >( sphereRadius ) * sphereRadius - heightGap * heightGap ) );
			double const cross = dx * offsetY - dy * offsetX;
			double const lateralSquared = cross * cross / lengthSquared;
			double const halfChord = std::sqrt( (std::max)( 0.0, projectedRadius * projectedRadius - lateralSquared ) / lengthSquared );
			hitFraction = std::clamp( projection - halfChord, 0.0, 1.0 );
		}
		return true;
	}
}

ProjectileVolleyState::ProjectileVolleyState( int maxDirectHitsPerTarget, int maxImpactsPerVolley )
	: m_maxDirectHitsPerTarget( maxDirectHitsPerTarget )
	, m_maxImpactsPerVolley( maxImpactsPerVolley )
{
}

bool ProjectileVolleyState::TryClaimDirectHit( ActorHandle const& target )
{
	int& count = m_directHits [ target.GetData() ];
	if ( count >= m_maxDirectHitsPerTarget )
	{
		return false;
	}
	++count;
	return true;
}

bool ProjectileVolleyState::TryClaimImpact()
{
	if ( m_impactCount >= m_maxImpactsPerVolley )
	{
		return false;
	}
	++m_impactCount;
	return true;
}

//-----------------------------------------------------------------------------------------------
Projectile::Projectile( ProjectileDefinition const& projectileDef, Game* game )
	: m_game( game )
	, m_projectileDef( projectileDef )
	, m_deathTimer( projectileDef.m_duration, m_game->m_clock )
{
	if ( m_projectileDef.m_visualType == ProjectileVisualType::MESH )
	{
		m_staticMeshDef = &StaticMeshDefinition::GetDefinitionById( projectileDef.m_staticMeshId );

		StaticModel const& staticModel = g_engine->m_modelAssets->CreateOrGetStaticModel( m_staticMeshDef->m_filePath );

		AddComponent( new StaticMeshComponent( this, staticModel ) );

		m_toEngineMatrix = ModelImporter::MakeToEngineMatrix( m_staticMeshDef->m_axes.at( "x" ), m_staticMeshDef->m_axes.at( "y" ), m_staticMeshDef->m_axes.at( "z" ) );
	}

	m_movementComponent = new MovementComponent( this );
	AddComponent( m_movementComponent );

	m_deathTimer.Start();
}

//-----------------------------------------------------------------------------------------------
Projectile::~Projectile()
{
	delete m_spriteAnimDefinition;
	m_spriteAnimDefinition = nullptr;

	delete m_spriteSheet;
	m_spriteSheet = nullptr;
}

//-----------------------------------------------------------------------------------------------
bool Projectile::Launch( Character& source, ProjectileDefinition const& definition, ProjectileLaunchParameters const& parameters, std::string& error )
{
	error.clear();

	Game* game = source.m_game;
	if ( !game || !game->m_clock )
	{
		error = "Projectile source requires a running Game.";
		return false;
	}
	ImpactBehaviorContext sourceContext { *game };
	sourceContext.m_source = source.m_handle;
	if ( ResolveImpactSource( sourceContext ) != &source )
	{
		error = "Projectile source must be a living Character with positive finite Health and a registered ASC.";
		return false;
	}

	ProjectileFlightSettings const& flight = parameters.m_flight;
	bool const returns = flight.m_mode == ProjectileFlightMode::ReturnToSource;
	if ( !returns && flight.m_mode != ProjectileFlightMode::Straight )
	{
		error = "Projectile requires a valid flight mode.";
		return false;
	}
	if ( flight.m_pierceCount < 0 || flight.m_pierceCount > ProjectileFlightSettings::MAX_PIERCE_COUNT )
	{
		error = "Projectile pierceCount must be between 0 and " + std::to_string( ProjectileFlightSettings::MAX_PIERCE_COUNT ) + ".";
		return false;
	}
	if ( returns && flight.m_pierceCount > 0 )
	{
		error = "Projectile pierceCount greater than zero requires Straight flight.";
		return false;
	}
	if ( !GameHitResponse::ValidateKnockbackSettings( parameters.m_outboundHit.m_knockback, error )
		|| !GameHitResponse::ValidateKnockbackSettings( parameters.m_returnHit.m_knockback, error )
		|| !ValidateHitPayload( parameters.m_outboundHit, error ) || ( returns && !ValidateHitPayload( parameters.m_returnHit, error ) ) )
	{
		return false;
	}
	if ( returns )
	{
		if ( !IsPositiveFinite( flight.m_outboundDistance ) || !IsPositiveFinite( flight.m_outboundSpeed ) || !IsPositiveFinite( flight.m_returnSpeed ) || !IsPositiveFinite( flight.m_collisionRadius ) || !IsPositiveFinite( flight.m_maxFlightSeconds ) )
		{
			error = "ReturnToSource requires finite positive distances, speeds, radius and lifetime.";
			return false;
		}
	}
	else if ( !IsPositiveFinite( definition.m_speed ) || !IsPositiveFinite( definition.m_duration ) || !IsPositiveFinite( definition.m_collisionRadius ) )
	{
		error = "Projectile speed, duration and collision radius must be finite and positive.";
		return false;
	}

	if ( !g_engine || ( definition.m_visualType == ProjectileVisualType::MESH && !g_engine->m_modelAssets ) )
	{
		error = "Projectile spawning requires initialized game resources.";
		return false;
	}

	ProjectileLaunchTransform transform;
	if ( parameters.m_transform )
	{
		transform = *parameters.m_transform;
	}
	else
	{
		Mat44 const ownerTransform = source.Actor::GetModelToWorldTransform();
		transform = { ownerTransform.TransformPosition3D( source.m_projectileSpawnPoint.m_position ), ownerTransform.GetIBasis3D() };
	}
	if ( returns )
	{
		transform.m_direction.z = 0.f;
	}
	Vec3 const direction = transform.m_direction.GetNormalized();
	float const directionLengthSquared = direction.GetLengthSquared();
	if ( !std::isfinite( transform.m_position.x ) || !std::isfinite( transform.m_position.y ) || !std::isfinite( transform.m_position.z )
		|| !std::isfinite( directionLengthSquared ) || directionLengthSquared <= 0.f )
	{
		error = "Projectile source has an invalid spawn position or firing direction.";
		return false;
	}

	std::unique_ptr< Projectile > projectile = std::make_unique< Projectile >( definition, game );
	projectile->m_position = transform.m_position;
	projectile->m_movementComponent->m_velocity = direction * ( returns ? flight.m_outboundSpeed : definition.m_speed );
	projectile->m_sourceActorHandle = source.m_handle;
	projectile->m_sourceASC = source.GetAbilitySystemComponent();
	projectile->m_flight = flight;
	projectile->m_outboundHit = parameters.m_outboundHit;
	projectile->m_returnHit = parameters.m_returnHit;
	projectile->m_volley = parameters.m_volley;
	projectile->m_outboundDirection = direction;
	projectile->m_outboundRemaining = flight.m_outboundDistance;
	projectile->m_flightSecondsRemaining = flight.m_maxFlightSeconds;
	projectile->m_gameplayCueTag = parameters.m_cueTag;

	if ( definition.m_visualType == ProjectileVisualType::MESH )
	{
		projectile->m_orientation.m_yawDegrees = direction.GetOrientationAboutZDegrees();
	}

	Projectile* spawnedProjectile = projectile.get();
	GameplayTag const flightCue = projectile->m_gameplayCueTag;
	game->SpawnProjectile( spawnedProjectile );
	projectile.release();

	if ( flightCue.IsValid() )
	{
		GameplayCueParameters cueParameters;
		cueParameters.m_instigator = parameters.m_instigator ? parameters.m_instigator : &source;
		cueParameters.m_effectCauser = spawnedProjectile;
		cueParameters.m_magnitude = returns ? flight.m_collisionRadius : definition.m_collisionRadius;
		AbilitySystemUtils::AddGameplayCueOnActor( spawnedProjectile, flightCue, cueParameters );
	}

	return true;
}

//-----------------------------------------------------------------------------------------------
void Projectile::Update()
{
	if ( m_isDead || m_isUpdating )
	{
		return;
	}

	Game* game = m_game;
	ActorHandle const handle = m_handle;
	m_isUpdating = true;
	UpdateFlight();
	if ( game && game->GetActorByHandle( handle ) == this )
	{
		m_isUpdating = false;
	}
}

void Projectile::UpdateFlight()
{
	Character* source = ResolveSource();
	if ( !source || !m_game->m_clock || !m_movementComponent )
	{
		StopProjectile();
		return;
	}
	bool const returns = m_flight.m_mode == ProjectileFlightMode::ReturnToSource;
	if ( !returns && m_deathTimer.HasPeriodElapsed() )
	{
		StopProjectile();
		return;
	}

	double const deltaSeconds = m_game->m_clock->GetDeltaSeconds();
	if ( !std::isfinite( deltaSeconds ) )
	{
		StopProjectile();
		return;
	}
	if ( deltaSeconds <= 0.0 )
	{
		return;
	}
	if ( returns )
	{
		double const stepSeconds = (std::min)( deltaSeconds, m_flightSecondsRemaining );
		m_flightSecondsRemaining -= stepSeconds;
		bool const expires = m_flightSecondsRemaining <= 0.0;
		Game* game = m_game;
		ActorHandle const handle = m_handle;
		AdvanceReturnFlight( static_cast< float >( stepSeconds ) );
		if ( expires && game->GetActorByHandle( handle ) == this )
		{
			StopProjectile();
		}
		return;
	}

	Vec3 const velocity = m_movementComponent->m_velocity;
	Vec3 const displacement = velocity * static_cast< float >( deltaSeconds );
	if ( m_flight.m_pierceCount > 0 )
	{
		Vec3 const end = m_position + displacement;
		if ( !std::isfinite( end.x ) || !std::isfinite( end.y ) || !std::isfinite( end.z ) )
		{
			StopProjectile();
			return;
		}
		AdvancePiercingFlight( end, velocity );
		return;
	}
	m_position += displacement;

	ActorHandle const targetHandle = FindFirstHitTarget( *source );
	if ( targetHandle.IsValid() )
	{
		HandleHit( targetHandle, m_outboundHit, velocity, true, true );
	}
}

//-----------------------------------------------------------------------------------------------
ActorHandle Projectile::FindFirstHitTarget( Character const& source ) const
{
	float const sphereRadius = m_projectileDef.m_collisionRadius;

	for ( Actor* actor : m_game->m_actors )
	{
		Character* targetCharacter = dynamic_cast< Character* >( actor );

		if ( !GetLivingEnemyASC( source, targetCharacter ) || m_game->GetActorByHandle( targetCharacter->m_handle ) != targetCharacter )
		{
			continue;
		}

		double fraction = 0.0;
		if ( FindCylinderHit( *targetCharacter, m_position, m_position, sphereRadius, fraction ) )
		{
			return targetCharacter->m_handle;
		}
	}

	return ActorHandle::INVALID;
}

//-----------------------------------------------------------------------------------------------
Character* Projectile::ResolveSource() const
{
	if ( !m_game )
	{
		return nullptr;
	}
	ImpactBehaviorContext context { *m_game };
	context.m_source = m_sourceActorHandle;
	Character* source = ResolveImpactSource( context );
	return source && source->GetAbilitySystemComponent() == m_sourceASC ? source : nullptr;
}

void Projectile::AdvancePiercingFlight( Vec3 const& end, Vec3 const& direction )
{
	Game* game = m_game;
	ActorHandle const handle = m_handle;
	size_t const hitLimit = static_cast< size_t >( m_flight.m_pierceCount + 1 );
	while ( true )
	{
		Character const* source = ResolveSource();
		if ( !source )
		{
			StopProjectile();
			return;
		}

		Vec3 const start = m_position;
		if ( !std::isfinite( start.x ) || !std::isfinite( start.y ) || !std::isfinite( start.z ) )
		{
			StopProjectile();
			return;
		}

		ProjectileSegmentHit nearest { ActorHandle::INVALID, 1.0 };
		for ( Actor* actor : game->m_actors )
		{
			Character* target = dynamic_cast< Character* >( actor );
			if ( !GetLivingEnemyASC( *source, target ) || game->GetActorByHandle( target->m_handle ) != target
				|| std::find( m_outboundTargets.begin(), m_outboundTargets.end(), target->m_handle ) != m_outboundTargets.end() )
			{
				continue;
			}

			double fraction = 0.0;
			if ( FindCylinderHit( *target, start, end, m_projectileDef.m_collisionRadius, fraction )
				&& ( !nearest.m_target.IsValid() || fraction < nearest.m_fraction
					|| ( fraction == nearest.m_fraction && target->m_handle.GetData() < nearest.m_target.GetData() ) ) )
			{
				nearest = { target->m_handle, fraction };
			}
		}

		if ( !nearest.m_target.IsValid() )
		{
			m_position = end;
			return;
		}

		m_position = InterpolateSegment( start, end, nearest.m_fraction );
		bool const triggerImpact = m_outboundTargets.empty();
		m_outboundTargets.push_back( nearest.m_target );
		bool const stopOnHit = m_outboundTargets.size() == hitLimit;
		HandleHit( nearest.m_target, m_outboundHit, direction, triggerImpact, stopOnHit );
		if ( game->GetActorByHandle( handle ) != this || m_isDead )
		{
			return;
		}
	}
}

void Projectile::AdvanceReturnFlight( float deltaSeconds )
{
	if ( m_outboundRemaining > 0.f )
	{
		float const timeToTurn = m_outboundRemaining / m_flight.m_outboundSpeed;
		bool const turns = deltaSeconds >= timeToTurn;
		float const distance = turns ? m_outboundRemaining : m_flight.m_outboundSpeed * deltaSeconds;
		m_outboundRemaining -= distance;
		if ( !SweepSegment( m_position + m_outboundDirection * distance, m_outboundDirection, m_outboundHit, m_outboundTargets ) || !turns )
		{
			return;
		}
		deltaSeconds -= timeToTurn;
	}
	Character* source = ResolveSource();
	if ( !source )
	{
		StopProjectile();
		return;
	}
	Vec3 const catchPoint( source->m_position.x, source->m_position.y, m_position.z );
	double const offsetX = static_cast< double >( catchPoint.x ) - m_position.x;
	double const offsetY = static_cast< double >( catchPoint.y ) - m_position.y;
	double const distance = std::hypot( offsetX, offsetY );
	if ( !std::isfinite( distance ) || distance <= 0.0 )
	{
		StopProjectile();
		return;
	}
	Vec3 const direction( static_cast< float >( offsetX / distance ), static_cast< float >( offsetY / distance ), 0.f );
	m_movementComponent->m_velocity = direction * m_flight.m_returnSpeed;
	m_orientation.m_yawDegrees = direction.GetOrientationAboutZDegrees();
	if ( deltaSeconds <= 0.f )
	{
		return;
	}
	double const timeToCatch = distance / m_flight.m_returnSpeed;
	bool const caught = deltaSeconds >= timeToCatch;
	Vec3 const end = caught ? catchPoint : InterpolateHorizontalSegment( m_position, catchPoint, deltaSeconds / timeToCatch );
	if ( !SweepSegment( end, direction, m_returnHit, m_returnTargets ) )
	{
		return;
	}
	source = ResolveSource();
	if ( !source || ( caught && source->m_position.x == catchPoint.x && source->m_position.y == catchPoint.y ) )
	{
		StopProjectile();
	}
}

bool Projectile::SweepSegment( Vec3 const& end, Vec3 const& direction, ProjectileHitPayload const& payload, std::vector< ActorHandle >& hitTargets )
{
	Character* source = ResolveSource();
	if ( !source )
	{
		StopProjectile();
		return false;
	}
	Game* game = m_game;
	ActorHandle const handle = m_handle;
	Vec3 const start = m_position;
	std::vector< ProjectileSegmentHit > hits;
	for ( Actor* actor : m_game->m_actors )
	{
		Character* target = dynamic_cast< Character* >( actor );
		if ( !GetLivingEnemyASC( *source, target ) || m_game->GetActorByHandle( target->m_handle ) != target || std::find( hitTargets.begin(), hitTargets.end(), target->m_handle ) != hitTargets.end() )
		{
			continue;
		}
		double fraction = 0.0;
		if ( FindCylinderHit( *target, start, end, m_flight.m_collisionRadius, fraction ) )
		{
			hits.push_back( { target->m_handle, fraction } );
		}
	}
	std::stable_sort( hits.begin(), hits.end(), IsEarlierHit );
	for ( ProjectileSegmentHit const& hit : hits )
	{
		Character* target = dynamic_cast< Character* >( m_game->GetActorByHandle( hit.m_target ) );
		if ( !GetLivingEnemyASC( *source, target ) )
		{
			continue;
		}
		hitTargets.push_back( hit.m_target );
		m_position = InterpolateHorizontalSegment( start, end, hit.m_fraction );
		HandleHit( hit.m_target, payload, direction, true, false );
		if ( game->GetActorByHandle( handle ) != this )
		{
			return false;
		}
		source = ResolveSource();
		if ( !source || m_isDead )
		{
			StopProjectile();
			return false;
		}
	}
	m_position = end;
	return true;
}

void Projectile::StopProjectile()
{
	if ( m_isDead )
	{
		return;
	}
	m_isDead = true;

	if ( m_movementComponent )
	{
		m_movementComponent->m_velocity = Vec3::ZERO;
	}

	GameplayTag const cueTag = m_gameplayCueTag;
	m_gameplayCueTag = GameplayTag();
	if ( cueTag.IsValid() )
	{
		GameplayCueParameters parameters;
		parameters.m_effectCauser = this;
		parameters.m_location = m_position;
		AbilitySystemUtils::RemoveGameplayCueOnActor( this, cueTag, parameters );
	}
}

//-----------------------------------------------------------------------------------------------
void Projectile::HandleHit( ActorHandle const& targetHandle, ProjectileHitPayload const& payload, Vec3 const& direction, bool triggerImpact, bool stopOnHit )
{
	Character* target = dynamic_cast< Character* >( m_game->GetActorByHandle( targetHandle ) );
	if ( !target )
	{
		StopProjectile();
		return;
	}

	ImpactBehaviorContext context { *m_game };
	context.m_source = m_sourceActorHandle;
	context.m_directTarget = targetHandle;
	context.m_effectCauser = m_handle;
	context.m_impactPosition = m_position;
	context.m_targetPositionAtImpact = target->m_position;

	bool const applyDirectHit = !m_volley || m_volley->TryClaimDirectHit( targetHandle );
	bool const applyImpact = triggerImpact && !payload.m_onImpactBehaviors.empty() && ( !m_volley || m_volley->TryClaimImpact() );
	GameHitResponseContext const response { context.m_game, context.m_source, context.m_directTarget, context.m_impactPosition, direction, true };
	KnockbackSettings const knockback = payload.m_knockback;
	std::vector< GameplayEffectDefinition const* > const onHitEffects = applyDirectHit ? payload.m_onHitEffects : std::vector< GameplayEffectDefinition const* >{};
	std::vector< ImpactActionDefinition > const onImpactBehaviors = applyImpact ? payload.m_onImpactBehaviors : std::vector< ImpactActionDefinition >{};
	AbilitySystemComponent const* expectedSourceASC = m_sourceASC;
	std::vector< std::unique_ptr< ImpactBehaviorExecution > > executions;
	executions.reserve( onImpactBehaviors.size() );
	std::string error;
	for ( ImpactActionDefinition const& action : onImpactBehaviors )
	{
		std::unique_ptr< ImpactBehaviorExecution > execution = action.m_definition->Prepare( context, error );
		if ( context.m_game.GetActorByHandle( context.m_effectCauser ) != this )
		{
			return;
		}
		if ( !execution )
		{
			executions.clear();
			break;
		}
		executions.push_back( std::move( execution ) );
	}

	// Every impact snapshot is prepared before cue removal or damage can invoke callbacks.
	if ( stopOnHit )
	{
		StopProjectile();
	}
	bool completedHitEffects = applyDirectHit;
	for ( GameplayEffectDefinition const* definition : onHitEffects )
	{
		Character* source = ResolveImpactSource( context );
		if ( !source || source->GetAbilitySystemComponent() != expectedSourceASC )
		{
			completedHitEffects = false;
			break;
		}
		AbilitySystemComponent* sourceASC = source->GetAbilitySystemComponent();
		Character* currentTarget = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_directTarget ) );
		AbilitySystemComponent* targetASC = GetLivingEnemyASC( *source, currentTarget );
		if ( !targetASC || !IsLoadedEffect( definition ) )
		{
			completedHitEffects = false;
			break;
		}
		GameplayEffect gameplayEffect( *definition );
		sourceASC->ApplyGameplayEffectToTarget( gameplayEffect, targetASC );
	}

	if ( Character const* source = completedHitEffects ? ResolveImpactSource( context ) : nullptr; source && source->GetAbilitySystemComponent() == expectedSourceASC )
	{
		GameHitResponse::TryApplyKnockback( response, knockback );
	}

	for ( std::unique_ptr< ImpactBehaviorExecution > const& execution : executions )
	{
		Character* source = ResolveImpactSource( context );
		if ( !source || source->GetAbilitySystemComponent() != expectedSourceASC || !execution->Execute( context, error ) )
		{
			break;
		}
	}
}

//-----------------------------------------------------------------------------------------------
void Projectile::Render() const
{
	if ( m_isDead || m_projectileDef.m_visualType != ProjectileVisualType::MESH )
	{
		return;
	}

	g_engine->m_render->BindShader( ShaderType::PBRLitStatic );
	g_engine->m_render->SetMaterialConstants( m_staticMeshDef->m_metallic, m_staticMeshDef->m_roughness, m_staticMeshDef->m_ambientOcclusion, m_staticMeshDef->m_emissiveIntensity );

	Actor::Render();

	g_engine->m_render->UnbindPBRTextures();
}

//-----------------------------------------------------------------------------------------------
Mat44 Projectile::GetModelToWorldTransform() const
{
	Mat44 transform = Actor::GetModelToWorldTransform();
	transform.Append( m_toEngineMatrix );

	return transform;
}
