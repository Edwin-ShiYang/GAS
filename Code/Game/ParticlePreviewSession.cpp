#include "Game/ParticlePreviewSession.hpp"
#include "Game/ParticleEffectDefinition.hpp"
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/Math/IntVec2.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/ParticleSystem/ParticleSystem.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/Renderer.hpp"
#include "Engine/Renderer/RendererTexture.hpp"
#include "Engine/Window/Window.hpp"

#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#ifdef OPAQUE
#undef OPAQUE
#endif

enum class ParticlePreviewCommand
{
    None,
    Play,
    Stop
};

struct ParticlePreviewSession::State
{
    void Start( ParticleEffectDefinition definition, std::vector< ParticleEffectLayer > layers, std::string selectedLayer );
    void UpdateStatus();
    bool UpdateAttachmentInputs( float elapsedSeconds );
    void UpdateCamera();
    void RenderScene( Renderer& renderer ) const;

    std::vector< ParticleEffectLayer >        m_requestedLayers;
    std::vector< ParticleEffectLayer >        m_snapshot;
    ParticleEffectDefinition                  m_requestedDefinition;
    ParticleEffectDefinition                  m_snapshotDefinition;
    std::string                               m_requestedLayer;
    ParticleEffectInputs                      m_inputs;
    ParticlePreviewInputs                     m_requestedInputs;
    std::string                               m_inputError;
    std::unique_ptr< ParticleEffectInstance > m_effect;
    ParticlePreviewCommand                    m_command = ParticlePreviewCommand::None;
    ParticlePreviewStatus                     m_status;
    Camera                                    m_camera;
    std::unique_ptr< RenderTexture >          m_output;
    IntVec2                                   m_outputSize;
    bool                                      m_visible           = false;
    bool                                      m_needsRender       = false;
    bool                                      m_hasRenderedOutput = false;
    bool                                      m_cameraReady       = false;
};

//-----------------------------------------------------------------------------------------------
static Renderer* GetParticlePreviewRenderer()
{
    if ( !g_engine || !g_engine->m_window || !g_engine->m_window->GetHwnd() )
    {
        return nullptr;
    }

    Renderer* renderer = g_engine->m_render;
    if ( !renderer || !renderer->m_device || !renderer->m_deviceContext || !renderer->m_renderTargetView ||
         !renderer->m_hdrRenderTexture || !renderer->m_defaultShader || !g_defaultWhiteTexture )
    {
        return nullptr;
    }

    return renderer;
}

