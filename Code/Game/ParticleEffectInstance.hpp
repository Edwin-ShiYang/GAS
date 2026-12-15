#pragma once

#include "Game/ParticleEffectDefinition.hpp"
#include "Engine/Math/Mat44.hpp"
#include "Engine/Math/Vec3.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Camera;
class ParticleEffectDefinition;
class ParticleSystem;
struct ParticleEffectLayer;
struct ParticleSystemStats;

template< typename Value >
bool ReadRecipeParameter( ParticleEffectRecipe const& recipe, char const* name, Value& destination, std::string& error )
{
    auto const* parameter = recipe.FindParam( name );
    auto const* value = parameter ? std::get_if< Value >( &parameter->m_value ) : nullptr;
    if ( !value )
    {
        error = std::string( "Missing or invalid recipe parameter " ) + name;
        return false;
    }
    destination = *value;
    return true;
}

struct ParticleEffectInputs
{
    Mat44                  m_localToWorldTransform;
    float                  m_uniformScale = 1.f;
    float                  m_areaRadius   = 2.5f;
    float                  m_actorRadius  = 0.5f;
    float                  m_actorHeight  = 1.f;
    float                  m_range        = 4.4f;
    float                  m_angleDegrees = 12.f;
    Vec3                   m_endpoint     = Vec3( 2.f, 0.f, 1.f );
    Vec3                   m_velocity     = Vec3( 5.f, 0.f, 0.f );
    std::optional< float > m_bearingDegrees;
    float                  m_birthStep    = 0.f;
    std::optional< std::string > m_selectedLayer;

    std::string const& GetSelectedLayer() const;
};

class RecipeEmitterBatch
{
public:
    explicit RecipeEmitterBatch( std::string const& selectedLayer ) : m_selectedLayer( selectedLayer ) {}
    bool Add( ParticleEffectLayer const& layer, ParticleEmitterConfig const& config, std::string& error );
    bool AddPathEmitter( ParticleEffectLayer const& layer, std::unique_ptr< ParticleEmitter > emitter );
    bool Publish( ParticleSystem& particles, std::vector< ParticleEmitter* >* handles, std::string& error );

private:
    std::string const&                                m_selectedLayer;
    std::vector< std::unique_ptr< ParticleEmitter > > m_emitters;
};

ParticleEffectLayer const* FindRecipeLayer( ParticleEffectDefinition const& definition, char const* role, std::string& error );
bool PlayWindAreaRecipe( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error );
bool PlayLightningArcRecipe( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs,
                             std::uint32_t& seed, std::string& error );

bool PlayAreaParticleEffect( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error );
bool ResolveHitImpactAsset( ParticleEffectDefinition const& base, float damage, bool critical, std::string& assetId, std::string& error );

struct WindBladeStyle
{
    ParticleEffectLayer m_glow;
    ParticleEffectLayer m_body;
    ParticleEffectLayer m_wake;
    float               m_canvasScale        = 0.f;
    float               m_bodyHeadingOffset  = 0.f;
    float               m_tipDepth           = 0.f;
    float               m_tipSpan            = 0.f;
    float               m_maxWakeFadeSeconds = 0.f;
    float               m_wakeTravelScale    = 0.f;
    float               m_wakePeriodFraction = 0.f;
    float               m_maxWakeFrequency   = 0.f;
    float               m_wispHeadingOffset  = 0.f;
    float               m_wispOffset         = 0.f;
};

bool ReadWindBladeStyle( ParticleEffectDefinition const& definition, WindBladeStyle& style, std::string& error );
bool StampWindBlade( ParticleSystem& particles, WindBladeStyle const& style, ParticleEffectInputs const& inputs,
                     double seconds, double& wakeSeconds, std::string& error );

class AttachedParticleRecipe
{
public:
    AttachedParticleRecipe() = default;
    ~AttachedParticleRecipe();
    AttachedParticleRecipe( AttachedParticleRecipe const& ) = delete;
    AttachedParticleRecipe& operator=( AttachedParticleRecipe const& ) = delete;

    bool Start( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error );
    bool Advance( ParticleEffectInputs const& inputs, double seconds, std::string& error );
    void Stop();
    bool IsBound() const;
    static void RetireFinished( ParticleSystem& particles );
    static void DetachWorld( ParticleSystem& particles );

private:
    struct State;
    std::shared_ptr< State > m_state;
};

enum class ParticleEffectScaleMode
{
    Uniform,
    Area,
    ActorSize
};

enum class ParticleEffectDirectionMode
{
    Authored,
    InputBearing,
    Omnidirectional
};

struct FiniteParticleEffectInputs
{
    Vec3                        m_position       = Vec3::ZERO;
    float                       m_scale          = 1.f;
    ParticleEffectScaleMode     m_scaleMode      = ParticleEffectScaleMode::Uniform;
    ParticleEffectDirectionMode m_directionMode  = ParticleEffectDirectionMode::Authored;
    float                       m_bearingDegrees = 0.f;
};

bool PlayFiniteParticleEffect( ParticleSystem& particles, std::string const& assetId, FiniteParticleEffectInputs const& inputs, std::string& error );

struct ParticleMotionSample
{
    Vec3  m_displacement;
    float m_seconds;
};

struct ParticleEffectAttachmentInputs
{
    static constexpr float REFERENCE_RADIUS = 0.5f;
    static constexpr float REFERENCE_HEIGHT = 1.f;

    Mat44                                 m_localToWorldTransform;
    std::optional< float >                m_physicsRadius;
    std::optional< float >                m_physicsHeight;
    std::optional< Vec3 >                 m_velocity;
    std::optional< ParticleMotionSample > m_motionSample;
};

class ParticleEffectAttachment
{
    struct State;

public:
    ParticleEffectAttachment() = default;
    ~ParticleEffectAttachment();

    ParticleEffectAttachment( ParticleEffectAttachment const& )            = delete;
    ParticleEffectAttachment& operator=( ParticleEffectAttachment const& ) = delete;

    bool        Start( ParticleSystem& particles, std::string const& assetId, ParticleEffectAttachmentInputs const& inputs, std::string& error );
    bool        Start( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectAttachmentInputs const& inputs,
                       std::string const& selectedLayer, std::string& error );
    bool        SetInputs( ParticleEffectAttachmentInputs const& inputs, std::string& error );
    void        Stop();
    bool        IsBound() const;
    static void RetireFinished( ParticleSystem& particles );
    static void DetachWorld( ParticleSystem& particles );

private:
    bool StartDefinition( ParticleSystem& particles, ParticleEffectDefinition const& definition, ParticleEffectAttachmentInputs const& inputs,
                          std::string const& selectedLayer, std::string& error );
    std::shared_ptr< State > m_state;
};

class ParticleEffectInstance
{
public:
    ParticleEffectInstance();
    ~ParticleEffectInstance();

    bool                Start( ParticleEffectDefinition const& definition, ParticleEffectInputs const& inputs, std::string& error );
    bool                Start( std::vector< ParticleEffectLayer > const& layers, ParticleEffectInputs const& inputs, std::string& error );
    bool                SetInputs( ParticleEffectInputs const& inputs, std::string& error );
    void                Stop();
    void                Clear();
    void                Update( float deltaSeconds );
    void                Render( Camera const& camera ) const;
    bool                IsFinished() const;
    ParticleSystemStats GetStats() const;

private:
    struct State;
    std::unique_ptr< State > m_state;
};
