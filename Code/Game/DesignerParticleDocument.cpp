#include "Game/DesignerParticleDocument.hpp"

#include "Game/DesignerXmlFile.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <Windows.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <utility>

#ifdef OPAQUE
#undef OPAQUE
#endif

using tinyxml2::XMLElement;

//-----------------------------------------------------------------------------------------------
static bool ReadParticleSource( std::string const& path, std::string& source, std::string& error )
{
    std::ifstream file( std::filesystem::u8path( path ), std::ios::binary | std::ios::ate );
    std::streamoff const size = file.tellg();
    if ( size < 0 )
    {
        error = "Cannot read " + path + ". Check the path and file permissions.";
        return false;
    }
    if ( size > 1024 * 1024 )
    {
        error = "Particle XML exceeds the 1 MiB limit: " + path;
        return false;
    }
    source.resize( static_cast< size_t >( size ) );
    file.seekg( 0 );
    if ( !file.read( source.data(), size ) || file.peek() != std::char_traits< char >::eof() || file.bad() )
    {
        error = "Particle XML changed or could not be read: " + path;
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool GetEditableXml( std::string const& source, std::string& utf8 )
{
    bool const littleEndianBom = source.compare( 0, 2, "\xFF\xFE", 2 ) == 0;
    bool const bigEndianBom    = source.compare( 0, 2, "\xFE\xFF", 2 ) == 0;
    bool const littleEndian    = littleEndianBom || ( source.size() >= 2 && source[ 1 ] == '\0' );
    bool const bigEndian       = bigEndianBom || ( !source.empty() && source[ 0 ] == '\0' );
    if ( !littleEndian && !bigEndian )
    {
        utf8 = source;
        return true;
    }
    if ( source.size() % 2 != 0 )
    {
        return false;
    }

    size_t const start = littleEndianBom || bigEndianBom ? 2 : 0;
    std::wstring wide( ( source.size() - start ) / sizeof( wchar_t ), L'\0' );
    std::memcpy( wide.data(), source.data() + start, wide.size() * sizeof( wchar_t ) );
    if ( bigEndian )
    {
        for ( wchar_t& codeUnit : wide )
        {
            codeUnit = _byteswap_ushort( codeUnit );
        }
    }

    int const length = static_cast< int >( wide.size() );
    int const bytes  = WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, nullptr, 0, nullptr, nullptr );
    if ( bytes <= 0 )
    {
        return false;
    }
    utf8.resize( static_cast< size_t >( bytes ) );
    if ( WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, utf8.data(), bytes, nullptr, nullptr ) != bytes )
    {
        return false;
    }
    if ( utf8.compare( 0, 5, "<?xml" ) == 0 )
    {
        size_t const encoding       = utf8.find( "encoding", 5 );
        size_t const declarationEnd = utf8.find( "?>" );
        if ( encoding < declarationEnd )
        {
            size_t const openQuote = utf8.find_first_of( "\"'", encoding + 8 );
            if ( openQuote >= declarationEnd )
            {
                return false;
            }
            size_t const closeQuote = utf8.find( utf8[ openQuote ], openQuote + 1 );
            if ( closeQuote >= declarationEnd )
            {
                return false;
            }
            utf8.replace( openQuote + 1, closeQuote - openQuote - 1, "utf-8" );
        }
    }
    return true;
}

template< typename T >
struct ParticleDraftAttribute
{
    char const*                       m_xmlName;
    T DesignerParticleLayerDraft::*   m_draft;
    T ParticleEmitterConfig::*        m_config;
};

static constexpr ParticleDraftAttribute< FloatRange > s_draftRanges[] =
{
    { "startSizeRange",          &DesignerParticleLayerDraft::m_sizeRange,                &ParticleEmitterConfig::m_startSizeRange },
    { "lifetimeRange",           &DesignerParticleLayerDraft::m_lifetimeRange,            &ParticleEmitterConfig::m_lifetimeRange },
    { "spawnRadiusRange",        &DesignerParticleLayerDraft::m_spawnRadiusRange,         &ParticleEmitterConfig::m_spawnRadiusRange },
    { "radialSpeedRange",        &DesignerParticleLayerDraft::m_radialSpeedRange,         &ParticleEmitterConfig::m_radialSpeedRange },
    { "tangentialSpeedRange",    &DesignerParticleLayerDraft::m_tangentialSpeedRange,     &ParticleEmitterConfig::m_tangentialSpeedRange },
    { "verticalSpeedRange",      &DesignerParticleLayerDraft::m_verticalSpeedRange,       &ParticleEmitterConfig::m_verticalSpeedRange },
    { "spawnOffsetXRange",       &DesignerParticleLayerDraft::m_spawnOffsetXRange,        &ParticleEmitterConfig::m_spawnOffsetXRange },
    { "spawnOffsetYRange",       &DesignerParticleLayerDraft::m_spawnOffsetYRange,        &ParticleEmitterConfig::m_spawnOffsetYRange },
    { "spawnOffsetZRange",       &DesignerParticleLayerDraft::m_spawnOffsetZRange,        &ParticleEmitterConfig::m_spawnOffsetZRange },
    { "yawRange",                &DesignerParticleLayerDraft::m_yawRange,                 &ParticleEmitterConfig::m_yawRange },
    { "pitchRange",              &DesignerParticleLayerDraft::m_pitchRange,               &ParticleEmitterConfig::m_pitchRange },
    { "rollRange",               &DesignerParticleLayerDraft::m_rollRange,                &ParticleEmitterConfig::m_rollRange },
    { "speedRange",              &DesignerParticleLayerDraft::m_speedRange,               &ParticleEmitterConfig::m_speedRange },
    { "helixRadiusRange",        &DesignerParticleLayerDraft::m_helixRadiusRange,         &ParticleEmitterConfig::m_helixRadiusRange },
    { "helixAxisRange",          &DesignerParticleLayerDraft::m_helixAxisRange,           &ParticleEmitterConfig::m_helixAxisRange },
    { "helixAngularSpeedRange",  &DesignerParticleLayerDraft::m_helixAngularSpeedRange,   &ParticleEmitterConfig::m_helixAngularSpeedRange },
    { "helixAxisSpeedRange",     &DesignerParticleLayerDraft::m_helixAxisSpeedRange,      &ParticleEmitterConfig::m_helixAxisSpeedRange },
};

