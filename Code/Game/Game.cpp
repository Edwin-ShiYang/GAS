#include "Game/Game.hpp"
#include "Engine/Core/StringUtils.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>

#include "Game/AIController.hpp"
#include "Game/AbilityWarning.hpp"
#include "Game/App.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/Cube.hpp"
#include "Game/Equipment.hpp"
#include "Game/GameCommon.hpp"
#include "Game/GameEditor.hpp"
#include "Game/GameDamageRules.hpp"
#include "Game/GameTargeting.hpp"
#include "Game/GameplayAbility_Configured.hpp"
#include "Game/GameplayCue_LightningAOE.hpp"
#include "Game/ORCAAgent.hpp"
#include "Game/ParticleEffectInstance.hpp"
#include "Game/PlayerController.hpp"
#include "Game/Primitive.hpp"
#include "Game/Projectile.hpp"
#include "Game/WaveManager.hpp"

#include "Game/AbilitySlot.hpp"
#include "Game/Hotbar.hpp"
#include "Game/RunUpgradeHUD.hpp"
#include "Game/UIWidget.hpp"
#include "Game/UpgradeOption.hpp"
#include "Game/CombatHUDLayout.hpp"

#include "Engine/AbilitySystem/AbilitySystem.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AttributeSet.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayAbilitySpec.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayCueNotify_Actor.hpp"
#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/Renderer/BitmapFont.hpp"

#include "Engine/Animation/AnimationSequence.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Animation/Animator.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/DevConsole.hpp"
#include "Engine/Core/Core.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Core/Rgba8.hpp"
#include "Engine/Core/Time.hpp"
#include "Engine/Core/Vertex.hpp"
#include "Engine/Core/VertexUtils.hpp"

#include "Engine/GameFramework/Actor.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include "Engine/Input/InputSystem.hpp"

#include "Engine/Math/AABB2.hpp"
#include "Engine/Math/Mat44.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Math/Vec2.hpp"
#include "Engine/Math/Vec3.hpp"
#include "Engine/Math/Vec4.hpp"

#include "Engine/Model/ModelAssets.hpp"

#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/DebugRenderSystem.hpp"
#include "Engine/Renderer/RenderConstants.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include "Engine/ParticleSystem/ParticleSystem.hpp"
#include "Engine/VFX/VFXSystem.hpp"

#include "Engine/Window/Window.hpp"

#include <functional>
#include <utility>
#include <vector>

class GameSimulationClock final : public Clock
{
public:
	explicit GameSimulationClock( Clock& parent )
		: Clock( parent )
	{
	}

	//-----------------------------------------------------------------------------------------------
	void Suspend()
	{
		m_stepSingleFrame = false;
		m_isPaused = true;
	}

	bool CanPlayImpactFeedback() const
	{
		return !m_isPaused && !m_stepSingleFrame && std::isfinite( m_timeScale ) && m_timeScale > 0.0;
	}

	void DiscardCurrentFrame()
	{
		m_totalSeconds -= m_deltaSeconds;
		m_deltaSeconds = 0.0;
	}
};

//-----------------------------------------------------------------------------------------------
Game::Game( GameEditor& editor )
	: m_editor( editor )
{
}

static int ReadUpgradeRerollsPerRun()
{
	int constexpr defaultCount = 2;
	std::string const text = g_gameConfigBlackboard.GetValue( "upgradeRerollsPerRun", "" );
	std::string_view value( text );
	std::size_t const first = value.find_first_not_of( " \t\r\n" );
	if ( first == std::string_view::npos )
	{
		return defaultCount;
	}

	std::size_t const last = value.find_last_not_of( " \t\r\n" );
	value = value.substr( first, last - first + 1 );
	unsigned int count = 0;
	char const* end = value.data() + value.size();
	auto const result = std::from_chars( value.data(), end, count );
	return result.ec == std::errc() && result.ptr == end && count <= 99 ? static_cast< int >( count ) : defaultCount;
}

static std::string ReadImpactFeedbackValue( char const* key )
{
	std::string const text = g_gameConfigBlackboard.GetValue( key, "" );
	std::size_t const first = text.find_first_not_of( " \t\r\n" );
	if ( first == std::string::npos )
	{
		return {};
	}
	std::size_t const last = text.find_last_not_of( " \t\r\n" );
	return text.substr( first, last - first + 1 );
}

static bool ReadImpactFeedbackBool( char const* key, bool defaultValue )
{
	std::string const value = ReadImpactFeedbackValue( key );
	if ( value == "true" || value == "false" )
	{
		return value == "true";
	}
	return defaultValue;
}

static double ReadImpactFeedbackNumber( char const* key, double defaultValue, double maximum )
{
	std::string const text = ReadImpactFeedbackValue( key );
	std::string_view value( text );
	if ( !value.empty() && value.front() == '+' )
	{
		value.remove_prefix( 1 );
		if ( !value.empty() && value.front() == '-' )
		{
			return defaultValue;
		}
	}
	double number = 0.0;
	char const* end = value.data() + value.size();
	auto const result = std::from_chars( value.data(), end, number );
	if ( result.ec != std::errc() || result.ptr != end || !std::isfinite( number ) || number < 0.0 || number > maximum )
	{
		return defaultValue;
	}
	return number;
}

//-----------------------------------------------------------------------------------------------
void Game::Startup( AbilityAssetLibrary const& abilityAssets )
{
	m_upgradeRerollsRemaining = ReadUpgradeRerollsPerRun();
	m_upgradeRewardWave = 0;
	m_upgradePicksRemaining = 0;
	m_currentUpgradeOptions.clear();
	m_upgradeSelectionMessage.clear();
	m_hitStopEnabled = ReadImpactFeedbackBool( "hitStopEnabled", m_hitStopEnabled );
	m_hitStopCriticalSeconds = ReadImpactFeedbackNumber( "hitStopCriticalSeconds", m_hitStopCriticalSeconds, 0.1 );
	m_hitStopKillSeconds = ReadImpactFeedbackNumber( "hitStopKillSeconds", m_hitStopKillSeconds, 0.1 );
	m_hitStopCooldownSeconds = ReadImpactFeedbackNumber( "hitStopCooldownSeconds", m_hitStopCooldownSeconds, 5.0 );
	m_damageShakeEnabled = ReadImpactFeedbackBool( "damageShakeEnabled", m_damageShakeEnabled );
	m_damageShakeMinHealthFraction = ReadImpactFeedbackNumber( "damageShakeMinHealthFraction", m_damageShakeMinHealthFraction, 1.0 );
	m_damageShakeDurationSeconds = ReadImpactFeedbackNumber( "damageShakeDurationSeconds", m_damageShakeDurationSeconds, 1.0 );
	m_damageShakeAmplitude = ReadImpactFeedbackNumber( "damageShakeAmplitude", m_damageShakeAmplitude, 0.5 );
	m_damageShakeCooldownSeconds = ReadImpactFeedbackNumber( "damageShakeCooldownSeconds", m_damageShakeCooldownSeconds, 5.0 );
	StartupWorld();
	m_screenCamera = new Camera();

	InitHUD();

	m_waveManager = new WaveManager( this );

	m_playerCharacer = new Character( this, CharacterDefinition::GetDefinitionById( "Player" ) );
	m_playerCharacer->m_position = Vec3( -10.f, 0.f, 0.f );

	AddActorToGame( *m_playerCharacer );

	m_playerController = new PlayerController();
	m_playerController->Possess( m_playerCharacer );
	std::string upgradeError;
	bool const upgradesLoaded = m_runUpgradeSystem.Initialize( "Data/Definitions/UpgradeDefinitions.xml", abilityAssets, upgradeError );
	GUARANTEE_OR_DIE( upgradesLoaded, upgradeError );

	EnterState( m_currentState );
	m_lastImpactFeedbackTimeSeconds = GetCurrentTimeSeconds();
}

//-----------------------------------------------------------------------------------------------
void Game::StartupWorld()
{
	m_lightCBO = g_engine->m_render->CreateConstantBuffer( sizeof( LightConstants ) );
	m_clock = new GameSimulationClock( Clock::GetSystemClock() );
	GameplayTag const lightningCueTag = GameplayTagManager::Get().RequestTag( "GameplayCue.VFX.LightningAOE" );
	auto const& staticCues = GameplayCueManager::Get().m_staticCues;
	auto const lightningCueEntry = staticCues.find( lightningCueTag );
	m_lightningAOECue = lightningCueEntry != staticCues.end() ? dynamic_cast< GameplayCue_LightningAOE* >( lightningCueEntry->second.get() ) : nullptr;
	GUARANTEE_OR_DIE( m_lightningAOECue != nullptr, "Lightning AOE cue must be registered before Game startup." );
	m_lightningAOECue->Clear();
}

//-----------------------------------------------------------------------------------------------
void Game::StartupPreview()
{
	m_isAbilityPreview = true;
	m_enableAI = false;
	m_hitStopEnabled = false;
	m_damageShakeEnabled = false;
	StartupWorld();
}

//-----------------------------------------------------------------------------------------------
void Game::UpdatePreview()
{
	if ( !m_isAbilityPreview || !m_clock || m_clock->GetDeltaSeconds() <= 0.0 )
	{
		return;
	}
	UpdateWorldSimulation();
}

//-----------------------------------------------------------------------------------------------
Character* Game::SpawnPreviewCharacter( CharacterDefinition const& definition, Vec3 const& position )
{
	if ( !m_isAbilityPreview || !std::isfinite( position.x ) || !std::isfinite( position.y ) || !std::isfinite( position.z ) )
	{
		return nullptr;
	}
	Character* character = new Character( this, definition );
	character->m_position = position;
	AddActorToGame( *character );
	if ( m_playerCharacer )
	{
		m_enemies.push_back( character );
	}
	return character;
}

//-----------------------------------------------------------------------------------------------
Game::~Game()
{
	if ( m_lightningAOECue )
	{
		m_lightningAOECue->Clear();
		m_lightningAOECue = nullptr;
	}

	for ( UIWidget* widget : m_widgets )
	{
		delete widget;
	}

	m_widgets.clear();

	delete m_waveManager;
	m_waveManager = nullptr;

	DestroyActors();
	DestroyProps();
	DestroyAIControllers();

	if ( g_engine && g_engine->m_particleSystem )
	{
		ParticleEffectAttachment::DetachWorld( *g_engine->m_particleSystem );
		g_engine->m_particleSystem->Clear();
	}
	if ( g_engine && g_engine->m_vfxSystem ) g_engine->m_vfxSystem->Shutdown();

	SAFE_RELEASE( m_screenCamera )
	SAFE_RELEASE( m_vertexBuffer )
	SAFE_RELEASE( m_indexBuffer )
	delete static_cast< GameSimulationClock* >( m_clock );
	m_clock = nullptr;
	SAFE_RELEASE( m_playerController )

}

