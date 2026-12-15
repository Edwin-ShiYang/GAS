#include "Game/DesignerCharacterDocument.hpp"

#include "Game/CharacterDefinition.hpp"
#include "Game/GameCommon.hpp"

#include "Engine/AbilitySystem/AbilitySystemComponentDefinition.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <charconv>
#include <cmath>
#include <string_view>
#include <system_error>
#include <utility>

struct CharacterAuthoringXmlTag
{
    std::string_view m_name;
    std::size_t      m_begin   = 0;
    std::size_t      m_end     = 0;
    bool             m_closing = false;
    bool             m_empty   = false;
};

struct CharacterAuthoringSourceSpan
{
    std::size_t m_begin = 0;
    std::size_t m_end   = 0;
};

//-----------------------------------------------------------------------------------------------
static bool IsCharacterAuthoringSpace( char character )
{
    return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

//-----------------------------------------------------------------------------------------------
static bool IsNonblankCharacterText( char const* text )
{
    return text && std::string_view( text ).find_first_not_of( " \t\r\n" ) != std::string_view::npos;
}

//-----------------------------------------------------------------------------------------------
static bool ReadCharacterAuthoringTag( std::string const& source, std::size_t& cursor, CharacterAuthoringXmlTag& tag )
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
        if ( source.compare( cursor, 2, "<!" ) == 0 ) return false;

        tag = {};
        tag.m_begin   = cursor;
        tag.m_closing = source.compare( cursor, 2, "</" ) == 0;
        std::size_t const nameBegin = cursor + ( tag.m_closing ? 2 : 1 );
        std::size_t       nameEnd   = nameBegin;
        while ( nameEnd < source.size() && !IsCharacterAuthoringSpace( source[nameEnd] ) && source[nameEnd] != '/' && source[nameEnd] != '>' ) ++nameEnd;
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
static bool ReadCharacterAscValueSpan( std::string const& source, CharacterAuthoringXmlTag const& tag,
                                       CharacterAuthoringSourceSpan& span )
{
    std::size_t cursor = tag.m_begin + 1 + tag.m_name.size();
    while ( cursor < tag.m_end )
    {
        while ( cursor < tag.m_end && IsCharacterAuthoringSpace( source[cursor] ) ) ++cursor;
        if ( cursor >= tag.m_end || source[cursor] == '/' || source[cursor] == '>' ) break;

        std::size_t const nameBegin = cursor;
        while ( cursor < tag.m_end && !IsCharacterAuthoringSpace( source[cursor] ) && source[cursor] != '=' ) ++cursor;
        std::string_view const name = std::string_view( source ).substr( nameBegin, cursor - nameBegin );
        while ( cursor < tag.m_end && IsCharacterAuthoringSpace( source[cursor] ) ) ++cursor;
        if ( cursor >= tag.m_end || source[cursor++] != '=' ) return false;
        while ( cursor < tag.m_end && IsCharacterAuthoringSpace( source[cursor] ) ) ++cursor;
        if ( cursor >= tag.m_end || ( source[cursor] != '\'' && source[cursor] != '"' ) ) return false;

        char const        quote = source[cursor++];
        std::size_t const begin = cursor;
        cursor = source.find( quote, cursor );
        if ( cursor == std::string::npos || cursor >= tag.m_end ) return false;
        if ( name == "asc" )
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
static bool ReadCharacterAuthoringSpans( std::string const& source, CharacterAuthoringSourceSpan& definition,
                                         CharacterAuthoringSourceSpan& asc, std::string& error )
{
    std::size_t                    cursor = 0;
    std::vector< std::string_view > path;
    CharacterAuthoringXmlTag        tag;
    bool                           found = false;
    while ( ReadCharacterAuthoringTag( source, cursor, tag ) )
    {
        if ( tag.m_closing )
        {
            if ( path.empty() || path.back() != tag.m_name ) break;
            if ( path.size() == 2 && path[0] == "CharacterAsset" && tag.m_name == "CharacterDefinition" ) definition.m_end = tag.m_end;
            path.pop_back();
            continue;
        }
        if ( path.size() == 1 && path[0] == "CharacterAsset" && tag.m_name == "CharacterDefinition" )
        {
            if ( found || !ReadCharacterAscValueSpan( source, tag, asc ) ) break;
            found = true;
            definition.m_begin = tag.m_begin;
            if ( tag.m_empty ) definition.m_end = tag.m_end;
        }
        if ( !tag.m_empty ) path.push_back( tag.m_name );
    }
    if ( !found || !path.empty() || definition.m_end <= definition.m_begin || asc.m_end <= asc.m_begin )
    {
        error = "Cannot locate the original character ASC reference. Your draft is retained.";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadCharacterAuthoringEntry( CharacterAssetEntry const& source, DesignerCharacterEntry& entry,
                                         std::string& ascName, std::string& error )
{
    tinyxml2::XMLDocument document;
    if ( document.Parse( source.m_definitionXml.data(), source.m_definitionXml.size() ) != tinyxml2::XML_SUCCESS )
    {
        error = "The runtime XML reader cannot read character asset " + source.m_path;
        return false;
    }
    auto const* definition = document.RootElement();
    if ( !definition || std::string_view( definition->Name() ) != "CharacterDefinition" || definition->NextSiblingElement() )
    {
        error = "Expected exactly one direct CharacterDefinition in " + source.m_path;
        return false;
    }
    char const* id             = definition->Attribute( "id" );
    char const* skeletalMesh   = definition->Attribute( "skeletalMesh" );
    char const* animationSet   = definition->Attribute( "animationSet" );
    char const* animationGraph = definition->Attribute( "animationGraph" );
    char const* asc            = definition->Attribute( "asc" );
    if ( !IsNonblankCharacterText( id ) || source.m_characterId != id )
    {
        error = "The character runtime ID disagrees between the asset and runtime XML readers: " + source.m_path;
        return false;
    }
    if ( !IsNonblankCharacterText( skeletalMesh ) || !IsNonblankCharacterText( animationSet ) ||
         !IsNonblankCharacterText( animationGraph ) || !IsNonblankCharacterText( asc ) )
    {
        error = "Character " + source.m_characterId + " requires nonblank model, animation set, animation graph and ASC references.";
        return false;
    }
    entry.m_assetId        = source.m_assetId;
    entry.m_characterId    = id;
    entry.m_skeletalMesh   = skeletalMesh;
    entry.m_animationSet   = animationSet;
    entry.m_animationGraph = animationGraph;
    ascName = asc;
    return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadCharacterProfileNumber( char const* text, float& value )
{
    if ( !text ) return false;
    std::string_view const number = text;
    char const*             begin = number.data();
    char const* const       end   = begin + number.size();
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
static bool ReadCharacterAuthoringProfile( AbilitySystemComponentAssetEntry const& source, DesignerCharacterProfile& profile,
                                           std::string& error )
{
    tinyxml2::XMLDocument document;
    if ( document.Parse( source.m_source.data(), source.m_source.size() ) != tinyxml2::XML_SUCCESS )
    {
        error = "The runtime XML reader cannot read ASC profile " + source.m_path;
        return false;
    }
    auto const* root       = document.RootElement();
    auto const* definition = root ? root->FirstChildElement( "AbilitySystemComponentDefinition" ) : nullptr;
    char const* name       = definition ? definition->Attribute( "name" ) : nullptr;
    if ( !IsNonblankCharacterText( name ) || source.m_definitionName != name )
    {
        error = "The ASC profile runtime name is unavailable: " + source.m_path;
        return false;
    }
    profile.m_assetId        = source.m_assetId;
    profile.m_name           = source.m_name;
    profile.m_definitionName = source.m_definitionName;
    profile.m_path           = source.m_path;
    auto const* attributes = definition->FirstChildElement( "AttributeSet" );
    for ( auto const* field = attributes ? attributes->FirstChildElement( "Attribute" ) : nullptr; field; field = field->NextSiblingElement( "Attribute" ) )
    {
        DesignerCharacterAttribute attribute;
        if ( !IsNonblankCharacterText( field->Attribute( "name" ) ) || !ReadCharacterProfileNumber( field->Attribute( "value" ), attribute.m_value ) )
        {
            error = "The ASC profile contains an invalid authored attribute: " + source.m_path;
            return false;
        }
        attribute.m_name = field->Attribute( "name" );
        profile.m_attributes.push_back( std::move( attribute ) );
    }
    auto const* grants = definition->FirstChildElement( "GrantedAbilities" );
    for ( auto const* grant = grants ? grants->FirstChildElement( "GrantedAbility" ) : nullptr; grant; grant = grant->NextSiblingElement( "GrantedAbility" ) )
    {
        char const* tag = grant->Attribute( "tag" );
        if ( !IsNonblankCharacterText( tag ) )
        {
            error = "The ASC profile contains an invalid granted ability: " + source.m_path;
            return false;
        }
        profile.m_grantedAbilities.emplace_back( tag );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
static std::string EscapeCharacterAscReference( std::string const& name )
{
    std::string escaped;
    for ( char const character : name )
    {
        switch ( character )
        {
        case '&':  escaped += "&amp;";  break;
        case '<':  escaped += "&lt;";   break;
        case '>':  escaped += "&gt;";   break;
        case '\'': escaped += "&apos;"; break;
        case '"':  escaped += "&quot;"; break;
        case '\t': escaped += "&#9;";   break;
        case '\n': escaped += "&#10;";  break;
        case '\r': escaped += "&#13;";  break;
        default:   escaped += character; break;
        }
    }
    return escaped;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesCharacterAuthoringSource( CharacterAssetEntry const& actual, CharacterAssetEntry const& expected )
{
    return actual.m_assetId       == expected.m_assetId &&
           actual.m_name          == expected.m_name &&
           actual.m_characterId   == expected.m_characterId &&
           actual.m_path          == expected.m_path &&
           actual.m_source        == expected.m_source &&
           actual.m_definitionXml == expected.m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
static bool MatchesCharacterProfileSource( AbilitySystemComponentAssetEntry const& actual, AbilitySystemComponentAssetEntry const& expected )
{
    return actual.m_assetId        == expected.m_assetId &&
           actual.m_name           == expected.m_name &&
           actual.m_definitionName == expected.m_definitionName &&
           actual.m_path           == expected.m_path &&
           actual.m_source         == expected.m_source &&
           actual.m_definitionXml  == expected.m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
DesignerCharacterDocument::DesignerCharacterDocument( std::string const& characterDirectory, std::string const& ascDirectory )
    : m_characterAssets( characterDirectory.empty() ? g_gameConfigBlackboard.GetValue( "characterAssets", CharacterAssetLibrary::DIRECTORY ) : characterDirectory )
    , m_ascAssets( ascDirectory.empty() ? g_gameConfigBlackboard.GetValue( "abilitySystemComponentAssets", AbilitySystemComponentAssetLibrary::DIRECTORY ) : ascDirectory )
{
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::ReadCatalog( std::string& error )
{
    m_profiles.clear();
    m_characters.clear();
    m_characterSources.clear();
    for ( AbilitySystemComponentAssetEntry const& source : m_ascAssets.GetAssets() )
    {
        DesignerCharacterProfile profile;
        if ( !ReadCharacterAuthoringProfile( source, profile, error ) ) return false;
        m_profiles.push_back( std::move( profile ) );
    }
    for ( CharacterAssetEntry const& source : m_characterAssets.GetAssets() )
    {
        DesignerCharacterEntry entry;
        std::string ascName;
        if ( !ReadCharacterAuthoringEntry( source, entry, ascName, error ) ) return false;
        AbilitySystemComponentAssetEntry const* profile = m_ascAssets.FindByDefinitionName( ascName );
        if ( !profile )
        {
            error = "Cannot find ASC profile " + ascName + " for character " + entry.m_characterId;
            return false;
        }
        entry.m_savedAscAssetId = profile->m_assetId;
        m_characters.push_back( std::move( entry ) );
        m_characterSources.push_back( source );
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::Load( std::string& error )
{
    DesignerCharacterDocument candidate = *this;
    std::string const selectedId = HasSelection() ? m_selectedSource.m_assetId : "";
    if ( !candidate.m_characterAssets.Refresh( error ) || !candidate.m_ascAssets.Refresh( error ) || !candidate.ReadCatalog( error ) ) return false;
    candidate.m_selected        = -1;
    candidate.m_selectedSource  = {};
    candidate.m_targetASCSource = {};
    candidate.m_draftASCId.clear();
    candidate.m_backupPath.clear();
    candidate.m_ascValueBegin = 0;
    candidate.m_ascValueEnd   = 0;
    int selected = candidate.m_characters.empty() ? -1 : 0;
    for ( int index = 0; index < static_cast< int >( candidate.m_characterSources.size() ); ++index )
    {
        if ( candidate.m_characterSources[index].m_assetId == selectedId ) selected = index;
    }
    if ( selected >= 0 && !candidate.ReadSelection( selected, error ) ) return false;
    *this = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::ReadSelection( int index, std::string& error )
{
    if ( index < 0 || index >= static_cast< int >( m_characters.size() ) )
    {
        error = "Choose an available character.";
        return false;
    }
    AbilitySystemComponentAssetEntry const* profile = m_ascAssets.FindById( m_characters[index].m_savedAscAssetId );
    if ( !profile )
    {
        error = "The selected character's ASC profile is unavailable.";
        return false;
    }
    CharacterAuthoringSourceSpan definition;
    CharacterAuthoringSourceSpan asc;
    if ( !ReadCharacterAuthoringSpans( m_characterSources[index].m_source, definition, asc, error ) ) return false;
    m_selected        = index;
    m_selectedSource  = m_characterSources[index];
    m_targetASCSource = *profile;
    m_draftASCId      = profile->m_assetId;
    m_ascValueBegin   = asc.m_begin;
    m_ascValueEnd     = asc.m_end;
    m_backupPath.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::Select( int index, std::string& error )
{
    if ( index == m_selected && HasSelection() )
    {
        error.clear();
        return true;
    }
    DesignerCharacterDocument candidate = *this;
    if ( !candidate.ReadSelection( index, error ) ) return false;
    *this = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::SetASC( std::string const& assetId, std::string& error )
{
    AbilitySystemComponentAssetEntry const* profile = m_ascAssets.FindById( assetId );
    if ( !HasSelection() || !profile || !FindProfile( profile->m_assetId ) )
    {
        error = "Choose an available ASC profile by its asset UUID.";
        return false;
    }
    AbilitySystemComponentAssetEntry source = *profile;
    std::string id = profile->m_assetId;
    m_targetASCSource = std::move( source );
    m_draftASCId      = std::move( id );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterDocument::ResetASC()
{
    if ( !HasSelection() ) return;
    std::string ignored;
    SetASC( m_characters[m_selected].m_savedAscAssetId, ignored );
}

//-----------------------------------------------------------------------------------------------
void DesignerCharacterDocument::Discard()
{
    ResetASC();
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::BuildPreviewXml( std::string& preview, std::string& error ) const
{
    DesignerCharacterProfile const* profile = GetDraftProfile();
    if ( !HasSelection() || !profile || profile->m_assetId != m_targetASCSource.m_assetId ||
         m_ascValueEnd <= m_ascValueBegin || m_ascValueEnd > m_selectedSource.m_source.size() )
    {
        error = "Choose a character with an available ASC profile.";
        return false;
    }
    std::string candidate = m_selectedSource.m_source;
    if ( IsModified() )
    {
        candidate.replace( m_ascValueBegin, m_ascValueEnd - m_ascValueBegin, EscapeCharacterAscReference( profile->m_definitionName ) );
    }
    CharacterAuthoringSourceSpan definition;
    CharacterAuthoringSourceSpan asc;
    if ( !ReadCharacterAuthoringSpans( candidate, definition, asc, error ) ) return false;
    CharacterAssetEntry source = m_selectedSource;
    source.m_source        = candidate;
    source.m_definitionXml = candidate.substr( definition.m_begin, definition.m_end - definition.m_begin );
    DesignerCharacterEntry entry;
    std::string ascName;
    if ( !ReadCharacterAuthoringEntry( source, entry, ascName, error ) ) return false;
    DesignerCharacterEntry const& original = m_characters[m_selected];
    if ( ascName != profile->m_definitionName || entry.m_assetId != original.m_assetId || entry.m_characterId != original.m_characterId ||
         entry.m_skeletalMesh != original.m_skeletalMesh || entry.m_animationSet != original.m_animationSet ||
         entry.m_animationGraph != original.m_animationGraph )
    {
        error = "The character preview does not preserve its identity and read-only references. Your draft is retained.";
        return false;
    }
    preview = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::VerifySources( CharacterAssetLibrary const& characters, AbilitySystemComponentAssetLibrary const& profiles,
                                               std::string& error ) const
{
    CharacterAssetEntry const* character = characters.FindById( m_selectedSource.m_assetId );
    if ( !character || !MatchesCharacterAuthoringSource( *character, m_selectedSource ) )
    {
        error = "The selected character asset changed, moved or was replaced. Reload XML before saving; your draft is retained.";
        return false;
    }
    AbilitySystemComponentAssetEntry const* profile = profiles.FindById( m_targetASCSource.m_assetId );
    if ( !profile || !MatchesCharacterProfileSource( *profile, m_targetASCSource ) )
    {
        error = "The selected ASC profile changed, moved or was replaced. Reload XML before saving; your draft is retained.";
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::Save( std::string& error )
{
    std::string serialized;
    if ( !BuildPreviewXml( serialized, error ) ) return false;
    DesignerCharacterDocument candidate = *this;
    if ( !candidate.m_characterAssets.Refresh( error ) || !candidate.m_ascAssets.Refresh( error ) ||
         !VerifySources( candidate.m_characterAssets, candidate.m_ascAssets, error ) || !candidate.ReadCatalog( error ) ) return false;
    int selected = -1;
    for ( int index = 0; index < static_cast< int >( candidate.m_characterSources.size() ); ++index )
    {
        if ( candidate.m_characterSources[index].m_assetId == m_selectedSource.m_assetId ) selected = index;
    }
    if ( !candidate.ReadSelection( selected, error ) || !candidate.SetASC( m_draftASCId, error ) ) return false;
    candidate.m_backupPath = m_backupPath;
    if ( !IsModified() )
    {
        *this = std::move( candidate );
        error.clear();
        return true;
    }
    CharacterAuthoringSourceSpan definition;
    CharacterAuthoringSourceSpan asc;
    if ( !ReadCharacterAuthoringSpans( serialized, definition, asc, error ) ) return false;
    CharacterAssetEntry updated = m_selectedSource;
    updated.m_source        = std::move( serialized );
    updated.m_definitionXml = updated.m_source.substr( definition.m_begin, definition.m_end - definition.m_begin );
    candidate.m_characterSources[selected] = updated;
    candidate.m_selectedSource            = std::move( updated );
    candidate.m_characters[selected].m_savedAscAssetId = m_draftASCId;
    candidate.m_ascValueBegin = asc.m_begin;
    candidate.m_ascValueEnd   = asc.m_end;
    if ( !candidate.m_characterAssets.SaveDefinition( m_selectedSource, candidate.m_selectedSource.m_definitionXml, candidate.m_backupPath, error ) ) return false;
    *this = std::move( candidate );
    error.clear();
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::HasSelection() const
{
    return m_selected >= 0 && m_selected < static_cast< int >( m_characters.size() );
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::IsModified() const
{
    return HasSelection() && m_draftASCId != m_characters[m_selected].m_savedAscAssetId;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::TryGetLoadedASC( std::string& name ) const
{
    if ( !HasSelection() ) return false;
    CharacterDefinition const* loaded = nullptr;
    for ( CharacterDefinition const* definition : CharacterDefinition::s_definitions )
    {
        if ( definition && definition->m_id == m_selectedSource.m_characterId )
        {
            if ( loaded ) return false;
            loaded = definition;
        }
    }
    if ( !loaded || loaded->m_assetId != m_selectedSource.m_assetId || !loaded->m_ascDef ) return false;
    bool registered = false;
    for ( AbilitySystemComponentDefinition const* definition : AbilitySystemComponentDefinition::s_definitions )
    {
        if ( definition == loaded->m_ascDef ) registered = true;
    }
    if ( !registered ) return false;
    std::string const& loadedName = loaded->m_ascDef->m_name;
    if ( loadedName.empty() ) return false;
    int matchingNames = 0;
    for ( AbilitySystemComponentDefinition const* definition : AbilitySystemComponentDefinition::s_definitions )
    {
        if ( definition && definition->m_name == loadedName ) ++matchingNames;
    }
    if ( matchingNames != 1 ) return false;
    name = loadedName;
    return true;
}

//-----------------------------------------------------------------------------------------------
bool DesignerCharacterDocument::RequiresReload() const
{
    DesignerCharacterProfile const* profile = GetSavedProfile();
    std::string loaded;
    return profile && TryGetLoadedASC( loaded ) && loaded != profile->m_definitionName;
}

//-----------------------------------------------------------------------------------------------
int DesignerCharacterDocument::GetSelectedIndex() const
{
    return m_selected;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerCharacterEntry > const& DesignerCharacterDocument::GetCharacters() const
{
    return m_characters;
}

//-----------------------------------------------------------------------------------------------
std::vector< DesignerCharacterProfile > const& DesignerCharacterDocument::GetProfiles() const
{
    return m_profiles;
}

//-----------------------------------------------------------------------------------------------
DesignerCharacterEntry const* DesignerCharacterDocument::GetSelectedCharacter() const
{
    return HasSelection() ? &m_characters[m_selected] : nullptr;
}

//-----------------------------------------------------------------------------------------------
CharacterAssetEntry const* DesignerCharacterDocument::GetSelectedAsset() const
{
    return HasSelection() ? &m_selectedSource : nullptr;
}

//-----------------------------------------------------------------------------------------------
DesignerCharacterProfile const* DesignerCharacterDocument::FindProfile( std::string const& assetId ) const
{
    for ( DesignerCharacterProfile const& profile : m_profiles )
    {
        if ( profile.m_assetId == assetId ) return &profile;
    }
    return nullptr;
}

//-----------------------------------------------------------------------------------------------
DesignerCharacterProfile const* DesignerCharacterDocument::GetDraftProfile() const
{
    return HasSelection() ? FindProfile( m_draftASCId ) : nullptr;
}

//-----------------------------------------------------------------------------------------------
DesignerCharacterProfile const* DesignerCharacterDocument::GetSavedProfile() const
{
    return HasSelection() ? FindProfile( m_characters[m_selected].m_savedAscAssetId ) : nullptr;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerCharacterDocument::GetDraftASCId() const
{
    return m_draftASCId;
}

//-----------------------------------------------------------------------------------------------
std::string const& DesignerCharacterDocument::GetBackupPath() const
{
    return m_backupPath;
}
