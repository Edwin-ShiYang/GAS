#pragma once

#include <memory>
#include <string>

#include "Game/DesignerWorkspaceRegion.hpp"

class AbilityEditorDocument;
class AbilityTuningSession;

class DesignerEffectPanel
{
public:
	DesignerEffectPanel();
	~DesignerEffectPanel();
	DesignerEffectPanel( DesignerEffectPanel const& ) = delete;
	DesignerEffectPanel& operator=( DesignerEffectPanel const& ) = delete;

	bool        HasChanges() const;
	bool        RequestSelectAsset( std::string const& assetId );
	std::string GetSelectedAssetId() const;
	bool ConsumeCreatedAsset();
	void ReportCatalogRefreshError( std::string const& error );
	void BeginFrame( bool hasSession );
	void DrawRegion( DesignerWorkspaceRegion region, AbilityTuningSession& runtime, AbilityEditorDocument const& abilities );
	void EndFrame( AbilityTuningSession& runtime );
	bool WantsDetailsFocus() const;
	int GetIssueCount() const;
	int GetChangeCount() const;
	std::string GetObjectName() const;
	void Draw( AbilityTuningSession& runtime, AbilityEditorDocument const& abilities, bool hasSession );

private:
	struct State;
	std::unique_ptr< State > m_state;
};
