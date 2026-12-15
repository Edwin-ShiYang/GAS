#include "Game/GameplayAbility_Configured.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/Character.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/ConfiguredAbilityDefinition.hpp"
#include "Game/Game.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayTask_PlayAnimationAndWait.hpp"
#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/GameFramework/MovementComponent.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"

#include <algorithm>
#include <cmath>
#include "Engine/Core/Clock.hpp"

#include <map>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	class BoolScope
	{
	public:
		explicit BoolScope( bool& value ) : m_value( value )
		{
			m_value = true;
		}
		~BoolScope()
		{
			m_value = false;
		}
		BoolScope( BoolScope const& ) = delete;
		BoolScope& operator=( BoolScope const& ) = delete;
	private:
		bool& m_value;
	};

	struct CastReservation
	{
		Game* m_game = nullptr;
		ActorHandle m_source = ActorHandle::INVALID;
		std::vector< std::string > m_groups;
	};

	std::vector< std::weak_ptr< CastReservation > >& Reservations()
	{
		static std::vector< std::weak_ptr< CastReservation > > reservations;
		return reservations;
	}

	bool ReserveGroups( Game& game, ActorHandle const& source, std::vector< AbilityActionDefinition > const& actions, std::shared_ptr< CastReservation >& result, std::string& error )
	{
		auto candidate = std::make_shared< CastReservation >();
		candidate->m_game = &game;
		candidate->m_source = source;
		for ( AbilityActionDefinition const& action : actions )
		{
			std::string const& group = action.m_descriptor->GetExclusiveGroup();
			if ( !group.empty() )
			{
				candidate->m_groups.push_back( group );
			}
		}
		auto& reservations = Reservations();
		for ( auto entry = reservations.begin(); entry != reservations.end(); )
		{
			auto existing = entry->lock();
			if ( !existing )
			{
				entry = reservations.erase( entry );
				continue;
			}
			if ( existing->m_game == &game && existing->m_source == source )
			{
				for ( std::string const& group : candidate->m_groups )
				{
					if ( std::find( existing->m_groups.begin(), existing->m_groups.end(), group ) != existing->m_groups.end() )
					{
						error = "The actor still owns an active or retiring behavior group: " + group;
						return false;
					}
				}
			}
			++entry;
		}
		if ( !candidate->m_groups.empty() )
		{
			reservations.push_back( candidate );
		}
		result = std::move( candidate );
		return true;
	}

	struct MarkerBucket
	{
		std::vector< std::string > m_events;
		std::vector< std::pair< std::size_t, std::uint32_t > > m_points;
	};

	float ResolveCastPlaybackRate( ConfiguredAbilityDefinition const& definition, AbilitySystemComponent const& sourceASC )
	{
		if ( !definition.m_useAttackSpeed )
		{
			return definition.m_animationPlaybackRate;
		}
		static GameplayAttribute const attackSpeedAttribute( "AttackSpeed" );
		float const attackSpeed = sourceASC.m_attributeSet ? sourceASC.GetNumericAttribute( attackSpeedAttribute ) : 100.f;
		double const percent = std::isfinite( attackSpeed ) && attackSpeed > 0.f ? attackSpeed : 100.0;
		double const rate = static_cast< double >( definition.m_animationPlaybackRate ) * percent / 100.0;
		return static_cast< float >( std::clamp( rate, 0.1, 4.0 ) );
	}

	bool HealthAllowsCast( Character const& source, float health, bool requiresDying )
	{
		return !source.IsDead() && std::isfinite( health ) &&
			( requiresDying ? source.HasStartedDeath() && health <= 0.f : !source.HasStartedDeath() && health > 0.f );
	}

	//-----------------------------------------------------------------------------------------------
	SkeletalMeshComponent* FindOwnedMesh( Actor const* actor )
	{
		SkeletalMeshComponent* mesh = actor ? actor->GetComponentByClass< SkeletalMeshComponent >() : nullptr;
		return mesh && mesh->GetOwner() == actor ? mesh : nullptr;
	}

	//-----------------------------------------------------------------------------------------------
	float GetMovementCastRotationReferenceWeight( Actor const& source, MovementCastAnimationSettings const& settings, std::string const& sequenceId )
	{
		for ( MovementCastRotationReference const& profile : settings.m_rotationReferences )
		{
			if ( profile.m_sequenceId != sequenceId )
			{
				continue;
			}
			if ( profile.m_mode == MovementCastRotationReferenceMode::Always )
			{
				return 1.f;
			}
			break;
		}
		MovementComponent const* movement = source.GetComponentByClass< MovementComponent >();
		if ( !movement || movement->GetOwner() != &source )
		{
			return 0.f;
		}
		double const speed = std::hypot( static_cast< double >( movement->m_velocity.x ), static_cast< double >( movement->m_velocity.y ) );
		return std::isfinite( speed ) && speed > 0.1f ? 1.f : 0.f;
	}

	bool IsNumericField( AbilityBehaviorField const& field )
	{
		return field.m_type == AbilityBehaviorFieldType::Float || field.m_type == AbilityBehaviorFieldType::Int;
	}

	XmlElement* FindFieldElement( XmlElement& root, AbilityBehaviorField const& field )
	{
		XmlElement* target = &root;
		for ( std::string const& name : field.m_xmlElementPath )
		{
			target = target->FirstChildElement( name.c_str() );
			if ( !target || target->NextSiblingElement( name.c_str() ) )
			{
				return nullptr;
			}
		}
		return target;
	}

	std::string SerializeAction( XmlElement const& root )
	{
		tinyxml2::XMLPrinter printer( nullptr, true );
		root.Accept( &printer );
		return printer.CStr();
	}

	void WriteActionShape( XmlElement const& element, tinyxml2::XMLPrinter& printer )
	{
		printer.OpenElement( element.Name() );
		std::map< std::string, std::string > attributes;
		for ( auto const* attribute = element.FirstAttribute(); attribute; attribute = attribute->Next() )
		{
			attributes.emplace( attribute->Name(), attribute->Value() );
		}
		for ( auto const& attribute : attributes )
		{
			printer.PushAttribute( attribute.first.c_str(), attribute.second.c_str() );
		}
		for ( auto const* child = element.FirstChild(); child; child = child->NextSibling() )
		{
			if ( child->ToElement() )
			{
				WriteActionShape( *child->ToElement(), printer );
			}
			else if ( child->ToText() )
			{
				printer.PushText( child->Value() );
			}
		}
		printer.CloseElement();
	}

	bool ReadActionShape( AbilityActionDefinition const& action, std::string& shape, std::string& error )
	{
		XmlDocument document;
		if ( document.Parse( action.m_sourceXml.c_str() ) != tinyxml2::XML_SUCCESS || !document.RootElement() || document.RootElement()->NextSiblingElement() )
		{
			error = "Missing or invalid behavior source XML.";
			return false;
		}
		XmlElement& root = *document.RootElement();
		AbilityBehaviorDefinitionPtr authored;
		if ( !action.m_descriptor->ReadDefinition( root, authored, error ) )
		{
			return false;
		}
		if ( !action.m_definition->IsEquivalent( *authored ) )
		{
			error = "Behavior source XML disagrees with the loaded definition.";
			return false;
		}
		for ( AbilityBehaviorField const& field : action.m_descriptor->GetFields() )
		{
			if ( IsNumericField( field ) )
			{
				XmlElement* target = FindFieldElement( root, field );
				if ( target && ( target->Attribute( field.m_xmlAttribute.c_str() ) || field.m_defaultValue ) )
				{
					target->SetAttribute( field.m_xmlAttribute.c_str(), "#" );
				}
			}
		}
		tinyxml2::XMLPrinter printer( nullptr, true );
		WriteActionShape( root, printer );
		shape = printer.CStr();
		return true;
	}

	template< typename Number >
	bool ReadParameter( XmlElement const& target, AbilityBehaviorField const& field, Number& value )
	{
		char const* name = field.m_xmlAttribute.c_str();
		if ( target.Attribute( name ) )
		{
			return target.QueryAttribute( name, &value ) == tinyxml2::XML_SUCCESS;
		}
		Number const* fallback = field.m_defaultValue ? std::get_if< Number >( &*field.m_defaultValue ) : nullptr;
		if ( !fallback )
		{
			return false;
		}
		value = *fallback;
		return true;
	}

	template< typename Number >
	bool UpgradeParameterValue( XmlElement& target, AbilityBehaviorField const& field, AbilityParameterUpgrade const& upgrade, std::string& error )
	{
		Number base;
		if ( !ReadParameter( target, field, base ) )
		{
			error = "Cannot read the numeric value or its default.";
			return false;
		}
		double const result = upgrade.m_operation == AbilityParameterUpgradeOperation::Add ? base + upgrade.m_magnitude : base * upgrade.m_magnitude;
		if ( !std::isfinite( result ) || result < std::numeric_limits< Number >::lowest() || result > ( std::numeric_limits< Number >::max )()
			|| ( std::numeric_limits< Number >::is_integer && std::trunc( result ) != result ) )
		{
			error = "The upgraded value cannot be represented by the field type.";
			return false;
		}
		Number const value = static_cast< Number >( result );
		if ( value == base || ( field.m_minValue && value < *field.m_minValue ) || ( field.m_maxValue && value > *field.m_maxValue ) )
		{
			error = "The upgrade leaves the value unchanged or exceeds its permitted range.";
			return false;
		}
		target.SetAttribute( field.m_xmlAttribute.c_str(), static_cast< double >( value ) );
		return true;
	}

	bool UpgradeAction( std::vector< AbilityActionDefinition >& actions, AbilityParameterUpgrade const& upgrade, std::string& error )
	{
		if ( !std::isfinite( upgrade.m_magnitude )
			|| !( ( upgrade.m_operation == AbilityParameterUpgradeOperation::Add && upgrade.m_magnitude > 0.0 )
				|| ( upgrade.m_operation == AbilityParameterUpgradeOperation::Multiply && upgrade.m_magnitude > 1.0 ) ) )
		{
			error = "Skill upgrades require a positive addition or a multiplier above one.";
			return false;
		}
		if ( upgrade.m_actionIndex >= actions.size() || actions [ upgrade.m_actionIndex ].m_descriptor->GetTypeName() != upgrade.m_behaviorType )
		{
			error = "The selected behavior row or type has changed.";
			return false;
		}
		AbilityActionDefinition& action = actions [ upgrade.m_actionIndex ];
		for ( AbilityActionDefinition const& other : actions )
		{
			if ( &other != &action && other.m_descriptor == action.m_descriptor )
			{
				error = "Multiple actions share the selected behavior type.";
				return false;
			}
		}
		XmlDocument document;
		document.Parse( action.m_sourceXml.c_str() );
		XmlElement& root = *document.RootElement();
		for ( AbilityBehaviorField const& field : action.m_descriptor->GetFields() )
		{
			if ( field.m_id != upgrade.m_fieldId || !IsNumericField( field ) )
			{
				continue;
			}
			XmlElement* target = FindFieldElement( root, field );
			if ( !target )
			{
				error = "The numeric field has no unique XML element.";
				return false;
			}
			bool const changed = field.m_type == AbilityBehaviorFieldType::Float
				? UpgradeParameterValue< float >( *target, field, upgrade, error )
				: UpgradeParameterValue< int >( *target, field, upgrade, error );
			AbilityBehaviorDefinitionPtr upgraded;
			if ( !changed || !action.m_descriptor->ReadDefinition( root, upgraded, error ) )
			{
				return false;
			}
			if ( action.m_definition->IsEquivalent( *upgraded ) )
			{
				error = "This parameter has no effect in the current behavior configuration.";
				return false;
			}
			action.m_definition = std::move( upgraded );
			action.m_sourceXml = SerializeAction( root );
			return true;
		}
		error = "A skill upgrade must target a top-level numeric field.";
		return false;
	}
}