//-----------------------------------------------------------------------------------------------
static void RestoreParticlePreviewRenderState( Renderer& renderer )
{
    renderer.BindBackBuffer();
    for ( int slot = 0; slot < static_cast< int >( ShaderResourceSlot::COUNT ); ++slot )
    {
        renderer.UnbindTexture( static_cast< ShaderResourceSlot >( slot ) );
    }
    renderer.BindShader( ShaderType::Default );
    renderer.BindTexture( nullptr );
    renderer.ResetSamplerModes();
    renderer.SetModelConstants();
    renderer.SetMaterialConstants();
    renderer.SetBlendMode( BlendMode::ALPHA );
    renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
    renderer.SetDepthMode( DepthMode::DISABLED );
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::State::Start( ParticleEffectDefinition definition, std::vector< ParticleEffectLayer > layers, std::string selectedLayer )
{
    std::string error;
    if ( definition.GetRecipe().m_kind == "HitImpact" && selectedLayer.empty() )
    {
        std::string assetId;
        if ( !ResolveHitImpactAsset( definition, m_requestedInputs.m_hitDamage, m_requestedInputs.m_critical, assetId, error ) )
        {
            m_status.m_error = error;
            return;
        }
        if ( assetId != HIT_IMPACT_PARTICLE_EFFECT_ID )
        {
            ParticleEffectDefinition const* variant = ParticleEffectDefinition::FindById( assetId );
            if ( !variant )
            {
                m_status.m_error = "The selected hit effect is missing: " + assetId;
                return;
            }
            definition = *variant;
            layers = definition.GetLayers();
        }
    }
    bool const recipe = !definition.GetRecipe().m_kind.empty();
    if ( layers.empty() && !recipe )
    {
        m_status.m_error = "The particle asset has no layers to preview.";
        return;
    }

    auto effect = std::make_unique< ParticleEffectInstance >();
    ParticleEffectInputs inputs;
    inputs.m_selectedLayer = selectedLayer;
    inputs.m_birthStep = 1.f / 60.f;
    inputs.m_areaRadius  = m_requestedInputs.m_areaRadius;
    inputs.m_actorRadius = m_requestedInputs.m_actorRadius;
    inputs.m_actorHeight = m_requestedInputs.m_actorHeight;
    inputs.m_endpoint    = Vec3( 2.f, 0.f, 0.f );
    if ( definition.GetRecipe().m_kind == "LightningProjectile" )
    {
        inputs.m_velocity = Vec3( 0.7f, 0.f, 0.f ) * ( 3.14159265f / 3.f );
    }
    bool const hitVariant = definition.GetAssetId() == HEAVY_HIT_IMPACT_PARTICLE_EFFECT_ID ||
                            definition.GetAssetId() == CRITICAL_HIT_IMPACT_PARTICLE_EFFECT_ID;
    bool const fullDefinition = recipe || hitVariant || selectedLayer.empty();
    bool const started = fullDefinition ? effect->Start( definition, inputs, error ) : effect->Start( layers, inputs, error );
    if ( !started )
    {
        m_status.m_error = error;
        return;
    }

    m_effect                 = std::move( effect );
    m_snapshot               = std::move( layers );
    m_snapshotDefinition     = std::move( definition );
    m_inputs                 = std::move( inputs );
    m_inputError.clear();
    m_status                 = {};
    m_status.m_hasSnapshot   = true;
    m_status.m_assetName     = m_snapshotDefinition.GetName();
    m_needsRender            = true;
    m_cameraReady            = false;
    if ( m_outputSize.x > 0 && m_outputSize.y > 0 ) UpdateCamera();
    UpdateStatus();
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::State::UpdateStatus()
{
    ParticleSystemStats const stats = m_effect->GetStats();
    m_status.m_running       = !m_effect->IsFinished();
    m_status.m_particleCount = static_cast< int >( stats.m_particleCount );
    m_status.m_emitterCount  = static_cast< int >( stats.m_emitterCount );
}

//-----------------------------------------------------------------------------------------------
bool ParticlePreviewSession::State::UpdateAttachmentInputs( float elapsedSeconds )
{
    std::string const& recipe = m_snapshotDefinition.GetRecipe().m_kind;
    bool hasAttachmentInput = recipe == "WindProjectile" || recipe == "WindBlade" || recipe == "Breath" || recipe == "WindDisplacement" ||
                              recipe == "ActorAttachment" || recipe == "LightningProjectile";
    for ( ParticleEffectLayer const& layer : m_snapshot )
    {
        if ( layer.m_config.m_useLocalSpace || layer.m_config.m_useLocalTransform )
        {
            hasAttachmentInput = true;
            break;
        }
    }
    if ( !hasAttachmentInput )
    {
        return true;
    }
    if ( !std::isfinite( elapsedSeconds ) )
    {
        m_status.m_error = "The particle preview time must be finite.";
        return false;
    }

    float const phaseDegrees = std::fmod( elapsedSeconds, 6.f ) * 60.f;
    ParticleEffectInputs& inputs = m_inputs;
    inputs.m_localToWorldTransform = Mat44::MakeZRotationDegrees( phaseDegrees );
    inputs.m_localToWorldTransform.SetTranslation3D(
        Vec3( 0.7f * SinDegrees( phaseDegrees ), 0.4f * ( 1.f - CosDegrees( phaseDegrees ) ), 0.f ) );
    if ( !recipe.empty() )
    {
        inputs.m_velocity = Vec3( 0.7f * CosDegrees( phaseDegrees ), 0.4f * SinDegrees( phaseDegrees ), 0.f ) * ( 3.14159265f / 3.f );
    }
    if ( !m_effect->SetInputs( inputs, m_inputError ) )
    {
        m_status.m_error = m_inputError;
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static double PreviewRecipeNumber( ParticleEffectRecipe const& recipe, char const* name )
{
    auto const* parameter = recipe.FindParam( name );
    float const* value = parameter ? std::get_if< float >( &parameter->m_value ) : nullptr;
    return value ? static_cast< double >( *value ) : 0.0;
}

//-----------------------------------------------------------------------------------------------
static void FrameLightningPreview( ParticleEffectRecipe const& recipe, float areaRadiusValue, float aspect, Vec3& focus, float& distance )
{
    double const areaRadius = static_cast< double >( areaRadiusValue );
    double const scale = areaRadius / PreviewRecipeNumber( recipe, "referenceRadius" );
    double const life = PreviewRecipeNumber( recipe, "fragmentLife" ) + PreviewRecipeNumber( recipe, "fragmentLifeJitter" );
    double const branchX = PreviewRecipeNumber( recipe, "branchFirstX" ) + PreviewRecipeNumber( recipe, "branchFirstJitter" ) +
                           PreviewRecipeNumber( recipe, "branchSecondX" ) + PreviewRecipeNumber( recipe, "branchSecondJitter" );
    double const star = ( std::max )( PreviewRecipeNumber( recipe, "starOuterRadius" ), PreviewRecipeNumber( recipe, "starInnerRadius" ) ) *
                        ( std::max )( 1.0, PreviewRecipeNumber( recipe, "starGlowScale" ) ) *
                        ( 1.0 + PreviewRecipeNumber( recipe, "starGrowth" ) * PreviewRecipeNumber( recipe, "impactSeconds" ) );
    double const fragments = ( PreviewRecipeNumber( recipe, "fragmentSpeed" ) + PreviewRecipeNumber( recipe, "fragmentSpeedJitter" ) ) * life;
    double const arcs = PreviewRecipeNumber( recipe, "arcStartRadius" ) + PreviewRecipeNumber( recipe, "arcBendRadius" ) +
                        PreviewRecipeNumber( recipe, "arcBendOffset" ) + PreviewRecipeNumber( recipe, "arcEndRadius" );
    double const width = ( std::max )( PreviewRecipeNumber( recipe, "glowWidth" ), PreviewRecipeNumber( recipe, "coreWidth" ) ) *
                         ( std::max )( 1.0, PreviewRecipeNumber( recipe, "branchWidth" ) ) +
                         PreviewRecipeNumber( recipe, "fragmentWidth" ) + PreviewRecipeNumber( recipe, "arcWidth" );
    double const reach = areaRadius * PreviewRecipeNumber( recipe, "landingRadius" ) + scale *
        ( PreviewRecipeNumber( recipe, "jitterX" ) + PreviewRecipeNumber( recipe, "jitterY" ) + branchX +
          PreviewRecipeNumber( recipe, "branchLateralJitter" ) + star + fragments + arcs + width );
    double const floor = PreviewRecipeNumber( recipe, "channelFloor" );
    double const channel = floor + PreviewRecipeNumber( recipe, "channelHeight" ) * scale;
    double const bottom = ( std::min )( floor, channel ) - scale *
        ( PreviewRecipeNumber( recipe, "branchFirstDrop" ) + PreviewRecipeNumber( recipe, "branchSecondDrop" ) + width );
    double const fragmentTop = PreviewRecipeNumber( recipe, "impactFloor" ) + scale * life *
        ( PreviewRecipeNumber( recipe, "fragmentLift" ) + PreviewRecipeNumber( recipe, "fragmentLiftJitter" ) );
    double const top = ( std::max )( ( std::max )( floor, channel ), fragmentTop ) + width * scale;
    double const halfHeight = ( top - bottom ) * 0.5;
    double const radius = std::sqrt( reach * reach * 2.0 + halfHeight * halfHeight );
    focus.z = static_cast< float >( ( top + bottom ) * 0.5 );
    distance = static_cast< float >( ( std::max )( static_cast< double >( distance ),
        radius * 1.1 / ( static_cast< double >( SinDegrees( 21.f ) ) * ( std::min )( 1.0, static_cast< double >( aspect ) ) ) ) );
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::State::UpdateCamera()
{
    float const aspect = static_cast< float >( m_outputSize.x ) / static_cast< float >( m_outputSize.y );
    float distance = 6.8f / ( std::min )( 1.f, aspect );
    Vec3 focus( 0.f, 0.f, 0.25f );
    auto const& recipe = m_snapshotDefinition.GetRecipe();
    if ( recipe.m_kind == "LightningAOE" )
    {
        FrameLightningPreview( recipe, m_inputs.m_areaRadius, aspect, focus, distance );
    }
    else if ( recipe.m_kind == "WindAOE" )
    {
        double const scale = static_cast< double >( m_inputs.m_areaRadius ) / PreviewRecipeNumber( recipe, "referenceRadius" );
        double const base = PreviewRecipeNumber( recipe, "baseHeight" ) * scale;
        double const tip = base + PreviewRecipeNumber( recipe, "heightGrowth" ) * scale;
        double const bottom = ( std::min )( 0.0, ( std::min )( base, tip ) );
        double const top = ( std::max )( 4.0 * scale, ( std::max )( base, tip ) );
        double const height = top - bottom;
        focus.z = static_cast< float >( ( top + bottom ) * 0.5 );
        distance = static_cast< float >( ( std::max )( static_cast< double >( distance ),
            ( std::abs( height ) + 4.0 * scale ) * 1.8 / ( std::min )( 1.0, static_cast< double >( aspect ) ) ) );
    }
    if ( recipe.m_kind == "Area" )
    {
        double const scale = m_inputs.m_areaRadius / PreviewRecipeNumber( recipe, "referenceRadius" );
        distance = static_cast< float >( ( std::max )( static_cast< double >( distance ), 6.8 * scale / ( std::min )( 1.f, aspect ) ) );
    }
    else if ( recipe.m_kind == "ActorAttachment" )
    {
        double const radius = ( std::max )( static_cast< double >( m_inputs.m_actorRadius ), PreviewRecipeNumber( recipe, "minRadius" ) );
        double const height = ( std::max )( static_cast< double >( m_inputs.m_actorHeight ), PreviewRecipeNumber( recipe, "minHeight" ) );
        double const scale = ( std::max )( radius / PreviewRecipeNumber( recipe, "referenceRadius" ), height / PreviewRecipeNumber( recipe, "referenceHeight" ) );
        distance = static_cast< float >( ( std::max )( static_cast< double >( distance ), 6.8 * scale / ( std::min )( 1.f, aspect ) ) );
    }
    else if ( recipe.m_kind == "LightningArc" )
    {
        double const targetHeight = PreviewRecipeNumber( recipe, "targetHeight" );
        double const extent = std::hypot( static_cast< double >( m_inputs.m_endpoint.x ), targetHeight );
        focus = Vec3( m_inputs.m_endpoint.x * 0.5f, m_inputs.m_endpoint.y * 0.5f, static_cast< float >( targetHeight * 0.5 ) );
        distance = static_cast< float >( ( std::max )( static_cast< double >( distance ), extent * 1.8 / ( std::min )( 1.f, aspect ) ) );
    }
    if ( !std::isfinite( distance ) || !std::isfinite( focus.z ) || distance <= 0.f || distance > 1.e20f )
    {
        m_status.m_error = "The particle preview bounds exceed the camera range.";
        m_cameraReady = false;
        m_hasRenderedOutput = false;
        return;
    }
    m_cameraReady = true;
    EulerAngles const orientation( 70.f, 50.f, 0.f );
    m_camera.SetCameraToRenderTransform( Mat44::MakeCameraToRenderTransform() );
    m_camera.SetPerspectiveView( aspect, 42.f, 0.1f, ( std::max )( 100.f, distance * 3.f ) );
    m_camera.SetPositionAndOrientation( focus - orientation.GetForwardDir_IFwd_JLeft_KUp() * distance, orientation );
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::State::RenderScene( Renderer& renderer ) const
{
    renderer.ResetSamplerModes();
    renderer.SetBlendMode( BlendMode::OPAQUE );
    renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
    renderer.SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
    renderer.SetMaterialConstants();

    renderer.BeginHDRPass();
    renderer.BeginCamera( m_camera );
    m_effect->Render( m_camera );
    renderer.EndCamera( m_camera );
    renderer.EndHDRPass();

    renderer.SetBlendMode( BlendMode::OPAQUE );
    renderer.SetDepthMode( DepthMode::DISABLED );
    renderer.BeginBrightPass();
    renderer.SetBloomConstants();
    renderer.DrawFullQuad();
    renderer.EndBrightPass();

    renderer.BeginHorizontalBlurPass();
    renderer.DrawFullQuad();
    renderer.EndHorizontalBlurPass();

    renderer.BeginVerticalBlurPass();
    renderer.DrawFullQuad();
    renderer.EndVerticalBlurPass();

    renderer.BeginToneMappingPass( *m_output );
    renderer.SetToneMappingConstants();
    renderer.DrawFullQuad();
    renderer.EndToneMappingPass();
}

//-----------------------------------------------------------------------------------------------
ParticlePreviewSession::ParticlePreviewSession()
    : m_state( std::make_unique< State >() )
{
}

//-----------------------------------------------------------------------------------------------
ParticlePreviewSession::~ParticlePreviewSession() = default;

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::PrepareFrame( bool hasGame )
{
    m_state->m_visible = false;
    if ( hasGame || !m_state->m_status.m_hasSnapshot )
    {
        return;
    }

    Renderer* renderer = GetParticlePreviewRenderer();
    if ( !renderer )
    {
        return;
    }

    IntVec2 const size = g_engine->m_window->GetClientDimensions();
    if ( size.x <= 0 || size.y <= 0 || size.x > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || size.y > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION )
    {
        return;
    }
    if ( !m_state->m_output || size != m_state->m_outputSize )
    {
        m_state->m_output = renderer->CreateRenderTexture(
            static_cast< unsigned int >( size.x ), static_cast< unsigned int >( size.y ), DXGI_FORMAT_R8G8B8A8_UNORM );
        m_state->m_outputSize  = size;
        m_state->m_needsRender = true;
        m_state->m_hasRenderedOutput = false;
        m_state->UpdateCamera();
    }
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::SetVisible( bool visible )
{
    m_state->m_visible = visible;
}

//-----------------------------------------------------------------------------------------------
bool ParticlePreviewSession::IsVisible() const
{
    return m_state->m_visible;
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::RequestPlay( ParticleEffectDefinition const& definition )
{
    RequestPlay( definition, ParticlePreviewInputs{} );
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::RequestPlay( ParticleEffectDefinition const& definition, ParticlePreviewInputs const& inputs )
{
    m_state->m_requestedInputs = inputs;
    m_state->m_requestedDefinition = definition;
    m_state->m_requestedLayer.clear();
    m_state->m_requestedLayers = definition.GetLayers();
    m_state->m_command         = ParticlePreviewCommand::Play;
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::RequestPlayLayer( ParticleEffectDefinition const& definition, std::size_t layerIndex )
{
    RequestPlayLayer( definition, layerIndex, ParticlePreviewInputs{} );
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::RequestPlayLayer( ParticleEffectDefinition const& definition, std::size_t layerIndex, ParticlePreviewInputs const& inputs )
{
    auto const& layers = definition.GetLayers();
    if ( layerIndex >= layers.size() )
    {
        m_state->m_requestedLayers.clear();
        if ( m_state->m_command == ParticlePreviewCommand::Play )
        {
            m_state->m_command = ParticlePreviewCommand::None;
        }
        m_state->m_status.m_error = "The selected particle layer is unavailable.";
        return;
    }

    m_state->m_requestedInputs = inputs;
    m_state->m_requestedDefinition = definition;
    m_state->m_requestedLayer = layers[ layerIndex ].m_name;
    m_state->m_requestedLayers.assign( 1, layers[ layerIndex ] );
    m_state->m_command = ParticlePreviewCommand::Play;
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::RequestStop()
{
    m_state->m_command = ParticlePreviewCommand::Stop;
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::Update( bool hasGame )
{
    ParticlePreviewCommand const command = std::exchange( m_state->m_command, ParticlePreviewCommand::None );
    if ( hasGame || !m_state->m_visible || command == ParticlePreviewCommand::Stop )
    {
        Stop();
        return;
    }
    if ( command == ParticlePreviewCommand::Play )
    {
        std::vector< ParticleEffectLayer > layers;
        layers.swap( m_state->m_requestedLayers );
        m_state->Start( std::move( m_state->m_requestedDefinition ), std::move( layers ), std::move( m_state->m_requestedLayer ) );
        return;
    }
    if ( !m_state->m_status.m_running )
    {
        return;
    }

    float const deltaSeconds = static_cast< float >( Clock::GetSystemClock().GetDeltaSeconds() );
    if ( std::isfinite( deltaSeconds ) && deltaSeconds > 0.f )
    {
        float const elapsedSeconds = m_state->m_status.m_elapsedSeconds + deltaSeconds;
        if ( !m_state->UpdateAttachmentInputs( elapsedSeconds ) )
        {
            return;
        }
        m_state->m_effect->Update( deltaSeconds );
        m_state->m_status.m_elapsedSeconds = elapsedSeconds;
        m_state->m_needsRender = true;
        m_state->UpdateStatus();
    }
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::Render() const
{
    if ( !m_state->m_visible || !m_state->m_effect || !m_state->m_output || !m_state->m_needsRender || !m_state->m_cameraReady )
    {
        return;
    }

    Renderer* renderer = GetParticlePreviewRenderer();
    if ( !renderer || g_engine->m_window->GetClientDimensions() != m_state->m_outputSize )
    {
        return;
    }

    m_state->m_needsRender = false;
    try
    {
        m_state->RenderScene( *renderer );
    }
    catch ( ... )
    {
        RestoreParticlePreviewRenderState( *renderer );
        m_state->m_status.m_error = "Could not render the particle preview.";
        return;
    }

    RestoreParticlePreviewRenderState( *renderer );
    m_state->m_hasRenderedOutput = true;
}

//-----------------------------------------------------------------------------------------------
void ParticlePreviewSession::Stop()
{
    m_state->m_command = ParticlePreviewCommand::None;
    m_state->m_requestedLayers.clear();
    m_state->m_snapshot.clear();
    m_state->m_requestedDefinition = {};
    m_state->m_snapshotDefinition  = {};
    m_state->m_requestedLayer.clear();
    m_state->m_inputs = {};
    m_state->m_inputError.clear();
    m_state->m_cameraReady = false;
    m_state->m_effect.reset();
    m_state->m_status      = {};
    m_state->m_visible     = false;
    m_state->m_needsRender = false;
}

//-----------------------------------------------------------------------------------------------
ParticlePreviewStatus const& ParticlePreviewSession::GetStatus() const
{
    return m_state->m_status;
}

//-----------------------------------------------------------------------------------------------
ID3D11ShaderResourceView* ParticlePreviewSession::GetImage() const
{
    Renderer* renderer = GetParticlePreviewRenderer();
    if ( !renderer || !m_state->m_output || !m_state->m_hasRenderedOutput )
    {
        return nullptr;
    }

    return renderer->GetShaderResourceView( *m_state->m_output );
}

//-----------------------------------------------------------------------------------------------
float ParticlePreviewSession::GetImageAspect() const
{
    if ( m_state->m_outputSize.y <= 0 )
    {
        return 16.f / 9.f;
    }

    return static_cast< float >( m_state->m_outputSize.x ) / static_cast< float >( m_state->m_outputSize.y );
}
