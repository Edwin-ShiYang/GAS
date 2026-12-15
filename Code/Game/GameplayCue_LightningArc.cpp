#include "Game/GameplayCue_LightningArc.hpp"

#include "Game/Character.hpp"
#include "Game/ParticleEffectInstance.hpp"
#include "Game/Game.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/ParticleSystem/ParticleEmitter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

//-----------------------------------------------------------------------------------------------
static float NextLightningArcRandom( std::uint32_t& state )
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast< float >( state >> 8 ) / 16777216.f;
}

struct LightningArcStyle
{
    float segmentLength;
    int   minSegments;
    int   maxSegments;
    float maxSpread;
    float spreadPerLength;
    float fractionJitter;
    float normalScale;
    float maxForkLength;
    float forkLengthScale;
    float minForkFraction;
    float forkFractionJitter;
    float forkForward;
    float forkLateral;
    float forkNormalJitter;
    float forkNormalBias;
    float bendFraction;
    float bendSpread;
    float widthReferenceLength;
    float minForkDistance;
    float holdFraction;
    float fadeFraction;
    float fadeOpacity;
    float maxWidthScale;
    float peakOpacity;
    float endOpacity;
    float targetHeight;
    float coreSeconds;
    float forkSeconds;
    float lightSeconds;
    float sparkSeconds;
};

//-----------------------------------------------------------------------------------------------
static std::vector< Vec3 > BuildLightningArcPath( Vec3 const& start, Vec3 const& end, float length, std::uint32_t& state, LightningArcStyle const& style )
{
    Vec3 const displacement = end - start;
    Vec3 const direction = displacement / length;
    Vec3 const axis = std::abs( direction.z ) < .9f ? Vec3::WORLD_UP : Vec3::WORLD_LEFT;
    Vec3 const lateral = CrossProduct3D( direction, axis ).GetNormalized();
    Vec3 const normal = CrossProduct3D( direction, lateral );
    float const requested = std::ceil( length / style.segmentLength );
    int const segments = static_cast< int >( std::clamp( requested, static_cast< float >( style.minSegments ), static_cast< float >( style.maxSegments ) ) );
    float const spread = ( std::min )( style.maxSpread, style.spreadPerLength * length );

    std::vector< Vec3 > points;
    points.reserve( static_cast< std::size_t >( segments ) + 1 );
    points.push_back( start );
    for ( int index = 1; index < segments; ++index )
    {
        float const jitter = ( NextLightningArcRandom( state ) - .5f ) * style.fractionJitter;
        float const fraction = ( static_cast< float >( index ) + jitter ) / static_cast< float >( segments );
        float const envelope = std::sin( 3.14159265f * fraction );
        float const lateralOffset = ( NextLightningArcRandom( state ) * 2.f - 1.f ) * spread * envelope;
        float const normalOffset = ( NextLightningArcRandom( state ) * 2.f - 1.f ) * spread * envelope * style.normalScale;
        points.push_back( start + displacement * fraction + lateral * lateralOffset + normal * normalOffset );
    }
    points.push_back( end );
    return points;
}

//-----------------------------------------------------------------------------------------------
static std::vector< Vec3 > BuildLightningArcFork( std::vector< Vec3 > const& points, float length, int index, int forkCount, std::uint32_t& state, LightningArcStyle const& style )
{
    Vec3 const direction = ( points.back() - points.front() ) / length;
    Vec3 const axis = std::abs( direction.z ) < .9f ? Vec3::WORLD_UP : Vec3::WORLD_LEFT;
    Vec3 const lateral = CrossProduct3D( direction, axis ).GetNormalized();
    Vec3 const normal = CrossProduct3D( direction, lateral );
    Vec3 const start = points [ ( points.size() - 1 ) * static_cast< std::size_t >( index + 1 ) / ( forkCount + 1 ) ];
    float const side = index == 0 ? -1.f : 1.f;
    float const limit = ( std::min )( style.maxForkLength, length * style.forkLengthScale );
    float const forkLength = limit * ( style.minForkFraction + style.forkFractionJitter * NextLightningArcRandom( state ) );
    Vec3 const forkDirection = ( direction * style.forkForward + lateral * ( side * style.forkLateral ) + normal * ( NextLightningArcRandom( state ) * style.forkNormalJitter - style.forkNormalBias ) ).GetNormalized();
    Vec3 const end = start + forkDirection * forkLength;
    Vec3 const bend = start + forkDirection * ( forkLength * style.bendFraction ) + normal * ( ( NextLightningArcRandom( state ) - .5f ) * forkLength * style.bendSpread );
    float const pathLength = ( bend - start ).GetLength() + ( end - bend ).GetLength();
    float const scale = pathLength > limit ? limit / pathLength : 1.f;
    return { start, start + ( bend - start ) * scale, start + ( end - start ) * scale };
}

