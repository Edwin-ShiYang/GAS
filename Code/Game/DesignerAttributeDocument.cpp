#include "Game/DesignerAttributeDocument.hpp"

#include "Game/DesignerXmlFile.hpp"
#include "Game/GameCommon.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>
#include <system_error>
#include <utility>

struct AttributeXmlTag
{
    std::string_view m_name;
    std::size_t      m_begin   = 0;
    std::size_t      m_end     = 0;
    bool             m_closing = false;
    bool             m_empty   = false;
};

struct AttributeSourceSpan
{
    std::size_t m_begin = 0;
    std::size_t m_end   = 0;
};

//-----------------------------------------------------------------------------------------------
static bool IsAttributeXmlSpace( char character )
{
    return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

//-----------------------------------------------------------------------------------------------
static bool ReadAttributeXmlTag( std::string const& source, std::size_t& cursor, AttributeXmlTag& tag )
{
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
            if ( end == std::string::npos ) return false;
            cursor = end + terminatorLength;
            continue;
        }

        tag = {};
        tag.m_begin   = cursor;
        tag.m_closing = source.compare( cursor, 2, "</" ) == 0;
        std::size_t nameBegin = cursor + ( tag.m_closing ? 2 : 1 );
        std::size_t nameEnd   = nameBegin;
        while ( nameEnd < source.size() && !IsAttributeXmlSpace( source[nameEnd] ) && source[nameEnd] != '/' && source[nameEnd] != '>' ) ++nameEnd;
        tag.m_name = std::string_view( source ).substr( nameBegin, nameEnd - nameBegin );

        end = nameEnd;
        while ( end < source.size() )
        {
            char const character = source[end++];
            if ( character == '>' )
            {
                tag.m_end   = end;
                tag.m_empty = end >= 2 && source[end - 2] == '/';
                cursor      = end;
                return true;
            }
            if ( character == '\'' || character == '"' )
            {
                end = source.find( character, end );
                if ( end == std::string::npos ) return false;
                ++end;
            }
        }
        return false;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAttributeValueSpan( std::string const& source, AttributeXmlTag const& tag, AttributeSourceSpan& span )
{
    std::size_t cursor = tag.m_begin + 1 + tag.m_name.size();
    while ( cursor < tag.m_end )
    {
        while ( cursor < tag.m_end && IsAttributeXmlSpace( source[cursor] ) ) ++cursor;
        if ( cursor >= tag.m_end || source[cursor] == '/' || source[cursor] == '>' ) break;

        std::size_t const nameBegin = cursor;
        while ( cursor < tag.m_end && !IsAttributeXmlSpace( source[cursor] ) && source[cursor] != '=' ) ++cursor;
        std::string_view const name = std::string_view( source ).substr( nameBegin, cursor - nameBegin );
        while ( cursor < tag.m_end && IsAttributeXmlSpace( source[cursor] ) ) ++cursor;
        if ( cursor >= tag.m_end || source[cursor++] != '=' ) return false;
        while ( cursor < tag.m_end && IsAttributeXmlSpace( source[cursor] ) ) ++cursor;
        if ( cursor >= tag.m_end || ( source[cursor] != '\'' && source[cursor] != '"' ) ) return false;

        char const quote = source[cursor++];
        std::size_t const begin = cursor;
        cursor = source.find( quote, cursor );
        if ( cursor == std::string::npos || cursor >= tag.m_end ) return false;
        if ( name == "value" )
        {
            span.m_begin = begin;
            span.m_end   = cursor;
            return true;
        }
        ++cursor;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAttributeSourceSpans( std::string const& source, std::vector< AttributeSourceSpan >& values,
                                      AttributeSourceSpan& definition, std::string& error )
{
    std::size_t                     cursor = 0;
    std::vector< std::string_view >  path;
    AttributeXmlTag                 tag;
    while ( ReadAttributeXmlTag( source, cursor, tag ) )
    {
        if ( tag.m_closing )
        {
            if ( path.empty() || path.back() != tag.m_name ) break;
            if ( path.size() == 2 && tag.m_name == "AbilitySystemComponentDefinition" ) definition.m_end = tag.m_end;
            path.pop_back();
            continue;
        }
        if ( path.size() == 1 && path[0] == "AbilitySystemComponentAsset" && tag.m_name == "AbilitySystemComponentDefinition" )
        {
            definition.m_begin = tag.m_begin;
            if ( tag.m_empty ) definition.m_end = tag.m_end;
        }
        if ( path.size() == 3 && path[0] == "AbilitySystemComponentAsset" &&
             path[1] == "AbilitySystemComponentDefinition" && path[2] == "AttributeSet" && tag.m_name == "Attribute" )
        {
            AttributeSourceSpan value;
            if ( !ReadAttributeValueSpan( source, tag, value ) ) break;
            values.push_back( value );
        }
        if ( !tag.m_empty ) path.push_back( tag.m_name );
    }
    if ( !path.empty() || definition.m_end <= definition.m_begin )
    {
        error = "Cannot locate the original attribute value text. Your draft is retained.";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadCharacterAscName( CharacterAssetEntry const& entry, std::string& ascName, std::string& error )
{
    tinyxml2::XMLDocument document;
    if ( document.Parse( entry.m_definitionXml.data(), entry.m_definitionXml.size() ) != tinyxml2::XML_SUCCESS )
    {
        error = "Cannot read character attribute reference: " + entry.m_path;
        return false;
    }
    tinyxml2::XMLElement const* definition = document.RootElement();
    char const* asc = definition ? definition->Attribute( "asc" ) : nullptr;
    if ( !asc || std::string_view( asc ).find_first_not_of( " \t\r\n" ) == std::string_view::npos )
    {
        error = "Character has no attribute configuration reference: " + entry.m_characterId;
        return false;
    }
    ascName = asc;
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ParseInitialAttributeValue( char const* text, float& value )
{
    if ( !text ) return false;
    std::string_view const number = text;
    char const* begin = number.data();
    char const* end   = begin + number.size();
    if ( begin == end ) return false;
    if ( *begin == '+' )
    {
        ++begin;
        if ( begin == end || *begin == '+' || *begin == '-' ) return false;
    }
    float candidate = 0.f;
    auto const result = std::from_chars( begin, end, candidate );
    if ( result.ec != std::errc() || result.ptr != end || !std::isfinite( candidate ) ) return false;
    value = candidate;
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesAttributeCharacterSource( CharacterAssetEntry const& actual, CharacterAssetEntry const& expected )
{
    return actual.m_assetId         == expected.m_assetId &&
           actual.m_name            == expected.m_name &&
           actual.m_characterId     == expected.m_characterId &&
           actual.m_path            == expected.m_path &&
           actual.m_source          == expected.m_source &&
           actual.m_definitionXml   == expected.m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesInitialAttributeSource( AbilitySystemComponentAssetEntry const& actual, AbilitySystemComponentAssetEntry const& expected )
{
    return actual.m_assetId         == expected.m_assetId &&
           actual.m_name            == expected.m_name &&
           actual.m_definitionName  == expected.m_definitionName &&
           actual.m_path            == expected.m_path &&
           actual.m_source          == expected.m_source &&
           actual.m_definitionXml   == expected.m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
DesignerAttributeDocument::DesignerAttributeDocument( std::string const& characterDirectory, std::string const& attributeDirectory )
    : m_characterAssets( characterDirectory.empty() ? g_gameConfigBlackboard.GetValue( "characterAssets", CharacterAssetLibrary::DIRECTORY ) : characterDirectory )
    , m_attributeAssets( attributeDirectory.empty() ? g_gameConfigBlackboard.GetValue( "abilitySystemComponentAssets", AbilitySystemComponentAssetLibrary::DIRECTORY ) : attributeDirectory )
{
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::ReadRoles( std::string& error )
{
    m_roles.clear();
    m_roleSources.clear();
    for ( CharacterAssetEntry const& entry : m_characterAssets.GetAssets() )
    {
        DesignerAttributeRole role;
        role.m_characterId = entry.m_characterId;
        if ( !ReadCharacterAscName( entry, role.m_ascName, error ) ) return false;
        if ( !m_attributeAssets.FindByDefinitionName( role.m_ascName ) )
        {
            error = "Cannot find attribute configuration " + role.m_ascName + " for " + role.m_characterId;
            return false;
        }
        m_roles.push_back( std::move( role ) );
        m_roleSources.push_back( entry );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::Load( std::string& error )
{
    DesignerAttributeDocument candidate = *this;
    std::string const selectedId = HasSelection() ? m_roleSources[m_selected].m_assetId : "";
    if ( !candidate.m_characterAssets.Refresh( error ) || !candidate.m_attributeAssets.Refresh( error ) || !candidate.ReadRoles( error ) ) return false;
    candidate.m_selected = -1;
    candidate.m_values.clear();
    candidate.m_valueSpans.clear();
    candidate.m_sharedCharacters.clear();
    candidate.m_selectedAsset = {};
    candidate.m_backupPath.clear();
    int selected = candidate.m_roles.empty() ? -1 : 0;
    for ( int index = 0; index < static_cast< int >( candidate.m_roleSources.size() ); ++index )
    {
        if ( candidate.m_roleSources[index].m_assetId == selectedId ) selected = index;
    }
    if ( selected >= 0 && !candidate.ReadSelection( selected, error ) ) return false;
    *this = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::ReadSelection( int index, std::string& error )
{
    if ( index < 0 || index >= static_cast< int >( m_roles.size() ) )
    {
        error = "Choose an available character.";
        return false;
    }
    AbilitySystemComponentAssetEntry const* asset = m_attributeAssets.FindByDefinitionName( m_roles[index].m_ascName );
    if ( !asset )
    {
        error = "The selected character's attribute configuration is unavailable.";
        return false;
    }
    m_selected      = index;
    m_selectedAsset = *asset;
    m_backupPath.clear();
    if ( !ReadValues( error ) ) return false;
    ReadSharedCharacters( m_characterAssets );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::Select( int index, std::string& error )
{
    if ( index == m_selected && HasSelection() )
    {
        error.clear();
        return true;
    }
    DesignerAttributeDocument candidate = *this;
    if ( !candidate.ReadSelection( index, error ) ) return false;
    *this = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::ReadValues( std::string& error )
{
    tinyxml2::XMLDocument document;
    if ( document.Parse( m_selectedAsset.m_source.data(), m_selectedAsset.m_source.size() ) != tinyxml2::XML_SUCCESS )
    {
        error = "Cannot read initial attribute values.";
        return false;
    }
    auto const* root       = document.RootElement();
    auto const* definition = root ? root->FirstChildElement( "AbilitySystemComponentDefinition" ) : nullptr;
    auto const* attributes = definition ? definition->FirstChildElement( "AttributeSet" ) : nullptr;
    if ( !definition )
    {
        error = "The selected asset has no attribute definition.";
        return false;
    }
    m_values.clear();
    m_valueSpans.clear();
    for ( auto const* field = attributes ? attributes->FirstChildElement( "Attribute" ) : nullptr; field; field = field->NextSiblingElement( "Attribute" ) )
    {
        DesignerAttributeValue value;
        char const* name = field->Attribute( "name" );
        if ( !name || !ParseInitialAttributeValue( field->Attribute( "value" ), value.m_savedValue ) )
        {
            error = "The attribute configuration contains an invalid initial value.";
            return false;
        }
        value.m_name  = name;
        value.m_value = value.m_savedValue;
        m_values.push_back( std::move( value ) );
    }
    std::vector< AttributeSourceSpan > spans;
    AttributeSourceSpan definitionSpan;
    if ( !ReadAttributeSourceSpans( m_selectedAsset.m_source, spans, definitionSpan, error ) || spans.size() != m_values.size() )
    {
        error = "Initial values do not match their original source text.";
        return false;
    }
    for ( AttributeSourceSpan const& span : spans ) m_valueSpans.push_back( { span.m_begin, span.m_end } );
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::SetValue( int index, float value, std::string& error )
{
    if ( !HasSelection() || index < 0 || index >= static_cast< int >( m_values.size() ) || !std::isfinite( value ) )
    {
        error = "An initial attribute value must be a complete finite number.";
        return false;
    }
    m_values[index].m_value = value;
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributeDocument::ResetValue( int index )
{
    if ( index >= 0 && index < static_cast< int >( m_values.size() ) ) m_values[index].m_value = m_values[index].m_savedValue;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributeDocument::Discard()
{
    for ( DesignerAttributeValue& value : m_values ) value.m_value = value.m_savedValue;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::BuildPreviewXml( std::string& preview, std::string& error ) const
{
    if ( !HasSelection() || m_values.size() != m_valueSpans.size() )
    {
        error = "Choose a character with an available attribute configuration.";
        return false;
    }
    std::string candidate = m_selectedAsset.m_source;
    for ( std::size_t index = m_values.size(); index > 0; --index )
    {
        DesignerAttributeValue const& value = m_values[index - 1];
        if ( value.m_value == value.m_savedValue ) continue;
        if ( !std::isfinite( value.m_value ) )
        {
            error = "An initial attribute value must be a complete finite number.";
            return false;
        }
        char buffer[64] = {};
        auto const result = std::to_chars( buffer, buffer + sizeof( buffer ), value.m_value );
        if ( result.ec != std::errc() )
        {
            error = "Cannot serialize the initial attribute value.";
            return false;
        }
        ValueSpan const& span = m_valueSpans[index - 1];
        candidate.replace( span.m_begin, span.m_end - span.m_begin, buffer, static_cast< std::size_t >( result.ptr - buffer ) );
    }
    preview = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::VerifyCharacterSource( CharacterAssetLibrary const& current, std::string& error ) const
{
    CharacterAssetEntry const& expected = m_roleSources[m_selected];
    CharacterAssetEntry const* actual   = current.FindById( expected.m_assetId );
    if ( !actual || !MatchesAttributeCharacterSource( *actual, expected ) )
    {
        error = "The selected character asset changed, moved or was replaced. Reload XML before saving; your draft is retained.";
        return false;
    }
    std::string ascName;
    if ( !ReadCharacterAscName( *actual, ascName, error ) ) return false;
    if ( ascName != m_selectedAsset.m_definitionName )
    {
        error = "The selected character now references a different attribute configuration. Your draft is retained.";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerAttributeDocument::ReadSharedCharacters( CharacterAssetLibrary const& current )
{
    m_sharedCharacters.clear();
    for ( CharacterAssetEntry const& entry : current.GetAssets() )
    {
        std::string ascName;
        std::string ignored;
        if ( ReadCharacterAscName( entry, ascName, ignored ) && ascName == m_selectedAsset.m_definitionName ) m_sharedCharacters.push_back( entry.m_characterId );
    }
    std::sort( m_sharedCharacters.begin(), m_sharedCharacters.end() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::VerifyRoleCatalog( CharacterAssetLibrary const& current, std::string& error ) const
{
    if ( current.GetAssets().size() != m_roleSources.size() )
    {
        error = "The character catalog changed. Reload XML to review attribute sharing before saving; your draft is retained.";
        return false;
    }
    for ( std::size_t index = 0; index < m_roleSources.size(); ++index )
    {
        CharacterAssetEntry const& expected = m_roleSources[index];
        CharacterAssetEntry const* actual   = current.FindById( expected.m_assetId );
        std::string ascName;
        if ( !actual || actual->m_characterId != expected.m_characterId || actual->m_name != expected.m_name ||
             !ReadCharacterAscName( *actual, ascName, error ) || ascName != m_roles[index].m_ascName )
        {
            error = "Character identity or attribute sharing changed for " + expected.m_characterId +
                    ". Reload XML to review the current references before saving; your draft is retained.";
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::Save( std::string& error )
{
    std::string serialized;
    if ( !BuildPreviewXml( serialized, error ) ) return false;
    DesignerAttributeDocument candidate = *this;
    if ( !candidate.m_characterAssets.Refresh( error ) ||
         !VerifyCharacterSource( candidate.m_characterAssets, error ) ||
         !VerifyRoleCatalog( candidate.m_characterAssets, error ) ||
         !candidate.m_attributeAssets.Refresh( error ) ) return false;
    AbilitySystemComponentAssetEntry const* current = candidate.m_attributeAssets.FindById( m_selectedAsset.m_assetId );
    if ( !current || !MatchesInitialAttributeSource( *current, m_selectedAsset ) )
    {
        error = "The attribute asset changed, moved or was replaced. Reload XML before saving; your draft is retained.";
        return false;
    }
    std::string const selectedRoleId = m_roleSources[m_selected].m_assetId;
    if ( !candidate.ReadRoles( error ) ) return false;
    for ( int index = 0; index < static_cast< int >( candidate.m_roleSources.size() ); ++index )
    {
        if ( candidate.m_roleSources[index].m_assetId == selectedRoleId ) candidate.m_selected = index;
    }
    if ( !IsModified() )
    {
        candidate.ReadSharedCharacters( candidate.m_characterAssets );
        *this = std::move( candidate );
        error.clear();
        return true;
    }
    candidate.m_selectedAsset.m_source = std::move( serialized );
    std::vector< AttributeSourceSpan > spans;
    AttributeSourceSpan definition;
    if ( !ReadAttributeSourceSpans( candidate.m_selectedAsset.m_source, spans, definition, error ) ) return false;
    candidate.m_selectedAsset.m_definitionXml = candidate.m_selectedAsset.m_source.substr( definition.m_begin, definition.m_end - definition.m_begin );
    if ( !candidate.ReadValues( error ) ) return false;
    candidate.ReadSharedCharacters( candidate.m_characterAssets );
    if ( !candidate.m_attributeAssets.SaveDefinition( m_selectedAsset, candidate.m_selectedAsset.m_definitionXml, candidate.m_backupPath, error ) ) return false;
    *this = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::HasSelection() const
{
    return m_selected >= 0 && m_selected < static_cast< int >( m_roles.size() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::IsModified() const
{
    return GetChangeCount() != 0;
}

//-----------------------------------------------------------------------------------------------
int DesignerAttributeDocument::GetChangeCount() const
{
    int changes = 0;
    for ( DesignerAttributeValue const& value : m_values )
    {
        if ( value.m_value != value.m_savedValue ) ++changes;
    }
    return changes;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::TryGetLoadedValue( int index, float& value ) const
{
    if ( !HasSelection() || index < 0 || index >= static_cast< int >( m_values.size() ) ) return false;
    AbilitySystemComponentDefinition const* loaded = nullptr;
    for ( AbilitySystemComponentDefinition const* definition : AbilitySystemComponentDefinition::s_definitions )
    {
        if ( definition && definition->m_name == m_selectedAsset.m_definitionName )
        {
            if ( loaded ) return false;
            loaded = definition;
        }
    }
    if ( !loaded ) return false;
    auto const found = loaded->m_initialAttributeValues.find( GameplayAttribute( m_values[index].m_name ) );
    if ( found == loaded->m_initialAttributeValues.end() || !std::isfinite( found->second ) ) return false;
    value = found->second;
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerAttributeDocument::RequiresRestart() const
{
    for ( int index = 0; index < static_cast< int >( m_values.size() ); ++index )
    {
        float loaded = 0.f;
        if ( TryGetLoadedValue( index, loaded ) && loaded != m_values[index].m_savedValue ) return true;
    }
    return false;
}

//-----------------------------------------------------------------------------------------------
int DesignerAttributeDocument::GetSelectedIndex() const
{
    return m_selected;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerAttributeRole > const& DesignerAttributeDocument::GetRoles() const
{
    return m_roles;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerAttributeValue > const& DesignerAttributeDocument::GetValues() const
{
    return m_values;
}

//-----------------------------------------------------------------------------------------------
std::vector< std::string > const& DesignerAttributeDocument::GetSharedCharacters() const
{
    return m_sharedCharacters;
}

//-----------------------------------------------------------------------------------------------
AbilitySystemComponentAssetEntry const* DesignerAttributeDocument::GetSelectedAsset() const
{
    return HasSelection() ? &m_selectedAsset : nullptr;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerAttributeDocument::GetBackupPath() const
{
    return m_backupPath;
}
