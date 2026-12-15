#pragma once

#include <cstddef>

#include "Engine/GameFramework/ActorHandle.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

class Animator;
class Actor;
class Game;
class GameplayAbility;
struct AbilityWarning;
struct ConfiguredAnimationPlan;

namespace tinyxml2
{
	class XMLElement;
}

enum class AbilityBehaviorFieldType
{
	Float,
	Int,
	Bool,
	Text,
	Collection,
	BehaviorList
};

enum class AbilityBehaviorChoices
{
	None,
	AnimationEvents,
	Effects,
	GameplayTags,
	ActorCues,
	GameplayCues,
	Projectiles,
	IndicatorTextures
};

using AbilityBehaviorValue = std::variant< float, int, bool, std::string >;

struct AbilityBehaviorEntrySchema;

struct AbilityBehaviorField
{
	std::string m_id;
	std::string m_label;
	AbilityBehaviorFieldType m_type = AbilityBehaviorFieldType::Float;
	std::vector< std::string > m_xmlElementPath;
	std::string m_xmlAttribute;
	bool m_required = true;
	bool m_allowEmpty = false;
	std::optional< AbilityBehaviorValue > m_defaultValue;
	std::optional< double > m_minValue;
	std::optional< double > m_maxValue;
	std::string m_unit;
	std::vector< std::string > m_choices;
	AbilityBehaviorChoices m_choiceSource = AbilityBehaviorChoices::None;

	std::string m_entryElement;
	std::size_t m_minEntries = 0;
	std::optional< std::size_t > m_maxEntries;
	std::vector< AbilityBehaviorField > m_children;
	std::vector< AbilityBehaviorEntrySchema > m_entryTypes;

	std::string m_group;
	std::string m_entryLabelFieldId;
	std::string m_uniqueEntryFieldId;
};

struct AbilityBehaviorEntrySchema
{
	std::string m_typeName;
	std::string m_displayName;
	std::vector< AbilityBehaviorField > m_fields;
};

namespace AbilityBehaviorSchema
{
	AbilityBehaviorEntrySchema const* FindEntrySchema( AbilityBehaviorField const& field, std::string_view typeName );
	bool IsXmlNameValid( std::string const& name );
	bool ValidateMetadata( std::vector< AbilityBehaviorField > const& fields, std::string& error );
	bool ValidateXml( std::vector< AbilityBehaviorField > const& fields, tinyxml2::XMLElement const& element, std::string& error );
}

struct AbilityBehaviorTimedEvent
{
	double m_animationSeconds = 0.0;
	std::uint32_t m_token = 0;
};

struct AbilityBehaviorApproach
{
	float m_range = 0.f;
	float m_angleDegrees = 0.f;
};

enum class AbilityBehaviorSignalType
{
	Advance,
	PrepareEvent,
	ExecuteEvent,
	PrepareTimedEvent,
	ExecuteTimedEvent,
	Update,
	AfterMovement
};

struct AbilityBehaviorSignal
{
	AbilityBehaviorSignalType m_type = AbilityBehaviorSignalType::Update;
	double m_animationSeconds = 0.0;
	std::string m_eventName;
	std::uint32_t m_token = 0;
};

enum class AbilityBehaviorStopReason
{
	Completed,
	Canceled,
	Failed,
	SourceDestroyed
};

struct AbilityBehaviorContext
{
	GameplayAbility& m_ability;
	Game& m_game;
	Animator& m_animator;
	ConfiguredAnimationPlan const& m_animation;
	ActorHandle m_source = ActorHandle::INVALID;
	ActorHandle m_target = ActorHandle::INVALID;
	std::function< bool() > m_isCurrentCast;
	bool m_animationFinished = false;
};

struct AbilityBehaviorTimelineMarker
{
	std::uint32_t           m_token = 0;
	std::string             m_label;
	std::string             m_fieldId;
	std::string             m_eventName;
	std::optional< double > m_authoredTimeSeconds;
};

struct AbilityBehaviorTimelineSpan
{
	std::string m_label;
	std::uint32_t m_startToken = 0;
	std::uint32_t m_endToken = 0;
};

struct AbilityBehaviorTimelineDescription
{
	std::vector< AbilityBehaviorTimelineMarker > m_markers;
	std::vector< AbilityBehaviorTimelineSpan > m_spans;
};

class AbilityBehaviorDefinition
{
public:
	virtual ~AbilityBehaviorDefinition() = default;

	virtual bool ReadFromXml( tinyxml2::XMLElement const& element, std::string& error ) = 0;
	virtual bool IsEquivalent( AbilityBehaviorDefinition const& other ) const = 0;
	virtual void CollectAnimationEvents( std::vector< std::string >& events ) const = 0;
	virtual bool BuildTimeline( ConfiguredAnimationPlan const& animation, std::vector< AbilityBehaviorTimedEvent >& timedEvents, std::string& error ) const = 0;
	virtual AbilityBehaviorTimelineDescription DescribeTimeline() const { return {}; }

	virtual bool ValidateAuthoringXml( tinyxml2::XMLElement const& element, std::string& error ) const
	{
		( void ) element;
		error.clear();
		return true;
	}

	virtual bool ValidateResources( std::string& error ) const
	{
		error.clear();
		return true;
	}

	virtual bool ValidateSource( Actor const& source, std::string& error ) const
	{
		( void ) source;
		error.clear();
		return true;
	}

	virtual bool RequiresDyingSource() const noexcept { return false; }

	virtual bool RequiresTarget() const noexcept
	{
		return false;
	}

	virtual bool ReplacesMovementCommand() const noexcept { return false; }

	virtual std::optional< AbilityBehaviorApproach > GetApproach() const
	{
		return std::nullopt;
	}

	virtual std::optional< float > GetStartFacingToleranceDegrees() const noexcept
	{
		return std::nullopt;
	}

	virtual std::string_view GetExclusiveGroup() const noexcept
	{
		return {};
	}
};

using AbilityBehaviorDefinitionPtr = std::shared_ptr< AbilityBehaviorDefinition const >;

class AbilityBehaviorRuntime
{
public:
	virtual ~AbilityBehaviorRuntime() = default;
	AbilityBehaviorRuntime( AbilityBehaviorRuntime const& ) = delete;
	AbilityBehaviorRuntime& operator=( AbilityBehaviorRuntime const& ) = delete;
	AbilityBehaviorRuntime( AbilityBehaviorRuntime&& ) = delete;
	AbilityBehaviorRuntime& operator=( AbilityBehaviorRuntime&& ) = delete;

	AbilityBehaviorDefinitionPtr const& GetDefinition() const
	{
		return m_definition;
	}

	virtual bool Prepare( AbilityBehaviorContext const& context, std::string& error ) = 0;
	virtual bool Handle( AbilityBehaviorSignal const& signal, AbilityBehaviorContext const& context, std::string& error ) = 0;
	virtual void Stop( AbilityBehaviorStopReason reason ) noexcept = 0;

	virtual bool RequestsCompletion() const noexcept { return false; }
	virtual bool IsRecoveryReady() const noexcept { return false; }
	virtual std::optional< double > GetPendingWorkTime() const noexcept { return std::nullopt; }

	virtual void DebugRender( AbilityBehaviorContext const& context ) const
	{
		( void ) context;
	}

	virtual void CollectWarnings( AbilityBehaviorContext const&, std::vector< AbilityWarning >& ) const
	{
	}

protected:
	explicit AbilityBehaviorRuntime( AbilityBehaviorDefinitionPtr definition ) : m_definition( std::move( definition ) )
	{
	}

private:
	AbilityBehaviorDefinitionPtr m_definition;
};
