#pragma once

#include <memory>
#include <vector>

class AbilityPreviewSession;
class AbilityAssetLibrary;
class Actor;
class CharacterPreviewSession;
class ParticlePreviewSession;
class PlayerController;

class DesignerTools
{
public:
	explicit DesignerTools( AbilityAssetLibrary const& assets );
	~DesignerTools();
	DesignerTools( DesignerTools const& ) = delete;
	DesignerTools& operator=( DesignerTools const& ) = delete;

	void Draw( std::vector<Actor*> const& actors, PlayerController* playerController, bool& isOpen, bool hasSession, AbilityPreviewSession* preview = nullptr,
		ParticlePreviewSession* particlePreview = nullptr, CharacterPreviewSession* characterPreview = nullptr );
	void Update( std::vector<Actor*> const& actors );
	void RenderPreview( std::vector<Actor*> const& actors, Actor const* previewActor, bool isOpen ) const;
	void DetachSession();
	void RefreshResources();

private:
	struct State;
	AbilityAssetLibrary const& m_abilityAssets;
	std::unique_ptr< State > m_state;
};
