#include "Game/DeathAbilityBehavior.hpp"
#include "Game/AbilityBehaviorRegistry.hpp"
#include "Game/AbilityTrigger.hpp"
#include "Game/Character.hpp"
#include "Game/Game.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/AbilityTypes.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayEffect.hpp"
#include "Engine/AbilitySystem/GameplayEffectDefinition.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"
#include <cmath>

namespace
{
	constexpr AbilityTriggerSlot triggerSlot { "execute", "Execute", AbilityTriggerMode::AnimationEvent, "AnimEnd", 0.5f };
	constexpr std::uint32_t triggerToken = 1;

	std::vector<AbilityBehaviorField> BuildFields()
	{
		std::vector<AbilityBehaviorField> fields;
		AbilityTriggers::AppendFields( fields, triggerSlot );
		AbilityBehaviorField effectId;
		effectId.m_id = effectId.m_xmlAttribute = "effectId";
		effectId.m_label = "Self effect";
		effectId.m_required = false;
		effectId.m_type = AbilityBehaviorFieldType::Text;
		effectId.m_defaultValue = std::string( "Dead" );
		effectId.m_choiceSource = AbilityBehaviorChoices::Effects;
		fields.push_back( std::move( effectId ) );
		return fields;
	}

	class Definition final : public AbilityBehaviorDefinition
	{
	public:
		AbilityTrigger m_trigger;
		std::string m_effectId = "Dead";

		bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) override
		{
			if ( !AbilityTriggers::Read( element, triggerSlot, m_trigger, error ) )
				return false;
			m_effectId = element.Attribute( "effectId" ) ? element.Attribute( "effectId" ) : "Dead";
			return true;
		}

		bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const override
		{
			Definition candidate;
			if ( element.FirstChildElement() )
			{
				error = "Death accepts attributes only.";
				return false;
			}
			return candidate.ReadFromXml( element, error );
		}

		bool IsEquivalent( AbilityBehaviorDefinition const& other ) const override
		{
			auto const* row = dynamic_cast< Definition const* >( &other );
			return row && row->m_trigger == m_trigger && row->m_effectId == m_effectId;
		}

		void CollectAnimationEvents( std::vector<std::string>& events ) const override
		{
			AbilityTriggers::CollectEvents( m_trigger, events );
		}

		AbilityBehaviorTimelineDescription DescribeTimeline() const override
		{
			AbilityBehaviorTimelineDescription description;
			description.m_markers.push_back( AbilityTriggers::DescribeMarker( triggerSlot, m_trigger, triggerToken ) );
			return description;
		}

		bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector<AbilityBehaviorTimedEvent>& points, std::string& error ) const override
		{
			double seconds = 0.0;
			return AbilityTriggers::AppendPoint( m_trigger, animation, triggerToken, points, seconds, error );
		}

		bool ValidateResources( std::string& error ) const override
		{
			if ( GameplayEffectDefinition::GetDefinitionByName( m_effectId ) )
				return true;
			error = "Death references an unknown effect: " + m_effectId;
			return false;
		}

		bool RequiresDyingSource() const noexcept override { return true; }

		bool ValidateSource( Actor const& source, std::string& error ) const override
		{
			auto const* character = dynamic_cast< Character const* >( &source );
			if ( character && character->GetAbilitySystemComponent() && character->GetAbilitySystemComponent()->GetOwner() == character )
				return true;
			error = "Death requires a Character with its own ability system.";
			return false;
		}
	};

	Character* ResolveSource( AbilityBehaviorContext const& context )
	{
		auto* source = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_source ) );
		auto* asc = context.m_ability.m_ownerASC;
		if ( !source || source->m_game != &context.m_game || source->IsDead() || !asc || asc != source->GetAbilitySystemComponent() || asc->GetOwner() != source )
			return nullptr;
		float const health = asc->GetNumericAttribute( GameAttributes::Health );
		return std::isfinite( health ) && health <= 0.f && source->HasStartedDeath() ? source : nullptr;
	}

	class Runtime final : public AbilityBehaviorRuntime
	{
	public:
		explicit Runtime( std::shared_ptr<Definition const> row ) : AbilityBehaviorRuntime( std::move( row ) ) {}

		bool Prepare( AbilityBehaviorContext const& context, std::string& error ) override
		{
			if ( m_source != ActorHandle::INVALID || m_stopped || !ResolveSource( context ) || !context.m_isCurrentCast )
			{
				error = "Death requires a valid source and fresh cast.";
				return false;
			}
			if ( !GetDefinition()->ValidateResources( error ) )
				return false;
			m_source = context.m_source;
			m_game = &context.m_game;
			m_owner = context.m_ability.m_ownerASC;
			return true;
		}

		bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) override
		{
			if ( m_stopped || context.m_source != m_source || !context.m_isCurrentCast || !context.m_isCurrentCast() )
				return true;
			Character* source = ResolveSource( context );
			if ( !source )
			{
				error = "Death source no longer owns this cast.";
				return false;
			}
			auto const& row = static_cast< Definition const& >( *GetDefinition() );
			if ( signal.m_type == AbilityBehaviorSignalType::ExecuteEvent && signal.m_eventName == "Activate" && !m_applied )
			{
				auto const* effect = GameplayEffectDefinition::GetDefinitionByName( row.m_effectId );
				if ( !effect )
				{
					error = "Death self effect is no longer available: " + row.m_effectId;
					return false;
				}
				GameplayEffect instance( *effect );
				m_applied = true;
				m_owner->ApplyGameplayEffectToSelf( instance );
			}
			if ( AbilityTriggers::IsExecute( signal, triggerToken ) )
				m_requested = true;
			return true;
		}

		bool RequestsCompletion() const noexcept override { return m_requested; }

		void Stop( AbilityBehaviorStopReason reason ) noexcept override
		{
			if ( m_stopped )
				return;
			m_stopped = true;
			if ( reason == AbilityBehaviorStopReason::Completed && m_requested && m_game )
			{
				auto* source = dynamic_cast< Character* >( m_game->GetActorByHandle( m_source ) );
				if ( source && source->m_game == m_game && source->HasStartedDeath() && source->GetAbilitySystemComponent() == m_owner )
					source->m_isDead = true;
			}
		}

	private:
		ActorHandle m_source = ActorHandle::INVALID;
		bool m_stopped = false;
		Game* m_game = nullptr;
		AbilitySystemComponent* m_owner = nullptr;
		bool m_applied = false;
		bool m_requested = false;
	};
}

bool RegisterDeathAbilityBehavior( std::string& error )
{
	return AbilityBehaviorRegistry::Register<Definition, Runtime>( "Death", "Death", BuildFields(), error );
}