static constexpr ParticleDraftAttribute< float > s_draftFloats[] =
{
    { "spawnRate",               &DesignerParticleLayerDraft::m_spawnRate,                &ParticleEmitterConfig::m_spawnRate },
    { "emissionDuration",        &DesignerParticleLayerDraft::m_emissionDuration,         &ParticleEmitterConfig::m_emissionDuration },
    { "emissiveIntensity",       &DesignerParticleLayerDraft::m_emissiveIntensity,        &ParticleEmitterConfig::m_emissiveIntensity },
    { "ribbonWidthStart",        &DesignerParticleLayerDraft::m_ribbonWidthStart,         &ParticleEmitterConfig::m_ribbonWidthStart },
    { "ribbonWidthEnd",          &DesignerParticleLayerDraft::m_ribbonWidthEnd,           &ParticleEmitterConfig::m_ribbonWidthEnd },
    { "ribbonPointLifetime",     &DesignerParticleLayerDraft::m_ribbonPointLifetime,      &ParticleEmitterConfig::m_ribbonPointLifetime },
    { "ribbonSampleInterval",    &DesignerParticleLayerDraft::m_ribbonSampleInterval,     &ParticleEmitterConfig::m_ribbonSampleInterval },
};

//-----------------------------------------------------------------------------------------------
template< typename T, size_t N >
static bool SameDraftAttributes( DesignerParticleLayerDraft const& left, DesignerParticleLayerDraft const& right,
    ParticleDraftAttribute< T > const ( &attributes )[ N ] )
{
    for ( auto const& field : attributes )
    {
        if ( left.*field.m_draft != right.*field.m_draft )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static DesignerParticleLayerDraft MakeLayerDraft( ParticleEffectLayer const& layer )
{
    DesignerParticleLayerDraft draft;
    draft.m_name                 = layer.m_name;
    draft.m_burstCount           = layer.m_burstCount;
    for ( auto const& field : s_draftRanges )
    {
        draft.*field.m_draft = layer.m_config.*field.m_config;
    }
    for ( auto const& field : s_draftFloats )
    {
        draft.*field.m_draft = layer.m_config.*field.m_config;
    }
    draft.m_motionMode           = layer.m_config.m_motionMode;
    draft.m_renderMode           = layer.m_config.m_renderMode;
    draft.m_looping              = layer.m_config.m_looping;
    draft.m_useLocalSpace        = layer.m_config.m_useLocalSpace;
    draft.m_useLocalTransform    = layer.m_config.m_useLocalTransform;
    draft.m_ribbonMaxPoints      = layer.m_config.m_ribbonMaxPoints;
    draft.m_sizeKeys             = layer.m_config.m_sizeOverLifetime;
    draft.m_alphaKeys            = layer.m_config.m_alphaOverLifetime;
    draft.m_colorKeys            = layer.m_config.m_colorOverLifetime;
    draft.m_startColor           = layer.m_config.m_startColor;
    draft.m_endColor             = layer.m_config.m_endColor;
    draft.m_texturePath          = layer.m_config.m_texturePath;
    draft.m_blendMode            = layer.m_config.m_blendMode;
    return draft;
}

//-----------------------------------------------------------------------------------------------
static bool SameColorKey( ParticleColorKeyframe const& left, ParticleColorKeyframe const& right )
{
    return left.m_time == right.m_time && left.m_color == right.m_color;
}

//-----------------------------------------------------------------------------------------------
static bool SameFloatKey( ParticleFloatKeyframe const& left, ParticleFloatKeyframe const& right )
{
    return left.m_time == right.m_time && left.m_value == right.m_value;
}

//-----------------------------------------------------------------------------------------------
static bool SameLayerDraft( DesignerParticleLayerDraft const& left, DesignerParticleLayerDraft const& right )
{
    return left.m_name == right.m_name && left.m_burstCount == right.m_burstCount &&
           left.m_motionMode == right.m_motionMode &&
           left.m_renderMode == right.m_renderMode &&
           left.m_looping == right.m_looping &&
           left.m_useLocalSpace == right.m_useLocalSpace &&
           left.m_useLocalTransform == right.m_useLocalTransform &&
           left.m_ribbonMaxPoints == right.m_ribbonMaxPoints &&
           SameDraftAttributes( left, right, s_draftRanges ) && SameDraftAttributes( left, right, s_draftFloats ) &&
           left.m_startColor == right.m_startColor && left.m_endColor == right.m_endColor &&
           left.m_texturePath == right.m_texturePath && left.m_blendMode == right.m_blendMode &&
           std::equal( left.m_sizeKeys.begin(), left.m_sizeKeys.end(), right.m_sizeKeys.begin(), right.m_sizeKeys.end(), SameFloatKey ) &&
           std::equal( left.m_alphaKeys.begin(), left.m_alphaKeys.end(), right.m_alphaKeys.begin(), right.m_alphaKeys.end(), SameFloatKey ) &&
           std::equal( left.m_colorKeys.begin(), left.m_colorKeys.end(), right.m_colorKeys.begin(), right.m_colorKeys.end(), SameColorKey );
}

//-----------------------------------------------------------------------------------------------
static bool ValidateLayerStructure( DesignerParticleLayerDraft const& draft, ParticleEffectLayer const& original, std::string& error )
{
    ParticleEmitterConfig const& saved = original.m_config;
    if ( draft.m_sizeKeys.size() != saved.m_sizeOverLifetime.size() ||
         draft.m_alphaKeys.size() != saved.m_alphaOverLifetime.size() )
    {
        error = "Layer " + original.m_name + ": size and alpha key counts are read-only.";
        return false;
    }
    if ( draft.m_name != original.m_name || draft.m_colorKeys.size() != saved.m_colorOverLifetime.size() )
    {
        error = "Layer " + original.m_name + ": layer identities, order and color key counts are read-only.";
        return false;
    }
    for ( size_t index = 0; index < draft.m_colorKeys.size(); ++index )
    {
        if ( draft.m_colorKeys[index].m_time != saved.m_colorOverLifetime[index].m_time )
        {
            error = "Layer " + original.m_name + ": color key times are read-only.";
            return false;
        }
    }
    if ( !draft.m_colorKeys.empty() && ( !( draft.m_startColor == saved.m_startColor ) || !( draft.m_endColor == saved.m_endColor ) ) )
    {
        error = "Layer " + original.m_name + ": edit the authored color keys for this layer.";
        return false;
    }
    for ( char character : draft.m_texturePath )
    {
        if ( static_cast< unsigned char >( character ) < 0x20 )
        {
            error = "Layer " + original.m_name + ": texturePath must not contain control characters.";
            return false;
        }
    }

    return true;
}

//-----------------------------------------------------------------------------------------------
static ParticleEffectLayer BuildDraftLayer( DesignerParticleLayerDraft const& draft, ParticleEffectLayer const& original )
{
    ParticleEffectLayer candidate = original;
    candidate.m_burstCount                  = draft.m_burstCount;
    for ( auto const& field : s_draftRanges )
    {
        candidate.m_config.*field.m_config = draft.*field.m_draft;
    }
    for ( auto const& field : s_draftFloats )
    {
        candidate.m_config.*field.m_config = draft.*field.m_draft;
    }
    candidate.m_config.m_motionMode         = draft.m_motionMode;
    candidate.m_config.m_renderMode         = draft.m_renderMode;
    candidate.m_config.m_looping            = draft.m_looping;
    candidate.m_config.m_useLocalSpace      = draft.m_useLocalSpace;
    candidate.m_config.m_useLocalTransform  = draft.m_useLocalTransform;
    candidate.m_config.m_ribbonMaxPoints    = draft.m_ribbonMaxPoints;
    candidate.m_config.m_sizeOverLifetime   = draft.m_sizeKeys;
    candidate.m_config.m_alphaOverLifetime  = draft.m_alphaKeys;
    candidate.m_config.m_colorOverLifetime  = draft.m_colorKeys;
    candidate.m_config.m_startColor         = draft.m_startColor;
    candidate.m_config.m_endColor           = draft.m_endColor;
    candidate.m_config.m_texturePath        = draft.m_texturePath;
    candidate.m_config.m_blendMode          = draft.m_blendMode;
    return candidate;
}

//-----------------------------------------------------------------------------------------------
static std::string FormatParticleFloat( float value )
{
    char buffer[64];
    auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value );
    return std::string( buffer, result.ptr );
}

//-----------------------------------------------------------------------------------------------
static std::string FormatParticleRange( FloatRange const& range )
{
    return FormatParticleFloat( range.m_min ) + "," + FormatParticleFloat( range.m_max );
}

//-----------------------------------------------------------------------------------------------
static std::string FormatParticleColor( Rgba8 const& color )
{
    return std::to_string( color.r ) + "," + std::to_string( color.g ) + "," +
           std::to_string( color.b ) + "," + std::to_string( color.a );
}

//-----------------------------------------------------------------------------------------------
static char const* FormatParticleMotion( ParticleMotionMode mode )
{
    switch ( mode )
    {
        case ParticleMotionMode::Directional:  return "Directional";
        case ParticleMotionMode::Radial:       return "Radial";
        case ParticleMotionMode::Helix:        return "Helix";
    }
    return "";
}

//-----------------------------------------------------------------------------------------------
static char const* FormatParticleRender( ParticleRenderMode mode )
{
    switch ( mode )
    {
        case ParticleRenderMode::Billboard:    return "Billboard";
        case ParticleRenderMode::GroundPlane:  return "GroundPlane";
        case ParticleRenderMode::Ribbon:       return "Ribbon";
    }
    return "";
}

//-----------------------------------------------------------------------------------------------
static char const* FormatParticleBlend( BlendMode mode )
{
    switch ( mode )
    {
        case BlendMode::ALPHA:    return "ALPHA";
        case BlendMode::ADDITIVE: return "ADDITIVE";
        case BlendMode::OPAQUE:   return "OPAQUE";
    }
    return "";
}

//-----------------------------------------------------------------------------------------------
static std::string EscapeParticleAttribute( std::string const& path, char delimiter = '"' )
{
    std::string escaped;
    for ( char character : path )
    {
        switch ( character )
        {
            case '&':  escaped += "&amp;";  break;
            case '<':  escaped += "&lt;";   break;
            case '>':  escaped += "&gt;";   break;
            case '\"': escaped += "&quot;"; break;
            case '\'': escaped += delimiter == '\'' ? "&apos;" : "'"; break;
            default:   escaped += character; break;
        }
    }
    return escaped;
}

//-----------------------------------------------------------------------------------------------
static bool PatchFloatCurve( XMLElement& layer, char const* name,
    std::vector< ParticleFloatKeyframe > const& saved, std::vector< ParticleFloatKeyframe > const& draft )
{
    if ( saved.size() != draft.size() )
    {
        return false;
    }
    if ( draft.empty() )
    {
        return true;
    }
    XMLElement* curve = layer.FirstChildElement( name );
    XMLElement* key = curve ? curve->FirstChildElement( "Key" ) : nullptr;
    for ( size_t index = 0; index < draft.size(); ++index )
    {
        if ( !key )
        {
            return false;
        }
        if ( saved[ index ].m_time != draft[ index ].m_time )
        {
            key->SetAttribute( "time", FormatParticleFloat( draft[ index ].m_time ).c_str() );
        }
        if ( saved[ index ].m_value != draft[ index ].m_value )
        {
            key->SetAttribute( "value", FormatParticleFloat( draft[ index ].m_value ).c_str() );
        }
        key = key->NextSiblingElement( "Key" );
    }
    return key == nullptr;
}

//-----------------------------------------------------------------------------------------------
static bool PatchLayer( XMLElement& element, DesignerParticleLayerDraft const& saved, DesignerParticleLayerDraft const& draft )
{
    if ( saved.m_burstCount != draft.m_burstCount )
    {
        element.SetAttribute( "burstCount", draft.m_burstCount );
    }
    for ( auto const& field : s_draftRanges )
    {
        if ( saved.*field.m_draft != draft.*field.m_draft )
        {
            element.SetAttribute( field.m_xmlName, FormatParticleRange( draft.*field.m_draft ).c_str() );
        }
    }
    for ( auto const& field : s_draftFloats )
    {
        if ( saved.*field.m_draft != draft.*field.m_draft )
        {
            element.SetAttribute( field.m_xmlName, FormatParticleFloat( draft.*field.m_draft ).c_str() );
        }
    }
    if ( saved.m_motionMode != draft.m_motionMode )
    {
        element.SetAttribute( "motionMode", FormatParticleMotion( draft.m_motionMode ) );
    }
    if ( saved.m_renderMode != draft.m_renderMode )
    {
        element.SetAttribute( "renderMode", FormatParticleRender( draft.m_renderMode ) );
    }
    if ( saved.m_looping != draft.m_looping )
    {
        element.SetAttribute( "looping", draft.m_looping ? "true" : "false" );
    }
    if ( saved.m_useLocalSpace != draft.m_useLocalSpace )
    {
        element.SetAttribute( "useLocalSpace", draft.m_useLocalSpace ? "true" : "false" );
    }
    if ( saved.m_useLocalTransform != draft.m_useLocalTransform )
    {
        element.SetAttribute( "useLocalTransform", draft.m_useLocalTransform ? "true" : "false" );
    }
    if ( saved.m_ribbonMaxPoints != draft.m_ribbonMaxPoints )
    {
        element.SetAttribute( "ribbonMaxPoints", draft.m_ribbonMaxPoints );
    }
    if ( !( saved.m_startColor == draft.m_startColor ) )
    {
        element.SetAttribute( "startColor", FormatParticleColor( draft.m_startColor ).c_str() );
    }
    if ( !( saved.m_endColor == draft.m_endColor ) )
    {
        element.SetAttribute( "endColor", FormatParticleColor( draft.m_endColor ).c_str() );
    }
    if ( saved.m_texturePath != draft.m_texturePath )
    {
        element.SetAttribute( "texturePath", EscapeParticleAttribute( draft.m_texturePath ).c_str() );
    }
    if ( saved.m_blendMode != draft.m_blendMode )
    {
        element.SetAttribute( "blendMode", FormatParticleBlend( draft.m_blendMode ) );
    }
    if ( !PatchFloatCurve( element, "SizeOverLifetime", saved.m_sizeKeys, draft.m_sizeKeys ) ||
         !PatchFloatCurve( element, "AlphaOverLifetime", saved.m_alphaKeys, draft.m_alphaKeys ) )
    {
        return false;
    }
    if ( draft.m_colorKeys.empty() )
    {
        return true;
    }

    XMLElement* curve = element.FirstChildElement( "ColorOverLifetime" );
    XMLElement* key = curve ? curve->FirstChildElement( "Key" ) : nullptr;
    for ( size_t index = 0; index < draft.m_colorKeys.size(); ++index )
    {
        if ( !key )
        {
            return false;
        }
        if ( !( saved.m_colorKeys[index].m_color == draft.m_colorKeys[index].m_color ) )
        {
            key->SetAttribute( "value", FormatParticleColor( draft.m_colorKeys[index].m_color ).c_str() );
        }
        key = key->NextSiblingElement( "Key" );
    }
    return key == nullptr;
}

//-----------------------------------------------------------------------------------------------
static void EscapeAttributeQuotes( XMLElement& element )
{
    for ( auto attribute = element.FirstAttribute(); attribute; attribute = attribute->Next() )
    {
        std::string value = attribute->Value();
        size_t quote = value.find( '"' );
        if ( quote == std::string::npos )
        {
            continue;
        }
        while ( quote != std::string::npos )
        {
            value.replace( quote, 1, "&quot;" );
            quote = value.find( '"', quote + 6 );
        }
        element.SetAttribute( attribute->Name(), value.c_str() );
    }
    for ( XMLElement* child = element.FirstChildElement(); child; child = child->NextSiblingElement() )
    {
        EscapeAttributeQuotes( *child );
    }
}

//-----------------------------------------------------------------------------------------------
static std::string PrintParticleXml( tinyxml2::XMLDocument& document, bool compact )
{
    EscapeAttributeQuotes( *document.RootElement() );
    tinyxml2::XMLPrinter printer( nullptr, compact );
    document.Print( &printer );
    return std::string( printer.CStr(), printer.CStrSize() - 1 );
}

//-----------------------------------------------------------------------------------------------
static bool BuildComparableXml( std::string const& source, std::string& comparable )
{
    std::string utf8;
    tinyxml2::XMLDocument document( false );
    if ( !GetEditableXml( source, utf8 ) ||
         document.Parse( utf8.data(), utf8.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() )
    {
        return false;
    }
    document.SetBOM( false );
    if ( document.FirstChild()->ToDeclaration() )
    {
        document.DeleteChild( document.FirstChild() );
    }
    comparable = PrintParticleXml( document, true );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool SameParticleXml( std::string const& left, std::string const& right )
{
    if ( left == right )
    {
        return true;
    }
    std::string leftXml;
    std::string rightXml;
    return BuildComparableXml( left, leftXml ) && BuildComparableXml( right, rightXml ) && leftXml == rightXml;
}

//-----------------------------------------------------------------------------------------------
static bool SameParticleRecipe( ParticleEffectRecipe const& left, ParticleEffectRecipe const& right )
{
    if ( left.m_kind != right.m_kind || left.m_parameters.size() != right.m_parameters.size() )
    {
        return false;
    }
    for ( size_t index = 0; index < left.m_parameters.size(); ++index )
    {
        auto const& first  = left.m_parameters[ index ];
        auto const& second = right.m_parameters[ index ];
        if ( first.m_name != second.m_name || !EqualParticleRecipeValues( first.m_value, second.m_value ) )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateRecipeStructure( ParticleEffectRecipe const& saved, ParticleEffectRecipe const& draft, std::string& error )
{
    if ( saved.m_kind != draft.m_kind || saved.m_parameters.size() != draft.m_parameters.size() )
    {
        error = "The authored recipe kind and parameter count are read-only.";
        return false;
    }
    for ( size_t index = 0; index < saved.m_parameters.size(); ++index )
    {
        auto const& original = saved.m_parameters[ index ];
        auto const& edited   = draft.m_parameters[ index ];
        if ( original.m_name != edited.m_name || original.m_value.index() != edited.m_value.index() )
        {
            error = "Recipe parameter identities, order and types are read-only.";
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool PatchParticleRecipe( XMLElement& root, ParticleEffectRecipe const& saved, ParticleEffectRecipe const& draft )
{
    if ( saved.m_kind.empty() )
    {
        return draft.m_kind.empty() && draft.m_parameters.empty();
    }
    XMLElement* parameters = root.FirstChildElement( "Parameters" );
    if ( !parameters )
    {
        if ( SameParticleRecipe( saved, draft ) )
        {
            return true;
        }
        tinyxml2::XMLDocument& document = *root.GetDocument();
        parameters = document.NewElement( "Parameters" );
        parameters->SetAttribute( "recipe", draft.m_kind.c_str() );
        for ( ParticleRecipeParameter const& field : draft.m_parameters )
        {
            XMLElement* parameter = document.NewElement( "Param" );
            parameter->SetAttribute( "name", field.m_name.c_str() );
            parameter->SetAttribute( "type", GetParticleRecipeTypeName( field.m_value ) );
            std::string const value = EscapeParticleAttribute( FormatParticleRecipeValue( field.m_value ) );
            parameter->SetAttribute( "value", value.c_str() );
            parameters->InsertEndChild( parameter );
        }
        root.InsertFirstChild( parameters );
        return true;
    }
    XMLElement* parameter = parameters->FirstChildElement( "Param" );
    for ( size_t index = 0; index < draft.m_parameters.size(); ++index )
    {
        if ( !parameter || !parameter->Attribute( "name" ) ||
             draft.m_parameters[ index ].m_name != parameter->Attribute( "name" ) )
        {
            return false;
        }
        if ( !EqualParticleRecipeValues( saved.m_parameters[ index ].m_value, draft.m_parameters[ index ].m_value ) )
        {
            std::string const value = EscapeParticleAttribute( FormatParticleRecipeValue( draft.m_parameters[ index ].m_value ) );
            parameter->SetAttribute( "value", value.c_str() );
        }
        parameter = parameter->NextSiblingElement( "Param" );
    }
    return parameter == nullptr;
}

//-----------------------------------------------------------------------------------------------
static bool FindParticleValueAttribute( std::string const& xml, size_t cursor, size_t& begin, size_t& end )
{
    char const* whitespace = " \t\r\n";
    while ( ( cursor = xml.find_first_not_of( whitespace, cursor ) ) != std::string::npos )
    {
        if ( xml[cursor] == '/' || xml[cursor] == '>' ) return false;
        size_t const nameEnd = xml.find_first_of( "= \t\r\n", cursor );
        if ( nameEnd == std::string::npos ) return false;
        std::string_view const name( xml.data() + cursor, nameEnd - cursor );
        size_t const equals = xml.find_first_not_of( whitespace, nameEnd );
        if ( equals == std::string::npos || xml[equals] != '=' ) return false;
        size_t const quote = xml.find_first_not_of( whitespace, equals + 1 );
        if ( quote == std::string::npos || ( xml[quote] != '"' && xml[quote] != '\'' ) ) return false;
        size_t const close = xml.find( xml[quote], quote + 1 );
        if ( close == std::string::npos ) return false;
        if ( name == "value" )
        {
            begin = quote + 1;
            end   = close;
            return true;
        }
        cursor = close + 1;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static size_t NextParticleMarkup( std::string const& original, size_t cursor )
{
    while ( ( cursor = original.find( '<', cursor ) ) != std::string::npos )
    {
        if ( original.compare( cursor, 4, "<!--" ) == 0 || original.compare( cursor, 2, "<?" ) == 0 )
        {
            std::string_view const terminator = original[cursor + 1] == '!' ? "-->" : "?>";
            cursor = original.find( terminator, cursor + 2 );
            if ( cursor == std::string::npos ) return std::string::npos;
            cursor += terminator.size();
            continue;
        }
        return cursor;
    }
    return std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool InsertParticleParameters( std::string const& original, ParticleEffectRecipe const& draft, std::string& source )
{
    size_t cursor = NextParticleMarkup( original, 0 );
    if ( cursor == std::string::npos || original.compare( cursor, 20, "<ParticleEffectAsset" ) != 0 ) return false;
    cursor += 20;
    while ( ( cursor = original.find_first_of( "\"'>", cursor ) ) != std::string::npos && original[cursor] != '>' )
    {
        cursor = original.find( original[cursor], cursor + 1 );
        if ( cursor == std::string::npos ) return false;
        ++cursor;
    }
    if ( cursor == std::string::npos ) return false;

    std::string const newline = original.find( "\r\n" ) != std::string::npos ? "\r\n" : "\n";
    std::string block = newline + "    <Parameters recipe=\"" + EscapeParticleAttribute( draft.m_kind ) + "\">";
    for ( ParticleRecipeParameter const& field : draft.m_parameters )
    {
        block += newline + "        <Param name=\"" + EscapeParticleAttribute( field.m_name ) + "\" type=\"" +
                 GetParticleRecipeTypeName( field.m_value ) + "\" value=\"" +
                 EscapeParticleAttribute( FormatParticleRecipeValue( field.m_value ) ) + "\" />";
    }
    block += newline + "    </Parameters>";
    source = original;
    source.insert( cursor + 1, block );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool PatchParticleParameterValues( std::string const& original, ParticleEffectRecipe const& saved,
                                          ParticleEffectRecipe const& draft, std::string& source )
{
    std::string patched;
    size_t      copied = 0;
    size_t      cursor = 0;
    size_t      index  = 0;
    while ( ( cursor = NextParticleMarkup( original, cursor ) ) != std::string::npos )
    {
        ++cursor;
        if ( original.compare( cursor, 5, "Param" ) != 0 ) continue;
        cursor += 5;
        if ( cursor >= original.size() || std::strchr( " \t\r\n", original[cursor] ) == nullptr ) continue;

        size_t begin = 0;
        size_t end   = 0;
        if ( index == draft.m_parameters.size() || !FindParticleValueAttribute( original, cursor, begin, end ) ) return false;
        ParticleRecipeValue const& value = draft.m_parameters[index].m_value;
        if ( !EqualParticleRecipeValues( saved.m_parameters[index].m_value, value ) )
        {
            patched.append( original, copied, begin - copied );
            patched += EscapeParticleAttribute( FormatParticleRecipeValue( value ), original[end] );
            copied = end;
        }
        ++index;
        cursor = end + 1;
    }
    if ( index != draft.m_parameters.size() ) return false;
    patched.append( original, copied, std::string::npos );
    source = std::move( patched );
    return true;
}

//-----------------------------------------------------------------------------------------------
ParticleEmissionMode DesignerParticleLayerDraft::GetEmissionMode() const
{
    if ( m_looping )
    {
        return ParticleEmissionMode::UntilRemoved;
    }
    return m_burstCount > 0 ? ParticleEmissionMode::Burst : ParticleEmissionMode::Rate;
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::Load( std::string const& path, std::string& error )
{
    std::string source;
    DesignerParticleDocument candidate;
    if ( !ReadParticleSource( path, source, error ) ||
         !ParticleEffectDefinition::ParseXml( source, candidate.m_assetId, candidate.m_savedDefinition, error ) )
    {
        return false;
    }
    candidate.m_path                      = path;
    for ( ParticleEffectLayer const& layer : candidate.m_savedDefinition.GetLayers() )
    {
        candidate.m_savedLayers.push_back( MakeLayerDraft( layer ) );
    }
    candidate.m_draftLayers               = candidate.m_savedLayers;
    candidate.m_draftRecipe               = candidate.m_savedDefinition.GetRecipe();
    *this = std::move( candidate );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::IsLoaded() const
{
    return !m_assetId.empty();
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::HasChanges() const
{
    return !SameParticleRecipe( m_draftRecipe, GetSavedRecipe() ) ||
           !std::equal( m_draftLayers.begin(), m_draftLayers.end(), m_savedLayers.begin(), m_savedLayers.end(), SameLayerDraft );
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::IsApplied() const
{
    ParticleEffectDefinition const* runtime = ParticleEffectDefinition::FindById( m_assetId );
    if ( !runtime )
    {
        return false;
    }
    if ( !HasChanges() )
    {
        return SameParticleXml( runtime->GetSourceXml(), m_savedDefinition.GetSourceXml() );
    }
    std::string source;
    std::string error;
    return BuildXml( source, error ) && SameParticleXml( runtime->GetSourceXml(), source );
}

//-----------------------------------------------------------------------------------------------
void DesignerParticleDocument::Discard()
{
    m_draftLayers = m_savedLayers;
    m_draftRecipe = GetSavedRecipe();
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::Validate( std::string& error, size_t* issueLayer, DesignerParticlePublicationIssue* publication ) const
{
    if ( issueLayer ) *issueLayer = m_draftLayers.size();
    if ( publication ) *publication = {};
    if ( !IsLoaded() )
    {
        error = "Select a particle asset.";
        return false;
    }
    auto const& layers = m_savedDefinition.GetLayers();
    if ( layers.size() != m_draftLayers.size() )
    {
        error = "The authored layer count is read-only.";
        return false;
    }
    if ( !ValidateRecipeStructure( GetSavedRecipe(), m_draftRecipe, error ) ) return false;
    std::vector< ParticleEffectLayer > candidateLayers;
    candidateLayers.reserve( layers.size() );
    for ( size_t index = 0; index < layers.size(); ++index )
    {
        auto const&               draft     = m_draftLayers[ index ];
        ParticleEffectLayer const candidate = BuildDraftLayer( draft, layers[ index ] );
        if ( !ValidateLayerStructure( draft, layers[ index ], error ) || !candidate.Validate( error ) )
        {
            if ( issueLayer ) *issueLayer = index;
            if ( publication ) *publication = {};
            return false;
        }
        candidateLayers.push_back( candidate );
        if ( publication && publication->m_error.empty() &&
             !ParticleEffectDefinition::ValidateGameplayLayer( m_assetId, candidate, publication->m_error, &publication->m_kind ) )
        {
            if ( issueLayer ) *issueLayer = index;
        }
    }
    return ValidateParticleEffectRecipe( m_draftRecipe, candidateLayers, error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::BuildXml( std::string& source, std::string& error ) const
{
    if ( !Validate( error ) )
    {
        return false;
    }
    std::string original;
    if ( !GetEditableXml( m_savedDefinition.GetSourceXml(), original ) )
    {
        error = "Cannot convert the saved particle XML to UTF-8.";
        return false;
    }
    if ( !HasChanges() )
    {
        source = std::move( original );
        return true;
    }
    tinyxml2::XMLDocument document( false );
    if ( document.Parse( original.data(), original.size() ) != tinyxml2::XML_SUCCESS || !document.RootElement() )
    {
        error = "Cannot read the saved XML for editing.";
        return false;
    }
    if ( std::equal( m_draftLayers.begin(), m_draftLayers.end(), m_savedLayers.begin(), m_savedLayers.end(), SameLayerDraft ) )
    {
        if ( !document.RootElement()->FirstChildElement( "Parameters" ) )
        {
            if ( InsertParticleParameters( original, m_draftRecipe, source ) ) return true;
            error = "Cannot locate the particle asset opening tag.";
            return false;
        }
        if ( PatchParticleParameterValues( original, GetSavedRecipe(), m_draftRecipe, source ) ) return true;
        error = "Cannot locate the saved recipe parameter values.";
        return false;
    }
    XMLElement* layer = document.RootElement()->FirstChildElement( "Layer" );
    for ( size_t index = 0; index < m_draftLayers.size(); ++index )
    {
        if ( !layer || !PatchLayer( *layer, m_savedLayers[index], m_draftLayers[index] ) )
        {
            error = "Cannot locate the saved layer or its color keys.";
            return false;
        }
        layer = layer->NextSiblingElement( "Layer" );
    }
    if ( !PatchParticleRecipe( *document.RootElement(), GetSavedRecipe(), m_draftRecipe ) )
    {
        error = "Cannot locate the saved recipe parameters.";
        return false;
    }
    source = PrintParticleXml( document, false );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::BuildPreview( ParticleEffectDefinition& definition, std::string& error ) const
{
    std::string source;
    std::string parsedId;
    if ( !BuildXml( source, error ) )
    {
        return false;
    }
    return ParticleEffectDefinition::ParseXml( source, parsedId, definition, error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::Apply( std::string& error )
{
    std::string source;
    return BuildXml( source, error ) && ParticleEffectDefinition::ApplyXml( m_assetId, source, error );
}

//-----------------------------------------------------------------------------------------------
bool DesignerParticleDocument::Save( std::string& error )
{
    if ( !HasChanges() )
    {
        error = "No unsaved particle changes.";
        return false;
    }
    ParticleEffectDefinition candidate;
    if ( !BuildPreview( candidate, error ) )
    {
        return false;
    }
    for ( auto const& layer : candidate.GetLayers() )
    {
        if ( !ParticleEffectDefinition::ValidateGameplayLayer( m_assetId, layer, error ) )
        {
            return false;
        }
    }
    std::string backupPath;
    auto savedLayers = m_draftLayers;
    std::string current;
    if ( !ReadParticleSource( m_path, current, error ) )
    {
        return false;
    }
    if ( current != m_savedDefinition.GetSourceXml() )
    {
        error = "Source XML changed outside this editor. Draft retained; resolve the conflict before reloading.";
        return false;
    }
    if ( !DesignerXmlFile::Save( m_path, m_savedDefinition.GetSourceXml(), candidate.GetSourceXml(), backupPath, error ) )
    {
        return false;
    }
    m_savedDefinition = std::move( candidate );
    m_savedLayers     = std::move( savedLayers );
    m_backupPath      = std::move( backupPath );
    return true;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerParticleDocument::GetAssetId() const
{
    return m_assetId;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerParticleDocument::GetName() const
{
    return m_savedDefinition.GetName();
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerParticleDocument::GetPath() const
{
    return m_path;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerParticleDocument::GetBackupPath() const
{
    return m_backupPath;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectDefinition const& DesignerParticleDocument::GetSavedDefinition() const
{
    return m_savedDefinition;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerParticleLayerDraft >& DesignerParticleDocument::GetDraftLayers()
{
    return m_draftLayers;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerParticleLayerDraft > const& DesignerParticleDocument::GetDraftLayers() const
{
    return m_draftLayers;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerParticleLayerDraft > const& DesignerParticleDocument::GetSavedLayers() const
{
    return m_savedLayers;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectRecipe& DesignerParticleDocument::GetDraftRecipe()
{
    return m_draftRecipe;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectRecipe const& DesignerParticleDocument::GetDraftRecipe() const
{
    return m_draftRecipe;
}

//-----------------------------------------------------------------------------------------------
ParticleEffectRecipe const& DesignerParticleDocument::GetSavedRecipe() const
{
    return m_savedDefinition.GetRecipe();
}
