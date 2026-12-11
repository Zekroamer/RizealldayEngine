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
	}
	// "Blank" (and unknown names): Scene Color straight into the output, a starting point that changes nothing
	if (g.nodes.size() == 1) {
		const uint32_t scene = add("Scene Color", 0.0f, 0.0f);
		link(scene, "RGB", out, "Color");
	}
	return g;
}
