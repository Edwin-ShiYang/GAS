#include "Game/AbilityAsset.hpp"

#include <windows.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xmllite.h>
#include <climits>
#include <map>
#include <utility>

#pragma comment( lib, "ole32.lib" )
#pragma comment( lib, "shlwapi.lib" )
#pragma comment( lib, "xmllite.lib" )

using Microsoft::WRL::ComPtr;

//-----------------------------------------------------------------------------------------------
static bool IsValidDisplayName( std::string const& name )
{
	if ( name.find_first_not_of( " \t\r\n" ) == std::string::npos || name.size() > INT_MAX )
		return false;
	for ( unsigned char ch : name )
	{
		if ( ch < 32 && ch != '\t' && ch != '\r' && ch != '\n' )
			return false;
	}
	return name.find( "\xef\xbf\xbe" ) == std::string::npos && name.find( "\xef\xbf\xbf" ) == std::string::npos
		&& MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), static_cast<int>( name.size() ), nullptr, 0 ) > 0;
}

//-----------------------------------------------------------------------------------------------
static bool NormalizeGuid( std::string& id )
{
	if ( id.size() != 36 )
		return false;
	for ( size_t index = 0; index < id.size(); ++index )
	{
		char& ch = id[index];
		if ( index == 8 || index == 13 || index == 18 || index == 23 )
		{
			if ( ch != '-' )
				return false;
			continue;
		}
		if ( ch >= 'A' && ch <= 'F' )
			ch = static_cast<char>( ch + ( 'a' - 'A' ) );
		if ( !( ch >= '0' && ch <= '9' ) && !( ch >= 'a' && ch <= 'f' ) )
			return false;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsAbilityTag( std::string const& tag )
{
	if ( tag.compare( 0, 8, "Ability." ) != 0 )
		return false;
	bool segmentEmpty = true;
	for ( size_t index = 8; index < tag.size(); ++index )
	{
		char ch = tag[index];
		if ( ch == '.' )
		{
			if ( segmentEmpty )
				return false;
			segmentEmpty = true;
			continue;
		}
		if ( !( ch >= 'A' && ch <= 'Z' ) && !( ch >= 'a' && ch <= 'z' ) && !( ch >= '0' && ch <= '9' ) && ch != '_' )
			return false;
		segmentEmpty = false;
	}
	return !segmentEmpty;
}

//-----------------------------------------------------------------------------------------------
struct XmlSpan
{
	size_t begin = 0;
	size_t end   = 0;
};

struct AssetXmlFields
{
	std::string id;
	std::string name;
	std::string tag;
	XmlSpan     idValue;
	XmlSpan     nameValue;
	XmlSpan     definition;
	bool        wrapperHasDefaultNamespace = false;
	std::map<std::wstring, std::string> inheritedNamespaces;
};

//-----------------------------------------------------------------------------------------------
static size_t SourceOffset( IXmlReader* reader, std::string const& xml )
{
	UINT line = 0;
	UINT column = 0;
	if ( FAILED( reader->GetLineNumber( &line ) ) || FAILED( reader->GetLinePosition( &column ) ) || !line || !column )
		return std::string::npos;
	size_t pos = xml.compare( 0, 3, "\xef\xbb\xbf" ) == 0 ? 3 : 0;
	for ( UINT index = 1; index < line; ++index )
	{
		pos = xml.find_first_of( "\r\n", pos );
		if ( pos == std::string::npos )
			return pos;
		if ( xml[pos++] == '\r' && pos < xml.size() && xml[pos] == '\n' )
			++pos;
	}
	for ( UINT index = 1; index < column && pos < xml.size(); ++index )
	{
		unsigned char lead = static_cast<unsigned char>( xml[pos++] );
		if ( lead >= 0xf0 )
			++index;
		while ( pos < xml.size() && ( static_cast<unsigned char>( xml[pos] ) & 0xc0 ) == 0x80 )
			++pos;
	}
	return pos;
}

//-----------------------------------------------------------------------------------------------
static size_t AfterTag( std::string const& xml, size_t pos )
{
	while ( ( pos = xml.find_first_of( "'\">", pos ) ) != std::string::npos )
	{
		if ( xml[pos] == '>' )
			return pos + 1;
		pos = xml.find( xml[pos], pos + 1 );
		if ( pos == std::string::npos )
			break;
		++pos;
	}
	return std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool AttributeSpan( std::string const& xml, size_t nameBegin, XmlSpan& span )
{
	size_t quote = xml.find_first_of( "'\"", nameBegin );
	if ( quote == std::string::npos )
		return false;
	span.begin = quote + 1;
	span.end = xml.find( xml[quote], span.begin );
	return span.end != std::string::npos;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAttribute( IXmlReader* reader, wchar_t const* key, std::string& value, std::string const& xml, XmlSpan* span = nullptr )
{
	if ( reader->MoveToAttributeByName( key, nullptr ) != S_OK )
		return false;
	wchar_t const* text = nullptr;
	UINT length = 0;
	if ( FAILED( reader->GetValue( &text, &length ) ) || length == 0 || length > INT_MAX )
		return false;
	int size = WideCharToMultiByte( CP_UTF8, 0, text, static_cast<int>( length ), nullptr, 0, nullptr, nullptr );
	if ( size == 0 )
		return false;
	value.resize( size );
	if ( !WideCharToMultiByte( CP_UTF8, 0, text, static_cast<int>( length ), value.data(), size, nullptr, nullptr ) )
		return false;
	if ( span && !AttributeSpan( xml, SourceOffset( reader, xml ), *span ) )
		return false;
	return reader->MoveToElement() == S_OK;
}

//-----------------------------------------------------------------------------------------------
static bool ReadNamespaceBindings( IXmlReader* reader, std::string const& xml, AssetXmlFields& fields, bool wrapper )
{
	for ( HRESULT result = reader->MoveToFirstAttribute(); result == S_OK; result = reader->MoveToNextAttribute() )
	{
		wchar_t const* name = nullptr;
		UINT length = 0;
		if ( FAILED( reader->GetQualifiedName( &name, &length ) ) )
			return false;
		std::wstring qualifiedName( name, length );
		if ( qualifiedName != L"xmlns" && qualifiedName.compare( 0, 6, L"xmlns:" ) != 0 )
			continue;
		if ( wrapper )
		{
			size_t begin = SourceOffset( reader, xml );
			XmlSpan value;
			if ( !AttributeSpan( xml, begin, value ) )
				return false;
			fields.inheritedNamespaces[qualifiedName] = xml.substr( begin, value.end + 1 - begin );
			if ( qualifiedName == L"xmlns" )
				fields.wrapperHasDefaultNamespace = value.end > value.begin;
		}
		else
		{
			fields.inheritedNamespaces.erase( qualifiedName );
		}
	}
	reader->MoveToElement();
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool ReadAssetXml( std::string const& xml, bool wrapped, AssetXmlFields& fields, std::string& error )
{
	error = "Expected well-formed UTF-8 ability XML.";
	if ( xml.empty() || xml.size() > INT_MAX || xml.find( '\0' ) != std::string::npos
		|| !MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, xml.data(), static_cast<int>( xml.size() ), nullptr, 0 ) )
		return false;
	ComPtr<IStream> stream;
	stream.Attach( SHCreateMemStream( reinterpret_cast<BYTE const*>( xml.data() ), static_cast<UINT>( xml.size() ) ) );
	ComPtr<IXmlReader> reader;
	if ( !stream || FAILED( CreateXmlReader( IID_PPV_ARGS( reader.GetAddressOf() ), nullptr ) ) || FAILED( reader->SetInput( stream.Get() ) ) )
		return false;

	UINT const definitionDepth = wrapped ? 1u : 0u;
	XmlNodeType type = XmlNodeType_None;
	HRESULT result;
	while ( ( result = reader->Read( &type ) ) == S_OK )
	{
		UINT depth = 0;
		if ( FAILED( reader->GetDepth( &depth ) ) )
			return false;
		if ( type == XmlNodeType_XmlDeclaration && reader->MoveToAttributeByName( L"encoding", nullptr ) == S_OK )
		{
			wchar_t const* encoding = nullptr;
			if ( FAILED( reader->GetValue( &encoding, nullptr ) ) || _wcsicmp( encoding, L"UTF-8" ) != 0 )
				return false;
			reader->MoveToElement();
		}
		if ( type == XmlNodeType_Element && depth <= definitionDepth )
		{
			wchar_t const* name = nullptr;
			if ( FAILED( reader->GetQualifiedName( &name, nullptr ) ) )
				return false;
			if ( depth < definitionDepth )
			{
				std::string version;
				if ( wcscmp( name, L"AbilityAsset" ) != 0 || !ReadAttribute( reader.Get(), L"version", version, xml ) || version != "1"
					|| !ReadAttribute( reader.Get(), L"id", fields.id, xml, &fields.idValue ) || !NormalizeGuid( fields.id )
					|| !ReadAttribute( reader.Get(), L"name", fields.name, xml, &fields.nameValue ) || !IsValidDisplayName( fields.name ) )
				{
					error = "Expected an AbilityAsset with version 1, a GUID and a nonblank display name.";
					return false;
				}
				if ( !ReadNamespaceBindings( reader.Get(), xml, fields, true ) )
					return false;
			}
			else
			{
				std::string abilityType;
				if ( !fields.tag.empty() || wcscmp( name, L"GameplayAbilityDefinition" ) != 0
					|| !ReadAttribute( reader.Get(), L"type", abilityType, xml ) || abilityType != "Configured"
					|| !ReadAttribute( reader.Get(), L"tag", fields.tag, xml ) || !IsAbilityTag( fields.tag ) )
				{
					error = "Expected exactly one Configured GameplayAbilityDefinition with a valid Ability tag.";
					return false;
				}
				if ( !fields.inheritedNamespaces.empty() && !ReadNamespaceBindings( reader.Get(), xml, fields, false ) )
					return false;
				size_t pos = SourceOffset( reader.Get(), xml );
				if ( pos == 0 || pos >= xml.size() || xml[pos - 1] != '<' )
					return false;
				fields.definition.begin = pos - 1;
				if ( reader->IsEmptyElement() )
					fields.definition.end = AfterTag( xml, pos );
			}
		}
		else if ( type == XmlNodeType_EndElement && depth == definitionDepth + 1 )
		{
			fields.definition.end = AfterTag( xml, SourceOffset( reader.Get(), xml ) );
		}
		else if ( wrapped && depth == 1 && ( type == XmlNodeType_Text || type == XmlNodeType_CDATA ) )
		{
			wchar_t const* text = nullptr;
			UINT length = 0;
			if ( FAILED( reader->GetValue( &text, &length ) ) || std::wstring( text, length ).find_first_not_of( L" \r\n\t" ) != std::wstring::npos )
			{
				error = "Unexpected text in the AbilityAsset wrapper.";
				return false;
			}
		}
	}
	return result == S_FALSE && !fields.tag.empty() && fields.definition.end > fields.definition.begin && fields.definition.end <= xml.size();
}

//-----------------------------------------------------------------------------------------------
static std::string DefinitionFragment( std::string const& xml, AssetXmlFields const& fields )
{
	std::string definition = xml.substr( fields.definition.begin, fields.definition.end - fields.definition.begin );
	std::string bindings;
	for ( auto const& binding : fields.inheritedNamespaces )
		bindings += " " + binding.second;
	definition.insert( sizeof( "<GameplayAbilityDefinition" ) - 1, bindings );
	return definition;
}

//-----------------------------------------------------------------------------------------------
static std::string EscapeAttribute( std::string const& value )
{
	std::string escaped;
	for ( char ch : value )
	{
		switch ( ch )
		{
		case '&':  escaped += "&amp;";  break;
		case '<':  escaped += "&lt;";   break;
		case '\'': escaped += "&apos;"; break;
		case '"':  escaped += "&quot;"; break;
		case '\t': escaped += "&#9;";   break;
		case '\r': escaped += "&#13;";  break;
		case '\n': escaped += "&#10;";  break;
		default:   escaped += ch;       break;
		}
	}
	return escaped;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAsset::Create( std::string const& displayName, std::string const& definitionXml, AbilityAsset& asset, std::string& error )
{
	AbilityAsset draft;
	if ( !IsValidDisplayName( displayName ) )
	{
		error = "Expected a nonblank XML display name.";
		return false;
	}
	AssetXmlFields fields;
	if ( !ReadAssetXml( definitionXml, false, fields, error ) )
		return false;
	draft.m_definitionXml = DefinitionFragment( definitionXml, fields );
	draft.m_abilityTag = std::move( fields.tag );
	GUID guid = {};
	wchar_t text[39] = {};
	if ( FAILED( CoCreateGuid( &guid ) ) || StringFromGUID2( guid, text, 39 ) != 39 )
	{
		error = "Could not generate the ability asset ID.";
		return false;
	}
	for ( int index = 1; index <= 36; ++index )
		draft.m_id += static_cast<char>( text[index] );
	NormalizeGuid( draft.m_id );
	draft.m_displayName = displayName;
	draft.m_beforeName = "<AbilityAsset id=\"" + draft.m_id + "\" name=\"";
	draft.m_afterName = "\" version=\"1\">";
	draft.m_afterDefinition = "</AbilityAsset>";
	asset = std::move( draft );
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAsset::Parse( std::string const& xml, AbilityAsset& asset, std::string& error )
{
	AssetXmlFields fields;
	if ( !ReadAssetXml( xml, true, fields, error ) )
		return false;

	AbilityAsset draft;
	draft.m_id = std::move( fields.id );
	draft.m_displayName = std::move( fields.name );
	draft.m_abilityTag = std::move( fields.tag );
	draft.m_definitionXml = DefinitionFragment( xml, fields );
	draft.m_wrapperHasDefaultNamespace = fields.wrapperHasDefaultNamespace;
	draft.m_beforeName = xml.substr( 0, fields.nameValue.begin );
	draft.m_afterName = xml.substr( fields.nameValue.end, fields.definition.begin - fields.nameValue.end );
	draft.m_afterDefinition = xml.substr( fields.definition.end );
	if ( fields.idValue.begin < fields.nameValue.begin )
		draft.m_beforeName.replace( fields.idValue.begin, fields.idValue.end - fields.idValue.begin, draft.m_id );
	else
		draft.m_afterName.replace( fields.idValue.begin - fields.nameValue.end, fields.idValue.end - fields.idValue.begin, draft.m_id );
	asset = std::move( draft );
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAsset::SetDisplayName( std::string const& displayName, std::string& error )
{
	if ( m_id.empty() || !IsValidDisplayName( displayName ) )
	{
		error = "A valid ability asset and nonblank XML display name are required.";
		return false;
	}
	m_displayName = displayName;
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAsset::SetDefinitionXml( std::string const& definitionXml, std::string& error )
{
	if ( m_id.empty() )
	{
		error = "A valid ability asset is required.";
		return false;
	}
	AssetXmlFields fields;
	if ( m_wrapperHasDefaultNamespace )
		fields.inheritedNamespaces[L"xmlns"] = "xmlns=\"\"";
	if ( !ReadAssetXml( definitionXml, false, fields, error ) )
		return false;
	m_definitionXml = DefinitionFragment( definitionXml, fields );
	m_abilityTag = std::move( fields.tag );
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAsset::Serialize( std::string& xml, std::string& error ) const
{
	if ( m_id.empty() )
	{
		error = "A valid ability asset is required for serialization.";
		return false;
	}
	xml = m_beforeName + EscapeAttribute( m_displayName ) + m_afterName + m_definitionXml + m_afterDefinition;
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
std::string const& AbilityAsset::GetId() const
{
	return m_id;
}

//-----------------------------------------------------------------------------------------------
std::string const& AbilityAsset::GetDisplayName() const
{
	return m_displayName;
}

//-----------------------------------------------------------------------------------------------
std::string const& AbilityAsset::GetAbilityTag() const
{
	return m_abilityTag;
}

//-----------------------------------------------------------------------------------------------
std::string const& AbilityAsset::GetDefinitionXml() const
{
	return m_definitionXml;
}

//-----------------------------------------------------------------------------------------------
int AbilityAsset::GetVersion() const
{
	return m_id.empty() ? 0 : SCHEMA_VERSION;
}
