#include "base/DXCManager.h"
#include "base/Log.h"
#include "base/ConvertString.h"
#include <filesystem>
#include <fstream>
#include <vector>
namespace {
	uint64_t Fnv(const void* data, size_t size, uint64_t hash)
	{
		const auto* bytes = static_cast<const uint8_t*>(data);
		for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
		return hash;
	}

#ifdef USE_IMGUI
	// Editor builds: debuggable shaders (PIX shows the source) and fast compiles while editing graphs
	constexpr LPCWSTR kShaderBuildFlags[] = { L"-Zi", L"-Qembed_debug", L"-Od" };
#else
	// The game: optimized
	constexpr LPCWSTR kShaderBuildFlags[] = { L"-O3" };
#endif
}

void DXCManager::Initialize()
{
	HRESULT hr;
	hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&dxcUtils));
	assert(SUCCEEDED(hr));

	hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&dxcCompiler));
	assert(SUCCEEDED(hr));

	hr = dxcUtils->CreateDefaultIncludeHandler(&includeHandler);
	assert(SUCCEEDED(hr));
#ifndef USE_IMGUI
	// shortcut: a game installed in a read-only folder cannot write it and compiles every start; move it to LOCALAPPDATA if games ship that way
	SetCacheDirectory("shaders/cache");
#endif
}

uint64_t DXCManager::CacheKey(const void* source, size_t size, const std::wstring& profile, const std::vector<std::wstring>& includeDirs) const
{
	uint64_t key = Fnv(source, size, 1469598103934665603ull);
	key = Fnv(profile.data(), profile.size() * sizeof(wchar_t), key);
	for (LPCWSTR flag : kShaderBuildFlags) key = Fnv(flag, wcslen(flag) * sizeof(wchar_t), key);
	// Any file an #include may reach: its name, size and write time
	std::error_code ec;
	for (const std::wstring& dir : includeDirs) {
		for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
			if (!entry.is_regular_file(ec)) continue;
			const std::wstring name = entry.path().filename().wstring();
			const uint64_t stamp[2] = { static_cast<uint64_t>(entry.file_size(ec)), static_cast<uint64_t>(entry.last_write_time(ec).time_since_epoch().count()) };
			key = Fnv(name.data(), name.size() * sizeof(wchar_t), key);
			key = Fnv(stamp, sizeof(stamp), key);
		}
	}
	return key;
}

Microsoft::WRL::ComPtr<IDxcBlob> DXCManager::LoadCached(uint64_t key)
{
	if (cacheDir_.empty() || !dxcUtils) return nullptr;
	std::ifstream file(cacheDir_ / std::format("{:016x}.dxil", key), std::ios::binary);
	if (!file) return nullptr;
	const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	Microsoft::WRL::ComPtr<IDxcBlobEncoding> blob;
	if (bytes.empty() || FAILED(dxcUtils->CreateBlob(bytes.data(), static_cast<UINT32>(bytes.size()), DXC_CP_ACP, &blob))) return nullptr;
	++cacheHits_;
	return blob;
}

void DXCManager::SaveCached(uint64_t key, IDxcBlob* blob) const
{
	if (cacheDir_.empty() || !blob) return;
	std::error_code ec;
	std::filesystem::create_directories(cacheDir_, ec);
	// Written beside and renamed, so a crash never leaves half a shader that a later start would load
	const std::filesystem::path target = cacheDir_ / std::format("{:016x}.dxil", key);
	const std::filesystem::path temp = target.string() + ".tmp";
	{
		std::ofstream file(temp, std::ios::binary | std::ios::trunc);
		if (!file) return;
		file.write(static_cast<const char*>(blob->GetBufferPointer()), static_cast<std::streamsize>(blob->GetBufferSize()));
		if (!file) return;
	}
	std::filesystem::rename(temp, target, ec);
	if (ec) std::filesystem::remove(temp, ec);
}

