#include "Game/GameplayCue_EnemyBirth.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/Core/Engine.hpp"

#include <cmath>
#include <string>

static constexpr float ENEMY_BIRTH_MAX_VISUAL_SIZE = 64.f;

//-----------------------------------------------------------------------------------------------
void GameplayCue_EnemyBirth::OnExecute( Actor*, GameplayCueParameters const& params )
{
    float const scale = params.m_magnitude;
    if ( !g_engine || !g_engine->m_particleSystem || !std::isfinite( scale ) || scale <= 0.f || scale > ENEMY_BIRTH_MAX_VISUAL_SIZE )
    {
        return;
    }

    Vec3 const& center = params.m_location;
    float const reach  = 2.f * scale;
    Vec3 const bounds( std::fabs( center.x ) + reach, std::fabs( center.y ) + reach, std::fabs( center.z ) + reach );
    if ( !std::isfinite( bounds.GetLengthSquared() ) )
    {
        return;
    }

    FiniteParticleEffectInputs inputs;
    inputs.m_position  = center;
    inputs.m_scale     = scale;
    inputs.m_scaleMode = ParticleEffectScaleMode::ActorSize;
    std::string error;
    PlayFiniteParticleEffect( *g_engine->m_particleSystem, ENEMY_BIRTH_PARTICLE_EFFECT_ID, inputs, error );
}
