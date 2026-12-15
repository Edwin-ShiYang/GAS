#pragma once

#include <string>

namespace DesignerXmlFile
{
	bool Read( std::string const& path, std::string& text, std::string& error );
	bool CheckWritable( std::string const& path, std::string& error );
	bool Create( std::string const& path, std::string const& serialized, std::string& error );
	bool Save( std::string const& path, std::string const& source, std::string const& serialized, std::string& backupPath, std::string& error );
}