Microsoft::WRL::ComPtr<IDxcBlob> DXCManager::CompileShader(const std::wstring& filePath, const wchar_t* profile, IDxcUtils* dxcUtils, IDxcCompiler3* dxcCompiler, IDxcIncludeHandler* includeHandler)
{
	ConvertStrings converter;
	Log* logger = Log::GetInstance();

	logger->logOutput(std::format("Begin Compiling Shader, path:{}, profile:{}\n", converter.ConvertString(filePath), converter.ConvertString(profile)));

	// Resolve path: try several locations
	std::wstring resolvedPath = filePath;
	Microsoft::WRL::ComPtr<IDxcBlobEncoding> shaderSource = nullptr;
	HRESULT hr = dxcUtils->LoadFile(resolvedPath.c_str(), nullptr, &shaderSource);

	if (FAILED(hr))
	{
		// Try next to executable
		wchar_t exePath[MAX_PATH];
		GetModuleFileNameW(nullptr, exePath, MAX_PATH);
		std::filesystem::path pExe(exePath);
		std::filesystem::path candidate = pExe.parent_path() / filePath;
		if (std::filesystem::exists(candidate))
		{
			resolvedPath = candidate.wstring();
			hr = dxcUtils->LoadFile(resolvedPath.c_str(), nullptr, &shaderSource);
		}
	}

	if (FAILED(hr))
	{
		// Try parent directory of executable (e.g. from x64/Debug/ up to project)
		wchar_t exePath[MAX_PATH];
		GetModuleFileNameW(nullptr, exePath, MAX_PATH);
		std::filesystem::path pExe(exePath);
		std::filesystem::path candidate = pExe.parent_path().parent_path() / L"RizealldaySandbox" / filePath;
		if (std::filesystem::exists(candidate))
		{
			resolvedPath = candidate.wstring();
			hr = dxcUtils->LoadFile(resolvedPath.c_str(), nullptr, &shaderSource);
		}
	}

	if (FAILED(hr))
	{
		// Try engine shader directory
		wchar_t exePath[MAX_PATH];
		GetModuleFileNameW(nullptr, exePath, MAX_PATH);
		std::filesystem::path pExe(exePath);
		std::filesystem::path candidate = pExe.parent_path().parent_path() / L"RizealldayEngine" / filePath;
		if (std::filesystem::exists(candidate))
		{
			resolvedPath = candidate.wstring();
			hr = dxcUtils->LoadFile(resolvedPath.c_str(), nullptr, &shaderSource);
		}
	}

	if (FAILED(hr))
	{
		std::string errMsg = std::format("Failed to load shader file: {}\nCould not locate file in working directory, executable directory, or engine directory.\n", converter.ConvertString(filePath));
		logger->logOutput(errMsg);
		OutputDebugStringA(errMsg.c_str());
		MessageBoxA(nullptr, errMsg.c_str(), "Shader Load Error", MB_OK | MB_ICONERROR);
		assert(SUCCEEDED(hr));
		return nullptr;
	}

	DxcBuffer shaderSourceBuffer;
	shaderSourceBuffer.Ptr = shaderSource->GetBufferPointer();
	shaderSourceBuffer.Size = shaderSource->GetBufferSize();
	shaderSourceBuffer.Encoding = DXC_CP_UTF8;

	// Extract directory for include resolving
	std::filesystem::path shaderPath(resolvedPath);
	std::wstring includeDir = shaderPath.parent_path().wstring();
	const uint64_t cacheKey = cacheDir_.empty() ? 0 : CacheKey(shaderSourceBuffer.Ptr, shaderSourceBuffer.Size, profile, { includeDir });
	if (Microsoft::WRL::ComPtr<IDxcBlob> cached = cacheDir_.empty() ? nullptr : LoadCached(cacheKey)) return cached;

	// Compile arguments
	std::vector<LPCWSTR> arguments;
	arguments.push_back(resolvedPath.c_str());
	arguments.push_back(L"-E"); arguments.push_back(L"main");
	arguments.push_back(L"-T"); arguments.push_back(profile);
	arguments.push_back(L"-I"); arguments.push_back(includeDir.c_str());
	for (LPCWSTR flag : kShaderBuildFlags) arguments.push_back(flag);
	arguments.push_back(L"-Zpr");

	Microsoft::WRL::ComPtr<IDxcResult> shaderResult = nullptr;
	hr = dxcCompiler->Compile(
		&shaderSourceBuffer,
		arguments.data(),
		static_cast<UINT32>(arguments.size()),
		includeHandler,
		IID_PPV_ARGS(&shaderResult));
	assert(SUCCEEDED(hr));

	// Check Errors
	Microsoft::WRL::ComPtr<IDxcBlobUtf8> errorMessages = nullptr;
	shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errorMessages), nullptr);
	if (errorMessages != nullptr && errorMessages->GetStringLength() != 0)
	{
		logger->logOutput(std::format("Shader Compile Error: {}\n", errorMessages->GetStringPointer()));
		assert(false);
	}

	// Get Compiled Shader
	Microsoft::WRL::ComPtr<IDxcBlob> compiledShader = nullptr;
	hr = shaderResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&compiledShader), nullptr);
	assert(SUCCEEDED(hr));
	logger->logOutput(std::format("Shader Compile Succeeded, Path: {}, profile: {}\n", converter.ConvertString(resolvedPath), converter.ConvertString(profile)));
	if (!cacheDir_.empty()) SaveCached(cacheKey, compiledShader.Get());

	return compiledShader;
}

