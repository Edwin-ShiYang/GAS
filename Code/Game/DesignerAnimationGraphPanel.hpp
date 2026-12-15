#pragma once

#include <memory>
#include <string>

class DesignerAnimationGraphPanel
{
public:
    DesignerAnimationGraphPanel();
    ~DesignerAnimationGraphPanel();
    DesignerAnimationGraphPanel( DesignerAnimationGraphPanel const& )            = delete;
    DesignerAnimationGraphPanel& operator=( DesignerAnimationGraphPanel const& ) = delete;

    void SetSource( std::string const& characterAssetId, std::string const& graphId, std::string const& animationSetId );
    void SetStandaloneSource( std::string const& assetId, std::string const& graphId );
    void Reset();
    bool HasGraph() const;
    bool Draw( std::string& requestedSequence );
    void DrawDetails() const;

private:
    enum class Source { Character, Standalone };
    void SetSource( std::string const& assetId, std::string const& graphId, std::string const& animationSetId, Source source );

    struct State;
    std::unique_ptr< State > m_state;
};
