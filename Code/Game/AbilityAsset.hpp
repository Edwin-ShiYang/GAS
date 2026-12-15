#pragma once

#include <string>

class AbilityAsset
{
public:
	static constexpr int SCHEMA_VERSION = 1;

	static bool Create( std::string const& displayName, std::string const& definitionXml, AbilityAsset& asset, std::string& error );
	static bool Parse( std::string const& xml, AbilityAsset& asset, std::string& error );

	bool SetDisplayName( std::string const& displayName, std::string& error );
	bool SetDefinitionXml( std::string const& definitionXml, std::string& error );
	bool Serialize( std::string& xml, std::string& error ) const;

	std::string const& GetId() const;
	std::string const& GetDisplayName() const;
	std::string const& GetAbilityTag() const;
	std::string const& GetDefinitionXml() const;
	int                GetVersion() const;

private:
	std::string m_id;
	std::string m_displayName;
	std::string m_abilityTag;
	std::string m_definitionXml;
	std::string m_beforeName;
	std::string m_afterName;
	std::string m_afterDefinition;
	bool        m_wrapperHasDefaultNamespace = false;
};
