#pragma once

#include "Game/AbilityAssetLibrary.hpp"
#include "Game/DesignerAbilityActions.hpp"
#include "Game/DesignerAbilitySchema.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tinyxml2
{
	class XMLDocument;
	class XMLElement;
}

struct AbilityEditorSource
{
	bool        m_isAsset = false;
	std::string m_assetId;
	std::string m_displayName;
	std::string m_path;
};

struct AbilityDraft
{
	std::string m_tag;
	std::string m_type;
	std::string m_cooldownTag;
	std::string m_animationTrigger;
	std::string m_effect;
	std::string m_projectile;

	std::vector< std::string > m_blockedTags;
	bool m_canBeCanceled = false;
	std::vector< std::string > m_cancelAbilitiesWithTags;

	float m_radius = 0.f;

	std::vector< std::pair< std::string, std::string > > m_elementEffects;

	float m_cooldownDuration = 0.f;
	float m_hitRange = 0.f;
	float m_angleDegrees = 0.f;

	std::vector< OnHitDraft > m_effects;
	std::vector< AbilityActionDraft > m_actions;
	bool                             m_allowMovementWhileCasting = false;

	DesignerFieldValues m_additionalFields;
};

class AbilityEditorDocument
{
public:
	bool Load( std::string const& path, std::string const& effectsDirectory, std::string const& tagsPath, std::string& error );
	bool Load( std::string const& path, std::string const& effectsDirectory, std::string const& tagsPath, std::string const& assetsDirectory, std::string& error );
	bool LoadAssets( std::string const& assetsDirectory, std::string const& effectsDirectory, std::string const& tagsPath, std::string& error );
	bool IsLoaded() const;
	bool Select( int index );

	bool CreateNew( std::string const& abilityTag, std::string const& cooldownTag, std::string const& animationTrigger, std::string& error );
	bool CreateAsset( std::string const& displayName, std::string const& abilityTag, std::string const& cooldownTag, std::string const& animationTrigger, std::string& error );

	AbilityEditorSource const& GetSource() const;
	AbilityEditorSource const* GetSource( int index ) const;
	void                       SetDisplayName( std::string const& displayName );

	bool IsNewAbility() const
	{
		return m_isNewAbility;
	}

	bool HasChanges() const;
	void Discard();

	std::vector< std::string > Validate() const;
	tinyxml2::XMLElement* Patch( tinyxml2::XMLDocument& document ) const;

	DesignerAbilitySchema const* GetSchema() const;
	AbilityDraft const* GetSavedDraft() const;
	bool ReadSavedRegisteredValues( DesignerFieldValues& values, std::string& error ) const;
	bool ResetRegisteredValue( std::string const& fieldId, std::string& error );
	bool ReadRegisteredValues( DesignerFieldValues& values, std::string& error ) const;
	bool SetRegisteredValue( std::string const& fieldId, DesignerFieldValue const& value, std::string& error );

	bool RefreshEffects( std::string& error );
	bool Save( std::string& error );

public:
	std::vector< AbilityDraft > m_abilities;
	std::vector< std::string > m_effectNames;
	std::vector< std::string > m_tagNames;

	AbilityDraft m_draft;
	int m_selected = -1;

	std::string m_path;
	std::string m_effectsDirectory;
	std::string m_source;
	std::string m_lastBackupPath;
	std::string m_lastTagBackupPath;

private:
	struct SavedSource
	{
		bool Matches( AbilityAssetEntry const* entry ) const;

		AbilityEditorSource m_info;
		std::string         m_assetXml;
		std::string         m_definitionXml;
	};

	bool HasDefinitionChanges() const;
	bool SaveAsset( std::string& error );
	void CommitSavedDraft( SavedSource source );

	std::optional< AbilityAssetLibrary > m_assets;
	std::vector< SavedSource >           m_savedSources;
	AbilityEditorSource                  m_draftSource;

	std::string m_tagsPath;
	bool m_isNewAbility = false;
	int m_previousSelection = -1;
};
