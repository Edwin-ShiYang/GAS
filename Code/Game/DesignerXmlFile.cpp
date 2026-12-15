#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Game/DesignerXmlFile.hpp"
#include <Windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace
{
	struct TemporaryXmlFile
	{
		TemporaryXmlFile() = default;
		TemporaryXmlFile( TemporaryXmlFile const& ) = delete;
		TemporaryXmlFile& operator=( TemporaryXmlFile const& ) = delete;

		~TemporaryXmlFile()
		{
			Close();
			if ( m_created )
			{
				DeleteFileW( m_path.c_str() );
			}
		}

		bool Close()
		{
			if ( m_handle == INVALID_HANDLE_VALUE )
			{
				return true;
			}
			if ( !CloseHandle( m_handle ) )
			{
				return false;
			}
			m_handle = INVALID_HANDLE_VALUE;
			return true;
		}

		std::filesystem::path m_path;
		HANDLE m_handle = INVALID_HANDLE_VALUE;
		bool m_created = false;
	};
}

namespace DesignerXmlFile
{
	bool Read( std::string const& path, std::string& text, std::string& error )
	{
		std::ifstream stream( std::filesystem::u8path( path ), std::ios::binary );
		if ( !stream )
		{
			error = "Cannot read " + path + ". Check the path and file permissions.";
			return false;
		}
		text.assign( std::istreambuf_iterator<char>( stream ), std::istreambuf_iterator<char>() );
		if ( stream.bad() )
		{
			error = "Failed while reading " + path;
			return false;
		}
		return true;
	}

