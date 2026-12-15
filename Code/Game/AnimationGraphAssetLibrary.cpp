#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "Game/AnimationGraphAssetLibrary.hpp"
#include "Game/DesignerXmlFile.hpp"
#include "Engine/Core/XmlUtils.hpp"

#include <Windows.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xmllite.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <string_view>
#include <system_error>
#include <utility>

#pragma comment( lib, "shlwapi.lib" )
#pragma comment( lib, "xmllite.lib" )

//-----------------------------------------------------------------------------------------------
static bool IsCanonicalGraphAssetId( std::string_view assetId )
{
    if ( assetId.size() != 36 || assetId == "00000000-0000-0000-0000-000000000000" ) return false;

    for ( std::size_t index = 0; index < assetId.size(); ++index )
    {
        char const character = assetId[index];
        if ( index == 8 || index == 13 || index == 18 || index == 23 )
        {
            if ( character != '-' ) return false;
        }
        else if ( !( character >= '0' && character <= '9' ) && !( character >= 'a' && character <= 'f' ) )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsGraphXmlNonblank( std::string_view text )
{
    return text.find_first_not_of( " \t\r\n" ) != std::string_view::npos;
}

//-----------------------------------------------------------------------------------------------
static std::string_view GetGraphXmlAttribute( XmlElement const& element, char const* name )
{
    char const* value = element.Attribute( name );
    return value ? value : "";
}

//-----------------------------------------------------------------------------------------------
static bool GraphXmlError( XmlElement const& element, std::string const& description, std::string& error )
{
    error = "Line " + std::to_string( element.GetLineNum() ) + ": " + description;
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool IsWellFormedGraphAssetXml( std::string const& source )
{
    if ( source.empty() || source.size() > INT_MAX || source.find( '\0' ) != std::string::npos ||
         !MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, source.data(), static_cast< int >( source.size() ), nullptr, 0 ) )
    {
        return false;
    }

    Microsoft::WRL::ComPtr< IStream > stream;
    stream.Attach( SHCreateMemStream( reinterpret_cast< BYTE const* >( source.data() ), static_cast< UINT >( source.size() ) ) );
    Microsoft::WRL::ComPtr< IXmlReader > reader;
    if ( !stream || FAILED( CreateXmlReader( IID_PPV_ARGS( reader.GetAddressOf() ), nullptr ) ) ||
         FAILED( reader->SetProperty( XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit ) ) ||
         FAILED( reader->SetInput( stream.Get() ) ) )
    {
        return false;
    }

    XmlNodeType type;
    HRESULT result;
    while ( ( result = reader->Read( &type ) ) == S_OK )
    {
        if ( type != XmlNodeType_XmlDeclaration || reader->MoveToAttributeByName( L"encoding", nullptr ) != S_OK ) continue;
        wchar_t const* encoding = nullptr;
        if ( FAILED( reader->GetValue( &encoding, nullptr ) ) || _wcsicmp( encoding, L"UTF-8" ) != 0 ||
             reader->MoveToElement() != S_OK )
        {
            return false;
        }
    }
    return result == S_FALSE;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphChildren( XmlElement const& element, std::string& error,
                                   char const* firstName = nullptr, char const* secondName = nullptr )
{
    for ( tinyxml2::XMLNode const* child = element.FirstChild(); child; child = child->NextSibling() )
    {
        XmlElement const* childElement = child->ToElement();
        if ( childElement )
        {
            std::string_view const childName = childElement->Name();
            if ( ( firstName && childName == firstName ) || ( secondName && childName == secondName ) ) continue;
            return GraphXmlError( *childElement, "Unexpected " + std::string( childName ) + " in " + element.Name() + ".", error );
        }

        tinyxml2::XMLText const* text = child->ToText();
        if ( child->ToComment() || ( text && !IsGraphXmlNonblank( text->Value() ) ) ) continue;
        return GraphXmlError( element, "Unexpected content in " + std::string( element.Name() ) + ".", error );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsGraphInteger( char const* text )
{
    bool const hex = tinyxml2::XMLUtil::IsPrefixHex( text );
    char* end = nullptr;
    long long const value = std::strtoll( text, &end, hex ? 16 : 10 );
    long long const maximum = hex ? static_cast< long long >( std::numeric_limits< unsigned int >::max() ) : std::numeric_limits< int >::max();
    return end != text && !IsGraphXmlNonblank( end ) && value >= std::numeric_limits< int >::min() && value <= maximum;
}

//-----------------------------------------------------------------------------------------------
static bool ReadGraphBool( XmlElement const& element, char const* name, bool& value, std::string& error )
{
    value = false;
    char const* text = element.Attribute( name );
    if ( !text ) return true;

    std::string_view const word = text;
    bool const isBoolWord = word == "true" || word == "True" || word == "TRUE" ||
                            word == "false" || word == "False" || word == "FALSE";
    if ( ( isBoolWord || IsGraphInteger( text ) ) && element.QueryBoolAttribute( name, &value ) == tinyxml2::XML_SUCCESS ) return true;
    return GraphXmlError( element, "Invalid boolean '" + std::string( name ) + "'.", error );
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphFloat( XmlElement const& element, char const* name, std::string& error )
{
    char const* text = element.Attribute( name );
    if ( !text ) return true;

    char* end = nullptr;
    float const value = std::strtof( text, &end );
    float runtimeValue = 0.f;
    if ( end != text && !IsGraphXmlNonblank( end ) && std::isfinite( value ) &&
         element.QueryFloatAttribute( name, &runtimeValue ) == tinyxml2::XML_SUCCESS && runtimeValue == value )
    {
        return true;
    }
    return GraphXmlError( element, "Invalid number '" + std::string( name ) + "'.", error );
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphValue( XmlElement const& element, char const* name, std::string_view type, std::string& error )
{
    if ( type == "float" ) return ValidateGraphFloat( element, name, error );
    if ( type == "int" )
    {
        char const* value = element.Attribute( name );
        if ( !value || IsGraphInteger( value ) ) return true;
        return GraphXmlError( element, "Invalid integer '" + std::string( name ) + "'.", error );
    }

    bool value = false;
    return ReadGraphBool( element, name, value, error );
}

//-----------------------------------------------------------------------------------------------
static bool ReadGraphParameters( XmlElement const& parameters, std::map< std::string_view, std::string_view >& parameterTypes,
                                 std::string& error )
{
    if ( !ValidateGraphChildren( parameters, error, "Parameter" ) ) return false;
    for ( XmlElement const* parameter = parameters.FirstChildElement(); parameter; parameter = parameter->NextSiblingElement() )
    {
        std::string_view const id   = GetGraphXmlAttribute( *parameter, "id" );
        std::string_view const type = GetGraphXmlAttribute( *parameter, "type" );
        if ( !IsGraphXmlNonblank( id ) ) return GraphXmlError( *parameter, "Parameter is missing an ID.", error );
        if ( type != "bool" && type != "float" && type != "int" && type != "trigger" )
        {
            return GraphXmlError( *parameter, "Parameter '" + std::string( id ) + "' has an unknown type.", error );
        }
        if ( !parameterTypes.emplace( id, type ).second )
        {
            return GraphXmlError( *parameter, "Duplicate parameter ID '" + std::string( id ) + "'.", error );
        }
        if ( !ValidateGraphChildren( *parameter, error ) || !ValidateGraphValue( *parameter, "default", type, error ) ) return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphCondition( XmlElement const& condition, std::map< std::string_view, std::string_view > const& parameterTypes,
                                     std::string& error )
{
    auto const parameter = parameterTypes.find( GetGraphXmlAttribute( condition, "param" ) );
    if ( parameter == parameterTypes.end() )
    {
        return GraphXmlError( condition, "Condition references an unknown or missing parameter.", error );
    }

    std::string_view const type = parameter->second;
    if ( type != "float" && type != "trigger" )
    {
        return GraphXmlError( condition, "Transition conditions require a float or trigger parameter. Parameter '" +
                              std::string( parameter->first ) + "' has type '" + std::string( type ) + "'.", error );
    }

    std::string_view const op = GetGraphXmlAttribute( condition, "op" );
    bool const isComparison   = op == "Greater" || op == "GreaterOrEqual" || op == "Less" || op == "LessOrEqual" ||
                                op == "Equals" || op == "NotEquals";
    bool const isTriggered    = op == "Triggered";
    if ( !isComparison && !isTriggered )
    {
        return GraphXmlError( condition, "Condition has an unknown or missing operator.", error );
    }
    if ( type == "float" && !isComparison )
    {
        return GraphXmlError( condition, "Float conditions require a comparison operator.", error );
    }
    if ( type == "trigger" && !isTriggered )
    {
        return GraphXmlError( condition, "Trigger conditions require the 'Triggered' operator.", error );
    }

    return ValidateGraphChildren( condition, error ) && ValidateGraphValue( condition, "value", type, error );
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphTransitions( XmlElement const& state, std::map< std::string_view, XmlElement const* > const& stateElements,
                                       std::map< std::string_view, std::string_view > const& parameterTypes, std::string& error )
{
    if ( !ValidateGraphChildren( state, error, "Transition" ) ) return false;
    for ( XmlElement const* transition = state.FirstChildElement(); transition; transition = transition->NextSiblingElement() )
    {
        if ( stateElements.find( GetGraphXmlAttribute( *transition, "to" ) ) == stateElements.end() )
        {
            return GraphXmlError( *transition, "Transition references an unknown or missing destination state.", error );
        }

        bool hasExitTime = false;
        if ( !ReadGraphBool( *transition, "hasExitTime", hasExitTime, error ) ||
             !ValidateGraphFloat( *transition, "exitTime", error ) ||
             !ValidateGraphFloat( *transition, "blendDuration", error ) ||
             !ValidateGraphChildren( *transition, error, "Condition" ) )
        {
            return false;
        }
        for ( XmlElement const* condition = transition->FirstChildElement(); condition; condition = condition->NextSiblingElement() )
        {
            if ( !ValidateGraphCondition( *condition, parameterTypes, error ) ) return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphStates( XmlElement const& states, std::map< std::string_view, std::string_view > const& parameterTypes,
                                 std::string& error )
{
    if ( !ValidateGraphChildren( states, error, "State" ) ) return false;
    std::map< std::string_view, XmlElement const* > stateElements;
    int defaultStates = 0;
    for ( XmlElement const* state = states.FirstChildElement(); state; state = state->NextSiblingElement() )
    {
        std::string_view const id = GetGraphXmlAttribute( *state, "id" );
        if ( !IsGraphXmlNonblank( id ) ) return GraphXmlError( *state, "State is missing an ID.", error );
        if ( !stateElements.emplace( id, state ).second )
        {
            return GraphXmlError( *state, "Duplicate state ID '" + std::string( id ) + "'.", error );
        }

        bool isLoop = false;
        bool isDefault = false;
        if ( !ReadGraphBool( *state, "loop", isLoop, error ) || !ReadGraphBool( *state, "defaultState", isDefault, error ) ) return false;
        if ( isDefault ) ++defaultStates;
    }

    if ( defaultStates != 1 ) return GraphXmlError( states, "Expected exactly one default State.", error );
    for ( XmlElement const* state = states.FirstChildElement(); state; state = state->NextSiblingElement() )
    {
        if ( !ValidateGraphTransitions( *state, stateElements, parameterTypes, error ) ) return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateGraphDefinition( XmlElement const& graph, std::string& error )
{
    if ( !ValidateGraphChildren( graph, error, "Parameters", "States" ) ) return false;
    XmlElement const* parameters = graph.FirstChildElement( "Parameters" );
    XmlElement const* states     = graph.FirstChildElement( "States" );
    if ( !parameters || parameters->NextSiblingElement( "Parameters" ) || !states || states->NextSiblingElement( "States" ) )
    {
        return GraphXmlError( graph, "Expected one Parameters and one States element.", error );
    }

    std::map< std::string_view, std::string_view > parameterTypes;
    return ReadGraphParameters( *parameters, parameterTypes, error ) && ValidateGraphStates( *states, parameterTypes, error );
}

//-----------------------------------------------------------------------------------------------
static bool ReadGraphAsset( AnimationGraphAssetEntry& entry, std::string& error )
{
    XmlDocument document;
    if ( !IsWellFormedGraphAssetXml( entry.m_source ) ||
         document.Parse( entry.m_source.data(), entry.m_source.size() ) != tinyxml2::XML_SUCCESS )
    {
        error = "Expected well-formed UTF-8 AnimationGraphAsset XML.";
        return false;
    }

    XmlElement const* root = document.RootElement();
    if ( !root || std::string_view( root->Name() ) != "AnimationGraphAsset" )
    {
        error = "Expected an AnimationGraphAsset root element.";
        return false;
    }

    entry.m_assetId = GetGraphXmlAttribute( *root, "id" );
    entry.m_name    = GetGraphXmlAttribute( *root, "name" );
    if ( GetGraphXmlAttribute( *root, "version" ) != "1" || !IsCanonicalGraphAssetId( entry.m_assetId ) || !IsGraphXmlNonblank( entry.m_name ) )
    {
        return GraphXmlError( *root, "Expected version 1, a nonzero lowercase UUID and a nonblank asset name.", error );
    }

    if ( !ValidateGraphChildren( *root, error, "AnimationGraphDefinition" ) ) return false;
    XmlElement const* graph = root->FirstChildElement();
    if ( !graph || graph->NextSiblingElement() )
    {
        return GraphXmlError( *root, "Expected exactly one AnimationGraphDefinition.", error );
    }

    entry.m_graphId = GetGraphXmlAttribute( *graph, "id" );
    if ( !IsGraphXmlNonblank( entry.m_graphId ) ) return GraphXmlError( *graph, "AnimationGraphDefinition is missing an ID.", error );
    if ( !ValidateGraphDefinition( *graph, error ) ) return false;

    tinyxml2::XMLPrinter definition( nullptr, true );
    graph->Accept( &definition );
    entry.m_definitionXml = definition.CStr();
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool HasGraphXmlExtension( std::filesystem::path const& path )
{
    return _wcsicmp( path.extension().c_str(), L".xml" ) == 0;
}

//-----------------------------------------------------------------------------------------------
AnimationGraphAssetLibrary::AnimationGraphAssetLibrary( std::string const& directory )
{
    if ( directory.empty() || directory.find( '\0' ) != std::string::npos )
    {
        m_directoryError = "An animation graph asset directory must be a nonempty path.";
        return;
    }

    try
    {
        m_directory = std::filesystem::absolute( std::filesystem::u8path( directory ) ).lexically_normal().u8string();
    }
    catch ( std::system_error const& exception )
    {
        m_directoryError = "Cannot resolve animation graph asset directory " + directory + ": " + exception.what();
    }
}

//-----------------------------------------------------------------------------------------------
bool AnimationGraphAssetLibrary::Refresh( std::string& error )
try
{
    if ( !m_directoryError.empty() )
    {
        error = m_directoryError;
        return false;
    }

    std::vector< std::string > paths;
    for ( std::filesystem::directory_entry const& file : std::filesystem::directory_iterator( std::filesystem::u8path( m_directory ) ) )
    {
        if ( HasGraphXmlExtension( file.path() ) ) paths.push_back( file.path().u8string() );
    }
    std::sort( paths.begin(), paths.end() );

    std::vector< AnimationGraphAssetEntry > assets;
    assets.reserve( paths.size() );
    std::map< std::string, std::string > assetPathsById;
    std::map< std::string, std::string > assetPathsByGraphId;
    for ( std::string const& path : paths )
    {
        if ( !std::filesystem::is_regular_file( std::filesystem::symlink_status( std::filesystem::u8path( path ) ) ) )
        {
            error = "Expected a regular animation graph asset file: " + path;
            return false;
        }

        AnimationGraphAssetEntry entry;
        entry.m_path = path;
        if ( !DesignerXmlFile::Read( path, entry.m_source, error ) ) return false;
        if ( !ReadGraphAsset( entry, error ) )
        {
            error = path + ": " + error;
            return false;
        }

        auto const assetId = assetPathsById.emplace( entry.m_assetId, path );
        if ( !assetId.second )
        {
            error = "Duplicate animation graph asset UUID '" + entry.m_assetId + "' in " + assetId.first->second + " and " + path;
            return false;
        }
        auto const graphId = assetPathsByGraphId.emplace( entry.m_graphId, path );
        if ( !graphId.second )
        {
            error = "Duplicate native animation graph ID '" + entry.m_graphId + "' in " + graphId.first->second + " and " + path;
            return false;
        }

        assets.push_back( std::move( entry ) );
    }

    m_assets.swap( assets );
    error.clear();
    return true;
}
catch ( std::system_error const& exception )
{
    error = "Cannot read animation graph assets in " + m_directory + ": " + exception.what();
    return false;
}

//-----------------------------------------------------------------------------------------------
std::vector< AnimationGraphAssetEntry > const& AnimationGraphAssetLibrary::GetAssets() const
{
    return m_assets;
}

//-----------------------------------------------------------------------------------------------
AnimationGraphAssetEntry const* AnimationGraphAssetLibrary::FindById( std::string const& assetId ) const
{
    std::string normalized = assetId;
    for ( char& character : normalized )
    {
        if ( character >= 'A' && character <= 'F' ) character = static_cast< char >( character + ( 'a' - 'A' ) );
    }
    for ( AnimationGraphAssetEntry const& entry : m_assets )
    {
        if ( entry.m_assetId == normalized ) return &entry;
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
AnimationGraphAssetEntry const* AnimationGraphAssetLibrary::FindByGraphId( std::string const& graphId ) const
{
    for ( AnimationGraphAssetEntry const& entry : m_assets )
    {
        if ( entry.m_graphId == graphId ) return &entry;
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
std::string const& AnimationGraphAssetLibrary::GetDirectory() const
{
    return m_directory;
}
