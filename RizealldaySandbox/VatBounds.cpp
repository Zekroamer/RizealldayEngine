#include "VatBounds.h"
#include "SceneJson.h"
#include <cmath>

bool ParseVatBounds(const std::string& text, VatBounds& out, std::string* why)
{
	const auto fail = [&](const char* message) {
		if (why) *why = message;
		return false;
	};
	const auto root = SceneJson::Parse(text);
	if (!root || !root->is_object()) return fail("The VAT bounds file is not valid JSON.");
	const auto vec3 = [&](const char* key, Vector3& v) {
		const auto it = root->find(key);
		if (it == root->end() || !it->is_array() || it->size() != 3) return false;
		for (const auto& c : *it) {
			if (!c.is_number()) return false;
		}
		v = { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>() };
		return true;
	};
	const auto integer = [&](const char* key, int& v) {
		const auto it = root->find(key);
		if (it == root->end() || !it->is_number()) return false;
		v = static_cast<int>(it->get<double>());
		return true;
	};
	VatBounds bounds;
	if (!integer("vertexCount", bounds.vertexCount) || bounds.vertexCount <= 0) return fail("The VAT bounds file needs \"vertexCount\" (how many vertices the bake has).");
	if (!integer("frames", bounds.frames) || bounds.frames <= 0) return fail("The VAT bounds file needs \"frames\" (how many rows the texture has).");
	if (const auto fps = root->find("fps"); fps != root->end()) {
		if (!fps->is_number() || fps->get<double>() <= 0.0) return fail("\"fps\" in the VAT bounds file must be above 0.");
		bounds.fps = fps->get<float>();
	}
	if (!vec3("min", bounds.min) || !vec3("max", bounds.max)) return fail("The VAT bounds file needs \"min\" and \"max\" as [x, y, z].");
	if (bounds.max.x < bounds.min.x || bounds.max.y < bounds.min.y || bounds.max.z < bounds.min.z) return fail("\"max\" in the VAT bounds file is below \"min\".");
	out = bounds;
	return true;
}
