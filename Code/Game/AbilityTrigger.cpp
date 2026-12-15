#include "Game/AbilityTrigger.hpp"
#include "Game/ConfiguredAbilityAnimation.hpp"
#include "ThirdParty/TinyXML2/tinyxml2.h"

#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

namespace
{
	struct TriggerTimeRange
	{
		float m_earliest;
		float m_latest;
	};

	bool ReadTriggerTimeRange( AbilityTrigger const& trigger, TriggerTimeRange& range, std::string& error )
	{
		if ( trigger.m_mode == AbilityTriggerMode::AnimationTime )
		{
			if ( !std::isfinite( trigger.m_time ) || trigger.m_time < 0.f || trigger.m_time > AbilityTriggers::MAX_EXECUTION_SECONDS )
			{
				error = "Trigger time must be a finite number from 0 to 3600 seconds.";
				return false;
			}
			range = { trigger.m_time, trigger.m_time };
			return true;
		}
		if ( trigger.m_mode != AbilityTriggerMode::AnimationEvent )
		{
			error = "Trigger mode must be Event or Time.";
			return false;
		}
		if ( trigger.m_event.empty() )
		{
			error = "Trigger requires an animation event name.";
			return false;
		}

		float const earliest = trigger.m_event == "AnimEnd" ? std::numeric_limits< float >::denorm_min() : 0.f;
		float const latest = trigger.m_event == "Activate" ? 0.f : static_cast< float >( AbilityTriggers::MAX_EXECUTION_SECONDS );
		range = { earliest, latest };
		return true;
	}
}

bool AbilityTrigger::operator==( AbilityTrigger const& other ) const
{
	return m_mode == other.m_mode && m_event == other.m_event && m_time == other.m_time;
}

bool AbilityTrigger::operator!=( AbilityTrigger const& other ) const
{
	return !( *this == other );
}

bool AbilityTriggers::Read( tinyxml2::XMLElement const& element, AbilityTriggerSlot const& slot, AbilityTrigger& trigger, std::string& error )
{
	AbilityTrigger candidate { slot.m_defaultMode, slot.m_defaultEvent, slot.m_defaultTime };
	std::string const prefix = slot.m_prefix;
	if ( char const* mode = element.Attribute( ( prefix + "Mode" ).c_str() ) )
	{
		if ( std::string_view( mode ) == "Event" )
			candidate.m_mode = AbilityTriggerMode::AnimationEvent;
		else if ( std::string_view( mode ) == "Time" )
			candidate.m_mode = AbilityTriggerMode::AnimationTime;
		else
		{
			error = prefix + "Mode must be Event or Time.";
			return false;
		}
	}
	if ( char const* event = element.Attribute( ( prefix + "Event" ).c_str() ) )
		candidate.m_event = event;
	if ( candidate.m_mode == AbilityTriggerMode::AnimationEvent && candidate.m_event.empty() )
	{
		error = prefix + "Event requires an animation event name.";
		return false;
	}
	if ( char const* time = element.Attribute( ( prefix + "Time" ).c_str() ) )
	{
		std::istringstream input( time );
		input.imbue( std::locale::classic() );
		double value = 0.0;
		if ( !( input >> value ) || !( input >> std::ws ).eof() || !std::isfinite( value ) || value < 0.0 || value > MAX_EXECUTION_SECONDS )
		{
			error = prefix + "Time must be a finite number from 0 to 3600 seconds.";
			return false;
		}
		candidate.m_time = static_cast< float >( value );
	}
	trigger = std::move( candidate );
	error.clear();
	return true;
}

bool AbilityTriggers::ValidateKnownOrder( AbilityTrigger const& first, AbilityTrigger const& second, AbilityTriggerOrder order, char const* errorMessage, std::string& error )
{
	if ( order != AbilityTriggerOrder::Before && order != AbilityTriggerOrder::BeforeOrEqual )
	{
		error = "Trigger order must be Before or BeforeOrEqual.";
		return false;
	}
	TriggerTimeRange firstRange {};
	TriggerTimeRange secondRange {};
	if ( !ReadTriggerTimeRange( first, firstRange, error ) || !ReadTriggerTimeRange( second, secondRange, error ) )
		return false;

	bool const bothEvents = first.m_mode == AbilityTriggerMode::AnimationEvent && second.m_mode == AbilityTriggerMode::AnimationEvent;
	bool const firstEventAtOrAfterSecond = bothEvents && ( first.m_event == second.m_event || first.m_event == "AnimEnd" );
	bool const canBeBefore = !firstEventAtOrAfterSecond && firstRange.m_earliest < secondRange.m_latest;
	bool const canBeEqual = firstRange.m_earliest <= secondRange.m_latest && secondRange.m_earliest <= firstRange.m_latest;
	if ( canBeBefore || ( order == AbilityTriggerOrder::BeforeOrEqual && canBeEqual ) )
	{
		error.clear();
		return true;
	}

	error = errorMessage && *errorMessage ? errorMessage : "Ability triggers are in an invalid order.";
	return false;
}