//-----------------------------------------------------------------------------------------------
void Game::QueueDamageNumber( Vec3 const& worldPosition, GameDamageResult const& result )
{
	if ( m_currentState != GameState::Playing || IsGameplayInputBlocked() || !m_clock || m_clock->IsPaused() ||
		!std::isfinite( m_clock->GetDeltaSeconds() ) || m_clock->GetDeltaSeconds() <= 0.0 )
	{
		return;
	}
	if ( !GetActorByHandle( result.m_targetActorHandle ) )
	{
		return;
	}
	m_damageNumbers.Add( worldPosition, result );
}

static AbilitySystemComponent* GetLivingCharacterASC( Character const& character )
{
	if ( character.IsDead() || character.HasStartedDeath() )
	{
		return nullptr;
	}

	AbilitySystemComponent* asc = character.GetAbilitySystemComponent();
	if ( !asc || character.GetComponentByClass< AbilitySystemComponent >() != asc ||
		asc->GetOwner() != &character || !asc->m_attributeSet )
	{
		return nullptr;
	}

	GameplayTag const deadTag = GameplayTagManager::Get().RequestTag( "State.Dead" );
	float const health = asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) && health > 0.f && !asc->HasTag( deadTag ) ? asc : nullptr;
}

//-----------------------------------------------------------------------------------------------
AbilitySystemComponent* Game::GetImpactFeedbackPlayerASC() const
{
	if ( !m_clock || !static_cast< GameSimulationClock const* >( m_clock )->CanPlayImpactFeedback() ||
		m_currentState != GameState::Playing || m_nextState != GameState::Playing ||
		IsGameplayInputBlocked() || m_cameraMode != CameraMode::TopDown ||
		( g_engine->m_devConsole && g_engine->m_devConsole->IsOpen() ) ||
		( m_waveManager && m_waveManager->IsAwaitingUpgrade() ) ||
		!m_playerCharacer || !m_playerController || !m_playerController->m_enable ||
		m_playerController->m_game != this || m_playerController->GetPossessedActor() != m_playerCharacer ||
		m_playerCharacer->m_controller != m_playerController || m_playerCharacer->m_game != this )
	{
		return nullptr;
	}
	return GetLivingCharacterASC( *m_playerCharacer );
}

void Game::QueueImpactFeedback( GameDamageResult const& result )
{
	AbilitySystemComponent* playerASC = GetImpactFeedbackPlayerASC();
	if ( !playerASC )
	{
		ClearImpactFeedback();
		return;
	}
	if ( !result.m_isDirectHit || result.m_isPeriodic ||
		!std::isfinite( result.m_actualDamage ) || result.m_actualDamage <= 0.f ||
		!std::isfinite( result.m_healthBefore ) || result.m_healthBefore <= 0.f ||
		!std::isfinite( result.m_healthAfter ) )
	{
		return;
	}

	Character const* source = dynamic_cast< Character const* >( GetActorByHandle( result.m_instigatorActorHandle ) );
	Character const* target = dynamic_cast< Character const* >( GetActorByHandle( result.m_targetActorHandle ) );
	if ( !source || !target || ( source != m_playerCharacer && target != m_playerCharacer ) ||
		!GameTargeting::AreEnemies( *source, *target ) )
	{
		return;
	}

	if ( source == m_playerCharacer )
	{
		if ( m_hitStopEnabled && m_hitStopCooldownRemaining <= 0.0 )
		{
			double const criticalSeconds = result.m_isCritical ? m_hitStopCriticalSeconds : 0.0;
			double const killSeconds = result.m_healthAfter <= 0.f ? m_hitStopKillSeconds : 0.0;
			double const hitStopSeconds = ( std::max )( criticalSeconds, killSeconds );
			if ( hitStopSeconds > 0.0 )
			{
				m_impactFeedbackOwner = m_playerCharacer->m_handle;
				m_pendingHitStopSeconds = ( std::max )( m_pendingHitStopSeconds, hitStopSeconds );
			}
		}
		return;
	}

	if ( m_damageShakeEnabled && m_damageShakeCooldownRemaining <= 0.0 &&
		m_damageShakeDurationSeconds > 0.0 && m_damageShakeAmplitude > 0.0 && result.m_healthAfter > 0.f )
	{
		double const maxHealth = playerASC->GetNumericAttribute( GameAttributes::MaxHealth );
		if ( std::isfinite( maxHealth ) && maxHealth > 0.0 && result.m_actualDamage / maxHealth >= m_damageShakeMinHealthFraction )
		{
			m_impactFeedbackOwner = m_playerCharacer->m_handle;
			m_damageShakePending = true;
		}
	}
}

void Game::ClearImpactFeedback()
{
	m_impactFeedbackOwner = ActorHandle::INVALID;
	m_pendingHitStopSeconds = 0.0;
	m_hitStopSecondsRemaining = 0.0;
	m_hitStopCooldownRemaining = 0.0;
	m_damageShakePending = false;
	m_damageShakeSecondsRemaining = 0.0;
	m_damageShakeCooldownRemaining = 0.0;
}

bool Game::UpdateImpactFeedback( double frameSeconds )
{
	if ( !m_impactFeedbackOwner.IsValid() )
	{
		return false;
	}
	if ( !GetImpactFeedbackPlayerASC() || m_impactFeedbackOwner != m_playerCharacer->m_handle )
	{
		ClearImpactFeedback();
		return false;
	}

	m_hitStopCooldownRemaining = ( std::max )( 0.0, m_hitStopCooldownRemaining - frameSeconds );
	m_damageShakeCooldownRemaining = ( std::max )( 0.0, m_damageShakeCooldownRemaining - frameSeconds );
	m_damageShakeSecondsRemaining = ( std::max )( 0.0, m_damageShakeSecondsRemaining - frameSeconds );

	if ( m_damageShakePending )
	{
		m_damageShakePending = false;
		m_damageShakeSecondsRemaining = m_damageShakeDurationSeconds;
		m_damageShakeCooldownRemaining = m_damageShakeCooldownSeconds;
	}
	if ( m_pendingHitStopSeconds > 0.0 )
	{
		m_hitStopSecondsRemaining = ( std::max )( m_hitStopSecondsRemaining, m_pendingHitStopSeconds );
		m_pendingHitStopSeconds = 0.0;
		m_hitStopCooldownRemaining = m_hitStopCooldownSeconds;
	}

	bool const hitStopped = m_hitStopSecondsRemaining > 0.0;
	m_hitStopSecondsRemaining = ( std::max )( 0.0, m_hitStopSecondsRemaining - frameSeconds );
	return hitStopped;
}

Vec3 Game::GetDamageShakeOffset() const
{
	if ( m_damageShakeSecondsRemaining <= 0.0 || !GetImpactFeedbackPlayerASC() ||
		m_impactFeedbackOwner != m_playerCharacer->m_handle )
	{
		return Vec3::ZERO;
	}

	double constexpr angularSpeed = 110.0;
	double const phase = ( m_damageShakeDurationSeconds - m_damageShakeSecondsRemaining ) * angularSpeed;
	double const amplitude = m_damageShakeAmplitude * ( m_damageShakeSecondsRemaining / m_damageShakeDurationSeconds );
	return Vec3( static_cast< float >( amplitude * std::cos( phase ) ), static_cast< float >( amplitude * std::sin( phase ) ), 0.f );
}

void Game::HandleResolvedDamage( GameDamageResult const& result )
{
	if ( m_isAbilityPreview )
	{
		return;
	}
	QueueImpactFeedback( result );

	if ( ( result.m_isDirectHit || result.m_isPeriodic ) && std::isfinite( result.m_actualDamage ) &&
		result.m_actualDamage > 0.f && std::isfinite( result.m_healthBefore ) &&
		result.m_healthBefore > 0.f && std::isfinite( result.m_healthAfter ) && result.m_healthAfter <= 0.f )
	{
		m_runUpgradeSystem.ApplyOnKillEffects( *this, result.m_instigatorActorHandle, result.m_targetActorHandle );
		return;
	}

	if ( !m_clock || !result.m_isDirectHit || result.m_isPeriodic || !result.m_canTriggerOnHitEffects ||
		!std::isfinite( result.m_actualDamage ) || result.m_actualDamage <= 0.f ||
		!std::isfinite( result.m_healthAfter ) || result.m_healthAfter <= 0.f ||
		!result.m_instigatorActorHandle.IsValid() || !result.m_targetActorHandle.IsValid() ||
		!m_playerCharacer || !m_playerController )
	{
		return;
	}

	Actor* source = GetActorByHandle( result.m_instigatorActorHandle );
	if ( source != m_playerCharacer || m_playerController->GetPossessedActor() != source )
	{
		return;
	}

	Character* target = dynamic_cast< Character* >( GetActorByHandle( result.m_targetActorHandle ) );
	if ( !target || target == m_playerCharacer )
	{
		return;
	}

	AbilitySystemComponent* sourceASC = GetLivingCharacterASC( *m_playerCharacer );
	AbilitySystemComponent* targetASC = GetLivingCharacterASC( *target );
	if ( !sourceASC || !targetASC || !GameTargeting::AreEnemies( *m_playerCharacer, *target ) )
	{
		return;
	}

	m_runUpgradeSystem.ApplyOnHitEffects( *sourceASC, *targetASC, m_clock->GetTotalSeconds() );
}

std::vector< UpgradeOption > Game::GetRunUpgradeOptions() const
{
	return m_runUpgradeSystem.GetCatalogOptions();
}

bool Game::ApplyRunUpgrade( UpgradeOption const& option, std::string& error )
{
	error.clear();
	if ( m_currentState != GameState::Playing || m_nextState != GameState::Playing ||
		( m_waveManager && m_waveManager->IsAwaitingUpgrade() ) )
	{
		error = "Cards can only be added during play.";
		return false;
	}
	if ( !m_playerCharacer || !m_playerController ||
		std::find( m_actors.begin(), m_actors.end(), m_playerCharacer ) == m_actors.end() ||
		GetActorByHandle( m_playerCharacer->m_handle ) != m_playerCharacer ||
		m_playerController->GetPossessedActor() != m_playerCharacer )
	{
		error = "The current player is unavailable.";
		return false;
	}
	return m_runUpgradeSystem.ApplyUpgrade( option, *m_playerController, error );
}

