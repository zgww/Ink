#pragma once
#include "Workflow.h"
#include <windows.h>

namespace rpa {
std::vector<INPUT> keyboardInput(const Step& step);
std::string executeDesktop(const Step& step, HWND editor);
}