void AbilityTriggers::AppendFields( std::vector< AbilityBehaviorField >& fields, AbilityTriggerSlot const& slot )
{
	auto field = [ &slot ] ( char const* suffix, AbilityBehaviorFieldType type )
		{
			AbilityBehaviorField result;
			result.m_id = std::string( slot.m_prefix ) + suffix;
			result.m_xmlAttribute = result.m_id;
			result.m_label = std::string( slot.m_label ) + " " + suffix;
			result.m_group = slot.m_label;
			result.m_type = type;
			result.m_required = false;
			return result;
		};
	auto mode = field( "Mode", AbilityBehaviorFieldType::Text );
	mode.m_defaultValue = std::string( slot.m_defaultMode == AbilityTriggerMode::AnimationEvent ? "Event" : "Time" );
	mode.m_choices = { "Event", "Time" };
	fields.push_back( std::move( mode ) );
	auto event = field( "Event", AbilityBehaviorFieldType::Text );
	event.m_defaultValue = std::string( slot.m_defaultEvent );
	event.m_allowEmpty = true;
	event.m_choiceSource = AbilityBehaviorChoices::AnimationEvents;
	fields.push_back( std::move( event ) );
	auto time = field( "Time", AbilityBehaviorFieldType::Float );
	time.m_defaultValue = slot.m_defaultTime;
	time.m_minValue = 0.0;
	time.m_maxValue = MAX_EXECUTION_SECONDS;
	time.m_unit = "animation s";
	fields.push_back( std::move( time ) );
}

//-----------------------------------------------------------------------------------------------
AbilityBehaviorTimelineMarker AbilityTriggers::DescribeMarker( AbilityTriggerSlot const& slot, AbilityTrigger const& trigger, std::uint32_t token )
{
	std::string const prefix = slot.m_prefix;
	if ( trigger.m_mode == AbilityTriggerMode::AnimationEvent )
		return { token, slot.m_label, prefix + "Event", trigger.m_event };

	return { token, slot.m_label, prefix + "Time", {}, static_cast< double >( trigger.m_time ) };
}

void AbilityTriggers::CollectEvents( AbilityTrigger const& trigger, std::vector< std::string >& events )
{
	if ( trigger.m_mode == AbilityTriggerMode::AnimationEvent )
		events.push_back( trigger.m_event );
}

bool AbilityTriggers::ResolveTime( AbilityTrigger const& trigger, ConfiguredAnimationPlan const& animation, double& seconds, std::string& error )
{
	double value = trigger.m_time;
	if ( trigger.m_mode == AbilityTriggerMode::AnimationEvent )
	{
		auto const found = animation.m_eventTimes.find( trigger.m_event );
		if ( trigger.m_event.empty() || found == animation.m_eventTimes.end() )
		{
			error = "Missing trigger animation event '" + trigger.m_event + "'.";
			return false;
		}
		value = found->second;
	}
	if ( !std::isfinite( value ) || value < 0.0 || value > MAX_EXECUTION_SECONDS )
	{
		error = "Trigger must resolve within 0 to 3600 seconds.";
		return false;
	}
	seconds = static_cast< float >( value );
	error.clear();
	return true;
}

bool AbilityTriggers::AppendPoint( AbilityTrigger const& trigger, ConfiguredAnimationPlan const& animation, std::uint32_t token, std::vector< AbilityBehaviorTimedEvent >& points, double& seconds, std::string& error )
{
	if ( !ResolveTime( trigger, animation, seconds, error ) )
		return false;
	points.push_back( { seconds, token } );
	return true;
}

bool AbilityTriggers::IsPrepare( AbilityBehaviorSignal const& signal, std::uint32_t token )
{
	return signal.m_type == AbilityBehaviorSignalType::PrepareTimedEvent && signal.m_token == token;
}

bool AbilityTriggers::IsExecute( AbilityBehaviorSignal const& signal, std::uint32_t token )
{
	return signal.m_type == AbilityBehaviorSignalType::ExecuteTimedEvent && signal.m_token == token;
}
