#include "Game/GameplayCue_WindAOE.hpp"
#include "Game/ParticleEffectInstance.hpp"
#include "Engine/Core/Engine.hpp"
#include <cmath>
#include <string_view>

//-----------------------------------------------------------------------------------------------
static void ScaleWindLayer( ParticleEmitterConfig& config, float scale )
{
    FloatRange* distances[] = {
        &config.m_spawnRadiusRange, &config.m_spawnOffsetZRange, &config.m_radialSpeedRange,
        &config.m_tangentialSpeedRange, &config.m_verticalSpeedRange, &config.m_helixRadiusRange,
        &config.m_helixAxisRange, &config.m_helixAxisSpeedRange, &config.m_startSizeRange, &config.m_endSizeRange
    };
    for ( FloatRange* distance : distances )
    {
        distance->m_min *= scale;
        distance->m_max *= scale;
    }
    config.m_ribbonWidthStart *= scale;
    config.m_ribbonWidthEnd *= scale;
    config.m_attractionStrength *= scale;
}

//-----------------------------------------------------------------------------------------------
bool PlayWindAreaRecipe( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error )
{
    auto const& recipe = definition.GetRecipe();
    float referenceRadius;
    if ( !ReadRecipeParameter( recipe, "referenceRadius", referenceRadius, error ) ) return false;
    int armCount;
    if ( !ReadRecipeParameter( recipe, "armCount", armCount, error ) ) return false;
    float openingBegin;
    if ( !ReadRecipeParameter( recipe, "openingBegin", openingBegin, error ) ) return false;
    float openingStep;
    if ( !ReadRecipeParameter( recipe, "openingStep", openingStep, error ) ) return false;
    float armStep;
    if ( !ReadRecipeParameter( recipe, "armStep", armStep, error ) ) return false;
    float openingSpan;
    if ( !ReadRecipeParameter( recipe, "openingSpan", openingSpan, error ) ) return false;
    float spanStep;
    if ( !ReadRecipeParameter( recipe, "spanStep", spanStep, error ) ) return false;
    float startAngle;
    if ( !ReadRecipeParameter( recipe, "startAngle", startAngle, error ) ) return false;
    float armAngle;
    if ( !ReadRecipeParameter( recipe, "armAngle", armAngle, error ) ) return false;
    float twist;
    if ( !ReadRecipeParameter( recipe, "twist", twist, error ) ) return false;
    float baseRadius;
    if ( !ReadRecipeParameter( recipe, "baseRadius", baseRadius, error ) ) return false;
    float radiusGrowth;
    if ( !ReadRecipeParameter( recipe, "radiusGrowth", radiusGrowth, error ) ) return false;
    float radiusRipple;
    if ( !ReadRecipeParameter( recipe, "radiusRipple", radiusRipple, error ) ) return false;
    float rippleFrequency;
    if ( !ReadRecipeParameter( recipe, "rippleFrequency", rippleFrequency, error ) ) return false;
    float baseHeight;
    if ( !ReadRecipeParameter( recipe, "baseHeight", baseHeight, error ) ) return false;
    float heightGrowth;
    if ( !ReadRecipeParameter( recipe, "heightGrowth", heightGrowth, error ) ) return false;
    float const radius = inputs.m_areaRadius == 0.f ? referenceRadius : inputs.m_areaRadius;
    float const scale = radius / referenceRadius;
    Vec3 const center = inputs.m_localToWorldTransform.GetTranslation3D();
    float const reach = 4.f * radius;
    Vec3 const bounds( std::fabs( center.x ) + reach, std::fabs( center.y ) + reach, std::fabs( center.z ) + reach );
    if ( scale <= 0.f || !std::isfinite( bounds.GetLengthSquared() ) || armCount < 1 )
    {
        error = "Invalid wind funnel radius, center, or opening arms.";
        return false;
    }
    RecipeEmitterBatch batch( inputs.GetSelectedLayer() );
    for ( char const* role : { "dustLayer", "gritLayer", "openingLayer", "lowBandLayer", "lowerBandLayer", "upperBandLayer", "highBandLayer",
                               "lowMistLayer", "highMistLayer", "leavesLayer" } )
    {
        auto const* layer = FindRecipeLayer( definition, role, error );
        if ( !layer ) return false;
        if ( !inputs.GetSelectedLayer().empty() && inputs.GetSelectedLayer() != layer->m_name ) continue;
        auto wind = layer->m_config;
        if ( std::string_view( role ) == "openingLayer" )
        {
            wind.m_ribbonWidthStart *= scale;
            wind.m_ribbonWidthEnd *= scale;
            if ( !ParticleEmitter::ValidateConfig( wind, error ) ) return false;
            auto emitter = std::make_unique< ParticleEmitter >( wind );
            std::vector< Vec3 > points( wind.m_ribbonMaxPoints );
            for ( int stroke = 0; stroke < layer->m_burstCount; ++stroke )
            {
                int const arm = stroke % armCount;
                float const begin = openingBegin + openingStep * ( stroke / armCount ) + armStep * arm;
                float const span = openingSpan + spanStep * arm;
                for ( int point = 0; point < wind.m_ribbonMaxPoints; ++point )
                {
                    float const height = begin + span * point / ( wind.m_ribbonMaxPoints - 1 );
                    float const angle = startAngle + armAngle * arm + twist * height;
                    float const pathRadius = baseRadius + radiusGrowth * height + radiusRipple * SinDegrees( angle * rippleFrequency );
                    Vec3 const offset( pathRadius * CosDegrees( angle ), pathRadius * SinDegrees( angle ), baseHeight + heightGrowth * height );
                    points[point] = center + layer->m_offset + offset * scale;
                }
                if ( !emitter->SpawnRibbonPath( points, error ) )
                {
                    return false;
                }
            }

            batch.AddPathEmitter( *layer, std::move( emitter ) );
        }
        else
        {
            ScaleWindLayer( wind, scale );
            Vec3 const origin = center + layer->m_offset;
            if ( std::string_view( role ) == "dustLayer" || std::string_view( role ) == "gritLayer" ) wind.m_position = origin;
            else wind.m_localToWorldTransform = Mat44( Vec3::WORLD_FORWARD, Vec3::WORLD_UP, -Vec3::WORLD_LEFT, origin );
            if ( !batch.Add( *layer, wind, error ) ) return false;
        }
    }
    return batch.Publish( particles, nullptr, error );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_WindAOE::OnExecute( Actor* targetActor, GameplayCueParameters const& parameters )
{
    auto const* definition = ParticleEffectDefinition::FindById( WIND_AOE_PARTICLE_EFFECT_ID );
    if ( !targetActor || !definition || !g_engine || !g_engine->m_particleSystem ) return;
    ParticleEffectInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( parameters.m_location );
    inputs.m_areaRadius = parameters.m_magnitude;
    std::string error;
    PlayWindAreaRecipe( *g_engine->m_particleSystem, *definition, inputs, error );
}