struct GameplayAbility_Configured::CallbackGate
{
	GameplayAbility_Configured* m_owner = nullptr;
};

struct GameplayAbility_Configured::CastState
{
	std::shared_ptr< CastReservation > m_reservation;
	std::vector< AbilityActionDefinition > m_actions;
	std::vector< std::unique_ptr< AbilityBehaviorRuntime > > m_runtimes;
	Game* m_game = nullptr;
	AbilitySystemComponent* m_sourceASC = nullptr;
	Animator* m_animator = nullptr;
	ActorHandle m_source = ActorHandle::INVALID;
	ActorHandle m_target = ActorHandle::INVALID;
	ConfiguredAnimationPlan m_animation;
	float m_animationPlaybackRate = 1.f;
	AnimPlaybackRateHandle m_playbackRateHandle = 0;
	AnimLayerPlaybackHandle m_layerPlayback = 0;
	MovementCastAnimationSettings m_movement;
	bool m_hasRotationReference = false;
	bool m_canCancelRecovery = false;
	int m_previousState = -1;
	bool m_current = false;
	bool m_animationStarted = false;
	bool m_processingDispatches = false;
	AbilityBehaviorStopReason m_stopReason = AbilityBehaviorStopReason::Failed;
	bool m_requiresDying = false;
	bool m_animationFinished = false;
	int m_lastClockFrame = 0;
	double m_elapsed = 0.0;
	double m_dispatchThrough = 0.0;
	double m_lastAdvance = -1.0;
	std::map< double, MarkerBucket > m_buckets;
	std::map< double, MarkerBucket >::const_iterator m_nextBucket;
	std::vector< AnimTimedNotifyHandle > m_timedHandles;