//-----------------------------------------------------------------------------------------------
static float SampleArcAlpha( std::vector< ParticleFloatKeyframe > const& keys, float time )
{
    if ( time <= keys.front().m_time ) return keys.front().m_value;
    for ( std::size_t index = 1; index < keys.size(); ++index )
    {
        auto const& left  = keys[ index - 1 ];
        auto const& right = keys[ index ];
        if ( time > right.m_time ) continue;
        if ( time == right.m_time ) return right.m_value;
        float const fraction = ( time - left.m_time ) / ( right.m_time - left.m_time );
        return left.m_value + ( right.m_value - left.m_value ) * fraction;
    }
    return keys.back().m_value;
}

//-----------------------------------------------------------------------------------------------
static std::vector< ParticleFloatKeyframe > MultiplyArcAlpha( std::vector< ParticleFloatKeyframe > const& authored,
                                                              std::vector< ParticleFloatKeyframe > const& fade )
{
    std::vector< float > times;
    for ( auto const& key : authored ) times.push_back( key.m_time );
    for ( auto const& key : fade ) times.push_back( key.m_time );
    std::sort( times.begin(), times.end() );
    times.erase( std::unique( times.begin(), times.end() ), times.end() );

    std::vector< ParticleFloatKeyframe > samples;
    for ( std::size_t i = 0; i < times.size(); ++i )
    {
        if ( i > 0 )
        {
            for ( int step = 1; step < 16; ++step )
            {
                float const time = times[ i - 1 ] + ( times[ i ] - times[ i - 1 ] ) * ( step / 16.f );
                if ( time > samples.back().m_time && time < times[ i ] )
                    samples.push_back( { time, SampleArcAlpha( authored, time ) * SampleArcAlpha( fade, time ) } );
            }
        }
        float const time = times[ i ];
        samples.push_back( { time, SampleArcAlpha( authored, time ) * SampleArcAlpha( fade, time ) } );
    }
    std::vector< ParticleFloatKeyframe > result;
    if ( times.size() <= 64 )
    {
        for ( float time : times ) result.push_back( { time, SampleArcAlpha( authored, time ) * SampleArcAlpha( fade, time ) } );
    }
    else
    {
        result = { samples.front(), samples.back() };
    }
    while ( result.size() < 64 )
    {
        std::size_t interval = 1;
        std::size_t insertion = 0;
        float largestError = 0.25f / 255.f;
        ParticleFloatKeyframe best;
        for ( auto const& sample : samples )
        {
            while ( result[ interval ].m_time < sample.m_time ) ++interval;
            auto const& left = result[ interval - 1 ];
            auto const& right = result[ interval ];
            if ( sample.m_time == left.m_time || sample.m_time == right.m_time ) continue;
            float const fraction = ( sample.m_time - left.m_time ) / ( right.m_time - left.m_time );
            float const error = std::abs( left.m_value + ( right.m_value - left.m_value ) * fraction - sample.m_value );
            if ( error > largestError )
            {
                largestError = error;
                insertion = interval;
                best = sample;
            }
        }
        if ( insertion == 0 ) break;
        result.insert( result.begin() + insertion, best );
    }
    return result;
}