void Game::BeginFrame()
{
}

void Game::EndFrame()
{
}

//-----------------------------------------------------------------------------------------------
void Game::Update()
{
	UpdateSimulationPause();
	bool const canStep = m_stepSessionRequested && m_clock && m_clock->GetDeltaSeconds() > 0.0;
	if ( !m_editorInputBlocked && ( !m_sessionPaused || canStep ) )
	{
		UpdateGameState();
	}
	if ( canStep ) m_stepSessionRequested = false;
	UpdateSimulationPause();
	UpdateCameras();
	if ( m_playerController )
	{
		m_playerController->UpdatePointerFeedback();
	}
}

void Game::UpdateFromController()
{
}

void Game::UpdateCameras()
{
	AABB2 bounds = g_engine->m_window->GetClientBounds();
	if ( m_playerController )
	{
		m_playerController->m_worldCamera->SetPerspectiveView( g_engine->m_config.m_windowConfig.m_clientAspect, 60.f, 0.1f, 100.0f );
	}
	m_screenCamera->SetOrthographicView( bounds.m_mins, bounds.m_maxs );
}

void Game::Render() const
{
	g_engine->m_render->ClearScreen( Rgba8( 0, 0, 0 ) );
	RenderGameState();
}

void Game::UpdateEquipments()
{
	for ( Actor* actor : m_actors )
	{
		Character* character = dynamic_cast< Character* >( actor );
		if ( !character )
		{
			continue;
		}

		for ( Equipment* equipment : character->m_equipments )
		{
			if ( equipment )
			{
				equipment->Update();
			}
		}
	}
}

//-----------------------------------------------------------------------------------------------
void Game::RenderEquipments() const
{
	for ( Actor* actor : m_actors )
	{
		Character* character = dynamic_cast< Character* >( actor );
		if ( !character || ( m_isAbilityPreview && character->m_isDead ) )
		{
			continue;
		}

		for ( Equipment* equipment : character->m_equipments )
		{
			if ( equipment )
			{
				equipment->Render();
			}
		}
	}
}

//-----------------------------------------------------------------------------------------------
void Game::RenderShadows() const
{
	for ( Actor* actor : m_actors )
	{
		Character* character = dynamic_cast< Character* >( actor );
		if ( !character || ( m_isAbilityPreview && character->m_isDead ) )
		{
			continue;
		}

		character->RenderShadow();

		for ( Equipment* equipment : character->m_equipments )
		{
			if ( equipment )
			{
				equipment->RenderShadow();
			}
		}
	}
}

void Game::RenderProps() const
{
	for ( int primitiveIndex = 0; primitiveIndex < static_cast< int >( m_primitives.size() ); ++primitiveIndex )
	{
		if ( !m_primitives [ primitiveIndex ] )
		{
			continue;
		}

		m_primitives [ primitiveIndex ]->Render();
	}
}

static bool CanResolveEnemyCollision( Character const* character )
{
	if ( !character || character->IsDead() || character->HasStartedDeath() )
	{
		return false;
	}

	AbilitySystemComponent const* asc = character->GetAbilitySystemComponent();
	if ( !asc )
	{
		return false;
	}

	float const health = asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) && health > 0.f;
}

void Game::HandleCollision()
{
	for ( int enemyIndex = 0; enemyIndex < static_cast< int >( m_enemies.size() ); ++enemyIndex )
	{
		Character* enemy = dynamic_cast< Character* >( m_enemies [ enemyIndex ] );
		if ( !CanResolveEnemyCollision( enemy ) )
		{
			continue;
		}

		for ( int otherEnemyIndex = enemyIndex + 1; otherEnemyIndex < static_cast< int >( m_enemies.size() ); ++otherEnemyIndex )
		{
			Character* otherEnemy = dynamic_cast< Character* >( m_enemies [ otherEnemyIndex ] );
			if ( !CanResolveEnemyCollision( otherEnemy ) )
			{
				continue;
			}

			Vec2 enemyPosition( enemy->m_position.x, enemy->m_position.y );
			Vec2 otherEnemyPosition( otherEnemy->m_position.x, otherEnemy->m_position.y );

			PushDiscsOutOfEachOther2D( enemyPosition, enemy->m_definition.m_physicsRadius, otherEnemyPosition, otherEnemy->m_definition.m_physicsRadius );

			enemy->m_position.x = enemyPosition.x;
			enemy->m_position.y = enemyPosition.y;

			otherEnemy->m_position.x = otherEnemyPosition.x;
			otherEnemy->m_position.y = otherEnemyPosition.y;
		}
	}
}

void Game::UpdateAbilityPositions()
{
	std::vector< std::function< void() > > updates;
	for ( Actor const* actor : m_actors )
	{
		AbilitySystemComponent const* asc = actor ? actor->GetComponentByClass< AbilitySystemComponent >() : nullptr;
		if ( !asc )
		{
			continue;
		}
		for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
		{
			if ( !spec.m_instance || !spec.m_instance->m_isActive )
			{
				continue;
			}
			auto const* ability = dynamic_cast< GameplayAbility_Configured const* >( spec.m_instance );
			if ( !ability )
			{
				continue;
			}
			auto update = ability->MakeAfterMovementUpdate();
			if ( update )
			{
				updates.push_back( std::move( update ) );
			}
		}
	}
	for ( auto const& update : updates )
	{
		update();
	}
}

void Game::DestroyProps()
{
	for ( int primitiveIndex = 0; primitiveIndex < static_cast< int >( m_primitives.size() ); ++primitiveIndex )
	{
		if ( !m_primitives [ primitiveIndex ] )
		{
			continue;
		}

		delete m_primitives [ primitiveIndex ];
		m_primitives [ primitiveIndex ] = nullptr;
	}
}

void Game::SetLightConstants() const
{
	Actor const* possessed = m_playerController ? m_playerController->GetPossessedActor() : nullptr;
	SetLightConstants( possessed ? possessed->m_position : Vec3::ZERO );
}

//-----------------------------------------------------------------------------------------------
void Game::SetLightConstants( Vec3 const& shadowFocus ) const
{
	LightConstants lightingConstants = {};
	lightingConstants.c_sunColor [ 0 ] = m_sunColor.x;
	lightingConstants.c_sunColor [ 1 ] = m_sunColor.y;
	lightingConstants.c_sunColor [ 2 ] = m_sunColor.z;
	lightingConstants.c_sunColor [ 3 ] = m_sunIntensity;
	lightingConstants.c_iblSettings = Vec4( 0.25f, 0.15f, 0.5f, 0.6f );

	Vec3 lightForward = m_sunDirection.GetNormalized();
	lightingConstants.c_sunNormal = lightForward;

	Vec3  lightPosition = shadowFocus - lightForward * m_lightViewDistance;
	Mat44 lightCameraMatrix = Mat44::MakeLookAtTransform( lightPosition, shadowFocus );
	Mat44 lightViewMatrix = lightCameraMatrix.GetOrthonormalInverse();
	Mat44 lightProjectionMatrix = Mat44::MakeOrthoProjection( -m_shadowHalfSize, m_shadowHalfSize, -m_shadowHalfSize, m_shadowHalfSize, m_shadowNear, m_shadowFar );

	lightingConstants.c_lightViewMatrix = lightViewMatrix;
	lightingConstants.c_lightCameraToRenderMatrix = Mat44::MakeCameraToRenderTransform();
	lightingConstants.c_lightProjectionMatrix = lightProjectionMatrix;

	g_engine->m_render->CopyCPUToGPU( &lightingConstants, sizeof( LightConstants ), m_lightCBO.get() );
	g_engine->m_render->BindConstantBuffer( static_cast< unsigned int >( ConstantBufferSlot::Light ), m_lightCBO.get() );
}

void Game::UpdateAttractMode()
{
	if ( g_engine->m_input->WasKeyJustPressed( KEYCODE_ESC ) )
	{
		g_app->SetIsQuitting();
	}
}

void Game::RenderAttractMode() const
{
	g_engine->m_render->BeginCamera( *m_screenCamera );

	std::vector< Vertex > textVerts;
	AABB2                 bounds = g_engine->m_window->GetClientBounds();

	g_engine->m_render->DrawVertexArray( textVerts );
	g_engine->m_render->BindTexture( nullptr );

	g_engine->m_render->EndCamera( *m_screenCamera );
}

void Game::DestroyActors()
{
	m_damageNumbers.Clear();
	for ( Actor*& actor : m_actors )
	{
		if ( !actor )
		{
			continue;
		}

		GameplayCueManager::Get().RemoveAllGameplayCuesForActor( actor );

		delete actor;
		actor = nullptr;
	}

	m_actors.clear();
	m_enemies.clear();
	m_props.clear();
}

void Game::DestroyDeadActors()
{
	for ( Actor*& actor : m_actors )
	{
		if ( !actor || !actor->m_isDead || actor == m_playerCharacer )
		{
			continue;
		}

		GameplayCueManager::Get().RemoveAllGameplayCuesForActor( actor );

		Character* enemy = dynamic_cast< Character* >( actor );

		if ( enemy )
		{
			for ( auto controllerIter = m_aiControllers.begin(); controllerIter != m_aiControllers.end(); ++controllerIter )
			{
				if ( *controllerIter == enemy->m_controller )
				{
					delete* controllerIter;
					m_aiControllers.erase( controllerIter );
					enemy->m_controller = nullptr;
					break;
				}
			}

			for ( auto enemyIter = m_enemies.begin(); enemyIter != m_enemies.end(); ++enemyIter )
			{
				if ( *enemyIter == enemy )
				{
					m_enemies.erase( enemyIter );
					break;
				}
			}
		}

		delete actor;
		actor = nullptr;
	}
}

ActorHandle Game::GenerateActorHandle( size_t actorIndex )
{
	GUARANTEE_OR_DIE( actorIndex < ActorHandle::MAX_ACTOR_INDEX, "Index exceeded MAX_ACTOR_INDEX!" );

	unsigned int uid = ActorHandle::s_nextActorUID;

	if ( ActorHandle::s_nextActorUID >= ActorHandle::MAX_ACTOR_UID )
	{
		ActorHandle::s_nextActorUID = 0;
	}
	else
	{
		ActorHandle::s_nextActorUID++;
	}

	return ActorHandle( uid, actorIndex );
}

void Game::SpawnProjectile( Projectile* projectile )
{
	if ( !projectile )
	{
		return;
	}

	AddActorToGame( *projectile );
}

