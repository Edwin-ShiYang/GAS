#pragma once

#include "Engine/AbilitySystem/GameplayTagManager.hpp"
#include "Engine/GameFramework/ActorHandle.hpp"
#include "Engine/Math/Vec3.hpp"

#include <cmath>
#include <cstdint>
#include <optional>

struct PlayerAbilityRequest
{
	GameplayTag m_tag;
	std::optional< Vec3 > m_aimPoint;
	ActorHandle m_target = ActorHandle::INVALID;
};

class PlayerAbilityInputBuffer
{
public:
	bool BeginInputFrame( bool uiCaptured, bool mousePressed )
	{
		if ( uiCaptured || mousePressed )
		{
			Clear();
		}
		return !uiCaptured;
	}

	void Store( PlayerAbilityRequest const& request, double now )
	{
		if ( !std::isfinite( now ) || !request.m_tag.IsValid() )
		{
			Clear();
			return;
		}
		m_request = request;
		m_pressedAt = now;
		++m_revision;
	}

	PlayerAbilityRequest const* Peek( double now )
	{
		if ( m_request && ( !std::isfinite( now ) || now < m_pressedAt || now >= m_pressedAt + 0.15 ) )
		{
			Clear();
		}
		return m_request ? &*m_request : nullptr;
	}

	void Clear()
	{
		m_request.reset();
		++m_revision;
	}

	std::uint64_t GetRevision() const { return m_revision; }

	void ClearIfCurrent( std::uint64_t revision )
	{
		if ( revision == m_revision )
		{
			Clear();
		}
	}

private:
	std::optional< PlayerAbilityRequest > m_request;
	double m_pressedAt = 0.0;
	std::uint64_t m_revision = 0;
};
