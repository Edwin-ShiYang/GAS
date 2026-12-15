#include "Game/ImpactBehavior.hpp"

#include "Game/Character.hpp"
#include "Game/Game.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"

#include <cmath>

bool ImpactActionDefinition::IsEquivalent( ImpactActionDefinition const& other ) const
{
	return m_descriptor == other.m_descriptor && m_definition && other.m_definition && m_definition->IsEquivalent( *other.m_definition );
}

Character* ResolveImpactSource( ImpactBehaviorContext const& context )
{
	if ( !context.m_source.IsValid() )
	{
		return nullptr;
	}
	Character* source = dynamic_cast< Character* >( context.m_game.GetActorByHandle( context.m_source ) );
	AbilitySystemComponent* asc = source ? source->GetAbilitySystemComponent() : nullptr;
	if ( !source || source->m_game != &context.m_game || source->m_handle != context.m_source || !asc || asc->GetOwner() != source || source->IsDead() )
	{
		return nullptr;
	}
	float const health = asc->GetNumericAttribute( GameAttributes::Health );
	return std::isfinite( health ) && health > 0.f ? source : nullptr;
}
