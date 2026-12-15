#pragma once

#include "Engine/Core/Timer.hpp"

//-----------------------------------------------------------------------------------------------
class Game;

//-----------------------------------------------------------------------------------------------
class WaveManager
{
public:
	explicit WaveManager( Game* game );
	~WaveManager() = default;

	void Update();

	int GetCurrentWave() const;
	bool IsPreparingWave() const;
	float GetPreparationSecondsRemaining() const;
	bool IsAwaitingUpgrade() const;
	bool IsEliteWave() const;
	char const* GetWaveThemeName() const;
	int GetUpgradeChoiceCount() const;
	int GetRerollReward() const;
	bool CompleteUpgrade();

private:
	enum class Phase
	{
		Preparing,
		Fighting,
		AwaitingUpgrade
	};

	enum class Theme
	{
		Mixed,
		Melee,
		Ranged,
		Heavy
	};

private:
	void SpawnNextWave();

private:
	Game* m_game = nullptr;
	Timer m_nextWaveTimer;
	int m_currentWave = 0;
	bool m_isEliteWave = false;
	int m_upgradeChoiceCount = 1;
	int m_rerollReward = 0;
	Phase m_phase = Phase::Preparing;
	Theme m_waveTheme = Theme::Mixed;
	Theme m_previousNormalTheme = Theme::Mixed;
};
