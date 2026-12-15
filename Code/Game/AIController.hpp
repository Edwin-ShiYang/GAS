#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/Controller.hpp"

//-----------------------------------------------------------------------------------------------
#include "Engine/Math/Vec2.hpp"

//-----------------------------------------------------------------------------------------------
class AIController : public Controller
{
public:
	AIController( Game* game, ActorHandle const& actorHandle );
	~AIController() = default;
	void Update();
	void RenderDebug() const;
	Vec2 GetPreferredVelocity() const { return m_preferredVelocity; }

private:
	void ClearTarget();

	ActorHandle m_targetHandle = ActorHandle::INVALID;
	Vec2 m_preferredVelocity = Vec2::ZERO;
	bool m_isHolding = false;
};
