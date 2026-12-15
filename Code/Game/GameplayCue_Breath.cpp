#include "Game/GameplayCue_Breath.hpp"
#include "Game/Game.hpp"
#include "Game/Character.hpp"
#include "Game/Projectile.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/AbilitySystem/AbilitySystemComponent.hpp"
#include "Engine/AbilitySystem/GameplayAbility.hpp"
#include "Engine/AbilitySystem/GameplayAbilitySpec.hpp"

//-----------------------------------------------------------------------------------------------
bool GameplayCue_Breath::TryReadBreathState( BreathState& outState ) const
{
    outState = BreathState();

    AbilitySystemComponent const* asc = m_owner ? m_owner->GetComponentByClass< AbilitySystemComponent >() : nullptr;

    if ( !asc )
    {
        return false;
    }

    for ( GameplayAbilitySpec const& spec : asc->m_grantedAbilitySpecs )
    {
        GameplayAbility const* ability = spec.m_instance;

        if ( !ability || !ability->m_isActive )
        {
            continue;
        }

        BreathStateProvider const* provider = dynamic_cast< BreathStateProvider const* >( ability );

        if ( !provider )
        {
            continue;
        }

        BreathState const& state = provider->GetBreathState();

        if ( !state.m_isEmitting )
        {
            continue;
        }

        outState = state;
        return true;
    }

    return false;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::WhileActive( Actor*, GameplayCueParameters const& )
{
    if ( m_active ) return;
    m_active = true;
    Actor* actor = m_owner;
    if ( !actor || !g_engine || !g_engine->m_particleSystem ) return;
    if ( auto const* character = dynamic_cast< Character const* >( actor ) ) m_game = character->m_game;
    if ( !m_game || !actor->m_handle.IsValid() || m_game->GetActorByHandle( actor->m_handle ) != actor || actor->m_isDead ) return;
    auto const* definition = ParticleEffectDefinition::FindById( BREATH_PARTICLE_EFFECT_ID );
    ParticleEffectInputs inputs;
    if ( !definition || !ReadInputs( *actor, inputs ) || !m_effect.Start( *g_engine->m_particleSystem, *definition, inputs, m_error ) ) return;
    m_target = actor;
    m_handle = actor->m_handle;
    m_particles = g_engine->m_particleSystem;
}

//-----------------------------------------------------------------------------------------------
bool GameplayCue_Breath::ReadInputs( Actor const&, ParticleEffectInputs& inputs ) const
{
    BreathState state;
    if ( !TryReadBreathState( state ) ) return false;
    Vec3 const forward( CosDegrees( state.m_yawDegrees ), SinDegrees( state.m_yawDegrees ), 0.f );
    inputs.m_localToWorldTransform = Mat44( forward, Vec3( -forward.y, forward.x, 0.f ), Vec3::WORLD_UP, state.m_origin );
    inputs.m_range = state.m_range;
    inputs.m_angleDegrees = state.m_angleDegrees;
    inputs.m_bearingDegrees = state.m_yawDegrees;
    return true;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::Update()
{
    if ( !m_target ) return;
    if ( !m_effect.IsBound() || !g_engine || g_engine->m_particleSystem != m_particles )
    {
        Stop();
        return;
    }
    auto const* owner = m_game->GetActorByHandle( m_handle );
    if ( owner != m_target || owner->m_isDead )
    {
        Stop();
        return;
    }
    ParticleEffectInputs inputs;
    if ( !ReadInputs( *owner, inputs ) || !m_effect.Advance( inputs, 0.0, m_error ) ) Stop();
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::Stop()
{
    m_effect.Stop();
    m_target = nullptr;
    m_game = nullptr;
    m_handle = ActorHandle::INVALID;
    m_particles = nullptr;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_Breath::OnRemove( Actor*, GameplayCueParameters const& )
{
    Stop();
    m_active = false;
}
