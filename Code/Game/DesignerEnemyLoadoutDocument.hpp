#pragma once

#include "Game/CharacterAssetLibrary.hpp"

#include <string>
#include <vector>

class AbilityAssetLibrary;
class CharacterDefinition;
struct AbilityAssetEntry;

struct DesignerEnemyAISettings
{
	float m_sightRadius      = 0.f;
	float m_attackRange      = 0.f;
	float m_combatDistance   = 0.f;
	float m_resumeDistance   = 0.f;
	float m_slowdownDistance = 0.f;
	float m_turnSpeed        = 0.f;

	bool operator==( DesignerEnemyAISettings const& other ) const;
	bool operator!=( DesignerEnemyAISettings const& other ) const;
	bool Validate( std::string& error ) const;
};

struct DesignerEnemyAbilityChoice
{
	std::string                              m_assetId;
	std::string                              m_displayName;
	std::string                              m_abilityTag;
	std::string                              m_label;
};

struct DesignerEnemyLoadoutEntry
{
	std::string                              m_id;
	std::string                              m_ascId;
	std::string                              m_savedPrimaryAbilityAssetId;
	DesignerEnemyAISettings                  m_savedAISettings;
};

class DesignerEnemyLoadoutDocument
{
public:
	explicit DesignerEnemyLoadoutDocument( AbilityAssetLibrary const& assets );

	bool                                     Load( std::string& error );
	bool                                     Select( int index, std::string& error );
	bool                                     HasSelection() const;
	bool                                     IsModified() const;
	bool                                     IsPrimaryModified() const;
	bool                                     IsAISettingsModified() const;
	bool                                     RequiresRestart() const;
	bool                                     MatchesRuntime() const;
	bool                                     TryGetRuntimeAISettings( DesignerEnemyAISettings& settings ) const;
	std::string                              GetRuntimePrimaryAbility() const;
	std::string                              GetRuntimePrimaryAbilityAssetId() const;
	std::string                              GetAbilityLabel( std::string const& assetId ) const;
	std::vector< DesignerEnemyAbilityChoice >GetAbilityChoices() const;
	bool                                     Validate( std::string& error ) const;
	bool                                     ValidateEdits( std::string& error ) const;
	bool                                     BuildPreviewXml( std::string& preview, std::string& error ) const;
	bool                                     Apply( std::string& error );
	bool                                     Save( std::string& error );
	void                                     Discard();
	std::string                              GetSelectedFilePath() const;

public:
	std::vector< DesignerEnemyLoadoutEntry >m_entries;
	int                                      m_selected = -1;
	std::string                              m_primaryAbilityAssetId;
	DesignerEnemyAISettings                  m_aiSettings;
	std::string                              m_backupPath;

private:
	struct SourceSnapshot
	{
		DesignerEnemyLoadoutEntry m_entry;
		CharacterAssetEntry      m_asset;
	};

	bool                                     ValidateSelection( std::string& error ) const;
	CharacterDefinition const*               GetValidatedSource( std::string& error ) const;
	AbilityAssetEntry const*                 GetValidatedPrimary( std::string& error ) const;

	AbilityAssetLibrary const&    m_abilityAssets;
	CharacterAssetLibrary         m_characterAssets;
	std::vector< SourceSnapshot > m_sourceSnapshots;
};
