#pragma once

#include <string>
#include <vector>

struct AnimationGraphAssetEntry
{
    std::string m_assetId;
    std::string m_name;
    std::string m_graphId;
    std::string m_path;
    std::string m_source;
    std::string m_definitionXml;
};

class AnimationGraphAssetLibrary
{
public:
    static constexpr char DIRECTORY[] = "Data/Assets/AnimGraphs";

    explicit AnimationGraphAssetLibrary( std::string const& directory );

    bool                                            Refresh( std::string& error );
    std::vector< AnimationGraphAssetEntry > const&   GetAssets() const;
    AnimationGraphAssetEntry const*                  FindById( std::string const& assetId ) const;
    AnimationGraphAssetEntry const*                  FindByGraphId( std::string const& graphId ) const;
    std::string const&                              GetDirectory() const;

private:
    std::string                             m_directory;
    std::string                             m_directoryError;
    std::vector< AnimationGraphAssetEntry >  m_assets;
};
