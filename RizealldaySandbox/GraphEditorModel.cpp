#include "GraphEditorModel.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <sstream>

// ---------------------------------------------------------------------------
// History
// ---------------------------------------------------------------------------
void GraphEditorModel::Reset(const NodeGraph& g)
{
	graph = g;
	selection.clear();
	dirty = false;
	history_ = { graph.ToJson() };
	current_ = 0;
	++revision_;
}

void GraphEditorModel::Commit()
{
	std::string now = graph.ToJson();
	if (!history_.empty() && history_[current_] == now) return;
	history_.resize(current_ + 1);
	history_.push_back(std::move(now));
	current_ = history_.size() - 1;
	constexpr size_t kMaxSteps = 200;
	if (history_.size() > kMaxSteps) {
		history_.erase(history_.begin());
		--current_;
	}
	dirty = true;
	++revision_;
}

bool GraphEditorModel::Undo()
{
	if (!CanUndo()) return false;
	--current_;
	NodeGraph::FromJson(history_[current_], graph, nullptr);
	selection.erase(std::remove_if(selection.begin(), selection.end(), [&](uint32_t id) { return !graph.Find(id); }), selection.end());
	dirty = true;
	++revision_;
	return true;
}

bool GraphEditorModel::Redo()
{
	if (!CanRedo()) return false;
	++current_;
	NodeGraph::FromJson(history_[current_], graph, nullptr);
	selection.erase(std::remove_if(selection.begin(), selection.end(), [&](uint32_t id) { return !graph.Find(id); }), selection.end());
	dirty = true;
	++revision_;
	return true;
}

// ---------------------------------------------------------------------------
// Editing
// ---------------------------------------------------------------------------
uint32_t GraphEditorModel::FindOutputNode() const
{
	for (const GraphNode& n : graph.nodes) {
		const NodeDef* def = NodeLibrary::Effects().Find(n.type);
		if (def && def->isOutput) return n.id;
	}
	return 0;
}

bool GraphEditorModel::IsOutputNode(uint32_t id) const
{
	const GraphNode* node = graph.Find(id);
	const NodeDef* def = node ? NodeLibrary::Effects().Find(node->type) : nullptr;
	return def && def->isOutput;
}

uint32_t GraphEditorModel::AddNode(const std::string& type, float x, float y)
{
	const uint32_t id = graph.AddNode(type, x, y, NodeLibrary::Effects());
	if (id != 0) {
		selection = { id };
		Commit();
	}
	return id;
}

uint32_t GraphEditorModel::AddNodeConnected(const std::string& type, float x, float y, uint32_t fromNode, const std::string& fromPin, bool fromIsOutput, std::string* why)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	const NodeDef* def = lib.Find(type);
	if (!def) {
		if (why) *why = "Unknown node.";
		return 0;
	}
	NodeGraph trial = graph;
	const uint32_t id = trial.AddNode(type, x, y, lib);
	std::string reason;
	bool linked = false;
	if (fromIsOutput) {
		for (const PinDef& pin : def->inputs) {
			if (trial.Connect(fromNode, fromPin, id, pin.name, lib, &reason)) {
				linked = true;
				break;
			}
		}
	} else {
		for (const PinDef& pin : def->outputs) {
			if (trial.Connect(id, pin.name, fromNode, fromPin, lib, &reason)) {
				linked = true;
				break;
			}
		}
	}
	if (!linked) {
		if (why) *why = reason.empty() ? std::string("This node has no pin that fits.") : reason;
		return 0;
	}
	graph = std::move(trial);
	selection = { id };
	Commit();
	return id;
}

bool GraphEditorModel::Connect(uint32_t fromNode, const std::string& fromPin, uint32_t toNode, const std::string& toPin, std::string* why)
{
	if (!graph.Connect(fromNode, fromPin, toNode, toPin, NodeLibrary::Effects(), why)) return false;
	Commit();
	return true;
}

void GraphEditorModel::Disconnect(uint32_t toNode, const std::string& toPin)
{
	if (!graph.LinkInto(toNode, toPin)) return;
	graph.Disconnect(toNode, toPin);
	Commit();
}

void GraphEditorModel::DeleteSelection()
{
	bool removed = false;
	for (uint32_t id : selection) {
		if (IsOutputNode(id) || !graph.Find(id)) continue;
		graph.RemoveNode(id);
		removed = true;
	}
	selection.erase(std::remove_if(selection.begin(), selection.end(), [&](uint32_t id) { return !graph.Find(id); }), selection.end());
	if (removed) Commit();
}

std::vector<uint32_t> GraphEditorModel::Duplicate()
{
	std::map<uint32_t, uint32_t> copies;
	std::vector<uint32_t> created;
	for (uint32_t id : selection) {
		const GraphNode* node = graph.Find(id);
		if (!node || IsOutputNode(id)) continue;
		GraphNode copy = *node;
		copy.id = graph.nextId++;
		copy.x += 40.0f;
		copy.y += 40.0f;
		copies[id] = copy.id;
		created.push_back(copy.id);
		graph.nodes.push_back(std::move(copy));
	}
	const std::vector<GraphLink> links = graph.links;
	for (const GraphLink& l : links) {
		auto from = copies.find(l.fromNode);
		auto to = copies.find(l.toNode);
		if (from != copies.end() && to != copies.end()) graph.links.push_back({ from->second, l.fromPin, to->second, l.toPin });
	}
	if (!created.empty()) {
		selection = created;
		Commit();
	}
	return created;
}

void GraphEditorModel::ReplaceWithTemplate(const NodeGraph& templateGraph)
{
	const std::vector<GraphParameter> old = graph.parameters;
	graph = templateGraph;
	for (const GraphParameter& p : old) {
		if (graph.parameters.size() >= kMaxGraphParameters) break;
		if (graph.FindParameter(p.name) < 0) graph.parameters.push_back(p);
	}
	selection.clear();
	Commit();
}

std::string GraphEditorModel::AddParameter(const std::string& name, PinType type)
{
	if (graph.parameters.size() >= kMaxGraphParameters) return {};
	const std::string base = name.empty() ? std::string("Parameter") : name;
	std::string unique = base;
	for (int i = 1; graph.FindParameter(unique) >= 0; ++i) unique = base + " " + std::to_string(i);
	const Vector4 value = type == PinType::Float4 ? Vector4{ 1.0f, 1.0f, 1.0f, 1.0f } : Vector4{ 1.0f, 0.0f, 0.0f, 0.0f };
	graph.parameters.push_back({ unique, type, value });
	Commit();
	return unique;
}

bool GraphEditorModel::RenameParameter(const std::string& fromName, const std::string& to, std::string* why)
{
	const auto fail = [&](const char* reason) {
		if (why) *why = reason;
		return false;
	};
	const std::string from = fromName; // a copy: callers often pass the parameter's own name, which changes below
	const int index = graph.FindParameter(from);
	if (index < 0) return fail("There is no such parameter.");
	if (to.find_first_not_of(" \t") == std::string::npos) return fail("A parameter needs a name.");
	if (to.find_first_of("=;") != std::string::npos) return fail("A name cannot contain = or ;.");
	if (to == from) return true;
	if (graph.FindParameter(to) >= 0) return fail("Another parameter already has this name.");
	graph.parameters[index].name = to;
	for (GraphNode& node : graph.nodes) {
		if (node.type != "Parameter") continue;
		if (auto it = node.texts.find("Name"); it != node.texts.end() && it->second == from) it->second = to;
	}
	Commit();
	return true;
}

bool GraphEditorModel::RemoveParameter(const std::string& name)
{
	const int index = graph.FindParameter(name);
	if (index < 0) return false;
	graph.parameters.erase(graph.parameters.begin() + index);
	Commit();
	return true;
}

bool GraphEditorModel::SetKeys(uint32_t node, const std::string& param, const std::vector<GraphKey>& keys)
{
	GraphNode* target = graph.FindMutable(node);
	if (!target) return false;
	WriteGraphKeys(*target, param, keys);
	Commit();
	return true;
}

// ---------------------------------------------------------------------------
// Search
// ---------------------------------------------------------------------------
namespace {
	std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}
}

std::vector<const NodeDef*> SearchNodes(const NodeLibrary& library, const std::string& query, uint32_t domain, const NodeSearchFilter& filter)
{
	std::vector<std::string> words;
	std::istringstream in(Lower(query));
	for (std::string w; in >> w;) words.push_back(w);
	std::vector<std::pair<int, const NodeDef*>> scored;
	for (const NodeDef& def : library.All()) {
		if (def.isOutput || !(def.domains & domain)) continue;
		if (filter.fromOutput) {
			const bool takes = std::any_of(def.inputs.begin(), def.inputs.end(), [&](const PinDef& p) { return CanConvert(*filter.fromOutput, p.type); });
			if (!takes) continue;
		}
		if (filter.intoInput) {
			const bool gives = std::any_of(def.outputs.begin(), def.outputs.end(), [&](const PinDef& p) { return CanConvert(p.type, *filter.intoInput); });
			if (!gives) continue;
		}
		const std::string name = Lower(def.type), category = Lower(def.category), tooltip = Lower(def.tooltip);
		int score = 0;
		bool all = true;
		for (const std::string& w : words) {
			if (name.rfind(w, 0) == 0) score += 100;
			else if (name.find(w) != std::string::npos) score += 60;
			else if (category.find(w) != std::string::npos) score += 30;
			else if (tooltip.find(w) != std::string::npos) score += 10;
			else {
				all = false;
				break;
			}
		}
		if (all) scored.push_back({ score, &def });
	}
	std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
	std::vector<const NodeDef*> out;
	for (const auto& [score, def] : scored) out.push_back(def);
	return out;
}

