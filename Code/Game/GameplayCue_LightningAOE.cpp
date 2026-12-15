#include "Game/GameplayCue_LightningAOE.hpp"
#include "Game/ParticleEffectInstance.hpp"

#include "Engine/Core/Engine.hpp"
#include "Engine/Core/VertexUtils.hpp"
#include "Engine/Math/MathUtils.hpp"
#include "Engine/Renderer/Camera.hpp"
#include "Engine/Renderer/Renderer.hpp"

#include <cmath>
#include <utility>

#ifdef OPAQUE
#undef OPAQUE
#endif

//-----------------------------------------------------------------------------------------------
static bool LightningIsFinite( Vec3 const& value )
{
    return std::isfinite( value.x ) && std::isfinite( value.y ) && std::isfinite( value.z );
}

//-----------------------------------------------------------------------------------------------
static float LightningClamp( float value, float low, float high )
{
    return value < low ? low : value > high ? high : value;
}

//-----------------------------------------------------------------------------------------------
static float LightningRandom( std::uint32_t& state )
{
    state = state * 1664525u + 1013904223u;
    return static_cast< float >( state >> 8 ) / 16777215.f;
}

//-----------------------------------------------------------------------------------------------
static bool LightningDirection( Vec3 const& from, Vec3 const& to, Vec3& direction )
{
    double const x = static_cast< double >( to.x ) - from.x;
    double const y = static_cast< double >( to.y ) - from.y;
    double const z = static_cast< double >( to.z ) - from.z;
    double const lengthSquared = x * x + y * y + z * z;
    if ( !std::isfinite( lengthSquared ) || lengthSquared <= 1.e-20 )
    {
        return false;
    }
    double const inverseLength = 1.0 / std::sqrt( lengthSquared );
    direction = Vec3( static_cast< float >( x * inverseLength ), static_cast< float >( y * inverseLength ), static_cast< float >( z * inverseLength ) );
    return LightningIsFinite( direction );
}

//-----------------------------------------------------------------------------------------------
static Rgba8 LightningFade( Rgba8 color, float opacity )
{
    opacity = LightningClamp( opacity, 0.f, 1.f );
    color.r = static_cast< unsigned char >( color.r * opacity );
    color.g = static_cast< unsigned char >( color.g * opacity );
    color.b = static_cast< unsigned char >( color.b * opacity );
    color.a = static_cast< unsigned char >( color.a * opacity );
    return color;
}

//-----------------------------------------------------------------------------------------------
static void AddLightningTriangle( std::vector< Vertex >& vertices, Vec3 const& a, Vec3 const& b, Vec3 const& c, Rgba8 colorA, Rgba8 colorB, Rgba8 colorC )
{
    if ( !LightningIsFinite( a ) || !LightningIsFinite( b ) || !LightningIsFinite( c ) )
    {
        return;
    }
    vertices.emplace_back( a, colorA, Vec2( 0.f, 0.f ) );
    vertices.emplace_back( b, colorB, Vec2( 1.f, 0.f ) );
    vertices.emplace_back( c, colorC, Vec2( 0.f, 1.f ) );
}

