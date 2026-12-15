#pragma once

#include "Game/AbilitySystemComponentAssetLibrary.hpp"
#include "Game/CharacterAssetLibrary.hpp"

#include <cstddef>
#include <string>
#include <vector>

struct DesignerCharacterEntry
{
    std::string m_assetId;
    std::string m_characterId;
    std::string m_skeletalMesh;
    std::string m_animationSet;
    std::string m_animationGraph;
    std::string m_savedAscAssetId;
};

struct DesignerCharacterAttribute
{
    std::string m_name;
    float       m_value = 0.f;
};

struct DesignerCharacterProfile
{
    std::string                               m_assetId;
    std::string                               m_name;
    std::string                               m_definitionName;
    std::string                               m_path;
    std::vector< DesignerCharacterAttribute >  m_attributes;
    std::vector< std::string >                 m_grantedAbilities;
};

class DesignerCharacterDocument
{
public:
    explicit DesignerCharacterDocument( std::string const& characterDirectory = "", std::string const& ascDirectory = "" );

    bool Load( std::string& error );
    bool Select( int index, std::string& error );
    bool SetASC( std::string const& assetId, std::string& error );
    bool BuildPreviewXml( std::string& preview, std::string& error ) const;
    bool Save( std::string& error );

    void ResetASC();
    void Discard();

    bool HasSelection() const;
    bool IsModified() const;
    bool RequiresReload() const;
    bool TryGetLoadedASC( std::string& name ) const;
    int  GetSelectedIndex() const;

    std::vector< DesignerCharacterEntry > const&   GetCharacters() const;
    std::vector< DesignerCharacterProfile > const& GetProfiles() const;
    DesignerCharacterEntry const*                 GetSelectedCharacter() const;
    CharacterAssetEntry const*                    GetSelectedAsset() const;
    DesignerCharacterProfile const*               GetDraftProfile() const;
    DesignerCharacterProfile const*               GetSavedProfile() const;
    std::string const&                             GetDraftASCId() const;
    std::string const&                             GetBackupPath() const;

private:
    bool ReadCatalog( std::string& error );
    bool ReadSelection( int index, std::string& error );
    bool VerifySources( CharacterAssetLibrary const& characters, AbilitySystemComponentAssetLibrary const& profiles,
                        std::string& error ) const;
    DesignerCharacterProfile const* FindProfile( std::string const& assetId ) const;

    CharacterAssetLibrary                          m_characterAssets;
    AbilitySystemComponentAssetLibrary             m_ascAssets;
    std::vector< DesignerCharacterEntry >           m_characters;
    std::vector< DesignerCharacterProfile >         m_profiles;
    std::vector< CharacterAssetEntry >              m_characterSources;
    CharacterAssetEntry                            m_selectedSource;
    AbilitySystemComponentAssetEntry               m_targetASCSource;
    std::string                                    m_draftASCId;
    std::string                                    m_backupPath;
    std::size_t                                    m_ascValueBegin  = 0;
    std::size_t                                    m_ascValueEnd    = 0;
    int                                            m_selected       = -1;
};
