#include "NodeGraph.h"
#include <format>
#include <algorithm>
#include <cctype>
#include <cmath>

// The node types of the effect graphs. Names are stable ids (saved in graph files) and the English labels.
// Every node: one sentence of tooltip, inputs with useful defaults, outputs that say what they give.

namespace {
	PinDef In(const char* name, PinType type, Vector4 value = { 0.0f, 0.0f, 0.0f, 0.0f }, const char* tooltip = "")
	{
		return { name, type, value, tooltip };
	}
	PinDef Out(const char* name, PinType type, const char* tooltip = "") { return { name, type, {}, tooltip }; }
	/// An input that, left unconnected, reads `expr` (shown as `label` in the editor)
	PinDef Auto(const char* name, PinType type, const char* expr, const char* label, const char* tooltip = "")
	{
		PinDef pin{ name, type, {}, tooltip };
		pin.defaultExpr = expr;
		pin.defaultLabel = label;
		return pin;
	}
	Vector4 F(float v) { return { v, v, v, v }; }

	/// A node with one Any result made from its inputs: `pattern` uses {0}, {1}, ... for the inputs
	NodeDef AnyMath(const char* type, const char* tooltip, std::vector<PinDef> inputs, const char* pattern)
	{
		NodeDef def;
		def.type = type;
		def.category = "Math";
		def.tooltip = tooltip;
		def.inputs = std::move(inputs);
		def.outputs = { Out("Result", PinType::Any) };
		const std::string fmt = pattern;
		def.emit = [fmt](const NodeEmitContext& c) {
			std::string expr = fmt;
			for (size_t i = 0; i < c.in.size(); ++i) {
				const std::string key = "{" + std::to_string(i) + "}";
				for (size_t at = expr.find(key); at != std::string::npos; at = expr.find(key, at + c.in[i].size())) expr.replace(at, key.size(), c.in[i]);
			}
			return c.Declare(0) + expr + ";";
		};
		return def;
	}

