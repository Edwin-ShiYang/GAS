#include "Game/SpawnEnemyAbilityBehavior.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/AbilityWarning.hpp"
#include "Game/Character.hpp"
#include "Game/Game.hpp"
#include "Game/CharacterDefinition.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilityTypes.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayCueManager.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"
#include <cmath>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string_view>

namespace
{
	constexpr AbilityTriggerSlot warningSlot { "warning", "Warning", AbilityTriggerMode::AnimationEvent, "Activate", 0.f };
	constexpr AbilityTriggerSlot triggerSlot { "execute", "Execute", AbilityTriggerMode::AnimationEvent, "AnimEnd", 0.5f };
	constexpr std::uint32_t warningToken = 0;
	constexpr std::uint32_t triggerToken = 1;
	constexpr float defaultWarningRadius = 0.8f;
	constexpr float maxWarningRadius = ( std::numeric_limits< float >::max )() * 0.5f;
	constexpr float maxSpawnVisualSize = 64.f;

	std::vector<AbilityBehaviorField> BuildFields()
	{
		std::vector<AbilityBehaviorField> fields;
		AbilityTriggers::AppendFields( fields, triggerSlot );
		AbilityBehaviorField characterId;
		characterId.m_id = characterId.m_xmlAttribute = "characterId";
		characterId.m_label = "Character";
		characterId.m_required = false;
		characterId.m_type = AbilityBehaviorFieldType::Text;
		characterId.m_defaultValue = std::string( "SkeletonArcher" );
		fields.push_back( std::move( characterId ) );
		AbilityBehaviorField distance;
		distance.m_id = distance.m_xmlAttribute = "distance";
		distance.m_label = "Distance";
		distance.m_required = false;
		distance.m_type = AbilityBehaviorFieldType::Float;
		distance.m_defaultValue = 2.f;
		distance.m_minValue = 0.0;
		fields.push_back( std::move( distance ) );
		AbilityBehaviorField yawOffset;
		yawOffset.m_id = yawOffset.m_xmlAttribute = "yawOffset";
		yawOffset.m_label = "Yaw offset";
		yawOffset.m_required = false;
		yawOffset.m_type = AbilityBehaviorFieldType::Float;
		yawOffset.m_defaultValue = 0.f;
		fields.push_back( std::move( yawOffset ) );
		AbilityBehaviorField maxActiveSummons;
		maxActiveSummons.m_id = maxActiveSummons.m_xmlAttribute = "maxActiveSummons";
		maxActiveSummons.m_label = "Caster summon limit (0 = unlimited)";
		maxActiveSummons.m_required = false;
		maxActiveSummons.m_type = AbilityBehaviorFieldType::Int;
		maxActiveSummons.m_defaultValue = 0;
		maxActiveSummons.m_minValue = 0.0;
		fields.push_back( std::move( maxActiveSummons ) );

		AbilityBehaviorField warningEnabled;
		warningEnabled.m_id = warningEnabled.m_xmlAttribute = "warningEnabled";
		warningEnabled.m_label = "Show warning";
		warningEnabled.m_group = warningSlot.m_label;
		warningEnabled.m_required = false;
		warningEnabled.m_type = AbilityBehaviorFieldType::Bool;
		warningEnabled.m_defaultValue = false;
		fields.push_back( std::move( warningEnabled ) );
		AbilityTriggers::AppendFields( fields, warningSlot );
		AbilityBehaviorField warningRadius;
		warningRadius.m_id = warningRadius.m_xmlAttribute = "warningRadius";
		warningRadius.m_label = "Warning radius";
		warningRadius.m_group = warningSlot.m_label;
		warningRadius.m_required = false;
		warningRadius.m_type = AbilityBehaviorFieldType::Float;
		warningRadius.m_defaultValue = defaultWarningRadius;
		warningRadius.m_minValue = std::numeric_limits< float >::denorm_min();
		warningRadius.m_maxValue = maxWarningRadius;
		warningRadius.m_unit = "m";
		fields.push_back( std::move( warningRadius ) );

		AbilityBehaviorField spawnCue;
		spawnCue.m_id = spawnCue.m_xmlAttribute = "spawnCue";
		spawnCue.m_label = "Spawn cue";
		spawnCue.m_group = "Spawn feedback";
		spawnCue.m_required = false;
		spawnCue.m_allowEmpty = true;
		spawnCue.m_type = AbilityBehaviorFieldType::Text;
		spawnCue.m_defaultValue = std::string();
		spawnCue.m_choiceSource = AbilityBehaviorChoices::GameplayCues;
		fields.push_back( std::move( spawnCue ) );
		AbilityBehaviorField spawnVisualSize;
		spawnVisualSize.m_id = spawnVisualSize.m_xmlAttribute = "spawnVisualSize";
		spawnVisualSize.m_label = "Spawn visual size";
		spawnVisualSize.m_group = "Spawn feedback";
		spawnVisualSize.m_required = false;
		spawnVisualSize.m_type = AbilityBehaviorFieldType::Float;
		spawnVisualSize.m_defaultValue = 1.f;
		spawnVisualSize.m_minValue = std::numeric_limits< float >::denorm_min();
		spawnVisualSize.m_maxValue = maxSpawnVisualSize;
		fields.push_back( std::move( spawnVisualSize ) );
		return fields;
	}