Character* Game::SpawnEnemy( CharacterDefinition const& characterDef )
{
	if ( !m_playerCharacer )
	{
		return SpawnEnemy( characterDef, Vec3::ZERO );
	}

	float const randomAngle = g_rng.RollRandomFloatInRange( 0.f, 360.f );
	float const randomRadius = g_rng.RollRandomFloatInRange( 6.f, 8.f );
	Vec2 const  spawnOffset = Vec2::MakeFromPolarDegrees( randomAngle, randomRadius );
	Vec3 const  spawnPosition = m_playerCharacer->m_position + Vec3( spawnOffset.x, spawnOffset.y, 0.f );
	return SpawnEnemy( characterDef, spawnPosition );
}

Character* Game::SpawnEnemy( CharacterDefinition const& characterDef, Vec3 const& spawnPosition )
{
	Character* newEnemy = new Character( this, characterDef );
	newEnemy->m_position = spawnPosition;
	if ( m_playerCharacer )
	{
		Vec3 const directionToPlayer = m_playerCharacer->m_position - newEnemy->m_position;
		newEnemy->m_orientation.m_yawDegrees = directionToPlayer.GetOrientationAboutZDegrees();
	}

	AddActorToGame( *newEnemy );
	m_enemies.push_back( newEnemy );
	CreateAIController( *newEnemy );

	return newEnemy;
}

bool Game::HasSummonCapacity( ActorHandle const& summonerHandle, int maxActiveSummons ) const
{
	GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
	Character const* summoner = dynamic_cast< Character const* >( GetActorByHandle( summonerHandle ) );
	if ( !enemyTag.IsValid() || maxActiveSummons < 0 || !summoner || summoner->m_game != this || !GetLivingCharacterASC( *summoner ) )
	{
		return false;
	}

	if ( maxActiveSummons > 0 )
	{
		int activeSummons = 0;
		for ( Character const* enemy : m_enemies )
		{
			if ( !enemy || enemy->m_summonerHandle != summonerHandle || enemy->m_definition.m_factionTag != enemyTag ||
				GetActorByHandle( enemy->m_handle ) != enemy || !GetLivingCharacterASC( *enemy ) )
			{
				continue;
			}
			++activeSummons;
			if ( activeSummons >= maxActiveSummons )
			{
				return false;
			}
		}
	}
	return true;
}

Character* Game::SpawnSummonedEnemy( ActorHandle const& summonerHandle, CharacterDefinition const& characterDef, Vec3 const& spawnPosition, int maxActiveSummons )
{
	GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
	if ( characterDef.m_factionTag != enemyTag ||
		!std::isfinite( spawnPosition.x ) || !std::isfinite( spawnPosition.y ) || !std::isfinite( spawnPosition.z ) ||
		!HasSummonCapacity( summonerHandle, maxActiveSummons ) )
	{
		return nullptr;
	}

	Character* child = SpawnEnemy( characterDef, spawnPosition );
	if ( child )
	{
		child->m_summonerHandle = summonerHandle;
	}
	return child;
}

void Game::AddActorToGame( Actor& newActor )
{
	int actorCount = static_cast< int >( m_actors.size() );
	for ( int actorIndex = 0; actorIndex < actorCount; ++actorIndex )
	{
		if ( !m_actors [ actorIndex ] )
		{
			m_actors [ actorIndex ] = &newActor;
			newActor.m_handle = GenerateActorHandle( actorIndex );
			return;
		}
	}
	newActor.m_handle = GenerateActorHandle( actorCount );
	m_actors.push_back( &newActor );
}

Actor* Game::GetActorByHandle( ActorHandle const& actorHandle ) const
{
	if ( !actorHandle.IsValid() )
	{
		return nullptr;
	}

	size_t const actorIndex = actorHandle.GetIndex();

	if ( actorIndex >= m_actors.size() )
	{
		return nullptr;
	}

	Actor* actor = m_actors [ actorIndex ];

	if ( !actor || actor->m_handle != actorHandle )
	{
		return nullptr;
	}

	return actor;
}

//-----------------------------------------------------------------------------------------------
void Game::CreateAIController( Character& character )
{
	if ( m_isAbilityPreview )
	{
		return;
	}
	if ( character.m_definition.m_aiEnabled )
	{
		AIController* aiController = new AIController( this, character.m_handle );
		character.m_controller = aiController;
		m_aiControllers.push_back( aiController );
	}
}

void Game::UpdateAIControllers()
{
	size_t const controllerCount = m_aiControllers.size();
	for ( size_t index = 0; index < controllerCount; ++index )
	{
		AIController* controller = m_aiControllers [ index ];
		if ( !controller )
		{
			continue;
		}

		controller->Update();
	}

	for ( size_t index = 0; index < m_aiControllers.size(); ++index )
	{
		AIController* controller = m_aiControllers [ index ];
		if ( !controller || index >= m_orcaAgents.size() )
		{
			continue;
		}

		ORCAAgent& agent = m_orcaAgents [ index ];
		if ( agent.m_radius <= 0.f )
		{
			continue;
		}

		agent.m_preferredVelocity = controller->GetPreferredVelocity();
	}
}

void Game::DestroyAIControllers()
{
	for ( AIController*& aiController : m_aiControllers )
	{
		if ( !aiController ) continue;
		delete aiController;
	}
	m_aiControllers.clear();
}

void Game::RenderAIDebug() const
{
	for ( AIController const* aiController : m_aiControllers )
	{
		if ( !aiController ) continue;
		aiController->RenderDebug();
	}
}

void Game::UpdateGameState()
{
	if ( m_currentState != m_nextState )
	{
		ExitState( m_currentState );
		m_currentState = m_nextState;
		EnterState( m_nextState );
	}

	switch ( m_currentState )
	{
		case GameState::Attract:
			break;

		case GameState::WavePreparation:
			break;
		case GameState::WaveInProgress:
			break;

		case GameState::Playing:
		{
			UpdatePlaying();
			break;
		}

		case GameState::UpgradeSelection:
		{
			UpdateUpgradeSelection();
			break;
		}
		case GameState::GameOver:
			break;
		default:
			break;
	}
}

void Game::RenderGameState() const
{
	switch ( m_currentState )
	{
		case GameState::Attract:
			break;


		case GameState::WavePreparation:
			break;

		case GameState::WaveInProgress:
			break;

		case GameState::Playing:
		{
			RenderPlaying();
			break;
		}

		case GameState::UpgradeSelection:
		{
			RenderUpgradeSelection();
			break;
		}

		case GameState::GameOver:
		{
			RenderGameOver();
			break;
		}

		default:
			break;
	}
}

bool Game::AreUpgradeControlsReleased() const
{
	if ( g_engine->m_input->IsKeyDown( KEYCODE_LEFT_MOUSE ) || g_engine->m_input->IsKeyDown( KEYCODE_RIGHT_MOUSE ) )
	{
		return false;
	}
	if ( m_playerController )
	{
		for ( PlayerAbilityBinding const& binding : m_playerController->GetAbilityBindings() )
		{
			if ( binding.m_keyCode != 0 && g_engine->m_input->IsKeyDown( binding.m_keyCode ) )
			{
				return false;
			}
		}
	}
	return true;
}

void Game::GenerateUpgradeOptions()
{
	m_upgradeInputArmed = false;
	m_upgradeSelectionMessage.clear();
	m_currentUpgradeOptions.clear();
	if ( !m_waveManager || !m_waveManager->IsAwaitingUpgrade() || m_upgradePicksRemaining <= 0 )
	{
		m_upgradeSelectionMessage = "No wave upgrade is pending.";
	}
	else if ( !m_playerCharacer || !m_playerController || m_playerController->GetPossessedActor() != m_playerCharacer )
	{
		m_upgradeSelectionMessage = "The player controller is unavailable.";
	}
	else
	{
		bool const guaranteeNewAbility = m_waveManager->GetCurrentWave() == 1;
		m_currentUpgradeOptions = m_runUpgradeSystem.CreateOptions( *m_playerController, guaranteeNewAbility, m_upgradeSelectionMessage );
	}

	std::string title = "CHOOSE AN UPGRADE";
	if ( m_waveManager && m_waveManager->IsEliteWave() && m_upgradePicksRemaining > 0 )
	{
		int const totalPicks = m_waveManager->GetUpgradeChoiceCount();
		title = Stringf( "ELITE REWARD - PICK %d OF %d", totalPicks - m_upgradePicksRemaining + 1, totalPicks );
	}
	m_upgradeSelectionPanel.SetTitle( title );
	m_upgradeSelectionPanel.SetOptions( m_currentUpgradeOptions );

	if ( m_currentUpgradeOptions.empty() && m_upgradeSelectionMessage.empty() )
	{
		CompleteWaveUpgrade();
		return;
	}
	RefreshUpgradeRerollState();
}

void Game::CompleteWaveUpgrade()
{
	bool const upgradeCompleted = m_waveManager->CompleteUpgrade();
	GUARANTEE_OR_DIE( upgradeCompleted, "Completed a run upgrade without a pending wave reward." );
	m_upgradePicksRemaining = 0;
	m_currentUpgradeOptions.clear();
	m_upgradeSelectionPanel.ClearSelection();
	m_nextState = GameState::Playing;
}

char const* Game::GetUpgradeRerollBlockReason() const
{
	if ( m_currentState != GameState::UpgradeSelection || m_nextState != GameState::UpgradeSelection ||
		!m_waveManager || !m_waveManager->IsAwaitingUpgrade() || m_upgradePicksRemaining <= 0 )
	{
		return "No wave upgrade is pending.";
	}
	if ( m_upgradeRerollsRemaining <= 0 )
	{
		return "No rerolls left this run.";
	}
	if ( !m_playerCharacer || !m_playerController || m_playerController->GetPossessedActor() != m_playerCharacer )
	{
		return "The player controller is unavailable.";
	}
	return nullptr;
}

void Game::RefreshUpgradeRerollState()
{
	char const* blockReason = GetUpgradeRerollBlockReason();
	if ( blockReason )
	{
		m_upgradeSelectionPanel.SetRerollState( m_upgradeRerollsRemaining, false, blockReason );
		return;
	}

	std::string reason;
	bool const guaranteeNewAbility = m_waveManager->GetCurrentWave() == 1;
	bool const enabled = m_runUpgradeSystem.CanRerollOptions( *m_playerController, m_currentUpgradeOptions, guaranteeNewAbility, reason );
	m_upgradeSelectionPanel.SetRerollState( m_upgradeRerollsRemaining, enabled, reason );
}