// ---------------------------------------------------------------------------
// Templates
// ---------------------------------------------------------------------------
NodeGraph MakeParticleTemplate(const std::string& name)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Particle;
	const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
	const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
	const auto one = [](float v) { return Vector4{ v, v, v, v }; };
	const auto link = [&](uint32_t from, const char* fromPin, uint32_t to, const char* toPin) { g.Connect(from, fromPin, to, toPin, lib, nullptr); };
	const auto param = [&](const char* paramName, PinType type, Vector4 value, float x, float y) {
		g.parameters.push_back({ paramName, type, value });
		const uint32_t id = add("Parameter", x, y);
		g.FindMutable(id)->texts["Name"] = paramName;
		return id;
	};
	const auto keys = [&](uint32_t id, const char* key, std::vector<GraphKey> k) { WriteGraphKeys(*g.FindMutable(id), key, k); };
	// Spawn nodes on the top rows, Update nodes below them; the outputs on the right
	const uint32_t spawn = add("Spawn Output", 250.0f, 0.0f);
	const uint32_t update = add("Update Output", 250.0f, 700.0f);

	if (name == "Fountain") {
		const uint32_t cone = add("Cone Direction", -700.0f, 0.0f);
		set(cone, "Angle", one(12.0f));
		const uint32_t speed = add("Random Range", -700.0f, 180.0f);
		set(speed, "Min", one(4.0f));
		set(speed, "Max", one(6.0f));
		const uint32_t velocity = add("Multiply", -400.0f, 60.0f);
		const uint32_t life = add("Random Range", -400.0f, 260.0f);
		set(life, "Min", one(1.5f));
		set(life, "Max", one(2.2f));
		link(cone, "Direction", velocity, "A");
		link(speed, "Value", velocity, "B");
		link(velocity, "Result", spawn, "Velocity");
		link(life, "Value", spawn, "Lifetime");
		const uint32_t gravity = add("Gravity", -400.0f, 700.0f);
		const uint32_t pull = param("Gravity", PinType::Float3, { 0.0f, -9.8f, 0.0f, 0.0f }, -700.0f, 760.0f);
		const uint32_t emitter = add("Emitter", -950.0f, 960.0f);
		const uint32_t split = add("Split", -700.0f, 960.0f);
		const uint32_t floor = add("Floor Collision", -150.0f, 760.0f);
		const uint32_t color = add("Gradient", -150.0f, 1000.0f);
		keys(color, "Gradient", { { 0.0f, { 0.6f, 0.85f, 1.6f, 1.0f } }, { 1.0f, { 0.3f, 0.5f, 1.0f, 0.0f } } });
		const uint32_t size = add("Curve", -150.0f, 1180.0f);
		keys(size, "Curve", { { 0.0f, { 0.25f, 0, 0, 0 } }, { 1.0f, { 0.08f, 0, 0, 0 } } });
		link(pull, "Value", gravity, "Acceleration");
		link(gravity, "Velocity", floor, "Velocity");
		link(emitter, "Position", split, "Value");
		link(split, "G", floor, "Height");
		link(floor, "Velocity", update, "Velocity");
		link(color, "RGBA", update, "Color");
		link(size, "Value", update, "Size");
	} else if (name == "Magic Swirl") {
		const uint32_t sphere = add("Sphere Shape", -700.0f, 0.0f);
		set(sphere, "Radius", one(1.0f));
		set(sphere, "Fill", one(1.0f)); // on the surface
		const uint32_t still = add("Vector3", -700.0f, 200.0f);
		set(still, "Value", { 0.0f, 0.3f, 0.0f, 0.0f });
		const uint32_t life = add("Random Range", -400.0f, 260.0f);
		set(life, "Min", one(1.5f));
		set(life, "Max", one(3.0f));
		link(sphere, "Position", spawn, "Position");
		link(still, "Value", spawn, "Velocity");
		link(life, "Value", spawn, "Lifetime");
		const uint32_t vortex = add("Vortex", -650.0f, 700.0f);
		set(vortex, "Pull", one(1.5f));
		const uint32_t spin = param("Spin", PinType::Float, one(3.0f), -950.0f, 760.0f);
		const uint32_t curl = add("Curl Noise", -400.0f, 700.0f);
		set(curl, "Strength", one(1.5f));
		const uint32_t drag = add("Drag", -150.0f, 700.0f);
		set(drag, "Amount", one(0.8f));
		const uint32_t color = add("Gradient", -150.0f, 940.0f);
		keys(color, "Gradient", { { 0.0f, { 1.6f, 0.4f, 2.4f, 0.0f } }, { 0.2f, { 1.6f, 0.4f, 2.4f, 1.0f } }, { 0.7f, { 0.3f, 1.4f, 2.4f, 0.8f } }, { 1.0f, { 0.2f, 0.6f, 1.6f, 0.0f } } });
		const uint32_t size = add("Curve", -150.0f, 1120.0f);
		keys(size, "Curve", { { 0.0f, { 0.0f, 0, 0, 0 } }, { 0.2f, { 0.18f, 0, 0, 0 } }, { 1.0f, { 0.0f, 0, 0, 0 } } });
		link(spin, "Value", vortex, "Spin");
		link(vortex, "Velocity", curl, "Velocity");
		link(curl, "Velocity", drag, "Velocity");
		link(drag, "Velocity", update, "Velocity");
		link(color, "RGBA", update, "Color");
		link(size, "Value", update, "Size");
	} else if (name == "Burst") {
		const uint32_t sphere = add("Sphere Shape", -950.0f, 0.0f);
		set(sphere, "Radius", one(0.2f));
		const uint32_t speed = add("Random Range", -950.0f, 200.0f);
		set(speed, "Min", one(3.0f));
		set(speed, "Max", one(8.0f));
		const uint32_t power = param("Speed", PinType::Float, one(1.0f), -950.0f, 380.0f);
		const uint32_t scaled = add("Multiply", -700.0f, 200.0f);
		const uint32_t velocity = add("Multiply", -400.0f, 60.0f);
		const uint32_t life = add("Random Range", -400.0f, 260.0f);
		set(life, "Min", one(0.6f));
		set(life, "Max", one(1.2f));
		link(sphere, "Position", spawn, "Position");
		link(speed, "Value", scaled, "A");
		link(power, "Value", scaled, "B");
		link(sphere, "Direction", velocity, "A");
		link(scaled, "Result", velocity, "B");
		link(velocity, "Result", spawn, "Velocity");
		link(life, "Value", spawn, "Lifetime");
		const uint32_t drag = add("Drag", -650.0f, 700.0f);
		set(drag, "Amount", one(2.5f));
		const uint32_t gravity = add("Gravity", -400.0f, 700.0f);
		set(gravity, "Acceleration", { 0.0f, -3.0f, 0.0f, 0.0f });
		const uint32_t color = add("Gradient", -150.0f, 900.0f);
		keys(color, "Gradient", { { 0.0f, { 4.0f, 3.0f, 1.2f, 1.0f } }, { 0.3f, { 3.0f, 0.9f, 0.2f, 1.0f } }, { 1.0f, { 0.4f, 0.05f, 0.02f, 0.0f } } });
		const uint32_t size = add("Curve", -150.0f, 1080.0f);
		keys(size, "Curve", { { 0.0f, { 0.4f, 0, 0, 0 } }, { 1.0f, { 0.05f, 0, 0, 0 } } });
		link(drag, "Velocity", gravity, "Velocity");
		link(gravity, "Velocity", update, "Velocity");
		link(color, "RGBA", update, "Color");
		link(size, "Value", update, "Size");
	} else if (name == "Rising Embers") {
		const uint32_t box = add("Box Shape", -700.0f, 0.0f);
		set(box, "Size", { 2.0f, 0.2f, 2.0f, 0.0f });
		const uint32_t rise = add("Vector3", -700.0f, 180.0f);
		set(rise, "Value", { 0.0f, 0.5f, 0.0f, 0.0f });
		const uint32_t size = add("Random Range", -700.0f, 360.0f);
		set(size, "Min", one(0.05f));
		set(size, "Max", one(0.15f));
		const uint32_t life = add("Random Range", -400.0f, 260.0f);
		set(life, "Min", one(2.0f));
		set(life, "Max", one(4.0f));
		link(box, "Position", spawn, "Position");
		link(rise, "Value", spawn, "Velocity");
		link(size, "Value", spawn, "Size");
		link(life, "Value", spawn, "Lifetime");
		const uint32_t wind = add("Wind", -650.0f, 700.0f);
		set(wind, "Strength", one(0.5f));
		const uint32_t windValue = param("Wind", PinType::Float3, { 0.5f, 1.5f, 0.0f, 0.0f }, -950.0f, 760.0f);
		const uint32_t curl = add("Curl Noise", -400.0f, 700.0f);
		set(curl, "Strength", one(1.0f));
		set(curl, "Frequency", one(0.8f));
		const uint32_t color = add("Gradient", -150.0f, 900.0f);
		keys(color, "Gradient", { { 0.0f, { 4.0f, 1.6f, 0.3f, 1.0f } }, { 0.6f, { 2.0f, 0.4f, 0.1f, 1.0f } }, { 1.0f, { 0.5f, 0.1f, 0.05f, 0.0f } } });
		link(windValue, "Value", wind, "Wind Velocity");
		link(wind, "Velocity", curl, "Velocity");
		link(curl, "Velocity", update, "Velocity");
		link(color, "RGBA", update, "Color");
	} else if (name == "Tornado Debris") {
		// Born on a ring at the bottom, thrown up, spun around the axis by a Vortex
		const uint32_t ring = add("Ring Shape", -700.0f, 0.0f);
		set(ring, "Radius", one(0.5f));
		const uint32_t up = add("Vector3", -950.0f, 200.0f);
		set(up, "Value", { 0.0f, 1.0f, 0.0f, 0.0f });
		const uint32_t rise = add("Random Range", -950.0f, 380.0f);
		set(rise, "Min", one(1.5f));
		set(rise, "Max", one(3.0f));
		const uint32_t velocity = add("Multiply", -700.0f, 260.0f);
		const uint32_t life = add("Random Range", -400.0f, 260.0f);
		set(life, "Min", one(1.6f));
		set(life, "Max", one(2.6f));
		link(ring, "Position", spawn, "Position");
		link(up, "Value", velocity, "A");
		link(rise, "Value", velocity, "B");
		link(velocity, "Result", spawn, "Velocity");
		link(life, "Value", spawn, "Lifetime");
		const uint32_t vortex = add("Vortex", -650.0f, 700.0f);
		set(vortex, "Pull", one(0.8f));
		const uint32_t spin = param("Spin", PinType::Float, one(5.0f), -950.0f, 760.0f);
		const uint32_t drag = add("Drag", -400.0f, 700.0f);
		set(drag, "Amount", one(0.3f));
		const uint32_t color = add("Gradient", -150.0f, 900.0f);
		keys(color, "Gradient", { { 0.0f, { 0.6f, 2.2f, 1.0f, 0.0f } }, { 0.15f, { 0.6f, 2.2f, 1.0f, 0.9f } }, { 0.8f, { 0.3f, 1.2f, 0.6f, 0.6f } }, { 1.0f, { 0.2f, 0.6f, 0.3f, 0.0f } } });
		const uint32_t size = add("Curve", -150.0f, 1080.0f);
		keys(size, "Curve", { { 0.0f, { 0.02f, 0, 0, 0 } }, { 0.3f, { 0.05f, 0, 0, 0 } }, { 1.0f, { 0.015f, 0, 0, 0 } } });
		link(spin, "Value", vortex, "Spin");
		link(vortex, "Velocity", drag, "Velocity");
		link(drag, "Velocity", update, "Velocity");
		link(color, "RGBA", update, "Color");
		link(size, "Value", update, "Size");
	}
	return g;
}

