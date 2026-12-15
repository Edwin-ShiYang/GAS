#include "Game/Controller.hpp"

//-----------------------------------------------------------------------------------------------
Controller::Controller( Game* game, ActorHandle const& actorHandle )
    : m_game( game )
    , m_actorHandle( actorHandle )
{
}

//-----------------------------------------------------------------------------------------------
Actor* Controller::GetActor() const
{
	if ( !m_game )
	{
		return nullptr;
	}

	return m_game->GetActorByHandle( m_actorHandle );
}

//-----------------------------------------------------------------------------------------------
void Controller::SetEnabled( bool enabled )
{
    m_enable = enabled;
}