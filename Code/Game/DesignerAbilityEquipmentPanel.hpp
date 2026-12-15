#pragma once

#include "Game/DesignerWorkspaceRegion.hpp"
#include "Game/PlayerAbilityBinding.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"

#include <array>
#include <string>
#include <vector>

class AbilityAssetLibrary;
class ConfiguredAbilityDefinition;
class PlayerController;

class DesignerAbilityEquipmentPanel
{
public:
	explicit DesignerAbilityEquipmentPanel( AbilityAssetLibrary const& assets );

	void        Draw( PlayerController* controller );
	void        BeginFrame();
	void        DrawRegion( DesignerWorkspaceRegion region, PlayerController* controller );
	void        EndFrame( PlayerController* controller );
	int         GetIssueCount() const;
	int         GetChangeCount() const;
	std::string GetObjectName() const;
	bool        HasChanges() const;
	bool        WantsDetailsFocus() const;

private:
	struct SlotDraft
	{
		bool HasSameAbility( SlotDraft const& other ) const;

		std::string m_abilityAssetId;
		std::string m_unmappedAbilityTag;
		std::string m_displayName;
		std::string m_iconPath;
		bool        m_autoCastEnabled = true;
		float       m_autoTargetRange = 10.f;
	};

	struct AbilityChoice
	{
		std::string m_assetId;
		std::string m_abilityTag;
		std::string m_label;
	};

	std::vector< AbilityChoice >       GetAbilityChoices() const;
	std::string                        GetAbilityLabel( SlotDraft const& slot ) const;
	ConfiguredAbilityDefinition const* ResolveAbility( SlotDraft const& slot, std::string& error ) const;
	void                               RefreshIcons();
	void                               Synchronize( PlayerController* controller );
	void                               CaptureLive( PlayerController const& controller );
	void                               ValidateDraft( PlayerController* controller );
	void                               ApplyDraft( PlayerController* controller );
	void                               DiscardDraft();
	void                               DrawDetails( PlayerController* controller );
	void                               DrawChanges();
	void                               DrawChangeRow( int slotIndex, int fieldIndex, std::string const& applied, std::string const& draft, std::string const& live );
	void                               DrawRuntime( PlayerController* controller );
	bool                               EquipmentChanged( int slotIndex ) const;
	bool                               SlotChanged( int slotIndex ) const;
	SlotDraft                          GetApplyValue( int slotIndex ) const;
	bool                               RuntimeDiffers() const;
	void                               FocusField( int slotIndex, int fieldIndex );

private:
	AbilityAssetLibrary const*                         m_abilityAssets;
	int                                                m_slotIndex = 0;
	int                                                m_focusField = -1;
	PlayerController const*                            m_controller = nullptr;
	void const*                                        m_game = nullptr;
	ActorHandle                                        m_actorHandle = ActorHandle::INVALID;
	bool                                               m_hasSession = false;
	bool                                               m_synchronized = false;
	bool                                               m_applyRequested = false;
	bool                                               m_discardRequested = false;
	std::array< SlotDraft, PLAYER_ABILITY_SLOT_COUNT > m_applied {};
	std::array< SlotDraft, PLAYER_ABILITY_SLOT_COUNT > m_draft {};
	std::array< SlotDraft, PLAYER_ABILITY_SLOT_COUNT > m_live {};
	std::vector< std::string >                         m_issues;
	std::vector< int >                                 m_issueSlots;
	std::vector< int >                                 m_issueFields;
	bool                                               m_iconsLoaded = false;
	std::vector< std::string >                         m_icons;
	std::string                                        m_iconError;
	std::string                                        m_error;
	std::string                                        m_status;
};