//-----------------------------------------------------------------------------------------------
static bool LightningSegmentSide( Vec3 const& start, Vec3 const& end, Vec3 const& cameraPosition, Vec3& side )
{
    Vec3 direction;
    if ( !LightningDirection( start, end, direction ) )
    {
        return false;
    }
    Vec3 cameraDirection;
    if ( !LightningDirection( start, cameraPosition, cameraDirection ) )
    {
        cameraDirection = Vec3( 1.f, 0.f, 0.f );
    }
    Vec3 normal = CrossProduct3D( cameraDirection, direction );
    if ( !LightningDirection( Vec3::ZERO, normal, side ) )
    {
        normal = CrossProduct3D( Vec3::WORLD_UP, direction );
        if ( !LightningDirection( Vec3::ZERO, normal, side ) )
        {
            normal = CrossProduct3D( Vec3( 0.f, 1.f, 0.f ), direction );
            return LightningDirection( Vec3::ZERO, normal, side );
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static void AddLightningSegment( std::vector< Vertex >& vertices, Vec3 const& start, Vec3 const& end, float halfWidth, Rgba8 color, Vec3 const& cameraPosition, bool feather )
{
    if ( !LightningIsFinite( start ) || !LightningIsFinite( end ) || !std::isfinite( halfWidth ) || halfWidth <= 0.f || color.a == 0 )
    {
        return;
    }
    Vec3 side;
    if ( !LightningSegmentSide( start, end, cameraPosition, side ) )
    {
        return;
    }
    side *= halfWidth;
    Vec3 const a = start - side;
    Vec3 const b = end - side;
    Vec3 const c = end + side;
    Vec3 const d = start + side;
    if ( !LightningIsFinite( a ) || !LightningIsFinite( b ) || !LightningIsFinite( c ) || !LightningIsFinite( d ) )
    {
        return;
    }
    if ( feather )
    {
        Rgba8 const edge( 0, 0, 0, 0 );
        AddLightningTriangle( vertices, start, end, c, color, color, edge );
        AddLightningTriangle( vertices, start, c, d, color, edge, edge );
        AddLightningTriangle( vertices, a, b, end, edge, edge, color );
        AddLightningTriangle( vertices, a, end, start, edge, color, color );
    }
    else
    {
        AddVertsForQuad3D( vertices, a, b, c, d, color );
    }
}

//-----------------------------------------------------------------------------------------------
static void AddLightningPath( std::vector< Vertex >& glow, std::vector< Vertex >& core, Vec3 const* points, std::size_t pointCount, float progress, float scale, float opacity, Vec3 const& cameraPosition, float widthScale, LightningStormStyle const& style )
{
    if ( pointCount < 2 || progress <= 0.f || opacity <= 0.f )
    {
        return;
    }
    float const lastSegment = LightningClamp( progress, 0.f, 1.f ) * static_cast< float >( pointCount - 1 );
    for ( std::size_t index = 1; index < pointCount; ++index )
    {
        float const portion = LightningClamp( lastSegment - static_cast< float >( index - 1 ), 0.f, 1.f );
        if ( portion <= 0.f )
        {
            break;
        }
        Vec3 const end = points [ index - 1 ] + ( points [ index ] - points [ index - 1 ] ) * portion;
        AddLightningSegment( glow, points [ index - 1 ], end, style.glowWidth * scale * widthScale, LightningFade( style.glowColor, opacity * style.glowOpacity ), cameraPosition, true );
        AddLightningSegment( core, points [ index - 1 ], end, style.coreWidth * scale * widthScale, LightningFade( style.coreColor, opacity ), cameraPosition, false );
    }
}

//-----------------------------------------------------------------------------------------------
static float LightningChannelOpacity( float age, LightningStormStyle const& style )
{
    if ( age < style.leaderSeconds )
    {
        return style.leaderOpacity;
    }
    float const hitAge = age - style.leaderSeconds;
    if ( hitAge < style.firstFlashSeconds )
    {
        return style.firstFlashOpacity;
    }
    if ( hitAge < style.afterFlashSeconds )
    {
        return style.afterFlashOpacity;
    }
    if ( hitAge < style.secondFlashSeconds )
    {
        return style.secondFlashOpacity;
    }
    return LightningClamp( ( style.fadeEndSeconds - hitAge ) / style.fadeDuration, 0.f, 1.f );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningAOE::OnExecute( [[maybe_unused]] Actor* targetActor, GameplayCueParameters const& params )
{
    auto const* definition = ParticleEffectDefinition::FindById( LIGHTNING_AOE_PARTICLE_EFFECT_ID );
    if ( !definition || !g_engine || !g_engine->m_render ) return;
    std::string error;
    Play( *definition, params.m_location, params.m_magnitude, error );
}

//-----------------------------------------------------------------------------------------------
bool GameplayCue_LightningAOE::Play( ParticleEffectDefinition const& definition, Vec3 const& center, float radius, std::string& error )
{
    Storm storm;
    auto& style = storm.m_style;
    auto const& recipe = definition.GetRecipe();
    if ( recipe.m_kind != "LightningAOE" )
    {
        error = "A lightning storm requires a LightningAOE recipe.";
        return false;
    }
    if ( !ReadRecipeParameter( recipe, "referenceRadius", style.referenceRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "leaderSeconds", style.leaderSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "stormSeconds", style.stormSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "startTimes", style.startTimes, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "pathPoints", style.pathPoints, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchCount", style.branchCount, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "firstBranchPoint", style.firstBranchPoint, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchStride", style.branchStride, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentCount", style.fragmentCount, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "landingRadius", style.landingRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "jitterX", style.jitterX, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "jitterY", style.jitterY, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "channelHeight", style.channelHeight, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "channelFloor", style.channelFloor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchFirstX", style.branchFirstX, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchFirstJitter", style.branchFirstJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchSecondX", style.branchSecondX, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchSecondJitter", style.branchSecondJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchLateralJitter", style.branchLateralJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchFirstDrop", style.branchFirstDrop, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchSecondDrop", style.branchSecondDrop, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentSpeed", style.fragmentSpeed, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentSpeedJitter", style.fragmentSpeedJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentLift", style.fragmentLift, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentLiftJitter", style.fragmentLiftJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentLife", style.fragmentLife, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentLifeJitter", style.fragmentLifeJitter, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "glowWidth", style.glowWidth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "coreWidth", style.coreWidth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "glowColor", style.glowColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "coreColor", style.coreColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "glowOpacity", style.glowOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "leaderOpacity", style.leaderOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "firstFlashOpacity", style.firstFlashOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchLeftProbability", style.branchLeftProbability, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "firstFlashSeconds", style.firstFlashSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "afterFlashSeconds", style.afterFlashSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "afterFlashOpacity", style.afterFlashOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "secondFlashSeconds", style.secondFlashSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "secondFlashOpacity", style.secondFlashOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fadeEndSeconds", style.fadeEndSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fadeDuration", style.fadeDuration, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "channelSeconds", style.channelSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchOpacity", style.branchOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "branchWidth", style.branchWidth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "impactSeconds", style.impactSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "impactFloor", style.impactFloor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "flashDecay", style.flashDecay, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starSeconds", style.starSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starGrowth", style.starGrowth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starPoints", style.starPoints, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starPhase", style.starPhase, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starOuterRadius", style.starOuterRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starInnerRadius", style.starInnerRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starColor", style.starColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starGlowScale", style.starGlowScale, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starGlowColor", style.starGlowColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "starGlowOpacity", style.starGlowOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentTailSeconds", style.fragmentTailSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentGravity", style.fragmentGravity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "darkFragmentPeriod", style.darkFragmentPeriod, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "darkFragmentColor", style.darkFragmentColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "brightFragmentColor", style.brightFragmentColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "fragmentWidth", style.fragmentWidth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcStartSeconds", style.arcStartSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcEndSeconds", style.arcEndSeconds, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcFadeDuration", style.arcFadeDuration, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcCount", style.arcCount, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcStartRadius", style.arcStartRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcBendRadius", style.arcBendRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcBendOffset", style.arcBendOffset, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcEndRadius", style.arcEndRadius, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcColor", style.arcColor, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcOpacity", style.arcOpacity, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "arcWidth", style.arcWidth, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "materialEmissive", style.materialEmissive, error ) ) return false;
    if ( !ReadRecipeParameter( recipe, "materialTint", style.materialTint, error ) ) return false;
    if ( radius == 0.f ) radius = style.referenceRadius;
    float const scale = radius / style.referenceRadius;
    if ( !LightningIsFinite( center ) || !std::isfinite( scale ) || scale <= 0.f || !std::isfinite( 8.f * scale ) ||
         style.pathPoints < 2 || style.pathPoints > 256 || style.branchCount < 0 || style.branchCount > 64 ||
         style.firstBranchPoint < 0 || style.branchStride < 1 || style.branchStride > 256 ||
         style.firstBranchPoint >= style.pathPoints || style.firstBranchPoint + ( style.branchCount - 1 ) * style.branchStride >= style.pathPoints ||
         style.fragmentCount < 1 || style.fragmentCount > 256 || style.arcCount < 0 || style.arcCount > style.fragmentCount ||
         style.startTimes.empty() || style.startTimes.size() > 256 || style.darkFragmentPeriod < 1 || style.starPoints < 4 || style.starPoints > 256 )
    {
        error = "Invalid lightning storm geometry, timeline or radius.";
        return false;
    }
    error = "Lightning storm placement exceeded finite coordinates.";
    storm.m_strikes.resize( style.startTimes.size() );
    storm.m_scale = scale;
    std::uint32_t state = m_randomState;
    for ( std::size_t index = 0; index < storm.m_strikes.size(); ++index )
    {
        Strike& strike = storm.m_strikes [ index ];
        strike.m_startTime = style.startTimes [ index ];
        strike.m_path.resize( style.pathPoints );
        strike.m_branches.resize( style.branchCount );
        strike.m_fragmentVelocities.resize( style.fragmentCount );
        strike.m_fragmentLifetimes.resize( style.fragmentCount );
        float const angle = LightningRandom( state ) * 360.f;
        float const distance = std::sqrt( LightningRandom( state ) ) * radius * style.landingRadius;
        strike.m_landingPosition = center + Vec3( CosDegrees( angle ) * distance, SinDegrees( angle ) * distance, 0.f );
        if ( !LightningIsFinite( strike.m_landingPosition ) )
        {
            return false;
        }
        for ( std::size_t pointIndex = 0; pointIndex < strike.m_path.size(); ++pointIndex )
        {
            float const fraction = static_cast< float >( pointIndex ) / static_cast< float >( strike.m_path.size() - 1 );
            float const jitter = std::sin( fraction * 3.141592654f ) * scale;
            float const x = ( LightningRandom( state ) - 0.5f ) * style.jitterX * jitter;
            float const y = ( LightningRandom( state ) - 0.5f ) * style.jitterY * jitter;
            strike.m_path [ pointIndex ] = strike.m_landingPosition + Vec3( x, y, style.channelHeight * scale * ( 1.f - fraction ) + style.channelFloor );
            if ( !LightningIsFinite( strike.m_path [ pointIndex ] ) )
            {
                return false;
            }
        }
        strike.m_path.back() = strike.m_landingPosition + Vec3( 0.f, 0.f, style.channelFloor );
        for ( std::size_t branchIndex = 0; branchIndex < strike.m_branches.size(); ++branchIndex )
        {
            std::array< Vec3, 3 >& branch = strike.m_branches [ branchIndex ];
            branch [ 0 ] = strike.m_path [ style.firstBranchPoint + branchIndex * style.branchStride ];
            float const sideSample = LightningRandom( state );
            float const side = style.branchLeftProbability == 1.f || sideSample < style.branchLeftProbability ? -1.f : 1.f;
            branch [ 1 ] = branch [ 0 ] + Vec3( side * ( style.branchFirstX + LightningRandom( state ) * style.branchFirstJitter ), ( LightningRandom( state ) - 0.5f ) * style.branchLateralJitter, -style.branchFirstDrop ) * scale;
            branch [ 2 ] = branch [ 1 ] + Vec3( side * ( style.branchSecondX + LightningRandom( state ) * style.branchSecondJitter ), ( LightningRandom( state ) - 0.5f ) * style.branchLateralJitter, -style.branchSecondDrop ) * scale;
            if ( !LightningIsFinite( branch [ 1 ] ) || !LightningIsFinite( branch [ 2 ] ) )
            {
                return false;
            }
        }
        for ( std::size_t fragmentIndex = 0; fragmentIndex < strike.m_fragmentVelocities.size(); ++fragmentIndex )
        {
            float const direction = LightningRandom( state ) * 360.f;
            float const speed = style.fragmentSpeed + LightningRandom( state ) * style.fragmentSpeedJitter;
            strike.m_fragmentVelocities [ fragmentIndex ] = Vec3( CosDegrees( direction ) * speed, SinDegrees( direction ) * speed, style.fragmentLift + LightningRandom( state ) * style.fragmentLiftJitter ) * scale;
            strike.m_fragmentLifetimes [ fragmentIndex ] = style.fragmentLife + LightningRandom( state ) * style.fragmentLifeJitter;
            if ( !LightningIsFinite( strike.m_fragmentVelocities [ fragmentIndex ] ) )
            {
                return false;
            }
        }
    }
    m_storms.push_back( std::move( storm ) );
    m_randomState = state;
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningAOE::Update( float deltaSeconds )
{
    if ( !std::isfinite( deltaSeconds ) || deltaSeconds <= 0.f )
    {
        return;
    }
    std::size_t writeIndex = 0;
    for ( std::size_t index = 0; index < m_storms.size(); ++index )
    {
        Storm& storm = m_storms [ index ];
        storm.m_elapsedSeconds += static_cast< double >( deltaSeconds );
        if ( storm.m_elapsedSeconds >= storm.m_style.stormSeconds )
        {
            continue;
        }
        if ( writeIndex != index )
        {
            m_storms [ writeIndex ] = std::move( storm );
        }
        ++writeIndex;
    }
    m_storms.resize( writeIndex );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningAOE::Render( Camera const& camera ) const
{
    m_glowVertices.clear();
    m_coreVertices.clear();
    m_impactVertices.clear();
    if ( m_storms.empty() || !g_engine || !g_engine->m_render )
    {
        return;
    }
    Vec3 const cameraPosition = camera.GetPosition();
    if ( !LightningIsFinite( cameraPosition ) )
    {
        return;
    }
    auto const* material = &m_storms.front().m_style;
    for ( Storm const& storm : m_storms )
    {
        auto const& style = storm.m_style;
        if ( style.materialEmissive != material->materialEmissive || !( style.materialTint == material->materialTint ) )
        {
            DrawMesh( *material );
            m_glowVertices.clear();
            m_coreVertices.clear();
            m_impactVertices.clear();
            material = &style;
        }
        float const scale = storm.m_scale;
        for ( Strike const& strike : storm.m_strikes )
        {
            float const age = static_cast< float >( storm.m_elapsedSeconds ) - strike.m_startTime;
            if ( age < 0.f )
            {
                continue;
            }
            if ( age < style.channelSeconds )
            {
                float const progress = LightningClamp( age / style.leaderSeconds, 0.f, 1.f );
                float const opacity = LightningChannelOpacity( age, style );
                AddLightningPath( m_glowVertices, m_coreVertices, strike.m_path.data(), strike.m_path.size(), progress, scale, opacity, cameraPosition, 1.f, style );
                for ( std::size_t branchIndex = 0; branchIndex < strike.m_branches.size(); ++branchIndex )
                {
                    float const branchProgress = LightningClamp( ( progress * static_cast< float >( style.pathPoints - 1 ) - static_cast< float >( style.firstBranchPoint + branchIndex * style.branchStride ) ) / 2.f, 0.f, 1.f );
                    std::array< Vec3, 3 > const& branch = strike.m_branches [ branchIndex ];
                    AddLightningPath( m_glowVertices, m_coreVertices, branch.data(), branch.size(), branchProgress, scale, opacity * style.branchOpacity, cameraPosition, style.branchWidth, style );
                }
            }
            float const hitAge = age - style.leaderSeconds;
            if ( hitAge < 0.f || hitAge > style.impactSeconds )
            {
                continue;
            }
            Vec3 const landing = strike.m_landingPosition + Vec3( 0.f, 0.f, style.impactFloor );
            float const flash = std::exp( -hitAge * style.flashDecay );
            if ( hitAge < style.starSeconds )
            {
                float const growth = 1.f + hitAge * style.starGrowth;
                for ( int pointIndex = 0; pointIndex < style.starPoints; ++pointIndex )
                {
                    float const angleA = ( 360.f / style.starPoints ) * static_cast< float >( pointIndex ) + strike.m_startTime * style.starPhase;
                    float const angleB = angleA + 360.f / style.starPoints;
                    float const radiusA = ( pointIndex % 2 == 0 ? style.starOuterRadius : style.starInnerRadius ) * scale * growth;
                    float const radiusB = ( pointIndex % 2 == 0 ? style.starInnerRadius : style.starOuterRadius ) * scale * growth;
                    Vec3 const a = landing + Vec3( CosDegrees( angleA ) * radiusA, SinDegrees( angleA ) * radiusA, 0.f );
                    Vec3 const b = landing + Vec3( CosDegrees( angleB ) * radiusB, SinDegrees( angleB ) * radiusB, 0.f );
                    Rgba8 const edge( 0, 0, 0, 0 );
                    AddLightningTriangle( m_impactVertices, landing, a, b, LightningFade( style.starColor, flash ), edge, edge );
                    Vec3 const glowA = landing + ( a - landing ) * style.starGlowScale;
                    Vec3 const glowB = landing + ( b - landing ) * style.starGlowScale;
                    AddLightningTriangle( m_glowVertices, landing, glowA, glowB, LightningFade( style.starGlowColor, flash * style.starGlowOpacity ), edge, edge );
                }
            }
            for ( std::size_t fragmentIndex = 0; fragmentIndex < strike.m_fragmentVelocities.size(); ++fragmentIndex )
            {
                float const lifetime = strike.m_fragmentLifetimes [ fragmentIndex ];
                if ( hitAge >= lifetime )
                {
                    continue;
                }
                Vec3 const velocity = strike.m_fragmentVelocities [ fragmentIndex ];
                float const previousAge = hitAge > style.fragmentTailSeconds ? hitAge - style.fragmentTailSeconds : 0.f;
                Vec3 head = landing + velocity * hitAge - Vec3( 0.f, 0.f, style.fragmentGravity * scale * hitAge * hitAge );
                Vec3 tail = landing + velocity * previousAge - Vec3( 0.f, 0.f, style.fragmentGravity * scale * previousAge * previousAge );
                if ( head.z < landing.z ) head.z = landing.z;
                if ( tail.z < landing.z ) tail.z = landing.z;
                float const opacity = 1.f - hitAge / lifetime;
                Rgba8 const tint = fragmentIndex % style.darkFragmentPeriod == 0 ? style.darkFragmentColor : style.brightFragmentColor;
                AddLightningSegment( m_impactVertices, tail, head, style.fragmentWidth * scale, LightningFade( tint, opacity ), cameraPosition, false );
            }
            if ( hitAge >= style.arcStartSeconds && hitAge < style.arcEndSeconds )
            {
                float const opacity = ( style.arcEndSeconds - hitAge ) / style.arcFadeDuration;
                for ( int arcIndex = 0; arcIndex < style.arcCount; ++arcIndex )
                {
                    Vec3 const velocity = strike.m_fragmentVelocities [ static_cast< std::size_t >( arcIndex ) ];
                    Vec3 direction;
                    if ( !LightningDirection( Vec3::ZERO, Vec3( velocity.x, velocity.y, 0.f ), direction ) ) continue;
                    Vec3 const tangent( -direction.y, direction.x, 0.f );
                    Vec3 const a = landing + direction * style.arcStartRadius * scale;
                    Vec3 const b = landing + ( direction * style.arcBendRadius + tangent * style.arcBendOffset ) * scale;
                    Vec3 const c = landing + direction * style.arcEndRadius * scale;
                    Rgba8 const tint = LightningFade( style.arcColor, opacity * style.arcOpacity );
                    AddLightningSegment( m_impactVertices, a, b, style.arcWidth * scale, tint, cameraPosition, false );
                    AddLightningSegment( m_impactVertices, b, c, style.arcWidth * scale, tint, cameraPosition, false );
                }
            }
        }
    }
    DrawMesh( *material );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningAOE::DrawMesh( LightningStormStyle const& material ) const
{
    if ( m_glowVertices.empty() && m_coreVertices.empty() && m_impactVertices.empty() )
    {
        return;
    }
    Renderer& renderer = *g_engine->m_render;
    renderer.BindShader( ShaderType::VFX );
    renderer.BindTexture( static_cast< Texture const* >( nullptr ) );
    renderer.SetBlendMode( BlendMode::ADDITIVE );
    renderer.SetDepthMode( DepthMode::READ_ONLY_LESS_EQUAL );
    renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_NONE );
    renderer.SetMaterialConstants( 0.f, 0.5f, 1.f, material.materialEmissive, material.materialTint );
    renderer.SetModelConstants( Mat44(), Rgba8::WHITE );
    if ( !m_glowVertices.empty() ) renderer.DrawVertexArray( m_glowVertices );
    if ( !m_coreVertices.empty() ) renderer.DrawVertexArray( m_coreVertices );
    if ( !m_impactVertices.empty() ) renderer.DrawVertexArray( m_impactVertices );
    renderer.UnbindTexture( ShaderResourceSlot::DIFFUSE );
    renderer.SetMaterialConstants();
    renderer.SetBlendMode( BlendMode::OPAQUE );
    renderer.SetDepthMode( DepthMode::READ_WRITE_LESS_EQUAL );
    renderer.SetRasterizerMode( RasterizerMode::SOLID_CULL_BACK );
    renderer.BindShader( ShaderType::Default );
}

//-----------------------------------------------------------------------------------------------
void GameplayCue_LightningAOE::Clear()
{
    m_storms.clear();
    m_glowVertices.clear();
    m_coreVertices.clear();
    m_impactVertices.clear();
    m_randomState = 0x61C88647u;
}
