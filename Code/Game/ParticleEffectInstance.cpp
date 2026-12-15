#include "Game/ParticleEffectInstance.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/GameplayCue_LightningAOE.hpp"
#include "Engine/ParticleSystem/ParticleSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

//-----------------------------------------------------------------------------------------------
std::string const& ParticleEffectInputs::GetSelectedLayer() const
{
    static std::string const empty;
    return m_selectedLayer ? *m_selectedLayer : empty;
}

struct ParticleEffectInstance::State
{
    explicit State( std::vector< ParticleEffectLayer > const& layers );

    std::vector< ParticleEffectLayer > const    m_layers;
    ParticleSystem                              m_particles{ ParticleSystemConfig{ true } };
    std::vector< ParticleEmitter* >             m_emitters;
    ParticleEffectInputs                        m_inputs;
    ParticleEffectAttachment                    m_layerAttachment;
    AttachedParticleRecipe                      m_attachment;
    std::unique_ptr< GameplayCue_LightningAOE > m_storm;
    bool                                        m_actorDimensions = false;
    bool                                        m_recipe   = false;
    bool                                        m_stamping = false;
    std::string                                 m_error;
};

//-----------------------------------------------------------------------------------------------
ParticleEffectInstance::State::State( std::vector< ParticleEffectLayer > const& layers )
    : m_layers( layers )
    , m_emitters( layers.size(), nullptr )
{
}

