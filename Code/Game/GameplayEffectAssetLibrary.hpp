#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

struct GameplayEffectAssetEntry
{
    std::string m_assetId;
    std::string m_name;
    std::string m_effectId;
    std::string m_path;
    std::string m_source;
    std::string m_definitionXml;
};

class GameplayEffectAssetLibrary
{
public:
    static constexpr char DIRECTORY[] = "Data/Assets/Effects";

    explicit GameplayEffectAssetLibrary( std::string const& directory );

    static bool ValidateAssetName( std::string const& assetName, std::string& error );

    bool Refresh( std::string& error );
    bool Create( std::string const& assetName, std::string const& definitionXml,
                 std::string& createdAssetId, std::string& error );
    bool SaveDefinition( GameplayEffectAssetEntry const& expected, std::string const& definitionXml,
                         std::string& backupPath, std::string& error );

    std::vector< GameplayEffectAssetEntry > const& GetAssets() const;
    GameplayEffectAssetEntry const*                FindById( std::string const& assetId ) const;
    GameplayEffectAssetEntry const*                FindByEffectId( std::string const& effectId ) const;
    std::string const&                             GetDirectory() const;

private:
    struct Index
    {
        bool BuildLookups( std::string& error );

        std::vector< GameplayEffectAssetEntry > m_assets;
        std::map< std::string, std::size_t >     m_byId;
        std::map< std::string, std::size_t >     m_byEffectId;
    };

    bool ReadIndex( Index& candidate, std::string& error ) const;

    std::string m_directory;
    std::string m_directoryError;
    Index       m_index;
};
