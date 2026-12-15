#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Game/AbilityAssetLibrary.hpp"
#include "Game/DesignerXmlFile.hpp"

#include <Windows.h>
#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

//-----------------------------------------------------------------------------------------------
static bool DecodeAssetPath( std::string const& text, std::filesystem::path& path, std::string& error )
{
	if ( text.empty() || text.find( '\0' ) != std::string::npos )
	{
		error = "An ability asset path is empty or contains a null character.";
		return false;
	}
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
	error = "An ability asset path contains invalid UTF-8.";
	return false;
}

//-----------------------------------------------------------------------------------------------
static wchar_t LowerAscii( wchar_t character )
{
	if ( character >= L'A' && character <= L'Z' )
	{
		return static_cast< wchar_t >( character + ( L'a' - L'A' ) );
	}
	return character;
}

//-----------------------------------------------------------------------------------------------
static bool HasXmlExtension( std::wstring const& name )
{
	static std::wstring const suffix = L".xml";
	if ( name.size() < suffix.size() )
	{
		return false;
	}
	std::size_t const start = name.size() - suffix.size();
	for ( std::size_t i = 0; i < suffix.size(); ++i )
	{
		if ( LowerAscii( name[start + i] ) != suffix[i] )
		{
			return false;
		}
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool IsValidAssetFileName( std::wstring const& name )
{
	if ( !HasXmlExtension( name ) || name.front() == L'.' || name.find_first_of( L"<>:\"/\\|?*" ) != std::wstring::npos )
	{
		return false;
	}
	for ( wchar_t character : name )
	{
		if ( character < 32 || ( character >= 127 && character <= 159 ) )
		{
			return false;
		}
	}
	std::wstring device = name.substr( 0, name.find( L'.' ) );
	device.erase( device.find_last_not_of( L' ' ) + 1 );
	std::transform( device.begin(), device.end(), device.begin(), LowerAscii );
	if ( device == L"con" || device == L"prn" || device == L"aux" || device == L"nul" || device == L"conin$" || device == L"conout$" )
	{
		return false;
	}
	if ( device.size() == 4 && ( device.compare( 0, 3, L"com" ) == 0 || device.compare( 0, 3, L"lpt" ) == 0 ) )
	{
		return std::wstring( L"123456789\u00b9\u00b2\u00b3" ).find( device.back() ) == std::wstring::npos;
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
static bool CompareAssetPaths( AbilityAssetEntry const& first, AbilityAssetEntry const& second )
{
	return first.m_path < second.m_path;
}

//-----------------------------------------------------------------------------------------------
AbilityAssetLibrary::AbilityAssetLibrary( std::string const& directory )
{
	std::filesystem::path path;
	if ( !DecodeAssetPath( directory, path, m_directoryError ) )
	{
		return;
	}
	std::error_code code;
	path = std::filesystem::absolute( path, code );
	if ( code )
	{
		m_directoryError = "Cannot resolve ability asset directory " + directory + ": " + code.message();
		return;
	}
	try
	{
		m_directory = path.lexically_normal().u8string();
	}
	catch ( std::system_error const& )
	{
		m_directoryError = "Cannot encode the absolute ability asset directory as UTF-8.";
	}
}

//-----------------------------------------------------------------------------------------------
bool AbilityAssetLibrary::Index::BuildLookups( std::string& error )
{
	m_byId.clear();
	m_byTag.clear();
	std::sort( m_assets.begin(), m_assets.end(), CompareAssetPaths );
	for ( std::size_t i = 0; i < m_assets.size(); ++i )
	{
		AbilityAssetEntry const& entry = m_assets[i];
		auto const id = m_byId.emplace( entry.m_asset.GetId(), i );
		if ( !id.second )
		{
			error = "Duplicate ability asset ID " + entry.m_asset.GetId() + " in " + m_assets[id.first->second].m_path + " and " + entry.m_path;
			return false;
		}
		auto const tag = m_byTag.emplace( entry.m_asset.GetAbilityTag(), i );
		if ( !tag.second )
		{
			error = "Duplicate ability tag " + entry.m_asset.GetAbilityTag() + " in " + m_assets[tag.first->second].m_path + " and " + entry.m_path;
			return false;
		}
	}
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAssetLibrary::ReadIndex( Index& candidate, std::string& resolvedDirectory, std::string& error ) const
try
{
	if ( !m_directoryError.empty() )
	{
		error = m_directoryError;
		return false;
	}
	std::filesystem::path const directory = std::filesystem::u8path( m_directory );
	std::filesystem::path ancestor = directory;
	std::error_code code;
	for ( ;; )
	{
		std::filesystem::file_status const status = std::filesystem::symlink_status( ancestor, code );
		if ( status.type() != std::filesystem::file_type::not_found || ( code && code != std::errc::no_such_file_or_directory ) )
		{
			break;
		}
		std::filesystem::path const parent = ancestor.parent_path();
		if ( parent == ancestor || parent.empty() )
		{
			error = "Cannot access the root of ability asset directory " + m_directory;
			return false;
		}
		ancestor = parent;
	}
	if ( code || !std::filesystem::is_directory( ancestor, code ) )
	{
		error = "Cannot open ability asset directory " + m_directory + " at " + ancestor.u8string();
		return false;
	}
	std::filesystem::path resolved = std::filesystem::canonical( ancestor, code );
	if ( code )
	{
		error = "Cannot resolve ability asset directory " + m_directory + ": " + code.message();
		return false;
	}
	if ( ancestor != directory )
	{
		resolvedDirectory = ( resolved / directory.lexically_relative( ancestor ) ).u8string();
		return true;
	}
	resolvedDirectory = resolved.u8string();
	std::filesystem::directory_iterator iterator( resolved, code );
	std::filesystem::directory_iterator const end;
	for ( ; !code && iterator != end; iterator.increment( code ) )
	{
		std::filesystem::path const& path = iterator->path();
		if ( !HasXmlExtension( path.filename().native() ) )
		{
			continue;
		}
		AbilityAssetEntry entry;
		entry.m_path = path.u8string();
		DWORD const attributes = GetFileAttributesW( path.c_str() );
		if ( attributes == INVALID_FILE_ATTRIBUTES || ( attributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE ) ) != 0 )
		{
			error = "Expected a regular ability asset file at " + entry.m_path;
			return false;
		}
		if ( !DesignerXmlFile::Read( entry.m_path, entry.m_source, error ) || !AbilityAsset::Parse( entry.m_source, entry.m_asset, error ) )
		{
			error = entry.m_path + ": " + error;
			return false;
		}
		candidate.m_assets.push_back( std::move( entry ) );
	}
	if ( code )
	{
		error = "Cannot list ability asset directory " + resolvedDirectory + ": " + code.message();
		return false;
	}
	return candidate.BuildLookups( error );
}
catch ( std::system_error const& exception )
{
	error = "Cannot read ability asset paths in " + m_directory + ": " + exception.what();
	return false;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAssetLibrary::Refresh( std::string& error )
{
	Index candidate;
	std::string directory;
	if ( !ReadIndex( candidate, directory, error ) )
	{
		return false;
	}
	m_index = std::move( candidate );
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAssetLibrary::Create( std::string const& fileName, std::string const& displayName, std::string const& definitionXml, std::string& createdId, std::string& error )
{
	std::filesystem::path name;
	if ( !DecodeAssetPath( fileName, name, error ) )
	{
		return false;
	}
	if ( !IsValidAssetFileName( name.native() ) )
	{
		error = "Invalid ability asset filename: " + fileName + ". Choose a basename ending in .xml.";
		return false;
	}
	AbilityAssetEntry entry;
	if ( !AbilityAsset::Create( displayName, definitionXml, entry.m_asset, error ) || !entry.m_asset.Serialize( entry.m_source, error ) )
	{
		return false;
	}
	Index candidate;
	std::string directory;
	if ( !ReadIndex( candidate, directory, error ) )
	{
		return false;
	}
	std::filesystem::path const folder = std::filesystem::u8path( directory );
	entry.m_path = ( folder / name ).u8string();
	std::string id = entry.m_asset.GetId();
	candidate.m_assets.push_back( std::move( entry ) );
	if ( !candidate.BuildLookups( error ) )
	{
		return false;
	}
	AbilityAssetEntry const& created = candidate.m_assets[candidate.m_byId.at( id )];
	std::error_code code;
	std::filesystem::create_directories( folder, code );
	if ( code )
	{
		error = "Cannot create ability asset directory " + directory + ": " + code.message();
		return false;
	}
	if ( !DesignerXmlFile::Create( created.m_path, created.m_source, error ) )
	{
		error = created.m_path + ": " + error;
		return false;
	}
	m_index = std::move( candidate );
	createdId.swap( id );
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
bool AbilityAssetLibrary::Save( AbilityAsset const& asset, std::string& backupPath, std::string& error )
{
	AbilityAssetEntry const* original = FindById( asset.GetId() );
	if ( !original )
	{
		error = "Unknown ability asset ID: " + asset.GetId();
		return false;
	}
	Index candidate;
	std::string directory;
	if ( !ReadIndex( candidate, directory, error ) )
	{
		return false;
	}
	auto const current = candidate.m_byId.find( asset.GetId() );
	if ( current == candidate.m_byId.end() || candidate.m_assets[current->second].m_path != original->m_path )
	{
		error = "Ability asset was removed, renamed or replaced: " + original->m_path;
		return false;
	}
	AbilityAssetEntry& updated = candidate.m_assets[current->second];
	if ( updated.m_source != original->m_source )
	{
		error = "Ability asset changed outside this editor: " + original->m_path;
		return false;
	}
	if ( !asset.Serialize( updated.m_source, error ) )
	{
		return false;
	}
	updated.m_asset = asset;
	if ( !candidate.BuildLookups( error ) )
	{
		return false;
	}
	AbilityAssetEntry const& saved = candidate.m_assets[candidate.m_byId.at( asset.GetId() )];
	if ( !DesignerXmlFile::Save( original->m_path, original->m_source, saved.m_source, backupPath, error ) )
	{
		error = original->m_path + ": " + error;
		return false;
	}
	m_index = std::move( candidate );
	error.clear();
	return true;
}

//-----------------------------------------------------------------------------------------------
AbilityAssetEntry const* AbilityAssetLibrary::FindById( std::string const& id ) const
{
	std::string normalized = id;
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
AbilityAssetEntry const* AbilityAssetLibrary::FindByTag( std::string const& tag ) const
{
	auto const found = m_index.m_byTag.find( tag );
	return found == m_index.m_byTag.end() ? nullptr : &m_index.m_assets[found->second];
}

//-----------------------------------------------------------------------------------------------
std::vector< AbilityAssetEntry > const& AbilityAssetLibrary::GetAssets() const
{
	return m_index.m_assets;
}

//-----------------------------------------------------------------------------------------------
std::string const& AbilityAssetLibrary::GetDirectory() const
{
	return m_directory;
}
