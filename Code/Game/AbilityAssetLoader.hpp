#pragma once

#include <string>

struct AbilitySystemConfig;
class AbilityAssetLibrary;

class AbilityAssetLoader
{
public:
	static constexpr char DIRECTORY [] = "Data/Assets/Abilities";

	static bool Configure( AbilitySystemConfig& config, AbilityAssetLibrary const& assets, std::string& error );
};
