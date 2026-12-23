#include "../Dialog/Toast.h"
#include "App.h"
#include "Window.h"
#include "Node.h"
#include "ViewBase.h"
#include "Timer.h"
#include <chrono>

#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

App* App_use() {
	static auto app = gc::make<App>();
	static const bool initialized = (app->init(), true);
	return app.get();
}

Window* App::findWindowById(int64_t id) {
	for (int i = 0; i < windows->size(); i++) {
		Window* window = windows->get(i);
		if (window && window->id == id) {
			return window;
		}
	}
	return nullptr;
}

void App::addWindow(Window* win) {
	windows->push(win);
}

void App::eachWindow(Ref<Closure<void(Window*)>> onWin) {
	for (int i = 0; i < windows->size(); i++) {
		auto window = windows->at(i);
		if (window && onWin) {
			onWin->invoke(window.get());
		}
	}
}

void App::removeWindow(Window* win) {
	if (!win || !windows->include(win)) return;
	auto keepAlive = pinRef(win);
	windows->remove(win);

	if (win->onClosed) {
		win->onClosed->invoke(win);
	}

	if (win->toast && win->toast->dismissTimer) win->toast->dismissTimer->cancel();
	win->toast.reset();

	if (win->rootView) {
		win->rootView->dissolveSubtree();
		win->setRootView(nullptr);
	}

	if (windows->size() == 0) {
		printf("App.windows.size == 0   \n");
		quit();
	}
}

void App::layoutAndDrawAllWindows() {
	for (int i = 0; i < windows->size(); i++) {
		auto win = windows->at(i);
		if (win) {
			win->layoutAndDraw();
		}
	}
}

void App::quit() {
	PostQuitMessage(0);
}

void App::invalidDraw() {
	_invalidDraw = true;
}

void App::invalidLayout() {
	_invalidDraw = true;
}

void App::processDirtyReacts() {
	if (this->_reactDirty) {
		// Simplified - react processing
		for (int i = 0; i < windows->size(); i++) {
			auto win = windows->at(i);
			if (win && win->rootView) {
				processRecuDirtyReacts(win->rootView.get());
			}
		}
		this->_reactDirty = false;
	}
}

void App::processRecuDirtyReacts(Node* n) {
	if (!n) return;
	if (n->_reactDirty) {
		n->_reactDirty = false;
		n->react();
	}
	int l = n->getChildrenCount();
	for (int i = 0; i < l; i++) {
		Node* kid = n->getChild(i);
		if (kid) {
			processRecuDirtyReacts(kid);
		}
	}
}

void App::postMessage_toEventLoop_threadSafe(Ref<AppEventLoopMessage> msg) {
	messageList_mutex.lock();
	messageList->push(msg);
	messageList_mutex.unlock();
}

Ref<AppEventLoopMessage> App::peekFromMessageList() {
	messageList_mutex.lock();
	Ref<AppEventLoopMessage> msg;
	if (messageList->size() > 0) {
		msg = messageList->at(0);
		messageList->remove_at(0);
	}
	messageList_mutex.unlock();
	return msg;
}

void App::processMessageList() {
	while (true) {
		Ref<AppEventLoopMessage> msg = peekFromMessageList();
		if (!msg) break;
	}

	TimerMgr* mgr = insTimerMgr();
	if (mgr) {
		auto now = time_unixMs();
		mgr->tick(static_cast<int>(now - previousTick));
		previousTick = now;
		mgr->fire();
	}
	tickAnimationFrames();
}

void App::init() {
	CoInitialize(NULL);

	
#ifdef _WIN32
	SetConsoleOutputCP(65001);
#endif
}

#ifdef _WIN32
void App::runEventLoop() {
	for (;;) {
		MSG msg;
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
			if (msg.message == WM_QUIT) {
				return;
			}
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}

		processMessageList();
		processDirtyReacts();

		if (_invalidDraw) {
			_invalidDraw = false;
			layoutAndDrawAllWindows();
		}

		Sleep(1);
	}
}
#else
void App::runEventLoop() {
	while (true) {
		processMessageList();
		processDirtyReacts();
		if (_invalidDraw) {
			_invalidDraw = false;
			layoutAndDrawAllWindows();
		}
		time_sleepMs(16);
	}
}
#endif

void App_onDestroyWindow(int64_t id) {
	App* app = App_use();
	Window* win = app->findWindowById(id);
	if (!win) return;
	app->removeWindow(win);
}

bool App_repaintWindowById(int64_t id) {
	if (!id) return false;
	App* app = App_use();
	Window* win = app->findWindowById(id);
	if (!win) return false;
	win->layoutAndDraw();
	return true;
}