	bool ReadNumber( tinyxml2::XMLElement const& element, char const* name, float& value, std::string& error )
	{
		char const* text = element.Attribute( name );
		if ( !text )
			return true;
		std::istringstream input( text );
		input.imbue( std::locale::classic() );
		if ( !( input >> value ) || !( input >> std::ws ).eof() || !std::isfinite( value ) )
		{
			error = std::string( "SpawnEnemy " ) + name + " must be a finite number.";
			return false;
		}
		return true;
	}

	bool IsSpawnCueAvailable( GameplayTag const& tag )
	{
		GameplayCueManager const& cues = GameplayCueManager::Get();
		auto const staticCue = cues.m_staticCues.find( tag );
		if ( staticCue != cues.m_staticCues.end() )
			return staticCue->second != nullptr;
		auto const actorCue = cues.m_actorCueFactories.find( tag );
		return actorCue != cues.m_actorCueFactories.end() && actorCue->second;
	}

	CharacterDefinition const* FindCharacter( std::string const& id )
	{
		for ( auto const* character : CharacterDefinition::s_definitions )
		{
			if ( character && character->m_id == id )
				return character;
		}
		return nullptr;
	}

	class Definition final : public AbilityBehaviorDefinition
	{
	public:
		AbilityTrigger m_trigger;
		AbilityTrigger m_warning;
		std::string m_characterId = "SkeletonArcher";
		float m_distance = 2.f;
		float m_yawOffset = 0.f;
		int m_maxActiveSummons = 0;
		bool m_warningEnabled = false;
		float m_warningRadius = defaultWarningRadius;
		GameplayTag m_spawnCue;
		float m_spawnVisualSize = 1.f;

		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override
		{
			if ( !AbilityTriggers::Read( element, triggerSlot, m_trigger, error ) || !AbilityTriggers::Read( element, warningSlot, m_warning, error ) )
				return false;
			m_characterId = element.Attribute( "characterId" ) ? element.Attribute( "characterId" ) : "SkeletonArcher";
			m_distance = 2.f;
			m_yawOffset = 0.f;
			m_warningRadius = defaultWarningRadius;
			m_spawnVisualSize = 1.f;
			if ( !ReadNumber( element, "distance", m_distance, error ) || !ReadNumber( element, "yawOffset", m_yawOffset, error ) ||
				!ReadNumber( element, "warningRadius", m_warningRadius, error ) || !ReadNumber( element, "spawnVisualSize", m_spawnVisualSize, error ) )
				return false;
			if ( m_distance < 0.f || m_warningRadius <= 0.f || m_warningRadius > maxWarningRadius ||
				m_spawnVisualSize <= 0.f || m_spawnVisualSize > maxSpawnVisualSize )
			{
				error = "SpawnEnemy requires nonnegative distance, positive warningRadius with finite diameter, and spawnVisualSize in (0, 64].";
				return false;
			}
			m_maxActiveSummons = 0;
			if ( char const* text = element.Attribute( "maxActiveSummons" ) )
			{
				std::istringstream input( text );
				input.imbue( std::locale::classic() );
				if ( !( input >> m_maxActiveSummons ) || !( input >> std::ws ).eof() || m_maxActiveSummons < 0 )
				{
					error = "SpawnEnemy maxActiveSummons must be a non-negative whole number in the int range.";
					return false;
				}
			}
			m_warningEnabled = element.BoolAttribute( "warningEnabled" );
			if ( m_warningEnabled && !AbilityTriggers::ValidateKnownOrder( m_warning, m_trigger, AbilityTriggerOrder::Before, "SpawnEnemy requires warning before execute.", error ) )
				return false;
			m_spawnCue = {};
			if ( char const* name = element.Attribute( "spawnCue" ); name && *name )
			{
				if ( std::string_view( name ).compare( 0, 12, "GameplayCue." ) == 0 )
					m_spawnCue = GameplayTagManager::Get().RequestTag( name );
				if ( !m_spawnCue.IsValid() )
				{
					error = std::string( "SpawnEnemy spawnCue must name a registered GameplayCue.* tag: " ) + name;
					return false;
				}
			}
			return true;
		}

		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override
		{
			Definition candidate;
			if ( element.FirstChildElement() )
			{
				error = "SpawnEnemy accepts attributes only.";
				return false;
			}
			return candidate.ReadFromXml( element, error );
		}

		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override
		{
			auto const* row = dynamic_cast< Definition const* >( &other );
			return row && row->m_trigger == m_trigger && row->m_characterId == m_characterId &&
				row->m_distance == m_distance && row->m_yawOffset == m_yawOffset && row->m_maxActiveSummons == m_maxActiveSummons &&
				row->m_warningEnabled == m_warningEnabled && row->m_warning == m_warning && row->m_warningRadius == m_warningRadius &&
				row->m_spawnCue == m_spawnCue && row->m_spawnVisualSize == m_spawnVisualSize;
		}

