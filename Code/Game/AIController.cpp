#include "Game/AIController.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/GameplayAbility_Configured.hpp"
#include "Game/PlayerController.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/Math/MathUtils.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

//-----------------------------------------------------------------------------------------------
namespace
{
	struct AttackConstraints
	{
		float m_usableRange;
		std::optional< float > m_startFacingTolerance;
	};

	AbilitySystemComponent* GetLivingAbilitySystem( Character const* character )
	{
		if ( !character || character->IsDead() )
		{
			return nullptr;
		}

		AbilitySystemComponent* asc = character->GetAbilitySystemComponent();
		if ( !asc )
		{
			return nullptr;
		}

		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f ? asc : nullptr;
	}

	GameplayAbilitySpec const* FindAbilitySpec( AbilitySystemComponent const& asc, GameplayTag const& abilityTag )
	{
		for ( GameplayAbilitySpec const& spec : asc.m_grantedAbilitySpecs )
		{
			if ( spec.m_instance && spec.m_instance->m_tag == abilityTag )
			{
				return &spec;
			}
		}
		return nullptr;
	}

	AttackConstraints GetAttackConstraints( GameplayAbilitySpec const* spec, float attackRange )
	{
		AttackConstraints constraints { attackRange, std::nullopt };
		auto const* definition = spec ? dynamic_cast< ConfiguredAbilityDefinition const* >( spec->m_definition ) : nullptr;
		if ( !definition )
		{
			return constraints;
		}

		constraints.m_startFacingTolerance = definition->GetStartFacingToleranceDegrees();
		for ( AbilityActionDefinition const& action : definition->m_actions )
		{
			if ( !action.m_descriptor || !action.m_definition )
			{
				continue;
			}

			std::optional< AbilityBehaviorApproach > const approach = action.m_definition->GetApproach();
			if ( !approach || !std::isfinite( approach->m_range ) || approach->m_range <= 0.f )
			{
				continue;
			}

			// Approach geometry can exclude points exactly on its outer edge.
			float const insideRange = std::nextafter( approach->m_range, 0.f );
			constraints.m_usableRange = ( std::min ) ( constraints.m_usableRange, insideRange );
		}
		return constraints;
	}
}

//-----------------------------------------------------------------------------------------------
AIController::AIController( Game* game, ActorHandle const& actorHandle )
	: Controller( game, actorHandle )
{
}

//-----------------------------------------------------------------------------------------------
void AIController::ClearTarget()
{
	m_targetHandle = ActorHandle::INVALID;
	m_isHolding = false;
}

