#pragma once

#include "Predef.h"
#include <mutex>

class Window;
class Node;
class Timer;

class AppEventLoopMessage : public GuiObject {
};

class App : public GuiObject {
public:
	int64_t previousTick = time_unixMs();
	bool _reactDirty = false;

	Ref<RefList<Window>> windows{this, gc::make<RefList<Window>>()};
	std::recursive_mutex messageList_mutex;
	Ref<RefList<AppEventLoopMessage>> messageList{this, gc::make<RefList<AppEventLoopMessage>>()};

	Window* findWindowById(int64_t id);
	void addWindow(Window* win);
	void eachWindow(Ref<Closure<void(Window*)>> onWin);
	void removeWindow(Window* win);
	void layoutAndDrawAllWindows();
	void quit();

	bool _invalidDraw = false;

	void invalidDraw();
	void invalidLayout();
	void processDirtyReacts();
	void processRecuDirtyReacts(Node* n);
	void postMessage_toEventLoop_threadSafe(Ref<AppEventLoopMessage> msg);
	Ref<AppEventLoopMessage> peekFromMessageList();
	void processMessageList();
	void init();
	void runEventLoop();
};

App* App_use();
void App_onDestroyWindow(int64_t id);
bool App_repaintWindowById(int64_t id);
