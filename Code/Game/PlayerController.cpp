#include "Game/PlayerController.hpp"

#include "Game/Character.hpp"
#include "Game/CombatGeometry.hpp"
#include "Game/CombatHUDLayout.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/GameCommon.hpp"
#include "Game/GameplayAbility_Configured.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "Engine/AbilitySystem/GameplayAbilityDefinition.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/DevConsole.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/Time.hpp"
#include "Engine/GameFramework/CylinderComponent.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"
#include "Engine/Input/InputSystem.hpp"
#include "Engine/Math/FloatRange.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Math/RaycastUtils.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/Renderer.hpp"
#include "Engine/Window/Window.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace
{
	struct PlayerCastSource
	{
		Game const* m_game;
		ActorHandle m_handle;
		Character const* m_character;
		AbilitySystemComponent const* m_asc;

		bool IsCurrent( PlayerController const& player ) const
		{
			return player.m_enable && player.m_game == m_game && player.m_actorHandle == m_handle && player.GetPossessedActor() == m_character && m_character->GetAbilitySystemComponent() == m_asc;
		}

		//-----------------------------------------------------------------------------------------------
		bool IsCurrentAutomatic( PlayerController const& player ) const
		{
			return IsCurrent( player ) && m_game && m_game->m_playerController == &player && m_game->m_playerCharacer == m_character &&
				m_character->m_game == m_game && m_character->m_controller == &player && m_asc->GetOwner() == m_character &&
				m_character->GetComponentByClass< AbilitySystemComponent >() == m_asc;
		}
	};

	class AutomaticAbilityScope
	{
	public:
		//-----------------------------------------------------------------------------------------------
		explicit AutomaticAbilityScope( bool& updating ) : m_updating( updating )
		{
			m_updating = true;
		}

		//-----------------------------------------------------------------------------------------------
		~AutomaticAbilityScope()
		{
			m_updating = false;
		}

		AutomaticAbilityScope( AutomaticAbilityScope const& ) = delete;
		AutomaticAbilityScope& operator=( AutomaticAbilityScope const& ) = delete;

	private:
		bool& m_updating;
	};

	struct AutomaticAbilityMetadata
	{
		bool  m_requiresTarget   = false;
		bool  m_replacesMovement = false;
		float m_targetRange      = 0.f;
	};

	//-----------------------------------------------------------------------------------------------
	bool TryGetAutomaticAbilityMetadata( ConfiguredAbilityDefinition const* definition, float range, AutomaticAbilityMetadata& metadata )
	{
		metadata.m_targetRange = range;
		if ( !definition )
		{
			return true;
		}

		std::vector< AbilityActionDefinition > const actions = definition->m_actions;
		for ( AbilityActionDefinition const& action : actions )
		{
			if ( !action.m_descriptor || !action.m_definition || action.m_definition->RequiresDyingSource() )
			{
				return false;
			}
			metadata.m_replacesMovement = action.m_definition->ReplacesMovementCommand() || metadata.m_replacesMovement;
			if ( !action.m_definition->RequiresTarget() )
			{
				continue;
			}

			metadata.m_requiresTarget = true;
			std::optional< AbilityBehaviorApproach > const approach = action.m_definition->GetApproach();
			if ( approach )
			{
				if ( !std::isfinite( approach->m_range ) || approach->m_range <= 0.f )
				{
					return false;
				}
				metadata.m_targetRange = ( std::min )( metadata.m_targetRange, approach->m_range );
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool RequiresManualAbilityInput( GameplayAbilityDefinition const& definition )
	{
		auto const* configured = dynamic_cast< ConfiguredAbilityDefinition const* >( &definition );
		return configured && !configured->AllowsAutoCast();
	}

	//-----------------------------------------------------------------------------------------------
	bool ShouldEnableAbilityAutoCast( PlayerAbilityBinding const& previousBinding, GameplayAbilityDefinition const& definition )
	{
		if ( RequiresManualAbilityInput( definition ) )
		{
			return false;
		}

		GameplayAbilityDefinition const* previousDefinition = GameplayAbilityDefinition::GetDefinitionByTag( previousBinding.m_abilityTag );
		return previousBinding.m_autoCastEnabled || ( previousDefinition && RequiresManualAbilityInput( *previousDefinition ) );
	}

	//-----------------------------------------------------------------------------------------------
	bool IsSameAutomaticBinding( PlayerAbilityBinding const& current, PlayerAbilityBinding const& captured )
	{
		return current.m_abilityTag == captured.m_abilityTag && current.m_autoCastEnabled == captured.m_autoCastEnabled &&
			current.m_autoTargetRange == captured.m_autoTargetRange;
	}

	//-----------------------------------------------------------------------------------------------
	bool IsGameplayInputSuspended( Game const* game )
	{
		return !game || !game->m_clock || game->m_clock->IsPaused() || game->IsGameplayInputBlocked() || ( g_engine->m_devConsole && g_engine->m_devConsole->IsOpen() );
	}

	bool IsIncapacitated( AbilitySystemComponent const& asc )
	{
		GameplayTagManager& tags = GameplayTagManager::Get();
		return asc.GetNumericAttribute( GameAttributes::Health ) <= 0.f || asc.HasTag( tags.RequestTag( "State.Stunned" ) ) || asc.HasTag( tags.RequestTag( "State.Displaced" ) );
	}

	//-----------------------------------------------------------------------------------------------
	bool IsWasdMovementKey( unsigned char key )
	{
		return key == 'W' || key == 'A' || key == 'S' || key == 'D';
	}

	//-----------------------------------------------------------------------------------------------
	GameplayTag GetLightAttackTag()
	{
		return GameplayTagManager::Get().RequestTag( "Ability.Melee.LightAttack" );
	}

	constexpr float GROUND_ARRIVAL_DISTANCE_SQUARED = 0.08f * 0.08f + 0.00001f;
	constexpr float MOVE_MARKER_RADIUS = 0.30f;
	constexpr double MOVE_MARKER_PULSE_DURATION = 0.28;
	constexpr double MOVE_MARKER_ARRIVAL_DURATION = 0.17;

	struct MeleeAttackGeometry
	{
		float m_range = 0.f;
		float m_angleDegrees = 0.f;
	};

	bool TryGetLightAttackGeometry( ConfiguredAbilityDefinition const* configured, MeleeAttackGeometry& result )
	{
		if ( !configured )
		{
			return false;
		}
		MeleeAttackGeometry geometry;
		bool foundApproach = false;
		for ( AbilityActionDefinition const& entry : configured->m_actions )
		{
			if ( !entry.m_descriptor || !entry.m_definition )
			{
				return false;
			}
			std::optional< AbilityBehaviorApproach > const approach = entry.m_definition->GetApproach();
			if ( !approach )
			{
				continue;
			}
			if ( !std::isfinite( approach->m_range ) || approach->m_range <= 0.f || !std::isfinite( approach->m_angleDegrees ) || approach->m_angleDegrees <= 0.f || approach->m_angleDegrees > 360.f )
			{
				return false;
			}

			if ( !foundApproach || approach->m_range < geometry.m_range )
			{
				geometry.m_range = approach->m_range;
			}
			if ( !foundApproach || approach->m_angleDegrees < geometry.m_angleDegrees )
			{
				geometry.m_angleDegrees = approach->m_angleDegrees;
			}
			foundApproach = true;
		}
		if ( !foundApproach )
		{
			return false;
		}
		result = geometry;
		return true;
	}

	bool IsFinite( Vec3 const& value )
	{
		return std::isfinite( value.x ) && std::isfinite( value.y ) && std::isfinite( value.z );
	}

	bool IsLivingCharacter( Character const& character )
	{
		if ( character.IsDead() || character.HasStartedDeath() )
		{
			return false;
		}

		AbilitySystemComponent const* asc = character.GetComponentByClass< AbilitySystemComponent >();
		if ( !asc || asc != character.GetAbilitySystemComponent() || asc->GetOwner() != &character || !asc->m_attributeSet )
		{
			return false;
		}

		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f;
	}

	float GetMouseGroundDistance( Vec3 const& start, Vec3 const& direction )
	{
		if ( start.z < 0.f || direction.z >= -0.0001f )
		{
			return -1.f;
		}

		float const distance = -start.z / direction.z;
		return std::isfinite( distance ) ? distance : -1.f;
	}

	//-----------------------------------------------------------------------------------------------
	bool TryGetGroundPosition( Vec3 const& start, Vec3 const& direction, Vec3& position )
	{
		float const distance = GetMouseGroundDistance( start, direction );
		if ( distance < 0.f )
		{
			return false;
		}

		Vec3 const ground = start + direction * distance;
		if ( !IsFinite( ground ) )
		{
			return false;
		}

		position = ground;
		return true;
	}

	bool IsCursorOverCombatHUD( Window& window, Vec2 const& uv )
	{
		AABB2 const screen = window.GetClientBounds();
		Vec2 const dimensions = screen.GetDimensions();
		Vec2 const cursor( screen.m_mins.x + uv.x * dimensions.x, screen.m_mins.y + uv.y * dimensions.y );
		return GetCombatHUDLayout( screen ).GetBounds( -300.f, 0.f, 300.f, 190.f ).IsPointInside( cursor );
	}

	bool IsImGuiCapturingPointer()
	{
		return ImGui::GetCurrentContext() && ( ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard );
	}

	//-----------------------------------------------------------------------------------------------
	bool HasWasdInputFocus()
	{
		return g_engine && g_engine->m_input && g_engine->m_window && g_engine->m_window->GetHwnd() && g_engine->m_window->HasFocus();
	}

	//-----------------------------------------------------------------------------------------------
	bool IsWasdInputCaptured()
	{
		return !HasWasdInputFocus() || IsImGuiCapturingPointer();
	}

	//-----------------------------------------------------------------------------------------------
	void ReleaseUnfocusedWasdInputs()
	{
		if ( !g_engine || !g_engine->m_input || HasWasdInputFocus() )
		{
			return;
		}

		InputSystem& input = *g_engine->m_input;
		input.HandleKeyReleased( 'W' );
		input.HandleKeyReleased( 'A' );
		input.HandleKeyReleased( 'S' );
		input.HandleKeyReleased( 'D' );
		input.HandleKeyReleased( KEYCODE_LEFT_MOUSE );
	}

	float GetTargetRadius( CylinderComponent const* cylinder )
	{
		if ( !cylinder )
		{
			return 0.f;
		}
		float const scaleX = std::fabs( cylinder->m_scale.x );
		float const scaleY = std::fabs( cylinder->m_scale.y );
		if ( !std::isfinite( scaleX ) || !std::isfinite( scaleY ) || !std::isfinite( cylinder->m_radius ) || cylinder->m_radius < 0.f )
		{
			return -1.f;
		}
		return cylinder->m_radius * ( scaleX > scaleY ? scaleX : scaleY );
	}

	float GetMarkerProgress( double now, double started, double duration )
	{
		if ( !std::isfinite( started ) || started < 0.0 )
		{
			return 1.f;
		}
		return static_cast< float >( std::clamp( ( now - started ) / duration, 0.0, 1.0 ) );
	}

	Rgba8 GetMarkerColor( float opacity )
	{
		return Rgba8( 105, 223, 232, static_cast< unsigned char >( opacity * 255.f + 0.5f ) );
	}

	void AppendMarkerArc( std::vector< Vertex >& vertices, Vec3 const& center, Rgba8 const& color, float radius, float width, float startDegrees, float sweepDegrees, int segments )
	{
		float const innerRadius = radius - 0.5f * width;
		float const outerRadius = radius + 0.5f * width;
		float const step = sweepDegrees / static_cast< float >( segments );
		Vec3 const start( CosDegrees( startDegrees ), SinDegrees( startDegrees ), 0.f );
		Vec3 inner = center + start * innerRadius;
		Vec3 outer = center + start * outerRadius;
		for ( int segment = 1; segment <= segments; ++segment )
		{
			float const angle = startDegrees + step * static_cast< float >( segment );
			Vec3 const radial( CosDegrees( angle ), SinDegrees( angle ), 0.f );
			Vec3 const nextInner = center + radial * innerRadius;
			Vec3 const nextOuter = center + radial * outerRadius;

			vertices.emplace_back( inner, color, Vec2::ZERO );
			vertices.emplace_back( outer, color, Vec2::ZERO );
			vertices.emplace_back( nextOuter, color, Vec2::ZERO );
			vertices.emplace_back( inner, color, Vec2::ZERO );
			vertices.emplace_back( nextOuter, color, Vec2::ZERO );
			vertices.emplace_back( nextInner, color, Vec2::ZERO );

			inner = nextInner;
			outer = nextOuter;
		}
	}

	void AppendMarkerDot( std::vector< Vertex >& vertices, Vec3 const& center, Rgba8 const& color, float radius, int segments )
	{
		float const step = 360.f / static_cast< float >( segments );
		Vec3 edge = center + Vec3( radius, 0.f, 0.f );
		for ( int segment = 1; segment <= segments; ++segment )
		{
			float const angle = step * static_cast< float >( segment );
			Vec3 const nextEdge = center + Vec3( radius * CosDegrees( angle ), radius * SinDegrees( angle ), 0.f );
			vertices.emplace_back( center, color, Vec2::ZERO );
			vertices.emplace_back( edge, color, Vec2::ZERO );
			vertices.emplace_back( nextEdge, color, Vec2::ZERO );
			edge = nextEdge;
		}
	}

	//-----------------------------------------------------------------------------------------------
	Vec3 ComputeWasdVelocity( InputSystem& input, Camera const& camera, float speed )
	{
		if ( !std::isfinite( speed ) || speed <= 0.f )
		{
			return Vec3::ZERO;
		}

		float const forwardInput = static_cast< float >( input.IsKeyDown( 'W' ) ) - static_cast< float >( input.IsKeyDown( 'S' ) );
		float const leftInput = static_cast< float >( input.IsKeyDown( 'A' ) ) - static_cast< float >( input.IsKeyDown( 'D' ) );
		if ( forwardInput == 0.f && leftInput == 0.f )
		{
			return Vec3::ZERO;
		}

		EulerAngles const flatOrientation( camera.GetOrientation().m_yawDegrees, 0.f, 0.f );
		Mat44 const basis = flatOrientation.GetAsMatrix_IFwd_JLeft_KUp();
		Vec3 const direction = basis.GetIBasis3D() * forwardInput + basis.GetJBasis3D() * leftInput;
		return direction.GetNormalized() * speed;
	}

	Vec3 ComputeClickVelocity( Vec3 const& position, Vec3 const& destination, float speed, float dt, float stopDistance )
	{
		if ( !IsFinite( position ) || !IsFinite( destination ) || !std::isfinite( speed ) || !std::isfinite( dt ) || !std::isfinite( stopDistance ) || speed <= 0.f || dt <= 0.f || stopDistance < 0.f )
		{
			return Vec3::ZERO;
		}

		Vec3 offset = destination - position;
		offset.z = 0.f;

		float const distance = offset.GetLength();

		if ( !std::isfinite( distance ) || distance <= stopDistance || distance <= 0.0001f )
		{
			return Vec3::ZERO;
		}

		float const arrivalSpeed = ( distance - stopDistance ) / dt;

		if ( speed > arrivalSpeed )
		{
			speed = arrivalSpeed;
		}

		return offset * ( speed / distance );
	}

	GameplayAbilitySpec const* FindSpec( AbilitySystemComponent const& asc, GameplayTag tag )
	{
		for ( GameplayAbilitySpec const& spec : asc.m_grantedAbilitySpecs )
		{
			GameplayAbility const* ability = spec.m_instance;
			if ( !ability || ability->m_tag != tag )
			{
				continue;
			}

			return spec.m_definition && ability->m_definition == spec.m_definition && ability->m_ownerASC == &asc && spec.m_definition->m_tag == tag ? &spec : nullptr;
		}

		return nullptr;
	}

	GameplayAbility* FindOnlyActiveAbility( AbilitySystemComponent const& asc )
	{
		GameplayAbility* active = nullptr;
		for ( GameplayAbilitySpec const& spec : asc.m_grantedAbilitySpecs )
		{
			if ( spec.m_instance && spec.m_instance->m_isActive )
			{
				if ( active && active != spec.m_instance )
				{
					return nullptr;
				}
				active = spec.m_instance;
			}
		}
		return active;
	}

	bool CanRequestAbility( AbilitySystemComponent const& asc, GameplayAbilitySpec const& spec, GameplayAbility_Configured const* completedRecovery )
	{
		if ( spec.m_definition->m_cooldownTag.IsValid() && asc.HasTag( spec.m_definition->m_cooldownTag ) )
		{
			return false;
		}
		for ( GameplayTag blocked : spec.m_definition->m_activationBlockedTags )
		{
			if ( asc.HasTag( blocked ) )
			{
				return false;
			}
		}
		if ( spec.m_instance == completedRecovery )
		{
			return true;
		}
		auto const* configured = dynamic_cast< GameplayAbility_Configured const* >( spec.m_instance );
		return configured ? configured->CanActivateAbility() : spec.m_instance->CanActivateAbility();
	}

	bool IsFacingMeleeTarget( Vec3 const& offset, Vec3 forward, float angleDegrees )
	{
		forward.z = 0.f;
		float const tolerance = ( std::min ) ( 30.f, angleDegrees * 0.5f );
		return offset.GetLengthSquared() <= 0.0001f || DotProduct3D( forward.GetNormalized(), offset.GetNormalized() ) >= CosDegrees( tolerance );
	}

	bool IsDeathLifecycleAbility( GameplayAbilityDefinition const& definition )
	{
		auto const* configured = dynamic_cast< ConfiguredAbilityDefinition const* >( &definition );
		return configured && configured->RequiresDyingSource();
	}

	AbilitySystemComponent* GetAbilityEquipmentTarget( PlayerController const& player, char const*& error )
	{
		auto* character = dynamic_cast< Character* >( player.GetPossessedActor() );
		AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;
		if ( !asc || asc->GetOwner() != character || character->m_game != player.m_game || character->m_controller != &player )
		{
			error = "Start a run before equipping an ability.";
			return nullptr;
		}

		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		GameplayTag const dead = GameplayTagManager::Get().RequestTag( "State.Dead" );
		if ( character->IsDead() || character->HasStartedDeath() || !std::isfinite( health ) || health <= 0.f || asc->HasTag( dead ) )
		{
			error = "The player must be alive to equip an ability.";
			return nullptr;
		}
		return asc;
	}

	PlayerAbilityBinding MakeAbilityBinding( unsigned char key, GameplayTag const& tag, std::string const& name, std::string const& iconPath )
	{
		return { key, tag, name.empty() ? GameplayTagManager::Get().GetTagName( tag ) : name, iconPath };
	}

	struct AbilityLearningSlot
	{
		AbilitySystemComponent* m_asc;
		int m_index;
		char const* m_error;
	};

	AbilityLearningSlot FindAbilityLearningSlot( PlayerController const& player, GameplayAbilityDefinition const& definition )
	{
		GameplayTag const tag = definition.m_tag;
		if ( !tag.IsValid() || GameplayAbilityDefinition::GetDefinitionByTag( tag ) != &definition )
		{
			return { nullptr, -1, "This ability definition is not loaded." };
		}
		if ( IsDeathLifecycleAbility( definition ) )
		{
			return { nullptr, -1, "A death lifecycle skill cannot be equipped in a player ability slot." };
		}
		char const* error = nullptr;
		AbilitySystemComponent* asc = GetAbilityEquipmentTarget( player, error );
		if ( !asc )
		{
			return { nullptr, -1, error };
		}
		for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
		{
			if ( spec.m_definition == &definition || ( spec.m_definition && spec.m_definition->m_tag == tag ) || ( spec.m_instance && spec.m_instance->m_tag == tag ) )
			{
				return { nullptr, -1, "The player already knows this ability." };
			}
		}

		int freeSlot = -1;
		auto const& bindings = player.GetAbilityBindings();
		for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
		{
			GameplayTag const existingTag = bindings [ index ].m_abilityTag;
			if ( existingTag == tag )
			{
				return { nullptr, -1, "This ability is already equipped." };
			}
			if ( freeSlot < 0 && !existingTag.IsValid() )
			{
				freeSlot = index;
			}
		}
		if ( freeSlot < 0 )
		{
			return { nullptr, -1, "All player ability slots are filled." };
		}
		return { asc, freeSlot, nullptr };
	}
}

PlayerController::CameraRenderOffset::CameraRenderOffset( Camera& camera, Vec3 const& offset )
{
	if ( offset != Vec3::ZERO )
	{
		m_camera = &camera;
		m_originalPosition = camera.GetPosition();
		camera.SetPosition( m_originalPosition + offset );
	}
}

PlayerController::CameraRenderOffset::~CameraRenderOffset()
{
	if ( m_camera )
	{
		m_camera->SetPosition( m_originalPosition );
	}
}

//-----------------------------------------------------------------------------------------------
PlayerController::PlayerController()
	: m_useWasdControls( g_gameConfigBlackboard.GetValue( "playerControlScheme", "WASD" ) != "Click" )
{
	float const distance     = g_gameConfigBlackboard.GetValue( "playerCameraDistance", m_cameraDistance );
	float const pitchDegrees = g_gameConfigBlackboard.GetValue( "playerCameraPitchDegrees", m_cameraPitchDegrees );
	float const targetHeight = g_gameConfigBlackboard.GetValue( "playerCameraTargetHeight", m_cameraTargetHeight );
	float const minDistance  = g_gameConfigBlackboard.GetValue( "playerCameraMinDistance", m_cameraMinDistance );
	float const maxDistance  = g_gameConfigBlackboard.GetValue( "playerCameraMaxDistance", m_cameraMaxDistance );
	float const zoomStep     = g_gameConfigBlackboard.GetValue( "playerCameraZoomStep", m_cameraZoomStep );
	float const zoomSpeed    = g_gameConfigBlackboard.GetValue( "playerCameraZoomSpeed", m_cameraZoomSpeed );

	if ( std::isfinite( distance ) && distance > 0.f )
	{
		m_cameraDistance = distance;
	}
	if ( std::isfinite( minDistance ) && std::isfinite( maxDistance ) && minDistance > 0.f && maxDistance >= minDistance )
	{
		m_cameraMinDistance = minDistance;
		m_cameraMaxDistance = maxDistance;
	}
	if ( std::isfinite( zoomStep ) && zoomStep > 0.f )
	{
		m_cameraZoomStep = zoomStep;
	}
	if ( std::isfinite( zoomSpeed ) && zoomSpeed > 0.f )
	{
		m_cameraZoomSpeed = zoomSpeed;
	}
	m_cameraDistance = ( std::clamp )( m_cameraDistance, m_cameraMinDistance, m_cameraMaxDistance );
	m_cameraTargetDistance = m_cameraDistance;

	if ( std::isfinite( pitchDegrees ) && pitchDegrees > 0.f && pitchDegrees < 90.f )
	{
		m_cameraPitchDegrees = pitchDegrees;
	}
	if ( std::isfinite( targetHeight ) )
	{
		m_cameraTargetHeight = targetHeight;
	}

	m_worldCamera = new Camera();
	m_worldCamera->SetCameraToRenderTransform( Mat44::MakeCameraToRenderTransform() );

	InitializeAbilityBindings();
}

PlayerController::~PlayerController()
{
	delete m_worldCamera;
	m_worldCamera = nullptr;
}

void PlayerController::InitializeAbilityBindings()
{
	m_abilityBindings =
	{ {
		{ '1', {}, {}, {} },
		{ '2', {}, {}, {} },
		{ '3', {}, {}, {} },
		{ '4', {}, {}, {} }
	} };
}

std::array< PlayerAbilityBinding, PLAYER_ABILITY_SLOT_COUNT > const& PlayerController::GetAbilityBindings() const
{
	return m_abilityBindings;
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::SetAbilityKey( int slotIndex, unsigned char keyCode, std::string& error )
{
	error.clear();

	if ( slotIndex < 0 || slotIndex >= PLAYER_ABILITY_SLOT_COUNT )
	{
		error = "Invalid ability slot.";
		return false;
	}

	bool const isLetter = keyCode >= 'A' && keyCode <= 'Z';
	bool const isDigit = keyCode >= '0' && keyCode <= '9';

	if ( keyCode != 0 && !isLetter && !isDigit && keyCode != KEYCODE_SPACE )
	{
		error = "Choose a letter, digit, or Space.";
		return false;
	}

	if ( keyCode == 'O' || keyCode == 'P' || keyCode == 'T' )
	{
		error = "O, P and T are reserved for time controls.";
		return false;
	}

	if ( m_useWasdControls && IsWasdMovementKey( keyCode ) )
	{
		error = "W, A, S and D are reserved for movement.";
		return false;
	}

	if ( keyCode != 0 )
	{
		for ( int index = 0; index < PLAYER_ABILITY_SLOT_COUNT; ++index )
		{
			if ( index != slotIndex && m_abilityBindings [ index ].m_keyCode == keyCode )
			{
				error = "This key is already assigned to another ability slot.";
				return false;
			}
		}
	}

	m_abilityBindings [ slotIndex ].m_keyCode = keyCode;
	m_abilityInput.Clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::IsValidAutoCastRange( float range ) noexcept
{
	return std::isfinite( range ) && range >= 0.1f && range <= 1000.f;
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::SetAbilityAutoCast( int slotIndex, bool enabled, float targetRange, std::string& error )
{
	error.clear();
	if ( slotIndex < 0 || slotIndex >= PLAYER_ABILITY_SLOT_COUNT )
	{
		error = "Invalid ability slot.";
		return false;
	}
	if ( !IsValidAutoCastRange( targetRange ) )
	{
		error = "Target range must be a finite number from 0.1 to 1000 meters.";
		return false;
	}

	PlayerAbilityBinding& binding = m_abilityBindings [ slotIndex ];
	GameplayAbilityDefinition const* definition = GameplayAbilityDefinition::GetDefinitionByTag( binding.m_abilityTag );
	if ( enabled && definition && RequiresManualAbilityInput( *definition ) )
	{
		error = "This skill must be cast manually with its assigned key.";
		return false;
	}

	binding.m_autoCastEnabled = enabled;
	binding.m_autoTargetRange = targetRange;
	return true;
}

void PlayerController::Update()
{
	UpdateInput( true );
}

void PlayerController::CaptureHitStopInput( double frameSeconds )
{
	m_hitStopInputOffsetSeconds += frameSeconds;
	UpdateInput( false );
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdateInput( bool allowSimulation )
{
	if ( m_useWasdControls && m_game && m_game->m_cameraMode == CameraMode::TopDown )
	{
		ReleaseUnfocusedWasdInputs();
	}

	Character* character = dynamic_cast< Character* >( GetPossessedActor() );
	AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;

	if ( !m_enable || !character || !asc || character->IsDead() || asc->GetNumericAttribute( GameAttributes::Health ) <= 0.f )
	{
		m_abilityInput.Clear();
		ClearCommands();
		if ( allowSimulation )
		{
			StopMovement();
		}
		return;
	}
	bool const freeFly = m_game->m_cameraMode == CameraMode::FreeFly;
	bool const cameraModeChanged = m_lastCameraMode != m_game->m_cameraMode;
	bool const gameplaySuspended = IsGameplayInputSuspended( m_game );
	if ( m_useWasdControls )
	{
		UpdateWasdInputRearm( gameplaySuspended || freeFly || cameraModeChanged || IsWasdInputCaptured() );
	}
	if ( gameplaySuspended )
	{
		m_abilityInput.Clear();
		m_isGroundMoveHeld = false;
		m_isLightAttackHeld = false;
		if ( allowSimulation )
		{
			StopMovement();
		}
		return;
	}

	int const frame = Clock::GetSystemClock().GetFrameCount();
	if ( m_lastInputFrame != frame - 1 || cameraModeChanged )
	{
		m_abilityInput.Clear();
		m_isLightAttackHeld = false;
	}
	m_lastInputFrame = frame;
	m_lastCameraMode = m_game->m_cameraMode;
	if ( !freeFly )
	{
		UpdateCameraZoom();
		UpdatePlayerCamera();
		if ( !m_useWasdControls )
		{
			UpdateFromMouse();
		}
	}

	GameplayTagManager& tags = GameplayTagManager::Get();
	bool const stunned = asc->HasTag( tags.RequestTag( "State.Stunned" ) );
	bool const displaced = asc->HasTag( tags.RequestTag( "State.Displaced" ) );
	if ( stunned || displaced )
	{
		m_abilityInput.Clear();
		m_isLightAttackHeld = false;
	}
	else
	{
		PlayerCastSource const source { m_game, m_actorHandle, character, asc };
		CaptureAbilityInput( allowSimulation );
		if ( allowSimulation && ( !source.IsCurrent( *this ) || character->IsDead() || IsIncapacitated( *asc ) || IsGameplayInputSuspended( m_game ) ) )
		{
			return;
		}
	}
	if ( !allowSimulation )
	{
		return;
	}
	if ( freeFly || stunned )
	{
		StopMovement();
	}
	else if ( !displaced )
	{
		if ( m_useWasdControls )
		{
			UpdateWasdMovement( *character, *asc );
		}
		else
		{
			UpdateMovementCommand();
		}
	}
	if ( freeFly )
	{
		UpdateFreeFlyCamera();
	}
}

void PlayerController::UpdateAbilityInput()
{
	CaptureAbilityInput( true );
}

double PlayerController::GetInputTimeSeconds()
{
	m_lastInputTimeSeconds = ( std::max )( m_lastInputTimeSeconds, GetCurrentTimeSeconds() - m_hitStopInputOffsetSeconds );
	return m_lastInputTimeSeconds;
}

//-----------------------------------------------------------------------------------------------
void PlayerController::CaptureAbilityInput( bool allowActivation )
{
	bool const freeFly = m_game && m_game->m_cameraMode == CameraMode::FreeFly;
	bool const wasd = m_useWasdControls && !freeFly;
	bool const uiCaptured = IsGameplayInputSuspended( m_game ) || ( wasd ? IsWasdInputCaptured() : IsImGuiCapturingPointer() );
	bool const mousePressed = !uiCaptured && g_engine->m_input->WasKeyJustPressed( KEYCODE_LEFT_MOUSE );
	if ( !m_abilityInput.BeginInputFrame( uiCaptured, mousePressed && !wasd ) )
	{
		m_isLightAttackHeld = false;
		return;
	}

	Character* character = dynamic_cast< Character* >( GetPossessedActor() );
	AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;
	if ( !asc || !m_enable || character->IsDead() || IsIncapacitated( *asc ) )
	{
		m_abilityInput.Clear();
		m_isLightAttackHeld = false;
		return;
	}

	double const now = GetInputTimeSeconds();
	bool manualRequested = m_abilityInput.Peek( now ) != nullptr;
	for ( PlayerAbilityBinding const& binding : m_abilityBindings )
	{
		unsigned char const key = binding.m_keyCode;
		if ( key == 0 || !binding.m_abilityTag.IsValid() || ( ( freeFly || wasd ) && IsWasdMovementKey( key ) ) || !g_engine->m_input->WasKeyJustPressed( key ) )
		{
			continue;
		}
		manualRequested = true;
		GameplayAbilitySpec const* spec = FindSpec( *asc, binding.m_abilityTag );
		if ( !spec )
		{
			continue;
		}
		PlayerAbilityRequest request;
		request.m_tag = binding.m_abilityTag;
		Vec3 point;
		Vec3 start;
		Vec3 direction;
		bool const hasWasdAim = wasd && GetWasdAimPoint( point, start, direction );
		if ( hasWasdAim || ( !wasd && !freeFly && GetMouseGroundPosition( point ) ) )
		{
			request.m_aimPoint = point;
		}
		auto const* definition = dynamic_cast< ConfiguredAbilityDefinition const* >( spec->m_definition );
		if ( definition && definition->RequiresTarget() )
		{
			bool const hasTargetRay = wasd ? hasWasdAim : !freeFly && GetMouseRay( start, direction );
			if ( hasTargetRay )
			{
				float const length = request.m_aimPoint ? ( *request.m_aimPoint - start ).GetLength() + 0.01f : 1000.f;
				request.m_target = PickEnemy( start, direction, length );
			}
			if ( !wasd && !request.m_target.IsValid() )
			{
				request.m_target = m_attackTargetHandle;
			}
		}
		m_abilityInput.Store( request, now );
		break;
	}
	if ( wasd )
	{
		CaptureWasdLightAttack( *asc, mousePressed, allowActivation, now );
	}
	if ( allowActivation )
	{
		manualRequested = manualRequested || m_abilityInput.Peek( now ) != nullptr ||
			( wasd && ( mousePressed || m_isLightAttackHeld ) ) || ( !wasd && m_attackTargetHandle.IsValid() );
		TryBufferedAbility( *character, *asc, now );
		if ( !manualRequested )
		{
			TryAutomaticAbility( *character, *asc, now );
		}
	}
}

//-----------------------------------------------------------------------------------------------
void PlayerController::CaptureWasdLightAttack( AbilitySystemComponent& asc, bool mousePressed, bool allowActivation, double now )
{
	if ( !g_engine->m_input->IsKeyDown( KEYCODE_LEFT_MOUSE ) )
	{
		m_isLightAttackHeld = false;
		return;
	}

	Vec3 aimPoint;
	if ( mousePressed )
	{
		m_isLightAttackHeld = GetWasdAimPoint( aimPoint );
	}
	if ( !m_isLightAttackHeld || m_abilityInput.Peek( now ) )
	{
		return;
	}
	if ( !mousePressed && !allowActivation )
	{
		return;
	}

	GameplayTag const lightTag = GetLightAttackTag();
	GameplayAbilitySpec const* spec = FindSpec( asc, lightTag );
	if ( !spec || ( asc.HasActiveAbility() && FindOnlyActiveAbility( asc ) != spec->m_instance ) )
	{
		return;
	}

	if ( !mousePressed )
	{
		auto const* light = dynamic_cast< GameplayAbility_Configured const* >( spec->m_instance );
		bool const canFinishRecovery = light && light->CanCancelRecovery();
		if ( ( asc.HasActiveAbility() && !canFinishRecovery ) ||
			!CanRequestAbility( asc, *spec, canFinishRecovery ? light : nullptr ) || !GetWasdAimPoint( aimPoint ) )
		{
			return;
		}
	}

	PlayerAbilityRequest request;
	request.m_tag = lightTag;
	request.m_aimPoint = aimPoint;
	m_abilityInput.Store( request, now );
}

void PlayerController::TryBufferedAbility( Character& character, AbilitySystemComponent& asc, double now )
{
	auto const* pending = m_abilityInput.Peek( now );
	if ( !pending )
	{
		return;
	}

	PlayerAbilityRequest const request = *pending;
	auto const movementRevision = m_movementCommandRevision;
	auto const revision = m_abilityInput.GetRevision();
	PlayerCastSource const source { m_game, m_actorHandle, &character, &asc };
	GameplayAbilitySpec const* spec = FindSpec( asc, request.m_tag );
	if ( !spec )
	{
		m_abilityInput.Clear();
		return;
	}

	GameplayAbility* incoming = spec->m_instance;
	auto const* grantedDefinition = spec->m_definition;
	auto* configured = dynamic_cast< GameplayAbility_Configured* >( incoming );
	auto const* definition = dynamic_cast< ConfiguredAbilityDefinition const* >( spec->m_definition );
	if ( definition && ( definition->RequiresDyingSource() || ( definition->RequiresTarget() && !GetLivingEnemy( request.m_target ) ) ) )
	{
		m_abilityInput.Clear();
		return;
	}
	GameplayAbility* active = FindOnlyActiveAbility( asc );
	auto* recovering = dynamic_cast< GameplayAbility_Configured* >( active );
	bool const canFinish = recovering && recovering->CanCancelRecovery();
	if ( !CanRequestAbility( asc, *spec, canFinish ? recovering : nullptr ) )
	{
		return;
	}

	if ( canFinish )
	{
		if ( !recovering->TryFinishRecovery() )
		{
			return;
		}
		if ( !source.IsCurrent( *this ) )
		{
			m_abilityInput.ClearIfCurrent( revision );
			return;
		}
		if ( m_abilityInput.GetRevision() != revision || !m_abilityInput.Peek( GetInputTimeSeconds() ) )
		{
			return;
		}
		spec = FindSpec( asc, request.m_tag );
		if ( !spec || spec->m_instance != incoming || spec->m_definition != grantedDefinition || character.IsDead() || IsIncapacitated( asc ) || IsGameplayInputSuspended( m_game ) || ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard )
		{
			m_abilityInput.ClearIfCurrent( revision );
			return;
		}
		if ( asc.HasActiveAbility() || !CanRequestAbility( asc, *spec, nullptr ) || ( definition && definition->RequiresTarget() && !GetLivingEnemy( request.m_target ) ) )
		{
			return;
		}
	}
	else if ( active )
	{
		auto const& cancelTags = spec->m_definition->m_cancelAbilitiesWithTags;
		if ( !active->m_definition || !active->m_definition->m_canBeCanceled || std::find( cancelTags.begin(), cancelTags.end(), active->m_tag ) == cancelTags.end() )
		{
			return;
		}
	}

	float const previousYaw = character.m_orientation.m_yawDegrees;
	if ( request.m_aimPoint )
	{
		Vec3 direction = *request.m_aimPoint - character.m_position;
		direction.z = 0.f;
		if ( direction.GetLengthSquared() > 0.0001f )
		{
			character.m_orientation.m_yawDegrees = direction.GetOrientationAboutZDegrees();
		}
	}
	if ( configured )
	{
		configured->SetTargetActor( request.m_target );
	}
	bool const replacesMovement = definition && definition->ReplacesMovementCommand();
	bool const activated = asc.TryActivateAbility( request.m_tag );
	if ( !source.IsCurrent( *this ) )
	{
		m_abilityInput.ClearIfCurrent( revision );
		return;
	}
	if ( activated && replacesMovement && m_movementCommandRevision == movementRevision )
	{
		ClearMovementCommand();
	}
	if ( m_abilityInput.GetRevision() != revision )
	{
		return;
	}
	spec = FindSpec( asc, request.m_tag );
	bool const sameGrant = spec && spec->m_instance == incoming && spec->m_definition == grantedDefinition;
	if ( configured && sameGrant )
	{
		configured->SetTargetActor( ActorHandle::INVALID );
	}
	if ( !activated )
	{
		character.m_orientation.m_yawDegrees = previousYaw;
	}
	if ( activated || !sameGrant )
	{
		m_abilityInput.ClearIfCurrent( revision );
	}
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::CanStartAutomaticAbility( Character const& character, AbilitySystemComponent const& asc ) const
{
	PlayerCastSource const source { m_game, m_actorHandle, &character, &asc };
	return source.IsCurrentAutomatic( *this ) && HasWasdInputFocus() && !IsImGuiCapturingPointer() &&
		!IsGameplayInputSuspended( m_game ) && m_game->m_cameraMode == CameraMode::TopDown &&
		m_game->GetCurrentState() == GameState::Playing && IsLivingCharacter( character ) && !character.IsKnockedBack() &&
		!asc.HasTag( GameplayTagManager::Get().RequestTag( "State.Dead" ) ) && IsFinite( character.m_position ) &&
		!IsIncapacitated( asc ) && !asc.HasActiveAbility();
}

//-----------------------------------------------------------------------------------------------
ActorHandle PlayerController::GetNearestAutomaticTarget( Character const& character, float range ) const
{
	if ( !m_game || !IsFinite( character.m_position ) || !std::isfinite( range ) || range <= 0.f )
	{
		return ActorHandle::INVALID;
	}

	GameplayTag const dead = GameplayTagManager::Get().RequestTag( "State.Dead" );
	ActorHandle nearest = ActorHandle::INVALID;
	float nearestDistanceSquared = range * range;
	for ( Actor const* actor : m_game->m_actors )
	{
		auto const* target = dynamic_cast< Character const* >( actor );
		if ( !target || GetLivingEnemy( target->m_handle ) != target || !IsFinite( target->m_position ) ||
			target->GetAbilitySystemComponent()->HasTag( dead ) )
		{
			continue;
		}

		float const distanceSquared = ( target->m_position - character.m_position ).GetLengthXYSquared();
		if ( std::isfinite( distanceSquared ) && distanceSquared <= nearestDistanceSquared )
		{
			nearest = target->m_handle;
			nearestDistanceSquared = distanceSquared;
		}
	}
	return nearest;
}

//-----------------------------------------------------------------------------------------------
void PlayerController::TryAutomaticAbility( Character& character, AbilitySystemComponent& asc, double now )
{
	if ( m_isUpdatingAutomaticAbility || !CanStartAutomaticAbility( character, asc ) || m_abilityInput.Peek( now ) )
	{
		return;
	}

	AutomaticAbilityScope scope( m_isUpdatingAutomaticAbility );
	PlayerCastSource const source { m_game, m_actorHandle, &character, &asc };
	auto const inputRevision = m_abilityInput.GetRevision();
	for ( int offset = 0; offset < PLAYER_ABILITY_SLOT_COUNT; ++offset )
	{
		int const slotIndex = ( m_nextAutomaticSlot + offset ) % PLAYER_ABILITY_SLOT_COUNT;
		PlayerAbilityBinding const binding = m_abilityBindings [ slotIndex ];
		if ( !binding.m_autoCastEnabled || !binding.m_abilityTag.IsValid() || !IsValidAutoCastRange( binding.m_autoTargetRange ) )
		{
			continue;
		}
		GameplayAbilitySpec const* spec = FindSpec( asc, binding.m_abilityTag );
		if ( !spec || !CanRequestAbility( asc, *spec, nullptr ) )
		{
			continue;
		}

		GameplayAbility* incoming = spec->m_instance;
		GameplayAbilityDefinition const* grantedDefinition = spec->m_definition;
		auto* configured = dynamic_cast< GameplayAbility_Configured* >( incoming );
		auto const* definition = dynamic_cast< ConfiguredAbilityDefinition const* >( grantedDefinition );
		AutomaticAbilityMetadata metadata;
		bool const validMetadata = TryGetAutomaticAbilityMetadata( definition, binding.m_autoTargetRange, metadata );
		if ( !source.IsCurrentAutomatic( *this ) || !CanStartAutomaticAbility( character, asc ) ||
			m_abilityInput.GetRevision() != inputRevision || m_abilityInput.Peek( GetInputTimeSeconds() ) )
		{
			return;
		}
		spec = FindSpec( asc, binding.m_abilityTag );
		if ( !validMetadata || metadata.m_replacesMovement || !spec || spec->m_instance != incoming || spec->m_definition != grantedDefinition ||
			!grantedDefinition || RequiresManualAbilityInput( *grantedDefinition ) ||
			!IsSameAutomaticBinding( m_abilityBindings [ slotIndex ], binding ) || !CanRequestAbility( asc, *spec, nullptr ) ||
			( metadata.m_requiresTarget && !configured ) )
		{
			continue;
		}

		PlayerAbilityRequest request;
		request.m_tag = binding.m_abilityTag;
		if ( metadata.m_requiresTarget )
		{
			request.m_target = GetNearestAutomaticTarget( character, metadata.m_targetRange );
			Character const* target = GetLivingEnemy( request.m_target );
			if ( !target || !IsFinite( target->m_position ) ||
				target->GetAbilitySystemComponent()->HasTag( GameplayTagManager::Get().RequestTag( "State.Dead" ) ) ||
				( target->m_position - character.m_position ).GetLengthXYSquared() > metadata.m_targetRange * metadata.m_targetRange )
			{
				continue;
			}
		}
		Vec3 aimPoint;
		if ( m_useWasdControls ? GetWasdAimPoint( aimPoint ) : GetMouseGroundPosition( aimPoint ) )
		{
			request.m_aimPoint = aimPoint;
		}

		float const previousYaw = character.m_orientation.m_yawDegrees;
		if ( request.m_aimPoint )
		{
			Vec3 direction = *request.m_aimPoint - character.m_position;
			direction.z = 0.f;
			if ( IsFinite( direction ) && direction.GetLengthSquared() > 0.0001f )
			{
				character.m_orientation.m_yawDegrees = direction.GetOrientationAboutZDegrees();
			}
		}
		if ( configured )
		{
			configured->SetTargetActor( request.m_target );
		}
		bool const activated = asc.TryActivateAbility( request.m_tag );
		if ( !source.IsCurrentAutomatic( *this ) )
		{
			return;
		}
		if ( activated )
		{
			m_nextAutomaticSlot = ( slotIndex + 1 ) % PLAYER_ABILITY_SLOT_COUNT;
		}
		if ( m_abilityInput.GetRevision() != inputRevision )
		{
			return;
		}
		spec = FindSpec( asc, request.m_tag );
		bool const sameGrant = spec && spec->m_instance == incoming && spec->m_definition == grantedDefinition;
		if ( configured && sameGrant )
		{
			configured->SetTargetActor( ActorHandle::INVALID );
		}
		if ( !activated )
		{
			character.m_orientation.m_yawDegrees = previousYaw;
		}
		if ( activated || !sameGrant )
		{
			return;
		}
		if ( !CanStartAutomaticAbility( character, asc ) || m_abilityInput.GetRevision() != inputRevision || m_abilityInput.Peek( GetInputTimeSeconds() ) )
		{
			return;
		}
	}
}

void PlayerController::UpdateFromMouse()
{
	if ( IsGameplayInputSuspended( m_game ) )
	{
		m_abilityInput.Clear();
		m_isGroundMoveHeld = false;
		return;
	}
	bool const isDown = g_engine->m_input->IsKeyDown( KEYCODE_LEFT_MOUSE );
	bool const justPressed = g_engine->m_input->WasKeyJustPressed( KEYCODE_LEFT_MOUSE );

	if ( !isDown || justPressed )
	{
		m_isGroundMoveHeld = false;
	}

	if ( ImGui::GetIO().WantCaptureMouse )
	{
		m_isGroundMoveHeld = false;
		return;
	}

	Vec3 start;
	Vec3 direction;
	Vec2 cursorUV;

	if ( !GetMouseRay( start, direction, &cursorUV ) )
	{
		return;
	}

	float const distance = GetMouseGroundDistance( start, direction );
	bool const hasGround = distance >= 0.f;

	if ( hasGround )
	{
		Vec3 const position = start + direction * distance;
		if ( !IsFinite( position ) )
		{
			return;
		}
		m_mousePos = position;
	}

	if ( !isDown )
	{
		return;
	}

	if ( IsCursorOverCombatHUD( *g_engine->m_window, cursorUV ) )
	{
		m_isGroundMoveHeld = false;
		return;
	}

	if ( justPressed )
	{
		ActorHandle const target = PickEnemy( start, direction, hasGround ? distance + 0.01f : 1000.f );

		if ( target.IsValid() )
		{
			ClearMovementCommand();
			m_attackTargetHandle = target;
			return;
		}

		m_isGroundMoveHeld = hasGround;
	}

	if ( !m_isGroundMoveHeld || !hasGround )
	{
		return;
	}

	++m_movementCommandRevision;
	m_attackTargetHandle = ActorHandle::INVALID;
	m_mouseTargetPos = m_mousePos;
	m_hasMoveCommand = true;

	if ( justPressed )
	{
		m_moveMarkerPulseSeconds = m_game->m_clock->GetTotalSeconds();
		m_moveMarkerArrivalSeconds = -1.0;
	}
	else if ( m_moveMarkerArrivalSeconds >= 0.0 )
	{
		Actor const* owner = GetPossessedActor();
		if ( owner && ( m_mouseTargetPos - owner->m_position ).GetLengthXYSquared() > GROUND_ARRIVAL_DISTANCE_SQUARED )
		{
			m_moveMarkerArrivalSeconds = -1.0;
		}
	}
}

ActorHandle PlayerController::PickEnemy( Vec3 const& start, Vec3 const& direction, float length ) const
{
	Character const* owner = dynamic_cast< Character const* >( GetPossessedActor() );
	if ( !m_game || !owner || owner->m_game != m_game || !IsFinite( start ) || !IsFinite( direction ) ||
		direction.GetLengthSquared() <= 0.f || !std::isfinite( length ) || length <= 0.f )
	{
		return ActorHandle::INVALID;
	}

	Vec3 const normal = direction.GetNormalized();
	ActorHandle result = ActorHandle::INVALID;
	float nearest = length;
	for ( Actor const* actor : m_game->m_actors )
	{
		Character const* target = dynamic_cast< Character const* >( actor );
		if ( !target || target->m_game != m_game || m_game->GetActorByHandle( target->m_handle ) != target ||
			!IsLivingCharacter( *target ) || !GameTargeting::AreEnemies( *owner, *target ) )
		{
			continue;
		}

		CylinderComponent const* cylinder = target->GetComponentByClass< CylinderComponent >();
		float const radius = GetTargetRadius( cylinder );
		if ( !cylinder || !std::isfinite( radius ) || radius <= 0.f || !IsFinite( target->m_position ) )
		{
			continue;
		}

		float const min = target->m_position.z + cylinder->m_start * cylinder->m_scale.z;
		float const max = target->m_position.z + cylinder->m_end * cylinder->m_scale.z;
		if ( !std::isfinite( min ) || !std::isfinite( max ) || min == max )
		{
			continue;
		}

		FloatRange const zRange = min < max ? FloatRange( min, max ) : FloatRange( max, min );
		RaycastResult3D const hit = RaycastVsCylinderZ3D( start, normal, length, target->m_position.GetXY(), zRange, radius );
		if ( hit.m_didImpact && std::isfinite( hit.m_impactDistance ) && hit.m_impactDistance >= 0.f && hit.m_impactDistance <= nearest )
		{
			nearest = hit.m_impactDistance;
			result = target->m_handle;
		}
	}

	return result;
}

Character* PlayerController::GetLivingEnemy( ActorHandle const& handle ) const
{
	Character const* owner = dynamic_cast< Character const* >( GetPossessedActor() );
	Character* target = m_game ? dynamic_cast< Character* >( m_game->GetActorByHandle( handle ) ) : nullptr;

	if ( !owner || owner->m_game != m_game || !target || target->m_game != m_game ||
		!IsLivingCharacter( *target ) || !GameTargeting::AreEnemies( *owner, *target ) )
	{
		return nullptr;
	}

	return target;
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdateMovementCommand()
{
	Character* character = dynamic_cast< Character* >( GetPossessedActor() );
	AbilitySystemComponent* asc = character ? character->GetAbilitySystemComponent() : nullptr;
	MovementComponent* movement = character ? character->GetComponentByClass< MovementComponent >() : nullptr;

	if ( !m_enable || !asc || !movement || character->IsDead() || IsIncapacitated( *asc ) || IsGameplayInputSuspended( m_game ) )
	{
		return;
	}

	auto const movementRevision = m_movementCommandRevision;
	Character* target = GetLivingEnemy( m_attackTargetHandle );

	if ( m_attackTargetHandle.IsValid() && !target )
	{
		ClearCommands();
		StopMovement();
		return;
	}

	GameplayTag const lightTag = GetLightAttackTag();
	GameplayAbilitySpec const* spec = target ? FindSpec( *asc, lightTag ) : nullptr;
	auto* configuredAbility = spec ? dynamic_cast< GameplayAbility_Configured* >( spec->m_instance ) : nullptr;
	auto const* definition = spec ? dynamic_cast< ConfiguredAbilityDefinition const* >( spec->m_definition ) : nullptr;
	MeleeAttackGeometry geometry;
	float const targetRadius = target ? GetTargetRadius( target->GetComponentByClass< CylinderComponent >() ) : 0.f;

	if ( target && ( !configuredAbility || !std::isfinite( targetRadius ) || targetRadius < 0.f || !TryGetLightAttackGeometry( definition, geometry ) ) )
	{
		ClearCommands();
		StopMovement();
		return;
	}

	float const dt = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );
	Vec3 const destination = target ? target->m_position : m_mouseTargetPos;
	float const contactDistance = targetRadius + geometry.m_range;
	float const stopDistance = target ? targetRadius + geometry.m_range * 0.9f : 0.08f;
	Vec3 const velocity = target || m_hasMoveCommand ? ComputeClickVelocity( character->m_position, destination, asc->GetNumericAttribute( GameAttributes::MovementSpeed ), dt, stopDistance ) : Vec3::ZERO;

	Vec3 offset = destination - character->m_position;
	offset.z = 0.f;
	bool const hasPendingSkill = m_abilityInput.Peek( GetInputTimeSeconds() ) != nullptr;
	PlayerCastSource const source { m_game, m_actorHandle, character, asc };
	auto const revision = m_abilityInput.GetRevision();
	if ( asc->HasActiveAbility() )
	{
		bool const needsMovement = velocity.GetLengthSquared() > 0.f && ( m_hasMoveCommand || ( target && offset.GetLengthSquared() > contactDistance * contactDistance ) );
		auto* active = dynamic_cast< GameplayAbility_Configured* >( FindOnlyActiveAbility( *asc ) );
		bool const canFinish = active && active->CanCancelRecovery();
		bool const needsTurn = target && !IsFacingMeleeTarget( offset, character->m_orientation.GetForwardDir_IFwd_JLeft_KUp(), geometry.m_angleDegrees );
		bool const canRepeatAttack = canFinish && target && offset.GetLengthSquared() <= contactDistance * contactDistance && !hasPendingSkill && CanRequestAbility( *asc, *spec, active );
		if ( canFinish && ( needsMovement || needsTurn || canRepeatAttack ) && active->TryFinishRecovery() )
		{
			if ( source.IsCurrent( *this ) && revision == m_abilityInput.GetRevision() && !asc->HasActiveAbility() )
			{
				UpdateMovementCommand();
			}
			return;
		}
		movement->SetVelocity( Vec3::ZERO );
		SetAnimationSpeed( velocity.GetLengthSquared() > 0.f ? 1.f : 0.f );
		return;
	}

	movement->SetVelocity( velocity );
	SetAnimationSpeed( velocity.GetLengthSquared() );

	if ( m_hasMoveCommand && offset.GetLengthSquared() <= GROUND_ARRIVAL_DISTANCE_SQUARED )
	{
		m_hasMoveCommand = false;
		if ( m_moveMarkerArrivalSeconds < 0.0 )
		{
			m_moveMarkerArrivalSeconds = m_game->m_clock->GetTotalSeconds();
		}
	}

	Vec3 const facing = target ? offset : velocity;

	if ( facing.GetLengthSquared() > 0.0001f && dt > 0.f )
	{
		character->m_orientation.m_yawDegrees = GetTurnedTowardDegrees( character->m_orientation.m_yawDegrees, facing.GetOrientationAboutZDegrees(), 720.f * dt );
	}

	if ( !target || dt <= 0.f || hasPendingSkill )
	{
		return;
	}

	Vec3 const forward = character->m_orientation.GetForwardDir_IFwd_JLeft_KUp();
	bool const aligned = IsFacingMeleeTarget( offset, forward, geometry.m_angleDegrees );
	Vec2 const targetCenter( target->m_position.x, target->m_position.y );
	Vec2 const origin( character->m_position.x, character->m_position.y );

	if ( aligned && DoesDiscOverlapMeleeSector( targetCenter, targetRadius, origin, Vec2( forward.x, forward.y ), geometry.m_range, geometry.m_angleDegrees ) )
	{
		configuredAbility->SetTargetActor( target->m_handle );
		bool const replacesMovement = definition->ReplacesMovementCommand();
		bool const activated = asc->TryActivateAbility( lightTag );
		if ( !source.IsCurrent( *this ) )
		{
			return;
		}
		if ( activated && replacesMovement && m_movementCommandRevision == movementRevision )
		{
			ClearMovementCommand();
		}
		if ( revision != m_abilityInput.GetRevision() )
		{
			return;
		}
		spec = FindSpec( *asc, lightTag );
		if ( spec && spec->m_instance == configuredAbility && spec->m_definition == definition )
		{
			configuredAbility->SetTargetActor( ActorHandle::INVALID );
		}
		if ( activated )
		{
			StopMovement();
		}
	}
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdateWasdInputRearm( bool inputCaptured )
{
	if ( ( !inputCaptured && !m_wasdNeedsRelease ) || !g_engine || !g_engine->m_input )
	{
		return;
	}

	InputSystem& input = *g_engine->m_input;
	m_wasdNeedsRelease = input.IsKeyDown( 'W' ) || input.IsKeyDown( 'A' ) || input.IsKeyDown( 'S' ) || input.IsKeyDown( 'D' );
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdateWasdMovement( Character& character, AbilitySystemComponent& asc )
{
	MovementComponent* movement = character.GetComponentByClass< MovementComponent >();
	if ( !movement )
	{
		return;
	}
	if ( IsWasdInputCaptured() )
	{
		StopMovement();
		return;
	}

	float const speed = asc.GetNumericAttribute( GameAttributes::MovementSpeed );
	Vec3 const velocity = m_wasdNeedsRelease ? Vec3::ZERO : ComputeWasdVelocity( *g_engine->m_input, *m_worldCamera, speed );
	if ( asc.HasActiveAbility() && !character.AllowsMovementWhileCasting() )
	{
		bool const wantsMovement = velocity.GetLengthSquared() > 0.f;
		auto* active = dynamic_cast< GameplayAbility_Configured* >( FindOnlyActiveAbility( asc ) );
		PlayerCastSource const source { m_game, m_actorHandle, &character, &asc };
		auto const revision = m_abilityInput.GetRevision();
		if ( wantsMovement && active && active->TryFinishRecovery() )
		{
			if ( source.IsCurrent( *this ) && revision == m_abilityInput.GetRevision() && !character.IsDead() &&
				!IsIncapacitated( asc ) && !IsGameplayInputSuspended( m_game ) && m_game->m_cameraMode == CameraMode::TopDown &&
				!asc.HasActiveAbility() )
			{
				UpdateWasdMovement( character, asc );
			}
			return;
		}
		movement->SetVelocity( Vec3::ZERO );
		SetAnimationSpeed( wantsMovement ? 1.f : 0.f );
		return;
	}

	movement->SetVelocity( velocity );
	SetAnimationSpeed( velocity.GetLengthSquared() );

	Vec3 aimPoint;
	if ( GetWasdAimPoint( aimPoint ) )
	{
		Vec3 facing = aimPoint - character.m_position;
		facing.z = 0.f;
		if ( IsFinite( facing ) && facing.GetLengthSquared() > 0.0001f )
		{
			character.m_orientation.m_yawDegrees = facing.GetOrientationAboutZDegrees();
		}
	}
}

//-----------------------------------------------------------------------------------------------
void PlayerController::SetEnabled( bool enabled )
{
	if ( enabled && !m_enable && m_useWasdControls )
	{
		UpdateWasdInputRearm( true );
	}
	Controller::SetEnabled( enabled );
	if ( !enabled )
	{
		if ( m_game && m_game->m_playerController == this )
		{
			m_game->ClearImpactFeedback();
		}
		m_abilityInput.Clear();
		ClearCommands();
	}
}

void PlayerController::ClearMovementCommand()
{
	++m_movementCommandRevision;
	m_attackTargetHandle = ActorHandle::INVALID;
	m_hasMoveCommand = false;
	m_moveMarkerPulseSeconds = -1.0;
	m_moveMarkerArrivalSeconds = -1.0;
}

//-----------------------------------------------------------------------------------------------
void PlayerController::ClearCommands()
{
	ClearMovementCommand();
	m_isGroundMoveHeld = false;
	m_isLightAttackHeld = false;
	m_hoveredEnemyHandle = ActorHandle::INVALID;
	if ( m_useWasdControls )
	{
		UpdateWasdInputRearm( true );
	}
}

void PlayerController::StopMovement()
{
	Actor* actor = GetPossessedActor();
	MovementComponent* movement = actor ? actor->GetComponentByClass< MovementComponent >() : nullptr;

	if ( movement )
	{
		movement->SetVelocity( Vec3::ZERO );
	}

	SetAnimationSpeed( 0.f );
}

void PlayerController::SetAnimationSpeed( float speed ) const
{
	Actor* actor = GetPossessedActor();
	SkeletalMeshComponent* mesh = actor ? actor->GetComponentByClass< SkeletalMeshComponent >() : nullptr;

	if ( mesh && mesh->m_animator )
	{
		mesh->m_animator->SetFloat( "Speed", speed );
	}
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdateCameraZoom()
{
	if ( !m_game || m_game->GetCurrentState() != GameState::Playing ||
		m_game->m_cameraMode != CameraMode::TopDown || IsGameplayInputSuspended( m_game ) )
	{
		return;
	}

	Clock const& clock = Clock::GetSystemClock();
	int const frame = clock.GetFrameCount();
	if ( m_lastCameraZoomFrame == frame )
	{
		return;
	}
	m_lastCameraZoomFrame = frame;

	Window* const window = g_engine ? g_engine->m_window : nullptr;
	if ( window && window->GetHwnd() && window->HasFocus() && ImGui::GetCurrentContext() && !IsImGuiCapturingPointer() )
	{
		Vec2 const cursorUV = window->GetNormalizedMouseUV();
		bool const insideWindow = std::isfinite( cursorUV.x ) && std::isfinite( cursorUV.y ) &&
			cursorUV.x >= 0.f && cursorUV.x < 1.f && cursorUV.y > 0.f && cursorUV.y <= 1.f;
		float const wheel = ImGui::GetIO().MouseWheel;
		if ( insideWindow && !IsCursorOverCombatHUD( *window, cursorUV ) && std::isfinite( wheel ) && wheel != 0.f )
		{
			double const distance = m_cameraTargetDistance - static_cast< double >( wheel ) * m_cameraZoomStep;
			m_cameraTargetDistance = static_cast< float >( ( std::clamp )( distance,
				static_cast< double >( m_cameraMinDistance ), static_cast< double >( m_cameraMaxDistance ) ) );
		}
	}

	double const frameSeconds = clock.GetDeltaSeconds();
	if ( !std::isfinite( frameSeconds ) || frameSeconds <= 0.0 )
	{
		return;
	}
	double const elapsedSeconds = ( std::min )( frameSeconds, 0.1 );
	double const blend = 1.0 - std::exp( -static_cast< double >( m_cameraZoomSpeed ) * elapsedSeconds );
	double const distance = m_cameraDistance + ( static_cast< double >( m_cameraTargetDistance ) - m_cameraDistance ) * blend;
	m_cameraDistance = static_cast< float >( ( std::clamp )( distance,
		static_cast< double >( m_cameraMinDistance ), static_cast< double >( m_cameraMaxDistance ) ) );
	if ( std::abs( m_cameraTargetDistance - m_cameraDistance ) < 0.001f )
	{
		m_cameraDistance = m_cameraTargetDistance;
	}
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdatePlayerCamera()
{
	Actor* actor = GetPossessedActor();

	if ( !actor )
	{
		return;
	}

	Vec3 const target = actor->m_position + Vec3( 0.f, 0.f, m_cameraTargetHeight );
	EulerAngles const orientation( 0.f, m_cameraPitchDegrees, 0.f );
	Vec3 const forward = orientation.GetAsMatrix_IFwd_JLeft_KUp().GetIBasis3D();

	m_worldCamera->SetPosition( target - forward * m_cameraDistance );
	m_worldCamera->SetOrientation( orientation );
}

void PlayerController::Possess( Actor* actor )
{
	ClearCommands();
	m_abilityInput.Clear();
	m_hitStopInputOffsetSeconds = 0.0;
	m_lastInputTimeSeconds = 0.0;

	Game* const previousGame = m_game;
	if ( previousGame && previousGame->m_playerController == this )
	{
		previousGame->ClearImpactFeedback();
	}
	Character* character = dynamic_cast< Character* >( actor );
	m_game = character ? character->m_game : nullptr;
	if ( m_game && m_game != previousGame && m_game->m_playerController == this )
	{
		m_game->ClearImpactFeedback();
	}
	m_actorHandle = character ? character->m_handle : ActorHandle::INVALID;

	if ( character )
	{
		m_mouseTargetPos = character->m_position;
		character->PossessedBy( this );
	}
}

Actor* PlayerController::GetPossessedActor() const
{
	return m_game ? m_game->GetActorByHandle( m_actorHandle ) : nullptr;
}

bool PlayerController::GetMouseRay( Vec3& start, Vec3& direction, Vec2* cursorUV ) const
{
	if ( !g_engine || !g_engine->m_window || !m_worldCamera )
	{
		return false;
	}

	IntVec2 const size = g_engine->m_window->GetClientDimensions();
	if ( size.x <= 0 || size.y <= 0 )
	{
		return false;
	}

	Vec2 const uv = g_engine->m_window->GetNormalizedMouseUV();

	if ( !std::isfinite( uv.x ) || !std::isfinite( uv.y ) || uv.x < 0.f || uv.x > 1.f || uv.y < 0.f || uv.y > 1.f )
	{
		return false;
	}

	float const aspect = static_cast< float >( size.x ) / static_cast< float >( size.y );
	float const tangent = tanf( ConvertDegreesToRadians( 30.f ) );
	Mat44 const camera = m_worldCamera->GetCameraToWorldTransform();

	start = camera.GetTranslation3D();
	direction = ( camera.GetIBasis3D() - camera.GetJBasis3D() * ( ( uv.x * 2.f - 1.f ) * tangent * aspect ) + camera.GetKBasis3D() * ( ( uv.y * 2.f - 1.f ) * tangent ) ).GetNormalized();

	if ( cursorUV )
	{
		*cursorUV = uv;
	}
	return IsFinite( start ) && IsFinite( direction ) && direction.GetLengthSquared() > 0.f;
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::GetMouseGroundPosition( Vec3& position ) const
{
	Vec3 start;
	Vec3 direction;
	return GetMouseRay( start, direction ) && TryGetGroundPosition( start, direction, position );
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::GetWasdAimPoint( Vec3& position ) const
{
	Vec3 start;
	Vec3 direction;
	return GetWasdAimPoint( position, start, direction );
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::GetWasdAimPoint( Vec3& position, Vec3& start, Vec3& direction ) const
{
	Vec2 cursorUV;
	return GetMouseRay( start, direction, &cursorUV ) && cursorUV.x < 1.f && cursorUV.y > 0.f &&
		!IsCursorOverCombatHUD( *g_engine->m_window, cursorUV ) && TryGetGroundPosition( start, direction, position );
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::CanShowPointerFeedback() const
{
	if ( !m_enable || !g_engine || !g_engine->m_window || !g_engine->m_window->GetHwnd() ||
		!g_engine->m_window->HasFocus() || IsGameplayInputSuspended( m_game ) ||
		m_game->m_playerController != this || m_game->GetCurrentState() != GameState::Playing ||
		m_game->m_cameraMode != CameraMode::TopDown )
	{
		return false;
	}

	Character const* player = dynamic_cast< Character const* >( GetPossessedActor() );
	return player && player == m_game->m_playerCharacer && player->m_game == m_game &&
		player->m_controller == this && IsLivingCharacter( *player );
}

//-----------------------------------------------------------------------------------------------
void PlayerController::UpdatePointerFeedback()
{
	if ( m_useWasdControls && m_game && m_game->m_cameraMode == CameraMode::TopDown )
	{
		ReleaseUnfocusedWasdInputs();
	}

	m_hoveredEnemyHandle = ActorHandle::INVALID;
	if ( !CanShowPointerFeedback() || IsImGuiCapturingPointer() )
	{
		return;
	}

	Vec3 start;
	Vec3 direction;
	Vec2 cursorUV;
	if ( !GetMouseRay( start, direction, &cursorUV ) || IsCursorOverCombatHUD( *g_engine->m_window, cursorUV ) )
	{
		return;
	}

	float const distance = GetMouseGroundDistance( start, direction );
	m_hoveredEnemyHandle = PickEnemy( start, direction, distance >= 0.f ? distance + 0.01f : 1000.f );
}

ActorHandle PlayerController::GetHoveredEnemyHandle() const
{
	if ( !m_hoveredEnemyHandle.IsValid() || !CanShowPointerFeedback() || IsImGuiCapturingPointer() )
	{
		return ActorHandle::INVALID;
	}

	return GetLivingEnemy( m_hoveredEnemyHandle ) ? m_hoveredEnemyHandle : ActorHandle::INVALID;
}

void PlayerController::RenderWorldFeedback() const
{
	bool const fading = std::isfinite( m_moveMarkerArrivalSeconds ) && m_moveMarkerArrivalSeconds >= 0.0;
	if ( ( !m_hasMoveCommand && !fading ) || !CanShowPointerFeedback() || !g_engine->m_render || !IsFinite( m_mouseTargetPos ) )
	{
		return;
	}

	double const now = m_game->m_clock->GetTotalSeconds();
	if ( !std::isfinite( now ) )
	{
		return;
	}

	float const opacity = fading ? 1.f - GetMarkerProgress( now, m_moveMarkerArrivalSeconds, MOVE_MARKER_ARRIVAL_DURATION ) : 1.f;
	if ( opacity <= 0.f )
	{
		return;
	}

	constexpr int ARC_SEGMENTS = 10;
	constexpr int PULSE_SEGMENTS = 40;
	constexpr int DOT_SEGMENTS = 16;
	Vec3 const center( m_mouseTargetPos.x, m_mouseTargetPos.y, 0.04f );
	std::vector< Vertex > vertices;
	vertices.reserve( 4 * 2 * ARC_SEGMENTS * 6 + PULSE_SEGMENTS * 6 + 2 * DOT_SEGMENTS * 3 );

	float const pulse = 1.f - GetMarkerProgress( now, m_moveMarkerPulseSeconds, MOVE_MARKER_PULSE_DURATION );
	if ( pulse > 0.f )
	{
		float const radius = MOVE_MARKER_RADIUS * ( 1.f + 0.9f * pulse * pulse * pulse );
		AppendMarkerArc( vertices, center, GetMarkerColor( 0.7f * pulse * opacity ), radius, 0.015f, 0.f, 360.f, PULSE_SEGMENTS );
	}

	Rgba8 const halo = GetMarkerColor( 0.16f * opacity );
	Rgba8 const foreground = GetMarkerColor( opacity );
	for ( int quadrant = 0; quadrant < 4; ++quadrant )
	{
		float const start = 90.f * static_cast< float >( quadrant ) + 9.f;
		AppendMarkerArc( vertices, center, halo, MOVE_MARKER_RADIUS, 0.05f, start, 72.f, ARC_SEGMENTS );
		AppendMarkerArc( vertices, center, foreground, MOVE_MARKER_RADIUS, 0.02f, start, 72.f, ARC_SEGMENTS );
	}
	AppendMarkerDot( vertices, center, halo, 0.055f, DOT_SEGMENTS );
	AppendMarkerDot( vertices, center, foreground, 0.036f, DOT_SEGMENTS );

	Renderer& renderer = *g_engine->m_render;
	BlendMode const previousBlend = renderer.m_desiredBlendMode;
	DepthMode const previousDepth = renderer.m_desiredDepthMode;
	RasterizerMode const previousRasterizer = renderer.m_desiredRasterizerMode;

	renderer.BindShader( ShaderType::Default );
	renderer.BindTexture( g_defaultWhiteTexture );
	renderer.SetModelConstants();
	renderer.SetBlendMode( BlendMode::ALPHA );
	renderer.SetDepthMode( DepthMode::READ_ONLY_LESS_EQUAL );
	renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
	renderer.DrawVertexArray( vertices );

	renderer.UnbindTexture( ShaderResourceSlot::DIFFUSE );
	renderer.SetBlendMode( previousBlend );
	renderer.SetDepthMode( previousDepth );
	renderer.SetRasterizerMode( previousRasterizer );
	renderer.SetMaterialConstants();
	renderer.SetModelConstants();
	renderer.BindShader( ShaderType::PBRLitStatic );
}

void PlayerController::UpdateFreeFlyCamera()
{
	if ( ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard )
	{
		return;
	}

	float speed = 2.f;
	Vec2 const cursorDelta = g_engine->m_input->GetCursorClientDelta();
	float const mouseSensitivity = 0.125f;
	float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );

	Vec3 direction;

	Mat44 const orientationMatrix = m_orientation.GetAsMatrix_IFwd_JLeft_KUp();
	Vec3 const forwardVector = orientationMatrix.GetIBasis3D();
	Vec3 const leftVector = orientationMatrix.GetJBasis3D();

	if ( g_engine->m_input->IsKeyDown( 'S' ) )
	{
		direction -= forwardVector;
	}

	if ( g_engine->m_input->IsKeyDown( 'W' ) )
	{
		direction += forwardVector;
	}

	if ( g_engine->m_input->IsKeyDown( 'A' ) )
	{
		direction += leftVector;
	}

	if ( g_engine->m_input->IsKeyDown( 'D' ) )
	{
		direction -= leftVector;
	}

	if ( g_engine->m_input->IsKeyDown( KEYCODE_SHIFT ) )
	{
		speed *= 10.f;
	}

	if ( direction.GetLengthSquared() > 0.f )
	{
		direction = direction.GetNormalized();
	}

	m_velocity = direction * speed;
	m_position += m_velocity * deltaSeconds;

	float const newYaw = m_orientation.m_yawDegrees - cursorDelta.x * mouseSensitivity;
	float const newPitch = GetClamped( m_orientation.m_pitchDegrees + cursorDelta.y * mouseSensitivity, -85.f, 85.f );
	float const newRoll = GetClamped( m_orientation.m_rollDegrees, -45.f, 45.f );

	m_orientation = EulerAngles( newYaw, newPitch, newRoll );

	m_worldCamera->SetPosition( m_position );
	m_worldCamera->SetOrientation( m_orientation );
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::EquipAbility( int slotIndex, GameplayTag const& abilityTag, std::string const& displayName, std::string const& iconPath, std::string& error )
{
	error.clear();

	if ( slotIndex < 0 || slotIndex >= PLAYER_ABILITY_SLOT_COUNT )
	{
		error = "Invalid ability slot.";
		return false;
	}

	if ( !abilityTag.IsValid() )
	{
		error = "Choose a registered ability tag.";
		return false;
	}

	GameplayAbilityDefinition const* definition = GameplayAbilityDefinition::GetDefinitionByTag( abilityTag );

	if ( !definition )
	{
		error = "This ability is not loaded. Save XML and restart the application first.";
		return false;
	}
	if ( IsDeathLifecycleAbility( *definition ) )
	{
		error = "A death lifecycle skill cannot be equipped in a player ability slot.";
		return false;
	}

	char const* targetError = nullptr;
	AbilitySystemComponent* asc = GetAbilityEquipmentTarget( *this, targetError );
	if ( !asc )
	{
		error = targetError;
		return false;
	}

	if ( asc->HasActiveAbility() )
	{
		error = "Wait for the current ability to finish before changing equipment.";
		return false;
	}

	PlayerAbilityBinding binding = MakeAbilityBinding( m_abilityBindings [ slotIndex ].m_keyCode, abilityTag, displayName, iconPath );

	if ( !asc->HasGrantedAbilitySpec( *definition ) )
	{
		GrantedAbilityDefinition grantedAbility;
		grantedAbility.m_abilityDef = definition;

		asc->GrantAbility( grantedAbility );
	}

	GameplayAbilitySpec const* spec = FindSpec( *asc, abilityTag );

	if ( !spec || !spec->m_instance )
	{
		error = "The ability could not be granted to the player.";
		return false;
	}

	binding.m_autoCastEnabled = ShouldEnableAbilityAutoCast( m_abilityBindings [ slotIndex ], *definition );
	binding.m_autoTargetRange = m_abilityBindings [ slotIndex ].m_autoTargetRange;
	m_abilityBindings [ slotIndex ] = std::move( binding );
	m_abilityInput.Clear();
	return true;
}

bool PlayerController::CanLearnAbility( GameplayAbilityDefinition const& definition ) const
{
	return FindAbilityLearningSlot( *this, definition ).m_asc != nullptr;
}

//-----------------------------------------------------------------------------------------------
bool PlayerController::LearnAbility( GameplayAbilityDefinition const& definition, std::string const& displayName, std::string const& iconPath, std::string& error )
{
	error.clear();
	AbilityLearningSlot const slot = FindAbilityLearningSlot( *this, definition );
	if ( !slot.m_asc )
	{
		error = slot.m_error;
		return false;
	}

	PlayerAbilityBinding& destination = m_abilityBindings [ slot.m_index ];
	PlayerAbilityBinding binding = MakeAbilityBinding( destination.m_keyCode, definition.m_tag, displayName, iconPath );
	auto const count = slot.m_asc->m_grantedAbilitySpecs.size();
	GrantedAbilityDefinition grant;
	grant.m_abilityDef = &definition;
	slot.m_asc->GrantAbility( grant );
	if ( slot.m_asc->m_grantedAbilitySpecs.size() != count + 1 )
	{
		error = "The ability could not be granted to the player.";
		return false;
	}

	binding.m_autoCastEnabled = ShouldEnableAbilityAutoCast( destination, definition );
	binding.m_autoTargetRange = destination.m_autoTargetRange;
	destination = std::move( binding );
	return true;
}
