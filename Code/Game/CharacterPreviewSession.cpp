#include "Game/CharacterPreviewSession.hpp"
#include "Game/GameCommon.hpp"
#include "Game/SkeletalMeshDefinition.hpp"

#include "Engine/Animation/AnimationGraphDefinition.hpp"
#include "Engine/Animation/AnimationSequence.hpp"
#include "Engine/Animation/AnimationSetDefinition.hpp"
#include "Engine/Animation/Animator.hpp"
#include "Engine/Core/Clock.hpp"
#include "Engine/Core/Engine.hpp"
#include "Engine/GameFramework/Actor.hpp"
#include "Engine/GameFramework/SkeletalMeshComponent.hpp"
#include "Engine/Math/IntVec2.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Model/ModelAssets.hpp"
#include "Engine/Model/ModelImporter.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/ConstantBuffer.hpp"
#include "Engine/Renderer/RenderConstants.hpp"
#include "Engine/Renderer/Renderer.hpp"
#include "Engine/Renderer/RendererTexture.hpp"
#include "Engine/Window/Window.hpp"

#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <utility>

#ifdef OPAQUE
#undef OPAQUE
#endif

enum class CharacterPreviewCommand
{
    None,
    Play,
    Pause,
    Replay
};

class CharacterPreviewActor : public Actor
{
public:
    Mat44 GetModelToWorldTransform() const override;

    Mat44 m_toEngineMatrix;
};

struct CharacterPreviewCacheReader
{
    explicit CharacterPreviewCacheReader( std::string const& path );
    bool Read( void* output, std::uint64_t bytes );
    bool Skip( std::uint64_t bytes );
    bool ReadCount( unsigned int& count, unsigned int limit );
    bool ReadString( std::string& value );

    std::ifstream m_stream;
    std::uint64_t m_remaining = 0;
};

struct CharacterPreviewRenderScope
{
    explicit CharacterPreviewRenderScope( Renderer& renderer );
    ~CharacterPreviewRenderScope();

    Renderer& m_renderer;
    D3D11_VIEWPORT m_viewports[ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE ] = {};
    UINT m_viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11Buffer* m_vertexLightBuffer = nullptr;
    ID3D11Buffer* m_pixelLightBuffer  = nullptr;
};

struct CharacterPreviewSession::State
{
    bool Start();
    bool SelectAnimation( std::string const& sequenceId );
    bool SamplePose();
    void ClearModel();
    void InvalidateOutput();
    void UpdateCamera();
    void RenderScene( Renderer& renderer ) const;

    CharacterPreviewRequest                                          m_request;
    CharacterPreviewStatus                                           m_status;
    std::vector< std::string >                                       m_animations;
    std::map< std::string, std::unique_ptr< AnimationSequence const > > m_clips;
    std::map< std::string, bool >                                    m_looping;
    std::map< std::string, bool >                                    m_rootMotion;
    std::unique_ptr< SkeletalModel const >                            m_model;
    std::unique_ptr< CharacterPreviewActor >                          m_actor;
    SkeletalMeshComponent*                                            m_mesh = nullptr;
    AnimationSequence const*                                         m_clip = nullptr;
    SkeletalMeshDefinition                                            m_meshDefinition;
    std::unique_ptr< ConstantBuffer >                                 m_lightBuffer;
    std::unique_ptr< RenderTexture >                                  m_output;
    IntVec2                                                           m_outputSize;
    Camera                                                            m_camera;
    Vec3                                                              m_focus;
    Vec3                                                              m_rootAnchor;
    float                                                             m_radius       = 1.f;
    float                                                             m_yawDegrees   = 150.f;
    float                                                             m_pitchDegrees = 12.f;
    float                                                             m_zoomScale    = 1.f;
    int                                                               m_rootJoint    = -1;
    bool                                                              m_hasRequest        = false;
    bool                                                              m_showRequested     = false;
    bool                                                              m_visible           = false;
    bool                                                              m_hasGame           = false;
    bool                                                              m_needsRender       = false;
    bool                                                              m_hasRenderedOutput = false;
    bool                                                              m_cameraReady       = false;
    std::string                                                       m_requestedAnimation;
    CharacterPreviewCommand                                           m_command = CharacterPreviewCommand::None;
};

//-----------------------------------------------------------------------------------------------
Mat44 CharacterPreviewActor::GetModelToWorldTransform() const
{
    Mat44 transform = Actor::GetModelToWorldTransform();
    transform.Append( m_toEngineMatrix );
    return transform;
}

