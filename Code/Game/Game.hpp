#pragma once

#include "Engine/Math/Vec3.hpp"
#include "Engine/Renderer/ConstantBuffer.hpp"
#include "Engine/Renderer/IndexBuffer.hpp"
#include "Engine/Renderer/VertexBuffer.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/AbilitySystem/GameplayAttribute.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"

#include "Game/GameCommon.hpp"
#include "Game/CharacterDefinition.hpp"

#include "Game/UIWidget.hpp"
#include "Game/UpgradeSelectionPanel.hpp"
#include "Game/RunUpgradeSystem.hpp"
#include "Game/ORCAAgent.hpp"
#include "Game/DamageNumbers.hpp"

#include <memory>
#include <string>
#include <vector>

class  AbilityAssetLibrary;
class  Camera;
class  RenderTexture;
class  SpriteSheetEffect;
class  Clock;
class  Prop;
class  PlayerController;
class  Character;
class  Primitive;
class  Shader;
class  Texture;
class  AIController;
class  SpriteSheet;
class  SpriteAnimDefinition;
class  ParticleEmitter;
class  Projectile;
class  WaveManager;
class  GameplayCue_LightningAOE;
class  GameEditor;
struct Vertex;
struct GameDamageResult;
struct ID3D11Texture2D;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;
struct ID3D11SamplerState;

namespace GameAttributes
{
	inline GameplayAttribute const Health( "Health" );
	inline GameplayAttribute const MaxHealth( "MaxHealth" );
	inline GameplayAttribute const MovementSpeed( "MovementSpeed" );
}

struct GamePostProcessSettings
{
	float m_bloomThreshold = 1.f;
	float m_exposure       = 1.f;
	float m_bloomIntensity = 0.3f;
};

class Game
{
public:
	explicit Game( GameEditor& editor );
	~Game();

	void                              Startup( AbilityAssetLibrary const& abilityAssets );
	void                              StartupPreview();
	void                              UpdatePreview();
	Character*                        SpawnPreviewCharacter( CharacterDefinition const& definition, Vec3 const& position );
	void                              RenderAbilityPreview( Camera const& camera, Vec3 const& focus, RenderTexture const& output ) const;

	void                              BeginFrame();
	void                              EndFrame();

	void                              Update();
	void                              UpdateFromController();
	void                              UpdateCameras();

	void                              Render() const;

	void                              SetLightConstants() const;

	void                              UpdateEquipments();
	Actor* GetActorByHandle( ActorHandle const& actorHandle ) const;

	void                              RenderEquipments() const;
	void                              RenderShadows() const;

	void                              SpawnProjectile( Projectile* projectile );
	Character* SpawnEnemy( CharacterDefinition const& characterDef );
	Character* SpawnEnemy( CharacterDefinition const& characterDef, Vec3 const& spawnPosition );
	bool HasSummonCapacity( ActorHandle const& summonerHandle, int maxActiveSummons ) const;
	Character* SpawnSummonedEnemy( ActorHandle const& summonerHandle, CharacterDefinition const& characterDef, Vec3 const& spawnPosition, int maxActiveSummons );
	void                              SetSessionPaused( bool paused );
	bool                              IsSessionPaused() const;
	void                              SetEditorInputBlocked( bool blocked );
	bool                              IsGameplayInputBlocked() const;
	void                              StepSession();
	GamePostProcessSettings&          GetPostProcessSettings();
	GameState                         GetCurrentState() const { return m_currentState; }
	void                              QueueDamageNumber( Vec3 const& worldPosition, GameDamageResult const& result );
	void                              HandleResolvedDamage( GameDamageResult const& result );
	void                              ClearImpactFeedback();
	std::vector< UpgradeOption >      GetRunUpgradeOptions() const;
	bool                              ApplyRunUpgrade( UpgradeOption const& option, std::string& error );

	void                              RenderSurvivalHUD() const;

private:

	void                              StartupWorld();
	bool                              UpdateWorldSimulation();
	void                              RenderWorld( Camera& camera, Vec3 const& focus, RenderTexture const* output, bool gameFeedback ) const;
	void                              SetLightConstants( Vec3 const& focus ) const;
	void                              UpdateActors();
	void                              UpdateAttractMode();

	void                              RenderAttractMode() const;
	void                              RenderActors() const;
	void                              RenderProps() const;

	void                              HandleCollision();
	void                              UpdateAbilityPositions();

	void                              InitHUD();
	void                              RenderHUD() const;

	ActorHandle                       GenerateActorHandle( size_t actorIndex );
	void                              AddActorToGame( Actor& newActor );
	void                              DestroyProps();
	void                              DestroyActors();
	void                              DestroyDeadActors();
	bool                              IsAlive( Actor* actor ) const;

	void                              EnterState( GameState state );
	void                              ExitState( GameState state );

	void                              UpdateGameState();
	void                              RenderGameState() const;

