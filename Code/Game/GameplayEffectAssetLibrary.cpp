#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Game/GameplayEffectAssetLibrary.hpp"
#include "Game/DesignerXmlFile.hpp"

#include <Windows.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xmllite.h>

#include <algorithm>
#include <climits>
#include <filesystem>
#include <system_error>
#include <utility>

#pragma comment( lib, "ole32.lib" )
#pragma comment( lib, "shlwapi.lib" )
#pragma comment( lib, "xmllite.lib" )

using Microsoft::WRL::ComPtr;

struct EffectDefinitionSpan
{
    std::size_t m_begin = 0;
    std::size_t m_end   = 0;
};

//-----------------------------------------------------------------------------------------------
static bool IsCanonicalEffectAssetId( std::string const& id )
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
static bool GenerateEffectAssetId( std::string& id, std::string& error )
{
    GUID guid = {};
    wchar_t text[39] = {};
    if ( FAILED( CoCreateGuid( &guid ) ) || StringFromGUID2( guid, text, 39 ) != 39 )
    {
        error = "Could not generate the effect asset UUID.";
        return false;
    }
    std::string generated;
    generated.reserve( 36 );
    for ( int index = 1; index <= 36; ++index )
    {
        char character = static_cast< char >( text[index] );
        if ( character >= 'A' && character <= 'F' ) character = static_cast< char >( character + ( 'a' - 'A' ) );
        generated += character;
    }
    if ( !IsCanonicalEffectAssetId( generated ) )
    {
        error = "Could not generate a nonzero canonical effect asset UUID.";
        return false;
    }
    id = std::move( generated );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadEffectAttribute( IXmlReader* reader, wchar_t const* name, std::string& value )
{
    if ( reader->MoveToAttributeByName( name, nullptr ) != S_OK ) return false;
    wchar_t const* text = nullptr;
    UINT length = 0;
    if ( FAILED( reader->GetValue( &text, &length ) ) || length > INT_MAX ) return false;
    int const size = WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast< int >( length ), nullptr, 0, nullptr, nullptr );
    if ( size <= 0 ) return false;
    value.resize( static_cast< std::size_t >( size ) );
    return WideCharToMultiByte( CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast< int >( length ), value.data(), size, nullptr, nullptr ) == size &&
           reader->MoveToElement() == S_OK;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateEffectAssetXml( GameplayEffectAssetEntry& entry, std::string& error )
{
    std::string const& source = entry.m_source;
    error = "Expected well-formed UTF-8 GameplayEffectAsset XML.";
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

    bool rootSeen = false;
    int depth = 0;
    int definitions = 0;
    XmlNodeType type = XmlNodeType_None;
    HRESULT result;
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
        if ( type == XmlNodeType_Element )
        {
            wchar_t const* name = nullptr;
            if ( FAILED( reader->GetQualifiedName( &name, nullptr ) ) ) return false;
            if ( depth == 0 )
            {
                std::string version;
                if ( rootSeen || wcscmp( name, L"GameplayEffectAsset" ) != 0 ||
                     !ReadEffectAttribute( reader.Get(), L"version", version ) || version != "1" ||
                     !ReadEffectAttribute( reader.Get(), L"id", entry.m_assetId ) || !IsCanonicalEffectAssetId( entry.m_assetId ) ||
                     !ReadEffectAttribute( reader.Get(), L"name", entry.m_name ) || entry.m_name.find_first_not_of( " \t\r\n" ) == std::string::npos )
                {
                    error = "Expected a GameplayEffectAsset with version 1, a nonzero lowercase UUID and a nonblank name.";
                    return false;
                }
                rootSeen = true;
            }
            else if ( depth == 1 )
            {
                if ( ++definitions != 1 || wcscmp( name, L"GameplayEffectDefinition" ) != 0 ||
                     !ReadEffectAttribute( reader.Get(), L"id", entry.m_effectId ) || entry.m_effectId.find_first_not_of( " \t\r\n" ) == std::string::npos )
                {
                    error = "Expected exactly one direct GameplayEffectDefinition with a nonempty effect ID.";
                    return false;
                }
            }
            if ( !reader->IsEmptyElement() ) ++depth;
        }
        else if ( type == XmlNodeType_EndElement )
        {
            --depth;
        }
        else if ( depth < 2 && ( type == XmlNodeType_Text || type == XmlNodeType_CDATA ) )
        {
            wchar_t const* text = nullptr;
            UINT length = 0;
            if ( FAILED( reader->GetValue( &text, &length ) ) || std::wstring( text, length ).find_first_not_of( L" \t\r\n" ) != std::wstring::npos )
            {
                error = "Unexpected text outside the GameplayEffectDefinition.";
                return false;
            }
        }
    }
    if ( result != S_FALSE || !rootSeen || definitions != 1 || depth != 0 ) return false;
    return true;
}

