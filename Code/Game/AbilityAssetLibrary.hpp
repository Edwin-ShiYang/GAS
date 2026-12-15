#pragma once

#include "Game/AbilityAsset.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

struct AbilityAssetEntry
{
	AbilityAsset m_asset;
	std::string  m_path;
	std::string  m_source;
};

class AbilityAssetLibrary
{
public:
	explicit AbilityAssetLibrary( std::string const& directory );

	bool Refresh( std::string& error );
	bool Create( std::string const& fileName, std::string const& displayName, std::string const& definitionXml, std::string& createdId, std::string& error );
	bool Save( AbilityAsset const& asset, std::string& backupPath, std::string& error );

	AbilityAssetEntry const*                FindById( std::string const& id ) const;
	AbilityAssetEntry const*                FindByTag( std::string const& tag ) const;
	std::vector< AbilityAssetEntry > const& GetAssets() const;
	std::string const&                      GetDirectory() const;

private:
	struct Index
	{
		bool BuildLookups( std::string& error );

		std::vector< AbilityAssetEntry >     m_assets;
		std::map< std::string, std::size_t > m_byId;
		std::map< std::string, std::size_t > m_byTag;
	};

	bool ReadIndex( Index& candidate, std::string& resolvedDirectory, std::string& error ) const;

	std::string m_directory;
	std::string m_directoryError;
	Index       m_index;
};
