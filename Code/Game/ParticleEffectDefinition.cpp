#include "Game/ParticleEffectDefinition.hpp"

#include "ThirdParty/stb/stb_image.h"

#include <windows.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xmllite.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <type_traits>

#ifdef OPAQUE
#undef OPAQUE
#endif

#pragma comment( lib, "shlwapi.lib" )
#pragma comment( lib, "xmllite.lib" )

using Microsoft::WRL::ComPtr;
using ParticleAttributes = std::map< std::string, std::string >;

static std::map< std::string, ParticleEffectDefinition > s_definitions;

//-----------------------------------------------------------------------------------------------
static bool NormalizeParticleId( std::string& id )
{
    if ( id.size() != 36 || id == "00000000-0000-0000-0000-000000000000" )
    {
        return false;
    }
    for ( size_t index = 0; index < id.size(); ++index )
    {
        char& c = id[index];
        if ( index == 8 || index == 13 || index == 18 || index == 23 )
        {
            if ( c != '-' ) return false;
            continue;
        }
        if ( c >= 'A' && c <= 'F' ) c = static_cast<char>( c + ( 'a' - 'A' ) );
        if ( !( c >= 'a' && c <= 'f' ) && !( c >= '0' && c <= '9' ) ) return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadBoundedFile( std::filesystem::path const& path, int byteLimit, std::vector<unsigned char>& bytes )
{
    std::ifstream file( path, std::ios::binary | std::ios::ate );
    std::streamoff const size = file.tellg();
    if ( size <= 0 || size > byteLimit ) return false;

    bytes.resize( static_cast<size_t>( size ) );
    file.seekg( 0 );
    return static_cast<bool>( file.read( reinterpret_cast<char*>( bytes.data() ), size ) );
}

//-----------------------------------------------------------------------------------------------
static bool ValidateParticleTexture( std::string const& path )
{
    std::vector<unsigned char> bytes;
    if ( !ReadBoundedFile( path, 32 * 1024 * 1024, bytes ) ) return false;

    int width = 0;
    int height = 0;
    int components = 0;
    int const length = static_cast<int>( bytes.size() );
    if ( !stbi_info_from_memory( bytes.data(), length, &width, &height, &components ) ||
         width < 1 || height < 1 || width > 4096 || height > 4096 || width * height > 4 * 1024 * 1024 ) return false;

    unsigned char* pixels = stbi_load_from_memory( bytes.data(), length, &width, &height, &components, STBI_rgb_alpha );
    if ( !pixels ) return false;
    stbi_image_free( pixels );
    return true;
}

//-----------------------------------------------------------------------------------------------
template<typename T>
static bool ParseNumber( std::string_view text, T& number )
{
    if ( text.empty() ) return false;
    auto const result = std::from_chars( text.data(), text.data() + text.size(), number );
    if ( result.ec != std::errc{} || result.ptr != text.data() + text.size() ) return false;
    if constexpr ( std::is_floating_point_v<T> )
    {
        return std::isfinite( number );
    }
    else
    {
        return true;
    }
}

//-----------------------------------------------------------------------------------------------
template<typename T, size_t N>
static bool ParseComponents( std::string_view text, T ( &values )[N] )
{
    for ( size_t index = 0; index < N; ++index )
    {
        size_t const comma = text.find( ',' );
        if ( ( comma == text.npos ) != ( index + 1 == N ) || !ParseNumber( text.substr( 0, comma ), values[index] ) ) return false;
        if ( comma != text.npos ) text.remove_prefix( comma + 1 );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ParseColor( std::string_view text, Rgba8& color )
{
    unsigned char components[4] = {};
    if ( !ParseComponents( text, components ) ) return false;
    color = Rgba8( components[0], components[1], components[2], components[3] );
    return true;
}

//-----------------------------------------------------------------------------------------------
template<typename T>
static bool ParseEnum( std::string_view text, T& value, std::initializer_list<std::pair<std::string_view, T>> options )
{
    for ( auto const& option : options )
    {
        if ( option.first == text )
        {
            value = option.second;
            return true;
        }
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadLayerAttribute( ParticleEffectLayer& layer, std::string const& name, std::string const& text )
{
    ParticleEmitterConfig& config = layer.m_config;
    static std::pair<std::string_view, FloatRange ParticleEmitterConfig::*> const ranges[] = {
        { "spawnOffsetXRange", &ParticleEmitterConfig::m_spawnOffsetXRange }, { "spawnOffsetYRange", &ParticleEmitterConfig::m_spawnOffsetYRange },
        { "spawnOffsetZRange", &ParticleEmitterConfig::m_spawnOffsetZRange }, { "spawnRadiusRange", &ParticleEmitterConfig::m_spawnRadiusRange },
        { "radialSpeedRange", &ParticleEmitterConfig::m_radialSpeedRange }, { "tangentialSpeedRange", &ParticleEmitterConfig::m_tangentialSpeedRange },
        { "verticalSpeedRange", &ParticleEmitterConfig::m_verticalSpeedRange }, { "speedRange", &ParticleEmitterConfig::m_speedRange },
        { "lifetimeRange", &ParticleEmitterConfig::m_lifetimeRange }, { "startSizeRange", &ParticleEmitterConfig::m_startSizeRange },
        { "endSizeRange", &ParticleEmitterConfig::m_endSizeRange }, { "rotationDegreesRange", &ParticleEmitterConfig::m_rotationDegreesRange },
        { "angularVelocityRange", &ParticleEmitterConfig::m_angularVelocityRange },
        { "yawRange", &ParticleEmitterConfig::m_yawRange }, { "pitchRange", &ParticleEmitterConfig::m_pitchRange },
        { "rollRange", &ParticleEmitterConfig::m_rollRange }, { "helixRadiusRange", &ParticleEmitterConfig::m_helixRadiusRange },
        { "helixAxisRange", &ParticleEmitterConfig::m_helixAxisRange }, { "helixAngularSpeedRange", &ParticleEmitterConfig::m_helixAngularSpeedRange },
        { "helixAxisSpeedRange", &ParticleEmitterConfig::m_helixAxisSpeedRange }
    };
    for ( auto const& range : ranges )
    {
        if ( name != range.first ) continue;
        float endpoints[2] = {};
        if ( !ParseComponents( text, endpoints ) || endpoints[0] > endpoints[1] ) return false;
        config.*range.second = FloatRange( endpoints[0], endpoints[1] );
        return true;
    }

    if ( name == "name" ) return text.find_first_not_of( " \t\r\n" ) != text.npos;
    if ( name == "burstCount" ) return ParseNumber( text, layer.m_burstCount ) && layer.m_burstCount >= 0;
    if ( name == "spawnRate" ) return ParseNumber( text, config.m_spawnRate ) && config.m_spawnRate >= 0.f;
    if ( name == "emissionDuration" ) return ParseNumber( text, config.m_emissionDuration ) && config.m_emissionDuration >= 0.f;
    if ( name == "maxParticles" ) return ParseNumber( text, config.m_maxParticles ) && config.m_maxParticles >= 1 && config.m_maxParticles <= 16384;
    if ( name == "maxSpawnPerUpdate" ) return ParseNumber( text, config.m_maxSpawnPerUpdate ) && config.m_maxSpawnPerUpdate >= 1 && config.m_maxSpawnPerUpdate <= 4096;
    if ( name == "emissiveIntensity" ) return ParseNumber( text, config.m_emissiveIntensity ) && config.m_emissiveIntensity >= 0.f;
    if ( name == "attractionStrength" ) return ParseNumber( text, config.m_attractionStrength );
    if ( name == "ribbonWidthStart" ) return ParseNumber( text, config.m_ribbonWidthStart );
    if ( name == "ribbonWidthEnd" ) return ParseNumber( text, config.m_ribbonWidthEnd );
    if ( name == "ribbonPointLifetime" ) return ParseNumber( text, config.m_ribbonPointLifetime );
    if ( name == "ribbonSampleInterval" ) return ParseNumber( text, config.m_ribbonSampleInterval );
    if ( name == "ribbonMaxPoints" ) return ParseNumber( text, config.m_ribbonMaxPoints );
    if ( name == "useLocalSpace" ) return ParseEnum( text, config.m_useLocalSpace, { { "true", true }, { "false", false } } );
    if ( name == "useLocalTransform" ) return ParseEnum( text, config.m_useLocalTransform, { { "true", true }, { "false", false } } );
    if ( name == "looping" ) return ParseEnum( text, config.m_looping, { { "true", true }, { "false", false } } );
    if ( name == "startColor" ) return ParseColor( text, config.m_startColor );
    if ( name == "endColor" ) return ParseColor( text, config.m_endColor );
    if ( name == "offset" )
    {
        float xyz[3] = {};
        if ( !ParseComponents( text, xyz ) ) return false;
        layer.m_offset = Vec3( xyz[0], xyz[1], xyz[2] );
        return true;
    }
    if ( name == "sizeAspect" )
    {
        float xy[2] = {};
        if ( !ParseComponents( text, xy ) || xy[0] <= 0.f || xy[1] <= 0.f ) return false;
        config.m_sizeAspect = Vec2( xy[0], xy[1] );
        return true;
    }
    if ( name == "texturePath" )
    {
        config.m_texturePath = text;
        return !text.empty();
    }
    if ( name == "motionMode" )
        return ParseEnum( text, config.m_motionMode, { { "Directional", ParticleMotionMode::Directional }, { "Radial", ParticleMotionMode::Radial }, { "Helix", ParticleMotionMode::Helix } } );
    if ( name == "renderMode" )
        return ParseEnum( text, config.m_renderMode, { { "Billboard", ParticleRenderMode::Billboard }, { "GroundPlane", ParticleRenderMode::GroundPlane }, { "Ribbon", ParticleRenderMode::Ribbon } } );
    if ( name == "blendMode" )
        return ParseEnum( text, config.m_blendMode, { { "ALPHA", BlendMode::ALPHA }, { "ADDITIVE", BlendMode::ADDITIVE }, { "OPAQUE", BlendMode::OPAQUE } } );
    if ( name == "billboardType" )
        return ParseEnum( text, config.m_billboardType, { { "None", BillboardType::None }, { "WORLD_UP_FACING", BillboardType::WORLD_UP_FACING },
            { "WORLD_UP_OPPOSING", BillboardType::WORLD_UP_OPPOSING }, { "FULL_FACING", BillboardType::FULL_FACING }, { "FULL_OPPOSING", BillboardType::FULL_OPPOSING } } );
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ToUtf8( wchar_t const* text, UINT length, std::string& value )
{
    value.clear();
    if ( length == 0 ) return true;
    int const wideLength = static_cast<int>( length );
    int const size = WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, text, wideLength, nullptr, 0, nullptr, nullptr );
    if ( size <= 0 ) return false;
    value.resize( size );
    return WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, text, wideLength, value.data(), size, nullptr, nullptr ) == size;
}

//-----------------------------------------------------------------------------------------------
static bool ReadElement( IXmlReader* reader, std::string& tag, ParticleAttributes& attributes )
{
    wchar_t const* text = nullptr;
    UINT length = 0;
    if ( FAILED( reader->GetQualifiedName( &text, &length ) ) || !ToUtf8( text, length, tag ) ) return false;
    HRESULT result = reader->MoveToFirstAttribute();
    while ( result == S_OK )
    {
        std::string name;
        std::string value;
        if ( FAILED( reader->GetQualifiedName( &text, &length ) ) || !ToUtf8( text, length, name ) ||
             FAILED( reader->GetValue( &text, &length ) ) || !ToUtf8( text, length, value ) ) return false;
        attributes.emplace( std::move( name ), std::move( value ) );
        result = reader->MoveToNextAttribute();
    }
    return result == S_FALSE && SUCCEEDED( reader->MoveToElement() );
}

//-----------------------------------------------------------------------------------------------
static bool ReadCurveKey( std::string const& curve, ParticleAttributes const& attributes, ParticleEmitterConfig& config )
{
    auto time = attributes.find( "time" );
    auto value = attributes.find( "value" );
    float t = 0.f;
    if ( attributes.size() != 2 || time == attributes.end() || value == attributes.end() ||
         !ParseNumber( time->second, t ) || t < 0.f || t > 1.f ) return false;
    if ( curve == "ColorOverLifetime" )
    {
        Rgba8 color;
        if ( config.m_colorOverLifetime.size() >= 64 || !ParseColor( value->second, color ) ) return false;
        config.m_colorOverLifetime.push_back( { t, color } );
        return true;
    }
    auto& keys = curve == "SizeOverLifetime" ? config.m_sizeOverLifetime : config.m_alphaOverLifetime;
    float scalar = 0.f;
    if ( keys.size() >= 64 || !ParseNumber( value->second, scalar ) ) return false;
    keys.push_back( { t, scalar } );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadEffectHeader( ParticleAttributes const& fields, std::string& id, std::string& name, std::string& error )
{
    for ( auto const& field : fields )
    {
        if ( field.first != "version" && field.first != "id" && field.first != "name" )
        {
            error = "Unknown ParticleEffectAsset attribute " + field.first;
            return false;
        }
    }
    auto version = fields.find( "version" );
    auto guid = fields.find( "id" );
    auto displayName = fields.find( "name" );
    if ( version == fields.end() || version->second != "1" )
    {
        error = "ParticleEffectAsset version must be 1";
        return false;
    }
    if ( guid == fields.end() || !NormalizeParticleId( id = guid->second ) )
    {
        error = "ParticleEffectAsset id must be a nonempty GUID";
        return false;
    }
    if ( displayName == fields.end() || displayName->second.find_first_not_of( " \t\r\n" ) == std::string::npos )
    {
        error = "ParticleEffectAsset name must not be blank";
        return false;
    }
    name = displayName->second;
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadEffectLayer( ParticleAttributes const& fields, std::set<std::string>& names, ParticleEffectLayer& layer, std::string& error )
{
    for ( char const* required : { "name", "offset", "burstCount", "texturePath" } )
    {
        if ( fields.count( required ) == 0 )
        {
            error = "Layer " + ( fields.count( "name" ) ? fields.at( "name" ) : std::string() ) + " is missing " + required;
            return false;
        }
    }
    layer.m_name = fields.at( "name" );
    if ( !names.insert( layer.m_name ).second )
    {
        error = "Duplicate Layer name " + layer.m_name;
        return false;
    }
    for ( auto const& field : fields )
    {
        if ( !ReadLayerAttribute( layer, field.first, field.second ) )
        {
            error = "Layer " + layer.m_name + ": invalid or unknown attribute " + field.first;
            return false;
        }
    }
    return true;
}

static char const* const RECIPE_TYPE_NAMES[] = { "float", "int", "bool", "range", "vec3", "color", "floatList", "string" };

//-----------------------------------------------------------------------------------------------
char const* GetParticleRecipeTypeName( ParticleRecipeValue const& value )
{
    return RECIPE_TYPE_NAMES[value.index()];
}

//-----------------------------------------------------------------------------------------------
ParticleRecipeParameter const* ParticleEffectRecipe::FindParam( std::string const& name ) const
{
    for ( ParticleRecipeParameter const& parameter : m_parameters )
    {
        if ( parameter.m_name == name ) return &parameter;
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectRecipe const& ParticleEffectDefinition::GetRecipe() const
{
    return m_recipe;
}

//-----------------------------------------------------------------------------------------------
static bool ReadRecipeValue( size_t type, std::string_view text, ParticleRecipeValue& out )
{
    float values[3] = {};
    switch ( type )
    {
    case 0:
        if ( !ParseNumber( text, values[0] ) ) return false;
        out = values[0];
        return true;
    case 1:
    {
        int integer = 0;
        if ( !ParseNumber( text, integer ) ) return false;
        out = integer;
        return true;
    }
    case 2:
        if ( text != "true" && text != "false" ) return false;
        out = text == "true";
        return true;
    case 3:
    {
        float endpoints[2] = {};
        if ( !ParseComponents( text, endpoints ) || endpoints[0] > endpoints[1] ) return false;
        out = FloatRange( endpoints[0], endpoints[1] );
        return true;
    }
    case 4:
        if ( !ParseComponents( text, values ) ) return false;
        out = Vec3( values[0], values[1], values[2] );
        return true;
    case 5:
    {
        Rgba8 color;
        if ( !ParseColor( text, color ) ) return false;
        out = color;
        return true;
    }
    case 6:
    {
        std::vector<float> numbers;
        for ( ;; )
        {
            size_t const comma = text.find( ',' );
            float item = 0.f;
            if ( numbers.size() >= 256 || !ParseNumber( text.substr( 0, comma ), item ) ) return false;
            numbers.push_back( item );
            if ( comma == text.npos ) break;
            text.remove_prefix( comma + 1 );
        }
        out = std::move( numbers );
        return true;
    }
    case 7:
        if ( text.empty() || text.size() > 128 || text.find_first_not_of( " \t\r\n" ) == text.npos ) return false;
        out = std::string( text );
        return true;
    default:
        return false;
    }
}

//-----------------------------------------------------------------------------------------------
bool ParseParticleRecipeValue( ParticleRecipeValue const& prototype, std::string const& text, ParticleRecipeValue& out, std::string& error )
{
    if ( ReadRecipeValue( prototype.index(), text, out ) ) return true;
    error = "Invalid " + std::string( GetParticleRecipeTypeName( prototype ) ) + " recipe value";
    return false;
}

//-----------------------------------------------------------------------------------------------
static std::string RecipeFloatText( float number )
{
    char buffer[64];
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), number );
    return std::string( buffer, result.ptr );
}

//-----------------------------------------------------------------------------------------------
std::string FormatParticleRecipeValue( ParticleRecipeValue const& value )
{
    if ( auto number = std::get_if<float>( &value ) ) return RecipeFloatText( *number );
    if ( auto integer = std::get_if<int>( &value ) ) return std::to_string( *integer );
    if ( auto flag = std::get_if<bool>( &value ) ) return *flag ? "true" : "false";
    if ( auto range = std::get_if<FloatRange>( &value ) ) return RecipeFloatText( range->m_min ) + "," + RecipeFloatText( range->m_max );
    if ( auto vector = std::get_if<Vec3>( &value ) ) return RecipeFloatText( vector->x ) + "," + RecipeFloatText( vector->y ) + "," + RecipeFloatText( vector->z );
    if ( auto color = std::get_if<Rgba8>( &value ) )
        return std::to_string( color->r ) + "," + std::to_string( color->g ) + "," + std::to_string( color->b ) + "," + std::to_string( color->a );
    if ( auto numbers = std::get_if<std::vector<float>>( &value ) )
    {
        std::string text;
        for ( float item : *numbers )
        {
            if ( !text.empty() ) text += ',';
            text += RecipeFloatText( item );
        }
        return text;
    }
    return std::get<std::string>( value );
}

//-----------------------------------------------------------------------------------------------
bool EqualParticleRecipeValues( ParticleRecipeValue const& first, ParticleRecipeValue const& second )
{
    return first == second;
}


struct RecipeField
{
    char const*          m_name;
    char const*          m_type;
    double               m_min;
    double               m_max;
    ParticleEmissionMode m_emission = ParticleEmissionMode::Burst;
    ParticleMotionMode   m_motion   = ParticleMotionMode::Directional;
    ParticleRenderMode   m_render   = ParticleRenderMode::Billboard;
    bool                 m_local    = false;
    bool                 m_transform = false;
    char const*          m_legacyDefault = nullptr;
};

//-----------------------------------------------------------------------------------------------
static RecipeField LegacyProfileField( char const* name, char const* type, double minValue, double maxValue, char const* legacyDefault )
{
    RecipeField field = { name, type, minValue, maxValue };
    field.m_legacyDefault = legacyDefault;
    return field;
}

static constexpr float POSITIVE_PROFILE_MIN = std::numeric_limits<float>::denorm_min();
static constexpr float PROFILE_MAX          = ( std::numeric_limits<float>::max )();

static RecipeField const AreaFields[] = {
    LegacyProfileField( "referenceRadius", "float", POSITIVE_PROFILE_MIN, PROFILE_MAX, "2.5" ),
};

static RecipeField const ActorAttachmentFields[] = {
    LegacyProfileField( "referenceRadius", "float", POSITIVE_PROFILE_MIN, PROFILE_MAX, "0.5" ),
    LegacyProfileField( "referenceHeight", "float", POSITIVE_PROFILE_MIN, PROFILE_MAX, "1" ),
    LegacyProfileField( "minRadius",       "float", POSITIVE_PROFILE_MIN, PROFILE_MAX, "0.25" ),
    LegacyProfileField( "minHeight",       "float", POSITIVE_PROFILE_MIN, PROFILE_MAX, "0.5" ),
};

static RecipeField const HitImpactFields[] = {
    LegacyProfileField( "heavyDamageThreshold", "float", POSITIVE_PROFILE_MIN, PROFILE_MAX, "30" ),
};

static RecipeField const LightningProjectileFields[] = {
    LegacyProfileField( "haloLayer",   "string", 0, 0, "Halo" ),
    LegacyProfileField( "coreLayer",   "string", 0, 0, "Core" ),
    LegacyProfileField( "yawOffset",   "float", -PROFILE_MAX, PROFILE_MAX, "0" ),
    LegacyProfileField( "pitchOffset", "float", -PROFILE_MAX, PROFILE_MAX, "0" ),
    LegacyProfileField( "speedScale",  "float", 0, PROFILE_MAX, "1" ),
};

static RecipeField const WindProjectileFields[] = {
    { "shellLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, true, false },
    { "fragmentLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, true, false },
    { "trailLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "movementThreshold", "float", 0, 10000 },
    { "trailSpacing", "float", 1e-06, 10000 },
    { "minRate", "float", 1e-06, 10000 },
    { "maxRate", "float", 1e-06, 10000 },
};

static RecipeField const BreathFields[] = {
    { "smokeLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "fireLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "coreLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "emberLayer", "string", 0, 0, ParticleEmissionMode::UntilRemoved, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "referenceRange", "float", 1e-06, 10000 },
    { "referenceAngle", "float", 1e-06, 10000 },
    { "smokeSpread", "float", 0, 10000 },
    { "fireSpread", "float", 0, 10000 },
    { "coreSpread", "float", 0, 10000 },
    { "emberSpread", "float", 0, 10000 },
    { "smokeForward", "float", -10000, 10000 },
    { "smokeHeight", "float", -10000, 10000 },
    { "fireForward", "float", -10000, 10000 },
    { "fireHeight", "float", -10000, 10000 },
    { "coreForward", "float", -10000, 10000 },
    { "coreHeight", "float", -10000, 10000 },
    { "emberForward", "float", -10000, 10000 },
    { "emberHeight", "float", -10000, 10000 },
};

static RecipeField const WindDisplacementFields[] = {
    { "groundLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::GroundPlane, true, false },
    { "windLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Radial, ParticleRenderMode::Billboard, true, false },
    { "leafLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Radial, ParticleRenderMode::Billboard, true, false },
    { "minRadius", "float", 0, 10000 },
    { "minHeight", "float", 0, 10000 },
    { "upperHeightScale", "float", 0, 10000 },
    { "minUpperHeight", "float", 0, 10000 },
    { "groundHeight", "float", -10000, 10000 },
};

static RecipeField const WindBladeFields[] = {
    { "glowLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::GroundPlane, true, false },
    { "bodyLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::GroundPlane, true, false },
    { "wakeLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::GroundPlane, false, false },
    { "canvasScale", "float", 1e-06, 10000 },
    { "bodyHeadingOffset", "float", -10000, 10000 },
    { "tipDepth", "float", 0, 10000 },
    { "tipSpan", "float", 0, 10000 },
    { "maxWakeFadeSeconds", "float", 1e-06, 10000 },
    { "wakeTravelScale", "float", 1e-06, 10000 },
    { "wakePeriodFraction", "float", 1e-06, 10000 },
    { "maxWakeFrequency", "float", 1e-06, 10000 },
    { "wispHeadingOffset", "float", -10000, 10000 },
    { "wispOffset", "float", 0, 10000 },
};

static RecipeField const WindAOEFields[] = {
    { "openingLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::Ribbon, false, false },
    { "lowBandLayer", "string", 0, 0, ParticleEmissionMode::Rate, ParticleMotionMode::Helix, ParticleRenderMode::Ribbon, true, true },
    { "lowerBandLayer", "string", 0, 0, ParticleEmissionMode::Rate, ParticleMotionMode::Helix, ParticleRenderMode::Ribbon, true, true },
    { "upperBandLayer", "string", 0, 0, ParticleEmissionMode::Rate, ParticleMotionMode::Helix, ParticleRenderMode::Ribbon, true, true },
    { "highBandLayer", "string", 0, 0, ParticleEmissionMode::Rate, ParticleMotionMode::Helix, ParticleRenderMode::Ribbon, true, true },
    { "lowMistLayer", "string", 0, 0, ParticleEmissionMode::Rate, ParticleMotionMode::Helix, ParticleRenderMode::Billboard, true, true },
    { "highMistLayer", "string", 0, 0, ParticleEmissionMode::Rate, ParticleMotionMode::Helix, ParticleRenderMode::Billboard, true, true },
    { "leavesLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Helix, ParticleRenderMode::Billboard, true, true },
    { "dustLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Radial, ParticleRenderMode::Billboard, true, false },
    { "gritLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Radial, ParticleRenderMode::Billboard, true, false },
    { "referenceRadius", "float", 1e-06, 10000 },
    { "armCount", "int", 1, 64 },
    { "openingBegin", "float", 0, 10000 },
    { "openingStep", "float", 0, 10000 },
    { "armStep", "float", 0, 10000 },
    { "openingSpan", "float", 0, 10000 },
    { "spanStep", "float", 0, 10000 },
    { "startAngle", "float", -10000, 10000 },
    { "armAngle", "float", -10000, 10000 },
    { "twist", "float", -10000, 10000 },
    { "baseRadius", "float", 0, 10000 },
    { "radiusGrowth", "float", 0, 10000 },
    { "radiusRipple", "float", 0, 10000 },
    { "rippleFrequency", "float", 0, 10000 },
    { "baseHeight", "float", -10000, 10000 },
    { "heightGrowth", "float", 0, 10000 },
};

static RecipeField const LightningArcFields[] = {
    { "coreLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::Ribbon, false, false },
    { "glowLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::Ribbon, false, false },
    { "forkLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::Ribbon, false, false },
    { "lightLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "sparkLayer", "string", 0, 0, ParticleEmissionMode::Burst, ParticleMotionMode::Directional, ParticleRenderMode::Billboard, false, false },
    { "targetHeight", "float", -10000, 10000 },
    { "segmentLength", "float", 1e-06, 10000 },
    { "minSegments", "int", 3, 64 },
    { "maxSegments", "int", 3, 64 },
    { "maxSpread", "float", 0, 10000 },
    { "spreadPerLength", "float", 0, 10000 },
    { "fractionJitter", "float", 0, 10000 },
    { "normalScale", "float", 0, 10000 },
    { "maxForkLength", "float", 0, 10000 },
    { "forkLengthScale", "float", 0, 10000 },
    { "minForkFraction", "float", 0, 10000 },
    { "forkFractionJitter", "float", 0, 10000 },
    { "forkForward", "float", -10000, 10000 },
    { "forkLateral", "float", 0, 10000 },
    { "forkNormalJitter", "float", 0, 10000 },
    { "forkNormalBias", "float", 0, 10000 },
    { "bendFraction", "float", 0, 10000 },
    { "bendSpread", "float", 0, 10000 },
    { "widthReferenceLength", "float", 1e-06, 10000 },
    { "maxWidthScale", "float", POSITIVE_PROFILE_MIN, PROFILE_MAX },
    { "peakOpacity", "float", 0, 1 },
    { "endOpacity", "float", 0, 1 },
    { "minForkDistance", "float", 0, 10000 },
    { "holdFraction", "float", 0, 1 },
    { "fadeFraction", "float", 0, 1 },
    { "fadeOpacity", "float", 0, 1 },
    { "coreSeconds", "float", 1e-06, 10000 },
    { "forkSeconds", "float", 1e-06, 10000 },
    { "lightSeconds", "float", 1e-06, 10000 },
    { "sparkSeconds", "float", 1e-06, 10000 },
};

static RecipeField const LightningAOEFields[] = {
    { "firstFlashOpacity", "float", 0, 1 },
    { "branchLeftProbability", "float", 0, 1 },
    { "referenceRadius", "float", 1e-06, 10000 },
    { "leaderSeconds", "float", 1e-06, 10000 },
    { "stormSeconds", "float", 1e-06, 10000 },
    { "startTimes", "floatList", 0, 0 },
    { "pathPoints", "int", 3, 64 },
    { "branchCount", "int", 1, 64 },
    { "firstBranchPoint", "int", 1, 64 },
    { "branchStride", "int", 1, 64 },
    { "fragmentCount", "int", 1, 64 },
    { "landingRadius", "float", 0, 10000 },
    { "jitterX", "float", 0, 10000 },
    { "jitterY", "float", 0, 10000 },
    { "channelHeight", "float", -10000, 10000 },
    { "channelFloor", "float", 0, 10000 },
    { "branchFirstX", "float", 0, 10000 },
    { "branchFirstJitter", "float", 0, 10000 },
    { "branchSecondX", "float", 0, 10000 },
    { "branchSecondJitter", "float", 0, 10000 },
    { "branchLateralJitter", "float", 0, 10000 },
    { "branchFirstDrop", "float", 0, 10000 },
    { "branchSecondDrop", "float", 0, 10000 },
    { "fragmentSpeed", "float", 0, 10000 },
    { "fragmentSpeedJitter", "float", 0, 10000 },
    { "fragmentLift", "float", 0, 10000 },
    { "fragmentLiftJitter", "float", 0, 10000 },
    { "fragmentLife", "float", 1e-06, 10000 },
    { "fragmentLifeJitter", "float", 0, 10000 },
    { "glowWidth", "float", 0, 10000 },
    { "coreWidth", "float", 0, 10000 },
    { "glowColor", "color", 0, 0 },
    { "coreColor", "color", 0, 0 },
    { "glowOpacity", "float", 0, 1 },
    { "leaderOpacity", "float", 0, 1 },
    { "firstFlashSeconds", "float", 1e-06, 10000 },
    { "afterFlashSeconds", "float", 1e-06, 10000 },
    { "afterFlashOpacity", "float", 0, 1 },
    { "secondFlashSeconds", "float", 1e-06, 10000 },
    { "secondFlashOpacity", "float", 0, 1 },
    { "fadeEndSeconds", "float", 1e-06, 10000 },
    { "fadeDuration", "float", 1e-06, 10000 },
    { "channelSeconds", "float", 1e-06, 10000 },
    { "branchOpacity", "float", 0, 1 },
    { "branchWidth", "float", 0, 10000 },
    { "impactSeconds", "float", 1e-06, 10000 },
    { "impactFloor", "float", 0, 10000 },
    { "flashDecay", "float", 0, 10000 },
    { "starSeconds", "float", 1e-06, 10000 },
    { "starGrowth", "float", 0, 10000 },
    { "starPoints", "int", 4, 64 },
    { "starPhase", "float", -10000, 10000 },
    { "starOuterRadius", "float", 0, 10000 },
    { "starInnerRadius", "float", 0, 10000 },
    { "starColor", "color", 0, 0 },
    { "starGlowScale", "float", 0, 10000 },
    { "starGlowColor", "color", 0, 0 },
    { "starGlowOpacity", "float", 0, 1 },
    { "fragmentTailSeconds", "float", 1e-06, 10000 },
    { "fragmentGravity", "float", 0, 10000 },
    { "darkFragmentPeriod", "int", 1, 64 },
    { "darkFragmentColor", "color", 0, 0 },
    { "brightFragmentColor", "color", 0, 0 },
    { "fragmentWidth", "float", 0, 10000 },
    { "arcStartSeconds", "float", 1e-06, 10000 },
    { "arcEndSeconds", "float", 1e-06, 10000 },
    { "arcFadeDuration", "float", 1e-06, 10000 },
    { "arcCount", "int", 1, 64 },
    { "arcStartRadius", "float", 0, 10000 },
    { "arcBendRadius", "float", 0, 10000 },
    { "arcBendOffset", "float", 0, 10000 },
    { "arcEndRadius", "float", 0, 10000 },
    { "arcColor", "color", 0, 0 },
    { "arcOpacity", "float", 0, 1 },
    { "arcWidth", "float", 0, 10000 },
    { "materialEmissive", "float", 0, 10000 },
    { "materialTint", "color", 0, 0 },
};

struct RecipeSchema
{
    char const*        m_kind;
    char const*        m_id;
    RecipeField const* m_fields;
    size_t             m_count;
    bool               m_allowOtherLayers = false;
};

static RecipeSchema const RECIPE_SCHEMAS[] = {
    { "Area", FIRE_AOE_PARTICLE_EFFECT_ID, AreaFields, std::size( AreaFields ), true },
    { "Area", FROST_AOE_PARTICLE_EFFECT_ID, AreaFields, std::size( AreaFields ), true },
    { "Area", POISON_AOE_PARTICLE_EFFECT_ID, AreaFields, std::size( AreaFields ), true },
    { "ActorAttachment", BURNING_PARTICLE_EFFECT_ID, ActorAttachmentFields, std::size( ActorAttachmentFields ), true },
    { "ActorAttachment", POISONED_PARTICLE_EFFECT_ID, ActorAttachmentFields, std::size( ActorAttachmentFields ), true },
    { "ActorAttachment", FROST_PARTICLE_EFFECT_ID, ActorAttachmentFields, std::size( ActorAttachmentFields ), true },
    { "ActorAttachment", SHOCK_PARTICLE_EFFECT_ID, ActorAttachmentFields, std::size( ActorAttachmentFields ), true },
    { "HitImpact", HIT_IMPACT_PARTICLE_EFFECT_ID, HitImpactFields, std::size( HitImpactFields ), true },
    { "LightningProjectile", LIGHTNING_PROJECTILE_PARTICLE_EFFECT_ID, LightningProjectileFields, std::size( LightningProjectileFields ), true },
    { "WindProjectile", WIND_PROJECTILE_PARTICLE_EFFECT_ID, WindProjectileFields, std::size( WindProjectileFields ) },
    { "WindBlade", WIND_BLADE_PARTICLE_EFFECT_ID, WindBladeFields, std::size( WindBladeFields ) },
    { "Breath", BREATH_PARTICLE_EFFECT_ID, BreathFields, std::size( BreathFields ) },
    { "WindDisplacement", WIND_DISPLACEMENT_PARTICLE_EFFECT_ID, WindDisplacementFields, std::size( WindDisplacementFields ) },
    { "WindAOE", WIND_AOE_PARTICLE_EFFECT_ID, WindAOEFields, std::size( WindAOEFields ) },
    { "LightningArc", LIGHTNING_ARC_PARTICLE_EFFECT_ID, LightningArcFields, std::size( LightningArcFields ) },
    { "LightningAOE", LIGHTNING_AOE_PARTICLE_EFFECT_ID, LightningAOEFields, std::size( LightningAOEFields ) },
};

//-----------------------------------------------------------------------------------------------
static bool FitsParticlePhase( float end, float duration )
{
    float const tolerance = 2.f * std::numeric_limits<float>::epsilon() * duration;
    return end <= duration + tolerance;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateRecipeTiming( ParticleEffectRecipe const& recipe )
{
    auto scalar = [&recipe]( char const* name ) { return std::get<float>( recipe.FindParam( name )->m_value ); };
    auto count  = [&recipe]( char const* name ) { return std::get<int>( recipe.FindParam( name )->m_value ); };
    if ( recipe.m_kind == "WindProjectile" ) return scalar( "minRate" ) <= scalar( "maxRate" );
    if ( recipe.m_kind == "LightningArc" )
        return count( "minSegments" ) <= count( "maxSegments" ) && scalar( "holdFraction" ) < scalar( "fadeFraction" ) && scalar( "fadeFraction" ) < 1.f;
    if ( recipe.m_kind != "LightningAOE" ) return true;
    auto const& times = std::get<std::vector<float>>( recipe.FindParam( "startTimes" )->m_value );
    if ( times.empty() || times.size() > 64 || times.front() < 0.f ) return false;
    for ( size_t index = 1; index < times.size(); ++index )
    {
        if ( times[index] <= times[index - 1] ) return false;
    }
    float const leaderSeconds = scalar( "leaderSeconds" );
    float const channelSeconds = scalar( "channelSeconds" );
    float const impactSeconds = scalar( "impactSeconds" );
    float const strikeEnd = ( std::max )( channelSeconds, leaderSeconds + impactSeconds );
    float const fragmentEnd = scalar( "fragmentLife" ) + scalar( "fragmentLifeJitter" );
    float const impactEnd = ( std::max )( { scalar( "starSeconds" ), fragmentEnd, scalar( "arcEndSeconds" ) } );
    return FitsParticlePhase( times.back() + strikeEnd, scalar( "stormSeconds" ) ) &&
           FitsParticlePhase( leaderSeconds + scalar( "fadeEndSeconds" ), channelSeconds ) &&
           FitsParticlePhase( impactEnd, impactSeconds ) &&
           count( "firstBranchPoint" ) + ( count( "branchCount" ) - 1 ) * count( "branchStride" ) < count( "pathPoints" ) &&
           count( "arcCount" ) <= count( "fragmentCount" ) && count( "starPoints" ) % 2 == 0 &&
           scalar( "firstFlashSeconds" ) < scalar( "afterFlashSeconds" ) && scalar( "afterFlashSeconds" ) < scalar( "secondFlashSeconds" ) &&
           scalar( "secondFlashSeconds" ) < scalar( "fadeEndSeconds" ) &&
           scalar( "arcStartSeconds" ) < scalar( "arcEndSeconds" );
}

//-----------------------------------------------------------------------------------------------
static bool ValidateRecipeField( RecipeField const& field, ParticleRecipeValue const& value, std::vector<ParticleEffectLayer> const& layers,
                                 std::set<std::string>& usedLayers, bool allowOtherLayers )
{
    if ( std::string_view( field.m_type ) != GetParticleRecipeTypeName( value ) ) return false;
    if ( auto number = std::get_if<float>( &value ) )
    {
        return *number >= static_cast<float>( field.m_min ) && *number <= static_cast<float>( field.m_max );
    }
    if ( auto integer = std::get_if<int>( &value ) ) return *integer >= field.m_min && *integer <= field.m_max;
    if ( auto list = std::get_if<std::vector<float>>( &value ) )
    {
        for ( float number : *list ) if ( !std::isfinite( number ) ) return false;
        return true;
    }
    auto role = std::get_if<std::string>( &value );
    if ( !role ) return true;
    if ( !usedLayers.insert( *role ).second ) return false;
    for ( ParticleEffectLayer const& layer : layers )
    {
        if ( layer.m_name != *role ) continue;
        ParticleEmitterConfig const& config = layer.m_config;
        if ( allowOtherLayers ) return config.m_motionMode == field.m_motion;
        return layer.GetEmissionMode() == field.m_emission && config.m_motionMode == field.m_motion && config.m_renderMode == field.m_render &&
               config.m_useLocalSpace == field.m_local && config.m_useLocalTransform == field.m_transform;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
bool ValidateParticleEffectRecipe( ParticleEffectRecipe const& recipe, std::vector<ParticleEffectLayer> const& layers, std::string& error )
{
    if ( recipe.m_kind.empty() && recipe.m_parameters.empty() ) return true;
    for ( RecipeSchema const& schema : RECIPE_SCHEMAS )
    {
        if ( recipe.m_kind != schema.m_kind ) continue;
        if ( recipe.m_parameters.size() != schema.m_count )
        {
            error = recipe.m_kind + ": missing or unexpected recipe parameters";
            return false;
        }
        std::set<std::string> usedLayers;
        for ( size_t i = 0; i < schema.m_count; ++i )
        {
            RecipeField const& field = schema.m_fields[i];
            ParticleRecipeParameter const* parameter = recipe.FindParam( field.m_name );
            if ( !parameter || !ValidateRecipeField( field, parameter->m_value, layers, usedLayers, schema.m_allowOtherLayers ) )
            {
                error = recipe.m_kind + ": invalid parameter or layer binding " + field.m_name;
                return false;
            }
        }
        if ( ( !schema.m_allowOtherLayers && usedLayers.size() != layers.size() ) || !ValidateRecipeTiming( recipe ) )
        {
            error = recipe.m_kind + ": invalid layer count, timing, or geometry";
            return false;
        }
        return true;
    }
    error = "Unknown particle recipe " + recipe.m_kind;
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadRecipeParameter( ParticleAttributes const& fields, ParticleEffectRecipe& recipe, std::string& error )
{
    if ( fields.size() == 3 && fields.count( "type" ) && fields.count( "name" ) && fields.count( "value" ) &&
         recipe.m_parameters.size() < 256 && !recipe.FindParam( fields.at( "name" ) ) )
    {
        for ( size_t i = 0; i < std::size( RECIPE_TYPE_NAMES ); ++i )
        {
            if ( fields.at( "type" ) != RECIPE_TYPE_NAMES[i] ) continue;
            ParticleRecipeValue value;
            if ( !ReadRecipeValue( i, fields.at( "value" ), value ) ) break;
            recipe.m_parameters.push_back( { fields.at( "name" ), std::move( value ) } );
            return true;
        }
    }
    error = "Invalid or duplicate recipe parameter " + ( fields.count( "name" ) ? fields.at( "name" ) : std::string() );
    return false;
}


//-----------------------------------------------------------------------------------------------
static bool ResolveAssetRecipe( std::string const& id, ParticleEffectRecipe& recipe, std::string& error )
{
    bool suppliedFreeProfile = false;
    for ( RecipeSchema const& schema : RECIPE_SCHEMAS )
    {
        if ( schema.m_allowOtherLayers && recipe.m_kind == schema.m_kind ) suppliedFreeProfile = true;
        if ( id != schema.m_id ) continue;
        if ( recipe.m_kind == schema.m_kind ) return true;
        if ( !recipe.m_kind.empty() || !schema.m_allowOtherLayers )
        {
            error = "Expected particle recipe " + std::string( schema.m_kind );
            return false;
        }

        recipe.m_kind = schema.m_kind;
        for ( size_t index = 0; index < schema.m_count; ++index )
        {
            RecipeField const& field = schema.m_fields[index];
            ParticleAttributes attributes = { { "name", field.m_name }, { "type", field.m_type }, { "value", field.m_legacyDefault } };
            if ( !ReadRecipeParameter( attributes, recipe, error ) ) return false;
        }
        return true;
    }
    if ( suppliedFreeProfile ) error = "Unexpected particle profile " + recipe.m_kind + " for asset " + id;
    return !suppliedFreeProfile;
}

//-----------------------------------------------------------------------------------------------
static bool ReadParticleAsset( std::string const& source, std::string& id, std::string& name,
                               std::vector<ParticleEffectLayer>& layers, ParticleEffectRecipe& recipe, std::set<std::string>& textures, std::string& error )
{
    if ( source.empty() || source.size() > 1024 * 1024 )
    {
        error = "Cannot read particle XML (1 MiB limit)";
        return false;
    }
    ComPtr<IStream> stream;
    stream.Attach( SHCreateMemStream( reinterpret_cast< unsigned char const* >( source.data() ), static_cast< UINT >( source.size() ) ) );
    ComPtr<IXmlReader> reader;
    if ( !stream || FAILED( CreateXmlReader( IID_PPV_ARGS( reader.GetAddressOf() ), nullptr ) ) || FAILED( reader->SetInput( stream.Get() ) ) )
    {
        error = "Cannot open particle XML reader";
        return false;
    }
    std::set<std::string> layerNames;
    std::set<std::string> curves;
    std::string curve;
    bool inParameters = false;
    size_t curveKeyCount = 0;
    XmlNodeType type = XmlNodeType_None;
    HRESULT result;
    while ( ( result = reader->Read( &type ) ) == S_OK )
    {
        UINT depth = 0;
        if ( FAILED( reader->GetDepth( &depth ) ) ) break;
        if ( type == XmlNodeType_EndElement && depth == 1 ) inParameters = false;
        if ( type == XmlNodeType_EndElement && !inParameters && depth == 2 && !layers.empty() && curveKeyCount == 0 )
        {
            error = "Layer " + layers.back().m_name + ": empty " + curve;
            return false;
        }
        if ( type == XmlNodeType_Whitespace || type == XmlNodeType_Comment || type == XmlNodeType_EndElement || type == XmlNodeType_XmlDeclaration ) continue;
        if ( type != XmlNodeType_Element )
        {
            error = "Unexpected XML content";
            return false;
        }
        std::string tag;
        ParticleAttributes fields;
        if ( !ReadElement( reader.Get(), tag, fields ) ) break;
        if ( depth == 0 && tag == "ParticleEffectAsset" )
        {
            if ( !ReadEffectHeader( fields, id, name, error ) ) return false;
        }
        else if ( depth == 1 && tag == "Parameters" )
        {
            if ( !recipe.m_kind.empty() || fields.size() != 1 || !fields.count( "recipe" ) || fields.at( "recipe" ).empty() )
            {
                error = "Invalid or duplicate Parameters block";
                return false;
            }
            recipe.m_kind = fields.at( "recipe" );
            inParameters = !reader->IsEmptyElement();
        }
        else if ( inParameters && depth > 1 )
        {
            if ( depth != 2 || tag != "Param" )
            {
                error = "Expected Param inside Parameters";
                return false;
            }
            if ( !ReadRecipeParameter( fields, recipe, error ) ) return false;
        }
        else if ( depth == 1 && tag == "Layer" )
        {
            inParameters = false;
            if ( layers.size() >= PARTICLE_EFFECT_MAX_LAYERS )
            {
                error = "ParticleEffectAsset exceeds 64 layers";
                return false;
            }
            if ( !ReadEffectLayer( fields, layerNames, layers.emplace_back(), error ) ) return false;
            curves.clear();
        }
        else if ( depth == 2 && ( tag == "SizeOverLifetime" || tag == "AlphaOverLifetime" || tag == "ColorOverLifetime" ) )
        {
            if ( !fields.empty() || !curves.insert( tag ).second || reader->IsEmptyElement() )
            {
                error = "Layer " + layers.back().m_name + ": invalid or duplicate " + tag;
                return false;
            }
            curve = tag;
            curveKeyCount = 0;
        }
        else if ( depth == 3 && tag == "Key" )
        {
            if ( !ReadCurveKey( curve, fields, layers.back().m_config ) )
            {
                error = "Layer " + layers.back().m_name + ": invalid " + curve + " Key time/value or key count";
                return false;
            }
            ++curveKeyCount;
        }
        else
        {
            error = ( layers.empty() ? "" : "Layer " + layers.back().m_name + ": " ) + "unexpected element " + tag;
            return false;
        }
    }
    if ( result != S_FALSE )
    {
        UINT line = 0;
        reader->GetLineNumber( &line );
        error = "Malformed particle XML at line " + std::to_string( line );
        return false;
    }
    if ( !ResolveAssetRecipe( id, recipe, error ) ) return false;
    if ( !ValidateParticleEffectRecipe( recipe, layers, error ) ) return false;
    if ( layers.empty() && recipe.m_kind != "LightningAOE" )
    {
        error = "ParticleEffectAsset requires at least one Layer";
        return false;
    }
    for ( ParticleEffectLayer const& layer : layers )
    {
        ParticleEmitterConfig const& config = layer.m_config;
        if ( !layer.Validate( error ) )
        {
            return false;
        }
        if ( textures.insert( config.m_texturePath ).second && !ValidateParticleTexture( config.m_texturePath ) )
        {
            error = "Layer " + layer.m_name + ": cannot decode texturePath within texture limits: " + config.m_texturePath;
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
ParticleEmissionMode ParticleEffectLayer::GetEmissionMode() const
{
    if ( m_config.m_looping ) return ParticleEmissionMode::UntilRemoved;
    return m_burstCount > 0 ? ParticleEmissionMode::Burst : ParticleEmissionMode::Rate;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectLayer::Validate( std::string& error ) const
{
    if ( !ParticleEmitter::ValidateConfig( m_config, error ) )
    {
        error = "Layer " + m_name + ": " + error;
        return false;
    }
    if ( !std::isfinite( m_offset.x ) || !std::isfinite( m_offset.y ) || !std::isfinite( m_offset.z ) )
    {
        error = "Layer " + m_name + ": offset must be finite.";
        return false;
    }
    if ( m_burstCount < 0 )
    {
        error = "Layer " + m_name + ": burstCount must be nonnegative.";
        return false;
    }
    ParticleEmissionMode const mode = GetEmissionMode();
    if ( mode == ParticleEmissionMode::UntilRemoved )
    {
        if ( m_burstCount != 0 || m_config.m_spawnRate <= 0.f || m_config.m_emissionDuration != 0.f )
        {
            error = "Layer " + m_name + ": Until Removed requires zero burstCount, positive spawnRate and zero emissionDuration.";
            return false;
        }
    }
    else if ( mode == ParticleEmissionMode::Rate )
    {
        if ( m_config.m_spawnRate <= 0.f || m_config.m_emissionDuration <= 0.f )
        {
            error = "Layer " + m_name + ": Rate emission requires positive spawnRate and emissionDuration.";
            return false;
        }
    }
    else if ( m_config.m_spawnRate != 0.f || m_config.m_emissionDuration != 0.f )
    {
        error = "Layer " + m_name + ": Burst emission requires zero spawnRate and emissionDuration.";
        return false;
    }
    if ( m_burstCount > m_config.m_maxParticles || m_burstCount > m_config.m_maxSpawnPerUpdate )
    {
        error = "Layer " + m_name + ": burstCount exceeds maxParticles or maxSpawnPerUpdate";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectDefinition::ValidateGameplayLayer( std::string const& assetId, ParticleEffectLayer const& layer, std::string& error,
                                                     ParticleGameplayIssue* issue )
{
    error.clear();
    if ( issue ) *issue = ParticleGameplayIssue::None;

    std::string id = assetId;
    if ( !NormalizeParticleId( id ) )
    {
        error = "Invalid particle effect GUID.";
        return false;
    }
    bool const usesLegacyAoe = id == FIRE_AOE_PARTICLE_EFFECT_ID || id == FROST_AOE_PARTICLE_EFFECT_ID;
    bool const usesFinitePlayback = id == POISON_AOE_PARTICLE_EFFECT_ID || id == ENEMY_BIRTH_PARTICLE_EFFECT_ID ||
                                    id == HIT_IMPACT_PARTICLE_EFFECT_ID || id == HEAVY_HIT_IMPACT_PARTICLE_EFFECT_ID ||
                                    id == CRITICAL_HIT_IMPACT_PARTICLE_EFFECT_ID;
    if ( !usesLegacyAoe && !usesFinitePlayback ) return true;

    ParticleGameplayIssue reason;
    if ( layer.GetEmissionMode() == ParticleEmissionMode::UntilRemoved )
    {
        reason = ParticleGameplayIssue::Emission;
        error = "this one-shot effect has no removal event. Choose Burst or a finite Rate to apply or save.";
    }
    else if ( usesFinitePlayback )
    {
        return true;
    }
    else if ( layer.m_config.m_useLocalSpace && layer.m_config.m_useLocalTransform )
    {
        reason = ParticleGameplayIssue::Attachment;
        error = "this AOE supplies only a world position. Disable Attachment transform or choose World simulation space to apply or save.";
    }
    else if ( layer.m_config.m_motionMode == ParticleMotionMode::Helix )
    {
        reason = ParticleGameplayIssue::Motion;
        error = "this AOE cannot scale Helix motion to its gameplay radius. Choose Directional or Radial motion to apply or save.";
    }
    else if ( layer.m_config.m_renderMode == ParticleRenderMode::Ribbon )
    {
        reason = ParticleGameplayIssue::Render;
        error = "this AOE cannot scale Ribbon widths to its gameplay radius. Choose Billboard or Ground Plane rendering to apply or save.";
    }
    else
    {
        return true;
    }

    if ( issue ) *issue = reason;
    error = "Layer " + layer.m_name + ": " + error;
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGameplayLayers( std::string const& id, std::vector< ParticleEffectLayer > const& layers, std::string& error )
{
    for ( ParticleEffectLayer const& layer : layers )
    {
        if ( !ParticleEffectDefinition::ValidateGameplayLayer( id, layer, error ) ) return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectDefinition::InitializeDefinitions( std::string const& directory, std::string& error, std::string const& requiredId )
{
    std::map<std::string, ParticleEffectDefinition> candidate;
    std::set<std::string> textures;
    try
    {
        std::vector<std::filesystem::path> files;
        for ( auto const& entry : std::filesystem::directory_iterator( directory ) )
        {
            auto const& path = entry.path();
            if ( path.extension() == ".xml" && path.stem().extension() == ".particle" && entry.is_regular_file() )
            {
                files.push_back( path );
            }
        }
        std::sort( files.begin(), files.end() );
        for ( auto const& path : files )
        {
            std::string id;
            ParticleEffectDefinition definition;
            std::vector< unsigned char > bytes;
            if ( !ReadBoundedFile( path, 1024 * 1024, bytes ) )
            {
                error = path.string() + ": cannot read particle XML (1 MiB limit)";
                return false;
            }
            definition.m_path = path.u8string();
            definition.m_sourceXml.assign( bytes.begin(), bytes.end() );
            if ( !ReadParticleAsset( definition.m_sourceXml, id, definition.m_name, definition.m_layers, definition.m_recipe, textures, error ) ||
                 !ValidateGameplayLayers( id, definition.m_layers, error ) )
            {
                error = path.string() + ": " + error;
                return false;
            }
            definition.m_assetId = id;
            if ( !candidate.emplace( id, std::move( definition ) ).second )
            {
                error = path.string() + ": duplicate particle effect id " + id;
                return false;
            }
        }
    }
    catch ( std::filesystem::filesystem_error const& e )
    {
        error = directory + ": " + e.what();
        return false;
    }
    std::string expected = requiredId;
    if ( !expected.empty() && ( !NormalizeParticleId( expected ) || candidate.count( expected ) == 0 ) )
    {
        error = directory + ": missing required particle effect id " + requiredId;
        return false;
    }
    if ( candidate.empty() )
    {
        error = directory + ": no .particle.xml assets found";
        return false;
    }
    s_definitions.swap( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectDefinition const* ParticleEffectDefinition::FindById( std::string const& id )
{
    std::string normalized = id;
    if ( !NormalizeParticleId( normalized ) ) return nullptr;
    auto found = s_definitions.find( normalized );
    return found == s_definitions.end() ? nullptr : &found->second;
}

//-----------------------------------------------------------------------------------------------
void ParticleEffectDefinition::ClearDefinitions()
{
    s_definitions.clear();
}

//-----------------------------------------------------------------------------------------------
std::string const& ParticleEffectDefinition::GetAssetId() const
{
    return m_assetId;
}

//-----------------------------------------------------------------------------------------------
std::string const& ParticleEffectDefinition::GetName() const
{
    return m_name;
}

//-----------------------------------------------------------------------------------------------
std::vector<ParticleEffectLayer> const& ParticleEffectDefinition::GetLayers() const
{
    return m_layers;
}

//-----------------------------------------------------------------------------------------------
std::vector< ParticleEffectAssetInfo > ParticleEffectDefinition::GetAssets()
{
    std::vector< ParticleEffectAssetInfo > assets;
    assets.reserve( s_definitions.size() );
    for ( auto const& entry : s_definitions )
    {
        assets.push_back( { entry.first, entry.second.m_name, entry.second.m_path } );
    }
    return assets;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectDefinition::ParseXml( std::string const& source, std::string& id, ParticleEffectDefinition& definition, std::string& error )
{
    ParticleEffectDefinition candidate;
    std::string candidateId;
    std::set< std::string > textures;
    if ( !ReadParticleAsset( source, candidateId, candidate.m_name, candidate.m_layers, candidate.m_recipe, textures, error ) )
    {
        return false;
    }
    candidate.m_assetId = candidateId;
    candidate.m_sourceXml = source;
    definition = std::move( candidate );
    id = std::move( candidateId );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool ParticleEffectDefinition::ApplyXml( std::string const& expectedId, std::string const& source, std::string& error )
{
    std::string normalizedId = expectedId;
    if ( !NormalizeParticleId( normalizedId ) )
    {
        error = "Invalid particle effect GUID.";
        return false;
    }
    auto existing = s_definitions.find( normalizedId );
    if ( existing == s_definitions.end() )
    {
        error = "Particle effect is no longer loaded: " + expectedId;
        return false;
    }
    ParticleEffectDefinition candidate;
    std::string parsedId;
    if ( !ParseXml( source, parsedId, candidate, error ) )
    {
        return false;
    }
    if ( normalizedId != parsedId )
    {
        error = "Particle effect GUID differs from the selected asset.";
        return false;
    }
    if ( !ValidateGameplayLayers( parsedId, candidate.m_layers, error ) ) return false;
    candidate.m_path = existing->second.m_path;
    existing->second = std::move( candidate );
    return true;
}

//-----------------------------------------------------------------------------------------------
std::string const& ParticleEffectDefinition::GetSourceXml() const
{
    return m_sourceXml;
}