	bool m_runtimesStopped = false;

	//-----------------------------------------------------------------------------------------------
	bool HasFinishedBehaviorWork() const
	{
		for ( auto bucket = m_nextBucket; bucket != m_buckets.end(); ++bucket )
		{
			if ( !bucket->second.m_points.empty() )
			{
				return false;
			}
			for ( std::string const& event : bucket->second.m_events )
			{
				if ( event != "AnimEnd" )
				{
					return false;
				}
			}
		}
		for ( auto const& runtime : m_runtimes )
		{
			if ( !runtime->IsRecoveryReady() || runtime->GetPendingWorkTime().has_value() )
			{
				return false;
			}
		}
		return !m_runtimes.empty();
	}

	~CastState()
	{
		StopRuntimes();
	}

	//-----------------------------------------------------------------------------------------------
	void UnbindAnimationBindings()
	{
		if ( m_layerPlayback != 0 )
		{
			AnimLayerPlaybackHandle const layer = m_layerPlayback;
			m_layerPlayback = 0;
			m_animator->StopLayerAnimation( layer );
		}
		for ( AnimTimedNotifyHandle handle : m_timedHandles )
		{
			m_animator->UnbindTimedNotify( handle );
		}
		m_timedHandles.clear();
		if ( m_playbackRateHandle != 0 )
		{
			m_animator->UnbindStatePlaybackRate( m_playbackRateHandle );
			m_playbackRateHandle = 0;
		}
	}

	void StopRuntimes() noexcept
	{
		if ( m_runtimesStopped )
		{
			return;
		}
		m_runtimesStopped = true;
		for ( auto row = m_runtimes.rbegin(); row != m_runtimes.rend(); ++row )
		{
			if ( *row )
			{
				( *row )->Stop( m_stopReason );
			}
		}
	}
};

GameplayAbility_Configured::GameplayAbility_Configured() : m_callbackGate( std::make_shared< CallbackGate >() )
{
	m_callbackGate->m_owner = this;
}

GameplayAbility_Configured::~GameplayAbility_Configured()
{
	m_destroying = true;
	m_callbackGate->m_owner = nullptr;
	CleanupCast( AbilityBehaviorStopReason::SourceDestroyed, false );
}

bool GameplayAbility_Configured::HasRetiringCast() const
{
	for ( auto const& cast : m_retiringCasts )
	{
		if ( !cast.expired() )
		{
			return true;
		}
	}
	return false;
}

bool GameplayAbility_Configured::CanActivateAbility() const
{
	return !m_destroying && !m_activationInProgress && !m_cast && !HasRetiringCast() && GameplayAbility::CanActivateAbility();
}

bool GameplayAbility_Configured::BuildUpgradedSnapshot( ConfiguredAbilityDefinition& snapshot, Character const& source, AbilityParameterUpgrade const* pending, std::vector< std::string >& shape, std::string& error ) const
{
	if ( m_parameterUpgrades.empty() && !pending )
	{
		return true;
	}
	if ( !ConfiguredAbilityDefinition::ValidateActions( snapshot.m_actions, error ) )
	{
		return false;
	}
	shape = { snapshot.m_animationTrigger };
	for ( AbilityActionDefinition const& action : snapshot.m_actions )
	{
		std::string actionShape;
		if ( !ReadActionShape( action, actionShape, error ) )
		{
			return false;
		}
		shape.push_back( std::move( actionShape ) );
	}
	if ( !m_parameterShape.empty() && m_parameterShape != shape )
	{
		error = "The skill structure has changed since its first parameter upgrade.";
		return false;
	}
	for ( AbilityParameterUpgrade const& upgrade : m_parameterUpgrades )
	{
		if ( !UpgradeAction( snapshot.m_actions, upgrade, error ) )
		{
			return false;
		}
	}
	if ( pending && !UpgradeAction( snapshot.m_actions, *pending, error ) )
	{
		return false;
	}
	for ( AbilityActionDefinition const& action : snapshot.m_actions )
	{
		if ( !action.m_definition->ValidateResources( error ) || !action.m_definition->ValidateSource( source, error ) )
		{
			return false;
		}
	}
	return true;
}

bool GameplayAbility_Configured::PrepareParameterUpgrade( AbilityParameterUpgrade const& upgrade, std::vector< std::string >& shape, std::string& error ) const
{
	error.clear();
	auto const* loaded = dynamic_cast< ConfiguredAbilityDefinition const* >( m_definition );
	auto const* source = m_ownerASC ? dynamic_cast< Character const* >( m_ownerASC->GetOwner() ) : nullptr;
	if ( !loaded || !source || source->GetAbilitySystemComponent() != m_ownerASC || !source->m_game || source->m_game->GetActorByHandle( source->m_handle ) != source
		|| !HealthAllowsCast( *source, m_ownerASC->GetNumericAttribute( GameAttributes::Health ), false ) )
	{
		error = "A parameter upgrade requires a living registered character and a Configured ability.";
		return false;
	}
	SkeletalMeshComponent const* mesh = FindOwnedMesh( source );
	if ( !mesh || !mesh->m_animator )
	{
		error = "A parameter upgrade requires an initialized Animator.";
		return false;
	}
	ConfiguredAbilityDefinition snapshot = *loaded;
	return BuildUpgradedSnapshot( snapshot, *source, &upgrade, shape, error )
		&& ConfiguredAbilityAnimation::ValidateDefinition( *mesh->m_animator, snapshot, error );
}

