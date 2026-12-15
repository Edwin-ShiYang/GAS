#pragma once

#include <string>
#include <vector>

namespace tinyxml2
{
	class XMLDocument;
	class XMLElement;
}

struct AbilityActionDefinition;

struct OnHitDraft
{
	std::string m_effectId;
	int m_sourceIndex = -1;
	bool operator==( OnHitDraft const& other ) const
	{
		return m_effectId == other.m_effectId && m_sourceIndex == other.m_sourceIndex;
	}
};

struct AbilityActionDraft
{
	std::string m_type;
	std::string m_xml;
	int m_sourceIndex = -1;
	bool operator==( AbilityActionDraft const& other ) const
	{
		return m_type == other.m_type && m_xml == other.m_xml && m_sourceIndex == other.m_sourceIndex;
	}
	bool operator!=( AbilityActionDraft const& other ) const
	{
		return !( *this == other );
	}
};

namespace DesignerAbilityActions
{
	bool Read( tinyxml2::XMLElement const& ability, std::vector< AbilityActionDraft >& actions, std::string& error );
	bool Patch( tinyxml2::XMLDocument& document, tinyxml2::XMLElement& ability, std::vector< AbilityActionDraft > const& actions );
	bool Resolve( std::vector< AbilityActionDraft > const& actions, std::vector< AbilityActionDefinition >& definitions, std::string& error );
	bool ReferencesEffect( AbilityActionDraft const& action, std::string const& effectId );
	void GetProjectileChoices( std::vector< std::string >& projectileIds, std::vector< std::string >& projectileCueTags );
	std::vector< std::string > Validate( std::vector< AbilityActionDraft > const& actions, std::vector< std::string > const& effects, std::vector< std::string > const& tags, std::vector< std::string > const& projectileIds, std::vector< std::string > const& projectileCueTags );
	void Reindex( std::vector< AbilityActionDraft >& actions );
}