//-----------------------------------------------------------------------------------------------
static std::size_t AfterEffectTag( std::string const& source, std::size_t cursor )
{
    while ( ( cursor = source.find_first_of( "'\">", cursor ) ) != std::string::npos )
    {
        if ( source[cursor] == '>' ) return cursor + 1;
        cursor = source.find( source[cursor], cursor + 1 );
        if ( cursor == std::string::npos ) return cursor;
        ++cursor;
    }
    return std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool FindEffectDefinitionSpan( std::string const& source, EffectDefinitionSpan& span )
{
    std::size_t cursor = 0;
    int depth = 0;
    while ( ( cursor = source.find( '<', cursor ) ) != std::string::npos )
    {
        std::size_t end = std::string::npos;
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
            if ( end == std::string::npos ) return false;
            cursor = end + terminatorLength;
            continue;
        }
        if ( source.compare( cursor, 2, "<!" ) == 0 ) return false;
        end = AfterEffectTag( source, cursor + 1 );
        if ( end == std::string::npos ) return false;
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
            if ( depth == 1 ) span.m_begin = cursor;
            bool const empty = end >= 2 && source[end - 2] == '/';
            if ( empty && depth == 1 )
            {
                span.m_end = end;
                return true;
            }
            if ( !empty ) ++depth;
        }
        cursor = end;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadEffectAsset( GameplayEffectAssetEntry& entry, std::string& error )
{
    if ( !ValidateEffectAssetXml( entry, error ) ) return false;
    EffectDefinitionSpan span;
    if ( !FindEffectDefinitionSpan( entry.m_source, span ) )
    {
        error = "Cannot locate the GameplayEffectDefinition source text.";
        return false;
    }
    entry.m_definitionXml = entry.m_source.substr( span.m_begin, span.m_end - span.m_begin );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool DecodeEffectAssetPath( std::string const& text, std::filesystem::path& path, std::string& error )
{
    if ( !text.empty() && text.find( '\0' ) == std::string::npos )
    {
        try
        {
            path = std::filesystem::u8path( text );
            if ( path.u8string() == text ) return true;
        }
        catch ( std::system_error const& )
        {
        }
    }
    error = "An effect asset directory must be a nonempty UTF-8 path without null characters.";
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateEffectAssetDirectory( std::filesystem::path directory, std::string& error )
{
    for ( ;; )
    {
        DWORD const attributes = GetFileAttributesW( directory.c_str() );
        if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & FILE_ATTRIBUTE_DIRECTORY ) == 0 ||
             ( attributes & ( FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
        {
            error = "Expected an existing effect asset directory without symlinks: " + directory.u8string();
            return false;
        }
        std::filesystem::path const parent = directory.parent_path();
        if ( parent == directory || parent.empty() ) return true;
        directory = parent;
    }
}

//-----------------------------------------------------------------------------------------------
static bool HasEffectXmlExtension( std::filesystem::path const& path )
{
    std::wstring extension = path.extension().native();
    for ( wchar_t& character : extension )
    {
        if ( character >= L'A' && character <= L'Z' ) character = static_cast< wchar_t >( character + ( L'a' - L'A' ) );
    }
    return extension == L".xml";
}

//-----------------------------------------------------------------------------------------------
static bool CompareEffectAssetPaths( GameplayEffectAssetEntry const& first, GameplayEffectAssetEntry const& second )
{
    return first.m_path < second.m_path;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesEffectAssetSnapshot( GameplayEffectAssetEntry const& first, GameplayEffectAssetEntry const& second )
{
    return first.m_assetId == second.m_assetId && first.m_effectId == second.m_effectId &&
           first.m_path == second.m_path && first.m_source == second.m_source;
}

//-----------------------------------------------------------------------------------------------
GameplayEffectAssetLibrary::GameplayEffectAssetLibrary( std::string const& directory )
{
    std::filesystem::path path;
    if ( !DecodeEffectAssetPath( directory, path, m_directoryError ) ) return;
    std::error_code code;
    path = std::filesystem::absolute( path, code );
    if ( code )
    {
        m_directoryError = "Cannot resolve effect asset directory " + directory + ": " + code.message();
        return;
    }
    try
    {
        m_directory = path.lexically_normal().u8string();
    }
    catch ( std::system_error const& exception )
    {
        m_directoryError = "Cannot encode effect asset directory: " + std::string( exception.what() );
    }
}

//-----------------------------------------------------------------------------------------------
bool GameplayEffectAssetLibrary::ValidateAssetName( std::string const& assetName, std::string& error )
{
    if ( assetName.size() <= 3 || assetName.compare( 0, 3, "GE_" ) != 0 )
    {
        error = "Use GE_ followed by letters, numbers or underscores.";
        return false;
    }
    if ( assetName.size() > 255 - sizeof( ".xml" ) + 1 )
    {
        error = "The effect asset filename, including .xml, exceeds the Windows limit of 255 characters.";
        return false;
    }
    for ( std::size_t index = 3; index < assetName.size(); ++index )
    {
        char const character = assetName[index];
        if ( !( character >= 'A' && character <= 'Z' ) && !( character >= 'a' && character <= 'z' ) &&
             !( character >= '0' && character <= '9' ) && character != '_' )
        {
            error = "Use only ASCII letters, numbers or underscores after GE_.";
            return false;
        }
    }
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool GameplayEffectAssetLibrary::Index::BuildLookups( std::string& error )
{
    m_byId.clear();
    m_byEffectId.clear();
    std::sort( m_assets.begin(), m_assets.end(), CompareEffectAssetPaths );
    for ( std::size_t index = 0; index < m_assets.size(); ++index )
    {
        GameplayEffectAssetEntry const& entry = m_assets[index];
        auto const id = m_byId.emplace( entry.m_assetId, index );
        if ( !id.second )
        {
            error = "Duplicate effect asset UUID " + entry.m_assetId + " in " + m_assets[id.first->second].m_path + " and " + entry.m_path;
            return false;
        }
        auto const effectId = m_byEffectId.emplace( entry.m_effectId, index );
        if ( !effectId.second )
        {
            error = "Duplicate runtime effect ID " + entry.m_effectId + " in " + m_assets[effectId.first->second].m_path + " and " + entry.m_path;
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool GameplayEffectAssetLibrary::ReadIndex( Index& candidate, std::string& error ) const
try
{
    if ( !m_directoryError.empty() )
    {
        error = m_directoryError;
        return false;
    }
    std::filesystem::path const directory = std::filesystem::u8path( m_directory );
    if ( !ValidateEffectAssetDirectory( directory, error ) ) return false;
    std::error_code code;
    std::filesystem::directory_iterator iterator( directory, code );
    std::filesystem::directory_iterator const end;
    for ( ; !code && iterator != end; iterator.increment( code ) )
    {
        std::filesystem::path const& path = iterator->path();
        if ( !HasEffectXmlExtension( path ) ) continue;
        GameplayEffectAssetEntry entry;
        entry.m_path = path.u8string();
        DWORD const attributes = GetFileAttributesW( path.c_str() );
        if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
        {
            error = "Expected a regular effect asset file without symlinks: " + entry.m_path;
            return false;
        }
        if ( !DesignerXmlFile::Read( entry.m_path, entry.m_source, error ) || !ReadEffectAsset( entry, error ) )
        {
            error = entry.m_path + ": " + error;
            return false;
        }
        candidate.m_assets.push_back( std::move( entry ) );
    }
    if ( code )
    {
        error = "Cannot list effect asset directory " + m_directory + ": " + code.message();
        return false;
    }
    return candidate.BuildLookups( error );
}
catch ( std::system_error const& exception )
{
    error = "Cannot read effect asset directory " + m_directory + ": " + exception.what();
    return false;
}

//-----------------------------------------------------------------------------------------------
bool GameplayEffectAssetLibrary::Refresh( std::string& error )
{
    Index candidate;
    if ( !ReadIndex( candidate, error ) ) return false;
    m_index = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool GameplayEffectAssetLibrary::Create( std::string const& assetName, std::string const& definitionXml,
                                       std::string& createdAssetId, std::string& error )
try
{
    if ( !ValidateAssetName( assetName, error ) ) return false;
    Index candidate;
    if ( !ReadIndex( candidate, error ) ) return false;
    std::filesystem::path const fileName = std::filesystem::u8path( assetName + ".xml" );
    std::wstring const nativeName = fileName.native();
    for ( GameplayEffectAssetEntry const& existing : candidate.m_assets )
    {
        std::wstring const existingName = std::filesystem::u8path( existing.m_path ).filename().native();
        if ( CompareStringOrdinal( existingName.data(), static_cast< int >( existingName.size() ),
                                   nativeName.data(), static_cast< int >( nativeName.size() ), TRUE ) == CSTR_EQUAL )
        {
            error = "An effect asset already uses this filename: " + existing.m_path;
            return false;
        }
    }
    GameplayEffectAssetEntry entry;
    if ( !GenerateEffectAssetId( entry.m_assetId, error ) ) return false;
    entry.m_path = ( std::filesystem::u8path( m_directory ) / fileName ).u8string();
    entry.m_source = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<GameplayEffectAsset version=\"1\" id=\"" +
                     entry.m_assetId + "\" name=\"" + assetName + "\">\r\n    " + definitionXml + "\r\n</GameplayEffectAsset>\r\n";
    if ( !ReadEffectAsset( entry, error ) ) return false;
    std::string id = entry.m_assetId;
    candidate.m_assets.push_back( std::move( entry ) );
    if ( !candidate.BuildLookups( error ) ) return false;
    GameplayEffectAssetEntry const& created = candidate.m_assets[candidate.m_byId.at( id )];
    if ( !DesignerXmlFile::Create( created.m_path, created.m_source, error ) ) return false;
    m_index = std::move( candidate );
    createdAssetId.swap( id );
    error.clear();
    return true;
}
catch ( std::system_error const& exception )
{
    error = "Cannot create effect asset: " + std::string( exception.what() );
    return false;
}

//-----------------------------------------------------------------------------------------------
bool GameplayEffectAssetLibrary::SaveDefinition( GameplayEffectAssetEntry const& expected, std::string const& definitionXml,
                                                std::string& backupPath, std::string& error )
try
{
    GameplayEffectAssetEntry const* original = FindById( expected.m_assetId );
    if ( !original || !MatchesEffectAssetSnapshot( *original, expected ) )
    {
        error = "The expected effect asset snapshot is stale or unknown. Your draft is retained.";
        return false;
    }
    Index candidate;
    if ( !ReadIndex( candidate, error ) ) return false;
    auto const found = candidate.m_byId.find( expected.m_assetId );
    if ( found == candidate.m_byId.end() || !MatchesEffectAssetSnapshot( candidate.m_assets[found->second], expected ) )
    {
        error = "Effect asset changed, moved or was replaced outside this editor: " + expected.m_path;
        return false;
    }
    GameplayEffectAssetEntry& updated = candidate.m_assets[found->second];
    EffectDefinitionSpan span;
    if ( !FindEffectDefinitionSpan( updated.m_source, span ) )
    {
        error = "Cannot locate the selected effect definition. Your draft is retained.";
        return false;
    }
    updated.m_source.replace( span.m_begin, span.m_end - span.m_begin, definitionXml );
    if ( !ReadEffectAsset( updated, error ) ) return false;
    if ( updated.m_assetId != expected.m_assetId || updated.m_effectId != expected.m_effectId )
    {
        error = "Effect asset UUID and runtime effect ID are read-only.";
        return false;
    }
    if ( !candidate.BuildLookups( error ) ) return false;
    GameplayEffectAssetEntry const& saved = candidate.m_assets[candidate.m_byId.at( expected.m_assetId )];
    if ( !DesignerXmlFile::Save( expected.m_path, expected.m_source, saved.m_source, backupPath, error ) ) return false;
    m_index = std::move( candidate );
    error.clear();
    return true;
}
catch ( std::system_error const& exception )
{
    error = "Cannot save effect asset: " + std::string( exception.what() );
    return false;
}

//-----------------------------------------------------------------------------------------------
std::vector< GameplayEffectAssetEntry > const& GameplayEffectAssetLibrary::GetAssets() const
{
    return m_index.m_assets;
}

//-----------------------------------------------------------------------------------------------
GameplayEffectAssetEntry const* GameplayEffectAssetLibrary::FindById( std::string const& assetId ) const
{
    std::string normalized = assetId;
    for ( char& character : normalized )
    {
        if ( character >= 'A' && character <= 'F' ) character = static_cast< char >( character + ( 'a' - 'A' ) );
    }
    auto const found = m_index.m_byId.find( normalized );
    return found == m_index.m_byId.end() ? nullptr : &m_index.m_assets[found->second];
}

//-----------------------------------------------------------------------------------------------
GameplayEffectAssetEntry const* GameplayEffectAssetLibrary::FindByEffectId( std::string const& effectId ) const
{
    auto const found = m_index.m_byEffectId.find( effectId );
    return found == m_index.m_byEffectId.end() ? nullptr : &m_index.m_assets[found->second];
}

//-----------------------------------------------------------------------------------------------
std::string const& GameplayEffectAssetLibrary::GetDirectory() const
{
    return m_directory;
}
