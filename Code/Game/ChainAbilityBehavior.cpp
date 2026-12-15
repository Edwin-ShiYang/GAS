#include "Game/ChainAbilityBehavior.hpp"

#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/Character.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "Game/Game.hpp"
#include "Game/GameHitResponse.hpp"
#include "Game/GameTargeting.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "Engine/Math/Mat44.hpp"

#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

static constexpr AbilityTriggerSlot CHAIN_EXECUTE_SLOT { "execute", "Chain", AbilityTriggerMode::AnimationEvent, "SpawnProjectile", 0.5f };
static constexpr std::uint32_t CHAIN_EXECUTE_TOKEN = 0;
static constexpr float CHAIN_DEFAULT_RANGE = 8.f;
static constexpr float CHAIN_DEFAULT_JUMP_DISTANCE = 3.f;
static constexpr int CHAIN_DEFAULT_MAX_TARGETS = 3;

static AbilityBehaviorField ChainMakeDistanceField( char const* id, char const* label, float defaultValue )
{
	AbilityBehaviorField field;
	field.m_id = id;
	field.m_label = label;
	field.m_type = AbilityBehaviorFieldType::Float;
	field.m_xmlAttribute = id;
	field.m_required = false;
	field.m_defaultValue = defaultValue;
	field.m_minValue = static_cast< double >( std::numeric_limits< float >::denorm_min() );
	field.m_maxValue = 100.0;
	field.m_unit = "m";
	return field;
}

static std::vector< AbilityBehaviorField > ChainBuildFields()
{
	std::vector< AbilityBehaviorField > fields;
	AbilityTriggers::AppendFields( fields, CHAIN_EXECUTE_SLOT );
	fields.push_back( ChainMakeDistanceField( "range", "Initial range", CHAIN_DEFAULT_RANGE ) );
	fields.push_back( ChainMakeDistanceField( "jumpDistance", "Jump distance", CHAIN_DEFAULT_JUMP_DISTANCE ) );

	AbilityBehaviorField maxTargets;
	maxTargets.m_id = "maxTargets";
	maxTargets.m_label = "Total targets";
	maxTargets.m_type = AbilityBehaviorFieldType::Int;
	maxTargets.m_xmlAttribute = "maxTargets";
	maxTargets.m_required = false;
	maxTargets.m_defaultValue = CHAIN_DEFAULT_MAX_TARGETS;
	maxTargets.m_minValue = 1.0;
	maxTargets.m_maxValue = 32.0;
	fields.push_back( std::move( maxTargets ) );

	AbilityBehaviorField effect;
	effect.m_id = "effectId";
	effect.m_label = "Hit effect";
	effect.m_type = AbilityBehaviorFieldType::Text;
	effect.m_xmlAttribute = "effectId";
	effect.m_choiceSource = AbilityBehaviorChoices::Effects;

	AbilityBehaviorField onHit;
	onHit.m_id = "onHit";
	onHit.m_label = "Hit effects";
	onHit.m_type = AbilityBehaviorFieldType::Collection;
	onHit.m_xmlElementPath = { "OnHit" };
	onHit.m_entryElement = "ApplyEffect";
	onHit.m_entryLabelFieldId = "effectId";
	onHit.m_minEntries = 1;
	onHit.m_children.push_back( std::move( effect ) );
	fields.push_back( std::move( onHit ) );

	AbilityBehaviorField cue;
	cue.m_id = "cueTag";
	cue.m_label = "Link cue";
	cue.m_type = AbilityBehaviorFieldType::Text;
	cue.m_xmlAttribute = "cueTag";
	cue.m_required = false;
	cue.m_allowEmpty = true;
	cue.m_defaultValue = std::string();
	cue.m_choiceSource = AbilityBehaviorChoices::GameplayCues;
	fields.push_back( std::move( cue ) );
	GameHitResponse::AppendKnockbackFields( fields );
	return fields;
}

