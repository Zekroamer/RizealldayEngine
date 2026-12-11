#include "TestTagProbe.h"

void TestTagProbe::Initialize() {
	Log(FindWithTag("Player") ? "[TestTagProbe] Player found in Initialize" : "[TestTagProbe] Player missing in Initialize", 0);
}

REGISTER_SCRIPT(TestTagProbe)