//-----------------------------------------------------------------------------------------------
static bool ValidateParticleInputs( ParticleEffectInputs const& inputs, std::string& error )
{
    if ( !std::isfinite( inputs.m_uniformScale ) || inputs.m_uniformScale <= 0.f )
    {
        error = "Particle effect scale must be finite and positive.";
        return false;
    }
    for ( float value : inputs.m_localToWorldTransform.m_values )
    {
        if ( !std::isfinite( value ) )
        {
            error = "Particle effect transform must be finite.";
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateRecipeInputs( ParticleEffectInputs const& inputs, std::string& error, bool clampActorDimensions = false )
{
    if ( !ValidateParticleInputs( inputs, error ) ) return false;
    for ( float value : { inputs.m_areaRadius, inputs.m_range, inputs.m_angleDegrees, inputs.m_birthStep } )
    {
        if ( !std::isfinite( value ) || value < 0.f )
        {
            error = "Particle recipe dimensions and time must be finite and nonnegative.";
            return false;
        }
    }
    for ( float value : { inputs.m_actorRadius, inputs.m_actorHeight } )
    {
        if ( !std::isfinite( value ) || ( !clampActorDimensions && value < 0.f ) )
        {
            error = "Invalid actor dimensions for the particle recipe.";
            return false;
        }
    }
    for ( float value : { inputs.m_endpoint.x, inputs.m_endpoint.y, inputs.m_endpoint.z, inputs.m_velocity.x, inputs.m_velocity.y,
                          inputs.m_velocity.z, inputs.m_bearingDegrees.value_or( 0.f ) } )
    {
        if ( !std::isfinite( value ) )
        {
            error = "Particle recipe direction, velocity and endpoint must be finite.";
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool GetParticleLayerPosition( ParticleEffectLayer const& layer, ParticleEffectInputs const& inputs, Vec3& position, std::string& error,
                                      ParticleEffectScaleMode scaleMode = ParticleEffectScaleMode::Uniform )
{
    if ( scaleMode == ParticleEffectScaleMode::Area )
    {
        Vec3 const center = inputs.m_localToWorldTransform.GetTranslation3D();
        Vec3 const offset = ( center + layer.m_offset ) - center;
        position = center + offset * inputs.m_uniformScale;
        if ( layer.m_config.m_renderMode == ParticleRenderMode::GroundPlane ) position.z = center.z + offset.z;
    }
    else
    {
        position = inputs.m_localToWorldTransform.TransformPosition3D( layer.m_offset * inputs.m_uniformScale );
    }
    if ( !std::isfinite( position.x ) || !std::isfinite( position.y ) || !std::isfinite( position.z ) )
    {
        error = "Layer " + layer.m_name + ": transformed offset must be finite.";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static void SetEmitterPlacement( ParticleEmitterConfig& config, Vec3 const& position, ParticleEffectInputs const& inputs )
{
    config.m_position = position;
    if ( config.m_useLocalTransform )
    {
        config.m_localToWorldTransform = inputs.m_localToWorldTransform;
        config.m_localToWorldTransform.SetTranslation3D( position );
    }
}

//-----------------------------------------------------------------------------------------------
static bool UpdateEmitterPlacements( std::vector< ParticleEffectLayer > const& layers, std::vector< ParticleEmitter* > const& emitters,
                                     ParticleEffectInputs const& inputs, std::string& error )
{
    std::array< Vec3, PARTICLE_EFFECT_MAX_LAYERS > positions;
    for ( std::size_t index = 0; index < layers.size(); ++index )
    {
        if ( !GetParticleLayerPosition( layers[ index ], inputs, positions[ index ], error ) ) return false;
    }
    for ( std::size_t index = 0; index < emitters.size(); ++index )
    {
        if ( emitters[ index ] ) SetEmitterPlacement( emitters[ index ]->m_config, positions[ index ], inputs );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static void RetireFinishedEmitters( std::vector< ParticleEmitter* >& emitters )
{
    for ( ParticleEmitter*& emitter : emitters )
    {
        if ( emitter && emitter->IsFinished() ) emitter = nullptr;
    }
}

//-----------------------------------------------------------------------------------------------
static void ScaleParticleRange( FloatRange& range, float scale )
{
    range.m_min *= scale;
    range.m_max *= scale;
}

//-----------------------------------------------------------------------------------------------
static void ScaleEmitterDimensions( ParticleEmitterConfig& config, float scale, ParticleEffectScaleMode mode, bool scaleHelixAndRibbon = true )
{
    ScaleParticleRange( config.m_spawnOffsetZRange, scale );
    ScaleParticleRange( config.m_spawnRadiusRange, scale );
    ScaleParticleRange( config.m_radialSpeedRange, scale );
    ScaleParticleRange( config.m_tangentialSpeedRange, scale );
    ScaleParticleRange( config.m_verticalSpeedRange, scale );
    ScaleParticleRange( config.m_startSizeRange, scale );
    ScaleParticleRange( config.m_endSizeRange, scale );

    if ( mode != ParticleEffectScaleMode::ActorSize || config.m_motionMode == ParticleMotionMode::Directional )
    {
        ScaleParticleRange( config.m_spawnOffsetXRange, scale );
        ScaleParticleRange( config.m_spawnOffsetYRange, scale );
        ScaleParticleRange( config.m_speedRange, scale );
    }
    if ( mode != ParticleEffectScaleMode::ActorSize )
    {
        config.m_attractionStrength *= scale;
    }
    if ( !scaleHelixAndRibbon ) return;
    if ( mode == ParticleEffectScaleMode::Uniform || config.m_motionMode == ParticleMotionMode::Helix )
    {
        ScaleParticleRange( config.m_helixRadiusRange, scale );
        ScaleParticleRange( config.m_helixAxisRange, scale );
        ScaleParticleRange( config.m_helixAxisSpeedRange, scale );
    }
    if ( mode == ParticleEffectScaleMode::Uniform || config.m_renderMode == ParticleRenderMode::Ribbon )
    {
        config.m_ribbonWidthStart *= scale;
        config.m_ribbonWidthEnd   *= scale;
    }
}

struct AttachmentScale
{
    float m_horizontal = 1.f;
    float m_vertical   = 1.f;
};

//-----------------------------------------------------------------------------------------------
static bool BuildPlaybackConfigs( std::vector< ParticleEffectLayer > const& layers, ParticleEffectInputs const& inputs,
                                  std::vector< ParticleEmitterConfig >& configs, std::string& error,
                                  FiniteParticleEffectInputs const* finiteInputs = nullptr, AttachmentScale const* attachment = nullptr,
                                  bool positionOnlyArea = false )
{
    ParticleEffectScaleMode const scaleMode = finiteInputs ? finiteInputs->m_scaleMode : ParticleEffectScaleMode::Uniform;
    configs.reserve( layers.size() );
    for ( ParticleEffectLayer const& layer : layers )
    {
        if ( finiteInputs && layer.GetEmissionMode() == ParticleEmissionMode::UntilRemoved )
        {
            error = "Layer " + layer.m_name + ": finite playback requires Burst or finite Rate emission.";
            return false;
        }
        Vec3 position;
        if ( !GetParticleLayerPosition( layer, inputs, position, error, scaleMode ) ) return false;

        ParticleEmitterConfig& config = configs.emplace_back( layer.m_config );
        if ( positionOnlyArea ) config.m_position = position;
        else SetEmitterPlacement( config, position, inputs );
        if ( attachment )
        {
            float const horizontalScale = attachment->m_horizontal;
            float const verticalScale   = attachment->m_vertical;
            ScaleParticleRange( config.m_spawnOffsetXRange, horizontalScale );
            ScaleParticleRange( config.m_spawnOffsetYRange, horizontalScale );
            ScaleParticleRange( config.m_spawnOffsetZRange, verticalScale );
        }
        else
        {
            ScaleEmitterDimensions( config, inputs.m_uniformScale, scaleMode, !positionOnlyArea );
        }
        if ( finiteInputs && finiteInputs->m_directionMode == ParticleEffectDirectionMode::InputBearing )
        {
            config.m_yawRange.m_min += finiteInputs->m_bearingDegrees;
            config.m_yawRange.m_max += finiteInputs->m_bearingDegrees;
        }
        else if ( finiteInputs && finiteInputs->m_directionMode == ParticleEffectDirectionMode::Omnidirectional )
        {
            config.m_yawRange = ParticleEmitterConfig{}.m_yawRange;
        }
        if ( !ParticleEmitter::ValidateConfig( config, error ) )
        {
            error = "Layer " + layer.m_name + ": " + error;
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool PreparePlaybackEmitters( std::vector< ParticleEffectLayer > const& layers, std::vector< ParticleEmitterConfig > const& configs,
                                     std::vector< std::unique_ptr< ParticleEmitter > >& emitters, std::string& error )
{
    emitters.reserve( layers.size() );
    for ( std::size_t index = 0; index < layers.size(); ++index )
    {
        ParticleEffectLayer const& layer = layers[ index ];
        auto emitter = std::make_unique< ParticleEmitter >( configs[ index ] );
        if ( layer.GetEmissionMode() == ParticleEmissionMode::Burst )
        {
            emitter->SpawnBurst( layer.m_burstCount );
            if ( emitter->GetStats().m_particleCount != static_cast< std::size_t >( layer.m_burstCount ) )
            {
                error = "Could not spawn the authored burst for " + layer.m_name + ".";
                return false;
            }
        }
        emitters.push_back( std::move( emitter ) );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool PlayFiniteParticleEffect( ParticleSystem& particles, std::string const& assetId, FiniteParticleEffectInputs const& inputs, std::string& error )
{
    ParticleEffectDefinition const* definition = ParticleEffectDefinition::FindById( assetId );
    if ( !definition )
    {
        error = "Particle effect is missing from the cache: " + assetId;
        return false;
    }
    if ( inputs.m_scaleMode < ParticleEffectScaleMode::Uniform || inputs.m_scaleMode > ParticleEffectScaleMode::ActorSize ||
         inputs.m_directionMode < ParticleEffectDirectionMode::Authored || inputs.m_directionMode > ParticleEffectDirectionMode::Omnidirectional )
    {
        error = "Invalid particle effect scale or direction mode.";
        return false;
    }
    ParticleEffectInputs placement;
    placement.m_localToWorldTransform.SetTranslation3D( inputs.m_position );
    placement.m_uniformScale = inputs.m_scale;
    if ( !ValidateParticleInputs( placement, error ) ) return false;

    std::vector< ParticleEffectLayer > const& layers = definition->GetLayers();
    std::vector< ParticleEmitterConfig > configs;
    if ( !BuildPlaybackConfigs( layers, placement, configs, error, &inputs ) ) return false;

    std::vector< std::unique_ptr< ParticleEmitter > > emitters;
    if ( !PreparePlaybackEmitters( layers, configs, emitters, error ) ) return false;
    for ( auto& emitter : emitters )
    {
        particles.Spawn( emitter.get() );
        emitter.release();
    }
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ResolveHitImpactAsset( ParticleEffectDefinition const& base, float damage, bool critical, std::string& assetId, std::string& error )
{
    if ( !std::isfinite( damage ) || damage <= 0.f )
    {
        error = "Hit impact damage must be finite and positive.";
        return false;
    }
    float threshold;
    if ( !ReadRecipeParameter( base.GetRecipe(), "heavyDamageThreshold", threshold, error ) ) return false;
    assetId = HIT_IMPACT_PARTICLE_EFFECT_ID;
    if ( critical ) assetId = CRITICAL_HIT_IMPACT_PARTICLE_EFFECT_ID;
    else if ( damage >= threshold ) assetId = HEAVY_HIT_IMPACT_PARTICLE_EFFECT_ID;
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool PlayFiniteDefinition( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs,
                                  FiniteParticleEffectInputs const& finite, bool positionOnlyArea, std::string& error )
{
    auto const& layers = definition.GetLayers();
    std::vector< ParticleEmitterConfig > configs;
    if ( !BuildPlaybackConfigs( layers, inputs, configs, error, &finite, nullptr, positionOnlyArea ) ) return false;
    RecipeEmitterBatch batch( inputs.GetSelectedLayer() );
    for ( std::size_t index = 0; index < layers.size(); ++index )
    {
        if ( !batch.Add( layers[ index ], configs[ index ], error ) ) return false;
    }
    return batch.Publish( particles, nullptr, error );
}

//-----------------------------------------------------------------------------------------------
bool PlayAreaParticleEffect( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error )
{
    float referenceRadius;
    if ( !ReadRecipeParameter( definition.GetRecipe(), "referenceRadius", referenceRadius, error ) ) return false;
    ParticleEffectInputs placement = inputs;
    placement.m_uniformScale = inputs.m_areaRadius == 0.f ? 1.f : inputs.m_areaRadius / referenceRadius;
    if ( !ValidateParticleInputs( placement, error ) ) return false;
    FiniteParticleEffectInputs finite;
    finite.m_scaleMode = ParticleEffectScaleMode::Area;
    bool const positionOnlyArea = definition.GetAssetId() == FIRE_AOE_PARTICLE_EFFECT_ID || definition.GetAssetId() == FROST_AOE_PARTICLE_EFFECT_ID;
    return PlayFiniteDefinition( particles, definition, placement, finite, positionOnlyArea, error );
}

//-----------------------------------------------------------------------------------------------
static ParticleEffectAttachmentInputs MakeLayerAttachmentInputs( ParticleEffectInputs const& inputs )
{
    ParticleEffectAttachmentInputs attachment;
    attachment.m_localToWorldTransform = inputs.m_localToWorldTransform;
    attachment.m_physicsRadius = inputs.m_actorRadius;
    attachment.m_physicsHeight = inputs.m_actorHeight;
    attachment.m_velocity = inputs.m_velocity;
    return attachment;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectInstance::ParticleEffectInstance() = default;

//-----------------------------------------------------------------------------------------------
ParticleEffectInstance::~ParticleEffectInstance() = default;

//-----------------------------------------------------------------------------------------------
bool ParticleEffectInstance::Start( ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error )
{
    auto const& kind = definition.GetRecipe().m_kind;
    bool const isHit = kind == "HitImpact" || definition.GetAssetId() == HEAVY_HIT_IMPACT_PARTICLE_EFFECT_ID ||
                       definition.GetAssetId() == CRITICAL_HIT_IMPACT_PARTICLE_EFFECT_ID;
    if ( kind.empty() && !isHit ) return Start( definition.GetLayers(), inputs, error );
    if ( !ValidateRecipeInputs( inputs, error, kind == "ActorAttachment" ) ) return false;
    if ( !inputs.GetSelectedLayer().empty() )
    {
        bool found = false;
        for ( auto const& layer : definition.GetLayers() ) if ( layer.m_name == inputs.GetSelectedLayer() ) found = true;
        if ( !found )
        {
            error = "Unknown selected recipe layer.";
            return false;
        }
    }
    auto candidate = std::make_unique< State >( definition.GetLayers() );
    candidate->m_inputs = inputs;
    candidate->m_actorDimensions = kind == "ActorAttachment";
    candidate->m_recipe = true;
    if ( kind == "Area" )
    {
        if ( !PlayAreaParticleEffect( candidate->m_particles, definition, inputs, error ) ) return false;
    }
    else if ( isHit )
    {
        FiniteParticleEffectInputs finite;
        finite.m_directionMode = inputs.m_bearingDegrees ? ParticleEffectDirectionMode::InputBearing : ParticleEffectDirectionMode::Omnidirectional;
        finite.m_bearingDegrees = inputs.m_bearingDegrees.value_or( 0.f );
        if ( !PlayFiniteDefinition( candidate->m_particles, definition, inputs, finite, false, error ) ) return false;
    }
    else if ( kind == "ActorAttachment" || kind == "LightningProjectile" )
    {
        if ( !candidate->m_layerAttachment.Start( candidate->m_particles, definition, MakeLayerAttachmentInputs( inputs ),
                                                  inputs.GetSelectedLayer(), error ) ) return false;
    }
    else if ( kind == "LightningAOE" )
    {
        candidate->m_storm = std::make_unique< GameplayCue_LightningAOE >();
        if ( !candidate->m_storm->Play( definition, inputs.m_localToWorldTransform.GetTranslation3D(), inputs.m_areaRadius, error ) ) return false;
    }
    else if ( kind == "WindAOE" )
    {
        if ( !PlayWindAreaRecipe( candidate->m_particles, definition, inputs, error ) ) return false;
    }
    else if ( kind == "LightningArc" )
    {
        std::uint32_t seed = 0x61c88647u;
        if ( !PlayLightningArcRecipe( candidate->m_particles, definition, inputs, seed, error ) ) return false;
    }
    else
    {
        candidate->m_stamping = kind == "WindBlade";
        if ( !candidate->m_attachment.Start( candidate->m_particles, definition, inputs, error ) ) return false;
    }
    m_state = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectInstance::Start( std::vector< ParticleEffectLayer > const& layers, ParticleEffectInputs const& inputs, std::string& error )
{
    if ( layers.empty() || layers.size() > PARTICLE_EFFECT_MAX_LAYERS )
    {
        error = "Particle effects require 1 to 64 layers.";
        return false;
    }
    if ( !ValidateParticleInputs( inputs, error ) ) return false;
    for ( ParticleEffectLayer const& layer : layers )
    {
        if ( !layer.Validate( error ) ) return false;
    }

    std::vector< ParticleEmitterConfig > configs;
    if ( !BuildPlaybackConfigs( layers, inputs, configs, error ) ) return false;

    std::vector< std::unique_ptr< ParticleEmitter > > emitters;
    if ( !PreparePlaybackEmitters( layers, configs, emitters, error ) ) return false;
    auto candidate = std::make_unique< State >( layers );
    for ( std::size_t index = 0; index < emitters.size(); ++index )
    {
        candidate->m_particles.Spawn( emitters[ index ].get() );
        candidate->m_emitters[ index ] = emitters[ index ].release();
    }
    candidate->m_inputs = inputs;
    m_state = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectInstance::SetInputs( ParticleEffectInputs const& inputs, std::string& error )
{
    if ( m_state && m_state->m_recipe )
    {
        if ( !ValidateRecipeInputs( inputs, error, m_state->m_actorDimensions ) )
        {
            Stop();
            return false;
        }
        if ( inputs.GetSelectedLayer() != m_state->m_inputs.GetSelectedLayer() )
        {
            error = "Start a new particle recipe to change the selected layer.";
            return false;
        }
    }
    else if ( !ValidateParticleInputs( inputs, error ) ) return false;
    if ( !m_state )
    {
        error.clear();
        return true;
    }

    if ( m_state->m_recipe )
    {
        if ( m_state->m_layerAttachment.IsBound() &&
             !m_state->m_layerAttachment.SetInputs( MakeLayerAttachmentInputs( inputs ), error ) ) return false;
        m_state->m_inputs = inputs;
        error.clear();
        return true;
    }

    if ( inputs.m_uniformScale == m_state->m_inputs.m_uniformScale )
    {
        if ( !UpdateEmitterPlacements( m_state->m_layers, m_state->m_emitters, inputs, error ) ) return false;
    }
    else
    {
        std::vector< ParticleEmitterConfig > configs;
        if ( !BuildPlaybackConfigs( m_state->m_layers, inputs, configs, error ) ) return false;
        for ( std::size_t index = 0; index < m_state->m_emitters.size(); ++index )
        {
            ParticleEmitter* emitter = m_state->m_emitters[ index ];
            if ( emitter ) emitter->m_config = std::move( configs[ index ] );
        }
    }
    m_state->m_inputs = inputs;
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectInstance::Stop()
{
    if ( !m_state ) return;
    m_state->m_layerAttachment.Stop();
    m_state->m_attachment.Stop();
    if ( m_state->m_storm ) m_state->m_storm->Clear();
    m_state->m_particles.StopEmitting();
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectInstance::Clear()
{
    m_state.reset();
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectInstance::Update( float deltaSeconds )
{
    if ( !m_state ) return;
    if ( !std::isfinite( deltaSeconds ) || deltaSeconds < 0.f )
    {
        if ( m_state->m_recipe ) Stop();
        return;
    }
    if ( deltaSeconds == 0.f ) return;
    if ( m_state->m_attachment.IsBound() ) m_state->m_attachment.Advance( m_state->m_inputs, deltaSeconds, m_state->m_error );
    if ( m_state->m_storm ) m_state->m_storm->Update( deltaSeconds );
    m_state->m_particles.Update( deltaSeconds );
    if ( m_state->m_recipe ) ParticleEffectAttachment::RetireFinished( m_state->m_particles );
    RetireFinishedEmitters( m_state->m_emitters );
    m_state->m_particles.EndFrame();
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectInstance::Render( Camera const& camera ) const
{
    if ( !m_state ) return;
    m_state->m_particles.Render( camera );
    if ( m_state->m_storm ) m_state->m_storm->Render( camera );
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectInstance::IsFinished() const
{
    if ( m_state )
    {
        if ( m_state->m_storm && !m_state->m_storm->IsFinished() ) return false;
        if ( m_state->m_stamping && m_state->m_attachment.IsBound() ) return false;
        if ( m_state->m_recipe ) return m_state->m_particles.m_particleEmitters.empty();
        for ( ParticleEmitter const* emitter : m_state->m_emitters )
        {
            if ( emitter && !emitter->IsFinished() ) return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
ParticleSystemStats ParticleEffectInstance::GetStats() const
{
    return m_state ? m_state->m_particles.GetStats() : ParticleSystemStats{};
}

//-----------------------------------------------------------------------------------------------
struct AttachmentStyle
{
    float m_referenceRadius = ParticleEffectAttachmentInputs::REFERENCE_RADIUS;
    float m_referenceHeight = ParticleEffectAttachmentInputs::REFERENCE_HEIGHT;
    float m_minRadius       = 0.f;
    float m_minHeight       = 0.f;
    float m_yawOffset       = 0.f;
    float m_pitchOffset     = 0.f;
    float m_speedScale      = 1.f;
    bool  m_clampDimensions = false;
    bool  m_driveVelocity   = false;
    std::array< std::size_t, 2 > m_velocityLayers{ PARTICLE_EFFECT_MAX_LAYERS, PARTICLE_EFFECT_MAX_LAYERS };
};

//-----------------------------------------------------------------------------------------------
static bool ReadAttachmentStyle( ParticleEffectDefinition const& definition, std::vector< ParticleEffectLayer > const& layers,
                                 AttachmentStyle& style, std::string& error )
{
    auto const& recipe = definition.GetRecipe();
    if ( recipe.m_kind == "ActorAttachment" )
    {
        style.m_clampDimensions = true;
        return ReadRecipeParameter( recipe, "referenceRadius", style.m_referenceRadius, error ) &&
               ReadRecipeParameter( recipe, "referenceHeight", style.m_referenceHeight, error ) &&
               ReadRecipeParameter( recipe, "minRadius", style.m_minRadius, error ) &&
               ReadRecipeParameter( recipe, "minHeight", style.m_minHeight, error );
    }
    if ( recipe.m_kind != "LightningProjectile" ) return true;
    style.m_driveVelocity = true;
    std::size_t roleIndex = 0;
    for ( char const* role : { "haloLayer", "coreLayer" } )
    {
        auto const* layer = FindRecipeLayer( definition, role, error );
        if ( !layer ) return false;
        for ( std::size_t index = 0; index < layers.size(); ++index )
        {
            if ( layers[ index ].m_name == layer->m_name ) style.m_velocityLayers[ roleIndex ] = index;
        }
        ++roleIndex;
    }
    return ReadRecipeParameter( recipe, "yawOffset", style.m_yawOffset, error ) &&
           ReadRecipeParameter( recipe, "pitchOffset", style.m_pitchOffset, error ) &&
           ReadRecipeParameter( recipe, "speedScale", style.m_speedScale, error );
}

struct AttachmentMotion
{
    float m_yawDegrees   = 0.f;
    float m_pitchDegrees = 0.f;
    float m_speed        = 0.f;
};

//-----------------------------------------------------------------------------------------------
static bool ResolveAttachmentMotion( AttachmentStyle const& style, ParticleEffectAttachmentInputs const& inputs,
                                     std::optional< AttachmentMotion >& motion, std::string& error )
{
    if ( !style.m_driveVelocity || ( !inputs.m_motionSample && !inputs.m_velocity ) ) return true;
    ParticleMotionSample const sample = inputs.m_motionSample.value_or( ParticleMotionSample{ inputs.m_velocity.value_or( Vec3::ZERO ), 1.f } );
    if ( !std::isfinite( sample.m_seconds ) || sample.m_seconds <= 0.f )
    {
        error = "Particle projectile sample duration must be finite and positive.";
        return false;
    }
    float const distance = sample.m_displacement.GetLength();
    if ( distance == 0.f ) return true;
    float const speed = distance / sample.m_seconds;
    motion.emplace();
    motion->m_yawDegrees   = sample.m_displacement.GetOrientationAboutZDegrees() + style.m_yawOffset;
    motion->m_pitchDegrees = style.m_pitchOffset;
    motion->m_speed        = speed * style.m_speedScale;
    if ( !std::isfinite( motion->m_speed ) || !std::isfinite( motion->m_yawDegrees ) )
    {
        error = "Particle projectile velocity must produce finite angles and speed.";
        return false;
    }
    return true;
}

struct ParticleEffectAttachment::State
{
    using WorldBindings = std::multimap< ParticleSystem*, std::weak_ptr< State > >;

    State( std::vector< ParticleEffectLayer > const& layers, ParticleEffectAttachmentInputs const& inputs );

    static WorldBindings                        s_worldBindings;
    std::optional< WorldBindings::iterator >    m_binding;
    std::vector< ParticleEffectLayer > const    m_layers;
    std::vector< ParticleEmitter* >             m_emitters;
    AttachmentStyle                             m_style;
    ParticleEffectAttachmentInputs              m_inputs;
};

ParticleEffectAttachment::State::WorldBindings ParticleEffectAttachment::State::s_worldBindings;

//-----------------------------------------------------------------------------------------------
ParticleEffectAttachment::State::State( std::vector< ParticleEffectLayer > const& layers, ParticleEffectAttachmentInputs const& inputs )
    : m_layers( layers )
    , m_emitters( layers.size(), nullptr )
    , m_inputs( inputs )
{
}

//-----------------------------------------------------------------------------------------------
static bool GetAttachmentPlacement( ParticleEffectAttachmentInputs const& inputs, AttachmentStyle const& style, ParticleEffectInputs& placement,
                                    AttachmentScale& scale, std::string& error )
{
    float radius = inputs.m_physicsRadius.value_or( style.m_referenceRadius );
    float height = inputs.m_physicsHeight.value_or( style.m_referenceHeight );
    if ( !std::isfinite( radius ) || !std::isfinite( height ) )
    {
        error = "Particle attachment dimensions must be finite.";
        return false;
    }
    if ( style.m_clampDimensions )
    {
        if ( inputs.m_physicsRadius ) radius = ( std::max )( radius, style.m_minRadius );
        if ( inputs.m_physicsHeight ) height = ( std::max )( height, style.m_minHeight );
    }
    scale.m_horizontal = radius / style.m_referenceRadius;
    scale.m_vertical   = height / style.m_referenceHeight;
    if ( !std::isfinite( scale.m_horizontal ) || !std::isfinite( scale.m_vertical ) || scale.m_horizontal <= 0.f || scale.m_vertical <= 0.f )
    {
        error = "Particle attachment scale must be finite and positive.";
        return false;
    }
    placement.m_localToWorldTransform = inputs.m_localToWorldTransform;
    return ValidateParticleInputs( placement, error );
}

//-----------------------------------------------------------------------------------------------
static bool ReserveWorldEmitterSlots( ParticleSystem& particles, std::size_t count, std::string& error )
{
    auto& slots = particles.m_particleEmitters;
    if ( count > slots.max_size() - slots.size() )
    {
        error = "Particle attachment exceeds world emitter capacity.";
        return false;
    }
    std::size_t const required = slots.size() + count;
    if ( required > slots.capacity() )
    {
        std::size_t const growth = ( std::min )( slots.capacity() / 2, slots.max_size() - slots.capacity() );
        slots.reserve( ( std::max )( required, slots.capacity() + growth ) );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectAttachment::~ParticleEffectAttachment()
{
    Stop();
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectAttachment::Start( ParticleSystem& particles, std::string const& assetId, ParticleEffectAttachmentInputs const& inputs, std::string& error )
{
    ParticleEffectDefinition const* definition = ParticleEffectDefinition::FindById( assetId );
    if ( !definition )
    {
        error = "Particle effect is missing from the cache: " + assetId;
        return false;
    }
    return StartDefinition( particles, *definition, inputs, {}, error );
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectAttachment::Start( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectAttachmentInputs const& inputs,
                                      std::string const& selectedLayer, std::string& error )
{
    return StartDefinition( particles, definition, inputs, selectedLayer, error );
}

//-----------------------------------------------------------------------------------------------
static void ApplyAttachmentMotion( ParticleEmitterConfig& config, AttachmentMotion const& input )
{
    config.m_yawRange   = FloatRange( input.m_yawDegrees, input.m_yawDegrees );
    config.m_pitchRange = FloatRange( input.m_pitchDegrees, input.m_pitchDegrees );
    config.m_speedRange = FloatRange( input.m_speed, input.m_speed );
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectAttachment::StartDefinition( ParticleSystem& particles, ParticleEffectDefinition const& definition,
                                                ParticleEffectAttachmentInputs const& inputs, std::string const& selectedLayer, std::string& error )
{
    std::vector< ParticleEffectLayer > selected;
    if ( !selectedLayer.empty() )
    {
        for ( auto const& layer : definition.GetLayers() ) if ( layer.m_name == selectedLayer ) selected.push_back( layer );
        if ( selected.empty() )
        {
            error = "Unknown attachment layer: " + selectedLayer;
            return false;
        }
    }
    auto const& layers = selectedLayer.empty() ? definition.GetLayers() : selected;
    auto candidate = std::make_shared< State >( layers, inputs );
    if ( !ReadAttachmentStyle( definition, layers, candidate->m_style, error ) ) return false;
    ParticleEffectInputs placement;
    AttachmentScale scale;
    if ( !GetAttachmentPlacement( inputs, candidate->m_style, placement, scale, error ) ) return false;
    std::optional< AttachmentMotion > motion;
    if ( !ResolveAttachmentMotion( candidate->m_style, inputs, motion, error ) ) return false;
    std::vector< ParticleEmitterConfig > configs;
    if ( !BuildPlaybackConfigs( layers, placement, configs, error, nullptr, &scale ) ) return false;
    if ( motion )
    {
        for ( std::size_t index : candidate->m_style.m_velocityLayers )
        {
            if ( index >= layers.size() ) continue;
            ApplyAttachmentMotion( configs[ index ], *motion );
        }
    }
    std::vector< std::unique_ptr< ParticleEmitter > > emitters;
    if ( !PreparePlaybackEmitters( layers, configs, emitters, error ) ) return false;

    if ( !ReserveWorldEmitterSlots( particles, emitters.size(), error ) ) return false;
    candidate->m_binding = State::s_worldBindings.emplace( &particles, candidate );
    Stop();
    for ( std::size_t index = 0; index < emitters.size(); ++index )
    {
        particles.Spawn( emitters[ index ].get() );
        candidate->m_emitters[ index ] = emitters[ index ].release();
    }
    m_state = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectAttachment::SetInputs( ParticleEffectAttachmentInputs const& inputs, std::string& error )
{
    ParticleEffectInputs placement;
    AttachmentScale scale;
    AttachmentStyle const defaultStyle;
    AttachmentStyle const& style = m_state ? m_state->m_style : defaultStyle;
    if ( !GetAttachmentPlacement( inputs, style, placement, scale, error ) ) return false;
    if ( IsBound() )
    {
        std::optional< AttachmentMotion > motion;
        if ( !ResolveAttachmentMotion( style, inputs, motion, error ) ) return false;

        bool const resize = inputs.m_physicsRadius != m_state->m_inputs.m_physicsRadius || inputs.m_physicsHeight != m_state->m_inputs.m_physicsHeight;
        if ( resize )
        {
            for ( auto const& layer : m_state->m_layers )
            {
                auto const& config = layer.m_config;
                for ( float value : { config.m_spawnOffsetXRange.m_min * scale.m_horizontal, config.m_spawnOffsetXRange.m_max * scale.m_horizontal,
                                      config.m_spawnOffsetYRange.m_min * scale.m_horizontal, config.m_spawnOffsetYRange.m_max * scale.m_horizontal,
                                      config.m_spawnOffsetZRange.m_min * scale.m_vertical, config.m_spawnOffsetZRange.m_max * scale.m_vertical } )
                {
                    if ( !std::isfinite( value ) )
                    {
                        error = "Particle attachment dimensions overflow the authored offsets.";
                        return false;
                    }
                }
            }
        }
        if ( !UpdateEmitterPlacements( m_state->m_layers, m_state->m_emitters, placement, error ) ) return false;
        if ( resize )
        {
            for ( std::size_t index = 0; index < m_state->m_emitters.size(); ++index )
            {
                ParticleEmitter* emitter = m_state->m_emitters[ index ];
                if ( !emitter ) continue;
                auto const& authored = m_state->m_layers[ index ].m_config;
                auto& config = emitter->m_config;
                config.m_spawnOffsetXRange = authored.m_spawnOffsetXRange;
                config.m_spawnOffsetYRange = authored.m_spawnOffsetYRange;
                config.m_spawnOffsetZRange = authored.m_spawnOffsetZRange;
                ScaleParticleRange( config.m_spawnOffsetXRange, scale.m_horizontal );
                ScaleParticleRange( config.m_spawnOffsetYRange, scale.m_horizontal );
                ScaleParticleRange( config.m_spawnOffsetZRange, scale.m_vertical );
            }
        }
        if ( motion )
        {
            for ( std::size_t index : style.m_velocityLayers )
            {
                if ( index >= m_state->m_emitters.size() || !m_state->m_emitters[ index ] ) continue;
                ApplyAttachmentMotion( m_state->m_emitters[ index ]->m_config, *motion );
            }
        }
        m_state->m_inputs = inputs;
    }
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectAttachment::Stop()
{
    if ( IsBound() )
    {
        State::s_worldBindings.erase( *m_state->m_binding );
        for ( ParticleEmitter* emitter : m_state->m_emitters )
        {
            if ( emitter ) emitter->StopEmitting();
        }
    }
    m_state.reset();
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectAttachment::IsBound() const
{
    return m_state && m_state->m_binding.has_value();
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectAttachment::RetireFinished( ParticleSystem& particles )
{
    AttachedParticleRecipe::RetireFinished( particles );
    auto const range = State::s_worldBindings.equal_range( &particles );
    for ( auto binding = range.first; binding != range.second; ++binding )
    {
        if ( auto state = binding->second.lock() ) RetireFinishedEmitters( state->m_emitters );
    }
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectAttachment::DetachWorld( ParticleSystem& particles )
{
    AttachedParticleRecipe::DetachWorld( particles );
    auto const range = State::s_worldBindings.equal_range( &particles );
    for ( auto binding = range.first; binding != range.second; ++binding )
    {
        if ( auto state = binding->second.lock() )
        {
            state->m_emitters.clear();
            state->m_binding.reset();
        }
    }
    State::s_worldBindings.erase( range.first, range.second );
}

//-----------------------------------------------------------------------------------------------
ParticleEffectLayer const* FindRecipeLayer( ParticleEffectDefinition const& definition, char const* role, std::string& error )
{
    std::string name;
    if ( !ReadRecipeParameter( definition.GetRecipe(), role, name, error ) ) return nullptr;
    for ( auto const& layer : definition.GetLayers() ) if ( layer.m_name == name ) return &layer;
    error = "Unresolved particle recipe layer " + name;
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
bool RecipeEmitterBatch::Add( ParticleEffectLayer const& layer, ParticleEmitterConfig const& config, std::string& error )
{
    if ( !m_selectedLayer.empty() && m_selectedLayer != layer.m_name ) return AddPathEmitter( layer, nullptr );
    if ( !ParticleEmitter::ValidateConfig( config, error ) ) return false;
    auto emitter = std::make_unique< ParticleEmitter >( config );
    if ( layer.m_burstCount > 0 )
    {
        emitter->SpawnBurst( layer.m_burstCount );
        if ( emitter->GetStats().m_particleCount != static_cast< std::size_t >( layer.m_burstCount ) )
        {
            error = "Particle recipe burst exceeds its template capacity.";
            return false;
        }
    }
    return AddPathEmitter( layer, std::move( emitter ) );
}

//-----------------------------------------------------------------------------------------------
bool RecipeEmitterBatch::AddPathEmitter( ParticleEffectLayer const& layer, std::unique_ptr< ParticleEmitter > emitter )
{
    if ( !m_selectedLayer.empty() && m_selectedLayer != layer.m_name ) emitter.reset();
    m_emitters.push_back( std::move( emitter ) );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool RecipeEmitterBatch::Publish( ParticleSystem& particles, std::vector< ParticleEmitter* >* handles, std::string& error )
{
    if ( !ReserveWorldEmitterSlots( particles, m_emitters.size(), error ) ) return false;
    if ( handles ) handles->reserve( m_emitters.size() );
    for ( auto& emitter : m_emitters )
    {
        if ( handles ) handles->push_back( emitter.get() );
        if ( emitter ) particles.Spawn( emitter.release() );
    }
    error.clear();
    return true;
}

struct AttachedParticleRecipe::State
{
    using Bindings = std::multimap< ParticleSystem*, std::weak_ptr< State > >;
    static Bindings s_bindings;

    enum class Kind
    {
        Projectile,
        Breath,
        Displacement,
        Blade
    };

    Kind                                m_kind         = Kind::Projectile;
    ParticleSystem*                     m_particles    = nullptr;
    std::optional< Bindings::iterator > m_binding;
    std::vector< ParticleEmitter* >     m_emitters;
    std::vector< Vec3 >                 m_offsets;
    std::vector< float >                m_spreads;
    Vec3                                m_previousPosition;
    float                               m_threshold    = 0.f;
    float                               m_spacing      = 0.f;
    float                               m_minRate      = 0.f;
    float                               m_maxRate      = 0.f;
    float                               m_upperScale   = 0.f;
    float                               m_upperMin     = 0.f;
    float                               m_groundHeight = 0.f;
    WindBladeStyle                      m_blade;
    double                              m_wakeSeconds  = 0.0;
};
AttachedParticleRecipe::State::Bindings AttachedParticleRecipe::State::s_bindings;

//-----------------------------------------------------------------------------------------------
AttachedParticleRecipe::~AttachedParticleRecipe()
{
    Stop();
}

//-----------------------------------------------------------------------------------------------
bool AttachedParticleRecipe::Start( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error )
{
    if ( !ValidateRecipeInputs( inputs, error ) ) return false;
    auto candidate = std::make_shared< State >();
    auto const& recipe = definition.GetRecipe();
    RecipeEmitterBatch batch( inputs.GetSelectedLayer() );
    Vec3 const origin = inputs.m_localToWorldTransform.GetTranslation3D();
    candidate->m_previousPosition = origin;
    std::vector< char const* > roles;
    float rangeScale = 1.f;
    float angleScale = 1.f;
    float radius = inputs.m_actorRadius;
    float height = inputs.m_actorHeight;
    if ( recipe.m_kind == "WindBlade" )
    {
        candidate->m_kind = State::Kind::Blade;
        if ( !ReadWindBladeStyle( definition, candidate->m_blade, error ) ) return false;
    }
    else if ( recipe.m_kind == "WindProjectile" )
    {
        roles = { "shell", "fragment", "trail" };
        if ( !ReadRecipeParameter( recipe, "movementThreshold", candidate->m_threshold, error ) ||
             !ReadRecipeParameter( recipe, "trailSpacing", candidate->m_spacing, error ) ||
             !ReadRecipeParameter( recipe, "minRate", candidate->m_minRate, error ) ||
             !ReadRecipeParameter( recipe, "maxRate", candidate->m_maxRate, error ) ) return false;
    }
    else if ( recipe.m_kind == "Breath" )
    {
        roles = { "smoke", "fire", "core", "ember" };
        candidate->m_kind = State::Kind::Breath;
        float referenceRange, referenceAngle;
        if ( !ReadRecipeParameter( recipe, "referenceRange", referenceRange, error ) ||
             !ReadRecipeParameter( recipe, "referenceAngle", referenceAngle, error ) ) return false;
        rangeScale = inputs.m_range / referenceRange;
        angleScale = inputs.m_angleDegrees / referenceAngle;
    }
    else if ( recipe.m_kind == "WindDisplacement" )
    {
        roles = { "ground", "wind", "leaf" };
        candidate->m_kind = State::Kind::Displacement;
        float minRadius, minHeight;
        if ( !ReadRecipeParameter( recipe, "minRadius", minRadius, error ) ||
             !ReadRecipeParameter( recipe, "minHeight", minHeight, error ) ||
             !ReadRecipeParameter( recipe, "upperHeightScale", candidate->m_upperScale, error ) ||
             !ReadRecipeParameter( recipe, "minUpperHeight", candidate->m_upperMin, error ) ||
             !ReadRecipeParameter( recipe, "groundHeight", candidate->m_groundHeight, error ) ) return false;
        radius = ( std::max )( radius, minRadius );
        height = ( std::max )( height, minHeight );
    }
    else
    {
        error = "Unknown attached particle recipe.";
        return false;
    }
    float const yaw = inputs.m_bearingDegrees.value_or( inputs.m_localToWorldTransform.GetIBasis3D().GetOrientationAboutZDegrees() );
    Vec3 const forward( CosDegrees( yaw ), SinDegrees( yaw ), 0.f );
    for ( std::string const role : roles )
    {
        auto const* layer = FindRecipeLayer( definition, ( role + "Layer" ).c_str(), error );
        if ( !layer ) return false;
        auto config = layer->m_config;
        Vec3 offset = layer->m_offset;
        float spread = 0.f;
        config.m_position = origin + offset;
        if ( candidate->m_kind == State::Kind::Breath )
        {
            float forwardOffset = 0.f;
            float heightOffset = 0.f;
            if ( !ReadRecipeParameter( recipe, ( role + "Spread" ).c_str(), spread, error ) ||
                 !ReadRecipeParameter( recipe, ( role + "Forward" ).c_str(), forwardOffset, error ) ||
                 !ReadRecipeParameter( recipe, ( role + "Height" ).c_str(), heightOffset, error ) ) return false;
            offset.x += forwardOffset * rangeScale;
            offset.z += heightOffset;
            spread *= angleScale;
            ScaleParticleRange( config.m_speedRange, rangeScale );
            config.m_position = origin + forward * offset.x + Vec3( 0.f, offset.y, offset.z );
            config.m_yawRange = FloatRange( yaw - spread, yaw + spread );
        }
        else if ( candidate->m_kind == State::Kind::Displacement )
        {
            if ( role == "ground" )
            {
                ScaleParticleRange( config.m_startSizeRange, radius );
                ScaleParticleRange( config.m_endSizeRange, radius );
                config.m_position.z += candidate->m_groundHeight;
            }
            else
            {
                ScaleParticleRange( config.m_spawnRadiusRange, radius );
                ScaleParticleRange( config.m_spawnOffsetZRange, height );
                config.m_position.z += ( std::max )( inputs.m_actorHeight * candidate->m_upperScale, candidate->m_upperMin );
            }
        }
        else if ( role == "trail" ) config.m_spawnRate = 0.f;
        candidate->m_offsets.push_back( offset );
        candidate->m_spreads.push_back( spread );
        if ( !batch.Add( *layer, config, error ) ) return false;
    }
    if ( !ReserveWorldEmitterSlots( particles, roles.size(), error ) ) return false;
    candidate->m_emitters.reserve( roles.size() );
    candidate->m_binding = State::s_bindings.emplace( &particles, candidate );
    candidate->m_particles = &particles;
    if ( !batch.Publish( particles, &candidate->m_emitters, error ) )
    {
        State::s_bindings.erase( *candidate->m_binding );
        return false;
    }
    Stop();
    m_state = std::move( candidate );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool AttachedParticleRecipe::Advance( ParticleEffectInputs const& inputs, double seconds, std::string& error )
{
    if ( !IsBound() || !ValidateRecipeInputs( inputs, error ) || !std::isfinite( seconds ) || seconds < 0.0 )
    {
        Stop();
        if ( error.empty() ) error = "Invalid particle recipe update.";
        return false;
    }
    State& state = *m_state;
    if ( state.m_kind == State::Kind::Blade )
    {
        if ( StampWindBlade( *state.m_particles, state.m_blade, inputs, seconds, state.m_wakeSeconds, error ) ) return true;
        Stop();
        return false;
    }
    Vec3 const position = inputs.m_localToWorldTransform.GetTranslation3D();
    float const yaw = inputs.m_bearingDegrees.value_or( inputs.m_localToWorldTransform.GetIBasis3D().GetOrientationAboutZDegrees() );
    Vec3 const forward( CosDegrees( yaw ), SinDegrees( yaw ), 0.f );
    float const distance = ( position - state.m_previousPosition ).GetLength();
    std::array< Vec3, PARTICLE_EFFECT_MAX_LAYERS > positions;
    for ( std::size_t index = 0; index < state.m_offsets.size(); ++index )
    {
        Vec3 const offset = state.m_offsets[index];
        Vec3 point = position + offset;
        if ( state.m_kind == State::Kind::Breath ) point = position + forward * offset.x + Vec3( 0.f, offset.y, offset.z );
        if ( state.m_kind == State::Kind::Displacement )
            point.z += index == 0 ? state.m_groundHeight : ( std::max )( inputs.m_actorHeight * state.m_upperScale, state.m_upperMin );
        if ( !std::isfinite( point.x ) || !std::isfinite( point.y ) || !std::isfinite( point.z ) || !std::isfinite( distance ) )
        {
            error = "Particle recipe pose exceeded finite coordinates.";
            Stop();
            return false;
        }
        positions[index] = point;
    }
    for ( std::size_t index = 0; index < state.m_emitters.size(); ++index )
    {
        if ( !state.m_emitters[index] ) continue;
        auto& config = state.m_emitters[index]->m_config;
        config.m_position = positions[index];
        if ( state.m_kind == State::Kind::Breath ) config.m_yawRange = FloatRange( yaw - state.m_spreads[index], yaw + state.m_spreads[index] );
        if ( state.m_kind == State::Kind::Projectile && index == 2 )
        {
            config.m_spawnRate = 0.f;
            if ( distance > state.m_threshold && seconds > 0.0 )
                config.m_spawnRate = std::clamp( distance / static_cast< float >( seconds ) / state.m_spacing, state.m_minRate, state.m_maxRate );
        }
    }
    state.m_previousPosition = position;
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
void AttachedParticleRecipe::Stop()
{
    if ( IsBound() )
    {
        State::s_bindings.erase( *m_state->m_binding );
        for ( auto* emitter : m_state->m_emitters ) if ( emitter ) emitter->StopEmitting();
    }
    m_state.reset();
}

//-----------------------------------------------------------------------------------------------
bool AttachedParticleRecipe::IsBound() const
{
    return m_state && m_state->m_binding.has_value();
}

//-----------------------------------------------------------------------------------------------
void AttachedParticleRecipe::RetireFinished( ParticleSystem& particles )
{
    auto const range = State::s_bindings.equal_range( &particles );
    for ( auto it = range.first; it != range.second; ++it )
        if ( auto state = it->second.lock() ) RetireFinishedEmitters( state->m_emitters );
}

//-----------------------------------------------------------------------------------------------
void AttachedParticleRecipe::DetachWorld( ParticleSystem& particles )
{
    auto const range = State::s_bindings.equal_range( &particles );
    for ( auto it = range.first; it != range.second; ++it )
    {
        if ( auto state = it->second.lock() )
        {
            state->m_emitters.clear();
            state->m_binding.reset();
            state->m_particles = nullptr;
        }
    }
    State::s_bindings.erase( range.first, range.second );
}