static bool ChainResolveCue( std::string const& name, GameplayTag& tag, std::string& error )
{
	if ( name.empty() )
	{
		return true;
	}
	tag = GameplayTagManager::Get().RequestTag( name );
	GameplayCueManager const& cues = GameplayCueManager::Get();
	auto const cue = cues.m_staticCues.find( tag );
	if ( name.compare( 0, 12, "GameplayCue." ) != 0 || !tag.IsValid() || cue == cues.m_staticCues.end() || !cue->second || cues.m_actorCueFactories.find( tag ) != cues.m_actorCueFactories.end() )
	{
		error = "Chain cueTag requires a registered static cue: " + name;
		return false;
	}
	return true;
}

static bool ChainIsLoadedEffect( GameplayEffectDefinition const* effect )
{
	auto const& effects = GameplayEffectDefinition::s_definitions;
	return effect && std::find( effects.begin(), effects.end(), effect ) != effects.end();
}

template< typename Number >
static void ChainReadValidatedNumber( tinyxml2::XMLElement const& element, char const* attribute, Number& value )
{
	if ( char const* text = element.Attribute( attribute ) )
	{
		std::istringstream input( text );
		input.imbue( std::locale::classic() );
		input >> value;
	}
}

class ChainBehaviorDefinition final : public AbilityBehaviorDefinition
{
public:
	bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override;
	bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override;
	bool ValidateResources( std::string& error ) const override;
	bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override;
	void CollectAnimationEvents( std::vector< std::string >& events ) const override;
	AbilityBehaviorTimelineDescription DescribeTimeline() const override;
	bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const override;
	bool RequiresTarget() const noexcept override { return true; }
	std::optional< AbilityBehaviorApproach > GetApproach() const override { return AbilityBehaviorApproach { m_range, 360.f }; }

	AbilityTrigger m_execute { CHAIN_EXECUTE_SLOT.m_defaultMode, CHAIN_EXECUTE_SLOT.m_defaultEvent, CHAIN_EXECUTE_SLOT.m_defaultTime };
	float m_range = CHAIN_DEFAULT_RANGE;
	float m_jumpDistance = CHAIN_DEFAULT_JUMP_DISTANCE;
	int m_maxTargets = CHAIN_DEFAULT_MAX_TARGETS;
	std::vector< GameplayEffectDefinition const* > m_onHit;
	std::string m_cueTag;
	KnockbackSettings m_knockback;
};

bool ChainBehaviorDefinition::ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
{
	AbilityTrigger execute;
	if ( !AbilityTriggers::Read( element, CHAIN_EXECUTE_SLOT, execute, error ) )
	{
		return false;
	}

	tinyxml2::XMLElement const* onHit = element.FirstChildElement();
	if ( !onHit || std::string_view( onHit->Name() ) != "OnHit" || onHit->NextSiblingElement() )
	{
		error = "Chain requires exactly one OnHit child.";
		return false;
	}
	for ( tinyxml2::XMLNode const* node = onHit->FirstChild(); node; node = node->NextSibling() )
	{
		if ( node->ToComment() )
		{
			continue;
		}
		tinyxml2::XMLElement const* entry = node->ToElement();
		if ( !entry || std::string_view( entry->Name() ) != "ApplyEffect" || entry->FirstChildElement() || entry->GetText() )
		{
			error = "Chain.OnHit accepts ApplyEffect entries with no element or text content.";
			return false;
		}
		char const* id = entry->Attribute( "effectId" );
		if ( !id || std::string_view( id ).find_first_not_of( " \t\r\n" ) == std::string_view::npos )
		{
			error = "Chain.OnHit.ApplyEffect requires a non-empty effectId.";
			return false;
		}
	}
	KnockbackSettings knockback;
	return GameHitResponse::ReadKnockbackSettings( element, knockback, error );
}