//-----------------------------------------------------------------------------------------------
static bool SetLightningArcLifetime( ParticleEmitterConfig& config, float birthStep, float visibleSeconds, LightningArcStyle const& style, std::string& error )
{
    float const lifetime = birthStep + visibleSeconds;
    float const start = birthStep / lifetime;
    float const hold  = ( birthStep + visibleSeconds * style.holdFraction ) / lifetime;
    float const fade  = ( birthStep + visibleSeconds * style.fadeFraction ) / lifetime;
    if ( !std::isfinite( lifetime ) || lifetime <= birthStep || !( start <= hold && hold < fade && fade < 1.f ) )
    {
        error = "Lightning arc fade phases exceed the precision of this birth step and lifetime.";
        return false;
    }
    config.m_lifetimeRange = FloatRange( lifetime, lifetime );
    config.m_ribbonPointLifetime = lifetime;
    std::vector< ParticleFloatKeyframe > envelope{ { start, style.peakOpacity } };
    if ( hold > start ) envelope.push_back( { hold, style.peakOpacity } );
    envelope.push_back( { fade, style.fadeOpacity } );
    envelope.push_back( { 1.f, style.endOpacity } );
    if ( config.m_alphaOverLifetime.empty() ) config.m_alphaOverLifetime = std::move( envelope );
    else config.m_alphaOverLifetime = MultiplyArcAlpha( config.m_alphaOverLifetime, envelope );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool PlayLightningArcRecipe( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs,
                             std::uint32_t& seed, std::string& error )
{
    auto const& recipe = definition.GetRecipe();
    LightningArcStyle style{};
    if ( !ReadRecipeParameter( recipe, "segmentLength", style.segmentLength, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "minSegments", style.minSegments, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "maxSegments", style.maxSegments, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "maxSpread", style.maxSpread, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "spreadPerLength", style.spreadPerLength, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fractionJitter", style.fractionJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "normalScale", style.normalScale, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "maxForkLength", style.maxForkLength, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkLengthScale", style.forkLengthScale, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "minForkFraction", style.minForkFraction, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkFractionJitter", style.forkFractionJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkForward", style.forkForward, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkLateral", style.forkLateral, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkNormalJitter", style.forkNormalJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkNormalBias", style.forkNormalBias, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "bendFraction", style.bendFraction, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "bendSpread", style.bendSpread, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "widthReferenceLength", style.widthReferenceLength, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "minForkDistance", style.minForkDistance, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "holdFraction", style.holdFraction, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fadeFraction", style.fadeFraction, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fadeOpacity", style.fadeOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "maxWidthScale", style.maxWidthScale, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "peakOpacity", style.peakOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "endOpacity", style.endOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "targetHeight", style.targetHeight, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "coreSeconds", style.coreSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "forkSeconds", style.forkSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "lightSeconds", style.lightSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "sparkSeconds", style.sparkSeconds, error ) ) return false;
    Vec3 const start = inputs.m_localToWorldTransform.GetTranslation3D();
    Vec3 const end = inputs.m_endpoint + Vec3( 0.f, 0.f, style.targetHeight );
    float const length = ( end - start ).GetLength();
    float const birthStep = inputs.m_birthStep;
    if ( !std::isfinite( length ) || length < .04f || length > 128.f || !std::isfinite( birthStep ) || birthStep < 0.f || birthStep + .01f <= birthStep )
    {
        error = "Invalid lightning arc endpoints or birth step.";
        return false;
    }
    std::uint32_t nextSeed = seed + 0x9e3779b9u;
    std::uint32_t randomState = nextSeed == 0 ? 1u : nextSeed;
    auto const points = BuildLightningArcPath( start, end, length, randomState, style );
    float const widthScale = ( std::min )( style.maxWidthScale, length / style.widthReferenceLength );
    RecipeEmitterBatch batch( inputs.GetSelectedLayer() );
    for ( char const* role : { "glowLayer", "coreLayer", "forkLayer", "lightLayer", "sparkLayer" } )
    {
        auto const* layer = FindRecipeLayer( definition, role, error );
        if ( !layer ) return false;
        std::string_view const name( role );
        if ( !inputs.GetSelectedLayer().empty() && inputs.GetSelectedLayer() != layer->m_name ) continue;
        auto config = layer->m_config;
        float visibleSeconds = style.coreSeconds;
        if ( name == "forkLayer" ) visibleSeconds = style.forkSeconds;
        if ( name == "lightLayer" ) visibleSeconds = style.lightSeconds;
        if ( name == "sparkLayer" ) visibleSeconds = style.sparkSeconds;
        if ( !SetLightningArcLifetime( config, birthStep, visibleSeconds, style, error ) ) return false;
        if ( name == "lightLayer" || name == "sparkLayer" )
        {
            config.m_position = end + layer->m_offset;
            if ( !batch.Add( *layer, config, error ) ) return false;
            continue;
        }
        bool const isFork = name == "forkLayer";
        if ( isFork && length < style.minForkDistance ) continue;
        if ( !isFork )
        {
            config.m_ribbonWidthStart *= widthScale;
            config.m_ribbonWidthEnd *= widthScale;
            config.m_ribbonMaxPoints = static_cast< int >( points.size() );
        }
        if ( !ParticleEmitter::ValidateConfig( config, error ) ) return false;
        auto emitter = std::make_unique< ParticleEmitter >( config );
        for ( int index = 0; index < layer->m_burstCount; ++index )
        {
            auto path = isFork ? BuildLightningArcFork( points, length, index, layer->m_burstCount, randomState, style ) : points;
            for ( auto& point : path ) point += layer->m_offset;
            if ( !emitter->SpawnRibbonPath( path, error ) ) return false;
        }
        batch.AddPathEmitter( *layer, std::move( emitter ) );
    }
    if ( !batch.Publish( particles, nullptr, error ) ) return false;
    seed = nextSeed;
    return true;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningArc::OnExecute( Actor* targetActor, GameplayCueParameters const& params )
{
    auto const* definition = ParticleEffectDefinition::FindById( LIGHTNING_ARC_PARTICLE_EFFECT_ID );
    Character const* source = dynamic_cast< Character const* >( params.m_instigator );
    if ( !targetActor || !definition || !source || !source->m_game || !source->m_game->m_clock || !g_engine || !g_engine->m_particleSystem ) return;
    std::string error;
    ParticleEffectInputs inputs;
    inputs.m_localToWorldTransform.SetTranslation3D( params.m_location );
    inputs.m_endpoint = targetActor->m_position;
    double const seconds = source->m_game->m_clock->GetDeltaSeconds();
    if ( !std::isfinite( seconds ) || seconds < 0.0 || seconds > ( std::numeric_limits< float >::max )() ) return;
    inputs.m_birthStep = static_cast< float >( seconds );
    static std::uint32_t nextSeed = 0x61c88647u;
    PlayLightningArcRecipe( *g_engine->m_particleSystem, *definition, inputs, nextSeed, error );
}
