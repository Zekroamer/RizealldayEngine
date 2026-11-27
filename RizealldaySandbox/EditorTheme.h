#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

// Editor colour themes (Options > Theme). Pure data + helpers, no ImGui: EditorSuite::ApplyEditorTheme maps a
// palette onto ImGuiStyle. Every theme is a dark theme with one accent colour, like the original "Carbon" look.

struct ThemeColor {
	float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

struct EditorThemePalette {
	const char* name;
	ThemeColor text;
	ThemeColor textDisabled;
	ThemeColor bgDark;   // child windows, fields, title and menu bars
	ThemeColor bgPanel;  // windows
	ThemeColor bgRaised; // buttons, headers, selected tabs
	ThemeColor bgHover;
	ThemeColor bgActive;
	ThemeColor popup;
	ThemeColor accent;   // check marks, active grabs, tab overline, focus
	ThemeColor border;
};

inline constexpr EditorThemePalette kEditorThemes[] = {
	// The original editor look: neutral greys, blue accent
	{ "Rizeallday Carbon",
		{ 0.902f, 0.902f, 0.918f, 1.0f }, { 0.502f, 0.502f, 0.533f, 1.0f },
		{ 0.098f, 0.098f, 0.106f, 1.0f }, { 0.137f, 0.137f, 0.145f, 1.0f }, { 0.180f, 0.180f, 0.192f, 1.0f },
		{ 0.235f, 0.235f, 0.251f, 1.0f }, { 0.290f, 0.290f, 0.310f, 1.0f }, { 0.118f, 0.118f, 0.126f, 0.98f },
		{ 0.231f, 0.510f, 0.965f, 1.0f }, { 0.067f, 0.067f, 0.075f, 1.0f } },
	// Near black with a violet accent: for dark rooms and long sessions
	{ "Deep Obsidian",
		{ 0.902f, 0.902f, 0.941f, 1.0f }, { 0.475f, 0.475f, 0.533f, 1.0f },
		{ 0.055f, 0.055f, 0.067f, 1.0f }, { 0.078f, 0.078f, 0.094f, 1.0f }, { 0.110f, 0.110f, 0.133f, 1.0f },
		{ 0.149f, 0.149f, 0.180f, 1.0f }, { 0.188f, 0.188f, 0.227f, 1.0f }, { 0.067f, 0.067f, 0.082f, 0.98f },
		{ 0.545f, 0.361f, 0.965f, 1.0f }, { 0.020f, 0.020f, 0.027f, 1.0f } },
	// Blue-grey with a teal accent: softer contrast
	{ "Studio Slate",
		{ 0.886f, 0.910f, 0.941f, 1.0f }, { 0.486f, 0.541f, 0.600f, 1.0f },
		{ 0.106f, 0.129f, 0.157f, 1.0f }, { 0.133f, 0.165f, 0.200f, 1.0f }, { 0.169f, 0.208f, 0.251f, 1.0f },
		{ 0.212f, 0.263f, 0.314f, 1.0f }, { 0.255f, 0.314f, 0.376f, 1.0f }, { 0.122f, 0.149f, 0.180f, 0.98f },
		{ 0.078f, 0.722f, 0.651f, 1.0f }, { 0.071f, 0.090f, 0.110f, 1.0f } },
};
inline constexpr int kEditorThemeCount = static_cast<int>(sizeof(kEditorThemes) / sizeof(kEditorThemes[0]));

/// The theme with this name; the first one (Carbon) for an unknown or empty name
inline const EditorThemePalette& FindEditorTheme(const char* name)
{
	for (const EditorThemePalette& theme : kEditorThemes) {
		if (name && std::strcmp(theme.name, name) == 0) return theme;
	}
	return kEditorThemes[0];
}

/// WCAG contrast ratio of two opaque colours (1 = same, 21 = black on white)
inline float ThemeContrastRatio(const ThemeColor& a, const ThemeColor& b)
{
	const auto luminance = [](const ThemeColor& c) {
		const auto channel = [](float v) { return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
		return 0.2126f * channel(c.r) + 0.7152f * channel(c.g) + 0.0722f * channel(c.b);
	};
	const float la = luminance(a), lb = luminance(b);
	return ((std::max)(la, lb) + 0.05f) / ((std::min)(la, lb) + 0.05f);
}