bool ChainBehaviorDefinition::ReadFromXml( tinyxml2::XMLElement const& element, std::string& error )
{
	ChainBehaviorDefinition candidate;
	if ( !AbilityTriggers::Read( element, CHAIN_EXECUTE_SLOT, candidate.m_execute, error ) || !GameHitResponse::ReadKnockbackSettings( element, candidate.m_knockback, error ) )
	{
		return false;
	}
	ChainReadValidatedNumber( element, "range", candidate.m_range );
	ChainReadValidatedNumber( element, "jumpDistance", candidate.m_jumpDistance );
	ChainReadValidatedNumber( element, "maxTargets", candidate.m_maxTargets );
	if ( char const* name = element.Attribute( "cueTag" ) )
	{
		candidate.m_cueTag = name;
	}
	for ( auto const* entry = element.FirstChildElement( "OnHit" )->FirstChildElement(); entry; entry = entry->NextSiblingElement() )
	{
		char const* id = entry->Attribute( "effectId" );
		GameplayEffectDefinition const* effect = GameplayEffectDefinition::GetDefinitionByName( id );
		if ( !effect )
		{
			error = std::string( "Unknown Chain.OnHit effect: " ) + id;
			return false;
		}
		candidate.m_onHit.push_back( effect );
	}
	*this = std::move( candidate );
	return true;
}

bool ChainBehaviorDefinition::ValidateResources( std::string& error ) const
{
	error.clear();
	if ( !GameHitResponse::ValidateKnockbackSettings( m_knockback, error ) )
	{
		return false;
	}
	for ( GameplayEffectDefinition const* effect : m_onHit )
	{
		if ( !ChainIsLoadedEffect( effect ) )
		{
			error = "Chain.OnHit references an effect that is no longer loaded.";
			return false;
		}
	}
	GameplayTag tag;
	return ChainResolveCue( m_cueTag, tag, error );
}

bool ChainBehaviorDefinition::IsEquivalent( AbilityBehaviorDefinition const& other ) const
{
	auto const* chain = dynamic_cast< ChainBehaviorDefinition const* >( &other );
	return chain && m_execute == chain->m_execute && m_range == chain->m_range && m_jumpDistance == chain->m_jumpDistance
		&& m_maxTargets == chain->m_maxTargets && m_onHit == chain->m_onHit && m_cueTag == chain->m_cueTag && m_knockback == chain->m_knockback;
}

void ChainBehaviorDefinition::CollectAnimationEvents( std::vector< std::string >& events ) const
{
	AbilityTriggers::CollectEvents( m_execute, events );
}

AbilityBehaviorTimelineDescription ChainBehaviorDefinition::DescribeTimeline() const
{
	AbilityBehaviorTimelineDescription description;
	description.m_markers.push_back( AbilityTriggers::DescribeMarker( CHAIN_EXECUTE_SLOT, m_execute, CHAIN_EXECUTE_TOKEN ) );
	return description;
}

bool ChainBehaviorDefinition::BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const
{
	double seconds = 0.0;
	return AbilityTriggers::AppendPoint( m_execute, animation, CHAIN_EXECUTE_TOKEN, timedEvents, seconds, error );
}

static bool ChainIsFinite( Vec3 const& position )
{
	return std::isfinite( position.x ) && std::isfinite( position.y ) && std::isfinite( position.z );
}

static double ChainDistanceSquaredXY( Vec3 const& first, Vec3 const& second )
{
	double const dx = static_cast< double >( first.x ) - second.x;
	double const dy = static_cast< double >( first.y ) - second.y;
	return dx * dx + dy * dy;
}

static bool ChainIsInRange( Vec3 const& first, Vec3 const& second, float range )
{
	return ChainDistanceSquaredXY( first, second ) <= static_cast< double >( range ) * range;
}

static Character* ChainResolveLivingCharacter( Game& game, ActorHandle const& handle )
{
	auto* character = dynamic_cast< Character* >( game.GetActorByHandle( handle ) );
	if ( !character || character->m_game != &game || character->IsDead() || !ChainIsFinite( character->m_position ) )
	{
		return nullptr;
	}
	AbilitySystemComponent const* asc = character->GetAbilitySystemComponent();
	GameplayTag const dead = GameplayTagManager::Get().RequestTag( "State.Dead" );
	if ( !asc || asc->GetOwner() != character || !asc->m_attributeSet || ( dead.IsValid() && asc->HasTag( dead ) ) )
	{
		return nullptr;
	}
	float const health = asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) && health > 0.f ? character : nullptr;
}

