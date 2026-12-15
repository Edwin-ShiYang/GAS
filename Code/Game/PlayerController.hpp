#pragma once

#include "Game/Controller.hpp"
#include "Game/PlayerAbilityBinding.hpp"
#include "Game/PlayerAbilityInputBuffer.hpp"

#include <array>
#include <cstdint>
#include <string>

class AbilitySystemComponent;
class Camera;
class Character;
class GameplayAbilityDefinition;

class PlayerController : public Controller
{
public:
	class CameraRenderOffset
	{
	public:
		CameraRenderOffset( Camera& camera, Vec3 const& offset );
		~CameraRenderOffset();

		CameraRenderOffset( CameraRenderOffset const& ) = delete;
		CameraRenderOffset& operator=( CameraRenderOffset const& ) = delete;

	private:
		Camera* m_camera = nullptr;
		Vec3 m_originalPosition;
	};

	PlayerController();
	~PlayerController() override;

	void Update();
	void CaptureHitStopInput( double frameSeconds );
	void UpdateAbilityInput();
	void UpdateFromMouse();
	void UpdatePlayerCamera();
	void UpdateFreeFlyCamera();
	void UpdatePointerFeedback();
	ActorHandle GetHoveredEnemyHandle() const;
	void RenderWorldFeedback() const;

	void Possess( Actor* character );
	void SetEnabled( bool enabled ) override;
	Actor* GetPossessedActor() const;

	bool GetMouseGroundPosition( Vec3& outGroundPosition ) const;

	std::array< PlayerAbilityBinding, PLAYER_ABILITY_SLOT_COUNT > const& GetAbilityBindings() const;
	bool SetAbilityKey( int slotIndex, unsigned char keyCode, std::string& error );
	bool SetAbilityAutoCast( int slotIndex, bool enabled, float targetRange, std::string& error );
	static bool IsValidAutoCastRange( float range ) noexcept;
	bool EquipAbility( int slotIndex, GameplayTag const& abilityTag, std::string const& displayName, std::string const& iconPath, std::string& error );
	bool CanLearnAbility( GameplayAbilityDefinition const& definition ) const;
	bool LearnAbility( GameplayAbilityDefinition const& definition, std::string const& displayName, std::string const& iconPath, std::string& error );

private:
	void InitializeAbilityBindings();

	bool CanShowPointerFeedback() const;
	bool GetMouseRay( Vec3& rayStart, Vec3& rayDirection, Vec2* cursorUV = nullptr ) const;
	ActorHandle PickEnemy( Vec3 const& rayStart, Vec3 const& rayDirection, float rayLength ) const;
	Character* GetLivingEnemy( ActorHandle const& handle ) const;

	void UpdateInput( bool allowSimulation );
	void UpdateCameraZoom();
	void CaptureAbilityInput( bool allowActivation );
	double GetInputTimeSeconds();
	void UpdateMovementCommand();

	void UpdateWasdInputRearm( bool inputCaptured );
	void UpdateWasdMovement( Character& character, AbilitySystemComponent& asc );
	void CaptureWasdLightAttack( AbilitySystemComponent& asc, bool mousePressed, bool allowActivation, double now );
	bool GetWasdAimPoint( Vec3& outGroundPosition ) const;
	bool GetWasdAimPoint( Vec3& outGroundPosition, Vec3& rayStart, Vec3& rayDirection ) const;

	void TryBufferedAbility( Character& character, AbilitySystemComponent& asc, double now );
	bool CanStartAutomaticAbility( Character const& character, AbilitySystemComponent const& asc ) const;
	ActorHandle GetNearestAutomaticTarget( Character const& character, float range ) const;
	void TryAutomaticAbility( Character& character, AbilitySystemComponent& asc, double now );
	void ClearMovementCommand();
	void ClearCommands();
	void StopMovement();
	void SetAnimationSpeed( float speed ) const;

public:
	Camera* m_worldCamera = nullptr;

	std::string m_name;

	EulerAngles m_orientation;
	Vec3 m_position;
	Vec3 m_velocity;
	Vec3 m_scale = Vec3( 1.f, 1.f, 1.f );
	Vec3 m_mousePos;

private:
	float m_cameraDistance       = 14.f;
	float m_cameraTargetDistance = 14.f;
	float m_cameraMinDistance    = 5.f;
	float m_cameraMaxDistance    = 22.f;
	float m_cameraZoomStep       = 1.f;
	float m_cameraZoomSpeed      = 12.f;
	float m_cameraPitchDegrees   = 55.f;
	float m_cameraTargetHeight   = 1.f;
	int   m_lastCameraZoomFrame  = -1;

	std::array< PlayerAbilityBinding, PLAYER_ABILITY_SLOT_COUNT > m_abilityBindings {};
	PlayerAbilityInputBuffer m_abilityInput;
	int                     m_nextAutomaticSlot          = 0;
	bool                    m_isUpdatingAutomaticAbility = false;
	double m_hitStopInputOffsetSeconds = 0.0;
	double m_lastInputTimeSeconds = 0.0;
	int m_lastInputFrame = -1;
	CameraMode m_lastCameraMode = CameraMode::TopDown;

	std::uint64_t m_movementCommandRevision = 0;
	Vec3 m_mouseTargetPos = Vec3::ZERO;
	ActorHandle m_attackTargetHandle = ActorHandle::INVALID;
	ActorHandle m_hoveredEnemyHandle = ActorHandle::INVALID;
	double m_moveMarkerPulseSeconds = -1.0;
	double m_moveMarkerArrivalSeconds = -1.0;

	bool const m_useWasdControls;
	bool       m_wasdNeedsRelease  = false;
	bool       m_isLightAttackHeld = false;

	bool m_hasMoveCommand = false;
	bool m_isGroundMoveHeld = false;
};