bool GameplayAbility_Configured::CanApplyParameterUpgrade( AbilityParameterUpgrade const& upgrade, std::string& error ) const
{
	std::vector< std::string > shape;
	return PrepareParameterUpgrade( upgrade, shape, error );
}

bool GameplayAbility_Configured::ApplyParameterUpgrade( AbilityParameterUpgrade const& upgrade, std::string& error )
{
	std::vector< std::string > shape;
	if ( !PrepareParameterUpgrade( upgrade, shape, error ) )
	{
		return false;
	}
	m_parameterUpgrades.push_back( upgrade );
	if ( m_parameterShape.empty() )
	{
		m_parameterShape.swap( shape );
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
bool GameplayAbility_Configured::CanCancelRecovery() const
{
	Cast const& cast = m_cast;
	if ( !IsCurrentCast( cast ) || m_activationInProgress || cast->m_processingDispatches || cast->m_requiresDying || !cast->m_canCancelRecovery )
	{
		return false;
	}
	Character* source = GetLiveSource( cast );
	SkeletalMeshComponent* mesh = FindOwnedMesh( source );
	if ( !mesh || mesh->m_animator != cast->m_animator || !cast->m_animationStarted )
	{
		return false;
	}
	bool const animationPlaying = cast->m_animation.m_independentPlayback
		? cast->m_animator->IsLayerPlaybackActive( cast->m_layerPlayback )
		: cast->m_animator->m_stateMachine.m_currentStateIndex == cast->m_animation.m_stateIndex;
	if ( !cast->m_animationFinished && !animationPlaying )
	{
		return false;
	}
	return cast->HasFinishedBehaviorWork();
}

bool GameplayAbility_Configured::TryFinishRecovery()
{
	if ( !CanCancelRecovery() )
	{
		return false;
	}
	CleanupCast( AbilityBehaviorStopReason::Completed, true );
	return true;
}

//-----------------------------------------------------------------------------------------------
bool GameplayAbility_Configured::AllowsMovementWhileCasting() const
{
	Cast const& cast = m_cast;
	if ( !IsCurrentCast( cast ) || m_activationInProgress || !cast->m_animation.m_independentPlayback || cast->m_requiresDying )
	{
		return false;
	}
	Character* source = GetLiveSource( cast );
	SkeletalMeshComponent const* mesh = FindOwnedMesh( source );
	if ( !source || source->HasStartedDeath() || source->IsKnockedBack() || !mesh || mesh->m_animator != cast->m_animator )
	{
		return false;
	}
	GameplayTagManager& tags = GameplayTagManager::Get();
	if ( m_ownerASC->HasTag( tags.RequestTag( "State.Stunned" ) ) || m_ownerASC->HasTag( tags.RequestTag( "State.Displaced" ) ) )
	{
		return false;
	}
	return ConfiguredAbilityAnimation::CanPlayIndependent( *cast->m_animator, cast->m_movement )
		&& ( cast->m_animationFinished || cast->m_animator->IsLayerPlaybackActive( cast->m_layerPlayback ) );
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Configured::SetTargetActor( ActorHandle const& target )
{
	m_nextTarget = target;
}

std::string const& GameplayAbility_Configured::GetLastError() const
{
	return m_lastError;
}

float GameplayAbility_Configured::GetLastActivationPlaybackRate() const noexcept
{
	return m_lastActivationPlaybackRate;
}

BreathState const& GameplayAbility_Configured::GetBreathState() const
{
	static BreathState const inactive;
	Cast const cast = m_cast;
	if ( !IsCurrentCast( cast ) )
	{
		return inactive;
	}
	for ( auto const& runtime : cast->m_runtimes )
	{
		auto const* provider = dynamic_cast< BreathStateProvider const* >( runtime.get() );
		if ( provider )
		{
			BreathState const& state = provider->GetBreathState();
			if ( state.m_isEmitting )
			{
				return state;
			}
		}
	}
	return inactive;
}

bool GameplayAbility_Configured::IsCurrentCast( Cast const& cast ) const
{
	return !m_destroying && m_isActive && cast && cast->m_current && m_cast == cast;
}

Character* GameplayAbility_Configured::GetLiveSource( Cast const& cast ) const
{
	if ( !IsCurrentCast( cast ) || !m_ownerASC || m_ownerASC != cast->m_sourceASC || !cast->m_game )
	{
		return nullptr;
	}
	Character* source = dynamic_cast< Character* >( cast->m_game->GetActorByHandle( cast->m_source ) );
	if ( !source || source->m_game != cast->m_game || source->m_handle != cast->m_source || m_ownerASC->GetOwner() != source || source->GetAbilitySystemComponent() != m_ownerASC || source->IsDead() )
	{
		return nullptr;
	}
	float const health = m_ownerASC->GetNumericAttribute( GameAttributes::Health );
	return HealthAllowsCast( *source, health, cast->m_requiresDying ) ? source : nullptr;
}

//-----------------------------------------------------------------------------------------------
bool GameplayAbility_Configured::CheckCast( Cast const& cast, std::string& error, bool layerCompleted )
{
	Character* source = GetLiveSource( cast );
	if ( !source )
	{
		error = "The configured ability's source is no longer alive or no longer owns this cast.";
		return false;
	}
	SkeletalMeshComponent* mesh = FindOwnedMesh( source );
	if ( !mesh || mesh->m_animator != cast->m_animator )
	{
		error = "The configured ability's source Animator was removed or replaced.";
		return false;
	}
	if ( cast->m_animationFinished )
	{
		return true;
	}
	if ( cast->m_animation.m_independentPlayback )
	{
		if ( cast->m_layerPlayback == 0 || ( !layerCompleted && !cast->m_animator->IsLayerPlaybackActive( cast->m_layerPlayback ) )
			|| !ConfiguredAbilityAnimation::CanPlayIndependent( *cast->m_animator, cast->m_movement ) )
		{
			error = "Configured independent animation was interrupted or cannot start.";
			return false;
		}
		return true;
	}
	int const current = cast->m_animator->m_stateMachine.m_currentStateIndex;
	if ( current == cast->m_animation.m_stateIndex )
	{
		cast->m_animationStarted = true;
	}
	else if ( cast->m_animationStarted || !ConfiguredAbilityAnimation::CanEnterState( *cast->m_animator, cast->m_animation ) )
	{
		error = "Configured animation was interrupted or cannot start.";
		return false;
	}
	return true;
}

AbilityBehaviorContext GameplayAbility_Configured::MakeContext( Cast const& cast ) const
{
	std::weak_ptr< CallbackGate > gate = m_callbackGate;
	std::weak_ptr< CastState > weakCast = cast;
	return AbilityBehaviorContext { *const_cast< GameplayAbility_Configured* >( this ), *cast->m_game, *cast->m_animator, cast->m_animation, cast->m_source, cast->m_target, [ gate, weakCast ] ()
		{
			auto callbackGate = gate.lock();
			auto current = weakCast.lock();
			return callbackGate && callbackGate->m_owner && callbackGate->m_owner->IsCurrentCast( current );
		}, cast->m_animationFinished };
}

//-----------------------------------------------------------------------------------------------
bool GameplayAbility_Configured::ActivateAbility()
{
	m_lastError.clear();
	if ( !CanActivateAbility() )
	{
		m_lastError = "Configured ability is active, preparing, retiring or has no valid owner.";
		return false;
	}
	BoolScope activation( m_activationInProgress );
	std::uint64_t const generation = m_generation;
	m_retiringCasts.clear();
	Character* source = m_ownerASC ? dynamic_cast< Character* >( m_ownerASC->GetOwner() ) : nullptr;
	auto const* loaded = dynamic_cast< ConfiguredAbilityDefinition const* >( m_definition );
	if ( !source || !source->m_game || source->m_game->GetActorByHandle( source->m_handle ) != source || source->GetAbilitySystemComponent() != m_ownerASC || source->IsDead() || !loaded )
	{
		m_lastError = "Configured ability requires a living registered Character and a Configured definition.";
		return false;
	}
	SkeletalMeshComponent* mesh = FindOwnedMesh( source );
	if ( !m_ownerASC->m_attributeSet || !HealthAllowsCast( *source, m_ownerASC->GetNumericAttribute( GameAttributes::Health ), loaded->RequiresDyingSource() )
		|| !source->m_game->m_clock || !mesh || !mesh->m_animator )
	{
		m_lastError = "Configured ability requires eligible source Health, a game clock and an initialized Animator.";
		return false;
	}
	Cast cast = std::make_shared< CastState >();
	try
	{
		ConfiguredAbilityDefinition snapshot = *loaded;
		if ( !ConfiguredAbilityDefinition::IsValidAnimationPlaybackRate( snapshot.m_animationPlaybackRate ) )
		{
			m_lastError = "Configured ability animationPlaybackRate must be a finite number from 0.1 through 4.0.";
			return false;
		}
		cast->m_movement = source->m_definition.m_movementCasting;
		std::vector< std::string > shape;
		if ( !BuildUpgradedSnapshot( snapshot, *source, nullptr, shape, m_lastError ) || !ConfiguredAbilityDefinition::ValidateActions( snapshot.m_actions, m_lastError )
			|| !ConfiguredAbilityAnimation::BuildPlan( *mesh->m_animator, snapshot, cast->m_movement, cast->m_animation, m_lastError ) )
		{
			return false;
		}
		cast->m_animationPlaybackRate = ResolveCastPlaybackRate( snapshot, *m_ownerASC );
		cast->m_requiresDying = snapshot.RequiresDyingSource();
		cast->m_canCancelRecovery = snapshot.m_canBeCanceled;
		cast->m_actions = std::move( snapshot.m_actions );
		cast->m_game = source->m_game;
		cast->m_sourceASC = m_ownerASC;
		cast->m_animator = mesh->m_animator;
		cast->m_source = source->m_handle;
		cast->m_target = m_nextTarget;
		cast->m_previousState = cast->m_animator->m_stateMachine.m_currentStateIndex;
		if ( !ReserveGroups( *cast->m_game, cast->m_source, cast->m_actions, cast->m_reservation, m_lastError ) )
		{
			return false;
		}
		cast->m_runtimes.reserve( cast->m_actions.size() );
		for ( std::size_t row = 0; row < cast->m_actions.size(); ++row )
		{
			AbilityActionDefinition const& action = cast->m_actions [ row ];
			auto runtime = action.m_descriptor->CreateRuntime( action.m_definition, m_lastError );
			if ( !runtime )
			{
				m_lastError = "Action #" + std::to_string( row + 1 ) + ": " + m_lastError;
				return false;
			}
			cast->m_runtimes.push_back( std::move( runtime ) );
		}
		for ( std::size_t row = 0; row < cast->m_runtimes.size(); ++row )
		{
			AbilityBehaviorContext context = MakeContext( cast );
			if ( !cast->m_runtimes [ row ]->Prepare( context, m_lastError ) )
			{
				m_lastError = "Action #" + std::to_string( row + 1 ) + ": " + ( m_lastError.empty() ? "Behavior preparation failed." : m_lastError );
				return false;
			}
			if ( generation != m_generation || m_destroying )
			{
				m_lastError = "Configured activation was canceled during preparation.";
				return false;
			}
		}
		Actor* preparedSource = cast->m_game->GetActorByHandle( cast->m_source );
		SkeletalMeshComponent const* preparedMesh = preparedSource == source ? FindOwnedMesh( preparedSource ) : nullptr;
		if ( !preparedMesh || preparedMesh->m_animator != cast->m_animator || m_ownerASC != cast->m_sourceASC
			|| m_ownerASC->GetOwner() != source || source->GetAbilitySystemComponent() != m_ownerASC )
		{
			m_lastError = "Configured ability lost ownership of its source Animator during preparation.";
			return false;
		}
		if ( !GameplayAbility::ActivateAbility() )
		{
			return false;
		}
		cast->m_current = true;
		m_cast = cast;
		m_nextTarget = ActorHandle::INVALID;
		std::weak_ptr< CallbackGate > gate = m_callbackGate;
		std::weak_ptr< CastState > weakCast = cast;
		for ( auto const& event : cast->m_animation.m_eventTimes )
		{
			cast->m_buckets [ event.second ].m_events.push_back( event.first );
		}
		for ( std::size_t row = 0; row < cast->m_animation.m_behaviorTimelines.size(); ++row )
		{
			for ( auto const& point : cast->m_animation.m_behaviorTimelines [ row ] )
			{
				cast->m_buckets [ point.m_animationSeconds ].m_points.emplace_back( row, point.m_token );
			}
		}
		cast->m_nextBucket = cast->m_buckets.begin();
		double const end = cast->m_animation.m_eventTimes.at( "AnimEnd" );
		AnimLayerPlaybackRequest layerRequest;
		if ( cast->m_animation.m_independentPlayback )
		{
			layerRequest = ConfiguredAbilityAnimation::MakeLayerPlaybackRequest( *cast->m_animator, cast->m_movement, cast->m_animation );
			layerRequest.m_playbackRate = cast->m_animationPlaybackRate;
			cast->m_hasRotationReference = !layerRequest.m_rotationReferenceSequenceId.empty();
			if ( cast->m_hasRotationReference )
			{
				layerRequest.m_rotationReferenceWeight = GetMovementCastRotationReferenceWeight(
					*source, cast->m_movement, cast->m_animation.m_sequenceId );
			}
			layerRequest.m_timedCallbacks.reserve( cast->m_buckets.size() );
		}
		else
		{
			cast->m_timedHandles.reserve( cast->m_buckets.size() );
		}
		for ( auto const& bucket : cast->m_buckets )
		{
			double const time = bucket.first;
			if ( time <= 0.0 || time >= end )
			{
				continue;
			}
			AnimNotifyCallback callback = [ gate, weakCast, time ] ()
				{
					auto callbackGate = gate.lock();
					auto current = weakCast.lock();
					if ( callbackGate && callbackGate->m_owner && callbackGate->m_owner->IsCurrentCast( current ) && !current->m_animationFinished )
					{
						auto* owner = callbackGate->m_owner;
						std::string error;
						if ( !owner->CheckCast( current, error ) )
						{
							owner->FailCast( current, error );
						}
						else if ( current->m_animationStarted )
						{
							owner->DispatchThrough( current, time );
						}
					}
				};
			if ( cast->m_animation.m_independentPlayback )
			{
				layerRequest.m_timedCallbacks.push_back( { static_cast< float >( time ), std::move( callback ) } );
				continue;
			}
			AnimTimedNotifyHandle const handle = cast->m_animator->BindTimedNotify( cast->m_animation.m_sequenceId, static_cast< float >( time ), std::move( callback ) );
			if ( handle == 0 )
			{
				FailCast( cast, "Failed to register a behavior animation time." );
				return false;
			}
			cast->m_timedHandles.push_back( handle );
		}
		if ( !cast->m_animation.m_independentPlayback )
		{
			cast->m_playbackRateHandle = cast->m_animator->BindStatePlaybackRate( cast->m_animation.m_stateIndex, cast->m_animationPlaybackRate );
			if ( cast->m_playbackRateHandle == 0 )
			{
				FailCast( cast, "Failed to bind the configured animation playback rate." );
				return false;
			}
		}
		GameplayTask_PlayAnimationAndWait& animationTask = cast->m_animation.m_independentPlayback
			? m_ownerASC->CreateGameplayTask< GameplayTask_PlayAnimationAndWait >( *this, *cast->m_animator, std::move( layerRequest ) )
			: m_ownerASC->CreateGameplayTask< GameplayTask_PlayAnimationAndWait >( *this, *cast->m_animator, cast->m_animation.m_trigger, "AnimEnd" );
		GameplayTaskFinishedCallback finished = [ gate, weakCast ] ( GameplayTaskEndReason reason )
			{
				auto callbackGate = gate.lock();
				auto current = weakCast.lock();
				if ( callbackGate && callbackGate->m_owner && callbackGate->m_owner->IsCurrentCast( current ) )
				{
					callbackGate->m_owner->AnimationFinished( current, reason );
				}
			};
		animationTask.OnFinished( std::move( finished ) );
		animationTask.Activate();
		if ( !IsCurrentCast( cast ) )
		{
			return false;
		}
		if ( cast->m_animation.m_independentPlayback )
		{
			cast->m_layerPlayback = animationTask.GetLayerPlaybackHandle();
			cast->m_animationStarted = cast->m_layerPlayback != 0;
			if ( !cast->m_animationStarted )
			{
				FailCast( cast, "Failed to start the configured independent animation." );
				return false;
			}
		}
		DispatchThrough( cast, 0.0 );
		bool const succeeded = IsCurrentCast( cast ) || cast->m_stopReason == AbilityBehaviorStopReason::Completed;
		if ( succeeded )
		{
			m_lastActivationPlaybackRate = cast->m_animationPlaybackRate;
		}
		return succeeded;
	}
	catch ( std::exception const& )
	{
		if ( IsCurrentCast( cast ) )
		{
			CleanupCast( AbilityBehaviorStopReason::Failed, true );
		}
		throw;
	}
}

bool GameplayAbility_Configured::SendSignal( Cast const& cast, AbilityBehaviorSignal const& signal, std::size_t row )
{
	if ( !IsCurrentCast( cast ) )
	{
		return false;
	}
	std::string error;
	if ( !CheckCast( cast, error ) )
	{
		FailCast( cast, error );
		return false;
	}
	try
	{
		AbilityBehaviorContext context = MakeContext( cast );
		bool const handled = cast->m_runtimes [ row ]->Handle( signal, context, error );
		if ( !IsCurrentCast( cast ) )
		{
			return false;
		}
		if ( !handled )
		{
			FailCast( cast, "Action #" + std::to_string( row + 1 ) + ": " + ( error.empty() ? "Behavior dispatch failed." : error ) );
			return false;
		}
		if ( !CheckCast( cast, error ) )
		{
			FailCast( cast, error );
			return false;
		}
		return true;
	}
	catch ( std::exception const& )
	{
		if ( IsCurrentCast( cast ) )
		{
			CleanupCast( AbilityBehaviorStopReason::Failed, true );
		}
		throw;
	}
}

bool GameplayAbility_Configured::Broadcast( Cast const& cast, AbilityBehaviorSignal const& signal )
{
	for ( std::size_t row = 0; row < cast->m_runtimes.size(); ++row )
	{
		if ( !SendSignal( cast, signal, row ) )
		{
			return false;
		}
	}
	return IsCurrentCast( cast );
}

bool GameplayAbility_Configured::AdvanceActions( Cast const& cast, double animationSeconds )
{
	if ( animationSeconds <= cast->m_lastAdvance )
	{
		return IsCurrentCast( cast );
	}
	cast->m_lastAdvance = animationSeconds;
	AbilityBehaviorSignal signal;
	signal.m_type = AbilityBehaviorSignalType::Advance;
	signal.m_animationSeconds = animationSeconds;
	return Broadcast( cast, signal );
}

bool GameplayAbility_Configured::FinishIfReady( Cast const& cast )
{
	if ( !IsCurrentCast( cast ) )
	{
		return true;
	}
	bool const reachedEnd = cast->m_animationFinished && cast->m_nextBucket == cast->m_buckets.end();
	if ( reachedEnd || std::any_of( cast->m_runtimes.begin(), cast->m_runtimes.end(), [] ( auto const& runtime ) { return runtime->RequestsCompletion(); } ) )
	{
		for ( auto const& runtime : cast->m_runtimes )
		{
			if ( runtime->GetPendingWorkTime().has_value() )
			{
				return false;
			}
		}
		EndAbility();
		return true;
	}
	return false;
}

void GameplayAbility_Configured::DispatchThrough( Cast const& cast, double seconds )
{
	cast->m_dispatchThrough = std::max( cast->m_dispatchThrough, seconds );
	if ( cast->m_processingDispatches )
	{
		return;
	}
	BoolScope processing( cast->m_processingDispatches );
	double const end = cast->m_animation.m_eventTimes.at( "AnimEnd" );
	while ( IsCurrentCast( cast ) && cast->m_nextBucket != cast->m_buckets.end() )
	{
		auto const& bucket = *cast->m_nextBucket;
		if ( bucket.first > cast->m_dispatchThrough || ( bucket.first >= end && !cast->m_animationFinished ) )
		{
			break;
		}
		++cast->m_nextBucket;
		if ( !AdvanceActions( cast, bucket.first ) )
		{
			return;
		}
		AbilityBehaviorSignal signal;
		signal.m_animationSeconds = bucket.first;
		for ( bool execute : { false, true } )
		{
			signal.m_type = execute ? AbilityBehaviorSignalType::ExecuteEvent : AbilityBehaviorSignalType::PrepareEvent;
			for ( auto const& name : bucket.second.m_events )
			{
				signal.m_eventName = name;
				if ( !Broadcast( cast, signal ) )
				{
					return;
				}
			}
			signal.m_eventName.clear();
			signal.m_type = execute ? AbilityBehaviorSignalType::ExecuteTimedEvent : AbilityBehaviorSignalType::PrepareTimedEvent;
			for ( auto const& point : bucket.second.m_points )
			{
				signal.m_token = point.second;
				if ( !SendSignal( cast, signal, point.first ) )
				{
					return;
				}
			}
		}
		if ( FinishIfReady( cast ) )
		{
			return;
		}
	}
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Configured::AnimationFinished( Cast const& cast, GameplayTaskEndReason reason )
{
	if ( !IsCurrentCast( cast ) )
	{
		return;
	}
	std::string error;
	bool const independent = cast->m_animation.m_independentPlayback;
	if ( reason != GameplayTaskEndReason::Succeeded || !CheckCast( cast, error, independent )
		|| ( !independent && cast->m_animator->m_stateMachine.m_currentStateIndex != cast->m_animation.m_stateIndex ) )
	{
		FailCast( cast, error.empty() ? "Configured animation was interrupted or failed." : error );
		return;
	}
	if ( !cast->m_game->m_clock )
	{
		FailCast( cast, "Configured ability lost its game clock." );
		return;
	}
	cast->m_elapsed = cast->m_animation.m_eventTimes.at( "AnimEnd" );
	cast->m_lastClockFrame = cast->m_game->m_clock->GetFrameCount();
	cast->m_animationFinished = true;
	cast->UnbindAnimationBindings();
	DispatchThrough( cast, cast->m_elapsed );
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Configured::UpdateAbility()
{
	Cast cast = m_cast;
	if ( !IsCurrentCast( cast ) )
	{
		return;
	}
	std::string error;
	if ( !CheckCast( cast, error ) )
	{
		FailCast( cast, error );
		return;
	}
	if ( cast->m_processingDispatches )
	{
		return;
	}
	double seconds = 0.0;
	if ( cast->m_animationFinished )
	{
		Clock const* clock = cast->m_game->m_clock;
		if ( !clock || !std::isfinite( clock->GetDeltaSeconds() ) )
		{
			FailCast( cast, "Configured ability lost its game clock or received an invalid delta." );
			return;
		}
		if ( cast->m_lastClockFrame != clock->GetFrameCount() )
		{
			cast->m_lastClockFrame = clock->GetFrameCount();
			double const animationDelta = std::max( 0.0, clock->GetDeltaSeconds() ) * cast->m_animationPlaybackRate;
			cast->m_elapsed = std::min( cast->m_animation.m_executionEndSeconds, cast->m_elapsed + animationDelta );
		}
		seconds = cast->m_elapsed;
	}
	else if ( cast->m_animationStarted )
	{
		if ( cast->m_hasRotationReference )
		{
			float const weight = GetMovementCastRotationReferenceWeight(
				*cast->m_sourceASC->GetOwner(), cast->m_movement, cast->m_animation.m_sequenceId );
			if ( !cast->m_animator->SetLayerRotationReferenceWeight( cast->m_layerPlayback, weight ) )
			{
				FailCast( cast, "Failed to update the configured animation's rotation reference weight." );
				return;
			}
		}
		seconds = cast->m_animation.m_independentPlayback
			? cast->m_animator->GetLayerPlaybackTime( cast->m_layerPlayback )
			: cast->m_animator->m_stateMachine.m_currentStateTime;
		if ( !std::isfinite( seconds ) || seconds < 0.0 )
		{
			FailCast( cast, "Configured animation reported an invalid state time." );
			return;
		}
		if ( !cast->m_animation.m_independentPlayback && seconds >= cast->m_animation.m_eventTimes.at( "AnimEnd" ) )
		{
			FailCast( cast, "Configured animation reached AnimEnd without task success." );
			return;
		}
	}
	DispatchThrough( cast, seconds );
	if ( !IsCurrentCast( cast ) )
	{
		return;
	}
	seconds = std::max( seconds, cast->m_lastAdvance );
	{
		BoolScope processing( cast->m_processingDispatches );
		AbilityBehaviorSignal signal;
		signal.m_type = AbilityBehaviorSignalType::Update;
		signal.m_animationSeconds = seconds;
		if ( !Broadcast( cast, signal ) || !AdvanceActions( cast, seconds ) || FinishIfReady( cast ) )
		{
			return;
		}
	}
	DispatchThrough( cast, seconds );
}

std::function< void() > GameplayAbility_Configured::MakeAfterMovementUpdate() const
{
	Cast const cast = m_cast;
	if ( !IsCurrentCast( cast ) )
	{
		return {};
	}
	std::weak_ptr< CallbackGate > gate = m_callbackGate;
	std::weak_ptr< CastState > weakCast = cast;
	return [ gate, weakCast ] ()
		{
			auto callbackGate = gate.lock();
			auto current = weakCast.lock();
			if ( callbackGate && callbackGate->m_owner && current )
			{
				callbackGate->m_owner->UpdateAfterMovement( current );
			}
		};
}

void GameplayAbility_Configured::UpdateAfterMovement( Cast const& cast )
{
	if ( !IsCurrentCast( cast ) || cast->m_processingDispatches )
	{
		return;
	}
	std::string error;
	if ( !CheckCast( cast, error ) )
	{
		FailCast( cast, error );
		return;
	}
	BoolScope processing( cast->m_processingDispatches );
	struct PendingRow
	{
		std::size_t m_row;
		double m_executeTime;

		bool operator<( PendingRow const& other ) const noexcept
		{
			return m_executeTime < other.m_executeTime;
		}
	};

	std::vector< std::size_t > nonpendingRows;
	std::vector< PendingRow > pendingRows;
	nonpendingRows.reserve( cast->m_runtimes.size() );
	for ( std::size_t row = 0; row < cast->m_runtimes.size(); ++row )
	{
		std::optional< double > const executeTime = cast->m_runtimes [ row ]->GetPendingWorkTime();
		if ( !executeTime.has_value() )
		{
			nonpendingRows.push_back( row );
			continue;
		}
		if ( !std::isfinite( *executeTime ) || *executeTime < 0.0 )
		{
			FailCast( cast, "Action #" + std::to_string( row + 1 ) + ": Pending behavior work time must be finite and nonnegative." );
			return;
		}
		pendingRows.push_back( { row, *executeTime } );
	}

	AbilityBehaviorSignal signal;
	signal.m_type = AbilityBehaviorSignalType::AfterMovement;
	signal.m_animationSeconds = std::max( 0.0, cast->m_lastAdvance );
	for ( std::size_t row : nonpendingRows )
	{
		if ( !SendSignal( cast, signal, row ) )
		{
			return;
		}
	}

	std::stable_sort( pendingRows.begin(), pendingRows.end() );
	for ( PendingRow const& pending : pendingRows )
	{
		signal.m_animationSeconds = pending.m_executeTime;
		if ( !SendSignal( cast, signal, pending.m_row ) )
		{
			return;
		}
	}
	FinishIfReady( cast );
}

void GameplayAbility_Configured::DebugRender() const
{
	Cast cast = m_cast;
	Character* source = GetLiveSource( cast );
	if ( !source )
	{
		return;
	}
	SkeletalMeshComponent* mesh = FindOwnedMesh( source );
	if ( !mesh || mesh->m_animator != cast->m_animator )
	{
		return;
	}
	AbilityBehaviorContext context = MakeContext( cast );
	for ( auto const& runtime : cast->m_runtimes )
	{
		if ( !IsCurrentCast( cast ) )
		{
			return;
		}
		runtime->DebugRender( context );
	}
}

void GameplayAbility_Configured::CollectWarnings( std::vector< AbilityWarning >& warnings ) const
{
	Cast const cast = m_cast;
	Character const* source = GetLiveSource( cast );
	SkeletalMeshComponent const* mesh = FindOwnedMesh( source );
	if ( !mesh || !cast->m_animator || mesh->m_animator != cast->m_animator )
	{
		return;
	}

	AbilityBehaviorContext const context = MakeContext( cast );
	for ( auto const& runtime : cast->m_runtimes )
	{
		if ( !IsCurrentCast( cast ) )
		{
			return;
		}
		runtime->CollectWarnings( context, warnings );
	}
}

//-----------------------------------------------------------------------------------------------
void GameplayAbility_Configured::CleanupCast( AbilityBehaviorStopReason reason, bool stopAnimation )
{
	++m_generation;
	Cast cast = m_cast;
	if ( cast )
	{
		m_retiringCasts.push_back( cast );
		cast->m_current = false;
		cast->m_stopReason = reason;
		m_cast.reset();
		Actor* actor = cast->m_game ? cast->m_game->GetActorByHandle( cast->m_source ) : nullptr;
		SkeletalMeshComponent* mesh = FindOwnedMesh( actor );
		if ( mesh && mesh->m_animator == cast->m_animator )
		{
			cast->UnbindAnimationBindings();
			if ( !cast->m_animation.m_independentPlayback && !cast->m_animationFinished )
			{
				for ( AnimationParameter& parameter : cast->m_animator->m_parameters )
				{
					if ( parameter.m_name == cast->m_animation.m_trigger && parameter.m_type == AnimationParameterType::Trigger )
					{
						parameter.m_value.m_boolValue = false;
						break;
					}
				}
			}
			AnimationGraphDefinition const* graph = cast->m_animator->m_stateMachine.m_graphDef;
			if ( !cast->m_animation.m_independentPlayback && stopAnimation && !cast->m_animationFinished && graph && cast->m_animator->m_stateMachine.m_currentStateIndex == cast->m_animation.m_stateIndex && cast->m_previousState >= 0 && cast->m_previousState < static_cast< int >( graph->m_animationStateDefs.size() ) )
			{
				cast->m_animator->m_stateMachine.ChangeState( cast->m_previousState );
			}
		}
	}
	if ( reason == AbilityBehaviorStopReason::Completed )
	{
		GameplayAbility::EndAbility();
	}
	else
	{
		GameplayAbility::CancelAbility();
	}
	if ( cast )
	{
		cast->StopRuntimes();
	}
}

void GameplayAbility_Configured::FailCast( Cast const& cast, std::string const& error )
{
	if ( IsCurrentCast( cast ) )
	{
		m_lastError = error;
		CleanupCast( AbilityBehaviorStopReason::Failed, true );
	}
}

void GameplayAbility_Configured::EndAbility()
{
	CleanupCast( AbilityBehaviorStopReason::Completed, false );
}

void GameplayAbility_Configured::CancelAbility()
{
	CleanupCast( AbilityBehaviorStopReason::Canceled, true );
}