//-----------------------------------------------------------------------------------------------
CharacterPreviewCacheReader::CharacterPreviewCacheReader( std::string const& path )
    : m_stream( path, std::ios::binary | std::ios::ate )
{
    if ( m_stream )
    {
        std::streamoff const length = m_stream.tellg();
        if ( length > 0 && length <= 512 * 1024 * 1024 )
        {
            m_remaining = static_cast< std::uint64_t >( length );
            m_stream.seekg( 0 );
        }
    }
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewCacheReader::Read( void* output, std::uint64_t bytes )
{
    if ( !m_stream || bytes > m_remaining )
    {
        return false;
    }
    if ( bytes > 0 )
    {
        m_stream.read( static_cast< char* >( output ), static_cast< std::streamsize >( bytes ) );
    }
    if ( !m_stream )
    {
        return false;
    }
    m_remaining -= bytes;
    return true;
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewCacheReader::Skip( std::uint64_t bytes )
{
    if ( !m_stream || bytes > m_remaining )
    {
        return false;
    }
    m_stream.seekg( static_cast< std::streamoff >( bytes ), std::ios::cur );
    if ( !m_stream )
    {
        return false;
    }
    m_remaining -= bytes;
    return true;
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewCacheReader::ReadCount( unsigned int& count, unsigned int limit )
{
    return Read( &count, sizeof( count ) ) && count <= limit;
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewCacheReader::ReadString( std::string& value )
{
    unsigned int length = 0;
    if ( !ReadCount( length, 4096 ) || length > m_remaining )
    {
        return false;
    }
    value.resize( length );
    return Read( value.data(), length ) && value.find( '\0' ) == std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool IsCharacterPreviewFile( std::string const& path )
{
    std::filesystem::path const file = std::filesystem::path( path ).lexically_normal();
    if ( path.empty() || file.is_absolute() || file.has_root_name() || file.has_root_directory() )
    {
        return false;
    }
    for ( auto const& part : file )
    {
        if ( part == ".." )
        {
            return false;
        }
    }
    std::error_code error;
    return std::filesystem::is_regular_file( file, error ) && !error;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateCharacterPreviewMeshCache( std::string const& path )
{
    if ( !IsCharacterPreviewFile( path + ".skmesh" ) )
    {
        return false;
    }
    CharacterPreviewCacheReader reader( path + ".skmesh" );
    char header[ 6 ] = {};
    unsigned int version = 0;
    unsigned int count   = 0;
    if ( !reader.Read( header, sizeof( header ) ) || std::memcmp( header, "SKMESH", 6 ) != 0 ||
         !reader.Read( &version, sizeof( version ) ) || version != 1 || !reader.ReadCount( count, 4096 ) || count == 0 )
    {
        return false;
    }
    for ( unsigned int material = 0; material < count; ++material )
    {
        for ( unsigned int texture = 0; texture < 6; ++texture )
        {
            std::string texturePath;
            if ( !reader.ReadString( texturePath ) || ( !texturePath.empty() && !IsCharacterPreviewFile( texturePath ) ) )
            {
                return false;
            }
        }
    }
    if ( !reader.ReadCount( count, 16384 ) || count == 0 )
    {
        return false;
    }
    for ( unsigned int node = 0; node < count; ++node )
    {
        std::string name;
        unsigned int references = 0;
        if ( !reader.ReadString( name ) || !reader.Skip( sizeof( float ) * 32 ) ||
             !reader.ReadCount( references, 16384 ) || !reader.Skip( std::uint64_t( references ) * sizeof( unsigned int ) ) ||
             !reader.ReadCount( references, 4096 ) || !reader.Skip( std::uint64_t( references ) * sizeof( unsigned int ) ) )
        {
            return false;
        }
    }
    if ( !reader.ReadCount( count, 128 ) || count == 0 )
    {
        return false;
    }
    for ( unsigned int joint = 0; joint < count; ++joint )
    {
        std::string name;
        if ( !reader.ReadString( name ) || !reader.Skip( sizeof( float ) * 32 ) )
        {
            return false;
        }
    }
    if ( !reader.ReadCount( count, 4096 ) || count == 0 )
    {
        return false;
    }
    for ( unsigned int section = 0; section < count; ++section )
    {
        unsigned int elements = 0;
        if ( !reader.Skip( sizeof( unsigned int ) ) || !reader.ReadCount( elements, 4000000 ) || elements == 0 ||
             !reader.Skip( std::uint64_t( elements ) * sizeof( Vertex_Skinned ) ) ||
             !reader.ReadCount( elements, 12000000 ) || elements == 0 ||
             !reader.Skip( std::uint64_t( elements ) * sizeof( unsigned int ) ) )
        {
            return false;
        }
    }
    return reader.m_remaining == 0;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateCharacterPreviewAnimationCache( std::string const& path )
{
    if ( !IsCharacterPreviewFile( path + ".anim" ) )
    {
        return false;
    }
    CharacterPreviewCacheReader reader( path + ".anim" );
    char header[ 4 ] = {};
    unsigned int version = 0;
    unsigned int tracks  = 0;
    std::string name;
    if ( !reader.Read( header, sizeof( header ) ) || std::memcmp( header, "ANIM", 4 ) != 0 ||
         !reader.Read( &version, sizeof( version ) ) || version != 1 || !reader.ReadString( name ) ||
         !reader.Skip( sizeof( float ) * 3 + sizeof( unsigned char ) ) || !reader.ReadCount( tracks, 16384 ) || tracks == 0 )
    {
        return false;
    }
    for ( unsigned int track = 0; track < tracks; ++track )
    {
        std::string joint;
        std::string interpolation;
        if ( !reader.ReadString( joint ) || !reader.ReadString( interpolation ) || !reader.Skip( sizeof( int ) ) )
        {
            return false;
        }
        for ( unsigned int channel = 0; channel < 3; ++channel )
        {
            unsigned int keys = 0;
            unsigned int const values = channel == 1 ? 5 : 4;
            if ( !reader.ReadCount( keys, 1000000 ) || keys == 0 || !reader.Skip( std::uint64_t( keys ) * sizeof( float ) * values ) )
            {
                return false;
            }
        }
    }
    return reader.m_remaining == 0;
}

//-----------------------------------------------------------------------------------------------
static bool IsFiniteCharacterPreviewVector( Vec3 const& value )
{
    return std::isfinite( value.x ) && std::isfinite( value.y ) && std::isfinite( value.z );
}

//-----------------------------------------------------------------------------------------------
static bool IsFiniteCharacterPreviewMatrix( Mat44 const& matrix )
{
    for ( int index = 0; index < 16; ++index )
    {
        if ( !std::isfinite( matrix.m_values[ index ] ) )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateCharacterPreviewModel( SkeletalModel const& model )
{
    if ( model.m_nodes.empty() || model.m_nodes.size() > 16384 || model.m_materials.empty() ||
         model.m_skeletalMesh.m_sections.empty() || model.GetNumJoints() <= 0 || model.GetNumJoints() > 128 )
    {
        return false;
    }
    std::vector< bool > visited( model.m_nodes.size(), false );
    std::vector< std::pair< unsigned int, unsigned int > > pending( 1, { 0, 0 } );
    std::set< std::string > nodeNames;
    while ( !pending.empty() )
    {
        unsigned int const index = pending.back().first;
        unsigned int const depth = pending.back().second;
        pending.pop_back();
        if ( index >= model.m_nodes.size() || visited[ index ] || depth > 256 )
        {
            return false;
        }
        visited[ index ] = true;
        Node const& node = model.m_nodes[ index ];
        if ( !IsFiniteCharacterPreviewMatrix( node.m_localTransform ) || !nodeNames.insert( node.m_name ).second )
        {
            return false;
        }
        for ( unsigned int child : node.m_childrenIndices )
        {
            if ( child >= model.m_nodes.size() )
            {
                return false;
            }
            pending.emplace_back( child, depth + 1 );
        }
        for ( unsigned int mesh : node.m_meshIndexes )
        {
            if ( mesh >= model.m_skeletalMesh.m_sections.size() )
            {
                return false;
            }
        }
    }
    if ( std::find( visited.begin(), visited.end(), false ) != visited.end() )
    {
        return false;
    }
    std::set< std::string > jointNames;
    for ( Joint const& joint : model.m_skeleton.m_joints )
    {
        if ( joint.m_name.empty() || !jointNames.insert( joint.m_name ).second || nodeNames.count( joint.m_name ) == 0 ||
             !IsFiniteCharacterPreviewMatrix( joint.m_localBindTransform ) || !IsFiniteCharacterPreviewMatrix( joint.m_inverseBindMatrix ) )
        {
            return false;
        }
    }
    for ( SkeletalMeshSection const& section : model.m_skeletalMesh.m_sections )
    {
        if ( section.m_materialIndex >= model.m_materials.size() || section.m_vertices.empty() || section.m_indices.empty() ||
             !section.m_vertexBuffer || !section.m_indexBuffer || !model.m_materials[ section.m_materialIndex ].m_diffuseTexture )
        {
            return false;
        }
        for ( unsigned int index : section.m_indices )
        {
            if ( index >= section.m_vertices.size() )
            {
                return false;
            }
        }
        for ( Vertex_Skinned const& vertex : section.m_vertices )
        {
            int const indices[ 4 ] = { vertex.m_jointIndices.x, vertex.m_jointIndices.y, vertex.m_jointIndices.z, vertex.m_jointIndices.w };
            float const weights[ 4 ] = { vertex.m_jointWeights.x, vertex.m_jointWeights.y, vertex.m_jointWeights.z, vertex.m_jointWeights.w };
            float weightSum = 0.f;
            if ( !IsFiniteCharacterPreviewVector( vertex.m_position ) || !IsFiniteCharacterPreviewVector( vertex.m_normal ) ||
                 !IsFiniteCharacterPreviewVector( vertex.m_tangent ) || !IsFiniteCharacterPreviewVector( vertex.m_bitangent ) ||
                 !std::isfinite( vertex.m_uvTexCoords.x ) || !std::isfinite( vertex.m_uvTexCoords.y ) )
            {
                return false;
            }
            for ( int index = 0; index < 4; ++index )
            {
                if ( indices[ index ] < 0 || indices[ index ] >= model.GetNumJoints() || !std::isfinite( weights[ index ] ) || weights[ index ] < 0.f )
                {
                    return false;
                }
                weightSum += weights[ index ];
            }
            if ( !std::isfinite( weightSum ) || weightSum < 0.001f || weightSum > 1.01f )
            {
                return false;
            }
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateCharacterPreviewClip( AnimationSequence const& clip, Skeleton const& skeleton )
{
    if ( !std::isfinite( clip.m_durationSeconds ) || clip.m_durationSeconds <= 0.f ||
         !std::isfinite( clip.m_duration ) || clip.m_duration < 0.f ||
         !std::isfinite( clip.m_ticksPerSecond ) || clip.m_ticksPerSecond <= 0.f || clip.m_tracks.empty() )
    {
        return false;
    }
    bool hasMatchingTrack = false;
    for ( AnimationTrack const& track : clip.m_tracks )
    {
        if ( track.m_jointIndex < -1 || track.m_jointIndex >= static_cast< int >( skeleton.m_joints.size() ) ||
             track.m_translationKeyFrames.empty() || track.m_rotationKeyFrames.empty() || track.m_scaleKeyFrames.empty() )
        {
            return false;
        }
        hasMatchingTrack = hasMatchingTrack || skeleton.GetJointIndexByName( track.m_jointName ) >= 0;
        float previousTime = -1.f;
        for ( TranslationKeyFrame const& key : track.m_translationKeyFrames )
        {
            if ( !std::isfinite( key.m_time ) || key.m_time < 0.f || key.m_time < previousTime ||
                 key.m_time > clip.m_durationSeconds + 0.01f || !IsFiniteCharacterPreviewVector( key.m_value ) )
            {
                return false;
            }
            previousTime = key.m_time;
        }
        previousTime = -1.f;
        for ( RotationKeyFrame const& key : track.m_rotationKeyFrames )
        {
            double const lengthSquared = double( key.m_value.x ) * key.m_value.x + double( key.m_value.y ) * key.m_value.y +
                                         double( key.m_value.z ) * key.m_value.z + double( key.m_value.w ) * key.m_value.w;
            if ( !std::isfinite( key.m_time ) || key.m_time < 0.f || key.m_time < previousTime ||
                 key.m_time > clip.m_durationSeconds + 0.01f || !std::isfinite( lengthSquared ) || lengthSquared < 0.000001 )
            {
                return false;
            }
            previousTime = key.m_time;
        }
        previousTime = -1.f;
        for ( ScaleKeyFrame const& key : track.m_scaleKeyFrames )
        {
            if ( !std::isfinite( key.m_time ) || key.m_time < 0.f || key.m_time < previousTime ||
                 key.m_time > clip.m_durationSeconds + 0.01f || !IsFiniteCharacterPreviewVector( key.m_value ) ||
                 std::abs( key.m_value.x ) < 0.000001f || std::abs( key.m_value.y ) < 0.000001f || std::abs( key.m_value.z ) < 0.000001f )
            {
                return false;
            }
            previousTime = key.m_time;
        }
    }
    return hasMatchingTrack;
}

//-----------------------------------------------------------------------------------------------
static bool ComputeCharacterPreviewBounds( SkeletalModel const& model, std::vector< Mat44 > const& skinMatrices,
                                          Mat44 const& toWorld, Vec3& focus, float& radius )
{
    if ( skinMatrices.empty() || skinMatrices.size() > 128 || !IsFiniteCharacterPreviewMatrix( toWorld ) )
    {
        return false;
    }
    float const largest = ( std::numeric_limits< float >::max )();
    Vec3 minimum( largest, largest, largest );
    Vec3 maximum( -minimum.x, -minimum.y, -minimum.z );
    bool hasVertex = false;
    for ( SkeletalMeshSection const& section : model.m_skeletalMesh.m_sections )
    {
        for ( Vertex_Skinned const& vertex : section.m_vertices )
        {
            int const indices[ 4 ] = { vertex.m_jointIndices.x, vertex.m_jointIndices.y, vertex.m_jointIndices.z, vertex.m_jointIndices.w };
            float const weights[ 4 ] = { vertex.m_jointWeights.x, vertex.m_jointWeights.y, vertex.m_jointWeights.z, vertex.m_jointWeights.w };
            Vec3 skinnedPosition;
            for ( int index = 0; index < 4; ++index )
            {
                if ( indices[ index ] < 0 || static_cast< std::size_t >( indices[ index ] ) >= skinMatrices.size() || !std::isfinite( weights[ index ] ) )
                {
                    return false;
                }
                skinnedPosition += skinMatrices[ indices[ index ] ].TransformPosition3D( vertex.m_position ) * weights[ index ];
            }
            Vec3 const position = toWorld.TransformPosition3D( skinnedPosition );
            if ( !IsFiniteCharacterPreviewVector( position ) )
            {
                return false;
            }
            hasVertex = true;
            minimum.x = ( std::min )( minimum.x, position.x );
            minimum.y = ( std::min )( minimum.y, position.y );
            minimum.z = ( std::min )( minimum.z, position.z );
            maximum.x = ( std::max )( maximum.x, position.x );
            maximum.y = ( std::max )( maximum.y, position.y );
            maximum.z = ( std::max )( maximum.z, position.z );
        }
    }
    focus = ( minimum + maximum ) * 0.5f;
    Vec3 const halfSize = ( maximum - minimum ) * 0.5f;
    radius = static_cast< float >( std::hypot( std::hypot( double( halfSize.x ), double( halfSize.y ) ), double( halfSize.z ) ) );
    if ( !hasVertex || !IsFiniteCharacterPreviewVector( focus ) || !std::isfinite( radius ) || radius <= 0.f || radius > 1000000.f )
    {
        return false;
    }
    radius = ( std::max )( 0.05f, radius );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsSameCharacterPreviewRequest( CharacterPreviewRequest const& left, CharacterPreviewRequest const& right )
{
    return left.m_assetId == right.m_assetId && left.m_characterId == right.m_characterId &&
           left.m_skeletalMesh == right.m_skeletalMesh && left.m_animationSet == right.m_animationSet &&
           left.m_animationGraph == right.m_animationGraph;
}

//-----------------------------------------------------------------------------------------------
static Renderer* GetCharacterPreviewRenderer()
{
    if ( !g_engine || !g_engine->m_window || !g_engine->m_window->GetHwnd() )
    {
        return nullptr;
    }
    Renderer* renderer = g_engine->m_render;
    if ( !renderer || !renderer->m_device || !renderer->m_deviceContext || !renderer->m_renderTargetView ||
         !renderer->m_depthStencilTexture || !renderer->m_depthStencilDSV || !renderer->m_hdrRenderTexture ||
         !renderer->m_shadowMapTexture || !renderer->m_irradianceTexture || !renderer->m_prefilteredTexture ||
         !renderer->m_brdfLUTTexture || !renderer->m_verticalBlurTexture ||
         !renderer->m_defaultShader || !renderer->m_cameraCBO || !renderer->m_modelCBO || !renderer->m_matCBO ||
         !renderer->m_skinCBO || !renderer->m_toneMappingCBO || !g_defaultDiffuseTexture || !g_defaultWhiteTexture ||
         !g_defaultNormalTexture || !g_defaultSGETexture || !g_defaultRoughnessTexture || !g_defaultMetallicTexture ||
         !g_defaultAmbientOcclusionTexture || renderer->m_config.m_pbrLitSkinned.empty() || renderer->m_config.m_toneMappingPass.empty() )
    {
        return nullptr;
    }
    return renderer;
}

//-----------------------------------------------------------------------------------------------
static bool IsCharacterPreviewTextureSizeReady( Renderer& renderer, TextureBase const& texture, IntVec2 const& size )
{
    ID3D11ShaderResourceView* view = renderer.GetShaderResourceView( texture );
    if ( !view )
    {
        return false;
    }
    ID3D11Resource* resource = nullptr;
    view->GetResource( &resource );
    if ( !resource )
    {
        return false;
    }
    ID3D11Texture2D* source = nullptr;
    HRESULT const result = resource->QueryInterface( __uuidof( ID3D11Texture2D ), reinterpret_cast< void** >( &source ) );
    resource->Release();
    if ( FAILED( result ) || !source )
    {
        return false;
    }
    D3D11_TEXTURE2D_DESC description = {};
    source->GetDesc( &description );
    source->Release();
    return description.Width == static_cast< UINT >( size.x ) && description.Height == static_cast< UINT >( size.y ) && description.SampleDesc.Count == 1;
}

//-----------------------------------------------------------------------------------------------
static bool IsCharacterPreviewRenderSizeReady( Renderer& renderer, IntVec2 const& size )
{
    if ( size.x <= 0 || size.y <= 0 || size.x > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || size.y > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION )
    {
        return false;
    }
    if ( !IsCharacterPreviewTextureSizeReady( renderer, *renderer.m_hdrRenderTexture, size ) )
    {
        return false;
    }
    D3D11_TEXTURE2D_DESC description = {};
    renderer.m_depthStencilTexture->GetDesc( &description );
    if ( description.Width != static_cast< UINT >( size.x ) || description.Height != static_cast< UINT >( size.y ) || description.SampleDesc.Count != 1 )
    {
        return false;
    }
    if ( renderer.m_multisampleHDRTexture )
    {
        if ( !renderer.m_multisampleDepthStencilTexture || !renderer.m_multisampleDepthStencilDSV )
        {
            return false;
        }
        renderer.m_multisampleDepthStencilTexture->GetDesc( &description );
        if ( description.Width != static_cast< UINT >( size.x ) || description.Height != static_cast< UINT >( size.y ) ||
             description.SampleDesc.Count != renderer.m_msaaSampleCount )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
CharacterPreviewRenderScope::CharacterPreviewRenderScope( Renderer& renderer )
    : m_renderer( renderer )
{
    renderer.m_deviceContext->RSGetViewports( &m_viewportCount, m_viewports );
    UINT const slot = static_cast< UINT >( ConstantBufferSlot::Light );
    renderer.m_deviceContext->VSGetConstantBuffers( slot, 1, &m_vertexLightBuffer );
    renderer.m_deviceContext->PSGetConstantBuffers( slot, 1, &m_pixelLightBuffer );
}

//-----------------------------------------------------------------------------------------------
CharacterPreviewRenderScope::~CharacterPreviewRenderScope()
{
    m_renderer.BindBackBuffer();
    for ( int slot = 0; slot < static_cast< int >( ShaderResourceSlot::COUNT ); ++slot )
    {
        m_renderer.UnbindTexture( static_cast< ShaderResourceSlot >( slot ) );
    }
    m_renderer.BindShader( ShaderType::Default );
    m_renderer.BindTexture( nullptr );
    m_renderer.ResetSamplerModes();
    m_renderer.SetModelConstants();
    m_renderer.SetMaterialConstants();
    SkinConstants skin = {};
    m_renderer.CopyCPUToGPU( &skin, sizeof( skin ), m_renderer.m_skinCBO.get() );
    m_renderer.BindConstantBuffer( static_cast< int >( ConstantBufferSlot::Skin ), m_renderer.m_skinCBO.get() );
    UINT const slot = static_cast< UINT >( ConstantBufferSlot::Light );
    m_renderer.m_deviceContext->VSSetConstantBuffers( slot, 1, &m_vertexLightBuffer );
    m_renderer.m_deviceContext->PSSetConstantBuffers( slot, 1, &m_pixelLightBuffer );
    if ( m_vertexLightBuffer ) m_vertexLightBuffer->Release();
    if ( m_pixelLightBuffer ) m_pixelLightBuffer->Release();
    m_renderer.SetBlendMode( BlendMode::ALPHA );
    m_renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
    m_renderer.SetDepthMode( DepthMode::DISABLED );
    if ( m_viewportCount > 0 )
    {
        m_renderer.m_deviceContext->RSSetViewports( m_viewportCount, m_viewports );
    }
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::State::ClearModel()
{
    m_mesh = nullptr;
    m_clip = nullptr;
    m_actor.reset();
    m_model.reset();
    m_clips.clear();
    m_looping.clear();
    m_rootMotion.clear();
    m_animations.clear();
    m_rootJoint = -1;
    m_cameraReady = false;
    m_needsRender = false;
    m_hasRenderedOutput = false;
    m_status.m_hasModel = false;
    m_status.m_playing = false;
    m_status.m_elapsedSeconds = 0.f;
    m_status.m_durationSeconds = 0.f;
    m_status.m_sequenceId.clear();
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::State::InvalidateOutput()
{
    m_hasRenderedOutput = false;
    m_needsRender = m_status.m_hasModel;
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewSession::State::Start()
{
    ClearModel();
    m_status.m_assetId     = m_request.m_assetId;
    m_status.m_characterId = m_request.m_characterId;
    m_status.m_error.clear();
    auto const meshEntry = SkeletalMeshDefinition::s_definitions.find( m_request.m_skeletalMesh );
    if ( meshEntry == SkeletalMeshDefinition::s_definitions.end() || !meshEntry->second )
    {
        m_status.m_error = "The character skeletal mesh definition is unavailable.";
        return false;
    }
    AnimationSetDefinition const* animationSet = nullptr;
    for ( AnimationSetDefinition const* definition : AnimationSetDefinition::s_definitions )
    {
        if ( definition && definition->m_id == m_request.m_animationSet )
        {
            animationSet = definition;
            break;
        }
    }
    if ( !animationSet || animationSet->m_sequenceDefs.empty() )
    {
        m_status.m_error = "The character animation set is unavailable or empty.";
        return false;
    }
    auto const graphEntry = AnimationGraphDefinition::s_definitions.find( m_request.m_animationGraph );
    if ( graphEntry == AnimationGraphDefinition::s_definitions.end() || !graphEntry->second )
    {
        m_status.m_error = "The character animation graph definition is unavailable.";
        return false;
    }
    m_meshDefinition = *meshEntry->second;
    auto const xAxis = m_meshDefinition.m_axes.find( "x" );
    auto const yAxis = m_meshDefinition.m_axes.find( "y" );
    auto const zAxis = m_meshDefinition.m_axes.find( "z" );
    if ( xAxis == m_meshDefinition.m_axes.end() || yAxis == m_meshDefinition.m_axes.end() || zAxis == m_meshDefinition.m_axes.end() ||
         !std::isfinite( m_meshDefinition.m_metallic ) || !std::isfinite( m_meshDefinition.m_roughness ) ||
         !std::isfinite( m_meshDefinition.m_ambientOcclusion ) || !std::isfinite( m_meshDefinition.m_emissiveIntensity ) )
    {
        m_status.m_error = "The skeletal mesh axes or material settings are invalid.";
        return false;
    }
    int const x = static_cast< int >( xAxis->second );
    int const y = static_cast< int >( yAxis->second );
    int const z = static_cast< int >( zAxis->second );
    if ( x < 0 || x > 5 || y < 0 || y > 5 || z < 0 || z > 5 || x / 2 == y / 2 || x / 2 == z / 2 || y / 2 == z / 2 )
    {
        m_status.m_error = "The skeletal mesh coordinate axes are invalid.";
        return false;
    }
    if ( !ValidateCharacterPreviewMeshCache( m_meshDefinition.m_filePath ) )
    {
        m_status.m_error = "The cached skeletal mesh or one of its textures is missing or invalid.";
        return false;
    }
    Renderer* renderer = GetCharacterPreviewRenderer();
    if ( !renderer || !g_engine->m_modelAssets )
    {
        m_status.m_error = "The renderer is unavailable for character preview.";
        return false;
    }
    m_model = g_engine->m_modelAssets->LoadSkeletalModelFromMeshFile( m_meshDefinition.m_filePath );
    if ( !m_model || !ValidateCharacterPreviewModel( *m_model ) )
    {
        m_model.reset();
        m_status.m_error = "The cached skeletal mesh contains invalid model references.";
        return false;
    }
    std::string firstClipError;
    for ( AnimationSequenceDefinition const& sequence : animationSet->m_sequenceDefs )
    {
        if ( sequence.m_id.empty() || m_clips.count( sequence.m_id ) != 0 || !ValidateCharacterPreviewAnimationCache( sequence.m_animation ) )
        {
            if ( firstClipError.empty() ) firstClipError = "A cached animation is missing or invalid: " + sequence.m_id;
            continue;
        }
        std::unique_ptr< AnimationSequence const > clip = g_engine->m_modelAssets->LoadAnimationFromFile( sequence.m_animation );
        if ( !clip || !ValidateCharacterPreviewClip( *clip, m_model->m_skeleton ) )
        {
            if ( firstClipError.empty() ) firstClipError = "A cached animation has invalid keyframes: " + sequence.m_id;
            continue;
        }
        m_animations.push_back( sequence.m_id );
        m_looping[ sequence.m_id ] = clip->m_isLooping;
        m_rootMotion[ sequence.m_id ] = sequence.m_rootMotion;
        m_clips.emplace( sequence.m_id, std::move( clip ) );
    }
    for ( AnimationStateDefinition const& state : graphEntry->second->m_animationStateDefs )
    {
        auto const entry = m_looping.find( state.m_id );
        if ( entry != m_looping.end() ) entry->second = state.m_isLoop;
    }
    m_actor = std::make_unique< CharacterPreviewActor >();
    m_actor->m_toEngineMatrix = ModelImporter::MakeToEngineMatrix( xAxis->second, yAxis->second, zAxis->second );
    std::unique_ptr< SkeletalMeshComponent > mesh = std::make_unique< SkeletalMeshComponent >( m_actor.get(), *m_model );
    m_actor->AddComponent( mesh.get() );
    m_mesh = mesh.release();
    m_rootJoint = m_model->m_skeleton.GetJointIndexByName( "mixamorig:Hips" );
    m_status.m_hasModel = true;
    m_yawDegrees   = 150.f;
    m_pitchDegrees = 12.f;
    m_zoomScale    = 1.f;
    if ( !m_lightBuffer ) m_lightBuffer = renderer->CreateConstantBuffer( sizeof( LightConstants ) );
    std::string initialClip;
    for ( AnimationStateDefinition const& state : graphEntry->second->m_animationStateDefs )
    {
        if ( state.m_isDefaultState && m_clips.count( state.m_id ) != 0 )
        {
            initialClip = state.m_id;
            break;
        }
    }
    if ( initialClip.empty() && !m_animations.empty() ) initialClip = m_animations.front();
    if ( !initialClip.empty() )
    {
        if ( !SelectAnimation( initialClip ) )
        {
            ClearModel();
            return false;
        }
    }
    else
    {
        m_mesh->UpdateSkinMatrices( &m_model->m_nodes.front() );
    }

    if ( !ComputeCharacterPreviewBounds( *m_model, m_mesh->m_skinMatrices, m_actor->GetModelToWorldTransform(), m_focus, m_radius ) )
    {
        ClearModel();
        m_status.m_error = "The character bounds exceed the preview camera range.";
        return false;
    }
    m_status.m_error = firstClipError;
    m_needsRender = true;
    UpdateCamera();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewSession::State::SelectAnimation( std::string const& sequenceId )
{
    auto const entry = m_clips.find( sequenceId );
    if ( !m_mesh || entry == m_clips.end() || !entry->second )
    {
        m_status.m_playing = false;
        m_hasRenderedOutput = false;
        m_status.m_error = "The selected animation is unavailable: " + sequenceId;
        return false;
    }
    m_clip = entry->second.get();
    m_status.m_sequenceId      = sequenceId;
    m_status.m_elapsedSeconds  = 0.f;
    m_status.m_durationSeconds = m_clip->m_durationSeconds;
    m_status.m_playing         = false;
    m_status.m_error.clear();
    m_mesh->m_animator->ResetToBindPose();
    m_clip->SamplePose( m_mesh->m_animator->m_finalPose, m_model->m_skeleton, 0.f );
    if ( m_rootJoint >= 0 ) m_rootAnchor = m_mesh->m_animator->m_finalPose.m_translations[ m_rootJoint ];
    return SamplePose();
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewSession::State::SamplePose()
{
    if ( !m_mesh || !m_model || !m_clip )
    {
        return false;
    }
    Pose& pose = m_mesh->m_animator->m_finalPose;
    m_clip->SamplePose( pose, m_model->m_skeleton, m_status.m_elapsedSeconds );
    auto const rootMotion = m_rootMotion.find( m_status.m_sequenceId );
    if ( m_rootJoint >= 0 && rootMotion != m_rootMotion.end() && rootMotion->second )
    {
        Vec3 translation = pose.m_translations[ m_rootJoint ];
        Vec3 const displacement = m_actor->m_toEngineMatrix.TransformVectorQuantity3D( translation - m_rootAnchor );
        Vec3 const engineUpInModel = m_actor->m_toEngineMatrix.GetOrthonormalInverse().TransformVectorQuantity3D( Vec3( 0.f, 0.f, 1.f ) );
        translation = m_rootAnchor + engineUpInModel * displacement.z;
        pose.m_translations[ m_rootJoint ] = translation;
        Mat44 transform = Mat44::MakeTranslation3D( translation );
        transform.Append( Mat44::MakeRotationMatrixFromQuat( pose.m_rotations[ m_rootJoint ] ) );
        transform.AppendScaleNonUniform3D( pose.m_scales[ m_rootJoint ] );
        pose.m_localTransforms[ m_rootJoint ] = transform;
    }
    for ( Mat44 const& transform : pose.m_localTransforms )
    {
        if ( !IsFiniteCharacterPreviewMatrix( transform ) )
        {
            m_status.m_playing = false;
            m_status.m_error = "The sampled animation pose is invalid.";
            m_hasRenderedOutput = false;
            return false;
        }
    }
    m_mesh->UpdateSkinMatrices( &m_model->m_nodes.front() );
    for ( Mat44 const& transform : m_mesh->m_skinMatrices )
    {
        if ( !IsFiniteCharacterPreviewMatrix( transform ) )
        {
            m_status.m_playing = false;
            m_status.m_error = "The sampled skin matrices are invalid.";
            m_hasRenderedOutput = false;
            return false;
        }
    }
    m_needsRender = true;
    return true;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::State::UpdateCamera()
{
    m_cameraReady = false;
    if ( !m_status.m_hasModel || m_outputSize.x <= 0 || m_outputSize.y <= 0 )
    {
        return;
    }
    float const aspect = static_cast< float >( m_outputSize.x ) / static_cast< float >( m_outputSize.y );
    float const distance = m_radius * 1.2f * m_zoomScale / ( SinDegrees( 21.f ) * ( std::min )( 1.f, aspect ) );
    if ( !std::isfinite( distance ) || distance <= 0.f || !IsFiniteCharacterPreviewVector( m_focus ) )
    {
        return;
    }
    EulerAngles const orientation( m_yawDegrees, m_pitchDegrees, 0.f );
    m_camera.SetCameraToRenderTransform( Mat44::MakeCameraToRenderTransform() );
    m_camera.SetPerspectiveView( aspect, 42.f, ( std::max )( 0.001f, m_radius * 0.005f ), ( std::max )( 100.f, distance + m_radius * 8.f ) );
    m_camera.SetPositionAndOrientation( m_focus - orientation.GetForwardDir_IFwd_JLeft_KUp() * distance, orientation );
    m_cameraReady = true;
    m_needsRender = true;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::State::RenderScene( Renderer& renderer ) const
{
    Vec3 cameraForward;
    Vec3 cameraLeft;
    Vec3 cameraUp;
    m_camera.GetOrientation().GetAsVectors_IFwd_JLeft_KUp( cameraForward, cameraLeft, cameraUp );
    Vec3 const surfaceToLight = ( -cameraForward + cameraLeft * 0.35f + cameraUp * 0.65f ).GetNormalized();

    LightConstants lighting = {};
    lighting.c_sunColor[ 0 ] = 1.f;
    lighting.c_sunColor[ 1 ] = 1.f;
    lighting.c_sunColor[ 2 ] = 1.f;
    lighting.c_sunColor[ 3 ] = 2.f;
    lighting.c_iblSettings = Vec4( 0.25f, 0.15f, 0.5f, 0.6f );
    lighting.c_sunNormal = -surfaceToLight;
    lighting.c_lightProjectionMatrix.SetIJKT4D( Vec4::ZERO, Vec4::ZERO, Vec4::ZERO, Vec4( 0.f, 0.f, -2.f, 1.f ) );
    renderer.CopyCPUToGPU( &lighting, sizeof( lighting ), m_lightBuffer.get() );
    renderer.BindConstantBuffer( static_cast< int >( ConstantBufferSlot::Light ), m_lightBuffer.get() );
    renderer.ResetSamplerModes();
    renderer.SetBlendMode( BlendMode::OPAQUE );
    renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
    renderer.SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
    renderer.SetMaterialConstants( m_meshDefinition.m_metallic, m_meshDefinition.m_roughness,
                                   m_meshDefinition.m_ambientOcclusion, m_meshDefinition.m_emissiveIntensity );
    renderer.BeginHDRPass();
    renderer.BeginCamera( m_camera );
    renderer.BindShader( ShaderType::PBRLitSkinned );
    m_mesh->Render();
    renderer.EndCamera( m_camera );
    renderer.EndHDRPass();
    renderer.SetBlendMode( BlendMode::OPAQUE );
    renderer.SetDepthMode( DepthMode::DISABLED );
    renderer.BeginToneMappingPass( *m_output );
    renderer.SetToneMappingConstants( 1.f, 0.f );
    renderer.DrawFullQuad();
    renderer.EndToneMappingPass();
}

//-----------------------------------------------------------------------------------------------
CharacterPreviewSession::CharacterPreviewSession()
    : m_state( std::make_unique< State >() )
{
}

//-----------------------------------------------------------------------------------------------
CharacterPreviewSession::~CharacterPreviewSession() = default;

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::PrepareFrame( bool hasGame )
{
    m_state->m_visible = false;
    m_state->m_hasGame = hasGame;
    if ( hasGame )
    {
        Stop();
        return;
    }
    Renderer* renderer = GetCharacterPreviewRenderer();
    if ( !renderer )
    {
        m_state->InvalidateOutput();
        return;
    }
    IntVec2 const size = g_engine->m_window->GetClientDimensions();
    if ( !IsCharacterPreviewRenderSizeReady( *renderer, size ) )
    {
        m_state->InvalidateOutput();
        return;
    }
    if ( !m_state->m_status.m_hasModel )
    {
        return;
    }
    if ( !m_state->m_output || size != m_state->m_outputSize )
    {
        m_state->m_hasRenderedOutput = false;
        try
        {
            m_state->m_output = renderer->CreateRenderTexture( static_cast< unsigned int >( size.x ), static_cast< unsigned int >( size.y ), DXGI_FORMAT_R8G8B8A8_UNORM );
            m_state->m_outputSize = size;
            m_state->UpdateCamera();
        }
        catch ( ... )
        {
            m_state->m_output.reset();
            m_state->m_status.m_error = "Could not create the character preview image.";
        }
    }
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::SetVisible( bool visible )
{
    m_state->m_visible = visible;
}

//-----------------------------------------------------------------------------------------------
bool CharacterPreviewSession::IsVisible() const
{
    return m_state->m_visible;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::RequestShow( CharacterPreviewRequest const& request )
{
    if ( m_state->m_hasRequest && IsSameCharacterPreviewRequest( m_state->m_request, request ) )
    {
        return;
    }
    m_state->m_request = request;
    m_state->m_hasRequest = true;
    m_state->m_showRequested = true;
    m_state->m_requestedAnimation.clear();
    m_state->m_command = CharacterPreviewCommand::None;
    m_state->m_status = {};
    m_state->m_status.m_assetId = request.m_assetId;
    m_state->m_status.m_characterId = request.m_characterId;
    m_state->m_hasRenderedOutput = false;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::RequestAnimation( std::string const& sequenceId )
{
    m_state->m_requestedAnimation = sequenceId;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::RequestPlay()
{
    m_state->m_command = CharacterPreviewCommand::Play;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::RequestPause()
{
    m_state->m_command = CharacterPreviewCommand::Pause;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::RequestReplay()
{
    m_state->m_command = CharacterPreviewCommand::Replay;
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::Orbit( float yawDelta, float pitchDelta )
{
    if ( !m_state->m_status.m_hasModel || !std::isfinite( yawDelta ) || !std::isfinite( pitchDelta ) )
    {
        return;
    }
    m_state->m_yawDegrees = std::fmod( m_state->m_yawDegrees + std::fmod( yawDelta, 360.f ), 360.f );
    m_state->m_pitchDegrees = std::clamp( m_state->m_pitchDegrees + std::clamp( pitchDelta, -160.f, 160.f ), -80.f, 80.f );
    m_state->UpdateCamera();
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::Zoom( float wheelDelta )
{
    if ( !m_state->m_status.m_hasModel || !std::isfinite( wheelDelta ) )
    {
        return;
    }
    m_state->m_zoomScale = std::clamp( m_state->m_zoomScale * std::pow( 0.85f, std::clamp( wheelDelta, -20.f, 20.f ) ), 0.35f, 4.f );
    m_state->UpdateCamera();
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::ResetCamera()
{
    m_state->m_yawDegrees   = 150.f;
    m_state->m_pitchDegrees = 12.f;
    m_state->m_zoomScale    = 1.f;
    m_state->UpdateCamera();
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::Update( bool hasGame )
{
    m_state->m_hasGame = hasGame;
    if ( hasGame || !m_state->m_visible )
    {
        Stop();
        return;
    }
    bool const show = std::exchange( m_state->m_showRequested, false );
    std::string const animation = std::exchange( m_state->m_requestedAnimation, std::string() );
    CharacterPreviewCommand const command = std::exchange( m_state->m_command, CharacterPreviewCommand::None );
    if ( show )
    {
        try
        {
            if ( !m_state->Start() ) return;
        }
        catch ( ... )
        {
            m_state->ClearModel();
            m_state->m_status.m_error = "Could not load the cached character preview resources.";
            return;
        }
    }
    bool const changedClip = !animation.empty();
    if ( changedClip && !m_state->SelectAnimation( animation ) )
    {
        return;
    }
    if ( !m_state->m_clip || !m_state->m_status.m_hasModel )
    {
        return;
    }
    if ( command == CharacterPreviewCommand::Pause )
    {
        m_state->m_status.m_playing = false;
        return;
    }
    if ( command == CharacterPreviewCommand::Replay ||
         ( command == CharacterPreviewCommand::Play && m_state->m_status.m_elapsedSeconds >= m_state->m_status.m_durationSeconds ) )
    {
        if ( !m_state->SelectAnimation( m_state->m_status.m_sequenceId ) ) return;
    }
    if ( command == CharacterPreviewCommand::Play || command == CharacterPreviewCommand::Replay )
    {
        m_state->m_status.m_playing = true;
        return;
    }
    if ( show || changedClip || !m_state->m_status.m_playing )
    {
        return;
    }
    double const deltaSeconds = Clock::GetSystemClock().GetDeltaSeconds();
    if ( !std::isfinite( deltaSeconds ) || deltaSeconds <= 0.0 )
    {
        return;
    }
    double const nextTime = double( m_state->m_status.m_elapsedSeconds ) + deltaSeconds;
    double const duration = m_state->m_status.m_durationSeconds;
    auto const loop = m_state->m_looping.find( m_state->m_status.m_sequenceId );
    if ( loop != m_state->m_looping.end() && loop->second )
    {
        m_state->m_status.m_elapsedSeconds = static_cast< float >( std::fmod( nextTime, duration ) );
    }
    else
    {
        m_state->m_status.m_elapsedSeconds = static_cast< float >( ( std::min )( nextTime, duration ) );
        m_state->m_status.m_playing = nextTime < duration;
    }
    m_state->SamplePose();
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::Render() const
{
    if ( m_state->m_hasGame || !m_state->m_visible || !m_state->m_status.m_hasModel || !m_state->m_mesh ||
         !m_state->m_output || !m_state->m_lightBuffer || !m_state->m_needsRender || !m_state->m_cameraReady )
    {
        return;
    }
    Renderer* renderer = GetCharacterPreviewRenderer();
    if ( !renderer || g_engine->m_window->GetClientDimensions() != m_state->m_outputSize ||
         !IsCharacterPreviewRenderSizeReady( *renderer, m_state->m_outputSize ) )
    {
        m_state->InvalidateOutput();
        return;
    }
    m_state->m_hasRenderedOutput = false;
    m_state->m_needsRender = false;
    CharacterPreviewRenderScope restore( *renderer );
    try
    {
        m_state->RenderScene( *renderer );
        m_state->m_hasRenderedOutput = true;
    }
    catch ( ... )
    {
        m_state->m_status.m_error = "Could not render the character preview.";
    }
}

//-----------------------------------------------------------------------------------------------
void CharacterPreviewSession::Stop()
{
    m_state->ClearModel();
    m_state->m_request = {};
    m_state->m_status = {};
    m_state->m_requestedAnimation.clear();
    m_state->m_hasRequest = false;
    m_state->m_showRequested = false;
    m_state->m_visible = false;
    m_state->m_command = CharacterPreviewCommand::None;
}

//-----------------------------------------------------------------------------------------------
CharacterPreviewStatus const& CharacterPreviewSession::GetStatus() const
{
    return m_state->m_status;
}

//-----------------------------------------------------------------------------------------------
std::vector< std::string > const& CharacterPreviewSession::GetAnimations() const
{
    return m_state->m_animations;
}

//-----------------------------------------------------------------------------------------------
ID3D11ShaderResourceView* CharacterPreviewSession::GetImage() const
{
    Renderer* renderer = GetCharacterPreviewRenderer();
    if ( !renderer || m_state->m_hasGame || !m_state->m_visible || !m_state->m_status.m_hasModel ||
         !m_state->m_output || !m_state->m_hasRenderedOutput || g_engine->m_window->GetClientDimensions() != m_state->m_outputSize )
    {
        return nullptr;
    }
    return renderer->GetShaderResourceView( *m_state->m_output );
}

//-----------------------------------------------------------------------------------------------
float CharacterPreviewSession::GetImageAspect() const
{
    if ( m_state->m_outputSize.y <= 0 )
    {
        return 16.f / 9.f;
    }
    return static_cast< float >( m_state->m_outputSize.x ) / static_cast< float >( m_state->m_outputSize.y );
}
