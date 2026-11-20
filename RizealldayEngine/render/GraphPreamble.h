#pragma once
#include <string>
#include <utility>

/// Generated graph code may start with top-level HLSL (the functions of shader files a Shader Function node calls),
/// then this line, then the statements. The shader templates put the top-level part before their own main.
inline constexpr const char* kGraphPreambleEnd = "//#rize-graph-preamble-end\n";

/// { top-level part, statements } of generated graph code; without the marker the top-level part is empty
inline std::pair<std::string, std::string> SplitGraphPreamble(const std::string& code)
{
	const size_t at = code.find(kGraphPreambleEnd);
	if (at == std::string::npos) return { std::string(), code };
	return { code.substr(0, at), code.substr(at + std::char_traits<char>::length(kGraphPreambleEnd)) };
}
