#include "Game/GameplayCue_HitImpact.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/Core/Engine.hpp"

#include <cmath>
#include <string>

//-----------------------------------------------------------------------------------------------
GameplayCue_HitImpact::GameplayCue_HitImpact( bool isCritical )
    : m_isCritical( isCritical )
{
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_HitImpact::OnExecute( Actor* targetActor, GameplayCueParameters const& params )
{
    if ( !targetActor || !g_engine || !g_engine->m_particleSystem || !std::isfinite( params.m_magnitude ) || params.m_magnitude <= 0.f )
    {
        return;
    }

    Vec3 const& position = targetActor->m_position;
    if ( !std::isfinite( position.x ) || !std::isfinite( position.y ) || !std::isfinite( position.z ) )
    {
        return;
    }

    auto const* base = ParticleEffectDefinition::FindById( HIT_IMPACT_PARTICLE_EFFECT_ID );
    std::string assetId;
    std::string error;
    if ( !base || !ResolveHitImpactAsset( *base, params.m_magnitude, m_isCritical, assetId, error ) ) return;

    FiniteParticleEffectInputs inputs;
    inputs.m_position      = position;
    inputs.m_directionMode = ParticleEffectDirectionMode::Omnidirectional;
    if ( params.m_instigator )
    {
        Vec3 const direction = position - params.m_instigator->m_position;
        if ( std::isfinite( direction.x ) && std::isfinite( direction.y ) && ( direction.x != 0.f || direction.y != 0.f ) )
        {
            inputs.m_directionMode  = ParticleEffectDirectionMode::InputBearing;
            inputs.m_bearingDegrees = direction.GetOrientationAboutZDegrees();
        }
    }

    PlayFiniteParticleEffect( *g_engine->m_particleSystem, assetId, inputs, error );
}