void Game::TryRerollUpgrades()
{
	m_upgradeSelectionPanel.ClearSelection();
	m_upgradeInputArmed = false;
	char const* blockReason = GetUpgradeRerollBlockReason();
	if ( blockReason )
	{
		m_upgradeSelectionMessage = blockReason;
	}
	else
	{
		bool const guaranteeNewAbility = m_waveManager->GetCurrentWave() == 1;
		std::vector< UpgradeOption > options = m_runUpgradeSystem.CreateRerollOptions(
			*m_playerController, m_currentUpgradeOptions, guaranteeNewAbility, m_upgradeSelectionMessage );
		if ( options.size() == 3 )
		{
			m_upgradeSelectionPanel.SetOptions( options );
			m_currentUpgradeOptions = std::move( options );
			--m_upgradeRerollsRemaining;
		}
	}
	RefreshUpgradeRerollState();
}

void Game::UpdateUpgradeSelection()
{
	if ( m_clock )
	{
		static_cast< GameSimulationClock* >( m_clock )->Suspend();
	}
	AbilitySystemComponent const* playerASC = m_playerCharacer ? m_playerCharacer->GetAbilitySystemComponent() : nullptr;
	AttributeSet const* playerAttributes = playerASC ? playerASC->m_attributeSet : nullptr;
	bool const hasHealth = playerAttributes && playerAttributes->m_attributes.find( GameAttributes::Health ) != playerAttributes->m_attributes.end();
	if ( TryEnterGameOver() || ( hasHealth && playerASC->GetNumericAttribute( GameAttributes::Health ) <= 0.f ) )
	{
		m_nextState = GameState::GameOver;
		m_upgradeSelectionPanel.ClearSelection();
		m_upgradeInputArmed = false;
		return;
	}
	g_engine->m_input->SetCursorMode( CursorMode::POINTER );
	m_upgradeSelectionPanel.SetBounds( g_engine->m_window->GetClientBounds() );
	if ( g_engine->m_devConsole && g_engine->m_devConsole->IsOpen() )
	{
		m_upgradeSelectionPanel.ClearSelection();
		m_upgradeInputArmed = false;
		return;
	}
	if ( !m_upgradeInputArmed )
	{
		m_upgradeInputArmed = AreUpgradeControlsReleased();
		return;
	}
	if ( m_currentUpgradeOptions.empty() && m_nextState == GameState::UpgradeSelection && m_waveManager && m_waveManager->IsAwaitingUpgrade() )
	{
		GenerateUpgradeOptions();
		return;
	}
	Vec2 cursorPosition = g_engine->m_input->GetCursorClientPosition();
	cursorPosition.y = static_cast< float >( g_engine->m_window->GetClientDimensions().y ) - cursorPosition.y;
	m_upgradeSelectionPanel.Update( cursorPosition );
	bool const rerollRequested = m_upgradeSelectionPanel.WasRerollRequested();
	UpgradeOption const* selected = m_upgradeSelectionPanel.GetSelectedOption();
	if ( ( !rerollRequested && !selected ) || !AreUpgradeControlsReleased() )
	{
		return;
	}
	if ( rerollRequested )
	{
		TryRerollUpgrades();
		return;
	}
	if ( !m_waveManager || !m_waveManager->IsAwaitingUpgrade() || m_upgradePicksRemaining <= 0 )
	{
		m_upgradeSelectionMessage = "No wave upgrade is pending.";
		m_upgradeSelectionPanel.ClearSelection();
		return;
	}
	if ( !m_playerController || m_playerController->GetPossessedActor() != m_playerCharacer )
	{
		m_upgradeSelectionMessage = "The player controller is unavailable.";
		m_upgradeSelectionPanel.ClearSelection();
		return;
	}
	if ( !m_runUpgradeSystem.ApplyUpgrade( *selected, *m_playerController, m_upgradeSelectionMessage ) )
	{
		m_upgradeSelectionPanel.ClearSelection();
		RefreshUpgradeRerollState();
		return;
	}
	--m_upgradePicksRemaining;
	if ( m_upgradePicksRemaining == 0 )
	{
		CompleteWaveUpgrade();
		return;
	}
	GenerateUpgradeOptions();
}

void Game::RenderUpgradeSelection() const
{
	RenderPlaying();
	if ( m_nextState != GameState::UpgradeSelection )
	{
		return;
	}
	g_engine->m_render->BeginCamera( *m_screenCamera );
	g_engine->m_render->BindShader( ShaderType::Default );
	g_engine->m_render->SetModelConstants();
	g_engine->m_render->SetMaterialConstants();
	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->SetDepthMode( DepthMode::DISABLED );
	g_engine->m_render->SetSamplerMode( SamplerMode::POINT_CLAMP, ShaderResourceSlot::DIFFUSE );
	m_upgradeSelectionPanel.Render();
	if ( !m_upgradeSelectionMessage.empty() )
	{
		auto const fontEntry = g_engine->m_render->m_loadedFontsByName.find( "DefaultFont" );
		if ( fontEntry != g_engine->m_render->m_loadedFontsByName.end() && fontEntry->second )
		{
			AABB2 const bounds = g_engine->m_window->GetClientBounds();
			Vec2 const size = bounds.GetDimensions();
			AABB2 const messageBounds( bounds.m_mins.x + size.x * 0.1f, bounds.m_mins.y + size.y * 0.025f,
				bounds.m_maxs.x - size.x * 0.1f, bounds.m_mins.y + size.y * 0.065f );
			std::vector< Vertex > vertices;
			fontEntry->second->AddVertsForTextInBox2D( vertices, m_upgradeSelectionMessage, messageBounds,
				size.y * 0.025f, Rgba8( 235, 190, 125 ), 0.8f, Vec2( 0.5f, 0.5f ), TextDrawMode::SHRINK_TO_FIT );
			g_engine->m_render->BindTexture( &fontEntry->second->GetTexture() );
			g_engine->m_render->DrawVertexArray( vertices );
		}
	}
	g_engine->m_render->BindTexture( nullptr );
	g_engine->m_render->EndCamera( *m_screenCamera );
	g_engine->m_render->SetBlendMode( BlendMode::OPAQUE );
	g_engine->m_render->SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
}

