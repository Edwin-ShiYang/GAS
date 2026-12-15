#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Engine/GameFramework/ActorHandle.hpp"

class Actor;
class Character;
class Game;
class AbilitySystemComponent;
struct GameplayTag;
struct GameplayTagNode;

class GameDebugTools
{
public:
	void  Draw( Game* game, bool isOpen );
	void  DrawMenu( Game* game, bool isOpen );
	float GetToolbarMetricsWidth() const;
	void  DrawToolbarMetrics( Game const* game );
	void  DetachSession();

private:
	void DrawDockSpace( bool visible );
	void DrawHelpPanel();

	void DrawWaveMannagerPanel( Game& game );
	void DrawUpgradeCards( Game& game );
	int GetAliveActorCount( std::vector< Actor* > const& actors ) const;

	void DrawActorBrowser( Game& game );
	bool DrawActorSpawnControls( Game& game );
	void DrawActorInspector( Character* selectedCharacter );

	void DrawGameplayTagList( std::vector< GameplayTag > const& tags );
	void DrawGASAttributes( AbilitySystemComponent const& asc );
	void DrawGASGrantedAbilities( AbilitySystemComponent const& asc );
	void DrawGASGameplayEffects( AbilitySystemComponent& asc );
	void DrawGASActiveGameplayCues( Character const& character );
	void DrawGASOwnedTags( AbilitySystemComponent const& asc );
	void DrawGASSectionHeader( char const* title );

	void DrawGASBrowser();
	void DrawEffectDefinitions();
	void DrawGameplayTags();
	void DrawAbilityDefinitions();
	void DrawGameplayCues();
	void DrawGameplayTagTableNode( GameplayTagNode const* node );

private:
	ActorHandle m_selectedDebugActor = ActorHandle::INVALID;
	char m_actorSearch [ 256 ] = {};
	int m_selectedEffectIndex = 0;
	bool m_showActors = true;
	bool m_showInspector = true;
	bool m_showWaveManager = false;
	bool m_showEffectDefinitions = false;
	bool m_showTagDefinitions = false;
	bool m_showAbilityDefinitions = false;
	bool m_showCueBrowser = false;
	bool m_showHelp = false;
	bool m_resetLayout = false;
	std::string m_selectedAbilityDefinitionTag;
	char m_abilityDefinitionSearch [ 256 ] = {};
	bool m_showUpgradeCards = true;
	std::string m_selectedUpgradeID;
	std::string m_upgradeError;
};