static Character* ChainResolveEnemy( Game& game, Character const& source, ActorHandle const& handle )
{
	Character* target = ChainResolveLivingCharacter( game, handle );
	return target && GameTargeting::AreEnemies( source, *target ) ? target : nullptr;
}

static Character* ChainFindNearestEnemy( Game& game, Character const& source, Vec3 const& previousHit, float jumpDistance, std::vector< ActorHandle > const& seen )
{
	Character* nearest = nullptr;
	double nearestDistance = static_cast< double >( jumpDistance ) * jumpDistance;
	for ( Actor const* actor : game.m_actors )
	{
		if ( !actor || std::find( seen.begin(), seen.end(), actor->m_handle ) != seen.end() )
		{
			continue;
		}
		Character* target = ChainResolveEnemy( game, source, actor->m_handle );
		if ( !target )
		{
			continue;
		}
		double const distance = ChainDistanceSquaredXY( previousHit, target->m_position );
		if ( distance <= nearestDistance && ( !nearest || distance < nearestDistance ) )
		{
			nearest = target;
			nearestDistance = distance;
		}
	}
	return nearest;
}

class ChainBehaviorRuntime final : public AbilityBehaviorRuntime
{
public:
	explicit ChainBehaviorRuntime( std::shared_ptr< ChainBehaviorDefinition const > definition ) : AbilityBehaviorRuntime( std::move( definition ) ) {}
	bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override;
	bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override;
	void Stop( AbilityBehaviorStopReason ) noexcept override { m_stopped = true; }
	bool IsRecoveryReady() const noexcept override { return m_finished; }

private:
	ChainBehaviorDefinition const& GetChainDefinition() const;
	Character* ResolveCurrentSource( AbilityBehaviorContext const& context ) const;
	bool ExecuteChain( AbilityBehaviorContext const& context, std::string& error ) const;

	AbilitySystemComponent const* m_sourceASC = nullptr;
	ActorHandle m_source = ActorHandle::INVALID;
	ActorHandle m_firstTarget = ActorHandle::INVALID;
	bool m_stopped = false;
	bool m_dispatched = false;
	bool m_finished = false;
};

ChainBehaviorDefinition const& ChainBehaviorRuntime::GetChainDefinition() const
{
	return static_cast< ChainBehaviorDefinition const& >( *GetDefinition() );
}

bool ChainBehaviorRuntime::Prepare( AbilityBehaviorContext const& context, std::string& error )
{
	error.clear();
	if ( m_source.IsValid() || m_stopped )
	{
		error = "Each Chain runtime can prepare only one cast.";
		return false;
	}
	Character* source = ChainResolveLivingCharacter( context.m_game, context.m_source );
	if ( !context.m_isCurrentCast || !source || context.m_ability.m_ownerASC != source->GetAbilitySystemComponent() )
	{
		error = "Chain requires a living source that owns the cast.";
		return false;
	}
	ChainBehaviorDefinition const& definition = GetChainDefinition();
	Character* target = ChainResolveEnemy( context.m_game, *source, context.m_target );
	if ( !target || !ChainIsInRange( source->m_position, target->m_position, definition.m_range ) )
	{
		error = "Chain requires a living enemy within the initial range.";
		return false;
	}
	std::vector< AbilityBehaviorTimedEvent > timeline;
	if ( !definition.BuildTimeline( context.m_animation, timeline, error ) || !definition.ValidateResources( error ) )
	{
		return false;
	}
	m_sourceASC = source->GetAbilitySystemComponent();
	m_source = context.m_source;
	m_firstTarget = context.m_target;
	return true;
}