//-----------------------------------------------------------------------------------------------
bool Game::UpdateWorldSimulation()
{
	double const actorStart = GetCurrentTimeSeconds();
	UpdateActors();
	m_actorUpdateMilliseconds = static_cast< float >( ( GetCurrentTimeSeconds() - actorStart ) * 1000.0 );

	if ( !m_isAbilityPreview && TryEnterGameOver() )
	{
		return false;
	}

	UpdateEquipments();
	if ( m_playerController )
	{
		m_playerController->Update();
	}

	g_engine->m_abilitySystem->Update();
	g_engine->m_vfxSystem->Update();
	g_engine->m_particleSystem->Update( static_cast< float >( m_clock->GetDeltaSeconds() ) );
	ParticleEffectAttachment::RetireFinished( *g_engine->m_particleSystem );

	DestroyDeadActors();
	HandleCollision();
	UpdateAbilityPositions();
	if ( m_lightningAOECue )
	{
		m_lightningAOECue->Update( static_cast< float >( m_clock->GetDeltaSeconds() ) );
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
void Game::UpdatePlaying()
{
	if ( TryEnterGameOver() )
	{
		return;
	}

	UpdateFromController();

	if ( IsGameplayInputBlocked() || m_cameraMode == CameraMode::TopDown )
	{
		g_engine->m_input->SetCursorMode( CursorMode::POINTER );
	}
	else
	{
		g_engine->m_input->SetCursorMode( CursorMode::FPS );
	}

	int const systemFrame = Clock::GetSystemClock().GetFrameCount();
	if ( m_lastImpactFeedbackFrame != systemFrame )
	{
		m_lastImpactFeedbackFrame = systemFrame;
		double const now = GetCurrentTimeSeconds();
		double const frameSeconds = ( std::max )( 0.0, now - std::exchange( m_lastImpactFeedbackTimeSeconds, now ) );
		if ( UpdateImpactFeedback( frameSeconds ) )
		{
			static_cast< GameSimulationClock* >( m_clock )->DiscardCurrentFrame();
			m_playerController->CaptureHitStopInput( frameSeconds );
		}
	}

	bool const updateSimulation = !m_editorInputBlocked && ( !m_sessionPaused || m_stepSessionRequested ) && m_clock->GetDeltaSeconds() > 0.0;

	if ( updateSimulation )
	{
		if ( !m_clock->IsPaused() )
		{
			m_damageNumbers.Update( static_cast< float >( m_clock->GetDeltaSeconds() ) );
		}
		m_survivalSeconds += m_clock->GetDeltaSeconds();

		CaptureORCAAgents();
		UpdateAIControllers();

		double const orcaStart = GetCurrentTimeSeconds();
		UpdateORCAAvoidance();
		m_orcaMilliseconds = static_cast< float >( ( GetCurrentTimeSeconds() - orcaStart ) * 1000.0 );

		if ( !UpdateWorldSimulation() )
		{
			return;
		}

		AbilitySystemComponent* playerASC = m_playerCharacer ? m_playerCharacer->GetAbilitySystemComponent() : nullptr;

		if ( m_waveManager && playerASC && playerASC->GetNumericAttribute( GameAttributes::Health ) > 0.f )
		{
			if ( TryEnterGameOver() )
			{
				return;
			}
			m_waveManager->Update();
			if ( m_waveManager->IsAwaitingUpgrade() && !m_playerCharacer->IsDead() )
			{
				m_nextState = GameState::UpgradeSelection;
				ClearImpactFeedback();
				return;
			}
		}
	}
	else
	{
		m_orcaMilliseconds = 0.f;
		m_actorUpdateMilliseconds = 0.f;
	}

}

//-----------------------------------------------------------------------------------------------
static void RenderAbilityWarnings( Game const& game, std::vector< Actor* > const& actors, Character const* playerCandidate, bool preview )
{
	auto const playerEntry = std::find( actors.begin(), actors.end(), playerCandidate );
	Character const* player = playerEntry != actors.end() ? dynamic_cast< Character const* >( *playerEntry ) : nullptr;
	if ( player && ( game.GetActorByHandle( player->m_handle ) != player ||
		player->GetComponentByClass< AbilitySystemComponent >() != player->GetAbilitySystemComponent() ) )
	{
		player = nullptr;
	}

	std::vector< AbilityWarning > warnings;
	std::vector< Vertex > vertices;
	for ( Actor const* actor : actors )
	{
		auto const* source = dynamic_cast< Character const* >( actor );
		if ( !source || source->IsDead() || source->HasStartedDeath() )
		{
			continue;
		}
		AbilitySystemComponent const* asc = source->GetComponentByClass< AbilitySystemComponent >();
		if ( !asc || asc != source->GetAbilitySystemComponent() || asc->GetOwner() != source || !asc->m_attributeSet )
		{
			continue;
		}

		warnings.clear();
		for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
		{
			if ( !spec.m_instance || !spec.m_instance->m_isActive || spec.m_instance->m_ownerASC != asc )
			{
				continue;
			}
			auto const* ability = dynamic_cast< GameplayAbility_Configured const* >( spec.m_instance );
			if ( ability )
			{
				ability->CollectWarnings( warnings );
			}
		}
		if ( warnings.empty() )
		{
			continue;
		}

		bool isHostile = false;
		if ( preview )
		{
			GameplayTagManager& tags       = GameplayTagManager::Get();
			GameplayTag const   playerTag  = tags.RequestTag( "Faction.Player" );
			GameplayTag const   enemyTag   = tags.RequestTag( "Faction.Enemy" );
			GameplayTag const   neutralTag = tags.RequestTag( "Faction.Neutral" );
			isHostile = playerTag.IsValid() && enemyTag.IsValid() && neutralTag.IsValid() &&
				asc->HasTag( enemyTag ) && !asc->HasTag( playerTag ) && !asc->HasTag( neutralTag );
		}
		else
		{
			isHostile = player && GameTargeting::AreEnemies( *source, *player );
		}
		for ( AbilityWarning& warning : warnings )
		{
			warning.m_isHostile = isHostile;
			AbilityWarning::AppendVertices( vertices, warning );
		}
	}
	AbilityWarning::Render( vertices );
}

//-----------------------------------------------------------------------------------------------
void Game::RenderPlaying() const
{
	Camera&      camera    = *m_playerController->m_worldCamera;
	Actor const* possessed = m_playerController->GetPossessedActor();
	Vec3 const   focus     = possessed ? possessed->m_position : Vec3::ZERO;
	PlayerController::CameraRenderOffset const cameraOffset( camera, GetDamageShakeOffset() );
	RenderWorld( camera, focus, nullptr, true );

	if ( m_screenCamera )
	{
		ActorHandle const hoveredEnemyHandle = m_playerController->GetHoveredEnemyHandle();
		for ( Character const* enemy : m_enemies )
		{
			if ( enemy && enemy->m_definition.m_isElite )
			{
				enemy->RenderEliteOverlay( *m_playerController->m_worldCamera, *m_screenCamera );
			}
			else if ( enemy && m_currentState == GameState::Playing )
			{
				enemy->RenderHealthBar( *m_playerController->m_worldCamera, *m_screenCamera, enemy->m_handle == hoveredEnemyHandle );
			}
		}
	}
	RenderHUD();
	if ( ( m_currentState == GameState::Playing || m_currentState == GameState::UpgradeSelection ) &&
		m_playerController && m_playerController->m_worldCamera && m_screenCamera )
	{
		m_damageNumbers.Render( *m_playerController->m_worldCamera, *m_screenCamera );
	}
	RenderSurvivalHUD();
	DebugRenderScreen( *m_screenCamera );
	DebugRenderWorld( *m_playerController->m_worldCamera );
}

//-----------------------------------------------------------------------------------------------
void Game::RenderAbilityPreview( Camera const& camera, Vec3 const& focus, RenderTexture const& output ) const
{
	if ( !m_isAbilityPreview )
	{
		return;
	}
	Camera previewCamera = camera;
	try
	{
		RenderWorld( previewCamera, focus, &output, false );
	}
	catch ( ... )
	{
		g_engine->m_render->BindBackBuffer();
		throw;
	}
}

//-----------------------------------------------------------------------------------------------
void Game::RenderWorld( Camera& camera, Vec3 const& focus, RenderTexture const* output, bool gameFeedback ) const
{
	g_engine->m_render->BeginShadowPass();
	SetLightConstants( focus );
	RenderShadows();
	g_engine->m_render->EndShadowPass();

	g_engine->m_render->BeginHDRPass();
	g_engine->m_render->BeginCamera( camera );

	SetLightConstants( focus );

	Shader* groundShader = g_engine->m_render->CreateOrGetShader(
		"Data/Shaders/InfiniteGround"
	);

	Texture* groundTexture = g_engine->m_render->CreateOrGetTextureFromFile(
		CUBE_TEXTURE
	);

	g_engine->m_render->BindShader( groundShader );

	g_engine->m_render->SetModelConstants( Mat44(), Rgba8::WHITE );
	g_engine->m_render->SetMaterialConstants( 0.0f, 0.5f, 1.0f, 0.0f );

	g_engine->m_render->BindTexture(
		groundTexture,
		ShaderResourceSlot::DIFFUSE
	);
	g_engine->m_render->BindTexture(
		g_defaultNormalTexture,
		ShaderResourceSlot::NORMAL
	);
	g_engine->m_render->BindTexture(
		g_defaultWhiteTexture,
		ShaderResourceSlot::SPEC_GLOSS_EMIT
	);
	g_engine->m_render->BindTexture(
		g_defaultRoughnessTexture,
		ShaderResourceSlot::ROUGHNESS
	);
	g_engine->m_render->BindTexture(
		g_defaultAmbientOcclusionTexture,
		ShaderResourceSlot::AMBIENT_OCCLUSION
	);
	g_engine->m_render->BindTexture(
		g_defaultMetallicTexture,
		ShaderResourceSlot::METALLIC
	);

	g_engine->m_render->SetSamplerMode(
		SamplerMode::BILINEAR_WRAP, ShaderResourceSlot::DIFFUSE
	);
	g_engine->m_render->SetSamplerMode(
		SamplerMode::BILINEAR_WRAP, ShaderResourceSlot::NORMAL
	);
	g_engine->m_render->SetSamplerMode(
		SamplerMode::BILINEAR_WRAP, ShaderResourceSlot::SPEC_GLOSS_EMIT
	);
	g_engine->m_render->SetSamplerMode(
		SamplerMode::BILINEAR_WRAP, ShaderResourceSlot::ROUGHNESS
	);
	g_engine->m_render->SetSamplerMode(
		SamplerMode::BILINEAR_WRAP, ShaderResourceSlot::AMBIENT_OCCLUSION
	);
	g_engine->m_render->SetSamplerMode(
		SamplerMode::BILINEAR_WRAP, ShaderResourceSlot::METALLIC
	);

	g_engine->m_render->SetBlendMode( BlendMode::OPAQUE );
	g_engine->m_render->SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
	g_engine->m_render->SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );

	g_engine->m_render->DrawFullQuad();

	g_engine->m_render->SetRasterizerMode( RasterizerMode::SOLID_CULL_BACK );
	g_engine->m_render->BindShader( ShaderType::PBRLitStatic );

	RenderProps();
	RenderActors();
	RenderEquipments();
	RenderAbilityWarnings( *this, m_actors, m_playerCharacer, m_isAbilityPreview );
	if ( gameFeedback && m_playerController )
	{
		m_playerController->RenderWorldFeedback();
	}

	g_engine->m_vfxSystem->Render( camera );
	g_engine->m_particleSystem->Render( camera );

	g_engine->m_render->BindShader( ShaderType::PBRLitStatic );
	g_engine->m_render->DrawSkyCube( &camera, 500.f );

	for ( Character const* enemy : m_enemies )
	{
		if ( enemy && enemy->m_definition.m_isElite )
		{
			enemy->RenderEliteGlow();
		}
	}
	if ( gameFeedback && m_playerController )
	{
		ActorHandle const hoveredHandle = m_playerController->GetHoveredEnemyHandle();
		Character const* hoveredEnemy = dynamic_cast< Character const* >( GetActorByHandle( hoveredHandle ) );
		if ( hoveredEnemy )
		{
			hoveredEnemy->RenderHoverGlow();
		}
	}

	if ( m_lightningAOECue )
	{
		m_lightningAOECue->Render( camera );
	}

	if ( m_showAiDebug )
	{
		RenderAIDebug();
	}

	if ( gameFeedback )
	{
		m_editor.RenderPreview( m_actors, m_playerCharacer );
	}

	g_engine->m_render->EndCamera( camera );
	g_engine->m_render->EndHDRPass();

	g_engine->m_render->BindShader( ShaderType::PBRLitStatic );

	g_engine->m_render->BeginBrightPass();
	g_engine->m_render->SetBloomConstants( m_postProcessSettings.m_bloomThreshold );
	g_engine->m_render->DrawFullQuad();
	g_engine->m_render->EndBrightPass();

	g_engine->m_render->BeginHorizontalBlurPass();
	g_engine->m_render->DrawFullQuad();
	g_engine->m_render->EndHorizontalBlurPass();

	g_engine->m_render->BeginVerticalBlurPass();
	g_engine->m_render->DrawFullQuad();
	g_engine->m_render->EndVerticalBlurPass();

	if ( output )
	{
		g_engine->m_render->BeginToneMappingPass( *output );
	}
	else
	{
		g_engine->m_render->BeginToneMappingPass();
	}
	g_engine->m_render->SetToneMappingConstants( m_postProcessSettings.m_exposure, m_postProcessSettings.m_bloomIntensity );
	g_engine->m_render->DrawFullQuad();
	g_engine->m_render->EndToneMappingPass();

	g_engine->m_render->BindShader( ShaderType::Default );
	g_engine->m_render->ResetSamplerModes();
	if ( output )
	{
		g_engine->m_render->BindBackBuffer();
	}
}

//-----------------------------------------------------------------------------------------------
void Game::EnterState( GameState state )
{
	switch ( state )
	{
		case GameState::UpgradeSelection:
		{
			m_upgradeInputArmed = false;
			m_upgradeSelectionPanel.ClearSelection();
			if ( m_playerController )
			{
				m_playerWasEnabledBeforeUpgrade = m_playerWasEnabledBeforeUpgrade || m_playerController->m_enable;
				m_playerController->SetEnabled( false );
				m_playerController->Update();
			}
			UpdateSimulationPause();
			g_engine->m_input->SetCursorMode( CursorMode::POINTER );
			m_upgradeSelectionPanel.SetBounds( g_engine->m_window->GetClientBounds() );
			if ( m_waveManager && m_waveManager->IsAwaitingUpgrade() && m_upgradeRewardWave != m_waveManager->GetCurrentWave() )
			{
				m_upgradeRewardWave = m_waveManager->GetCurrentWave();
				m_upgradePicksRemaining = m_waveManager->GetUpgradeChoiceCount();
				int const rerollCapacity = ( std::numeric_limits< int >::max )() - m_upgradeRerollsRemaining;
				m_upgradeRerollsRemaining += ( std::min )( m_waveManager->GetRerollReward(), rerollCapacity );
				m_currentUpgradeOptions.clear();
			}
			if ( m_currentUpgradeOptions.empty() )
			{
				GenerateUpgradeOptions();
			}
			else
			{
				RefreshUpgradeRerollState();
			}
			break;
		}
		case GameState::GameOver:
		{
			m_damageNumbers.Clear();
			if ( m_playerController )
			{
				m_playerController->SetEnabled( false );
			}

			g_engine->m_input->SetCursorMode( CursorMode::POINTER );
			break;
		}

		default:
		{
			break;
		}
	}
}

//-----------------------------------------------------------------------------------------------
void Game::ExitState( GameState state )
{
	if ( state == GameState::UpgradeSelection )
	{
		if ( m_clock )
		{
			static_cast< GameSimulationClock* >( m_clock )->Suspend();
		}
		AbilitySystemComponent* playerASC = m_playerCharacer ? m_playerCharacer->GetAbilitySystemComponent() : nullptr;
		if ( m_playerController && m_nextState == GameState::Playing && m_playerWasEnabledBeforeUpgrade &&
			playerASC && !m_playerCharacer->IsDead() && playerASC->GetNumericAttribute( GameAttributes::Health ) > 0.f )
		{
			m_playerController->SetEnabled( true );
		}
		m_playerWasEnabledBeforeUpgrade = false;
		m_upgradeInputArmed = false;
		m_upgradeSelectionPanel.ClearSelection();
	}
	if ( state == GameState::Playing )
	{
		ClearImpactFeedback();
		if ( m_nextState != GameState::UpgradeSelection && m_lightningAOECue )
		{
			m_lightningAOECue->Clear();
		}
	}
}

void Game::UpdateActors()
{
	size_t actorCount = m_actors.size();
	for ( size_t actorIndex = 0; actorIndex < actorCount; ++actorIndex )
	{
		Actor* actor = m_actors [ actorIndex ];

		if ( !IsAlive( actor ) )
		{
			continue;
		}

		actor->Update();
	}
}

void Game::RenderActors() const
{
	for ( Actor* actor : m_actors )
	{
		if ( IsAlive( actor ) )
		{
			actor->Render();
		}
	}
}

bool Game::IsAlive( Actor* actor ) const
{
	if ( !actor )
	{
		return false;
	}

	return !actor->m_isDead;
}

void Game::InitHUD()
{
	for ( UIWidget* widget : m_widgets )
	{
		delete widget;
	}

	m_widgets.clear();
	m_widgets.push_back( new Hotbar() );

	for ( int slotIndex = 0; slotIndex < PLAYER_ABILITY_SLOT_COUNT; ++slotIndex )
	{
		m_widgets.push_back( new AbilitySlot( slotIndex ) );
	}

	m_widgets.push_back( new RunUpgradeHUD( m_runUpgradeSystem ) );
}

void Game::RenderHUD() const
{
	AbilitySystemComponent const* playerASC = m_playerCharacer ? m_playerCharacer->GetAbilitySystemComponent() : nullptr;

	g_engine->m_render->BeginCamera( *m_screenCamera );
	g_engine->m_render->BindShader( ShaderType::Default );
	g_engine->m_render->SetModelConstants();
	g_engine->m_render->SetMaterialConstants();
	g_engine->m_render->SetDepthMode( DepthMode::DISABLED );
	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->BindTexture( nullptr );

	for ( UIWidget* widget : m_widgets )
	{
		if ( !widget )
		{
			continue;
		}

		AbilitySlot* abilitySlot = dynamic_cast< AbilitySlot* >( widget );

		if ( abilitySlot )
		{
			if ( m_playerController )
			{
				abilitySlot->UpdateBinding( m_playerController->GetAbilityBindings() );
			}

			abilitySlot->UpdateFromAbilitySystem( playerASC );
		}

		Hotbar* hotbar = dynamic_cast< Hotbar* >( widget );

		if ( hotbar )
		{
			float const health = playerASC ? playerASC->GetNumericAttribute( GameAttributes::Health ) : 0.f;
			float const maxHealth = playerASC ? playerASC->GetNumericAttribute( GameAttributes::MaxHealth ) : 0.f;

			hotbar->SetHealth( health, maxHealth );
		}

		widget->Render();
	}

	g_engine->m_render->BindTexture( nullptr );
	g_engine->m_render->EndCamera( *m_screenCamera );
	g_engine->m_render->SetBlendMode( BlendMode::OPAQUE );
	g_engine->m_render->SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
}

void Game::CaptureORCAAgents()
{
	m_orcaAgents.clear();
	m_orcaAgents.resize( m_aiControllers.size() );

	for ( size_t index = 0; index < m_aiControllers.size(); ++index )
	{
		AIController* controller = m_aiControllers [ index ];
		if ( !controller )
		{
			continue;
		}

		Character* character = dynamic_cast< Character* >( controller->GetActor() );
		if ( !character || character->IsDead() )
		{
			continue;
		}

		MovementComponent* movement = character->GetComponentByClass< MovementComponent >();
		AbilitySystemComponent* asc = character->GetAbilitySystemComponent();
		if ( !movement || !asc )
		{
			continue;
		}

		ORCAAgent& agent = m_orcaAgents [ index ];
		agent.m_position = Vec2( character->m_position.x, character->m_position.y );
		agent.m_velocity = Vec2( movement->m_velocity.x, movement->m_velocity.y );
		agent.m_radius = character->m_definition.m_physicsRadius;
		agent.m_maxSpeed = asc->GetNumericAttribute( GameAttributes::MovementSpeed );
	}
}

void Game::UpdateORCAAvoidance()
{
	float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );
	float const timeHorizon = 2.f;

	size_t const agentCount = m_orcaAgents.size();

	if ( deltaSeconds <= 0.f || agentCount == 0 || agentCount != m_aiControllers.size() )
	{
		return;
	}

	GameplayTag const stunnedTag = GameplayTagManager::Get().RequestTag( "State.Stunned" );
	GameplayTag const displacedTag = GameplayTagManager::Get().RequestTag( "State.Displaced" );

	std::vector< MovementComponent* > movements( agentCount, nullptr );
	std::vector< bool > canAvoid( agentCount, false );
	std::vector< Vec2 > newVelocities( agentCount, Vec2( 0.f, 0.f ) );

	for ( size_t index = 0; index < agentCount; ++index )
	{
		AIController* controller = m_aiControllers [ index ];
		ORCAAgent& agent = m_orcaAgents [ index ];

		if ( !controller || agent.m_radius <= 0.f )
		{
			continue;
		}

		Character* character = dynamic_cast< Character* >( controller->GetActor() );

		if ( !character || character->IsDead() )
		{
			agent.m_radius = 0.f;
			continue;
		}

		MovementComponent* movement = character->GetComponentByClass< MovementComponent >();
		AbilitySystemComponent* asc = character->GetAbilitySystemComponent();

		if ( !movement || !asc || asc->GetNumericAttribute( GameAttributes::Health ) <= 0.f )
		{
			agent.m_radius = 0.f;
			continue;
		}

		agent.m_maxSpeed = asc->GetNumericAttribute( GameAttributes::MovementSpeed );

		if ( asc->HasTag( displacedTag ) )
		{
			agent.m_velocity = Vec2( movement->m_velocity.x, movement->m_velocity.y );
			agent.m_preferredVelocity = Vec2( 0.f, 0.f );
			continue;
		}

		movements [ index ] = movement;

		bool const movementLocked = !m_enableAI || !controller->m_enable || asc->HasTag( stunnedTag ) || asc->HasActiveAbility() || agent.m_maxSpeed <= 0.f;

		if ( movementLocked )
		{
			agent.m_velocity = Vec2( 0.f, 0.f );
			agent.m_preferredVelocity = Vec2( 0.f, 0.f );
			continue;
		}

		canAvoid [ index ] = true;
	}

	for ( size_t index = 0; index < agentCount; ++index )
	{
		if ( !canAvoid [ index ] )
		{
			continue;
		}

		ORCAAgent const& agent = m_orcaAgents [ index ];

		std::vector< ORCALine > lines;
		lines.reserve( agentCount - 1 );

		for ( size_t neighborIndex = 0; neighborIndex < agentCount; ++neighborIndex )
		{
			if ( neighborIndex == index )
			{
				continue;
			}

			ORCAAgent const& neighbor = m_orcaAgents [ neighborIndex ];

			if ( neighbor.m_radius <= 0.f )
			{
				continue;
			}

			float const responsibility = canAvoid [ neighborIndex ] ? 0.5f : 1.f;

			Vec2 const overlapNormal = index < neighborIndex ? Vec2( 1.f, 0.f ) : Vec2( -1.f, 0.f );

			ORCALine line;

			if ( BuildORCALine( agent, neighbor, timeHorizon, deltaSeconds, responsibility, overlapNormal, line ) )
			{
				lines.push_back( line );
			}
		}

		newVelocities [ index ] = SolveORCAVelocity( lines, agent.m_preferredVelocity, agent.m_maxSpeed );
	}

	for ( size_t index = 0; index < agentCount; ++index )
	{
		MovementComponent* movement = movements [ index ];

		if ( !movement )
		{
			continue;
		}

		Vec2 const velocity = newVelocities [ index ];
		movement->m_velocity.x = velocity.x;
		movement->m_velocity.y = velocity.y;

		Character* character = dynamic_cast< Character* >( m_aiControllers [ index ]->GetActor() );

		if ( !character )
		{
			continue;
		}

		SkeletalMeshComponent* skeletalMesh = character->GetComponentByClass< SkeletalMeshComponent >();

		if ( skeletalMesh && skeletalMesh->m_animator )
		{
			skeletalMesh->m_animator->SetFloat( "Speed", velocity.GetLengthSquared() );
		}
	}
}

