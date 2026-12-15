#pragma once

#include <cstddef>

#include "Engine/GameFramework/ActorHandle.hpp"
#include "Engine/Math/Vec3.hpp"

#include <memory>
#include <string>

class Character;
class Game;
class ImpactBehaviorDescriptor;

namespace tinyxml2
{
	class XMLElement;
}

// Impact actions own snapshots and do not depend on a cast or Animator remaining active.
struct ImpactBehaviorContext
{
	Game& m_game;
	ActorHandle m_source = ActorHandle::INVALID;
	ActorHandle m_directTarget = ActorHandle::INVALID;
	ActorHandle m_effectCauser = ActorHandle::INVALID;
	Vec3 m_impactPosition = Vec3::ZERO;
	Vec3 m_targetPositionAtImpact = Vec3::ZERO;
};

class ImpactBehaviorExecution
{
public:
	virtual ~ImpactBehaviorExecution() = default;
	virtual bool Execute( ImpactBehaviorContext const& context, std::string& error ) = 0;
};

class ImpactBehaviorDefinition
{
public:
	virtual ~ImpactBehaviorDefinition() = default;
	virtual bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) = 0;
	virtual bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const = 0;
	virtual bool IsEquivalent( ImpactBehaviorDefinition const& other ) const = 0;
	virtual std::unique_ptr< ImpactBehaviorExecution > Prepare( ImpactBehaviorContext const& context, std::string& error ) const = 0;
	virtual bool ValidateResources( std::string& error ) const
	{
		error.clear();
		return true;
	}
};

using ImpactBehaviorDefinitionPtr = std::shared_ptr< ImpactBehaviorDefinition const >;

struct ImpactActionDefinition
{
	ImpactBehaviorDescriptor const* m_descriptor = nullptr;
	ImpactBehaviorDefinitionPtr m_definition;
	bool IsEquivalent( ImpactActionDefinition const& other ) const;
};

Character* ResolveImpactSource( ImpactBehaviorContext const& context );
