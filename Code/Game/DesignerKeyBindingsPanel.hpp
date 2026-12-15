#pragma once

#include "Game/DesignerWorkspaceRegion.hpp"
#include "Game/PlayerAbilityBinding.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

#include <array>
#include <string>
#include <vector>

class PlayerController;

class DesignerKeyBindingsPanel
{
public:
	void Draw( PlayerController* controller );
	void BeginFrame();
	void DrawRegion( DesignerWorkspaceRegion region, PlayerController* controller );
	void EndFrame( PlayerController* controller );
	int GetIssueCount() const;
	int GetChangeCount() const;
	std::string GetObjectName() const;
	bool HasChanges() const;
	bool WantsDetailsFocus() const;

private:
	void Synchronize( PlayerController* controller );
	void CaptureLive( PlayerController const& controller );
	void ValidateDraft();
	void ApplyDraft( PlayerController* controller );
	bool RestoreRuntime( PlayerController& controller, std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > const& keys );
	void DiscardDraft();
	void DrawDetails( PlayerController* controller );
	void DrawChanges();
	void DrawRuntime( PlayerController* controller );
	bool RuntimeDiffers() const;
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > GetApplyKeys() const;

private:
	int m_slotIndex = 0;
	bool m_focusKey = false;
	PlayerController const* m_controller = nullptr;
	void const* m_game = nullptr;
	ActorHandle m_actorHandle = ActorHandle::INVALID;
	bool m_hasSession = false;
	bool m_synchronized = false;
	bool m_applyRequested = false;
	bool m_discardRequested = false;
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > m_applied {};
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > m_draft {};
	std::array< unsigned char, PLAYER_ABILITY_SLOT_COUNT > m_live {};
	std::vector< std::string > m_issues;
	std::vector< int > m_issueSlots;
	std::string m_error;
	std::string m_status;
};
