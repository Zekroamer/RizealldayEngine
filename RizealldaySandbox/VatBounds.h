#pragma once
#include "math/Vector3.h"
#include <string>

/// The bounds file of a Soft-body Vertex Animation Texture (OpenVAT / Houdini style, saved next to the textures):
/// { "vertexCount": 81, "frames": 16, "fps": 24, "min": [x, y, z], "max": [x, y, z] }
/// A texel's RGB (0..1) maps to an offset min + rgb * (max - min); column = VAT index, row = frame.
struct VatBounds {
	int vertexCount = 0;
	int frames = 0;
	float fps = 24.0f;
	Vector3 min{ 0.0f, 0.0f, 0.0f };
	Vector3 max{ 0.0f, 0.0f, 0.0f };

	float Duration() const { return fps > 0.0f ? frames / fps : 0.0f; }
};

/// False with a sentence for the user when the text is not a usable bounds file
bool ParseVatBounds(const std::string& text, VatBounds& out, std::string* why);