bool Game::TryEnterGameOver()
{
	if ( !m_playerCharacer )
	{
		return false;
	}
	AbilitySystemComponent const* playerASC = m_playerCharacer->GetAbilitySystemComponent();
	GameplayTag const deadTag = GameplayTagManager::Get().RequestTag( "State.Dead" );
	if ( !m_playerCharacer->IsDead() && ( !playerASC || !playerASC->HasTag( deadTag ) ) )
	{
		return false;
	}

	m_nextState = GameState::GameOver;
	ClearImpactFeedback();
	return true;
}

void Game::RenderGameOver() const
{
	RenderPlaying();

	int const totalSeconds = static_cast< int >( m_survivalSeconds );
	int const minutes = totalSeconds / 60;
	int const seconds = totalSeconds % 60;
	int const wave = m_waveManager ? m_waveManager->GetCurrentWave() : 0;

	std::string const result = Stringf( "SURVIVED %02d:%02d    WAVE %d", minutes, seconds, wave );

	AABB2 const bounds = g_engine->m_window->GetClientBounds();
	BitmapFont* font = g_engine->m_render->m_loadedFontsByName.at( "DefaultFont" );

	g_engine->m_render->BeginCamera( *m_screenCamera );
	g_engine->m_render->BindShader( ShaderType::Default );
	g_engine->m_render->SetModelConstants();
	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );
	g_engine->m_render->SetDepthMode( DepthMode::DISABLED );

	std::vector< Vertex > verts;

	AddVertsForAABB2D( verts, bounds, Rgba8( 5, 8, 12, 195 ) );

	g_engine->m_render->BindTexture( nullptr );
	g_engine->m_render->DrawVertexArray( verts );

	verts.clear();

	font->AddVertsForTextInBox2D( verts, "GAME OVER", bounds, 64.f, Rgba8( 232, 150, 110 ), 1.f, Vec2( 0.5f, 0.62f ), TextDrawMode::SHRINK_TO_FIT );
	font->AddVertsForTextInBox2D( verts, result, bounds, 28.f, Rgba8( 232, 214, 166 ), 1.f, Vec2( 0.5f, 0.51f ), TextDrawMode::SHRINK_TO_FIT );
	font->AddVertsForTextInBox2D( verts, "F8 - RESTART     ESC - QUIT", bounds, 24.f, Rgba8( 232, 214, 166 ), 1.f, Vec2( 0.5f, 0.40f ), TextDrawMode::SHRINK_TO_FIT );

	g_engine->m_render->BindTexture( &font->GetTexture() );
	g_engine->m_render->DrawVertexArray( verts );
	g_engine->m_render->BindTexture( nullptr );

	g_engine->m_render->EndCamera( *m_screenCamera );
	g_engine->m_render->SetBlendMode( BlendMode::OPAQUE );
	g_engine->m_render->SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
}

