#include "Game/ProjectileDefinition.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Core/ErrorWarningAssert.hpp"
#include "Engine/Core/StringUtils.hpp"

//-----------------------------------------------------------------------------------------------
#include <cmath>
#include <string>

//-----------------------------------------------------------------------------------------------
std::vector< ProjectileDefinition* > ProjectileDefinition::s_definitions;

//-----------------------------------------------------------------------------------------------
void ProjectileDefinition::InitializeDefinitions()
{
	std::string const filePath = "Data/Definitions/ProjectileDefinitions.xml";

	XmlDocument document;
	XmlResult const result = document.LoadFile( filePath.c_str() );

	GUARANTEE_OR_DIE( result == XML_SUCCESS, Stringf( "Failed to load ProjectileDefinitions: %s", filePath.c_str() ) );

	XmlElement const* rootElement = document.RootElement();

	GUARANTEE_OR_DIE( rootElement != nullptr, Stringf( "Missing root element in '%s'", filePath.c_str() ) );

	XmlElement const* projectileElement = rootElement->FirstChildElement();

	while ( projectileElement )
	{
		std::string const elementName = projectileElement->Name();

		GUARANTEE_OR_DIE( elementName == "ProjectileDefinition", Stringf( "Unexpected element '%s' in '%s'", elementName.c_str(), filePath.c_str() ) );

		ProjectileDefinition* definition = new ProjectileDefinition();
		definition->LoadFromXmlElement( *projectileElement );

		for ( ProjectileDefinition const* existingDefinition : s_definitions )
		{
			if ( !existingDefinition )
			{
				continue;
			}

			GUARANTEE_OR_DIE( existingDefinition->m_id != definition->m_id, Stringf( "Duplicate ProjectileDefinition id '%s'", definition->m_id.c_str() ) );
		}

		s_definitions.push_back( definition );
		projectileElement = projectileElement->NextSiblingElement();
	}
}

//-----------------------------------------------------------------------------------------------
ProjectileDefinition const& ProjectileDefinition::GetDefinitionById( std::string const& id )
{
	for ( ProjectileDefinition const* definition : s_definitions )
	{
		if ( definition && definition->m_id == id )
		{
			return *definition;
		}
	}

	ERROR_AND_DIE( Stringf( "ProjectileDefinition '%s' was not found", id.c_str() ) );
}

//-----------------------------------------------------------------------------------------------
void ProjectileDefinition::LoadFromXmlElement( XmlElement const& element )
{
	m_id = ParseXmlAttribute( element, "id", m_id );
	m_duration = ParseXmlAttribute( element, "duration", m_duration );
	m_speed = ParseXmlAttribute( element, "speed", m_speed );
	m_collisionRadius = ParseXmlAttribute( element, "collisionRadius", m_collisionRadius );

	GUARANTEE_OR_DIE( !m_id.empty(), "ProjectileDefinition requires a non-empty id" );
	GUARANTEE_OR_DIE( std::isfinite( m_duration ) && m_duration > 0.f, Stringf( "ProjectileDefinition '%s' requires a finite duration greater than zero", m_id.c_str() ) );
	GUARANTEE_OR_DIE( std::isfinite( m_speed ) && m_speed > 0.f, Stringf( "ProjectileDefinition '%s' requires a finite speed greater than zero", m_id.c_str() ) );
	GUARANTEE_OR_DIE( std::isfinite( m_collisionRadius ) && m_collisionRadius > 0.f, Stringf( "ProjectileDefinition '%s' requires a finite collisionRadius greater than zero", m_id.c_str() ) );

	XmlElement const* billboardElement = element.FirstChildElement( "Billboard" );
	XmlElement const* staticMeshElement = element.FirstChildElement( "StaticMesh" );

	GUARANTEE_OR_DIE( !( billboardElement && staticMeshElement ), Stringf( "ProjectileDefinition '%s' cannot contain both Billboard and StaticMesh", m_id.c_str() ) );

	m_visualType = ProjectileVisualType::INVALID;
	m_staticMeshId.clear();
	m_spriteSheetPath.clear();

	if ( billboardElement )
	{
		m_billboardType = ParseXmlAttribute( *billboardElement, "billboardType", "" );
		m_spriteSheetPath = ParseXmlAttribute( *billboardElement, "spriteSheetPath", "" );
		m_gridLayout = ParseXmlAttribute( *billboardElement, "gridLayout", IntVec2( 1, 1 ) );
		m_startFrame = ParseXmlAttribute( *billboardElement, "startFrame", 0 );
		m_endFrame = ParseXmlAttribute( *billboardElement, "endFrame", m_startFrame );
		m_framePerSecond = ParseXmlAttribute( *billboardElement, "framePerSecond", 1.f );
		m_playbackMode = ParseXmlAttribute( *billboardElement, "playbackMode", "" );

		GUARANTEE_OR_DIE( !m_spriteSheetPath.empty(), Stringf( "ProjectileDefinition '%s' requires Billboard.spriteSheetPath", m_id.c_str() ) );
		GUARANTEE_OR_DIE( m_gridLayout.x > 0 && m_gridLayout.y > 0, Stringf( "ProjectileDefinition '%s' requires a positive Billboard.gridLayout", m_id.c_str() ) );
		GUARANTEE_OR_DIE( m_startFrame >= 0 && m_endFrame >= m_startFrame, Stringf( "ProjectileDefinition '%s' has an invalid Billboard frame range", m_id.c_str() ) );
		GUARANTEE_OR_DIE( std::isfinite( m_framePerSecond ) && m_framePerSecond > 0.f, Stringf( "ProjectileDefinition '%s' requires a finite Billboard.framePerSecond greater than zero", m_id.c_str() ) );

		m_visualType = ProjectileVisualType::BILLBOARD;
	}
	else if ( staticMeshElement )
	{
		m_staticMeshId = ParseXmlAttribute( *staticMeshElement, "staticMeshId", "" );

		GUARANTEE_OR_DIE( !m_staticMeshId.empty(), Stringf( "ProjectileDefinition '%s' requires StaticMesh.staticMeshId", m_id.c_str() ) );

		m_visualType = ProjectileVisualType::MESH;
	}
}

//-----------------------------------------------------------------------------------------------
void ProjectileDefinition::ClearDefinitions()
{
	for ( ProjectileDefinition* definition : s_definitions )
	{
		delete definition;
	}

	s_definitions.clear();
}