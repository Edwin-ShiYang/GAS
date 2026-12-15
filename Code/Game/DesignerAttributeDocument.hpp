#pragma once

#include "Game/AbilitySystemComponentAssetLibrary.hpp"
#include "Game/CharacterAssetLibrary.hpp"

#include <cstddef>
#include <string>
#include <vector>

struct DesignerAttributeRole
{
    std::string m_characterId;
    std::string m_ascName;
};

struct DesignerAttributeValue
{
    std::string m_name;
    float       m_savedValue = 0.f;
    float       m_value      = 0.f;
};

class DesignerAttributeDocument
{
public:
    explicit DesignerAttributeDocument( std::string const& characterDirectory = "", std::string const& attributeDirectory = "" );

    bool Load( std::string& error );
    bool Select( int index, std::string& error );
    bool SetValue( int index, float value, std::string& error );
    bool BuildPreviewXml( std::string& preview, std::string& error ) const;
    bool Save( std::string& error );

    void ResetValue( int index );
    void Discard();

    bool HasSelection() const;
    bool IsModified() const;
    bool RequiresRestart() const;
    bool TryGetLoadedValue( int index, float& value ) const;
    int  GetSelectedIndex() const;
    int  GetChangeCount() const;

    std::vector< DesignerAttributeRole > const&  GetRoles() const;
    std::vector< DesignerAttributeValue > const& GetValues() const;
    std::vector< std::string > const&            GetSharedCharacters() const;
    AbilitySystemComponentAssetEntry const*     GetSelectedAsset() const;
    std::string const&                          GetBackupPath() const;

private:
    struct ValueSpan
    {
        std::size_t m_begin = 0;
        std::size_t m_end   = 0;
    };

    bool ReadRoles( std::string& error );
    bool ReadSelection( int index, std::string& error );
    bool ReadValues( std::string& error );
    bool VerifyCharacterSource( CharacterAssetLibrary const& current, std::string& error ) const;
    bool VerifyRoleCatalog( CharacterAssetLibrary const& current, std::string& error ) const;
    void ReadSharedCharacters( CharacterAssetLibrary const& current );

    CharacterAssetLibrary                m_characterAssets;
    AbilitySystemComponentAssetLibrary   m_attributeAssets;
    std::vector< DesignerAttributeRole >  m_roles;
    std::vector< CharacterAssetEntry >    m_roleSources;
    std::vector< DesignerAttributeValue > m_values;
    std::vector< ValueSpan >              m_valueSpans;
    std::vector< std::string >            m_sharedCharacters;
    AbilitySystemComponentAssetEntry      m_selectedAsset;
    int                                  m_selected = -1;
    std::string                          m_backupPath;
};