void Game::RenderSurvivalHUD() const
{
	AABB2 const screenBounds = g_engine->m_window->GetClientBounds();

	CombatHUDLayout const layout = GetCombatHUDLayout( screenBounds );
	auto const fontEntry = g_engine->m_render->m_loadedFontsByName.find( "DefaultFont" );

	if ( layout.m_scale <= 0.f || fontEntry == g_engine->m_render->m_loadedFontsByName.end() || !fontEntry->second )
	{
		return;
	}

	BitmapFont* font = fontEntry->second;
	float const s = layout.m_scale;

	float const left = screenBounds.m_mins.x + 24.f * s;
	float const top = screenBounds.m_maxs.y - 32.f * s;

	AABB2 const panel( left, top - 72.f * s, left + 340.f * s, top );
	AABB2 const statusBounds( left + 12.f * s, top - 32.f * s, panel.m_maxs.x - 12.f * s, top - 8.f * s );
	AABB2 const detailBounds( left + 12.f * s, top - 62.f * s, panel.m_maxs.x - 12.f * s, top - 38.f * s );

	int const totalSeconds = static_cast< int >( m_survivalSeconds );
	int const wave = m_waveManager ? m_waveManager->GetCurrentWave() : 0;

	char const* waveLabel = m_waveManager && m_waveManager->IsEliteWave() ? "ELITE WAVE" : "WAVE";
	std::string const status = Stringf( "TIME %02d:%02d    %s %d", totalSeconds / 60, totalSeconds % 60, waveLabel, wave );

	std::string detail;

	if ( m_currentState == GameState::GameOver )
	{
		detail = "RUN ENDED";
	}
	else if ( m_currentState == GameState::UpgradeSelection )
	{
		detail = "WAVE CLEARED";
	}
	else if ( m_waveManager && m_waveManager->IsPreparingWave() )
	{
		detail = Stringf( "NEXT WAVE IN %.1f", m_waveManager->GetPreparationSecondsRemaining() );
	}
	else
	{
		char const* themeName = m_waveManager && !m_waveManager->IsAwaitingUpgrade() ? m_waveManager->GetWaveThemeName() : "";
		if ( themeName[ 0 ] != '\0' )
		{
			detail = Stringf( "%s | ENEMIES %d", themeName, static_cast< int >( m_enemies.size() ) );
		}
		else
		{
			detail = Stringf( "ENEMIES %d", static_cast< int >( m_enemies.size() ) );
		}
	}

	g_engine->m_render->BeginCamera( *m_screenCamera );
	g_engine->m_render->BindShader( ShaderType::Default );
	g_engine->m_render->SetModelConstants();
	g_engine->m_render->SetMaterialConstants();
	g_engine->m_render->SetDepthMode( DepthMode::DISABLED );
	g_engine->m_render->SetBlendMode( BlendMode::ALPHA );

	std::vector< Vertex > vertices;

	AddVertsForAABB2D( vertices, panel, Rgba8( 10, 17, 15, 220 ) );

	g_engine->m_render->BindTexture( nullptr );
	g_engine->m_render->DrawVertexArray( vertices );

	vertices.clear();

	font->AddVertsForTextInBox2D( vertices, status, statusBounds, 20.f * s, Rgba8( 235, 220, 180 ), 0.7f, Vec2( 0.f, 0.5f ) );
	font->AddVertsForTextInBox2D( vertices, detail, detailBounds, 17.f * s, Rgba8( 215, 222, 213 ), 0.7f, Vec2( 0.f, 0.5f ) );

	if ( m_currentState == GameState::Playing && m_cameraMode == CameraMode::TopDown )
	{
		AABB2 const controlsBounds( left + 12.f * s, panel.m_mins.y - 28.f * s, panel.m_maxs.x - 12.f * s, panel.m_mins.y - 8.f * s );
		font->AddVertsForTextInBox2D( vertices, "WASD: Move  |  Mouse: Aim", controlsBounds, 14.f * s,
			Rgba8( 200, 205, 210 ), 0.7f, Vec2( 0.f, 0.5f ), TextDrawMode::SHRINK_TO_FIT );
	}

	g_engine->m_render->SetSamplerMode( SamplerMode::BILINEAR_CLAMP, ShaderResourceSlot::DIFFUSE );
	g_engine->m_render->BindTexture( &font->GetTexture() );
	g_engine->m_render->DrawVertexArray( vertices );
	g_engine->m_render->BindTexture( nullptr );

	g_engine->m_render->EndCamera( *m_screenCamera );
	g_engine->m_render->SetBlendMode( BlendMode::OPAQUE );
	g_engine->m_render->SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
}

//-----------------------------------------------------------------------------------------------
void Game::SetSessionPaused( bool paused )
{
	m_sessionPaused        = paused;
	m_stepSessionRequested = false;
	UpdateSimulationPause();
	if ( paused && m_clock ) static_cast< GameSimulationClock* >( m_clock )->DiscardCurrentFrame();
}

//-----------------------------------------------------------------------------------------------
bool Game::IsSessionPaused() const
{
	return m_sessionPaused;
}

//-----------------------------------------------------------------------------------------------
void Game::SetEditorInputBlocked( bool blocked )
{
	m_editorInputBlocked = blocked;
	if ( blocked ) m_stepSessionRequested = false;
	UpdateSimulationPause();
	if ( blocked && m_clock ) static_cast< GameSimulationClock* >( m_clock )->DiscardCurrentFrame();
}

//-----------------------------------------------------------------------------------------------
bool Game::IsGameplayInputBlocked() const
{
	return m_sessionPaused || m_editorInputBlocked;
}

//-----------------------------------------------------------------------------------------------
void Game::StepSession()
{
	if ( !m_clock || m_editorInputBlocked || m_currentState != GameState::Playing )
	{
		return;
	}
	SetSessionPaused( true );
	m_stepSessionRequested = true;
	m_clock->StepSingleFrame();
}

//-----------------------------------------------------------------------------------------------
GamePostProcessSettings& Game::GetPostProcessSettings()
{
	return m_postProcessSettings;
}

//-----------------------------------------------------------------------------------------------
void Game::UpdatePausedPlayerInput()
{
	bool const blocked = IsGameplayInputBlocked();
	if ( blocked && g_engine && g_engine->m_input )
	{
		g_engine->m_input->SetCursorMode( CursorMode::POINTER );
	}
	if ( blocked && m_playerController )
	{
		if ( !m_externalInputPauseActive )
		{
			m_playerWasEnabledBeforePause = m_playerController->m_enable;
			m_externalInputPauseActive    = true;
			m_playerController->SetEnabled( false );
		}
		else if ( m_playerController->m_enable )
		{
			m_playerController->SetEnabled( false );
		}
	}
	else if ( !blocked && m_externalInputPauseActive )
	{
		if ( m_currentState == GameState::UpgradeSelection )
		{
			m_playerWasEnabledBeforeUpgrade = m_playerWasEnabledBeforeUpgrade || m_playerWasEnabledBeforePause;
		}
		AbilitySystemComponent const* asc = m_playerCharacer ? m_playerCharacer->GetAbilitySystemComponent() : nullptr;
		if ( m_playerWasEnabledBeforePause && m_playerController && m_currentState == GameState::Playing &&
			asc && !m_playerCharacer->IsDead() && asc->GetNumericAttribute( GameAttributes::Health ) > 0.f )
		{
			m_playerController->SetEnabled( true );
		}
		m_externalInputPauseActive    = false;
		m_playerWasEnabledBeforePause = false;
	}
}

//-----------------------------------------------------------------------------------------------
void Game::UpdateSimulationPause()
{
	UpdatePausedPlayerInput();
	if ( !m_clock ) return;
	bool const canStep = m_stepSessionRequested && !m_editorInputBlocked && m_currentState == GameState::Playing;
	bool const shouldPause = m_editorInputBlocked || ( m_sessionPaused && !canStep ) || m_currentState != GameState::Playing;
	if ( shouldPause )
	{
		ClearImpactFeedback();
		static_cast< GameSimulationClock* >( m_clock )->Suspend();
	}
	else if ( !canStep )
	{
		m_clock->Unpause();
	}
}
