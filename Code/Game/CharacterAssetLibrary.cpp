#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Game/CharacterAssetLibrary.hpp"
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

#pragma comment( lib, "shlwapi.lib" )
#pragma comment( lib, "xmllite.lib" )

using Microsoft::WRL::ComPtr;

struct CharacterDefinitionSpan
{
    std::size_t m_begin = 0;
    std::size_t m_end   = 0;
};

//-----------------------------------------------------------------------------------------------
static bool IsCanonicalCharacterAssetId( std::string const& id )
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
static bool ReadCharacterAttribute( IXmlReader* reader, wchar_t const* name, std::string& value )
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
static bool ValidateCharacterAssetXml( CharacterAssetEntry& entry, std::string& error )
{
    std::string const& source = entry.m_source;
    error = "Expected well-formed UTF-8 CharacterAsset XML.";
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

    bool        rootSeen    = false;
    int         depth       = 0;
    int         definitions = 0;
    XmlNodeType type        = XmlNodeType_None;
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
        if ( type == XmlNodeType_Element )
        {
            wchar_t const* name = nullptr;
            if ( FAILED( reader->GetQualifiedName( &name, nullptr ) ) )
            {
                return false;
            }
            if ( depth == 0 )
            {
                std::string version;
                if ( rootSeen || wcscmp( name, L"CharacterAsset" ) != 0 ||
                     !ReadCharacterAttribute( reader.Get(), L"version", version ) || version != "1" ||
                     !ReadCharacterAttribute( reader.Get(), L"id", entry.m_assetId ) || !IsCanonicalCharacterAssetId( entry.m_assetId ) ||
                     !ReadCharacterAttribute( reader.Get(), L"name", entry.m_name ) || entry.m_name.find_first_not_of( " \t\r\n" ) == std::string::npos )
                {
                    error = "Expected a CharacterAsset with version 1, a nonzero lowercase UUID and a nonblank name.";
                    return false;
                }
                rootSeen = true;
            }
            else if ( depth == 1 )
            {
                if ( ++definitions != 1 || wcscmp( name, L"CharacterDefinition" ) != 0 ||
                     !ReadCharacterAttribute( reader.Get(), L"id", entry.m_characterId ) || entry.m_characterId.find_first_not_of( " \t\r\n" ) == std::string::npos )
                {
                    error = "Expected exactly one direct CharacterDefinition with a nonblank runtime character ID.";
                    return false;
                }
            }
            if ( !reader->IsEmptyElement() )
            {
                ++depth;
            }
        }
        else if ( type == XmlNodeType_EndElement )
        {
            --depth;
        }
        else if ( depth < 2 && ( type == XmlNodeType_Text || type == XmlNodeType_CDATA ) )
        {
            wchar_t const* text   = nullptr;
            UINT           length = 0;
            if ( FAILED( reader->GetValue( &text, &length ) ) || std::wstring( text, length ).find_first_not_of( L" \t\r\n" ) != std::wstring::npos )
            {
                error = "Unexpected text outside the CharacterDefinition.";
                return false;
            }
        }
    }
    return result == S_FALSE && rootSeen && definitions == 1 && depth == 0;
}