Microsoft::WRL::ComPtr<IDxcBlob> DXCManager::TryCompileShader(const std::wstring& filePath, const wchar_t* profile, std::string* error)
{
	ConvertStrings converter;
	Microsoft::WRL::ComPtr<IDxcBlobEncoding> source;
	if (FAILED(dxcUtils->LoadFile(filePath.c_str(), nullptr, &source)) || !source) {
		if (error) *error = "Cannot read " + converter.ConvertString(filePath);
		return nullptr;
	}
	// Second include folder: screen effects in Assets/ include the engine's Post.hlsli
	const std::string text(static_cast<const char*>(source->GetBufferPointer()), source->GetBufferSize());
	return TryCompileShaderSource(text, filePath, profile, error, std::filesystem::path(filePath).parent_path().wstring());
}

Microsoft::WRL::ComPtr<IDxcBlob> DXCManager::TryCompileShaderSource(const std::string& source, const std::wstring& name, const wchar_t* profile, std::string* error,
	const std::wstring& includeDir)
{
	ConvertStrings converter;
	if (!dxcCompiler || !includeHandler) {
		if (error) *error = "The shader compiler is not initialized";
		return nullptr;
	}
	const uint64_t cacheKey = cacheDir_.empty() ? 0 : CacheKey(source.data(), source.size(), profile, { includeDir, L"shaders" });
	if (Microsoft::WRL::ComPtr<IDxcBlob> cached = cacheDir_.empty() ? nullptr : LoadCached(cacheKey)) return cached;
	DxcBuffer buffer{ source.data(), source.size(), DXC_CP_UTF8 };
	// Same arguments as CompileShader
#ifdef USE_IMGUI
	LPCWSTR arguments[] = { name.c_str(), L"-E", L"main", L"-T", profile, L"-I", includeDir.c_str(), L"-I", L"shaders", L"-Zi", L"-Qembed_debug", L"-Od", L"-Zpr" };
#else
	LPCWSTR arguments[] = { name.c_str(), L"-E", L"main", L"-T", profile, L"-I", includeDir.c_str(), L"-I", L"shaders", L"-O3", L"-Zpr" };
#endif
	Microsoft::WRL::ComPtr<IDxcResult> result;
	HRESULT status = E_FAIL;
	if (FAILED(dxcCompiler->Compile(&buffer, arguments, static_cast<UINT32>(std::size(arguments)), includeHandler.Get(), IID_PPV_ARGS(&result))) ||
		!result || FAILED(result->GetStatus(&status)) || FAILED(status)) {
		Microsoft::WRL::ComPtr<IDxcBlobUtf8> messages;
		if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&messages), nullptr);
		if (error) *error = (messages && messages->GetStringLength() > 0) ? std::string(messages->GetStringPointer()) : "Compile failed: " + converter.ConvertString(name);
		return nullptr;
	}
	Microsoft::WRL::ComPtr<IDxcBlob> compiled;
	result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&compiled), nullptr);
	if (!compiled && error) *error = "No shader object produced for " + converter.ConvertString(name);
	if (compiled) SaveCached(cacheKey, compiled.Get());
	return compiled;
}
