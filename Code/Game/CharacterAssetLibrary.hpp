#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

struct CharacterAssetEntry
{
    std::string m_assetId;
    std::string m_name;
    std::string m_characterId;
    std::string m_path;
    std::string m_source;
    std::string m_definitionXml;
};

class CharacterAssetLibrary
{
public:
    static constexpr char DIRECTORY[] = "Data/Assets/Characters";

    explicit CharacterAssetLibrary( std::string const& directory );

    bool Refresh( std::string& error );
    bool SaveDefinition( CharacterAssetEntry const& expected, std::string const& definitionXml,
                         std::string& backupPath, std::string& error );

    std::vector< CharacterAssetEntry > const& GetAssets() const;
    CharacterAssetEntry const*                FindById( std::string const& assetId ) const;
    CharacterAssetEntry const*                FindByCharacterId( std::string const& characterId ) const;
    std::string const&                        GetDirectory() const;

private:
    struct Index
    {
        bool BuildLookups( std::string& error );

        std::vector< CharacterAssetEntry >   m_assets;
        std::map< std::string, std::size_t > m_byId;
        std::map< std::string, std::size_t > m_byCharacterId;
    };

    bool ReadIndex( Index& candidate, std::string& error ) const;

    std::string m_directory;
    std::string m_directoryError;
    Index       m_index;
};
