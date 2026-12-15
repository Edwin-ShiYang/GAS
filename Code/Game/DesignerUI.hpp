#pragma once

#include <string>
#include <vector>

namespace DesignerUI
{
	enum class Tone
	{
		Text,
		Muted,
		Accent,
		Success,
		Warning,
		Error
	};

	class ScopedTheme
	{
	public:
		ScopedTheme();
		~ScopedTheme();
		ScopedTheme( ScopedTheme const& ) = delete;
		ScopedTheme& operator=( ScopedTheme const& ) = delete;
		ScopedTheme( ScopedTheme&& ) = delete;
		ScopedTheme& operator=( ScopedTheme&& ) = delete;

	private:
		int m_colorCount = 0;
		int m_varCount = 0;
	};

	void Text( Tone tone, char const* text );
	void WrappedText( Tone tone, char const* text );
	void SectionTitle( char const* text );
	bool PrimaryButton( char const* label, float width = 0.f, float height = 0.f );
	bool FloatProperty( char const* label, float& value, char const* format = "%.3f", float step = 0.f );
	bool ChoiceProperty( char const* label, std::string& value, std::vector< std::string > const& choices, char const* emptyLabel = "Choose..." );
}