NodeGraph MakeMeshTemplate(const std::string& name)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Mesh;
	const uint32_t out = g.AddNode("Mesh Output", 250.0f, 0.0f, lib);
	if (name == "Solid Color") {
		const uint32_t color = g.AddNode("Color", -150.0f, 0.0f, lib);
		g.FindMutable(color)->values["Color"] = { 0.9f, 0.35f, 0.2f, 1.0f };
		g.Connect(color, "RGB", out, "Base Color", lib, nullptr);
	} else if (name == "Anime Skin") {
		// Unlit cel-shaded skin: Key Light -> Dot(World Normal) -> shadow push -> Ramp -> x Key Light Color -> Base Color
		g.FindMutable(out)->values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Unlit
		const uint32_t keyLight = g.AddNode("Key Light", -700.0f, -120.0f, lib);
		const uint32_t normal = g.AddNode("World Normal", -700.0f, 60.0f, lib);
		const uint32_t ndotl = g.AddNode("Dot", -480.0f, -40.0f, lib);
		const uint32_t shadowPush = g.AddNode("Lerp", -280.0f, -40.0f, lib);
		g.FindMutable(shadowPush)->values["A"] = { -1.0f, -1.0f, -1.0f, -1.0f };
		const uint32_t ramp = g.AddNode("Ramp", -60.0f, -40.0f, lib);
		g.FindMutable(ramp)->values["Shadow Color"] = { 0.62f, 0.44f, 0.50f, 1.0f };
		g.FindMutable(ramp)->values["Mid Color"] = { 0.92f, 0.78f, 0.72f, 1.0f };
		g.FindMutable(ramp)->values["Lit Color"] = { 1.00f, 0.90f, 0.84f, 1.0f };
		g.FindMutable(ramp)->values["Shadow To Mid"] = { 0.0f, 0.0f, 0.0f, 0.0f };
		g.FindMutable(ramp)->values["Mid To Lit"] = { 0.45f, 0.0f, 0.0f, 0.0f };
		g.FindMutable(ramp)->values["Softness"] = { 0.05f, 0.0f, 0.0f, 0.0f };
		const uint32_t tint = g.AddNode("Multiply", 110.0f, -40.0f, lib);
		g.Connect(normal, "World Normal", ndotl, "A", lib, nullptr);
		g.Connect(keyLight, "Direction", ndotl, "B", lib, nullptr);
		g.Connect(ndotl, "Result", shadowPush, "B", lib, nullptr);
		g.Connect(keyLight, "Shadow", shadowPush, "Alpha", lib, nullptr);
		g.Connect(shadowPush, "Result", ramp, "NdotL", lib, nullptr);
		g.Connect(ramp, "Color", tint, "A", lib, nullptr);
		g.Connect(keyLight, "Color", tint, "B", lib, nullptr);
		g.Connect(tint, "Result", out, "Base Color", lib, nullptr);
	} else if (name == "Dissolve") {
		// Noise decides where the surface goes first; the band just above the cut glows. Amount loops every second
		// until something drives it (a Parameter, later); Masked cuts the holes in the shadow and outline too.
		g.FindMutable(out)->values["Blend Mode"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		const uint32_t noise = g.AddNode("Noise", -620.0f, 0.0f, lib);
		const uint32_t dissolve = g.AddNode("Dissolve", -380.0f, 0.0f, lib);
		g.FindMutable(dissolve)->values["Edge Width"] = { 0.08f, 0.0f, 0.0f, 0.0f };
		const uint32_t glow = g.AddNode("Color", -380.0f, 220.0f, lib);
		g.FindMutable(glow)->values["Color"] = { 4.0f, 1.4f, 0.3f, 1.0f };
		const uint32_t edge = g.AddNode("Multiply", -120.0f, 160.0f, lib);
		g.Connect(noise, "Noise", dissolve, "Mask", lib, nullptr);
		g.Connect(dissolve, "Opacity", out, "Opacity", lib, nullptr);
		g.Connect(dissolve, "Edge", edge, "A", lib, nullptr);
		g.Connect(glow, "RGB", edge, "B", lib, nullptr);
		g.Connect(edge, "Result", out, "Emissive", lib, nullptr);
	} else if (name == "VAT Playback") {
		// Choose the position texture and the bounds file on the VAT Sample node; the mesh needs its second UV set
		const uint32_t vat = g.AddNode("VAT Sample", -300.0f, 320.0f, lib);
		g.Connect(vat, "Offset", out, "Vertex Offset", lib, nullptr);
		g.Connect(vat, "Normal", out, "Vertex Normal", lib, nullptr);
	} else if (name == "Tornado Wind") {
		// Unlit, additive wind streaks that wind up a funnel model (UV x around, y up), fading towards the top;
		// the top sways. Speed and Wind Color are parameters (Inspector, scripts, Timeline).
		GraphNode& o = *g.FindMutable(out);
		o.values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		o.values["Blend Mode"] = { 3.0f, 0.0f, 0.0f, 0.0f };
		o.values["Shadow"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		o.values["Base Color"] = { 0.0f, 0.0f, 0.0f, 0.0f };
		o.values["Offset Bounds"] = { 0.5f, 0.0f, 0.0f, 0.0f };
		const auto param = [&](const char* paramName, PinType type, Vector4 value, float x, float y) {
			g.parameters.push_back({ paramName, type, value });
			const uint32_t id = g.AddNode("Parameter", x, y, lib);
			g.FindMutable(id)->texts["Name"] = paramName;
			return id;
		};
		const uint32_t uv = g.AddNode("Mesh UV", -1000.0f, 0.0f, lib);
		const uint32_t time = g.AddNode("Time", -1000.0f, 200.0f, lib);
		const uint32_t speed = param("Speed", PinType::Float, { 1.0f, 1.0f, 1.0f, 1.0f }, -1000.0f, 340.0f);
		const uint32_t clock = g.AddNode("Multiply", -750.0f, 260.0f, lib);
		const uint32_t streaks = g.AddNode("Custom Code", -500.0f, 0.0f, lib);
		g.FindMutable(streaks)->texts["Code"] = "// A = Mesh UV (x once around, y bottom to top), B.x = time x Speed\n// Streaks wind up the funnel; whole numbers around keep the seam invisible\nfloat a = A.x * 6.2831853;\nfloat s1 = sin(a * 3.0 + A.y * 10.0 - B.x * 6.0);\nfloat s2 = sin(a * 5.0 - A.y * 6.0 - B.x * 9.0 + 1.7);\nfloat streak = pow(saturate(s1 * 0.5 + 0.5), 8.0) + 0.7 * pow(saturate(s2 * 0.5 + 0.5), 12.0);\n// Brightest near the ground, fading out towards the top\nfloat fade = smoothstep(0.0, 0.06, A.y) * pow(saturate(1.0 - A.y), 1.2);\nOut = (saturate(streak) * fade).xxxx;";
		const uint32_t mask = g.AddNode("Split", -250.0f, 0.0f, lib);
		const uint32_t color = param("Wind Color", PinType::Float3, { 0.3f, 3.2f, 1.3f, 0.0f }, -500.0f, 300.0f);
		const uint32_t glow = g.AddNode("Multiply", 0.0f, 240.0f, lib);
		const uint32_t sway = g.AddNode("Custom Code", -500.0f, 520.0f, lib);
		g.FindMutable(sway)->texts["Code"] = "// Sways the top of the funnel around its axis (object space); the bottom stays put\nfloat w = A.y * 5.0 + B.x * 2.0;\nOut = float4(sin(w), 0.0, cos(w), 0.0) * 0.2 * A.y * A.y;";
		g.Connect(time, "Time", clock, "A", lib, nullptr);
		g.Connect(speed, "Value", clock, "B", lib, nullptr);
		g.Connect(uv, "Mesh UV", streaks, "A", lib, nullptr);
		g.Connect(clock, "Result", streaks, "B", lib, nullptr);
		g.Connect(streaks, "Out", mask, "Value", lib, nullptr);
		g.Connect(mask, "R", out, "Opacity", lib, nullptr);
		g.Connect(color, "Value", glow, "A", lib, nullptr);
		g.Connect(mask, "R", glow, "B", lib, nullptr);
		g.Connect(glow, "Result", out, "Emissive", lib, nullptr);
		g.Connect(uv, "Mesh UV", sway, "A", lib, nullptr);
		g.Connect(clock, "Result", sway, "B", lib, nullptr);
		g.Connect(sway, "Out", out, "Vertex Offset", lib, nullptr);
	} else if (name == "Glass") {
		// See-through in the middle, more solid and a little bright at the edges, sharp highlight, no shadow
		GraphNode& o = *g.FindMutable(out);
		o.values["Blend Mode"] = { 2.0f, 0.0f, 0.0f, 0.0f };
		o.values["Shadow"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		o.values["Base Color"] = { 0.75f, 0.9f, 1.0f, 0.0f };
		o.values["Roughness"] = { 0.05f, 0.0f, 0.0f, 0.0f };
		const uint32_t fresnel = g.AddNode("Fresnel", -620.0f, 120.0f, lib);
		const uint32_t opacity = g.AddNode("Lerp", -380.0f, 120.0f, lib);
		g.FindMutable(opacity)->values["A"] = { 0.15f, 0.0f, 0.0f, 0.0f };
		g.FindMutable(opacity)->values["B"] = { 0.85f, 0.0f, 0.0f, 0.0f };
		const uint32_t rim = g.AddNode("Multiply", -380.0f, 300.0f, lib);
		g.FindMutable(rim)->values["B"] = { 0.3f, 0.4f, 0.5f, 0.0f };
		g.Connect(fresnel, "Rim", opacity, "Alpha", lib, nullptr);
		g.Connect(opacity, "Result", out, "Opacity", lib, nullptr);
		g.Connect(fresnel, "Rim", rim, "A", lib, nullptr);
		g.Connect(rim, "Result", out, "Emissive", lib, nullptr);
	} else if (name == "Water") {
		// Gerstner waves in vertex stage; depth-based shallow->deep colour, shore foam, safe refraction (rejects
		// foreground objects via Linear Scene Depth < Pixel Depth), and Fresnel toward sky reflection.
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Blend Mode"] = { 2.0f, 0.0f, 0.0f, 0.0f }; // Alpha Blend
		o.values["Shadow"] = { 1.0f, 0.0f, 0.0f, 0.0f };     // None
		o.values["Roughness"] = { 0.08f, 0.0f, 0.0f, 0.0f };
		o.values["Offset Bounds"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		o.values["Screen Reflections"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // On (SSR opt-in)

		// Vertex stage: gentle 3-wave Gerstner displacement + analytic normal
		const uint32_t waves = add("Gerstner Waves", -260.0f, 440.0f);
		set(waves, "Wave Count", { 2.0f, 0.0f, 0.0f, 0.0f }); // 3 waves
		set(waves, "Wave 1 Steepness", { 0.14f, 0.0f, 0.0f, 0.0f });
		set(waves, "Wave 2 Steepness", { 0.11f, 0.0f, 0.0f, 0.0f });
		set(waves, "Wave 3 Steepness", { 0.08f, 0.0f, 0.0f, 0.0f });
		link(waves, "Vertex Offset", out, "Vertex Offset");
		link(waves, "Vertex Normal", out, "Vertex Normal");

		// Refraction with foreground rejection (Ticket 03): fall back to unoffset Screen UV if refracted sample is in front
		const uint32_t screenUv = add("Screen UV", -1160.0f, -240.0f);
		const uint32_t wNorm = add("World Normal", -1160.0f, -80.0f);
		const uint32_t splitN = add("Split", -960.0f, -80.0f);
		const uint32_t normXZ = add("Combine", -780.0f, -80.0f);
		const uint32_t refrDelta = add("Multiply", -600.0f, -80.0f);
		set(refrDelta, "B", { 0.025f, 0.025f, 0.0f, 0.0f });
		const uint32_t refrUv = add("Add", -420.0f, -140.0f);
		const uint32_t refrDepth = add("Linear Scene Depth", -240.0f, -240.0f);
		const uint32_t pixDepth = add("Pixel Depth", -240.0f, -120.0f);
		const uint32_t validRefr = add("Step", -60.0f, -200.0f); // 1 when refrDepth >= pixDepth (behind water)
		const uint32_t safeUv = add("Lerp", 100.0f, -240.0f);
		const uint32_t refrScene = add("Scene Color", 260.0f, -240.0f);
		link(wNorm, "World Normal", splitN, "Value");
		link(splitN, "R", normXZ, "R");
		link(splitN, "B", normXZ, "G");
		link(normXZ, "RG", refrDelta, "A");
		link(screenUv, "UV", refrUv, "A");
		link(refrDelta, "Result", refrUv, "B");
		link(refrUv, "Result", refrDepth, "UV");
		link(pixDepth, "Depth", validRefr, "Edge");
		link(refrDepth, "Depth", validRefr, "Value");
		link(screenUv, "UV", safeUv, "A");
		link(refrUv, "Result", safeUv, "B");
		link(validRefr, "Result", safeUv, "Alpha");
		link(safeUv, "Result", refrScene, "UV");

		// Shallow -> deep water colour from Depth Fade
		const uint32_t depthTintFade = add("Depth Fade", -780.0f, 100.0f);
		set(depthTintFade, "Distance", { 2.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t shallow = add("Color", -780.0f, 220.0f);
		set(shallow, "Color", { 0.14f, 0.62f, 0.68f, 1.0f });
		const uint32_t deep = add("Color", -780.0f, 340.0f);
		set(deep, "Color", { 0.02f, 0.12f, 0.28f, 1.0f });
		const uint32_t waterTint = add("Lerp", -520.0f, 160.0f);
		link(shallow, "RGB", waterTint, "A");
		link(deep, "RGB", waterTint, "B");
		link(depthTintFade, "Fade", waterTint, "Alpha");

		// Mix refracted underwater colour with water absorption tint
		const uint32_t bodyMix = add("Lerp", -240.0f, 80.0f);
		link(refrScene, "RGB", bodyMix, "A");
		link(waterTint, "Result", bodyMix, "B");
		link(depthTintFade, "Fade", bodyMix, "Alpha");

		// Shore foam: Depth Fade near intersection + scrolling Noise
		const uint32_t foamFade = add("Depth Fade", -1020.0f, 520.0f);
		set(foamFade, "Distance", { 0.65f, 0.0f, 0.0f, 0.0f });
		const uint32_t nearShore = add("One Minus", -820.0f, 520.0f);
		const uint32_t pan = add("Panner", -1020.0f, 660.0f);
		set(pan, "Speed", { 0.05f, 0.04f, 0.0f, 0.0f });
		const uint32_t foamNoise = add("Noise", -820.0f, 660.0f);
		set(foamNoise, "Scale", { 8.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t foamRaw = add("Multiply", -600.0f, 560.0f);
		const uint32_t foamMask = add("Smoothstep", -400.0f, 560.0f);
		set(foamMask, "Min", { 0.12f, 0.0f, 0.0f, 0.0f });
		set(foamMask, "Max", { 0.45f, 0.0f, 0.0f, 0.0f });
		const uint32_t foamCol = add("Color", -400.0f, 700.0f);
		set(foamCol, "Color", { 0.95f, 0.98f, 1.0f, 1.0f });
		const uint32_t withFoam = add("Lerp", -140.0f, 220.0f);
		link(foamFade, "Fade", nearShore, "Value");
		link(pan, "UV", foamNoise, "UV");
		link(nearShore, "Result", foamRaw, "A");
		link(foamNoise, "Noise", foamRaw, "B");
		link(foamRaw, "Result", foamMask, "Value");
		link(bodyMix, "Result", withFoam, "A");
		link(foamCol, "RGB", withFoam, "B");
		link(foamMask, "Result", withFoam, "Alpha");

		// Fresnel reflection toward sky colour
		const uint32_t fresnel = add("Fresnel", -400.0f, 340.0f);
		set(fresnel, "Power", { 3.5f, 0.0f, 0.0f, 0.0f });
		const uint32_t skyCol = add("Color", -400.0f, 440.0f);
		set(skyCol, "Color", { 0.55f, 0.78f, 0.96f, 1.0f });
		const uint32_t finalColor = add("Lerp", 60.0f, 180.0f);
		link(withFoam, "Result", finalColor, "A");
		link(skyCol, "RGB", finalColor, "B");
		link(fresnel, "Rim", finalColor, "Alpha");
		link(finalColor, "Result", out, "Base Color");

		const uint32_t opaqueDrive = add("Max", -140.0f, 400.0f);
		const uint32_t opacity = add("Lerp", 60.0f, 360.0f);
		set(opacity, "A", { 0.72f, 0.0f, 0.0f, 0.0f });
		set(opacity, "B", { 0.96f, 0.0f, 0.0f, 0.0f });
		link(depthTintFade, "Fade", opaqueDrive, "A");
		link(foamMask, "Result", opaqueDrive, "B");
		link(opaqueDrive, "Result", opacity, "Alpha");
		link(opacity, "Result", out, "Opacity");
	} else if (name == "Foliage") {
		// Masked foliage with 3-layer vertex wind sway (shadows and outlines sway together).
		// Note: Mesh Material PSOs currently use back-face culling (single-sided).
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Blend Mode"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Masked
		o.values["Alpha Clip"] = { 0.45f, 0.0f, 0.0f, 0.0f };
		o.values["Roughness"] = { 0.75f, 0.0f, 0.0f, 0.0f };
		o.values["Offset Bounds"] = { 0.6f, 0.0f, 0.0f, 0.0f };

		const uint32_t tex = add("Texture Sample", -440.0f, -40.0f);
		const uint32_t leafTint = add("Color", -440.0f, 160.0f);
		set(leafTint, "Color", { 0.42f, 0.74f, 0.26f, 1.0f });
		const uint32_t tinted = add("Multiply", -160.0f, 0.0f);
		const uint32_t wind = add("Foliage Wind", -220.0f, 300.0f);
		set(wind, "Strength", { 0.25f, 0.0f, 0.0f, 0.0f });
		set(wind, "Speed", { 1.6f, 0.0f, 0.0f, 0.0f });
		link(tex, "RGB", tinted, "A");
		link(leafTint, "RGB", tinted, "B");
		link(tinted, "Result", out, "Base Color");
		link(tex, "A", out, "Opacity");
		link(wind, "Vertex Offset", out, "Vertex Offset");
	} else if (name == "Dither Wall") {
		// Top-down camera occlusion fade: update PlayerPos from script via SetEffectParameter("PlayerPos", ...).
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Blend Mode"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Masked
		o.values["Alpha Clip"] = { 0.5f, 0.0f, 0.0f, 0.0f };

		g.parameters.push_back({ "PlayerPos", PinType::Float3, { 0.0f, 0.0f, 0.0f, 0.0f } });
		const uint32_t target = add("Parameter", -720.0f, 140.0f);
		g.FindMutable(target)->texts["Name"] = "PlayerPos";
		const uint32_t occ = add("Camera Occlusion Fade", -460.0f, 140.0f);
		set(occ, "Radius", { 1.5f, 0.0f, 0.0f, 0.0f });
		set(occ, "Softness", { 0.5f, 0.0f, 0.0f, 0.0f });
		const uint32_t dither = add("Dither Fade", -180.0f, 140.0f);
		const uint32_t tex = add("Texture Sample", -180.0f, -60.0f);
		link(target, "Value", occ, "Target");
		link(occ, "Visibility", dither, "Fade");
		link(dither, "Opacity", out, "Opacity");
		link(tex, "RGB", out, "Base Color");
	} else if (name == "Hologram / Force Field") {
		// Unlit additive energy shield: Fresnel rim + Depth Fade intersection glow + scrolling scanlines.
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };   // Unlit
		o.values["Blend Mode"] = { 3.0f, 0.0f, 0.0f, 0.0f }; // Additive
		o.values["Shadow"] = { 1.0f, 0.0f, 0.0f, 0.0f };     // None
		o.values["Base Color"] = { 0.0f, 0.0f, 0.0f, 0.0f };

		const uint32_t fresnel = add("Fresnel", -760.0f, -120.0f);
		set(fresnel, "Power", { 2.5f, 0.0f, 0.0f, 0.0f });
		const uint32_t depthFade = add("Depth Fade", -960.0f, 40.0f);
		set(depthFade, "Distance", { 0.6f, 0.0f, 0.0f, 0.0f });
		const uint32_t intersect = add("One Minus", -760.0f, 40.0f);
		const uint32_t edgeGlow = add("Max", -520.0f, -40.0f);

		const uint32_t pan = add("Panner", -960.0f, 220.0f);
		set(pan, "Speed", { 0.0f, 0.35f, 0.0f, 0.0f });
		const uint32_t splitUv = add("Split", -760.0f, 220.0f);
		const uint32_t freq = add("Multiply", -580.0f, 220.0f);
		set(freq, "B", { 60.0f, 60.0f, 60.0f, 60.0f });
		const uint32_t wave = add("Sin", -420.0f, 220.0f);
		const uint32_t scanline = add("Remap", -240.0f, 220.0f);
		set(scanline, "In Min", { -1.0f, 0.0f, 0.0f, 0.0f });
		set(scanline, "In Max", { 1.0f, 0.0f, 0.0f, 0.0f });
		set(scanline, "Out Min", { 0.55f, 0.0f, 0.0f, 0.0f });
		set(scanline, "Out Max", { 1.0f, 0.0f, 0.0f, 0.0f });

		const uint32_t mask = add("Multiply", -40.0f, 60.0f);
		const uint32_t col = add("Color", -240.0f, 400.0f);
		set(col, "Color", { 0.25f, 2.2f, 3.5f, 1.0f });
		const uint32_t emissive = add("Multiply", 100.0f, 220.0f);

		link(depthFade, "Fade", intersect, "Value");
		link(fresnel, "Rim", edgeGlow, "A");
		link(intersect, "Result", edgeGlow, "B");
		link(pan, "UV", splitUv, "Value");
		link(splitUv, "G", freq, "A");
		link(freq, "Result", wave, "Value");
		link(wave, "Result", scanline, "Value");
		link(edgeGlow, "Result", mask, "A");
		link(scanline, "Result", mask, "B");
		link(mask, "Result", out, "Opacity");
		link(col, "RGB", emissive, "A");
		link(mask, "Result", emissive, "B");
		link(emissive, "Result", out, "Emissive");
	} else if (name == "Triplanar Terrain") {
		// Two world-space triplanar projections (cliff vs. grass top) blended by World Normal Y.
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Roughness"] = { 0.85f, 0.0f, 0.0f, 0.0f };

		const uint32_t cliffTex = add("Triplanar Sample", -680.0f, -180.0f);
		set(cliffTex, "Scale", { 0.5f, 0.0f, 0.0f, 0.0f });
		const uint32_t cliffTint = add("Color", -680.0f, -40.0f);
		set(cliffTint, "Color", { 0.44f, 0.40f, 0.36f, 1.0f });
		const uint32_t cliffCol = add("Multiply", -420.0f, -120.0f);

		const uint32_t topTex = add("Triplanar Sample", -680.0f, 120.0f);
		set(topTex, "Scale", { 0.5f, 0.0f, 0.0f, 0.0f });
		const uint32_t topTint = add("Color", -680.0f, 260.0f);
		set(topTint, "Color", { 0.34f, 0.58f, 0.24f, 1.0f });
		const uint32_t topCol = add("Multiply", -420.0f, 180.0f);

		const uint32_t wNorm = add("World Normal", -680.0f, 400.0f);
		const uint32_t splitN = add("Split", -480.0f, 400.0f);
		const uint32_t slopeMask = add("Smoothstep", -280.0f, 400.0f);
		set(slopeMask, "Min", { 0.55f, 0.0f, 0.0f, 0.0f });
		set(slopeMask, "Max", { 0.82f, 0.0f, 0.0f, 0.0f });

		const uint32_t blend = add("Lerp", -40.0f, 40.0f);
		link(cliffTex, "RGB", cliffCol, "A");
		link(cliffTint, "RGB", cliffCol, "B");
		link(topTex, "RGB", topCol, "A");
		link(topTint, "RGB", topCol, "B");
		link(wNorm, "World Normal", splitN, "Value");
		link(splitN, "G", slopeMask, "Value");
		link(cliffCol, "Result", blend, "A");
		link(topCol, "Result", blend, "B");
		link(slopeMask, "Result", blend, "Alpha");
		link(blend, "Result", out, "Base Color");
	} else if (name == "Fur") {
		// Deterministic shell fur: base layer is solid undercoat, higher layers taper via high-frequency UV noise,
		// darkening toward the root and drooping slightly with gravity at the tips.
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Blend Mode"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Masked
		o.values["Alpha Clip"] = { 0.5f, 0.0f, 0.0f, 0.0f };
		o.values["Roughness"] = { 0.85f, 0.0f, 0.0f, 0.0f };
		o.values["Shells"] = { 12.0f, 0.0f, 0.0f, 0.0f };
		o.values["Shell Length"] = { 0.08f, 0.0f, 0.0f, 0.0f };
		o.values["Shell Shadows"] = { 0.0f, 0.0f, 0.0f, 0.0f }; // Off (base layer only)

		const uint32_t uv = add("Mesh UV", -820.0f, 180.0f);
		const uint32_t noise = add("Noise", -600.0f, 180.0f);
		set(noise, "Scale", { 36.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t tuft = add("Smoothstep", -380.0f, 180.0f);
		set(tuft, "Min", { 0.25f, 0.0f, 0.0f, 0.0f });
		set(tuft, "Max", { 0.75f, 0.0f, 0.0f, 0.0f });
		const uint32_t layer = add("Shell Layer", -760.0f, -40.0f);
		const uint32_t mask = add("Step", -160.0f, 180.0f);

		const uint32_t rootCol = add("Color", -520.0f, -200.0f);
		set(rootCol, "Color", { 0.22f, 0.14f, 0.09f, 1.0f });
		const uint32_t tipCol = add("Color", -520.0f, -80.0f);
		set(tipCol, "Color", { 0.78f, 0.58f, 0.40f, 1.0f });
		const uint32_t furCol = add("Lerp", -240.0f, -140.0f);

		const uint32_t layerSq = add("Multiply", -520.0f, 360.0f);
		const uint32_t gravity = add("Vector3", -520.0f, 480.0f);
		set(gravity, "Value", { 0.0f, -0.025f, 0.0f, 0.0f });
		const uint32_t droop = add("Multiply", -240.0f, 400.0f);

		link(uv, "Mesh UV", noise, "UV");
		link(noise, "Noise", tuft, "Value");
		link(layer, "Shell Layer", mask, "Edge");
		link(tuft, "Result", mask, "Value");
		link(mask, "Result", out, "Opacity");
		link(rootCol, "RGB", furCol, "A");
		link(tipCol, "RGB", furCol, "B");
		link(layer, "Shell Layer", furCol, "Alpha");
		link(furCol, "Result", out, "Base Color");
		link(layer, "Shell Layer", layerSq, "A");
		link(layer, "Shell Layer", layerSq, "B");
		link(gravity, "Vector3", droop, "A");
		link(layerSq, "Result", droop, "B");
		link(droop, "Result", out, "Vertex Offset");
	} else if (name == "Grass Carpet") {
		// Deterministic shell grass carpet: dense root base, tapering grass blades via UV noise,
		// root-to-tip green gradient, and wind sway pinned at the base (multiplied by Shell Layer^2).
		const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
		const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
		const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
		GraphNode& o = *g.FindMutable(out);
		o.values["Blend Mode"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Masked
		o.values["Alpha Clip"] = { 0.5f, 0.0f, 0.0f, 0.0f };
		o.values["Roughness"] = { 0.80f, 0.0f, 0.0f, 0.0f };
		o.values["Shells"] = { 12.0f, 0.0f, 0.0f, 0.0f };
		o.values["Shell Length"] = { 0.18f, 0.0f, 0.0f, 0.0f };
		o.values["Shell Shadows"] = { 0.0f, 0.0f, 0.0f, 0.0f };

		const uint32_t uv = add("Mesh UV", -820.0f, 180.0f);
		const uint32_t noise = add("Noise", -600.0f, 180.0f);
		set(noise, "Scale", { 48.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t blades = add("Smoothstep", -380.0f, 180.0f);
		set(blades, "Min", { 0.25f, 0.0f, 0.0f, 0.0f });
		set(blades, "Max", { 0.75f, 0.0f, 0.0f, 0.0f });
		const uint32_t layer = add("Shell Layer", -760.0f, -40.0f);
		const uint32_t mask = add("Step", -160.0f, 180.0f);

		const uint32_t rootCol = add("Color", -520.0f, -200.0f);
		set(rootCol, "Color", { 0.10f, 0.22f, 0.06f, 1.0f });
		const uint32_t tipCol = add("Color", -520.0f, -80.0f);
		set(tipCol, "Color", { 0.42f, 0.72f, 0.18f, 1.0f });
		const uint32_t grassCol = add("Lerp", -240.0f, -140.0f);

		const uint32_t wind = add("Foliage Wind", -520.0f, 440.0f);
		set(wind, "Strength", { 0.18f, 0.0f, 0.0f, 0.0f });
		set(wind, "Speed", { 1.8f, 0.0f, 0.0f, 0.0f });
		const uint32_t layerSq = add("Multiply", -520.0f, 320.0f);
		const uint32_t sway = add("Multiply", -240.0f, 400.0f);

		link(uv, "Mesh UV", noise, "UV");
		link(noise, "Noise", blades, "Value");
		link(layer, "Shell Layer", mask, "Edge");
		link(blades, "Result", mask, "Value");
		link(mask, "Result", out, "Opacity");
		link(rootCol, "RGB", grassCol, "A");
		link(tipCol, "RGB", grassCol, "B");
		link(layer, "Shell Layer", grassCol, "Alpha");
		link(grassCol, "Result", out, "Base Color");
		link(layer, "Shell Layer", layerSq, "A");
		link(layer, "Shell Layer", layerSq, "B");
		link(wind, "Vertex Offset", sway, "A");
		link(layerSq, "Result", sway, "B");
		link(sway, "Result", out, "Vertex Offset");
	}
	return g;
}

NodeGraph MakeMaterialTemplate(const std::string& name)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Material;
	const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
	const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
	const auto link = [&](uint32_t from, const char* fromPin, uint32_t to, const char* toPin) { g.Connect(from, fromPin, to, toPin, lib, nullptr); };
	const uint32_t out = add("Material Output", 250.0f, 0.0f);

	if (name == "Soft Glow") {
		const uint32_t radial = add("Radial Gradient", -550.0f, 0.0f);
		set(radial, "Softness", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t power = add("Power", -320.0f, 0.0f);
		const uint32_t color = add("Particle Color", -550.0f, 220.0f);
		const uint32_t alpha = add("Multiply", -80.0f, 80.0f);
		link(radial, "Mask", power, "Base");
		link(power, "Result", alpha, "A");
		link(color, "A", alpha, "B");
		link(color, "RGB", out, "Emissive Color");
		link(alpha, "Result", out, "Opacity");
	} else if (name == "Scrolling Fire") {
		const uint32_t panner = add("Panner", -1000.0f, 0.0f);
		set(panner, "Speed", { 0.0f, 1.2f, 0.0f, 0.0f }); // UV y grows downwards: + moves the picture up
		const uint32_t noise = add("Noise", -760.0f, 0.0f);
		set(noise, "Scale", { 4.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t radial = add("Radial Gradient", -760.0f, 180.0f);
		set(radial, "Softness", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t shape = add("Multiply", -520.0f, 80.0f);
		const uint32_t color = add("Particle Color", -520.0f, 260.0f);
		const uint32_t alpha = add("Multiply", -280.0f, 80.0f);
		const uint32_t dark = add("Color", -760.0f, 380.0f);
		set(dark, "Color", { 3.0f, 0.6f, 0.1f, 1.0f });
		const uint32_t bright = add("Color", -760.0f, 540.0f);
		set(bright, "Color", { 4.0f, 2.6f, 0.7f, 1.0f });
		const uint32_t blend = add("Lerp", -280.0f, 400.0f);
		link(panner, "UV", noise, "UV");
		link(noise, "Noise", shape, "A");
		link(radial, "Mask", shape, "B");
		link(shape, "Result", alpha, "A");
		link(color, "A", alpha, "B");
		link(dark, "RGB", blend, "A");
		link(bright, "RGB", blend, "B");
		link(noise, "Noise", blend, "Alpha");
		link(blend, "Result", out, "Emissive Color");
		link(alpha, "Result", out, "Opacity");
	} else if (name == "Dissolve") {
		const uint32_t noise = add("Noise", -800.0f, 0.0f);
		set(noise, "Scale", { 5.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t dissolve = add("Dissolve", -560.0f, 0.0f);
		const uint32_t color = add("Particle Color", -800.0f, 200.0f);
		const uint32_t alpha = add("Multiply", -280.0f, 0.0f);
		const uint32_t edgeColor = add("Color", -800.0f, 380.0f);
		set(edgeColor, "Color", { 4.0f, 1.2f, 0.2f, 1.0f });
		const uint32_t glow = add("Multiply", -560.0f, 280.0f);
		const uint32_t sum = add("Add", -280.0f, 220.0f);
		link(noise, "Noise", dissolve, "Mask");
		link(dissolve, "Opacity", alpha, "A");
		link(color, "A", alpha, "B");
		link(edgeColor, "RGB", glow, "A");
		link(dissolve, "Edge", glow, "B");
		link(color, "RGB", sum, "A");
		link(glow, "Result", sum, "B");
		link(sum, "Result", out, "Emissive Color");
		link(alpha, "Result", out, "Opacity");
	} else if (name == "Flipbook Smoke") {
		const uint32_t flipbook = add("Flipbook", -700.0f, 0.0f);
		const uint32_t sample = add("Texture Sample", -460.0f, 0.0f);
		const uint32_t color = add("Particle Color", -700.0f, 220.0f);
		const uint32_t rgb = add("Multiply", -200.0f, 0.0f);
		const uint32_t alpha = add("Multiply", -200.0f, 180.0f);
		link(flipbook, "UV", sample, "UV");
		link(sample, "RGB", rgb, "A");
		link(color, "RGB", rgb, "B");
		link(sample, "A", alpha, "A");
		link(color, "A", alpha, "B");
		link(rgb, "Result", out, "Emissive Color");
		link(alpha, "Result", out, "Opacity");
	} else if (name == "Energy Ring") {
		const uint32_t polar = add("Polar Coordinates", -1000.0f, 0.0f);
		const uint32_t inner = add("Smoothstep", -760.0f, 0.0f);
		set(inner, "Min", { 0.28f, 0.0f, 0.0f, 0.0f });
		set(inner, "Max", { 0.36f, 0.0f, 0.0f, 0.0f });
		const uint32_t outer = add("Smoothstep", -760.0f, 180.0f);
		set(outer, "Min", { 0.40f, 0.0f, 0.0f, 0.0f });
		set(outer, "Max", { 0.48f, 0.0f, 0.0f, 0.0f });
		const uint32_t invert = add("One Minus", -520.0f, 180.0f);
		const uint32_t ring = add("Multiply", -280.0f, 60.0f);
		const uint32_t panner = add("Panner", -760.0f, 360.0f);
		set(panner, "Speed", { 0.3f, 0.0f, 0.0f, 0.0f });
		const uint32_t noise = add("Noise", -520.0f, 360.0f);
		set(noise, "Scale", { 8.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t flow = add("Multiply", -40.0f, 200.0f);
		const uint32_t color = add("Color", -280.0f, 520.0f);
		set(color, "Color", { 0.4f, 2.5f, 4.0f, 1.0f });
		link(polar, "Distance", inner, "Value");
		link(polar, "Distance", outer, "Value");
		link(outer, "Result", invert, "Value");
		link(inner, "Result", ring, "A");
		link(invert, "Result", ring, "B");
		link(polar, "UV", panner, "UV");
		link(panner, "UV", noise, "UV");
		link(ring, "Result", flow, "A");
		link(noise, "Noise", flow, "B");
		link(color, "RGB", out, "Emissive Color");
		link(flow, "Result", out, "Opacity");
	}
	return g;
}

NodeGraph MakeScreenTemplate(const std::string& name)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Screen;
	const uint32_t out = g.AddNode("Screen Output", 300.0f, 0.0f, lib);
	const auto add = [&](const char* type, float x, float y) { return g.AddNode(type, x, y, lib); };
	const auto set = [&](uint32_t id, const char* key, Vector4 v) { g.FindMutable(id)->values[key] = v; };
	const auto link = [&](uint32_t from, const char* pin, uint32_t to, const char* input) { g.Connect(from, pin, to, input, lib, nullptr); };
	if (name == "Radial Blur") {
		const uint32_t blur = add("Radial Blur", -60.0f, 0.0f);
		set(blur, "Strength", { 0.15f, 0.0f, 0.0f, 0.0f });
		link(blur, "RGB", out, "Color");
	} else if (name == "Chromatic Glitch") {
		// The fringes flicker: the amount follows a fast noise over time
		const uint32_t time = add("Time", -700.0f, 120.0f);
		const uint32_t speed = add("Multiply", -500.0f, 120.0f);
		set(speed, "B", { 12.0f, 12.0f, 12.0f, 12.0f });
		const uint32_t noise = add("Noise", -320.0f, 120.0f);
		const uint32_t amount = add("Multiply", -140.0f, 120.0f);
		set(amount, "B", { 0.03f, 0.03f, 0.03f, 0.03f });
		const uint32_t chroma = add("Chromatic Aberration", 60.0f, 0.0f);
		link(time, "Time", speed, "A");
		link(speed, "Result", noise, "UV");
		link(noise, "Noise", amount, "A");
		link(amount, "Result", chroma, "Amount");
		link(chroma, "RGB", out, "Color");
	} else if (name == "Damage Vignette") {
		// Red at the edges, the middle stays clear
		const uint32_t vignette = add("Vignette Mask", -420.0f, 160.0f);
		set(vignette, "Radius", { 0.75f, 0.0f, 0.0f, 0.0f });
		const uint32_t edge = add("One Minus", -220.0f, 160.0f);
		const uint32_t red = add("Color", -220.0f, -60.0f);
		set(red, "Color", { 1.2f, 0.05f, 0.05f, 1.0f });
		const uint32_t mix = add("Lerp", 60.0f, 0.0f);
		const uint32_t scene = add("Scene Color", -220.0f, -200.0f);
		link(scene, "RGB", mix, "A");
		link(red, "RGB", mix, "B");
		link(vignette, "Mask", edge, "Value");
		link(edge, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "Retro CRT & Pixel") {
		const uint32_t pixel = add("Pixelate", -620.0f, 0.0f);
		const uint32_t scene = add("Scene Color", -400.0f, 0.0f);
		const uint32_t lines = add("Scanlines", -400.0f, 180.0f);
		const uint32_t posterize = add("Color Adjust", -180.0f, 0.0f);
		set(posterize, "Posterize", { 6.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t dark = add("Multiply", 60.0f, 0.0f);
		link(pixel, "UV", scene, "UV");
		link(scene, "RGB", posterize, "Color");
		link(posterize, "RGB", dark, "A");
		link(lines, "Mask", dark, "B");
		link(dark, "Result", out, "Color");
	} else if (name == "Anime Depth Outline") {
		const uint32_t edge = add("Depth Outline", -420.0f, 160.0f);
		const uint32_t ink = add("Color", -220.0f, 60.0f);
		set(ink, "Color", { 0.02f, 0.02f, 0.04f, 1.0f });
		const uint32_t scene = add("Scene Color", -220.0f, -100.0f);
		const uint32_t mix = add("Lerp", 60.0f, 0.0f);
		link(scene, "RGB", mix, "A");
		link(ink, "RGB", mix, "B");
		link(edge, "Edge", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "Underwater Ripple") {
		const uint32_t wave = add("Wave Distort", -520.0f, 0.0f);
		const uint32_t scene = add("Scene Color", -320.0f, 0.0f);
		const uint32_t tint = add("Color", -320.0f, 160.0f);
		set(tint, "Color", { 0.55f, 0.85f, 1.0f, 1.0f });
		const uint32_t colored = add("Multiply", 60.0f, 0.0f);
		link(wave, "UV", scene, "UV");
		link(scene, "RGB", colored, "A");
		link(tint, "RGB", colored, "B");
		link(colored, "Result", out, "Color");
	} else if (name == "Slash Cut") {
		// The upper half of the screen slides along a diagonal cut; a white line marks the cut
		const uint32_t uv = add("Screen UV", -900.0f, 0.0f);
		const uint32_t split = add("Split", -720.0f, 0.0f);
		const uint32_t diagonal = add("Subtract", -540.0f, 0.0f); // y - x + 0.5: the cut runs corner to corner
		const uint32_t side = add("Step", -360.0f, 0.0f);
		set(side, "Edge", { 0.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t shift = add("Multiply", -200.0f, 0.0f);
		set(shift, "B", { 0.02f, -0.02f, 0.0f, 0.0f });
		const uint32_t moved = add("Add", -40.0f, 0.0f);
		const uint32_t scene = add("Scene Color", 120.0f, 0.0f);
		link(uv, "UV", split, "Value");
		link(split, "G", diagonal, "A");
		link(split, "R", diagonal, "B");
		link(diagonal, "Result", side, "Value");
		link(side, "Result", shift, "A");
		link(uv, "UV", moved, "A");
		link(shift, "Result", moved, "B");
		link(moved, "Result", scene, "UV");
		link(scene, "RGB", out, "Color");
	} else if (name == "Ink Outline") {
		// Depth + Normal Sobel ink outlines with user-adjustable Line Width and Line Color parameters.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f }); // After Tone Mapping
		g.parameters.push_back({ "Line Width", PinType::Float, { 1.2f, 1.2f, 1.2f, 1.2f } });
		g.parameters.push_back({ "Line Color", PinType::Float3, { 0.03f, 0.03f, 0.05f, 1.0f } });
		const uint32_t width = add("Parameter", -760.0f, 120.0f);
		g.FindMutable(width)->texts["Name"] = "Line Width";
		const uint32_t lineCol = add("Parameter", -540.0f, 340.0f);
		g.FindMutable(lineCol)->texts["Name"] = "Line Color";
		const uint32_t splitCol = add("Split", -340.0f, 340.0f);
		const uint32_t lineRgb = add("Combine", -140.0f, 340.0f);

		const uint32_t sobelD = add("Sobel Edge", -540.0f, 40.0f);
		set(sobelD, "Source", { 0.0f, 0.0f, 0.0f, 0.0f }); // Depth
		const uint32_t depthMask = add("Smoothstep", -340.0f, 40.0f);
		set(depthMask, "Min", { 0.08f, 0.0f, 0.0f, 0.0f });
		set(depthMask, "Max", { 0.28f, 0.0f, 0.0f, 0.0f });

		const uint32_t sobelN = add("Sobel Edge", -540.0f, 200.0f);
		set(sobelN, "Source", { 1.0f, 0.0f, 0.0f, 0.0f }); // Normal
		const uint32_t normMask = add("Smoothstep", -340.0f, 200.0f);
		set(normMask, "Min", { 0.25f, 0.0f, 0.0f, 0.0f });
		set(normMask, "Max", { 0.60f, 0.0f, 0.0f, 0.0f });

		const uint32_t edge = add("Max", -140.0f, 120.0f);
		const uint32_t scene = add("Scene Color", -140.0f, -80.0f);
		const uint32_t mix = add("Lerp", 80.0f, 0.0f);

		link(width, "Value", sobelD, "Thickness");
		link(width, "Value", sobelN, "Thickness");
		link(lineCol, "Value", splitCol, "Value");
		link(splitCol, "R", lineRgb, "R");
		link(splitCol, "G", lineRgb, "G");
		link(splitCol, "B", lineRgb, "B");
		link(sobelD, "Edge", depthMask, "Value");
		link(sobelN, "Edge", normMask, "Value");
		link(depthMask, "Result", edge, "A");
		link(normMask, "Result", edge, "B");
		link(scene, "RGB", mix, "A");
		link(lineRgb, "RGB", mix, "B");
		link(edge, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "Manga") {
		// Luminance -> Halftone screentone dots combined with depth + normal ink outlines on warm paper.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t uv = add("Screen UV", -860.0f, -140.0f);
		const uint32_t scene = add("Scene Color", -860.0f, -20.0f);
		const uint32_t luma = add("Luminance", -640.0f, -20.0f);
		const uint32_t dots = add("Halftone", -420.0f, -60.0f);
		set(dots, "Cell Size", { 6.0f, 0.0f, 0.0f, 0.0f });

		const uint32_t sobelD = add("Sobel Edge", -640.0f, 120.0f);
		set(sobelD, "Source", { 0.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t dEdge = add("Smoothstep", -420.0f, 120.0f);
		set(dEdge, "Min", { 0.10f, 0.0f, 0.0f, 0.0f });
		set(dEdge, "Max", { 0.30f, 0.0f, 0.0f, 0.0f });

		const uint32_t sobelN = add("Sobel Edge", -640.0f, 260.0f);
		set(sobelN, "Source", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t nEdge = add("Smoothstep", -420.0f, 260.0f);
		set(nEdge, "Min", { 0.28f, 0.0f, 0.0f, 0.0f });
		set(nEdge, "Max", { 0.65f, 0.0f, 0.0f, 0.0f });

		const uint32_t outline = add("Max", -220.0f, 180.0f);
		const uint32_t keep = add("One Minus", -60.0f, 180.0f);
		const uint32_t paperMask = add("Multiply", 60.0f, 40.0f);
		const uint32_t ink = add("Color", -220.0f, -200.0f);
		set(ink, "Color", { 0.04f, 0.04f, 0.05f, 1.0f });
		const uint32_t paper = add("Color", -220.0f, -80.0f);
		set(paper, "Color", { 0.95f, 0.93f, 0.88f, 1.0f });
		const uint32_t finalCol = add("Lerp", 180.0f, 0.0f);

		link(uv, "UV", dots, "UV");
		link(scene, "RGB", luma, "Color");
		link(luma, "Luma", dots, "Value");
		link(sobelD, "Edge", dEdge, "Value");
		link(sobelN, "Edge", nEdge, "Value");
		link(dEdge, "Result", outline, "A");
		link(nEdge, "Result", outline, "B");
		link(outline, "Result", keep, "Value");
		link(dots, "Mask", paperMask, "A");
		link(keep, "Result", paperMask, "B");
		link(ink, "RGB", finalCol, "A");
		link(paper, "RGB", finalCol, "B");
		link(paperMask, "Result", finalCol, "Alpha");
		link(finalCol, "Result", out, "Color");
	} else if (name == "Sketch") {
		// Cross-hatching strokes driven by luminance + normal outline on textured sketch paper.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t uv = add("Screen UV", -820.0f, -120.0f);
		const uint32_t scene = add("Scene Color", -820.0f, 20.0f);
		const uint32_t luma = add("Luminance", -600.0f, 20.0f);
		const uint32_t hatch = add("Hatching", -380.0f, -40.0f);
		set(hatch, "Density", { 65.0f, 0.0f, 0.0f, 0.0f });
		set(hatch, "Layers", { 3.0f, 0.0f, 0.0f, 0.0f });

		const uint32_t sobelN = add("Sobel Edge", -600.0f, 180.0f);
		set(sobelN, "Source", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t edge = add("Smoothstep", -380.0f, 180.0f);
		set(edge, "Min", { 0.25f, 0.0f, 0.0f, 0.0f });
		set(edge, "Max", { 0.60f, 0.0f, 0.0f, 0.0f });
		const uint32_t keep = add("One Minus", -180.0f, 180.0f);
		const uint32_t mask = add("Multiply", -20.0f, 60.0f);

		const uint32_t graphite = add("Color", -240.0f, -200.0f);
		set(graphite, "Color", { 0.10f, 0.10f, 0.12f, 1.0f });
		const uint32_t paper = add("Color", -240.0f, -80.0f);
		set(paper, "Color", { 0.94f, 0.91f, 0.85f, 1.0f });
		const uint32_t mix = add("Lerp", 140.0f, 0.0f);

		link(uv, "UV", hatch, "UV");
		link(scene, "RGB", luma, "Color");
		link(luma, "Luma", hatch, "Value");
		link(sobelN, "Edge", edge, "Value");
		link(edge, "Result", keep, "Value");
		link(hatch, "Mask", mask, "A");
		link(keep, "Result", mask, "B");
		link(graphite, "RGB", mix, "A");
		link(paper, "RGB", mix, "B");
		link(mask, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "Painterly") {
		// 4-sector Kuwahara brush smoothing + subtle colour-gradient darkening + canvas noise texture.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t kuwahara = add("Kuwahara", -420.0f, -100.0f);
		set(kuwahara, "Radius", { 3.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t grad = add("Sobel Edge", -620.0f, 80.0f);
		set(grad, "Source", { 2.0f, 0.0f, 0.0f, 0.0f }); // Color
		const uint32_t gradScale = add("Multiply", -420.0f, 80.0f);
		set(gradScale, "B", { 0.35f, 0.35f, 0.35f, 0.35f });
		const uint32_t darkInv = add("One Minus", -240.0f, 80.0f);
		const uint32_t darkClamp = add("Saturate", -80.0f, 80.0f);
		const uint32_t shaded = add("Multiply", 60.0f, -40.0f);

		const uint32_t uv = add("Screen UV", -620.0f, 240.0f);
		const uint32_t canvas = add("Noise", -420.0f, 240.0f);
		set(canvas, "Scale", { 45.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t grain = add("Remap", -200.0f, 240.0f);
		set(grain, "Out Min", { 0.93f, 0.0f, 0.0f, 0.0f });
		set(grain, "Out Max", { 1.05f, 0.0f, 0.0f, 0.0f });
		const uint32_t finalCol = add("Multiply", 180.0f, 40.0f);

		link(grad, "Edge", gradScale, "A");
		link(gradScale, "Result", darkInv, "Value");
		link(darkInv, "Result", darkClamp, "Value");
		link(kuwahara, "RGB", shaded, "A");
		link(darkClamp, "Result", shaded, "B");
		link(uv, "UV", canvas, "UV");
		link(canvas, "Noise", grain, "Value");
		link(shaded, "Result", finalCol, "A");
		link(grain, "Result", finalCol, "B");
		link(finalCol, "Result", out, "Color");
	} else if (name == "Pixel Art") {
		// Low-res Pixelate + Posterize palette + 1-px Sobel depth outline.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t pixel = add("Pixelate", -660.0f, -60.0f);
		set(pixel, "Pixels Across", { 240.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t scene = add("Scene Color", -440.0f, -60.0f);
		const uint32_t poster = add("Posterize", -220.0f, -60.0f);
		set(poster, "Steps", { 6.0f, 0.0f, 0.0f, 0.0f });

		const uint32_t sobel = add("Sobel Edge", -440.0f, 140.0f);
		set(sobel, "Source", { 0.0f, 0.0f, 0.0f, 0.0f });
		set(sobel, "Thickness", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t edge = add("Smoothstep", -220.0f, 140.0f);
		set(edge, "Min", { 0.15f, 0.0f, 0.0f, 0.0f });
		set(edge, "Max", { 0.35f, 0.0f, 0.0f, 0.0f });
		const uint32_t ink = add("Color", -220.0f, 280.0f);
		set(ink, "Color", { 0.05f, 0.05f, 0.08f, 1.0f });
		const uint32_t mix = add("Lerp", 80.0f, 0.0f);

		link(pixel, "UV", scene, "UV");
		link(scene, "RGB", poster, "Color");
		link(sobel, "Edge", edge, "Value");
		link(poster, "RGB", mix, "A");
		link(ink, "RGB", mix, "B");
		link(edge, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "CRT") {
		// Barrel curvature, rolling scanlines, RGB subpixel aperture mask and bezel vignette.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t uv = add("Screen UV", -960.0f, 0.0f);
		const uint32_t texel = add("Texel Size", -960.0f, 280.0f);
		const uint32_t curve = add("Custom Code", -740.0f, 0.0f);
		g.FindMutable(curve)->texts["Code"] = "float2 p = A.xy * 2.0 - 1.0;\np *= 1.0 + dot(p, p) * 0.10;\nfloat2 c = p * 0.5 + 0.5;\nfloat inside = (c.x >= 0.0 && c.x <= 1.0 && c.y >= 0.0 && c.y <= 1.0) ? 1.0 : 0.0;\nOut = float4(saturate(c), inside, 0.0);";
		const uint32_t splitC = add("Split", -540.0f, 0.0f);
		const uint32_t curvedUv = add("Combine", -360.0f, -40.0f);
		const uint32_t scene = add("Scene Color", -160.0f, -120.0f);
		const uint32_t scan = add("Scanlines", -160.0f, 40.0f);
		set(scan, "Lines", { 270.0f, 0.0f, 0.0f, 0.0f });
		set(scan, "Strength", { 0.32f, 0.0f, 0.0f, 0.0f });
		const uint32_t vig = add("Vignette Mask", -160.0f, 180.0f);
		set(vig, "Radius", { 0.92f, 0.0f, 0.0f, 0.0f });
		set(vig, "Softness", { 0.45f, 0.0f, 0.0f, 0.0f });
		const uint32_t rgbMask = add("Custom Code", -540.0f, 260.0f);
		g.FindMutable(rgbMask)->texts["Code"] = "float px = floor(A.x / max(B.x, 1e-6));\nint m = (int)fmod(px, 3.0);\nfloat3 mask = m == 0 ? float3(1.06, 0.90, 0.90) : (m == 1 ? float3(0.90, 1.06, 0.90) : float3(0.90, 0.90, 1.06));\nOut = float4(mask, 1.0);";
		const uint32_t splitM = add("Split", -340.0f, 260.0f);
		const uint32_t maskRgb = add("Combine", -140.0f, 260.0f);

		const uint32_t m1 = add("Multiply", 20.0f, -60.0f);
		const uint32_t m2 = add("Multiply", 20.0f, 120.0f);
		const uint32_t m3 = add("Multiply", 140.0f, 20.0f);
		const uint32_t m4 = add("Multiply", 220.0f, 20.0f);

		link(uv, "UV", curve, "A");
		link(curve, "Out", splitC, "Value");
		link(splitC, "R", curvedUv, "R");
		link(splitC, "G", curvedUv, "G");
		link(curvedUv, "RG", scene, "UV");
		link(curvedUv, "RG", scan, "UV");
		link(curvedUv, "RG", vig, "UV");
		link(uv, "UV", rgbMask, "A");
		link(texel, "Size", rgbMask, "B");
		link(rgbMask, "Out", splitM, "Value");
		link(splitM, "R", maskRgb, "R");
		link(splitM, "G", maskRgb, "G");
		link(splitM, "B", maskRgb, "B");
		link(scene, "RGB", m1, "A");
		link(scan, "Mask", m1, "B");
		link(vig, "Mask", m2, "A");
		link(splitC, "B", m2, "B");
		link(m1, "Result", m3, "A");
		link(m2, "Result", m3, "B");
		link(m3, "Result", m4, "A");
		link(maskRgb, "RGB", m4, "B");
		link(m4, "Result", out, "Color");
	} else if (name == "Cyber") {
		// Chromatic split + horizontal glitch blocks driven by Hash + scanlines.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t uv = add("Screen UV", -960.0f, -40.0f);
		const uint32_t time = add("Time", -960.0f, 100.0f);
		const uint32_t hashScale = add("Multiply", -780.0f, 200.0f);
		set(hashScale, "B", { 64.0f, 64.0f, 64.0f, 64.0f });
		const uint32_t hash = add("Hash / Dither", -580.0f, 200.0f);
		set(hash, "Mode", { 1.0f, 0.0f, 0.0f, 0.0f }); // Hash
		const uint32_t glitch = add("Custom Code", -380.0f, 20.0f);
		g.FindMutable(glitch)->texts["Code"] = "float slice = floor(A.y * 28.0);\nfloat tick = floor(B.x * 10.0);\nfloat r = frac(sin(slice * 127.1 + tick * 311.7) * 43758.5453);\nfloat shift = step(0.86, r) * (r - 0.86) * 0.22 * (C.x - 0.5);\nOut = float4(saturate(A.x + shift), A.y, 0.0, 0.0);";
		const uint32_t splitG = add("Split", -200.0f, 20.0f);
		const uint32_t glitchUv = add("Combine", -40.0f, 20.0f);
		const uint32_t ca = add("Chromatic Aberration", 100.0f, -40.0f);
		set(ca, "Amount", { 0.016f, 0.0f, 0.0f, 0.0f });
		const uint32_t scan = add("Scanlines", 100.0f, 140.0f);
		set(scan, "Lines", { 320.0f, 0.0f, 0.0f, 0.0f });
		set(scan, "Strength", { 0.24f, 0.0f, 0.0f, 0.0f });
		const uint32_t mul = add("Multiply", 220.0f, 20.0f);

		link(uv, "UV", hashScale, "A");
		link(hashScale, "Result", hash, "Position");
		link(uv, "UV", glitch, "A");
		link(time, "Time", glitch, "B");
		link(hash, "Value", glitch, "C");
		link(glitch, "Out", splitG, "Value");
		link(splitG, "R", glitchUv, "R");
		link(splitG, "G", glitchUv, "G");
		link(glitchUv, "RG", ca, "UV");
		link(glitchUv, "RG", scan, "UV");
		link(ca, "RGB", mul, "A");
		link(scan, "Mask", mul, "B");
		link(mul, "Result", out, "Color");
	} else if (name == "Lens") {
		// Vignette toward tint colour, quadratic radial chromatic aberration (r^2), and multiplicative film grain.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t uv = add("Screen UV", -960.0f, -80.0f);
		const uint32_t polar = add("Polar Coordinates", -740.0f, -80.0f);
		const uint32_t r2 = add("Power", -540.0f, -80.0f);
		set(r2, "Exponent", { 2.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t caAmt = add("Multiply", -360.0f, -80.0f);
		set(caAmt, "B", { 0.025f, 0.025f, 0.025f, 0.025f });
		const uint32_t ca = add("Chromatic Aberration", -160.0f, -80.0f);

		const uint32_t time = add("Time", -960.0f, 180.0f);
		const uint32_t timeShift = add("Multiply", -760.0f, 180.0f);
		set(timeShift, "B", { 37.0f, 53.0f, 0.0f, 0.0f });
		const uint32_t uvPx = add("Multiply", -760.0f, 60.0f);
		set(uvPx, "B", { 512.0f, 512.0f, 0.0f, 0.0f });
		const uint32_t grainPos = add("Add", -560.0f, 120.0f);
		const uint32_t hash = add("Hash / Dither", -380.0f, 120.0f);
		set(hash, "Mode", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t grain = add("Remap", -200.0f, 120.0f);
		set(grain, "Out Min", { 0.94f, 0.0f, 0.0f, 0.0f });
		set(grain, "Out Max", { 1.06f, 0.0f, 0.0f, 0.0f });
		const uint32_t grained = add("Multiply", 20.0f, 0.0f);

		const uint32_t vig = add("Vignette Mask", -380.0f, 300.0f);
		set(vig, "Radius", { 0.88f, 0.0f, 0.0f, 0.0f });
		set(vig, "Softness", { 0.55f, 0.0f, 0.0f, 0.0f });
		const uint32_t edge = add("One Minus", -180.0f, 300.0f);
		const uint32_t tint = add("Color", -180.0f, 420.0f);
		set(tint, "Color", { 0.03f, 0.02f, 0.06f, 1.0f });
		const uint32_t mix = add("Lerp", 160.0f, 60.0f);

		link(uv, "UV", polar, "UV");
		link(polar, "Distance", r2, "Base");
		link(r2, "Result", caAmt, "A");
		link(uv, "UV", ca, "UV");
		link(caAmt, "Result", ca, "Amount");
		link(uv, "UV", uvPx, "A");
		link(time, "Time", timeShift, "A");
		link(uvPx, "Result", grainPos, "A");
		link(timeShift, "Result", grainPos, "B");
		link(grainPos, "Result", hash, "Position");
		link(hash, "Value", grain, "Value");
		link(ca, "RGB", grained, "A");
		link(grain, "Result", grained, "B");
		link(vig, "Mask", edge, "Value");
		link(grained, "Result", mix, "A");
		link(tint, "RGB", mix, "B");
		link(edge, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "Sun Glare") {
		// HDR radial streaks emerging from Sun Screen Position, gated by Sun Visible.
		set(out, "Stage", { 0.0f, 0.0f, 0.0f, 0.0f }); // Before Tone Mapping (HDR)
		const uint32_t uv = add("Screen UV", -760.0f, 60.0f);
		const uint32_t sunUv = add("Sun Screen Position", -760.0f, -80.0f);
		const uint32_t sunVis = add("Sun Visible", -560.0f, 220.0f);
		const uint32_t streaks = add("Radial Blur", -440.0f, -120.0f);
		set(streaks, "Strength", { 0.25f, 0.0f, 0.0f, 0.0f });
		const uint32_t dist = add("Distance", -540.0f, 60.0f);
		const uint32_t falloff = add("Smoothstep", -360.0f, 60.0f);
		set(falloff, "Min", { 0.0f, 0.0f, 0.0f, 0.0f });
		set(falloff, "Max", { 0.65f, 0.0f, 0.0f, 0.0f });
		const uint32_t nearSun = add("One Minus", -180.0f, 60.0f);
		const uint32_t gate = add("Multiply", -20.0f, 120.0f);
		const uint32_t warm = add("Color", -200.0f, 260.0f);
		set(warm, "Color", { 1.1f, 0.85f, 0.50f, 1.0f });
		const uint32_t glareCol = add("Multiply", 60.0f, -20.0f);
		const uint32_t glareScaled = add("Multiply", 140.0f, 80.0f);
		const uint32_t scene = add("Scene Color", -180.0f, -240.0f);
		const uint32_t combined = add("Add", 220.0f, -40.0f);

		link(sunUv, "UV", streaks, "Center");
		link(uv, "UV", dist, "A");
		link(sunUv, "UV", dist, "B");
		link(dist, "Result", falloff, "Value");
		link(falloff, "Result", nearSun, "Value");
		link(nearSun, "Result", gate, "A");
		link(sunVis, "Visible", gate, "B");
		link(streaks, "RGB", glareCol, "A");
		link(warm, "RGB", glareCol, "B");
		link(glareCol, "Result", glareScaled, "A");
		link(gate, "Result", glareScaled, "B");
		link(scene, "RGB", combined, "A");
		link(glareScaled, "Result", combined, "B");
		link(combined, "Result", out, "Color");
	} else if (name == "LUT Grade") {
		// Colour grading via a 2D horizontal strip 3D LUT (ships with a neutral 16x16x16 identity LUT).
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t scene = add("Scene Color", -260.0f, 0.0f);
		const uint32_t lut = add("LUT Sample", 0.0f, 0.0f);
		g.FindMutable(lut)->texts["LUT Texture"] = "Resources/Texture/identity_lut_16.png";
		set(lut, "Size", { 0.0f, 0.0f, 0.0f, 0.0f }); // 16
		link(scene, "RGB", lut, "Color");
		link(lut, "RGB", out, "Color");
	} else if (name == "Burn Transition") {
		// Dissolves from Previous Frame (or CaptureScreen()) into Scene Color with a glowing ember edge as Progress goes 0 -> 1.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		g.parameters.push_back({ "Progress", PinType::Float, { 0.0f, 0.0f, 0.0f, 0.0f } });
		const uint32_t uv = add("Screen UV", -760.0f, 120.0f);
		const uint32_t noise = add("Noise", -540.0f, 120.0f);
		set(noise, "Scale", { 8.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t progress = add("Parameter", -540.0f, 260.0f);
		g.FindMutable(progress)->texts["Name"] = "Progress";
		const uint32_t dissolve = add("Dissolve", -300.0f, 140.0f);
		set(dissolve, "Edge Width", { 0.08f, 0.0f, 0.0f, 0.0f });
		const uint32_t scene = add("Scene Color", -300.0f, -160.0f);
		const uint32_t prev = add("Previous Frame", -300.0f, -20.0f);
		const uint32_t blend = add("Lerp", -40.0f, -60.0f);
		const uint32_t emberCol = add("Color", -300.0f, 320.0f);
		set(emberCol, "Color", { 2.5f, 0.75f, 0.15f, 1.0f });
		const uint32_t ember = add("Multiply", -40.0f, 220.0f);
		const uint32_t finalCol = add("Add", 140.0f, 20.0f);

		link(uv, "UV", noise, "UV");
		link(noise, "Noise", dissolve, "Mask");
		link(progress, "Value", dissolve, "Amount");
		link(scene, "RGB", blend, "A");
		link(prev, "RGB", blend, "B");
		link(dissolve, "Opacity", blend, "Alpha");
		link(emberCol, "RGB", ember, "A");
		link(dissolve, "Edge", ember, "B");
		link(blend, "Result", finalCol, "A");
		link(ember, "Result", finalCol, "B");
		link(finalCol, "Result", out, "Color");
	} else if (name == "Wipe Transition") {
		// Soft horizontal wipe from Previous Frame (or CaptureScreen()) into Scene Color as Progress goes 0 -> 1.
		set(out, "Stage", { 1.0f, 0.0f, 0.0f, 0.0f });
		g.parameters.push_back({ "Progress", PinType::Float, { 0.0f, 0.0f, 0.0f, 0.0f } });
		const uint32_t uv = add("Screen UV", -720.0f, 120.0f);
		const uint32_t splitUv = add("Split", -520.0f, 120.0f);
		const uint32_t progress = add("Parameter", -520.0f, 260.0f);
		g.FindMutable(progress)->texts["Name"] = "Progress";
		const uint32_t diff = add("Subtract", -320.0f, 160.0f);
		const uint32_t mask = add("Smoothstep", -140.0f, 160.0f);
		set(mask, "Min", { -0.02f, 0.0f, 0.0f, 0.0f });
		set(mask, "Max", { 0.02f, 0.0f, 0.0f, 0.0f });
		const uint32_t scene = add("Scene Color", -140.0f, -120.0f);
		const uint32_t prev = add("Previous Frame", -140.0f, 10.0f);
		const uint32_t mix = add("Lerp", 100.0f, 0.0f);

		link(uv, "UV", splitUv, "Value");
		link(splitUv, "R", diff, "A");
		link(progress, "Value", diff, "B");
		link(diff, "Result", mask, "Value");
		link(scene, "RGB", mix, "A");
		link(prev, "RGB", mix, "B");
		link(mask, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	} else if (name == "Hit Invert") {
		// Impact flash: HDR colour invert around mid-grey + radial blur toward the centre, driven by Pulse (0..1).
		set(out, "Stage", { 0.0f, 0.0f, 0.0f, 0.0f }); // Before Tone Mapping (HDR)
		g.parameters.push_back({ "Pulse", PinType::Float, { 1.0f, 1.0f, 1.0f, 1.0f } });
		const uint32_t pulse = add("Parameter", -680.0f, 160.0f);
		g.FindMutable(pulse)->texts["Name"] = "Pulse";
		const uint32_t blurStr = add("Multiply", -480.0f, 80.0f);
		set(blurStr, "B", { 0.14f, 0.14f, 0.14f, 0.14f });
		const uint32_t blur = add("Radial Blur", -280.0f, -20.0f);
		const uint32_t inv = add("One Minus", -80.0f, -20.0f);
		const uint32_t invSafe = add("Max", 60.0f, -20.0f);
		set(invSafe, "B", { 0.0f, 0.0f, 0.0f, 0.0f });
		const uint32_t pulseSat = add("Saturate", -80.0f, 180.0f);
		const uint32_t scene = add("Scene Color", -80.0f, -180.0f);
		const uint32_t mix = add("Lerp", 180.0f, 0.0f);

		link(pulse, "Value", blurStr, "A");
		link(blurStr, "Result", blur, "Strength");
		link(blur, "RGB", inv, "Value");
		link(inv, "Result", invSafe, "A");
		link(pulse, "Value", pulseSat, "Value");
		link(scene, "RGB", mix, "A");
		link(invSafe, "Result", mix, "B");
		link(pulseSat, "Result", mix, "Alpha");
		link(mix, "Result", out, "Color");
	}
	// "Blank" (and unknown names): Scene Color straight into the output, a starting point that changes nothing
	if (g.nodes.size() == 1) {
		const uint32_t scene = add("Scene Color", 0.0f, 0.0f);
		link(scene, "RGB", out, "Color");
	}
	return g;
}
