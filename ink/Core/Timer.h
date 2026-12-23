#pragma once

#include "Predef.h"

class Timer : public GuiObject {
public:
	Ref<Closure<void()>> runFunc{this};

	bool alive = false;
	bool isInterval = false;
	int intervalMs = 0;
	int remainMs = 0;
	std::string name;

	void restart();
	void start();
	void cancel();
	void fire();
	bool onTick(int dtMs);
};

class TimerMgr : public GuiObject {
public:
	Ref<RefList<Timer>> items{this, gc::make<RefList<Timer>>()};
	Ref<RefList<Timer>> fireings{this, gc::make<RefList<Timer>>()};

	void addItemOnce(Timer* timer);
	void addItem(Timer* timer);
	void fire();
	void tick(int dtMs);
	void clearDeadTimers();
};

TimerMgr* insTimerMgr();
Ref<Timer> mkTimerTimeout(Ref<Closure<void()>> fn, int milliSecond);
Ref<Timer> mkTimerTimeout_notStart(Ref<Closure<void()>> fn, int milliSecond);
Ref<Timer> mkTimerInterval(Ref<Closure<void()>> fn, int milliSecond);
Ref<Timer> mkTimerInterval_notStart(Ref<Closure<void()>> fn, int milliSecond);

class AnimStep : public GuiObject {
public:
	Ref<Closure<void()>> update{this};
	bool running = false;
	int runningCnt = 0;
	int64_t elapsedMs = 0;
	int64_t prevElapsedMs = 0;
	int64_t prevMs = 0;

	void start(Ref<Closure<void()>> fn);
	float nextByMs(float x, float to, float ms);
	float next(float x, float to, float absStep);
	void tick();
	void _start();
	void cancel();
};
