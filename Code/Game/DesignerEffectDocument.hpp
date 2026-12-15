#pragma once

#include "Game/GameplayEffectAssetLibrary.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tinyxml2
{
	class XMLDocument;
	class XMLElement;
}

enum class DesignerEffectEditMode
{
	ReadOnly,
	InstantDamage,
	PeriodicDamage,
	AttributeModifiers,
	DurationOnly,
	ApplicationOnly
};

struct DesignerEffectModifierDraft
{
	std::string m_attributeName;
	std::string m_operation;
	float m_magnitude = 0.f;
	int m_sourceIndex = -1;

	bool operator==( DesignerEffectModifierDraft const& other ) const;
};

struct DesignerEffectTagDraft
{
	std::string m_name;
	int m_sourceIndex = -1;

	bool operator==( DesignerEffectTagDraft const& other ) const;
};

struct DesignerEffectDraft
{
	std::string m_id;
	std::string m_durationPolicy;
	std::string m_readOnlyReason;
	std::string m_sourceXml;
	DesignerEffectEditMode m_editMode = DesignerEffectEditMode::ReadOnly;
	float m_durationSeconds = 0.f;
	float m_periodSeconds = 0.f;
	std::vector< DesignerEffectModifierDraft > m_modifiers;
	std::vector< DesignerEffectTagDraft >      m_effectTags;
	std::vector< DesignerEffectTagDraft >      m_applicationRequiredTags;
	std::vector< DesignerEffectTagDraft >      m_applicationBlockedTags;
	std::vector< DesignerEffectTagDraft >      m_removeGameplayEffectsWithGrantedTags;
	std::string m_grantedTag;
	std::string m_gameplayCueTag;
	std::string m_stackingType = "None";
	int m_stackLimitCount = 1;
	std::string m_stackDurationRefreshPolicy = "NeverRefresh";
	std::string m_stackPeriodResetPolicy = "NeverReset";
	std::string m_stackExpirationPolicy = "ClearEntireStack";

	bool IsEditable() const;
	bool IsDamage() const;
	float GetDamage() const;
	void SetDamage( float damage );
	bool operator==( DesignerEffectDraft const& other ) const;
};

class DesignerEffectDocument
{
public:
	static constexpr float MINIMUM_TICK_PERIOD_SECONDS = 0.01f;

	bool Load( std::string const& directory, std::string& error );
	void SetAttributeNames( std::vector< std::string > const& attributeNames );
	void SetTagChoices( std::vector< std::string > const& tagNames, std::vector< std::string > const& cueTags );
	bool CanEditStructure() const;
	bool CanEditMetadata() const;
	bool CanEditStacking() const;
	bool CanEditApplication() const;
	DesignerEffectModifierDraft const* GetSavedModifier( int draftIndex ) const;
	DesignerEffectTagDraft const* GetSavedEffectTag( int draftIndex ) const;
	bool CreateNew( std::vector< std::string > const& attributeNames, std::string& error );
	bool IsNewEffect() const;
	std::string const& GetNewAssetName() const;
	void SetNewAssetName( std::string const& assetName );
	bool        Select( int index );
	std::string GetSelectedAssetId() const;
	int         FindAssetIndexById( std::string const& assetId ) const;
	bool HasChanges() const;
	DesignerEffectDraft const* GetSavedDraft() const;
	void Discard();
	std::vector< std::string > Validate() const;
	tinyxml2::XMLElement* Patch( tinyxml2::XMLDocument& document ) const;
	bool Save( std::string& error );

	std::vector< DesignerEffectDraft > m_effects;
	DesignerEffectDraft m_draft;
	int m_selected = -1;
	std::string m_path;
	std::string m_source;
	std::string m_lastBackupPath;

private:
	std::optional< GameplayEffectAssetLibrary > m_assets;
	std::vector< GameplayEffectAssetEntry >     m_savedAssets;
	std::vector< DesignerEffectDraft >          m_savedEffects;
	std::vector< std::string >                  m_attributeNames;
	std::vector< std::string >                  m_tagNames;
	std::vector< std::string >                  m_cueTags;
	std::string                                m_newAssetName;
	std::string                                m_previousAssetId;
	bool                                       m_isNewEffect = false;
};
