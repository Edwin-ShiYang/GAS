#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

enum class DesignerAssetType
{
    Ability,
    Effect,
    Particle,
    Character,
    ASC,
    AnimationGraph
};

struct DesignerAssetKey
{
    DesignerAssetType m_type = DesignerAssetType::Ability;
    std::string       m_id;

    bool operator==( DesignerAssetKey const& other ) const;
};

struct DesignerAssetEntry
{
    DesignerAssetKey m_key;
    std::string      m_name;
    std::string      m_path;
    std::string      m_definitionName;
    std::string      m_displayName;
};

struct DesignerAssetBrowserDirectories
{
    std::string m_abilities       = "Data/Assets/Abilities";
    std::string m_effects         = "Data/Assets/Effects";
    std::string m_characters      = "Data/Assets/Characters";
    std::string m_asc             = "Data/Assets/ASC";
    std::string m_animationGraphs = "Data/Assets/AnimGraphs";
};

class DesignerAssetBrowser
{
public:
    explicit DesignerAssetBrowser( DesignerAssetBrowserDirectories directories );
    ~DesignerAssetBrowser();

    DesignerAssetBrowser( DesignerAssetBrowser const& )            = delete;
    DesignerAssetBrowser& operator=( DesignerAssetBrowser const& ) = delete;

    bool                            Refresh( std::string& error );
    std::optional<DesignerAssetKey> Draw( std::optional<DesignerAssetKey> const& openAsset );

    std::vector<DesignerAssetEntry> const& GetAssets() const;
    DesignerAssetEntry const*             FindAsset( DesignerAssetKey const& key ) const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};