//-----------------------------------------------------------------------------------------------
void AIController::Update()
{
	m_preferredVelocity = Vec2::ZERO;

	Character* character = dynamic_cast< Character* >( GetActor() );
	AbilitySystemComponent* asc = GetLivingAbilitySystem( character );
	if ( !asc )
	{
		ClearTarget();
		return;
	}

	PlayerController const* playerController = m_game->m_playerController;
	Character const* player = playerController ? dynamic_cast< Character const* >( m_game->GetActorByHandle( playerController->m_actorHandle ) ) : nullptr;
	if ( player == character || !GetLivingAbilitySystem( player ) )
	{
		ClearTarget();
		return;
	}

	if ( m_targetHandle != player->m_handle )
	{
		ClearTarget();
	}

	GameplayTagManager& tagManager = GameplayTagManager::Get();
	if ( !m_game->m_enableAI || !m_enable || asc->HasTag( tagManager.RequestTag( "State.Stunned" ) ) || asc->HasTag( tagManager.RequestTag( "State.Displaced" ) ) )
	{
		return;
	}

	float const gameDeltaSeconds = m_game->m_clock ? static_cast< float >( m_game->m_clock->GetDeltaSeconds() ) : 0.f;
	if ( !std::isfinite( gameDeltaSeconds ) || gameDeltaSeconds <= 0.f )
	{
		return;
	}

	CharacterDefinition const& definition = character->m_definition;
	Vec2 const offsetToTarget( player->m_position.x - character->m_position.x, player->m_position.y - character->m_position.y );
	float const distanceToTarget = offsetToTarget.GetLength();
	if ( !std::isfinite( distanceToTarget ) )
	{
		ClearTarget();
		return;
	}
	if ( !m_targetHandle.IsValid() )
	{
		if ( distanceToTarget >= definition.m_sightRadius )
		{
			return;
		}
		m_targetHandle = player->m_handle;
	}

	GameplayTag const abilityTag = tagManager.RequestTag( character->GetPrimaryAbility() );
	GameplayAbilitySpec const* abilitySpec = FindAbilitySpec( *asc, abilityTag );
	AttackConstraints const attack = GetAttackConstraints( abilitySpec, definition.m_attackRange );
	float const combatDistance = definition.m_combatDistance > 0.f ? ( std::min ) ( definition.m_combatDistance, attack.m_usableRange ) : attack.m_usableRange;
	float const releaseDistance = definition.m_resumeDistance > 0.f ? ( std::min ) ( definition.m_resumeDistance, attack.m_usableRange ) : attack.m_usableRange;
	constexpr float arrivalTolerance = 0.05f;
	float const arrivalDistance = ( std::min ) ( combatDistance + arrivalTolerance, releaseDistance );
	m_isHolding = distanceToTarget <= ( m_isHolding ? releaseDistance : arrivalDistance );

	if ( asc->HasActiveAbility() )
	{
		return;
	}

	float facingErrorDegrees = 0.f;
	if ( distanceToTarget > 0.f )
	{
		float& yawDegrees = character->m_orientation.m_yawDegrees;
		float const targetYawDegrees = offsetToTarget.GetOrientationDegrees();
		if ( definition.m_turnSpeed > 0.f )
		{
			yawDegrees = GetTurnedTowardDegrees( yawDegrees, targetYawDegrees, definition.m_turnSpeed * gameDeltaSeconds );
		}
		facingErrorDegrees = std::fabs( GetShortestAngularDispDegrees( yawDegrees, targetYawDegrees ) );
	}

	if ( m_isHolding )
	{
		if ( abilitySpec && ( !attack.m_startFacingTolerance || facingErrorDegrees <= *attack.m_startFacingTolerance ) )
		{
			auto* configuredAbility = dynamic_cast< GameplayAbility_Configured* >( abilitySpec->m_instance );
			if ( configuredAbility )
			{
				configuredAbility->SetTargetActor( m_targetHandle );
			}
			asc->TryActivateAbility( abilityTag );
		}
		return;
	}

	float movementSpeed = asc->GetNumericAttribute( GameAttributes::MovementSpeed );
	if ( !std::isfinite( movementSpeed ) || movementSpeed <= 0.f || distanceToTarget <= 0.f )
	{
		return;
	}

	if ( definition.m_slowdownDistance > 0.f )
	{
		constexpr float minimumApproachScale = 0.15f;
		float const slowdownScale = ( distanceToTarget - combatDistance ) / definition.m_slowdownDistance;
		movementSpeed *= GetClamped( slowdownScale, minimumApproachScale, 1.f );
	}

	if ( definition.m_turnSpeed > 0.f )
	{
		constexpr float turnSlowdownStartDegrees = 30.f;
		constexpr float turnSlowdownEndDegrees = 90.f;
		constexpr float minimumTurnScale = 0.35f;
		float const turnFraction = GetClampedZeroToOne( ( facingErrorDegrees - turnSlowdownStartDegrees ) / ( turnSlowdownEndDegrees - turnSlowdownStartDegrees ) );
		movementSpeed *= Interpolate( 1.f, minimumTurnScale, turnFraction );
	}

	float const movementDeltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );
	if ( !std::isfinite( movementDeltaSeconds ) || movementDeltaSeconds <= 0.f )
	{
		return;
	}

	float const arrivalGoal = GetClamped( arrivalDistance - arrivalTolerance * 0.5f, 0.f, combatDistance );
	float const arrivalSpeed = ( distanceToTarget - arrivalGoal ) / movementDeltaSeconds;
	m_preferredVelocity = offsetToTarget.GetNormalized() * ( std::min ) ( movementSpeed, arrivalSpeed );
}

//-----------------------------------------------------------------------------------------------
void AIController::RenderDebug() const
{
	Character const* character = dynamic_cast< Character const* >( GetActor() );
	if ( !character )
	{
		return;
	}

	g_engine->m_render->BindTexture( g_defaultWhiteTexture );
	g_engine->m_render->BindShader( ShaderType::Default );

	Mat44 discTransform;
	std::vector< Vertex > verts;

	discTransform.SetTranslation3D( character->m_position + Vec3( 0.f, 0.f, 0.01f ) );
	g_engine->m_render->SetModelConstants( discTransform );
	AddVertsForDisc3D( verts, Vec3::ZERO, character->m_definition.m_sightRadius, Rgba8::GREEN );
	g_engine->m_render->DrawVertexArray( verts );

	verts.clear();

	discTransform.SetTranslation3D( character->m_position + Vec3( 0.f, 0.f, 0.02f ) );
	g_engine->m_render->SetModelConstants( discTransform );
	AddVertsForDisc3D( verts, Vec3::ZERO, character->m_definition.m_attackRange, Rgba8::RED );
	g_engine->m_render->DrawVertexArray( verts );
}