	void                              UpdateUpgradeSelection();
	void                              GenerateUpgradeOptions();
	void                              CompleteWaveUpgrade();
	void                              RenderUpgradeSelection() const;
	char const*                       GetUpgradeRerollBlockReason() const;
	void                              RefreshUpgradeRerollState();
	void                              TryRerollUpgrades();
	bool                              AreUpgradeControlsReleased() const;

	bool                              TryEnterGameOver();
	void                              RenderGameOver() const;
	void                              UpdatePlaying();
	void                              RenderPlaying() const;

	void                              CreateAIController( Character& character );
	void                              UpdateAIControllers();
	void                              DestroyAIControllers();
	void                              CaptureORCAAgents();
	void                              UpdateORCAAvoidance();

	void                              RenderAIDebug() const;

public:
	PlayerController* m_playerController = nullptr;
	Character* m_playerCharacer = nullptr;

	Clock* m_clock = nullptr;

	VertexBuffer* m_vertexBuffer = nullptr;
	IndexBuffer* m_indexBuffer = nullptr;

	std::vector< Actor* >             m_actors;
	std::vector< Character* >         m_enemies;

	std::vector< Prop* >              m_props;
	std::vector< Primitive* >         m_primitives;
	std::vector< Vertex >             m_verts;
	CameraMode                        m_cameraMode = CameraMode::TopDown;

	std::unique_ptr< ConstantBuffer > m_lightCBO = nullptr;
	Vec3                              m_sunDirection = Vec3( 3.f, 1.0f, -2.0f );

	Vec3                              m_sunColor = Vec3( 1.f, 1.f, 1.f );
	float                             m_sunIntensity = 2.f;

	float                             m_shadowHalfSize = 20.f;
	float                             m_lightViewDistance = 25.f;
	float                             m_shadowNear = 0.1f;
	float                             m_shadowFar = 60.f;

	bool                              m_enableAI = true;
	bool                              m_showAiDebug = false;
	bool                              m_showDebugRender = false;
	int                               m_waveType = 1;
	float                             m_orcaMilliseconds = 0.f;
	float                             m_actorUpdateMilliseconds = 0.f;

	float                             m_indicatorIntensity = 1.0f;
	double                            m_survivalSeconds = 0.0;

private:
	void QueueImpactFeedback( GameDamageResult const& result );
	AbilitySystemComponent* GetImpactFeedbackPlayerASC() const;
	bool UpdateImpactFeedback( double frameSeconds );
	Vec3 GetDamageShakeOffset() const;

	void UpdateSimulationPause();
	void UpdatePausedPlayerInput();

	bool m_isAbilityPreview            = false;
	bool m_sessionPaused               = false;
	bool m_editorInputBlocked          = false;
	bool m_stepSessionRequested        = false;
	bool m_externalInputPauseActive    = false;
	bool m_playerWasEnabledBeforePause = false;

	std::vector< AIController* >      m_aiControllers;

	Camera* m_screenCamera = nullptr;
	std::vector< UIWidget* >          m_widgets;
	GamePostProcessSettings           m_postProcessSettings;

	GameEditor&                       m_editor;

	WaveManager* m_waveManager = nullptr;
	GameplayCue_LightningAOE* m_lightningAOECue = nullptr;

	GameState                         m_currentState = GameState::Playing;
	GameState                         m_nextState = GameState::Playing;

	std::vector< ORCAAgent >          m_orcaAgents;

	UpgradeSelectionPanel             m_upgradeSelectionPanel;
	RunUpgradeSystem                  m_runUpgradeSystem;
	std::vector< UpgradeOption >      m_currentUpgradeOptions;
	int                               m_upgradeRerollsRemaining = 0;
	int                               m_upgradeRewardWave = 0;
	int                               m_upgradePicksRemaining = 0;
	bool                              m_playerWasEnabledBeforeUpgrade = false;
	bool                              m_upgradeInputArmed = false;
	std::string                       m_upgradeSelectionMessage;
	DamageNumbers                     m_damageNumbers;

	bool m_hitStopEnabled = true;
	double m_hitStopCriticalSeconds = 0.035;
	double m_hitStopKillSeconds = 0.045;
	double m_hitStopCooldownSeconds = 0.12;

	bool m_damageShakeEnabled = true;
	double m_damageShakeMinHealthFraction = 0.15;
	double m_damageShakeDurationSeconds = 0.15;
	double m_damageShakeAmplitude = 0.05;
	double m_damageShakeCooldownSeconds = 0.30;

	ActorHandle m_impactFeedbackOwner = ActorHandle::INVALID;
	int m_lastImpactFeedbackFrame = -1;
	double m_lastImpactFeedbackTimeSeconds = 0.0;
	double m_pendingHitStopSeconds = 0.0;
	double m_hitStopSecondsRemaining = 0.0;
	double m_hitStopCooldownRemaining = 0.0;
	bool m_damageShakePending = false;
	double m_damageShakeSecondsRemaining = 0.0;
	double m_damageShakeCooldownRemaining = 0.0;
};
