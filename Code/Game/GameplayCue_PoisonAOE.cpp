#include "Game/GameplayCue_PoisonAOE.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/Core/Engine.hpp"

#include <string>

//-----------------------------------------------------------------------------------------------
void GameplayCue_PoisonAOE::OnExecute( [[maybe_unused]] Actor* targetActor, GameplayCueParameters const& params )
{
    if ( !g_engine || !g_engine->m_particleSystem ) return;
    auto const* definition = ParticleEffectDefinition::FindById( POISON_AOE_PARTICLE_EFFECT_ID );
    if ( !definition ) return;

    ParticleEffectInputs inputs;
    inputs.m_areaRadius = params.m_magnitude;
    inputs.m_localToWorldTransform.SetTranslation3D( params.m_location );
    std::string error;
    PlayAreaParticleEffect( *g_engine->m_particleSystem, *definition, inputs, error );
}
