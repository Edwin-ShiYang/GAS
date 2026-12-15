#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

struct AbilitySystemComponentAssetEntry
{
    std::string m_assetId;
    std::string m_name;
    std::string m_definitionName;
    std::string m_path;
    std::string m_source;
    std::string m_definitionXml;
};

class AbilitySystemComponentAssetLibrary
{
public:
    static constexpr char DIRECTORY[] = "Data/Assets/ASC";

    explicit AbilitySystemComponentAssetLibrary( std::string const& directory );

    bool Refresh( std::string& error );
    bool SaveDefinition( AbilitySystemComponentAssetEntry const& expected, std::string const& definitionXml,
                         std::string& backupPath, std::string& error );

    std::vector< AbilitySystemComponentAssetEntry > const& GetAssets() const;
    AbilitySystemComponentAssetEntry const*                FindById( std::string const& assetId ) const;
    AbilitySystemComponentAssetEntry const*                FindByDefinitionName( std::string const& definitionName ) const;
    std::string const&                                     GetDirectory() const;

private:
    struct Index
    {
        bool BuildLookups( std::string& error );

        std::vector< AbilitySystemComponentAssetEntry > m_assets;
        std::map< std::string, std::size_t >            m_byId;
        std::map< std::string, std::size_t >            m_byDefinitionName;
    };

    bool ReadIndex( Index& candidate, std::string& error ) const;

    std::string m_directory;
    std::string m_directoryError;
    Index       m_index;
};