Character* ChainBehaviorRuntime::ResolveCurrentSource( AbilityBehaviorContext const& context ) const
{
	if ( m_stopped || m_source != context.m_source || !context.m_isCurrentCast || !context.m_isCurrentCast() )
	{
		return nullptr;
	}
	Character* source = ChainResolveLivingCharacter( context.m_game, m_source );
	if ( !source || source->GetAbilitySystemComponent() != m_sourceASC || context.m_ability.m_ownerASC != m_sourceASC || !context.m_ability.m_isActive )
	{
		return nullptr;
	}
	return source;
}

bool ChainBehaviorRuntime::Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error )
{
	error.clear();
	if ( m_stopped || m_dispatched || !AbilityTriggers::IsExecute( signal, CHAIN_EXECUTE_TOKEN ) )
	{
		return true;
	}
	if ( !m_source.IsValid() )
	{
		error = "Chain must be prepared before execution.";
		return false;
	}
	m_dispatched = true;
	bool const handled = ExecuteChain( context, error );
	m_finished = handled && ResolveCurrentSource( context );
	return handled;
}

bool ChainBehaviorRuntime::ExecuteChain( AbilityBehaviorContext const& context, std::string& error ) const
{
	ChainBehaviorDefinition const& definition = GetChainDefinition();
	std::vector< ActorHandle > seen;
	seen.reserve( definition.m_maxTargets );
	Vec3 previousHit;
	for ( int hop = 0; hop < definition.m_maxTargets; ++hop )
	{
		GameHitResponseContext hitResponse { context.m_game, m_source };
		{
			Character* source = ResolveCurrentSource( context );
			if ( !source )
			{
				return true;
			}

			Character* target = hop == 0
				? ChainResolveEnemy( context.m_game, *source, m_firstTarget )
				: ChainFindNearestEnemy( context.m_game, *source, previousHit, definition.m_jumpDistance, seen );
			if ( !target || ( hop == 0 && !ChainIsInRange( source->m_position, target->m_position, definition.m_range ) ) )
			{
				return true;
			}

			hitResponse.m_origin = hop == 0
				? source->Actor::GetModelToWorldTransform().TransformPosition3D( source->m_projectileSpawnPoint.m_position )
				: previousHit + Vec3( 0.f, 0.f, 1.f );
			previousHit = target->m_position;
			hitResponse.m_direction = previousHit - hitResponse.m_origin;
			hitResponse.m_target = target->m_handle;
			seen.push_back( hitResponse.m_target );

			if ( !definition.m_cueTag.empty() )
			{
				GameplayTag cue;
				if ( !ChainResolveCue( definition.m_cueTag, cue, error ) )
				{
					return false;
				}
				GameplayCueParameters params;
				params.m_instigator = source;
				params.m_sourceObject = source;
				params.m_location = hitResponse.m_origin;
				params.m_magnitude = 1.f;
				target->GetAbilitySystemComponent()->ExecuteGameplayCue( cue, params );
			}
		}

		for ( GameplayEffectDefinition const* effect : definition.m_onHit )
		{
			Character* source = ResolveCurrentSource( context );
			if ( !source )
			{
				return true;
			}
			Character* target = ChainResolveEnemy( context.m_game, *source, hitResponse.m_target );
			if ( !target )
			{
				break;
			}
			if ( !ChainIsLoadedEffect( effect ) )
			{
				error = "Chain.OnHit references an effect removed during execution.";
				return false;
			}
			source->GetAbilitySystemComponent()->ApplyGameplayEffectToTarget( GameplayEffect( *effect ), target->GetAbilitySystemComponent() );
		}
		if ( !ResolveCurrentSource( context ) )
		{
			return true;
		}
		GameHitResponse::TryApplyKnockback( hitResponse, definition.m_knockback );
		if ( !ResolveCurrentSource( context ) )
		{
			return true;
		}
	}
	return true;
}

bool RegisterChainAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register< ChainBehaviorDefinition, ChainBehaviorRuntime >( "Chain", "Chain", ChainBuildFields(), error );
}
