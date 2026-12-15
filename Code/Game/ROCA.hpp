#pragma once

//-----------------------------------------------------------------------------------------------
#include "Game/Game.hpp"

//-----------------------------------------------------------------------------------------------
class ROCA : public Game
{
	ROCA()  = default;
	~ROCA() = default;

	void StartUp() override;
	void ShutDown() override;

	void Update( float deltaSeconds ) override;
	void Render() const override;

	void BeginFrame() override;
	void EndFrame() override;
};