		void CollectAnimationEvents( std::vector<std::string>& events ) const override
		{
			if ( m_warningEnabled )
				AbilityTriggers::CollectEvents( m_warning, events );
			AbilityTriggers::CollectEvents( m_trigger, events );
		}

		AbilityBehaviorTimelineDescription DescribeTimeline() const override
		{
			AbilityBehaviorTimelineDescription description;
			if ( m_warningEnabled )
			{
				description.m_markers.push_back( AbilityTriggers::DescribeMarker( warningSlot, m_warning, warningToken ) );
				description.m_spans.push_back( { "Warning", warningToken, triggerToken } );
			}
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( triggerSlot, m_trigger, triggerToken ) );
			return description;
		}

		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector<AbilityBehaviorTimedEvent>& points, std::string& error ) const override
		{
			double execute = 0.0;
			if ( !AbilityTriggers::ResolveTime( m_trigger, animation, execute, error ) )
				return false;
			if ( m_warningEnabled )
			{
				double warning = 0.0;
				if ( !AbilityTriggers::ResolveTime( m_warning, animation, warning, error ) )
					return false;
				if ( warning >= execute )
				{
					error = "SpawnEnemy warning must resolve before execute.";
					return false;
				}
				points.push_back( { warning, warningToken } );
			}
			points.push_back( { execute, triggerToken } );
			return true;
		}

		bool ValidateResources( std::string& error ) const override
		{
			auto const* definition = FindCharacter( m_characterId );
			if ( !definition )
			{
				error = "SpawnEnemy references an unknown character: " + m_characterId;
				return false;
			}
			GameplayTag const enemyTag = GameplayTagManager::Get().RequestTag( "Faction.Enemy" );
			if ( !enemyTag.IsValid() || definition->m_factionTag != enemyTag )
			{
				error = "SpawnEnemy requires a Faction.Enemy character: " + m_characterId;
				return false;
			}
			if ( m_spawnCue.IsValid() && !IsSpawnCueAvailable( m_spawnCue ) )
			{
				error = "SpawnEnemy spawnCue requires a registered static cue or actor factory.";
				return false;
			}
			return true;
		}
	};

	Character* ResolveSource( AbilityBehaviorContext const& context )
	{
		auto* source = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_source ) );
		auto* asc = context.m_ability.m_ownerASC;
		if ( !source || source->m_game != &context.m_game || source->IsDead() || !asc || asc != source->GetAbilitySystemComponent() || asc->GetOwner() != source )
			return nullptr;
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health > 0.f && !source->HasStartedDeath() ? source : nullptr;
	}

	Vec3 CalculateSpawnPosition( Character const& source, Definition const& row )
	{
		Mat44 rotation;
		rotation.AppendZRotation( row.m_yawOffset );
		Vec3 const forward = source.m_orientation.GetForwardDir_IFwd_JLeft_KUp().GetNormalized();
		return source.m_position + rotation.TransformVectorQuantity3D( forward ) * row.m_distance;
	}

	class Runtime final : public AbilityBehaviorRuntime
	{
	public:
		explicit Runtime( std::shared_ptr<Definition const> row ) : AbilityBehaviorRuntime( std::move( row ) ) {}

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override
		{
			if ( m_source != ActorHandle::INVALID || m_stopped || !ResolveSource( context ) || !context.m_isCurrentCast )
			{
				error = "SpawnEnemy requires a valid source and fresh cast.";
				return false;
			}
			if ( !GetDefinition()->ValidateResources( error ) )
				return false;
			m_source = context.m_source;
			return true;
		}

		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override
		{
			if ( m_stopped || context.m_source != m_source || !context.m_isCurrentCast || !context.m_isCurrentCast() )
				return true;
			Character* source = ResolveSource( context );
			if ( !source )
			{
				error = "SpawnEnemy source no longer owns this cast.";
				return false;
			}
			auto const& row = static_cast< Definition const& >( *GetDefinition() );
			if ( row.m_warningEnabled && !m_spawnPosition && !m_executeConsumed && AbilityTriggers::IsExecute( signal, warningToken ) )
			{
				Vec3 const position = CalculateSpawnPosition( *source, row );
				if ( !std::isfinite( position.x ) || !std::isfinite( position.y ) || !std::isfinite( position.z ) )
				{
					error = "SpawnEnemy warning requires a finite spawn position.";
					return false;
				}
				m_spawnPosition = position;
			}
			if ( AbilityTriggers::IsExecute( signal, triggerToken ) && !m_executeConsumed )
			{
				m_executeConsumed = true;
				auto const* definition = FindCharacter( row.m_characterId );
				if ( !definition )
				{
					error = "SpawnEnemy character is no longer available: " + row.m_characterId;
					return false;
				}
				if ( row.m_warningEnabled && !m_spawnPosition )
				{
					error = "SpawnEnemy executed before its warning.";
					return false;
				}
				Vec3 const position = m_spawnPosition ? *m_spawnPosition : CalculateSpawnPosition( *source, row );
				Character* child = context.m_game.SpawnSummonedEnemy( context.m_source, *definition, position, row.m_maxActiveSummons );
				if ( child && row.m_spawnCue.IsValid() && IsSpawnCueAvailable( row.m_spawnCue ) )
				{
					GameplayCueParameters parameters;
					parameters.m_instigator = source;
					parameters.m_effectCauser = child;
					parameters.m_location = position;
					parameters.m_magnitude = row.m_spawnVisualSize;
					source->GetAbilitySystemComponent()->ExecuteGameplayCue( row.m_spawnCue, parameters );
				}
			}
			return true;
		}

		void CollectWarnings( AbilityBehaviorContext const& context, std::vector<AbilityWarning>& warnings ) const override
		{
			if ( m_stopped || m_executeConsumed || !m_spawnPosition || context.m_source != m_source ||
				!context.m_isCurrentCast || !context.m_isCurrentCast() || !ResolveSource( context ) )
				return;
			auto const& row = static_cast< Definition const& >( *GetDefinition() );
			if ( !context.m_game.HasSummonCapacity( m_source, row.m_maxActiveSummons ) )
				return;
			AbilityWarning warning;
			warning.m_position = Vec3( m_spawnPosition->x, m_spawnPosition->y, 0.04f );
			warning.m_radius = row.m_warningRadius;
			warnings.push_back( warning );
		}

		void Stop( AbilityBehaviorStopReason ) noexcept override
		{
			m_stopped = true;
			m_spawnPosition.reset();
		}

	private:
		ActorHandle m_source = ActorHandle::INVALID;
		std::optional< Vec3 > m_spawnPosition;
		bool m_stopped = false;
		bool m_executeConsumed = false;
	};
}

bool RegisterSpawnEnemyAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register<Definition, Runtime>( "SpawnEnemy", "Spawn enemy", BuildFields(), error );
}