//-----------------------------------------------------------------------------------------------
static std::size_t AfterCharacterTag( std::string const& source, std::size_t cursor )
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
static bool FindCharacterDefinitionSpan( std::string const& source, CharacterDefinitionSpan& span )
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
        end = AfterCharacterTag( source, cursor + 1 );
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
static bool ReadCharacterAsset( CharacterAssetEntry& entry, std::string& error )
{
    if ( !ValidateCharacterAssetXml( entry, error ) )
    {
        return false;
    }
    CharacterDefinitionSpan span;
    if ( !FindCharacterDefinitionSpan( entry.m_source, span ) )
    {
        error = "Cannot locate the CharacterDefinition source text.";
        return false;
    }
    entry.m_definitionXml = entry.m_source.substr( span.m_begin, span.m_end - span.m_begin );
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool DecodeCharacterAssetPath( std::string const& text, std::filesystem::path& path, std::string& error )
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
    error = "A character asset directory must be a nonempty UTF-8 path without null characters.";
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ValidateCharacterAssetDirectory( std::filesystem::path directory, std::string& error )
{
    for ( ;; )
    {
        DWORD const attributes = GetFileAttributesW( directory.c_str() );
        if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & FILE_ATTRIBUTE_DIRECTORY ) == 0 ||
             ( attributes & ( FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
        {
            error = "Expected an existing character asset directory without symlinks: " + directory.u8string();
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
static bool HasCharacterXmlExtension( std::filesystem::path const& path )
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
static bool CompareCharacterAssetPaths( CharacterAssetEntry const& first, CharacterAssetEntry const& second )
{
    return first.m_path < second.m_path;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesCharacterAssetSnapshot( CharacterAssetEntry const& first, CharacterAssetEntry const& second )
{
    return first.m_assetId == second.m_assetId && first.m_name == second.m_name &&
           first.m_characterId == second.m_characterId && first.m_path == second.m_path &&
           first.m_source == second.m_source && first.m_definitionXml == second.m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
CharacterAssetLibrary::CharacterAssetLibrary( std::string const& directory )
{
    std::filesystem::path path;
    if ( !DecodeCharacterAssetPath( directory, path, m_directoryError ) )
    {
        return;
    }
    std::error_code code;
    path = std::filesystem::absolute( path, code );
    if ( code )
    {
        m_directoryError = "Cannot resolve character asset directory " + directory + ": " + code.message();
        return;
    }
    try
    {
        m_directory = path.lexically_normal().u8string();
    }
    catch ( std::system_error const& exception )
    {
        m_directoryError = "Cannot encode character asset directory: " + std::string( exception.what() );
    }
}

//-----------------------------------------------------------------------------------------------
bool CharacterAssetLibrary::Index::BuildLookups( std::string& error )
{
    m_byId.clear();
    m_byCharacterId.clear();
    std::sort( m_assets.begin(), m_assets.end(), CompareCharacterAssetPaths );
    for ( std::size_t index = 0; index < m_assets.size(); ++index )
    {
        CharacterAssetEntry const& entry = m_assets[index];
        auto const id = m_byId.emplace( entry.m_assetId, index );
        if ( !id.second )
        {
            error = "Duplicate character asset UUID " + entry.m_assetId + " in " + m_assets[id.first->second].m_path + " and " + entry.m_path;
            return false;
        }
        auto const characterId = m_byCharacterId.emplace( entry.m_characterId, index );
        if ( !characterId.second )
        {
            error = "Duplicate runtime character ID " + entry.m_characterId + " in " + m_assets[characterId.first->second].m_path + " and " + entry.m_path;
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool CharacterAssetLibrary::ReadIndex( Index& candidate, std::string& error ) const
try
{
    if ( !m_directoryError.empty() )
    {
        error = m_directoryError;
        return false;
    }
    std::filesystem::path const directory = std::filesystem::u8path( m_directory );
    if ( !ValidateCharacterAssetDirectory( directory, error ) )
    {
        return false;
    }
    std::error_code code;
    std::filesystem::directory_iterator       iterator( directory, code );
    std::filesystem::directory_iterator const end;
    for ( ; !code && iterator != end; iterator.increment( code ) )
    {
        std::filesystem::path const& path = iterator->path();
        if ( !HasCharacterXmlExtension( path ) )
        {
            continue;
        }
        CharacterAssetEntry entry;
        entry.m_path = path.u8string();
        DWORD const attributes = GetFileAttributesW( path.c_str() );
        if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
        {
            error = "Expected a regular character asset file without symlinks: " + entry.m_path;
            return false;
        }
        if ( !DesignerXmlFile::Read( entry.m_path, entry.m_source, error ) || !ReadCharacterAsset( entry, error ) )
        {
            error = entry.m_path + ": " + error;
            return false;
        }
        candidate.m_assets.push_back( std::move( entry ) );
    }
    if ( code )
    {
        error = "Cannot list character asset directory " + m_directory + ": " + code.message();
        return false;
    }
    return candidate.BuildLookups( error );
}
catch ( std::system_error const& exception )
{
    error = "Cannot read character asset directory " + m_directory + ": " + exception.what();
    return false;
}

//-----------------------------------------------------------------------------------------------
bool CharacterAssetLibrary::Refresh( std::string& error )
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
bool CharacterAssetLibrary::SaveDefinition( CharacterAssetEntry const& expected, std::string const& definitionXml,
                                           std::string& backupPath, std::string& error )
try
{
    CharacterAssetEntry const* original = FindById( expected.m_assetId );
    if ( !original || !MatchesCharacterAssetSnapshot( *original, expected ) )
    {
        error = "The expected character asset snapshot is stale or unknown. Your draft is retained.";
        return false;
    }
    Index candidate;
    if ( !ReadIndex( candidate, error ) )
    {
        return false;
    }
    auto const found = candidate.m_byId.find( expected.m_assetId );
    if ( found == candidate.m_byId.end() || !MatchesCharacterAssetSnapshot( candidate.m_assets[found->second], expected ) )
    {
        error = "Character asset changed, moved or was replaced outside this editor: " + expected.m_path;
        return false;
    }
    CharacterAssetEntry&    updated = candidate.m_assets[found->second];
    CharacterDefinitionSpan span;
    if ( !FindCharacterDefinitionSpan( updated.m_source, span ) )
    {
        error = "Cannot locate the selected character definition. Your draft is retained.";
        return false;
    }
    updated.m_source.replace( span.m_begin, span.m_end - span.m_begin, definitionXml );
    if ( !ReadCharacterAsset( updated, error ) )
    {
        return false;
    }
    if ( updated.m_assetId != expected.m_assetId || updated.m_name != expected.m_name || updated.m_characterId != expected.m_characterId )
    {
        error = "Character asset UUID, name and runtime character ID are read-only.";
        return false;
    }
    if ( !candidate.BuildLookups( error ) )
    {
        return false;
    }
    CharacterAssetEntry const& saved = candidate.m_assets[candidate.m_byId.at( expected.m_assetId )];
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
    error = "Cannot save character asset: " + std::string( exception.what() );
    return false;
}

//-----------------------------------------------------------------------------------------------
std::vector< CharacterAssetEntry > const& CharacterAssetLibrary::GetAssets() const
{
    return m_index.m_assets;
}

//-----------------------------------------------------------------------------------------------
CharacterAssetEntry const* CharacterAssetLibrary::FindById( std::string const& assetId ) const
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
CharacterAssetEntry const* CharacterAssetLibrary::FindByCharacterId( std::string const& characterId ) const
{
    auto const found = m_index.m_byCharacterId.find( characterId );
    return found == m_index.m_byCharacterId.end() ? nullptr : &m_index.m_assets[found->second];
}

//-----------------------------------------------------------------------------------------------
std::string const& CharacterAssetLibrary::GetDirectory() const
{
    return m_directory;
}