	bool CheckWritable( std::string const& path, std::string& error )
	{
		std::filesystem::path const filePath = std::filesystem::u8path( path );
		DWORD const attributes = GetFileAttributesW( filePath.c_str() );
		if ( attributes == INVALID_FILE_ATTRIBUTES )
		{
			DWORD const code = GetLastError();
			error = "Cannot access XML file: " + path + ". Windows error " + std::to_string( code );
			return false;
		}
		if ( ( attributes & FILE_ATTRIBUTE_READONLY ) != 0 )
		{
			error = "XML is read-only: " + path + ". Check out the file before saving. Your draft is retained.";
			return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------
	bool Create( std::string const& path, std::string const& serialized, std::string& error )
	{
		if ( path.empty() || path.find( '\0' ) != std::string::npos )
		{
			error = "Invalid XML file path.";
			return false;
		}
		std::filesystem::path destination;
		try
		{
			destination = std::filesystem::u8path( path );
			if ( destination.u8string() != path )
			{
				error = "XML file path contains invalid UTF-8.";
				return false;
			}
		}
		catch ( std::system_error const& )
		{
			error = "Invalid XML file path.";
			return false;
		}
		TemporaryXmlFile temporary;
		static std::atomic< unsigned int > serial { 0 };
		DWORD createError = ERROR_SUCCESS;
		for ( int attempt = 0; attempt < 32; ++attempt )
		{
			temporary.m_path = destination;
			temporary.m_path += L".designer." + std::to_wstring( GetCurrentProcessId() ) + L"." + std::to_wstring( GetTickCount64() ) + L"." + std::to_wstring( ++serial ) + L".tmp";
			temporary.m_handle = CreateFileW( temporary.m_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr );
			if ( temporary.m_handle != INVALID_HANDLE_VALUE )
			{
				temporary.m_created = true;
				break;
			}
			createError = GetLastError();
			if ( createError != ERROR_FILE_EXISTS && createError != ERROR_ALREADY_EXISTS )
			{
				break;
			}
		}
		if ( !temporary.m_created )
		{
			error = "Cannot create a temporary file beside the XML. Windows error " + std::to_string( createError );
			return false;
		}
		DWORD written = 0;
		bool const writeSucceeded = serialized.size() <= MAXDWORD && WriteFile( temporary.m_handle, serialized.data(), static_cast< DWORD >( serialized.size() ), &written, nullptr ) && written == serialized.size() && FlushFileBuffers( temporary.m_handle );
		bool const closeSucceeded = temporary.Close();
		if ( !writeSucceeded || !closeSucceeded )
		{
			error = "Failed writing temporary XML. Nothing was created.";
			return false;
		}
		if ( !MoveFileExW( temporary.m_path.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH ) )
		{
			DWORD const code = GetLastError();
			error = "Cannot create XML file without replacing an existing file. Check the path and folder permissions. Windows error " + std::to_string( code );
			return false;
		}
		temporary.m_created = false;
		error.clear();
		return true;
	}

	bool Save( std::string const& path, std::string const& source, std::string const& serialized, std::string& backupPath, std::string& error )
	{
		std::string current;
		if ( !Read( path, current, error ) )
		{
			return false;
		}
		if ( current != source )
		{
			error = "Source XML changed outside this editor. Draft retained; resolve the conflict before reloading.";
			return false;
		}
		if ( !CheckWritable( path, error ) )
		{
			return false;
		}
		std::filesystem::path const destination = std::filesystem::u8path( path );
		TemporaryXmlFile temporary;
		static std::atomic< unsigned int > serial { 0 };
		DWORD createError = ERROR_SUCCESS;
		for ( int attempt = 0; attempt < 32; ++attempt )
		{
			temporary.m_path = destination;
			temporary.m_path += L".designer." + std::to_wstring( GetCurrentProcessId() ) + L"." + std::to_wstring( GetTickCount64() ) + L"." + std::to_wstring( ++serial ) + L".tmp";
			temporary.m_handle = CreateFileW( temporary.m_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr );
			if ( temporary.m_handle != INVALID_HANDLE_VALUE )
			{
				temporary.m_created = true;
				break;
			}
			createError = GetLastError();
			if ( createError != ERROR_FILE_EXISTS && createError != ERROR_ALREADY_EXISTS )
			{
				break;
			}
		}
		if ( !temporary.m_created )
		{
			error = "Cannot create a temporary file beside the XML. Check folder permissions. Windows error " + std::to_string( createError );
			return false;
		}
		DWORD written = 0;
		bool const writeSucceeded = serialized.size() <= MAXDWORD && WriteFile( temporary.m_handle, serialized.data(), static_cast< DWORD >( serialized.size() ), &written, nullptr ) && written == serialized.size() && FlushFileBuffers( temporary.m_handle );
		bool const closeSucceeded = temporary.Close();
		if ( !writeSucceeded || !closeSucceeded )
		{
			error = "Failed writing temporary XML. Nothing was saved.";
			return false;
		}
		if ( !Read( path, current, error ) || current != source )
		{
			error = "Source XML changed or could not be read before replacement. Nothing was saved.";
			return false;
		}
		if ( !CheckWritable( path, error ) )
		{
			return false;
		}
		std::filesystem::path backup = temporary.m_path;
		backup += L".bak";
		std::string savedBackupPath = backup.u8string();
		DWORD const backupAttributes = GetFileAttributesW( backup.c_str() );
		DWORD const backupError = backupAttributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_FILE_EXISTS;
		if ( backupAttributes != INVALID_FILE_ATTRIBUTES || ( backupError != ERROR_FILE_NOT_FOUND && backupError != ERROR_PATH_NOT_FOUND ) )
		{
			error = "XML replacement failed (Windows error " + std::to_string( backupError ) + "). Draft retained. Check permissions / source-control checkout. Recovery backup, if created: " + savedBackupPath;
			return false;
		}
		if ( !ReplaceFileW( destination.c_str(), temporary.m_path.c_str(), backup.c_str(), 0, nullptr, nullptr ) )
		{
			DWORD const code = GetLastError();
			error = "XML replacement failed (Windows error " + std::to_string( code ) + "). Draft retained. Check permissions / source-control checkout. Recovery backup, if created: " + savedBackupPath;
			return false;
		}
		temporary.m_created = false;
		backupPath.swap( savedBackupPath );
		return true;
	}
}
