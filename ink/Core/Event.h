#pragma once

#include "Predef.h"

class Event : public GuiObject {
public:
	std::string name;
	int isStopPropagation = 0;

	void stopPropagation() { isStopPropagation = 1; }
	void stopImmediatePropagation() { isStopPropagation = 2; }
};
