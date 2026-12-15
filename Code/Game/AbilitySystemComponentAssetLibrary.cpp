#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Game/AbilitySystemComponentAssetLibrary.hpp"
#include "Game/DesignerXmlFile.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <Windows.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xmllite.h>

#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <filesystem>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

#pragma comment( lib, "shlwapi.lib" )
#pragma comment( lib, "xmllite.lib" )

using Microsoft::WRL::ComPtr;

struct AscDefinitionSpan
{
    std::size_t m_begin = 0;
    std::size_t m_end   = 0;
};

//-----------------------------------------------------------------------------------------------
static bool IsCanonicalAscAssetId( std::string const& id )
{
    if ( id.size() != 36 || id == "00000000-0000-0000-0000-000000000000" )
    {
        return false;
    }
    for ( std::size_t index = 0; index < id.size(); ++index )
    {
        char const character = id[index];
        if ( index == 8 || index == 13 || index == 18 || index == 23 )
        {
            if ( character != '-' )
            {
                return false;
            }
        }
        else if ( !( character >= '0' && character <= '9' ) && !( character >= 'a' && character <= 'f' ) )
        {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAscAttribute( IXmlReader* reader, wchar_t const* name, std::string& value )
{
    if ( reader->MoveToAttributeByName( name, nullptr ) != S_OK )
    {
        return false;
    }
    wchar_t const* text   = nullptr;
    UINT           length = 0;
    if ( FAILED( reader->GetValue( &text, &length ) ) || length > INT_MAX )
    {
        return false;
    }
    int const size = WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast< int >( length ), nullptr, 0, nullptr, nullptr );
    if ( size <= 0 )
    {
        return false;
    }
    value.resize( static_cast< std::size_t >( size ) );
    return WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast< int >( length ), value.data(), size, nullptr, nullptr ) == size &&
           reader->MoveToElement() == S_OK;
}

//-----------------------------------------------------------------------------------------------
static bool IsCompleteAbilityTag( std::string_view tag )
{
    if ( tag.compare( 0, 8, "Ability." ) != 0 )
    {
        return false;
    }
    bool segmentEmpty = true;
    for ( std::size_t index = 8; index < tag.size(); ++index )
    {
        char const ch = tag[index];
        if ( ch == '.' )
        {
            if ( segmentEmpty )
            {
                return false;
            }
            segmentEmpty = true;
            continue;
        }
        if ( !( ch >= 'A' && ch <= 'Z' ) && !( ch >= 'a' && ch <= 'z' ) && !( ch >= '0' && ch <= '9' ) && ch != '_' )
        {
            return false;
        }
        segmentEmpty = false;
    }
    return !segmentEmpty;
}

//-----------------------------------------------------------------------------------------------
static bool IsFiniteAttributeValue( std::string_view value )
{
    if ( value.empty() )
    {
        return false;
    }
    char const*       begin = value.data();
    char const* const end   = begin + value.size();
    if ( *begin == '+' )
    {
        ++begin;
        if ( begin == end || *begin == '-' )
        {
            return false;
        }
    }
    float      number = 0.f;
    auto const parsed = std::from_chars( begin, end, number );
    return parsed.ec == std::errc() && parsed.ptr == end && std::isfinite( number );
}

//-----------------------------------------------------------------------------------------------
static bool ReadAscWrapper( IXmlReader* reader, AbilitySystemComponentAssetEntry& entry, std::string& error )
{
    wchar_t const* name = nullptr;
    std::string    version;
    if ( FAILED( reader->GetQualifiedName( &name, nullptr ) ) || wcscmp( name, L"AbilitySystemComponentAsset" ) != 0 ||
         !ReadAscAttribute( reader, L"version", version ) || version != "1" ||
         !ReadAscAttribute( reader, L"id", entry.m_assetId ) || !IsCanonicalAscAssetId( entry.m_assetId ) ||
         !ReadAscAttribute( reader, L"name", entry.m_name ) || entry.m_name.find_first_not_of( " \t\r\n" ) == std::string::npos )
    {
        error = "Expected an AbilitySystemComponentAsset with version 1, a nonzero lowercase UUID and a nonblank name.";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateAscAttributes( tinyxml2::XMLElement const& section, std::string& error )
{
    std::set< std::string > attributeNames;
    for ( auto const* field = section.FirstChildElement(); field; field = field->NextSiblingElement() )
    {
        char const* name  = field->Attribute( "name" );
        char const* value = field->Attribute( "value" );
        if ( std::string_view( field->Name() ) != "Attribute" || field->FirstChildElement() ||
             !name || std::string_view( name ).find_first_not_of( " \t\r\n" ) == std::string_view::npos ||
             !value || !IsFiniteAttributeValue( value ) )
        {
            error = "AttributeSet expects Attribute elements with a nonblank name and a finite numeric value.";
            return false;
        }
        if ( !attributeNames.emplace( name ).second )
        {
            error = std::string( "Duplicate attribute name: " ) + name;
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateAscGrants( tinyxml2::XMLElement const& section, std::string& error )
{
    for ( auto const* grant = section.FirstChildElement(); grant; grant = grant->NextSiblingElement() )
    {
        char const* tag = grant->Attribute( "tag" );
        if ( std::string_view( grant->Name() ) != "GrantedAbility" || grant->FirstChildElement() || !tag || !IsCompleteAbilityTag( tag ) )
        {
            error = "GrantedAbilities expects GrantedAbility elements with a complete Ability.* tag.";
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAscRuntimeDefinition( AbilitySystemComponentAssetEntry& entry, std::string& error )
{
    tinyxml2::XMLDocument document;
    if ( document.Parse( entry.m_source.data(), entry.m_source.size() ) != tinyxml2::XML_SUCCESS )
    {
        error = std::string( "ASC asset could not be parsed by the runtime XML reader: " ) + document.ErrorStr();
        return false;
    }
    auto const* root       = document.RootElement();
    auto const* definition = root ? root->FirstChildElement() : nullptr;
    char const* name       = definition ? definition->Attribute( "name" ) : nullptr;
    if ( !definition || root->NextSiblingElement() || definition->NextSiblingElement() ||
         std::string_view( definition->Name() ) != "AbilitySystemComponentDefinition" ||
         !name || std::string_view( name ).find_first_not_of( " \t\r\n" ) == std::string_view::npos )
    {
        error = "Expected exactly one direct AbilitySystemComponentDefinition with a nonblank name.";
        return false;
    }
    entry.m_definitionName = name;

    bool sawAttributes = false;
    bool sawGrants     = false;
    for ( auto const* section = definition->FirstChildElement(); section; section = section->NextSiblingElement() )
    {
        std::string_view const sectionName = section->Name();
        if ( sectionName == "AttributeSet" && !sawAttributes )
        {
            sawAttributes = true;
            if ( !ValidateAscAttributes( *section, error ) )
            {
                return false;
            }
        }
        else if ( sectionName == "GrantedAbilities" && !sawGrants )
        {
            sawGrants = true;
            if ( !ValidateAscGrants( *section, error ) )
            {
                return false;
            }
        }
        else
        {
            error = "The definition supports at most one AttributeSet and one GrantedAbilities element.";
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateAscAssetXml( AbilitySystemComponentAssetEntry& entry, std::string& error )
{
    std::string const& source = entry.m_source;
    error = "Expected well-formed UTF-8 AbilitySystemComponentAsset XML.";
    if ( source.empty() || source.size() > INT_MAX || source.find( '\0' ) != std::string::npos ||
         !MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, source.data(), static_cast< int >( source.size() ), nullptr, 0 ) )
    {
        return false;
    }
    ComPtr< IStream > stream;
    stream.Attach( SHCreateMemStream( reinterpret_cast< BYTE const* >( source.data() ), static_cast< UINT >( source.size() ) ) );
    ComPtr< IXmlReader > reader;
    if ( !stream || FAILED( CreateXmlReader( IID_PPV_ARGS( reader.GetAddressOf() ), nullptr ) ) ||
         FAILED( reader->SetProperty( XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit ) ) ||
         FAILED( reader->SetInput( stream.Get() ) ) )
    {
        return false;
    }

    XmlNodeType type = XmlNodeType_None;
    HRESULT     result;
    while ( ( result = reader->Read( &type ) ) == S_OK )
    {
        if ( type == XmlNodeType_XmlDeclaration && reader->MoveToAttributeByName( L"encoding", nullptr ) == S_OK )
        {
            wchar_t const* encoding = nullptr;
            if ( FAILED( reader->GetValue( &encoding, nullptr ) ) || _wcsicmp( encoding, L"UTF-8" ) != 0 ||
                 reader->MoveToElement() != S_OK )
            {
                return false;
            }
        }
        else if ( type == XmlNodeType_Element && entry.m_assetId.empty() && !ReadAscWrapper( reader.Get(), entry, error ) )
        {
            return false;
        }
        else if ( type == XmlNodeType_Text || type == XmlNodeType_CDATA )
        {
            wchar_t const* value  = nullptr;
            UINT           length = 0;
            if ( FAILED( reader->GetValue( &value, &length ) ) || std::wstring_view( value, length ).find_first_not_of( L" \t\r\n" ) != std::wstring_view::npos )
            {
                error = "Unexpected text in the ASC asset.";
                return false;
            }
        }
    }
    return result == S_FALSE && !entry.m_assetId.empty();
}

//-----------------------------------------------------------------------------------------------
static std::size_t AfterAscTag( std::string const& source, std::size_t cursor )
{
    while ( ( cursor = source.find_first_of( "'\">", cursor ) ) != std::string::npos )
    {
        if ( source[cursor] == '>' )
        {
            return cursor + 1;
        }
        cursor = source.find( source[cursor], cursor + 1 );
        if ( cursor == std::string::npos )
        {
            return cursor;
        }
        ++cursor;
    }
    return std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool FindAscDefinitionSpan( std::string const& source, AscDefinitionSpan& span )
{
    std::size_t cursor = 0;
    int         depth  = 0;
    while ( ( cursor = source.find( '<', cursor ) ) != std::string::npos )
    {
        std::size_t end              = std::string::npos;
        std::size_t terminatorLength = 0;
        if ( source.compare( cursor, 4, "<!--" ) == 0 )
        {
            end = source.find( "-->", cursor + 4 );
            terminatorLength = 3;
        }
        else if ( source.compare( cursor, 9, "<![CDATA[" ) == 0 )
        {
            end = source.find( "]]>", cursor + 9 );
            terminatorLength = 3;
        }
        else if ( source.compare( cursor, 2, "<?" ) == 0 )
        {
            end = source.find( "?>", cursor + 2 );
            terminatorLength = 2;
        }
        if ( terminatorLength != 0 )
        {
            if ( end == std::string::npos )
            {
                return false;
            }
            cursor = end + terminatorLength;
            continue;
        }
        if ( source.compare( cursor, 2, "<!" ) == 0 )
        {
            return false;
        }
        end = AfterAscTag( source, cursor + 1 );
        if ( end == std::string::npos )
        {
            return false;
        }
        if ( source.compare( cursor, 2, "</" ) == 0 )
        {
            --depth;
            if ( depth == 1 )
            {
                span.m_end = end;
                return span.m_end > span.m_begin;
            }
        }
        else
        {
            if ( depth == 1 )
            {
                span.m_begin = cursor;
            }
            bool const empty = end >= 2 && source[end - 2] == '/';
            if ( empty && depth == 1 )
            {
                span.m_end = end;
                return true;
            }
            if ( !empty )
            {
                ++depth;
            }
        }
        cursor = end;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAscAsset( AbilitySystemComponentAssetEntry& entry, std::string& error )
{
    if ( !ValidateAscAssetXml( entry, error ) || !ReadAscRuntimeDefinition( entry, error ) )
    {
        return false;
    }
    AscDefinitionSpan span;
    if ( !FindAscDefinitionSpan( entry.m_source, span ) )
    {
        error = "Cannot locate the AbilitySystemComponentDefinition source text.";
        return false;
    }
    entry.m_definitionXml = entry.m_source.substr( span.m_begin, span.m_end - span.m_begin );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool DecodeAscAssetPath( std::string const& text, std::filesystem::path& path, std::string& error )
{
    if ( !text.empty() && text.find( '\0' ) == std::string::npos )
    {
        try
        {
            path = std::filesystem::u8path( text );
            if ( path.u8string() == text )
            {
                return true;
            }
        }
        catch ( std::system_error const& )
        {
        }
    }
    error = "An ASC asset directory must be a nonempty UTF-8 path without null characters.";
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateAscAssetDirectory( std::filesystem::path directory, std::string& error )
{
    for ( ;; )
    {
        DWORD const attributes = GetFileAttributesW( directory.c_str() );
        if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & FILE_ATTRIBUTE_DIRECTORY ) == 0 ||
             ( attributes & ( FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
        {
            error = "Expected an existing ASC asset directory without symlinks: " + directory.u8string();
            return false;
        }
        std::filesystem::path const parent = directory.parent_path();
        if ( parent == directory || parent.empty() )
        {
            return true;
        }
        directory = parent;
    }
}

//-----------------------------------------------------------------------------------------------
static bool HasAscXmlExtension( std::filesystem::path const& path )
{
    std::wstring extension = path.extension().native();
    for ( wchar_t& character : extension )
    {
        if ( character >= L'A' && character <= L'Z' )
        {
            character = static_cast< wchar_t >( character + ( L'a' - L'A' ) );
        }
    }
    return extension == L".xml";
}

//-----------------------------------------------------------------------------------------------
static bool CompareAscAssetPaths( AbilitySystemComponentAssetEntry const& first, AbilitySystemComponentAssetEntry const& second )
{
    return first.m_path < second.m_path;
}

//-----------------------------------------------------------------------------------------------
AbilitySystemComponentAssetLibrary::AbilitySystemComponentAssetLibrary( std::string const& directory )
{
    std::filesystem::path path;
    if ( !DecodeAscAssetPath( directory, path, m_directoryError ) )
    {
        return;
    }
    std::error_code code;
    path = std::filesystem::absolute( path, code );
    if ( code )
    {
        m_directoryError = "Cannot resolve ASC asset directory " + directory + ": " + code.message();
        return;
    }
    try
    {
        m_directory = path.lexically_normal().u8string();
    }
    catch ( std::system_error const& exception )
    {
        m_directoryError = "Cannot encode ASC asset directory: " + std::string( exception.what() );
    }
}

//-----------------------------------------------------------------------------------------------
bool AbilitySystemComponentAssetLibrary::Index::BuildLookups( std::string& error )
{
    m_byId.clear();
    m_byDefinitionName.clear();
    std::sort( m_assets.begin(), m_assets.end(), CompareAscAssetPaths );
    for ( std::size_t index = 0; index < m_assets.size(); ++index )
    {
        AbilitySystemComponentAssetEntry const& entry = m_assets[index];
        auto const                              id    = m_byId.emplace( entry.m_assetId, index );
        if ( !id.second )
        {
            error = "Duplicate ASC asset UUID " + entry.m_assetId + " in " + m_assets[id.first->second].m_path + " and " + entry.m_path;
            return false;
        }
        auto const definitionName = m_byDefinitionName.emplace( entry.m_definitionName, index );
        if ( !definitionName.second )
        {
            error = "Duplicate ASC definition name " + entry.m_definitionName + " in " + m_assets[definitionName.first->second].m_path + " and " + entry.m_path;
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilitySystemComponentAssetLibrary::ReadIndex( Index& candidate, std::string& error ) const
try
{
    if ( !m_directoryError.empty() )
    {
        error = m_directoryError;
        return false;
    }
    std::filesystem::path const directory = std::filesystem::u8path( m_directory );
    if ( !ValidateAscAssetDirectory( directory, error ) )
    {
        return false;
    }
    std::error_code                           code;
    std::filesystem::directory_iterator       iterator( directory, code );
    std::filesystem::directory_iterator const end;
    for ( ; !code && iterator != end; iterator.increment( code ) )
    {
        std::filesystem::path const& path = iterator->path();
        if ( !HasAscXmlExtension( path ) )
        {
            continue;
        }
        AbilitySystemComponentAssetEntry entry;
        entry.m_path = path.u8string();
        DWORD const attributes = GetFileAttributesW( path.c_str() );
        if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
        {
            error = "Expected a regular ASC asset file without symlinks: " + entry.m_path;
            return false;
        }
        if ( !DesignerXmlFile::Read( entry.m_path, entry.m_source, error ) || !ReadAscAsset( entry, error ) )
        {
            error = entry.m_path + ": " + error;
            return false;
        }
        candidate.m_assets.push_back( std::move( entry ) );
    }
    if ( code )
    {
        error = "Cannot list ASC asset directory " + m_directory + ": " + code.message();
        return false;
    }
    return candidate.BuildLookups( error );
}
catch ( std::system_error const& exception )
{
    error = "Cannot read ASC asset directory " + m_directory + ": " + exception.what();
    return false;
}

//-----------------------------------------------------------------------------------------------
bool AbilitySystemComponentAssetLibrary::Refresh( std::string& error )
{
    Index candidate;
    if ( !ReadIndex( candidate, error ) )
    {
        return false;
    }
    m_index = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesAscAssetSnapshot( AbilitySystemComponentAssetEntry const& actual, AbilitySystemComponentAssetEntry const& expected )
{
    return actual.m_assetId         == expected.m_assetId &&
           actual.m_name            == expected.m_name &&
           actual.m_definitionName  == expected.m_definitionName &&
           actual.m_path            == expected.m_path &&
           actual.m_source          == expected.m_source &&
           actual.m_definitionXml   == expected.m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
bool AbilitySystemComponentAssetLibrary::SaveDefinition( AbilitySystemComponentAssetEntry const& expected, std::string const& definitionXml,
                                                        std::string& backupPath, std::string& error )
try
{
    AbilitySystemComponentAssetEntry const* original = FindById( expected.m_assetId );
    if ( !original || !MatchesAscAssetSnapshot( *original, expected ) )
    {
        error = "The expected attribute asset snapshot is stale or unknown. Your draft is retained.";
        return false;
    }

    Index candidate;
    if ( !ReadIndex( candidate, error ) )
    {
        return false;
    }
    auto const found = candidate.m_byId.find( expected.m_assetId );
    if ( found == candidate.m_byId.end() || !MatchesAscAssetSnapshot( candidate.m_assets[found->second], expected ) )
    {
        error = "Attribute asset changed, moved or was replaced outside this editor: " + expected.m_path;
        return false;
    }

    AscDefinitionSpan span;
    if ( !FindAscDefinitionSpan( expected.m_source, span ) )
    {
        error = "Cannot locate the selected attribute definition. Your draft is retained.";
        return false;
    }
    AbilitySystemComponentAssetEntry updated;
    updated.m_path   = expected.m_path;
    updated.m_source = expected.m_source;
    updated.m_source.replace( span.m_begin, span.m_end - span.m_begin, definitionXml );
    if ( !ReadAscAsset( updated, error ) )
    {
        return false;
    }
    if ( updated.m_assetId != expected.m_assetId || updated.m_name != expected.m_name || updated.m_definitionName != expected.m_definitionName )
    {
        error = "Attribute asset UUID, name and runtime definition name are read-only.";
        return false;
    }
    candidate.m_assets[found->second] = std::move( updated );
    if ( !candidate.BuildLookups( error ) )
    {
        return false;
    }
    AbilitySystemComponentAssetEntry const& saved = candidate.m_assets[candidate.m_byId.at( expected.m_assetId )];
    if ( !DesignerXmlFile::Save( expected.m_path, expected.m_source, saved.m_source, backupPath, error ) )
    {
        return false;
    }
    m_index = std::move( candidate );
    error.clear();
    return true;
}
catch ( std::system_error const& exception )
{
    error = "Cannot save attribute asset: " + std::string( exception.what() );
    return false;
}

//-----------------------------------------------------------------------------------------------
std::vector< AbilitySystemComponentAssetEntry > const& AbilitySystemComponentAssetLibrary::GetAssets() const
{
    return m_index.m_assets;
}

//-----------------------------------------------------------------------------------------------
AbilitySystemComponentAssetEntry const* AbilitySystemComponentAssetLibrary::FindById( std::string const& assetId ) const
{
    std::string normalized = assetId;
    for ( char& character : normalized )
    {
        if ( character >= 'A' && character <= 'F' )
        {
            character = static_cast< char >( character + ( 'a' - 'A' ) );
        }
    }
    auto const found = m_index.m_byId.find( normalized );
    return found == m_index.m_byId.end() ? nullptr : &m_index.m_assets[found->second];
}

//-----------------------------------------------------------------------------------------------
AbilitySystemComponentAssetEntry const* AbilitySystemComponentAssetLibrary::FindByDefinitionName( std::string const& definitionName ) const
{
    auto const found = m_index.m_byDefinitionName.find( definitionName );
    return found == m_index.m_byDefinitionName.end() ? nullptr : &m_index.m_assets[found->second];
}

//-----------------------------------------------------------------------------------------------
std::string const& AbilitySystemComponentAssetLibrary::GetDirectory() const
{
    return m_directory;
}