	void RegisterCommonNodes(NodeLibrary& lib)
	{
		// ---- Values ----
		{
			NodeDef def;
			def.type = "Float";
			def.category = "Values";
			def.tooltip = "A single number you choose.";
			def.params = { { "Value", ParamKind::Float, F(1.0f) } };
			def.outputs = { Out("Value", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + HlslLiteral(c.Value("Value"), PinType::Float) + ";"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Vector3";
			def.category = "Values";
			def.tooltip = "Three numbers you choose (a direction or a position).";
			def.params = { { "Value", ParamKind::Vector3, { 0.0f, 1.0f, 0.0f, 0.0f } } };
			def.outputs = { Out("Value", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + HlslLiteral(c.Value("Value"), PinType::Float3) + ";"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Color";
			def.category = "Values";
			def.tooltip = "A colour you pick. RGB is the colour, A its opacity; values above 1 glow.";
			def.params = { { "Color", ParamKind::Color, { 1.0f, 1.0f, 1.0f, 1.0f } } };
			def.outputs = { Out("RGB", PinType::Float3), Out("RGBA", PinType::Float4), Out("A", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(1) + HlslLiteral(c.Value("Color"), PinType::Float4) + ";\n" +
					c.Declare(0) + c.Out(1) + ".rgb;\n" + c.Declare(2) + c.Out(1) + ".a;";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Time";
			def.category = "Values";
			def.tooltip = "Seconds since the game started. Feed it to Sin or Panner to make things move.";
			def.outputs = { Out("Time", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gTime;"; };
			lib.Register(def);
		}

		// ---- Math (work on any size: a Float, a colour, a direction) ----
		lib.Register(AnyMath("Add", "A + B.", { In("A", PinType::Any), In("B", PinType::Any) }, "{0} + {1}"));
		lib.Register(AnyMath("Subtract", "A - B.", { In("A", PinType::Any), In("B", PinType::Any) }, "{0} - {1}"));
		lib.Register(AnyMath("Multiply", "A x B. Use it to tint (colour x colour) or to scale.", { In("A", PinType::Any, F(1.0f)), In("B", PinType::Any, F(1.0f)) }, "{0} * {1}"));
		lib.Register(AnyMath("Divide", "A / B (B = 0 gives 0).", { In("A", PinType::Any, F(1.0f)), In("B", PinType::Any, F(1.0f)) }, "{0} * sign({1}) / max(abs({1}), 1e-6)"));
		lib.Register(AnyMath("Min", "The smaller of A and B.", { In("A", PinType::Any), In("B", PinType::Any) }, "min({0}, {1})"));
		lib.Register(AnyMath("Max", "The larger of A and B.", { In("A", PinType::Any), In("B", PinType::Any) }, "max({0}, {1})"));
		lib.Register(AnyMath("Power", "Base to the power Exponent. Above 1 makes soft gradients sharper.", { In("Base", PinType::Any, F(0.5f)), In("Exponent", PinType::Float, F(2.0f)) }, "pow(max({0}, 0), {1})"));
		lib.Register(AnyMath("Lerp", "Blends from A (Alpha 0) to B (Alpha 1).", { In("A", PinType::Any), In("B", PinType::Any, F(1.0f)), In("Alpha", PinType::Float, F(0.5f)) }, "lerp({0}, {1}, {2})"));
		lib.Register(AnyMath("Clamp", "Keeps Value between Min and Max.", { In("Value", PinType::Any), In("Min", PinType::Float, F(0.0f)), In("Max", PinType::Float, F(1.0f)) }, "clamp({0}, {1}, {2})"));
		lib.Register(AnyMath("Saturate", "Keeps Value between 0 and 1.", { In("Value", PinType::Any) }, "saturate({0})"));
		lib.Register(AnyMath("Abs", "Removes the minus sign.", { In("Value", PinType::Any) }, "abs({0})"));
		lib.Register(AnyMath("Frac", "The part after the decimal point: 2.75 gives 0.75. Repeats a 0..1 ramp.", { In("Value", PinType::Any) }, "frac({0})"));
		lib.Register(AnyMath("One Minus", "1 - Value. Turns a mask inside out.", { In("Value", PinType::Any) }, "1 - {0}"));
		lib.Register(AnyMath("Sin", "A wave between -1 and 1. Feed it Time to pulse.", { In("Value", PinType::Any) }, "sin({0})"));
		lib.Register(AnyMath("Cos", "Like Sin, a quarter wave later.", { In("Value", PinType::Any) }, "cos({0})"));
		lib.Register(AnyMath("Step", "1 where Value is at least Edge, else 0. A hard cut-off (dissolve).", { In("Edge", PinType::Float, F(0.5f)), In("Value", PinType::Any) }, "step({0}, {1})"));
		lib.Register(AnyMath("Smoothstep", "Like Step, with a soft edge from Min to Max.", { In("Min", PinType::Float, F(0.0f)), In("Max", PinType::Float, F(1.0f)), In("Value", PinType::Any) }, "smoothstep({0}, {1}, {2})"));
		{
			// Your own HLSL: A..D in (all the same size, a Float splats), Out (float4) back
			NodeDef def;
			def.type = "Custom Code";
			def.category = "Math";
			def.tooltip = "Your own HLSL. Read A, B, C, D and write the result to Out (float4). The shader's inputs (uv, gTime, ...) can be used too.";
			def.inputs = { In("A", PinType::Any), In("B", PinType::Any), In("C", PinType::Any), In("D", PinType::Any) };
			def.outputs = { Out("Out", PinType::Float4) };
			ParamDef code{ "Code", ParamKind::Code, {}, 0.0f, 0.0f, {}, "HLSL statements. Errors show on this node with their line." };
			code.defaultText = "// A, B, C, D come in; write Out (float4)\nOut = float4(1, 1, 1, 1);";
			def.params = { code };
			def.emit = [](const NodeEmitContext& c) {
				const std::string type = HlslTypeName(c.anyType == PinType::Any ? PinType::Float : c.anyType);
				// #line: compiler errors in the user's text name this node and its own line numbers
				return c.Declare(0) + "0;\n{\n" + std::format("{0} A = {1};\n{0} B = {2};\n{0} C = {3};\n{0} D = {4};\n", type, c.in[0], c.in[1], c.in[2], c.in[3]) +
					"float4 Out = 0;\n" + std::format("#line 1 \"node{}\"\n", c.node->id) + c.Text("Code") + "\n#line 1 \"graph\"\n" + c.Out(0) + " = Out;\n}";
			};
			lib.Register(def);
		}
		{
			// A function from a shader file of the project: float4 Name(float4 a, float4 b, float4 c, float4 d)
			NodeDef def;
			def.type = "Shader Function";
			def.category = "Math";
			def.tooltip = "Calls a function of a shader file (Assets/Shaders/*.hlsl): float4 Name(float4 a, float4 b, float4 c, float4 d). Inputs A..D are widened to float4.";
			def.inputs = { In("A", PinType::Any), In("B", PinType::Any), In("C", PinType::Any), In("D", PinType::Any) };
			def.independentAny = true; // a UV and a colour can go in side by side
			def.outputs = { Out("Out", PinType::Float4) };
			ParamDef file{ "File", ParamKind::File, {}, 0.0f, 0.0f, {}, "The shader file (.hlsl) with the function. Edit it in the Studio: saving rebuilds every graph that uses it." };
			file.extension = ".hlsl";
			ParamDef function{ "Function", ParamKind::Text, {}, 0.0f, 0.0f, {}, "The function's name in the file." };
			function.defaultText = "Effect";
			def.params = { file, function };
			def.emit = [](const NodeEmitContext& c) {
				const std::string name = c.Text("Function");
				if (c.Text("File").empty()) return c.Declare(0) + "float4(0.0, 0.0, 0.0, 0.0);"; // not set up yet
				const bool valid = !name.empty() && !std::isdigit(static_cast<unsigned char>(name[0])) &&
					std::all_of(name.begin(), name.end(), [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; });
				if (!valid) {
					if (c.problem) *c.problem = "Function must be a name (letters, digits and _).";
					return c.Declare(0) + "float4(0.0, 0.0, 0.0, 0.0);";
				}
				static const char* pad[] = { "float4({0}, 0, 0, 0)", "float4({0}, 0, 0, 0)", "float4({0}, 0, 0)", "float4({0}, 0)", "{0}" };
				const auto widen = [&](size_t i) {
					std::string v = pad[static_cast<int>(c.inTypes[i] == PinType::Any ? PinType::Float : c.inTypes[i])];
					v.replace(v.find("{0}"), 3, c.in[i]);
					return v;
				};
				// #line: a call to a function the file does not have is reported on this node
				return std::format("#line 1 \"node{}\"\n", c.node->id) + c.Declare(0) + name + "(" + widen(0) + ", " + widen(1) + ", " +
					widen(2) + ", " + widen(3) + ");\n#line 1 \"graph\"";
			};
			lib.Register(def);
		}
		lib.Register(AnyMath("Remap", "Moves Value from the In range to the Out range.",
			{ In("Value", PinType::Any), In("In Min", PinType::Float, F(0.0f)), In("In Max", PinType::Float, F(1.0f)), In("Out Min", PinType::Float, F(0.0f)), In("Out Max", PinType::Float, F(1.0f)) },
			"{3} + ({0} - {1}) * ({4} - {3}) * (abs({2} - {1}) > 1e-6 ? 1.0 / ({2} - {1}) : 0.0)"));

		// ---- Vectors ----
		{
			NodeDef def;
			def.type = "Length";
			def.category = "Vector";
			def.tooltip = "How long a vector is (distance from zero).";
			def.inputs = { In("Value", PinType::Any) };
			def.outputs = { Out("Result", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "length(" + c.in[0] + ");"; };
			lib.Register(def);
		}
		lib.Register([] {
			NodeDef def = AnyMath("Normalize", "The same direction with length 1 (zero stays zero).", { In("Value", PinType::Any, { 0.0f, 1.0f, 0.0f, 0.0f }) }, "({0}) * (length({0}) > 1e-6 ? 1.0 / length({0}) : 0.0)");
			def.category = "Vector";
			return def;
		}());
		{
			NodeDef def;
			def.type = "Dot";
			def.category = "Vector";
			def.tooltip = "How much A points along B (1 = same way, 0 = across, -1 = opposite, for length-1 vectors).";
			def.inputs = { In("A", PinType::Any), In("B", PinType::Any) };
			def.outputs = { Out("Result", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "dot(" + c.in[0] + ", " + c.in[1] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Distance";
			def.category = "Vector";
			def.tooltip = "How far apart A and B are.";
			def.inputs = { In("A", PinType::Any), In("B", PinType::Any) };
			def.outputs = { Out("Result", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "distance(" + c.in[0] + ", " + c.in[1] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Cross";
			def.category = "Vector";
			def.tooltip = "A direction at right angles to both A and B.";
			def.inputs = { In("A", PinType::Float3, { 1.0f, 0.0f, 0.0f, 0.0f }), In("B", PinType::Float3, { 0.0f, 1.0f, 0.0f, 0.0f }) };
			def.outputs = { Out("Result", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "cross(" + c.in[0] + ", " + c.in[1] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Split";
			def.category = "Vector";
			def.tooltip = "Takes a colour or vector apart into its channels (missing channels give 0).";
			def.inputs = { In("Value", PinType::Any) };
			def.outputs = { Out("R", PinType::Float), Out("G", PinType::Float), Out("B", PinType::Float), Out("A", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				static const char* pad[] = { "", "float4({0}, 0, 0, 0)", "float4({0}, 0, 0)", "float4({0}, 0)", "{0}" };
				std::string v = pad[static_cast<int>(c.anyType)];
				v.replace(v.find("{0}"), 3, c.in[0]);
				const std::string tmp = c.Out(0) + "_v";
				return "float4 " + tmp + " = " + v + ";\n" + c.Declare(0) + tmp + ".x;\n" + c.Declare(1) + tmp + ".y;\n" + c.Declare(2) + tmp + ".z;\n" + c.Declare(3) + tmp + ".w;";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Combine";
			def.category = "Vector";
			def.tooltip = "Builds a vector or colour from single channels.";
			def.inputs = { In("R", PinType::Float), In("G", PinType::Float), In("B", PinType::Float), In("A", PinType::Float, F(1.0f)) };
			def.outputs = { Out("RG", PinType::Float2), Out("RGB", PinType::Float3), Out("RGBA", PinType::Float4) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(2) + "float4(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + ", " + c.in[3] + ");\n" +
					c.Declare(0) + c.Out(2) + ".xy;\n" + c.Declare(1) + c.Out(2) + ".xyz;";
			};
			lib.Register(def);
		}
	}

	NodeDef MaterialNode(const char* type, const char* category, const char* tooltip)
	{
		NodeDef def;
		def.type = type;
		def.category = category;
		def.tooltip = tooltip;
		def.domains = kDomainMaterial | kDomainMesh | kDomainScreen; // UV tools also bend the screen
		return def;
	}

	/// On a mesh, the particle's UV is the mesh's first UV set and particle age means nothing: time stands in
	void MeshDefaults(NodeDef& def)
	{
		for (PinDef& pin : def.inputs) {
			if (pin.defaultExpr == "uv") pin.meshLabel = "Mesh UV";
			if (pin.defaultExpr == "particleAge") {
				pin.meshExpr = "frac(gTime)";
				pin.meshLabel = "Time (repeats every second)";
			}
		}
	}

	void RegisterMaterialNodes(NodeLibrary& lib)
	{
		const auto registerNode = [&lib](NodeDef def) {
			if (def.domains & (kDomainMesh | kDomainScreen)) MeshDefaults(def);
			if ((def.domains & kDomainMesh) && def.type != "Texture Sample") def.domains |= kDomainMeshVertex;
			lib.Register(std::move(def));
		};
		// ---- What the pixel knows ----
		{
			NodeDef def = MaterialNode("UV", "Particle", "Where the pixel is on the particle: (0,0) top left, (1,1) bottom right.");
			def.domains = kDomainMaterial; // meshes have Mesh UV
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "uv;"; };
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Particle Color", "Particle", "The particle's colour from its GPU Particles settings (Color Start to Color End).");
			def.domains = kDomainEffects;
			def.outputs = { Out("RGB", PinType::Float3), Out("A", PinType::Float), Out("RGBA", PinType::Float4) };
			def.emit = [](const NodeEmitContext& c) {
				const char* v = c.domain == kDomainMaterial ? "vertexColor" : "color";
				return c.Declare(0) + std::format("{}.rgb;\n", v) + c.Declare(1) + std::format("{}.a;\n", v) + c.Declare(2) + v + ";";
			};
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Particle Age", "Particle", "0 when the particle is born, 1 when it dies.");
			def.domains = kDomainEffects;
			def.outputs = { Out("Age", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "particleAge;"; };
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Particle Random", "Particle", "A number from 0 to 1, different for every particle. Use it so they do not all look the same.");
			def.domains = kDomainEffects;
			def.outputs = { Out("Random", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "particleRandom;"; };
			registerNode(def);
		}

		// ---- Textures and UV ----
		{
			NodeDef def = MaterialNode("Texture Sample", "Texture", "Reads a texture. No texture chosen = the GPU Particles' own Texture (on a mesh: the object's texture).");
			def.params = { { "Texture", ParamKind::Texture, {}, 0.0f, 0.0f, {}, "The picture to read. Empty = the emitter's own texture (on a mesh: the object's texture, on the screen: white)." },
				{ "Wrap", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Clamp", "Repeat" }, "Repeat when the UV scrolls (Panner) or tiles." } };
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV") };
			def.outputs = { Out("RGB", PinType::Float3), Out("A", PinType::Float), Out("RGBA", PinType::Float4) };
			def.emit = [](const NodeEmitContext& c) {
				const int slot = c.AddTexture(c.Text("Texture"));
				const bool wrap = c.Value("Wrap").x >= 0.5f;
				// Objects sample with wrap on s0 (gSampler) and clamp on s2; particles clamp on gSampler
				const char* sampler = c.domain == kDomainMesh ? (wrap ? "gSampler" : "gMeshClampSampler") : (wrap ? "gWrapSampler" : "gSampler");
				return c.Declare(2) + std::format("gTexture{}.Sample({}, {});\n", (std::min)(slot, 3), sampler, c.in[0]) +
					c.Declare(0) + c.Out(2) + ".rgb;\n" + c.Declare(1) + c.Out(2) + ".a;";
			};
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Panner", "Texture", "Slides the UV over time: scrolling fire, flowing energy. Set the texture to Repeat.");
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV"), In("Speed", PinType::Float2, { 0.0f, -0.5f, 0.0f, 0.0f }, "How far per second (1 = the whole texture)."),
				Auto("Time", PinType::Float, "gTime", "Game Time") };
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + c.in[0] + " + " + c.in[1] + " * " + c.in[2] + ";"; };
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Rotator", "Texture", "Turns the UV around Center over time: spinning rings and portals.");
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV"), In("Center", PinType::Float2, { 0.5f, 0.5f, 0.0f, 0.0f }),
				In("Turns per Second", PinType::Float, F(0.25f)), Auto("Time", PinType::Float, "gTime", "Game Time") };
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "GraphRotate(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + " * " + c.in[3] + " * 6.2831853);"; };
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Flipbook", "Texture", "Plays a sprite sheet (Columns x Rows pictures) over the particle's life.");
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV"), In("Columns", PinType::Float, F(4.0f)), In("Rows", PinType::Float, F(4.0f)),
				Auto("Progress", PinType::Float, "particleAge", "Particle Age", "0 = first picture, 1 = last.") };
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "GraphFlipbook(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + ", " + c.in[3] + " * max(floor(" + c.in[1] + "), 1) * max(floor(" + c.in[2] + "), 1));";
			};
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Polar Coordinates", "Texture", "Turns the square UV into a circle: Angle goes around, Distance goes out from the centre.");
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV"), In("Center", PinType::Float2, { 0.5f, 0.5f, 0.0f, 0.0f }) };
			def.outputs = { Out("UV", PinType::Float2), Out("Angle", PinType::Float), Out("Distance", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "GraphPolar(" + c.in[0] + ", " + c.in[1] + ");\n" + c.Declare(1) + c.Out(0) + ".x;\n" + c.Declare(2) + c.Out(0) + ".y;";
			};
			registerNode(def);
		}

		// ---- Shapes and masks ----
		{
			NodeDef def = MaterialNode("Noise", "Shape", "Soft random clouds from 0 to 1. Scale = how many blobs across the particle.");
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV"), In("Scale", PinType::Float, F(6.0f)) };
			def.outputs = { Out("Noise", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "GraphFractalNoise(" + c.in[0] + " * " + c.in[1] + ");"; };
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Radial Gradient", "Shape", "1 in the middle, fading to 0 at Radius. Softness 0 = a hard circle.");
			def.inputs = { Auto("UV", PinType::Float2, "uv", "Particle UV"), In("Center", PinType::Float2, { 0.5f, 0.5f, 0.0f, 0.0f }),
				In("Radius", PinType::Float, F(0.5f)), In("Softness", PinType::Float, F(0.5f)) };
			def.outputs = { Out("Mask", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "1.0 - smoothstep(" + c.in[2] + " * (1.0 - saturate(" + c.in[3] + ")) - 1e-4, " + c.in[2] + ", distance(" + c.in[0] + ", " + c.in[1] + "));";
			};
			registerNode(def);
		}
		{
			NodeDef def = MaterialNode("Dissolve", "Shape", "Eats the particle away where Mask is below Amount (feed it Noise). Edge is a thin band to make glow.");
			def.inputs = { In("Mask", PinType::Float, F(0.5f), "Where it disappears first (low values go first)."),
				Auto("Amount", PinType::Float, "particleAge", "Particle Age", "0 = whole, 1 = gone."),
				In("Edge Width", PinType::Float, F(0.05f)) };
			def.outputs = { Out("Opacity", PinType::Float), Out("Edge", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "step(" + c.in[1] + ", " + c.in[0] + ");\n" +
					c.Declare(1) + c.Out(0) + " - step(" + c.in[1] + " + " + c.in[2] + ", " + c.in[0] + ");";
			};
			registerNode(def);
		}
	}

	constexpr uint32_t kDomainParticle = kDomainParticleSpawn | kDomainParticleUpdate;

	NodeDef ParticleNode(const char* type, const char* category, const char* tooltip, uint32_t domains)
	{
		NodeDef def;
		def.type = type;
		def.category = category;
		def.tooltip = tooltip;
		def.domains = domains;
		return def;
	}

	PinDef CurrentVelocity() { return Auto("Velocity", PinType::Float3, "velocity", "Current Velocity", "The velocity so far (chain forces one after another)."); }

	/// Piecewise linear over the sorted keys of `param`, evaluated at `t` (0..1)
	std::string KeyedValue(const NodeEmitContext& c, const std::string& param, PinType type, const std::string& t, const std::string& name)
	{
		const std::vector<GraphKey> keys = ReadGraphKeys(*c.node, param);
		const char* hlsl = HlslTypeName(type);
		std::string code = std::format("const float {0}_t = saturate({1});\n{2} {0} = {3};\n", name, t, hlsl, HlslLiteral(keys[0].value, type));
		for (size_t i = 1; i < keys.size(); ++i) {
			code += std::format("{0} = {0}_t >= {1} ? lerp({2}, {3}, saturate(({0}_t - {1}) / {4})) : {0};\n", name, HlslLiteral(Vector4{ keys[i - 1].time, 0, 0, 0 }, PinType::Float),
				HlslLiteral(keys[i - 1].value, type), HlslLiteral(keys[i].value, type), HlslLiteral(Vector4{ (std::max)(keys[i].time - keys[i - 1].time, 1.0e-4f), 0, 0, 0 }, PinType::Float));
		}
		return code;
	}

	void RegisterParticleNodes(NodeLibrary& lib)
	{
		// ---- What a particle knows ----
		{
			NodeDef def = ParticleNode("Particle Position", "Particle", "Where the particle is now (world space).", kDomainParticle);
			def.outputs = { Out("Position", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "position;"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Particle Velocity", "Particle", "Which way and how fast the particle flies (units per second).", kDomainParticle);
			def.outputs = { Out("Velocity", PinType::Float3), Out("Speed", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "velocity;\n" + c.Declare(1) + "length(velocity);"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Particle Lifetime", "Particle", "How many seconds the particle has lived, and how long it lives in all.", kDomainParticleUpdate);
			def.outputs = { Out("Age (s)", PinType::Float), Out("Lifetime (s)", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "age;\n" + c.Declare(1) + "life;"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Particle Size", "Particle", "The particle's size now (what Spawn gave it, or the last Update).", kDomainParticleUpdate);
			def.outputs = { Out("Size", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "size;"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Delta Time", "Values", "Seconds since the last frame. Multiply a speed by it to get a step.", kDomainParticle);
			def.outputs = { Out("Seconds", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gDeltaTime;"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Emitter", "Particle", "The GPU Particles object: its position and the direction it points (its Direction, turned with the object).", kDomainParticle);
			def.outputs = { Out("Position", PinType::Float3), Out("Direction", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gOrigin;\n" + c.Declare(1) + "gDirection;"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Parameter", "Values", "A value of this effect that each object and scripts can change (SetEffectParameter, SetScreenEffectParameter). Make them in the Parameters list.", kDomainParticle | kDomainMesh | kDomainMeshVertex | kDomainScreen);
			def.params = { { "Name", ParamKind::Parameter, {}, 0.0f, 0.0f, {}, "Which parameter of this graph to read." } };
			def.outputs = { Out("Value", PinType::Float4, "A number fills every channel; a vector or colour gives its channels.") };
			def.emit = [](const NodeEmitContext& c) {
				const std::string name = c.Text("Name");
				const int index = c.graph ? c.graph->FindParameter(name) : -1;
				if (index < 0) {
					if (c.problem) *c.problem = name.empty() ? "Choose a parameter (add one in the Parameters list first)." : std::format("There is no parameter called \"{}\" any more.", name);
					return c.Declare(0) + "0;";
				}
				const PinType type = c.graph->parameters[index].type;
				const std::string slot = std::format("gParams[{}]", index);
				if (type == PinType::Float) return c.Declare(0) + slot + ".xxxx;";
				if (type == PinType::Float3) return c.Declare(0) + "float4(" + slot + ".xyz, 0);";
				return c.Declare(0) + slot + ";";
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Random Range", "Values", "A random value between Min and Max, different for every particle (and fixed for its whole life).", kDomainParticle);
			def.inputs = { In("Min", PinType::Any), In("Max", PinType::Any, F(1.0f)) };
			def.outputs = { Out("Value", PinType::Any) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + std::format("lerp({}, {}, ({})GraphRandom4(seed, {}u));", c.in[0], c.in[1], HlslTypeName(c.anyType), c.node->id);
			};
			lib.Register(def);
		}

		// ---- Where new particles start ----
		{
			NodeDef def = ParticleNode("Sphere Shape", "Spawn Shape", "A random point in a ball (or on its surface). Direction points away from the centre: use it as the velocity for a burst.", kDomainParticleSpawn);
			def.params = { { "Fill", ParamKind::Choice, {}, 0.0f, 0.0f, { "Volume", "Surface" }, "Volume = anywhere inside, Surface = only on the outside." } };
			def.inputs = { In("Radius", PinType::Float, F(0.5f)), Auto("Center", PinType::Float3, "gOrigin", "Emitter Position") };
			def.outputs = { Out("Position", PinType::Float3), Out("Direction", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const uint32_t id = c.node->id;
				const std::string distance = c.Value("Fill").x >= 0.5f ? c.in[0] : std::format("{} * pow(GraphRandom(seed, {}u), 1.0 / 3.0)", c.in[0], id * 4u + 2u);
				return c.Declare(1) + std::format("GraphUnitSphere(GraphRandom(seed, {}u), GraphRandom(seed, {}u));\n", id * 4u, id * 4u + 1u) +
					c.Declare(0) + c.in[1] + " + " + c.Out(1) + " * " + distance + ";";
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Box Shape", "Spawn Shape", "A random point in a box of this Size around Center.", kDomainParticleSpawn);
			def.inputs = { In("Size", PinType::Float3, { 1.0f, 1.0f, 1.0f, 0.0f }), Auto("Center", PinType::Float3, "gOrigin", "Emitter Position") };
			def.outputs = { Out("Position", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + std::format("{} + ((float3)GraphRandom4(seed, {}u) - 0.5) * {};", c.in[1], c.node->id, c.in[0]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Ring Shape", "Spawn Shape", "A random point on a circle around Axis. Direction points outwards: a shockwave.", kDomainParticleSpawn);
			def.inputs = { In("Radius", PinType::Float, F(1.0f)), Auto("Center", PinType::Float3, "gOrigin", "Emitter Position"), Auto("Axis", PinType::Float3, "gDirection", "Emitter Direction") };
			def.outputs = { Out("Position", PinType::Float3), Out("Direction", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const std::string t = c.Out(0) + "_t", b = c.Out(0) + "_b", a = c.Out(0) + "_a";
				return std::format("float3 {0}, {1};\nGraphTangents(GraphSafeNormalize({2}, float3(0, 1, 0)), {0}, {1});\nconst float {3} = GraphRandom(seed, {4}u) * 6.2831853;\n", t, b, c.in[2], a, c.node->id) +
					c.Declare(1) + std::format("{} * cos({}) + {} * sin({});\n", t, a, b, a) + c.Declare(0) + c.in[1] + " + " + c.Out(1) + " * " + c.in[0] + ";";
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Cone Direction", "Spawn Shape", "A random direction at most Angle degrees away from Direction (0 = a straight line, 180 = every way).", kDomainParticle);
			def.inputs = { Auto("Direction", PinType::Float3, "gDirection", "Emitter Direction"), In("Angle", PinType::Float, F(30.0f)) };
			def.outputs = { Out("Direction", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const uint32_t id = c.node->id;
				return c.Declare(0) + std::format("GraphConeDirection({}, {}, GraphRandom(seed, {}u), GraphRandom(seed, {}u));", c.in[0], c.in[1], id * 2u, id * 2u + 1u);
			};
			lib.Register(def);
		}

		// ---- Forces: each takes the velocity so far and gives the new one ----
		{
			NodeDef def = ParticleNode("Gravity", "Forces", "Pulls every particle the same way (default: down, like the real world).", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), In("Acceleration", PinType::Float3, { 0.0f, -9.8f, 0.0f, 0.0f }) };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + c.in[0] + " + " + c.in[1] + " * gDeltaTime;"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Drag", "Forces", "Air resistance: slows particles down. 1 = loses most of its speed in about a second.", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), In("Amount", PinType::Float, F(1.0f)) };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + c.in[0] + " * saturate(1.0 - max(" + c.in[1] + ", 0) * gDeltaTime);"; };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Wind", "Forces", "Particles drift towards the wind's velocity. Strength = how quickly they catch it.", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), In("Wind Velocity", PinType::Float3, { 2.0f, 0.0f, 0.0f, 0.0f }), In("Strength", PinType::Float, F(1.0f)) };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + std::format("{0} + ({1} - {0}) * saturate(max({2}, 0) * gDeltaTime);", c.in[0], c.in[1], c.in[2]); };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Vortex", "Forces", "Spins particles around an axis through Center: tornados, magic circles. Pull draws them towards the axis.", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), Auto("Center", PinType::Float3, "gOrigin", "Emitter Position"), In("Axis", PinType::Float3, { 0.0f, 1.0f, 0.0f, 0.0f }),
				In("Spin", PinType::Float, F(3.0f), "How hard it turns them (negative = the other way)."), In("Pull", PinType::Float, F(0.0f)) };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const std::string axis = c.Out(0) + "_axis", r = c.Out(0) + "_r";
				return std::format("const float3 {0} = GraphSafeNormalize({1}, float3(0, 1, 0));\nfloat3 {2} = position - {3};\n{2} -= {0} * dot({2}, {0});\n", axis, c.in[2], r, c.in[1]) +
					c.Declare(0) + std::format("{} + (cross({}, {}) * {} - {} * {}) * gDeltaTime;", c.in[0], axis, r, c.in[3], r, c.in[4]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Curl Noise", "Forces", "Swirls particles along a smooth random flow: smoke, magic dust. Frequency = how small the swirls are.", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), In("Strength", PinType::Float, F(3.0f)), In("Frequency", PinType::Float, F(1.0f)), In("Change Speed", PinType::Float, F(0.3f), "How fast the flow itself changes over time.") };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + std::format("{} + GraphCurlNoise(position * {} + gTime * {}) * {} * gDeltaTime;", c.in[0], c.in[2], c.in[3], c.in[1]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Point Attractor", "Forces", "Pulls particles towards Target (negative Strength pushes them away). Radius 0 = from any distance.", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), Auto("Target", PinType::Float3, "gOrigin", "Emitter Position"), In("Strength", PinType::Float, F(5.0f)), In("Radius", PinType::Float, F(0.0f)) };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const std::string d = c.Out(0) + "_d";
				return std::format("const float3 {} = {} - position;\n", d, c.in[1]) +
					c.Declare(0) + std::format("{0} + GraphSafeNormalize({1}, 0) * {2} * gDeltaTime * (({3} <= 0 || length({1}) < {3}) ? 1.0 : 0.0);", c.in[0], d, c.in[2], c.in[3]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Floor Collision", "Forces", "Particles bounce off a flat floor at Height (world Y) instead of falling through.", kDomainParticleUpdate);
			def.inputs = { CurrentVelocity(), In("Height", PinType::Float, F(0.0f)), In("Bounce", PinType::Float, F(0.3f), "0 = stops, 1 = keeps its speed.") };
			def.outputs = { Out("Velocity", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const std::string v = c.Out(0);
				return c.Declare(0) + c.in[0] + ";\n" +
					std::format("if (position.y + {0}.y * gDeltaTime < {1})\n{{\nif ({0}.y < 0) {{ {0}.y *= -saturate({2}); {0}.xz *= 0.8; }}\nfloorClamp = max(floorClamp, {1});\n}}", v, c.in[1], c.in[2]);
			};
			lib.Register(def);
		}

		// ---- Over the particle's life ----
		{
			NodeDef def = ParticleNode("Curve", "Over Life", "A value that changes over the particle's life, drawn as keys (size over life, fade out).", kDomainEffects);
			def.params = { { "Curve", ParamKind::Curve, { 1.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, {}, "Time 0 = born, 1 = dies. Add keys to shape it." } };
			def.inputs = { Auto("Time", PinType::Float, "particleAge", "Particle Age") };
			def.outputs = { Out("Value", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return KeyedValue(c, "Curve", PinType::Float, c.in[0], c.Out(0)); };
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Gradient", "Over Life", "A colour that changes over the particle's life (fire: yellow, red, smoke).", kDomainEffects);
			def.params = { { "Gradient", ParamKind::Gradient, { 1.0f, 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, {}, "Time 0 = born, 1 = dies. Add keys for more colours." } };
			def.inputs = { Auto("Time", PinType::Float, "particleAge", "Particle Age") };
			def.outputs = { Out("RGBA", PinType::Float4), Out("RGB", PinType::Float3), Out("A", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return KeyedValue(c, "Gradient", PinType::Float4, c.in[0], c.Out(0)) + c.Declare(1) + c.Out(0) + ".rgb;\n" + c.Declare(2) + c.Out(0) + ".a;";
			};
			lib.Register(def);
		}
	}

	void RegisterParticleOutputs(NodeLibrary& lib)
	{
		{
			NodeDef def = ParticleNode("Spawn Output", "Output", "What every new particle starts with. Runs once, when it is born.", kDomainParticleSpawn);
			def.isOutput = true;
			def.inputs = { Auto("Position", PinType::Float3, "gOrigin", "Emitter Position"),
				Auto("Velocity", PinType::Float3, "gDirection", "Emitter Direction", "Units per second. Use a Spawn Shape's Direction x a speed for a burst."),
				In("Lifetime", PinType::Float, F(1.0f), "Seconds until it disappears."),
				In("Color", PinType::Float4, { 1.0f, 1.0f, 1.0f, 1.0f }, "Above 1 glows. The material sees it as the particle colour."),
				In("Size", PinType::Float, F(0.2f)), In("Rotation", PinType::Float, F(0.0f), "Degrees.") };
			def.emit = [](const NodeEmitContext& c) {
				const std::string o = std::format("o{}_", c.node->id);
				return std::format("const float3 {0}p = {1};\nconst float3 {0}v = {2};\nconst float {0}l = {3};\nconst float4 {0}c = {4};\nconst float {0}s = {5};\nconst float {0}r = {6};\n"
					"position = {0}p;\nvelocity = {0}v;\nlife = {0}l;\ncolor = {0}c;\nsize = {0}s;\nrotation = {0}r;", o, c.in[0], c.in[1], c.in[2], c.in[3], c.in[4], c.in[5]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = ParticleNode("Update Output", "Output", "Runs every frame for every living particle: its new velocity, colour, size; Kill removes it.", kDomainParticleUpdate);
			def.isOutput = true;
			def.inputs = { Auto("Velocity", PinType::Float3, "velocity", "Current Velocity", "The particle moves by this every second."),
				Auto("Color", PinType::Float4, "color", "Current Color"), Auto("Size", PinType::Float, "size", "Current Size"),
				Auto("Rotation", PinType::Float, "rotation", "Current Rotation", "Degrees."),
				In("Kill", PinType::Float, F(0.0f), "Above 0.5 removes the particle now (Step makes a good switch).") };
			def.emit = [](const NodeEmitContext& c) {
				const std::string o = std::format("o{}_", c.node->id);
				return std::format("const float3 {0}v = {1};\nconst float4 {0}c = {2};\nconst float {0}s = {3};\nconst float {0}r = {4};\nconst float {0}k = {5};\n"
					"velocity = {0}v;\ncolor = {0}c;\nsize = {0}s;\nrotation = {0}r;\nkill = {0}k;", o, c.in[0], c.in[1], c.in[2], c.in[3], c.in[4]);
			};
			lib.Register(def);
		}
	}

	void RegisterScreenNodes(NodeLibrary& lib)
	{
		const auto node = [](const char* type, const char* category, const char* tooltip) {
			NodeDef def;
			def.type = type;
			def.category = category;
			def.tooltip = tooltip;
			def.domains = kDomainScreen;
			return def;
		};
		const auto uvIn = [] { return Auto("UV", PinType::Float2, "screenUV", "Screen UV"); };
		// ---- What the screen knows ----
		{
			NodeDef def = node("Screen UV", "Screen", "Where the pixel is on the screen: (0,0) top left, (1,1) bottom right.");
			def.domains = kDomainScreen | kDomainMesh;
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "screenUV;"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Texel Size", "Screen", "The size of one pixel in UV (1 / width, 1 / height): steps for your own blurs and outlines.");
			def.outputs = { Out("Size", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gTexelSize;"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Aspect Ratio", "Screen", "Width divided by height (1.78 for 16:9). Multiply UV.x by it for round shapes.");
			def.outputs = { Out("Aspect", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gTexelSize.y / max(gTexelSize.x, 1e-6);"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Scene Color", "Screen", "The rendered scene at UV (HDR before tone mapping). For refraction on translucent meshes, offset Screen UV by normal.xy * strength and fall back to unoffset Screen UV if Linear Scene Depth < Pixel Depth to avoid foreground bleeding.");
			def.domains = kDomainScreen | kDomainMesh;
			def.readsScene = true;
			def.inputs = { uvIn() };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.domain == kDomainMesh) {
					return c.Declare(0) + "gViewOpaqueColor.SampleLevel(gMeshClampSampler, " + c.in[0] + ", 0.0).rgb;";
				}
				return c.Declare(0) + "ScreenSceneColor(" + c.in[0] + ");";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Scene Depth", "Screen", "How far the scene is at UV: 0 near the camera, 1 at the far plane (not linear: far things are bunched up near 1).");
			def.domains = kDomainScreen | kDomainMesh;
			def.readsScene = true;
			def.inputs = { uvIn() };
			def.outputs = { Out("Depth", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.domain == kDomainMesh) {
					return c.Declare(0) + "gViewOpaqueDepth.SampleLevel(gPointClampSampler, " + c.in[0] + ", 0.0);";
				}
				return c.Declare(0) + "gDepth.SampleLevel(gPointSampler, " + c.in[0] + ", 0);";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Scene Normal", "Screen", "View-space surface normal at UV decoded from the normal target (+Z faces the camera), plus Has Surface (0 on sky).");
			def.inputs = { uvIn() };
			def.outputs = { Out("Normal", PinType::Float3), Out("Has Surface", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.readsNormals) *c.readsNormals = true;
				return c.Declare(0) + "ScreenSceneNormal(" + c.in[0] + ");\n" + c.Declare(1) + "ScreenHasSurface(" + c.in[0] + ");";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Material Flags", "Screen", "Material flag bits at UV from the normal target: Stylized (toon), Skin (SSS), No Outline, and Receives SSR.");
			def.inputs = { uvIn() };
			def.outputs = { Out("Flags", PinType::Float), Out("Stylized", PinType::Float), Out("Skin", PinType::Float), Out("No Outline", PinType::Float), Out("Receives SSR", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.readsNormals) *c.readsNormals = true;
				const std::string f = c.Out(0) + "_raw";
				return "const uint " + f + " = ScreenMaterialFlagsRaw(" + c.in[0] + ");\n"
					+ c.Declare(0) + "(float)" + f + ";\n"
					+ c.Declare(1) + "((" + f + " & 1u) != 0u ? 1.0 : 0.0);\n"
					+ c.Declare(2) + "((" + f + " & 2u) != 0u ? 1.0 : 0.0);\n"
					+ c.Declare(3) + "((" + f + " & 4u) != 0u ? 1.0 : 0.0);\n"
					+ c.Declare(4) + "((" + f + " & 8u) != 0u ? 1.0 : 0.0);";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Linear Depth", "Screen", "Linear distance from the camera to the surface at UV, in world units.");
			def.inputs = { uvIn() };
			def.outputs = { Out("Depth", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenLinearDepth(" + c.in[0] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Camera Position", "Screen", "The active camera's position in world space.");
			def.domains = kDomainScreen | kDomainMesh | kDomainMeshVertex;
			def.outputs = { Out("Position", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.domain == kDomainScreen) return c.Declare(0) + "gCameraPos.xyz;";
				if (c.domain == kDomainMeshVertex) return c.Declare(0) + "gMeshCamera.worldPosition;";
				return c.Declare(0) + "gCamera.worldPosition;";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Camera Forward", "Screen", "Unit world-space direction the active camera is looking along.");
			def.outputs = { Out("Forward", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gCameraForward.xyz;"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Sun Direction", "Screen", "Unit world-space direction pointing toward the scene's directional light.");
			def.outputs = { Out("Direction", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gSunDirection.xyz;"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Sun Screen Position", "Screen", "Screen UV (0..1) where the directional sun projects on screen.");
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gSunScreen.xy;"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Sun Visible", "Screen", "1 while the directional sun projects inside the screen in front of the camera, 0 behind or off screen.");
			def.outputs = { Out("Visible", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "gSunScreen.z;"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Previous Frame", "Screen", "Final pre-UI colour of the previous frame (or the frame held by CaptureScreen() for transitions).");
			def.inputs = { uvIn() };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.readsHistory) *c.readsHistory = true;
				return c.Declare(0) + "ScreenPreviousFrame(" + c.in[0] + ");";
			};
			lib.Register(def);
		}
		// ---- Ready-made effects ----
		{
			NodeDef def = node("Chromatic Aberration", "Screen Effects", "Pulls red and blue apart towards the edges: hits, glitches, a cheap lens.");
			def.inputs = { uvIn(), In("Amount", PinType::Float, F(0.02f), "How far apart (0.02 = a little)."), In("Center", PinType::Float2, { 0.5f, 0.5f, 0.0f, 0.0f }) };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenChromaticAberration(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Radial Blur", "Screen Effects", "Smears the scene towards Center: speed lines, dashes, explosions.");
			def.inputs = { uvIn(), In("Center", PinType::Float2, { 0.5f, 0.5f, 0.0f, 0.0f }), In("Strength", PinType::Float, F(0.1f), "0 = none, 0.3 = strong.") };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenRadialBlur(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Blur", "Screen Effects", "Softens the scene (3x3 box). Radius in pixels.");
			def.inputs = { uvIn(), In("Radius", PinType::Float, F(2.0f), "Pixels between the samples.") };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenBlur(" + c.in[0] + ", " + c.in[1] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Pixelate", "Screen Effects", "Snaps the UV to big square blocks. Feed it into Scene Color for a retro look.");
			def.inputs = { uvIn(), In("Pixels Across", PinType::Float, F(160.0f), "How many blocks across the screen width.") };
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenPixelate(" + c.in[0] + ", " + c.in[1] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Wave Distort", "Screen Effects", "Moves the UV in waves over time: underwater, heat haze, dizziness. Feed it into Scene Color.");
			def.inputs = { uvIn(), In("Amplitude", PinType::Float, F(0.006f), "How far the pixels move (UV)."), In("Frequency", PinType::Float, F(20.0f), "Waves across the screen."),
				In("Speed", PinType::Float, F(2.0f)), Auto("Time", PinType::Float, "gTime", "Game Time") };
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + std::format("ScreenWave({}, {}, {}, {}, {});", c.in[0], c.in[1], c.in[2], c.in[3], c.in[4]); };
			lib.Register(def);
		}
		{
			NodeDef def = node("Vignette Mask", "Screen Effects", "1 in the middle, 0 in the corners. Multiply a colour by it, or use it as Intensity (damage flashes).");
			def.inputs = { uvIn(), In("Radius", PinType::Float, F(0.9f), "Where the dark part starts (1 = the corners)."), In("Softness", PinType::Float, F(0.5f)) };
			def.outputs = { Out("Mask", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenVignetteMask(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Depth Outline", "Screen Effects", "1 on the edges of objects (where the depth jumps): anime / toon outlines.");
			def.inputs = { uvIn(), In("Thickness", PinType::Float, F(1.0f), "In pixels."), In("Threshold", PinType::Float, F(0.002f), "Smaller = more lines.") };
			def.outputs = { Out("Edge", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenDepthEdge(" + c.in[0] + ", " + c.in[1] + ", " + c.in[2] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Sobel Edge", "Screen Effects", "Continuous edge strength (0..1) computed with a Sobel filter over Depth, Normal, or Color.");
			def.inputs = { uvIn(), In("Thickness", PinType::Float, F(1.0f), "In pixels.") };
			def.outputs = { Out("Edge", PinType::Float) };
			def.params = { { "Source", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Depth", "Normal", "Color" },
				"Which buffer the Sobel gradient reads: Depth, Normal (view-space), or Color luminance." } };
			def.emit = [](const NodeEmitContext& c) {
				const int src = static_cast<int>(c.Value("Source").x + 0.5f);
				if (src == 1) {
					if (c.readsNormals) *c.readsNormals = true;
					return c.Declare(0) + "ScreenSobelNormal(" + c.in[0] + ", " + c.in[1] + ");";
				}
				if (src == 2) return c.Declare(0) + "ScreenSobelColor(" + c.in[0] + ", " + c.in[1] + ");";
				return c.Declare(0) + "ScreenSobelDepth(" + c.in[0] + ", " + c.in[1] + ");";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Kuwahara", "Screen Effects", "4-sector Kuwahara filter that smooths flat regions while keeping sharp edges (painterly look).");
			def.inputs = { uvIn(), In("Radius", PinType::Float, F(3.0f), "Sector radius in pixels (1..6).") };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "ScreenKuwahara(" + c.in[0] + ", " + c.in[1] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Halftone", "Shape", "Manga screentone dot pattern (0 on ink dots, 1 on paper). Feed Luminance into Value.");
			def.domains = kDomainMaterial | kDomainMesh | kDomainScreen;
			PinDef uvPin = Auto("UV", PinType::Float2, "uv", "UV");
			uvPin.meshExpr = "screenUV";
			uvPin.meshLabel = "Screen UV";
			def.inputs = { uvPin, In("Cell Size", PinType::Float, F(8.0f), "Dot spacing in pixels on Screen, or cells across UV on Material/Mesh."),
				In("Angle", PinType::Float, F(0.785398f), "Grid rotation in radians."), In("Value", PinType::Float, F(0.5f), "Brightness 0..1 (darker = bigger dots).") };
			def.outputs = { Out("Mask", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.domain == kDomainScreen) {
					return c.Declare(0) + std::format("GraphHalftone({} / max(gTexelSize * max({}, 1.0), 1e-5), {}, {});", c.in[0], c.in[1], c.in[2], c.in[3]);
				}
				return c.Declare(0) + std::format("GraphHalftone({} * max({}, 1.0), {}, {});", c.in[0], c.in[1], c.in[2], c.in[3]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Hatching", "Shape", "Sketch cross-hatching strokes (0 on ink, 1 on paper): adds rotated line layers as Value gets darker.");
			def.domains = kDomainMaterial | kDomainMesh | kDomainScreen;
			PinDef uvPin = Auto("UV", PinType::Float2, "uv", "UV");
			uvPin.meshExpr = "screenUV";
			uvPin.meshLabel = "Screen UV";
			def.inputs = { uvPin, In("Value", PinType::Float, F(0.5f), "Brightness 0..1 (darker = more stroke layers)."),
				In("Density", PinType::Float, F(60.0f), "Stroke frequency across UV."),
				In("Angle", PinType::Float, F(0.785398f), "Base stroke angle in radians."),
				In("Layers", PinType::Float, F(3.0f), "Number of cross-hatch layers (1..4).") };
			def.outputs = { Out("Mask", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + std::format("GraphHatching({}, {}, {}, {}, {});", c.in[0], c.in[1], c.in[2], c.in[3], c.in[4]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("LUT Sample", "Screen Effects", "Remaps Color through a 2D strip of a 3D colour lookup table (size 16, 32, or 64) for colour grading.");
			def.inputs = { Auto("Color", PinType::Float3, "sceneColor.rgb", "Scene Color") };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.params = { { "LUT Texture", ParamKind::Texture, {}, 0.0f, 0.0f, {}, "2D horizontal strip of a 3D LUT (width = Size*Size, height = Size; loaded linear without mipmaps)." },
				{ "Size", ParamKind::Choice, { 1.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "16", "32", "64" }, "Cube dimension of the LUT strip." } };
			def.emit = [](const NodeEmitContext& c) {
				const std::string path = c.Text("LUT Texture");
				if (path.empty()) return c.Declare(0) + c.in[0] + ";";
				const int slot = (std::min)(c.AddTexture(std::string(kDataTexturePrefix) + path), 3);
				const int choice = std::clamp(static_cast<int>(c.Value("Size").x + 0.5f), 0, 2);
				const char* sizes[3] = { "16.0", "32.0", "64.0" };
				return c.Declare(0) + std::format("ScreenLutSample(gTexture{}, {}, {});", slot, c.in[0], sizes[choice]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Hash / Dither", "Math", "Screen-space 0..1 pattern using ordered Bayer 4x4 dithering or blue-noise-like Interleaved Gradient Noise.");
			def.domains = kDomainMaterial | kDomainMesh | kDomainScreen;
			PinDef posPin = Auto("Position", PinType::Float2, "uv * 256.0", "UV", "Pixel or grid position.");
			posPin.meshExpr = "screenPosition";
			posPin.meshLabel = "Screen Position";
			def.inputs = { posPin };
			def.outputs = { Out("Value", PinType::Float) };
			def.params = { { "Mode", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Bayer 4x4", "Hash" }, "Bayer 4x4 = ordered print/retro dither; Hash = high-frequency blue-noise-like dither." } };
			def.emit = [](const NodeEmitContext& c) {
				const int mode = static_cast<int>(c.Value("Mode").x + 0.5f);
				return c.Declare(0) + (mode == 1 ? "GraphInterleavedGradientNoise(" : "GraphDither4(") + c.in[0] + ");";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Luminance", "Color", "Perceptual brightness (Rec.709) of an RGB colour.");
			def.domains = kDomainAll;
			def.inputs = { In("Color", PinType::Float3, F(1.0f)) };
			def.outputs = { Out("Luma", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "dot(" + c.in[0] + ", float3(0.2126, 0.7152, 0.0722));"; };
			lib.Register(def);
		}
		{
			NodeDef def = node("Saturation", "Color", "Adjusts colourfulness: 0 = greyscale, 1 = unchanged, above 1 = vivid.");
			def.domains = kDomainAll;
			def.inputs = { In("Color", PinType::Float3, F(1.0f)), In("Amount", PinType::Float, F(1.0f)) };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "lerp(dot(" + c.in[0] + ", float3(0.2126, 0.7152, 0.0722)).xxx, " + c.in[0] + ", " + c.in[1] + ");";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Posterize", "Color", "Quantizes each colour channel into discrete Steps for a cel / retro look.");
			def.domains = kDomainAll;
			def.inputs = { In("Color", PinType::Float3, F(1.0f)), In("Steps", PinType::Float, F(4.0f), "Number of colour levels per channel.") };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "floor(" + c.in[0] + " * max(" + c.in[1] + ", 1.0) + 0.5) / max(" + c.in[1] + ", 1.0);";
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Scanlines", "Screen Effects", "Dark lines across the screen that roll slowly: old TVs and CRT monitors. Multiply the colour by it.");
			def.inputs = { uvIn(), In("Lines", PinType::Float, F(240.0f), "Lines from top to bottom."), In("Strength", PinType::Float, F(0.3f), "How dark the lines are (0..1)."),
				Auto("Time", PinType::Float, "gTime", "Game Time") };
			def.outputs = { Out("Mask", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + std::format("ScreenScanlines({}, {}, {}, {});", c.in[0], c.in[1], c.in[2], c.in[3]); };
			lib.Register(def);
		}
		{
			NodeDef def = node("Color Adjust", "Screen Effects", "Brightness, contrast, saturation (0 = grey), hue shift (turns) and posterize (steps, 0 = off).");
			def.inputs = { Auto("Color", PinType::Float3, "sceneColor.rgb", "Scene Color"), In("Brightness", PinType::Float, F(0.0f)), In("Contrast", PinType::Float, F(1.0f)),
				In("Saturation", PinType::Float, F(1.0f)), In("Hue Shift", PinType::Float, F(0.0f), "0.5 = the opposite colours."), In("Posterize", PinType::Float, F(0.0f), "Colour steps per channel; 0 = off.") };
			def.outputs = { Out("RGB", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + std::format("ScreenColorAdjust({}, {}, {}, {}, {}, {});", c.in[0], c.in[1], c.in[2], c.in[3], c.in[4], c.in[5]);
			};
			lib.Register(def);
		}
		{
			NodeDef def = node("Pass Index", "Screen", "Which pass runs now (0, 1, ...) and how many the Screen Output runs: blur across in even passes and down in odd ones, or grow an effect step by step.");
			def.outputs = { Out("Index", PinType::Float), Out("Count", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "(float)gEffectPass;\n" + c.Declare(1) + "(float)gEffectPassCount;"; };
			lib.Register(def);
		}
		// ---- Output ----
		NodeDef def = node("Screen Output", "Output", "What the screen shows: Color mixed over the scene by Intensity (0 = the scene unchanged, 1 = only Color).");
		def.isOutput = true;
		def.inputs = { Auto("Color", PinType::Float3, "sceneColor.rgb", "Scene Color", "The new picture. Values above 1 glow through the bloom."),
			In("Intensity", PinType::Float, F(1.0f), "How much of Color replaces the scene (fade an effect in and out with it).") };
		def.params = { { "Stage", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Before Tone Mapping", "After Tone Mapping" },
				"Before: on the bright HDR scene (values above 1 glow through the bloom). After: on the finished picture, for colour grading, pixel art and scanlines." },
			{ "Passes", ParamKind::Float, { 1.0f, 0.0f, 0.0f, 0.0f }, 1.0f, 8.0f, {}, "How often the graph runs (1..8). Each pass reads the last one's picture through Scene Color; Intensity mixes only the last one." } };
		def.emit = [](const NodeEmitContext& c) { return "screenColor = " + c.in[0] + ";\nscreenIntensity = " + c.in[1] + ";"; };
		lib.Register(def);
	}

	void RegisterMaterialOutput(NodeLibrary& lib)
	{
		NodeDef def;
		def.type = "Material Output";
		def.category = "Output";
		def.tooltip = "What every pixel finally shows: its colour (above 1 glows through the bloom) and opacity.";
		def.domains = kDomainMaterial;
		def.isOutput = true;
		// Left unconnected they keep what the emitter shows without a material (its texture x its colour),
		// so a new material looks the same and only the parts that are connected change
		def.inputs = { Auto("Emissive Color", PinType::Float3, "baseColor.rgb", "Emitter Look", "The colour of the pixel. Values above 1 glow."),
			Auto("Opacity", PinType::Float, "baseColor.a", "Emitter Look", "0 = invisible, 1 = solid. Additive materials use it as brightness.") };
		def.emit = [](const NodeEmitContext& c) { return "emissive = " + c.in[0] + ";\nopacity = " + c.in[1] + ";"; };
		lib.Register(def);
	}

	void RegisterMeshNodes(NodeLibrary& lib)
	{
		const auto input = [&lib](const char* type, const char* tooltip, PinType type2, const char* expr) {
			NodeDef def;
			def.type = type;
			def.category = "Mesh";
			def.tooltip = tooltip;
			def.domains = kDomainMesh | kDomainMeshVertex;
			def.outputs = { Out(type, type2) };
			const std::string e = expr;
			def.emit = [e](const NodeEmitContext& c) { return c.Declare(0) + e + ";"; };
			lib.Register(def);
		};
		input("Mesh UV", "Where the pixel is on the model's texture: its first UV set.", PinType::Float2, "uv");
		{
			NodeDef def;
			def.type = "World Position";
			def.category = "Mesh";
			def.tooltip = "Where the pixel is in the world (reconstructed from depth in Screen graphs). Use it for world-aligned effects and height fog.";
			def.domains = kDomainMesh | kDomainMeshVertex | kDomainScreen;
			def.outputs = { Out("World Position", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				if (c.domain == kDomainScreen) return c.Declare(0) + "ScreenWorldPosition(screenUV, gDepth.SampleLevel(gPointSampler, screenUV, 0.0));";
				return c.Declare(0) + "worldPosition;";
			};
			lib.Register(def);
		}
		input("World Normal", "Which way the surface faces, in the world (length 1).", PinType::Float3, "worldNormal");
		input("Tangent", "World-space unit tangent (+U) from the mesh's vertex tangents, falling back to screen-space derivatives when zero.", PinType::Float3, "worldTangent");
		input("Bitangent", "World-space unit bitangent (+V) orthogonal to the normal and tangent, falling back to screen-space derivatives when zero.", PinType::Float3, "worldBitangent");
		input("View Direction", "From the surface towards the camera (length 1).", PinType::Float3, "viewDirection");
		input("Object Position", "Where the object itself is in the world (its pivot).", PinType::Float3, "objectPosition");
		input("Shell Layer", "Normalized height of the current shell layer (0 = base surface, 1 = outermost tip). Always 0 when Shells is 0.", PinType::Float, "shellLayer");
		input("Shell Index", "Zero-based index of the current shell layer (0 = base, up to Shells - 1).", PinType::Float, "shellIndex");
		{
			NodeDef def;
			def.type = "Vertex Color";
			def.category = "Mesh";
			def.tooltip = "Per-vertex colour. Meshes currently carry no vertex colour channel, so this returns white (1, 1, 1, 1); use Object Height or UV Y for foliage wind masks.";
			def.domains = kDomainMesh | kDomainMeshVertex;
			def.outputs = { Out("RGB", PinType::Float3), Out("A", PinType::Float), Out("RGBA", PinType::Float4) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(2) + "vertexColor;\n" + c.Declare(0) + c.Out(2) + ".rgb;\n" + c.Declare(1) + c.Out(2) + ".a;";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Camera Distance";
			def.category = "Mesh";
			def.tooltip = "Distance in world units from the active camera to this point on the mesh.";
			def.domains = kDomainMesh | kDomainMeshVertex;
			def.outputs = { Out("Distance", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				const char* cam = c.domain == kDomainMeshVertex ? "gMeshCamera.worldPosition" : "gCamera.worldPosition";
				return c.Declare(0) + std::format("length({} - worldPosition);", cam);
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Object Random";
			def.category = "Mesh";
			def.tooltip = "A fixed number from 0 to 1 unique to each object ID, so copies of the same material can vary without moving.";
			def.domains = kDomainMesh | kDomainMeshVertex;
			def.usesObjectRandom = true;
			def.outputs = { Out("Random", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "objectRandom;"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Camera Occlusion Fade";
			def.category = "Mesh";
			def.tooltip = "Outputs 1 while this point sits between the camera and Target within Radius (world units), and 0 outside. Connect Visibility to Dither Fade for top-down wall fade.";
			def.domains = kDomainMesh | kDomainMeshVertex;
			def.inputs = {
				In("Target", PinType::Float3, { 0.0f, 0.0f, 0.0f, 0.0f }, "World position to keep visible (e.g. a Float3 Parameter updated by script via SetEffectParameter)."),
				In("Radius", PinType::Float, F(1.5f), "Radius around the camera-to-target ray that fades out (world units)."),
				In("Softness", PinType::Float, F(0.5f), "Width of the smooth transition band outside Radius (world units).")
			};
			def.outputs = { Out("Occlusion", PinType::Float), Out("Visibility", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				const char* cam = c.domain == kDomainMeshVertex ? "gMeshCamera.worldPosition" : "gCamera.worldPosition";
				return c.Declare(0) + std::format("GraphCameraOcclusion({}, {}, worldPosition, {}, {});\n", cam, c.in[0], c.in[1], c.in[2]) +
					c.Declare(1) + "1.0 - " + c.Out(0) + ";";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Triplanar Sample";
			def.category = "Texture";
			def.tooltip = "Projects a texture from X, Y and Z in world space and blends by the surface normal: avoids UV stretching on cliffs, rocks and terrain.";
			def.domains = kDomainMesh;
			def.params = {
				{ "Texture", ParamKind::Texture, {}, 0.0f, 0.0f, {}, "The texture to project. Empty = the object's own texture." },
				{ "Wrap", ParamKind::Choice, { 1.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Clamp", "Repeat" }, "Repeat tiles the projection cleanly across world space." }
			};
			def.inputs = {
				In("Scale", PinType::Float, F(1.0f), "Texture repeats per world unit."),
				In("Sharpness", PinType::Float, F(4.0f), "Higher = tighter blend between the X, Y and Z projections."),
				Auto("Position", PinType::Float3, "worldPosition", "World Position"),
				Auto("Normal", PinType::Float3, "worldNormal", "World Normal")
			};
			def.outputs = { Out("RGB", PinType::Float3), Out("A", PinType::Float), Out("RGBA", PinType::Float4) };
			def.emit = [](const NodeEmitContext& c) {
				const int slot = (std::min)(c.AddTexture(c.Text("Texture")), 3);
				const bool wrap = c.Value("Wrap").x >= 0.5f;
				const char* sampler = wrap ? "gSampler" : "gMeshClampSampler";
				const std::string p = c.Out(2) + "_";
				return std::format(
					"float3 {0}w = pow(abs(GraphSafeNormalize({1}, float3(0, 1, 0))), max({2}, 0.01));\n"
					"{0}w /= max({0}w.x + {0}w.y + {0}w.z, 1e-5);\n"
					"const float3 {0}p = ({3}) * ({4});\n",
					p, c.in[3], c.in[1], c.in[2], c.in[0]) +
					c.Declare(2) + std::format("gTexture{0}.Sample({1}, {2}p.zy) * {2}w.x + gTexture{0}.Sample({1}, {2}p.xz) * {2}w.y + gTexture{0}.Sample({1}, {2}p.xy) * {2}w.z;\n", slot, sampler, p) +
					c.Declare(0) + c.Out(2) + ".rgb;\n" + c.Declare(1) + c.Out(2) + ".a;";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Foliage Wind";
			def.category = "Mesh";
			def.tooltip = "Procedural 3-layer wind sway (trunk, branch, leaf) for plants and grass. Connect Vertex Offset to Mesh Output; shadows and outlines sway together.";
			def.domains = kDomainMeshVertex;
			def.params = {
				{ "Height Source", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Object Height", "1 - UV Y", "UV Y", "Vertex Color R" },
					"Masks how strongly each vertex sways (0 at the root, rising toward the tip)." }
			};
			def.inputs = {
				In("Strength", PinType::Float, F(0.3f), "Overall sway distance."),
				In("Speed", PinType::Float, F(1.5f), "Wind speed multiplier."),
				In("Direction", PinType::Float3, { 1.0f, 0.0f, 0.3f, 0.0f }, "Wind direction vector."),
				In("Trunk Weight", PinType::Float, F(1.0f), "Slow whole-plant bend weight."),
				In("Branch Weight", PinType::Float, F(0.35f), "Medium secondary sway weight."),
				In("Leaf Weight", PinType::Float, F(0.15f), "High-frequency tip flutter weight.")
			};
			def.outputs = { Out("Vertex Offset", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const int mode = std::clamp(static_cast<int>(std::round(c.Value("Height Source").x)), 0, 3);
				const char* hExpr = mode == 0 ? "max(v.position.y, 0.0)"
					: mode == 1 ? "saturate(1.0 - uv.y)"
					: mode == 2 ? "saturate(uv.y)"
					: "vertexColor.r";
				return c.Declare(0) + std::format("GraphFoliageWind(worldPosition, objectPosition, {}, {}, {}, {}, {}, {}, {}, gTime);",
					c.in[2], c.in[0], c.in[1], c.in[3], c.in[4], c.in[5], hExpr);
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Gerstner Waves";
			def.category = "Mesh";
			def.tooltip = "Sums up to 4 directional Gerstner water waves with matching analytic normals. Connect Vertex Offset and Vertex Normal to Mesh Output.";
			def.domains = kDomainMeshVertex;
			def.params = {
				{ "Wave Count", ParamKind::Choice, { 2.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "1", "2", "3", "4" }, "Number of waves summed together (1 to 4)." },
				{ "Wave 1 Angle", ParamKind::Float, F(0.0f), -360.0f, 360.0f, {}, "Travel direction of wave 1 in degrees on the XZ plane." },
				{ "Wave 1 Wavelength", ParamKind::Float, F(6.0f), 0.1f, 200.0f, {}, "Crest-to-crest wavelength of wave 1 (world units)." },
				{ "Wave 1 Steepness", ParamKind::Float, F(0.25f), 0.0f, 1.0f, {}, "Steepness of wave 1 (0 = flat)." },
				{ "Wave 1 Speed", ParamKind::Float, F(1.0f), 0.0f, 10.0f, {}, "Phase speed multiplier of wave 1." },
				{ "Wave 2 Angle", ParamKind::Float, F(35.0f), -360.0f, 360.0f, {}, "Travel direction of wave 2 in degrees on the XZ plane." },
				{ "Wave 2 Wavelength", ParamKind::Float, F(3.7f), 0.1f, 200.0f, {}, "Crest-to-crest wavelength of wave 2 (world units)." },
				{ "Wave 2 Steepness", ParamKind::Float, F(0.20f), 0.0f, 1.0f, {}, "Steepness of wave 2 (0 = flat)." },
				{ "Wave 2 Speed", ParamKind::Float, F(1.15f), 0.0f, 10.0f, {}, "Phase speed multiplier of wave 2." },
				{ "Wave 3 Angle", ParamKind::Float, F(-40.0f), -360.0f, 360.0f, {}, "Travel direction of wave 3 in degrees on the XZ plane." },
				{ "Wave 3 Wavelength", ParamKind::Float, F(2.1f), 0.1f, 200.0f, {}, "Crest-to-crest wavelength of wave 3 (world units)." },
				{ "Wave 3 Steepness", ParamKind::Float, F(0.15f), 0.0f, 1.0f, {}, "Steepness of wave 3 (0 = flat)." },
				{ "Wave 3 Speed", ParamKind::Float, F(1.3f), 0.0f, 10.0f, {}, "Phase speed multiplier of wave 3." },
				{ "Wave 4 Angle", ParamKind::Float, F(110.0f), -360.0f, 360.0f, {}, "Travel direction of wave 4 in degrees on the XZ plane." },
				{ "Wave 4 Wavelength", ParamKind::Float, F(1.3f), 0.1f, 200.0f, {}, "Crest-to-crest wavelength of wave 4 (world units)." },
				{ "Wave 4 Steepness", ParamKind::Float, F(0.10f), 0.0f, 1.0f, {}, "Steepness of wave 4 (0 = flat)." },
				{ "Wave 4 Speed", ParamKind::Float, F(1.5f), 0.0f, 10.0f, {}, "Phase speed multiplier of wave 4." }
			};
			def.inputs = {
				Auto("Position", PinType::Float3, "worldPosition", "World Position"),
				In("Steepness", PinType::Float, F(1.0f), "Overall wave steepness multiplier (0 = flat surface)."),
				In("Speed", PinType::Float, F(1.0f), "Overall wave speed multiplier."),
				Auto("Time", PinType::Float, "gTime", "Game Time")
			};
			def.outputs = { Out("Vertex Offset", PinType::Float3), Out("Vertex Normal", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				const int count = std::clamp(static_cast<int>(std::round(c.Value("Wave Count").x)) + 1, 1, 4);
				const std::string p = c.Out(0) + "_";
				std::string code = std::format(
					"float3 {0}off = float3(0.0, 0.0, 0.0);\n"
					"float3 {0}tan = float3(1.0, 0.0, 0.0);\n"
					"float3 {0}bit = float3(0.0, 0.0, 1.0);\n"
					"const float {0}sScale = max({1}, 0.0);\n"
					"const float {0}vScale = {2};\n"
					"float {0}sumQ = 0.0;\n",
					p, c.in[1], c.in[2]);
				float dirX[4]{}, dirZ[4]{}, wl[4]{}, steep[4]{}, spd[4]{};
				for (int i = 0; i < count; ++i) {
					const int idx = i + 1;
					const float rad = c.Value(std::format("Wave {} Angle", idx)).x * 0.01745329252f;
					dirX[i] = std::cos(rad);
					dirZ[i] = std::sin(rad);
					wl[i] = (std::max)(c.Value(std::format("Wave {} Wavelength", idx)).x, 0.01f);
					steep[i] = std::clamp(c.Value(std::format("Wave {} Steepness", idx)).x, 0.0f, 1.0f);
					spd[i] = c.Value(std::format("Wave {} Speed", idx)).x;
					code += std::format("const float {0}q{1} = clamp({2} * {0}sScale, 0.0, 1.0);\n{0}sumQ += {0}q{1};\n",
						p, i, HlslLiteral(F(steep[i]), PinType::Float));
				}
				code += std::format("const float {0}normQ = {0}sumQ > 0.95 ? (0.95 / {0}sumQ) : 1.0;\n", p);
				for (int i = 0; i < count; ++i) {
					code += std::format("GraphGerstnerWave({0}, {1}, {2}, {3}, {4}q{5} * {4}normQ, {6} * {4}vScale, {4}off, {4}tan, {4}bit);\n",
						c.in[0], c.in[3],
						HlslLiteral({ dirX[i], dirZ[i], 0.0f, 0.0f }, PinType::Float2),
						HlslLiteral(F(wl[i]), PinType::Float),
						p, i,
						HlslLiteral(F(spd[i]), PinType::Float));
				}
				code += c.Declare(0) + p + "off;\n";
				code += c.Declare(1) + std::format("GraphSafeNormalize(cross({0}bit, {0}tan), float3(0.0, 1.0, 0.0));", p);
				return code;
			};
			lib.Register(def);
		}

		// ---- Stylized shading nodes (Mesh pixel stage, Ticket 10) ----
		{
			NodeDef def;
			def.type = "Key Light";
			def.category = "Stylized";
			def.tooltip = "Direction (toward light), colour and cast shadow factor (1 = lit) of the object's Stylized Material key light or the scene sun.";
			def.domains = kDomainMesh;
			def.outputs = { Out("Direction", PinType::Float3), Out("Color", PinType::Float3), Out("Shadow", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return std::format("float3 {}, {}; float {};\nMeshKeyLight(worldPosition, worldNormal, {}, {}, {});",
					c.Out(0), c.Out(1), c.Out(2), c.Out(0), c.Out(1), c.Out(2));
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Ramp";
			def.category = "Stylized";
			def.tooltip = "Analytic 3-tone anime cel colour ramp from NdotL across Shadow, Mid and Lit colours.";
			def.domains = kDomainMesh;
			def.inputs = {
				In("NdotL", PinType::Float, F(0.5f), "Light dot product (-1..1), e.g. Dot(World Normal, Key Light Direction)."),
				In("Shadow Color", PinType::Float3, { 0.45f, 0.40f, 0.55f, 1.0f }, "Ramp colour on the shadow side."),
				In("Mid Color", PinType::Float3, { 0.85f, 0.82f, 0.86f, 1.0f }, "Ramp colour in the middle cel band."),
				In("Lit Color", PinType::Float3, { 1.0f, 1.0f, 1.0f, 1.0f }, "Ramp colour on the fully lit side."),
				In("Shadow To Mid", PinType::Float, F(0.0f), "NdotL threshold between Shadow Color and Mid Color."),
				In("Mid To Lit", PinType::Float, F(0.45f), "NdotL threshold between Mid Color and Lit Color."),
				In("Softness", PinType::Float, F(0.05f), "Smoothing width across ramp band boundaries.")
			};
			def.outputs = { Out("Color", PinType::Float3) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + std::format("StylizedRamp3Tone({}, {}, {}, {}, {}, {}, {});",
					c.in[0], c.in[1], c.in[2], c.in[3], c.in[4], c.in[5], c.in[6]);
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Face SDF";
			def.category = "Stylized";
			def.tooltip = "Evaluates a painted face shadow SDF value against the per-draw head basis and key light, outputting Lit (0..1) and Mirrored UV.";
			def.domains = kDomainMesh;
			def.params = {
				{ "Bias", ParamKind::Float, F(0.0f), -0.5f, 0.5f, {}, "Shifts the SDF shadow threshold lighter or darker." },
				{ "Softness", ParamKind::Float, F(0.05f), 0.001f, 0.5f, {}, "Edge softness of the face SDF shadow transition." }
			};
			def.inputs = {
				In("SDF", PinType::Float, F(0.5f), "SDF value (0..1) sampled from a Texture Sample."),
				Auto("UV", PinType::Float2, "uv", "Mesh UV")
			};
			def.outputs = { Out("Lit", PinType::Float), Out("Mirrored UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) {
				const std::string p = c.Out(0) + "_";
				const float bias = c.Value("Bias").x;
				const float soft = (std::max)(c.Value("Softness").x, 1e-4f);
				return std::format(
					"float3 {0}kd, {0}kc; float {0}ks;\nMeshKeyLight(worldPosition, worldNormal, {0}kd, {0}kc, {0}ks);\n"
					"float3 {0}hr, {0}hf;\nMeshFaceHeadBasis(gMeshObject.World, {0}hr, {0}hf);\n"
					"bool {0}mir = false; float {0}thr = 0.5;\n"
					"const bool {0}ok = StylizedFaceSdfEvaluate({0}kd, {0}hr, {0}hf, true, {1}, {0}mir, {0}thr);\n",
					p, HlslLiteral(F(bias), PinType::Float)) +
					c.Declare(0) + std::format("{0}ok ? StylizedFaceSdfLit({1}, {0}thr, {2}) : saturate(dot(worldNormal, {0}kd) * 0.5 + 0.5);\n",
						p, c.in[0], HlslLiteral(F(soft), PinType::Float)) +
					c.Declare(1) + std::format("{0}mir ? float2(1.0 - ({1}).x, ({1}).y) : ({1});", p, c.in[1]);
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Kajiya-Kay";
			def.category = "Stylized";
			def.tooltip = "Anime hair angel-ring highlight lobe along the strand direction (Kajiya-Kay).";
			def.domains = kDomainMesh;
			def.inputs = {
				Auto("Tangent", PinType::Float3, "worldTangent", "Tangent"),
				Auto("Normal", PinType::Float3, "worldNormal", "World Normal"),
				In("Shift", PinType::Float, F(0.0f), "Shifts the hair highlight lobe along the normal."),
				In("Exponent", PinType::Float, F(64.0f), "Sharpness of the Kajiya-Kay hair highlight band.")
			};
			def.outputs = { Out("Highlight", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				const std::string p = c.Out(0) + "_";
				return std::format("float3 {0}kd, {0}kc; float {0}ks;\nMeshKeyLight(worldPosition, worldNormal, {0}kd, {0}kc, {0}ks);\n", p) +
					c.Declare(0) + std::format("StylizedKajiyaKayLobe({}, normalize({}), {}kd, viewDirection, {}, {});",
						c.in[0], c.in[1], p, c.in[2], c.in[3]);
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "MatCap UV";
			def.category = "Stylized";
			def.tooltip = "Maps a world-space normal into spherical MatCap texture coordinates in camera view space.";
			def.domains = kDomainMesh;
			def.inputs = { Auto("Normal", PinType::Float3, "worldNormal", "World Normal") };
			def.outputs = { Out("UV", PinType::Float2) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "StylizedMatCapUv(normalize(" + c.in[0] + "), gCamera.view);";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Fresnel";
			def.category = "Mesh";
			def.tooltip = "1 at the edges, where the surface turns away from the camera, 0 where it faces it. Rim light, shields, holograms.";
			def.domains = kDomainMesh | kDomainMeshVertex;
			def.inputs = { In("Power", PinType::Float, F(3.0f), "Higher = a thinner rim."), Auto("Normal", PinType::Float3, "worldNormal", "World Normal") };
			def.outputs = { Out("Rim", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "pow(1.0 - saturate(dot(normalize(" + c.in[1] + "), viewDirection)), max(" + c.in[0] + ", 0.01));";
			};
			lib.Register(def);
		}
	}

	void RegisterMeshOutput(NodeLibrary& lib)
	{
		{
			// Soft-body Vertex Animation Texture: column = the vertex's VAT index (UV2.x), row = frame. The editor fills
			// Vertex Count, Frames, FPS, Bounds Min / Max from the Bounds File before the code is generated.
			NodeDef def;
			def.type = "VAT Sample";
			def.category = "Mesh";
			def.tooltip = "Plays a baked Vertex Animation Texture (cloth, flags, crumbling): connect Offset to Vertex Offset and Normal to Vertex Normal. The mesh needs a second UV set and no bones.";
			def.domains = kDomainMeshVertex;
			def.inputs = { Auto("Time", PinType::Float, "gVat.x", "VAT Playback", "Seconds into the animation. Unconnected = the Mesh Material's playback (speed, loop, scripts, Timeline).") };
			def.outputs = { Out("Offset", PinType::Float3), Out("Normal", PinType::Float3) };
			ParamDef bounds{ "Bounds File", ParamKind::File, {}, 0.0f, 0.0f, {}, "The VAT's bounds file (.json: vertexCount, frames, fps, min, max)." };
			bounds.extension = ".json";
			def.params = { { "Position Texture", ParamKind::Texture, {}, 0.0f, 0.0f, {}, "The VAT position texture (16-bit PNG or RGBA16F DDS)." },
				{ "Normal Texture", ParamKind::Texture, {}, 0.0f, 0.0f, {}, "Optional: the VAT normal texture. Empty = Normal gives (0, 0, 0), the mesh keeps its own." },
				bounds };
			def.emit = [](const NodeEmitContext& c) {
				const std::string position = c.Text("Position Texture");
				if (position.empty()) return c.Declare(0) + "float3(0.0, 0.0, 0.0);\n" + c.Declare(1) + "float3(0.0, 0.0, 0.0);"; // not set up yet
				const int count = static_cast<int>(c.Value("Vertex Count").x);
				const int frames = static_cast<int>(c.Value("Frames").x);
				if (count <= 0 || frames <= 0) {
					if (c.problem) *c.problem = "Choose the VAT's Bounds File (.json).";
					return c.Declare(0) + "float3(0.0, 0.0, 0.0);\n" + c.Declare(1) + "float3(0.0, 0.0, 0.0);";
				}
				const Vector4 lo = c.Value("Bounds Min"), hi = c.Value("Bounds Max");
				const int slot = (std::min)(c.AddTexture(std::string(kDataTexturePrefix) + position), 3);
				const std::string normalPath = c.Text("Normal Texture");
				const int normalSlot = normalPath.empty() ? -1 : (std::min)(c.AddTexture(std::string(kDataTexturePrefix) + normalPath), 3);
				const std::string p = c.Out(0) + "_";
				std::string code = std::format(
					"const float {0}t = max({1}, 0.0) * {2};\n"
					"const float {0}f = gVat.y > 0.5 ? fmod({0}t, {3}.0) : min({0}t, {3}.0 - 1.0);\n"
					"const int {0}f0 = (int)floor({0}f);\n"
					"const int {0}f1 = gVat.y > 0.5 ? ({0}f0 + 1) % {3} : min({0}f0 + 1, {3} - 1);\n"
					"const float {0}w = frac({0}f);\n"
					"const int {0}col = clamp((int)floor(input.texcoord2.x * {4}.0), 0, {4} - 1);\n"
					"const float3 {0}n = lerp(gTexture{5}.Load(int3({0}col, {0}f0, 0)).rgb, gTexture{5}.Load(int3({0}col, {0}f1, 0)).rgb, {0}w);\n",
					p, c.in[0], HlslLiteral({ c.Value("FPS").x, 0.0f, 0.0f, 0.0f }, PinType::Float), frames, count, slot);
				code += c.Declare(0) + std::format("({} + {}n * ({} - {})) * gVat.z;\n", HlslLiteral(lo, PinType::Float3), p, HlslLiteral(hi, PinType::Float3), HlslLiteral(lo, PinType::Float3));
				if (normalSlot < 0) return code + c.Declare(1) + "float3(0.0, 0.0, 0.0);";
				return code + c.Declare(1) + std::format("normalize(lerp(gTexture{0}.Load(int3({1}col, {1}f0, 0)).rgb, gTexture{0}.Load(int3({1}col, {1}f1, 0)).rgb, {1}w) * 2.0 - 1.0) * gVat.z;", normalSlot, p);
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Dither Fade";
			def.category = "Mesh";
			def.tooltip = "Fades an object in or out without blending: a fine pattern of pixels is cut away. Connect it to Opacity and set Blend Mode to Masked.";
			def.domains = kDomainMesh;
			def.inputs = { In("Fade", PinType::Float, F(1.0f), "1 = fully there, 0 = gone.") };
			def.outputs = { Out("Opacity", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "step(GraphDither4(screenPosition), " + c.in[0] + ");"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Linear Scene Depth";
			def.category = "Mesh";
			def.tooltip = "Linear distance from the camera to the opaque scene behind UV, in world units. Only works with Blend = Alpha Blend / Additive.";
			def.domains = kDomainMesh;
			def.readsScene = true;
			def.inputs = { Auto("UV", PinType::Float2, "screenUV", "Screen UV") };
			def.outputs = { Out("Depth", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "MeshLinearizeDepth(gViewOpaqueDepth.SampleLevel(gPointClampSampler, " + c.in[0] + ", 0.0));";
			};
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Pixel Depth";
			def.category = "Mesh";
			def.tooltip = "Linear distance from the camera to this pixel on the mesh, in world units.";
			def.domains = kDomainMesh;
			def.outputs = { Out("Depth", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) { return c.Declare(0) + "MeshLinearizeDepth(input.position.z);"; };
			lib.Register(def);
		}
		{
			NodeDef def;
			def.type = "Depth Fade";
			def.category = "Mesh";
			def.tooltip = "0 where the surface touches opaque geometry, rising smoothly to 1 at Distance world units behind it: shore foam, soft shields, holograms. Only works with Blend = Alpha Blend / Additive.";
			def.domains = kDomainMesh;
			def.readsScene = true;
			def.inputs = { In("Distance", PinType::Float, F(1.0f), "World units over which the fade reaches 1.") };
			def.outputs = { Out("Fade", PinType::Float) };
			def.emit = [](const NodeEmitContext& c) {
				return c.Declare(0) + "saturate((MeshLinearizeDepth(gViewOpaqueDepth.SampleLevel(gPointClampSampler, screenUV, 0.0)) - MeshLinearizeDepth(input.position.z)) / max(" + c.in[0] + ", 1e-4));";
			};
			lib.Register(def);
		}
		NodeDef def;
		def.type = "Mesh Output";
		def.category = "Output";
		def.tooltip = "The surface of the 3D object. The scene's lights, shadows and fog still light it.";
		def.domains = kDomainMesh | kDomainMeshVertex;
		def.isOutput = true;
		def.inputs = { In("Base Color", PinType::Float3, F(1.0f), "The colour of the surface that the lights shine on."),
			In("Normal", PinType::Float3, { 0.0f, 0.0f, 1.0f, 0.0f }, "A normal map's value in tangent space: (0, 0, 1) keeps the model's own normal. Decode a texture with x 2 - 1 first."),
			In("Roughness", PinType::Float, F(0.5f), "0 = a mirror-sharp highlight, 1 = matte. Used by PBR lighting (PBR Material)."),
			In("Metallic", PinType::Float, F(0.0f), "1 = metal: the base colour tints the reflections. Used by PBR lighting (PBR Material)."),
			In("Ambient Occlusion", PinType::Float, F(1.0f), "Darkens ambient and sky light in creases: 1 = none."),
			In("Emissive", PinType::Float3, F(0.0f), "Light the surface gives off itself, also in the dark. Values above 1 glow."),
			In("Opacity", PinType::Float, F(1.0f), "How solid the surface is. Masked cuts away pixels below Alpha Clip; Opaque ignores it."),
			In("Alpha Clip", PinType::Float, F(0.5f), "Masked: pixels whose Opacity is below this are cut away (the shadow and the outline too)."),
			In("Vertex Offset", PinType::Float3, F(0.0f), "Moves every vertex by this much (object space, after skinning): waving flags, swaying grass, wobbling shapes. The shadow and the outline move too."),
			In("Vertex Normal", PinType::Float3, F(0.0f), "Replaces the vertex normal (object space), e.g. a VAT's baked normal. (0, 0, 0) keeps the mesh's own.") };
		for (PinDef& pin : def.inputs) pin.stages = kDomainMesh;
		def.inputs[8].stages = kDomainMeshVertex;
		def.inputs[9].stages = kDomainMeshVertex;
		def.params = { { "Lighting", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Lit", "Unlit" },
			"Unlit: Base Color + Emissive is the final colour; lights, shadows and the toon look are ignored (holograms, signs)." },
			{ "Blend Mode", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Opaque", "Masked", "Alpha Blend", "Additive" },
			"Masked: Opacity below Alpha Clip cuts holes (dissolve, leaves, fences). Alpha Blend: see-through by Opacity (glass, water, ghosts). Additive: adds light (glows, energy). Opaque: always solid." },
			{ "Shadow", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Full", "None" },
			"Alpha Blend and Additive only: Full casts a solid shadow (with Alpha Clip holes), None casts nothing (a window, a glow)." },
			{ "Offset Bounds", ParamKind::Float, F(1.0f), 0.0f, 1000.0f, {},
			"How far Vertex Offset may move the mesh (in the mesh's own units, like the offset): the object stays drawn when moved out of its own bounds." },
			{ "Screen Reflections", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Off", "On" },
			"On: marks this surface to receive Screen-Space Reflections when SSR is enabled in Environment." },
			{ "Subsurface", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Off", "On" },
			"On: marks this surface for Screen-Space Subsurface Scattering (skin, wax, leaves, jelly)." },
			{ "Subsurface Color", ParamKind::Color, { 1.0f, 0.35f, 0.2f, 1.0f }, 0.0f, 0.0f, {},
			"Scatter colour controlling per-channel subsurface bleed when Subsurface is On." },
			{ "Shells", ParamKind::Float, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 16.0f, {},
			"Number of extruded shell layers (0 = off, 1..16) drawn via instancing for fur, moss, grass carpets and painterly shells." },
			{ "Shell Length", ParamKind::Float, { 0.08f, 0.0f, 0.0f, 0.0f }, 0.0f, 2.0f, {},
			"Total world-space extrusion distance of the outermost shell along the skinned normal." },
			{ "Shell Shadows", ParamKind::Choice, { 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, { "Off", "On" },
			"Off: only the base mesh casts shadows (fast). On: every shell layer casts shadows." } };
		def.emit = [](const NodeEmitContext& c) {
			if (c.domain == kDomainMeshVertex) return "vertexOffset = " + c.in[8] + ";\nvertexNormal = " + c.in[9] + ";";
			std::string code = std::format("baseColor = {};\nnormal = {};\nroughness = {};\nmetallic = {};\nocclusion = {};\nemissive = {};\nalpha = {};\nunlit = {};\nreceivesSsr = {};\nsubsurface = {};",
				c.in[0], c.in[1], c.in[2], c.in[3], c.in[4], c.in[5], c.in[6], c.Value("Lighting").x >= 0.5f ? 1 : 0, c.Value("Screen Reflections").x >= 0.5f ? 1 : 0, c.Value("Subsurface").x >= 0.5f ? 1 : 0);
			const MeshBlend blend = MeshOutputBlend(*c.node);
			if (blend == MeshBlend::Masked) code += std::format("\nclip(alpha - ({}));", c.in[7]);
			// See-through surfaces blend instead; a Full shadow still gets the Alpha Clip holes
			else if (IsTranslucent(blend)) code += std::format("\n#ifdef RIZE_MESH_GRAPH_SHADOW\nclip(alpha - ({}));\n#endif", c.in[7]);
			return code;
		};
		lib.Register(def);
	}
}

const NodeLibrary& NodeLibrary::Effects()
{
	static const NodeLibrary library = [] {
		NodeLibrary lib;
		RegisterCommonNodes(lib);
		RegisterMaterialNodes(lib);
		RegisterMaterialOutput(lib);
		RegisterMeshNodes(lib);
		RegisterScreenNodes(lib);
		RegisterMeshOutput(lib);
		RegisterParticleNodes(lib);
		RegisterParticleOutputs(lib);
		return lib;
	}();
	return library;
}
