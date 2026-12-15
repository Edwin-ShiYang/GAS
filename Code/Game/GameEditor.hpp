#pragma once

#include "Game/DesignerTools.hpp"
#include "Game/GameDebugTools.hpp"
#include "Game/AbilityPreviewSession.hpp"
#include "Game/ParticlePreviewSession.hpp"
#include "Game/CharacterPreviewSession.hpp"

#include <vector>

class Actor;
class Game;

enum class GameSessionAction
{
	None,
	Play,
	Pause,
	Resume,
	Stop
};

//-----------------------------------------------------------------------------------------------
class GameEditor
{
public:
	explicit GameEditor( AbilityAssetLibrary const& assets );
	~GameEditor();

	GameEditor( GameEditor const& )            = delete;
	GameEditor( GameEditor&& )                 = delete;
	GameEditor& operator=( GameEditor const& ) = delete;
	GameEditor& operator=( GameEditor&& )      = delete;

	void              Update( Game* game );
	GameSessionAction Draw( Game* game );
	void              RenderPreview( std::vector< Actor* > const& actors, Actor const* previewActor ) const;
	void              RenderEditorPreviews() const;
	void              StopEditorPreviews();
	void              DetachSession();
	void              RefreshResources();
	void              SetToolsOpen( bool debugOpen, bool designerOpen );
	bool              IsDebugToolsOpen() const;
	bool              IsDesignerToolsOpen() const;
	bool              BlocksGameplayInput() const;

private:
	GameSessionAction DrawToolbar( Game* game );

	DesignerTools          m_designerTools;
	GameDebugTools         m_debugTools;
	AbilityPreviewSession  m_abilityPreview;
	ParticlePreviewSession m_particlePreview;
	CharacterPreviewSession m_characterPreview;
	bool                   m_showDebugTools    = false;
	bool                   m_showDesignerTools = true;
};
