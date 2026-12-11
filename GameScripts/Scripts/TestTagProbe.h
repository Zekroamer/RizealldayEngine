#pragma once
#include "ScriptAPI.h"

/// Self-test helper: logs in Initialize whether an object tagged "Player" already exists
/// (objects kept across scenes must be back before the new scene's scripts start).
class TestTagProbe : public ScriptBase {
public:
	void Initialize() override;
};
