#include "Timer.h"
#include "Node.h"

void Timer::restart() {
	cancel();
	start();
}

void Timer::start() {
	if (alive) return;
	remainMs = intervalMs;
	alive = true;
	TimerMgr* mgr = insTimerMgr();
	mgr->addItemOnce(this);
}

void Timer::cancel() {
	alive = false;
}

void Timer::fire() {
	if (!alive || remainMs > 0) return;
	alive = isInterval;
	remainMs = intervalMs;
	if (runFunc) runFunc->invoke();
}

bool Timer::onTick(int dtMs) {
	remainMs -= dtMs;
	return remainMs <= 0;
}

TimerMgr* insTimerMgr() {
	static auto manager = gc::make<TimerMgr>();
	return manager.get();
}

void TimerMgr::addItemOnce(Timer* timer) {
	if (!items->include(timer)) {
		items->push(timer);
	}
}

void TimerMgr::addItem(Timer* timer) {
	items->push(timer);
}

void TimerMgr::fire() {
	if (fireings->size() > 0) {
		int l = fireings->size();
		for (int i = 0; i < l; i++) {
			Timer* timer = fireings->get(i);
			if (timer) {
				timer->fire();
			}
		}
		fireings->clear();
		clearDeadTimers();
	}
}

void TimerMgr::tick(int dtMs) {
	int l = items->size();
	for (int i = 0; i < l; i++) {
		Timer* timer = items->get(i);
		if (timer && timer->alive) {
			bool fireing = timer->onTick(dtMs);
			if (fireing) {
				fireings->push_once(timer);
			}
		}
	}
	clearDeadTimers();
}

void TimerMgr::clearDeadTimers() {
	for (int i = items->size() - 1; i >= 0; i--) {
		Timer* timer = items->get(i);
		if (timer && !timer->alive) {
			items->remove_at(i);
		}
	}
}

Ref<Timer> mkTimerTimeout_notStart(Ref<Closure<void()>> fn, int milliSecond) {
	Ref<Timer> t{ gc::make<Timer>() };
	t->runFunc = fn;
	t->intervalMs = milliSecond;
	t->remainMs = milliSecond;
	//t->start();
	return t;
}
Ref<Timer> mkTimerTimeout(Ref<Closure<void()>> fn, int milliSecond) {
	Ref<Timer> t{gc::make<Timer>()};
	t->runFunc = fn;
	t->intervalMs = milliSecond;
	t->remainMs = milliSecond;
	t->start();
	return t;
}

Ref<Timer> mkTimerInterval(Ref<Closure<void()>> fn, int milliSecond) {
	Ref<Timer> t{gc::make<Timer>()};
	t->isInterval = true;
	t->runFunc = fn;
	t->intervalMs = milliSecond;
	t->remainMs = milliSecond;
	t->start();
	return t;
}

Ref<Timer> mkTimerInterval_notStart(Ref<Closure<void()>> fn, int milliSecond) {
	Ref<Timer> t{gc::make<Timer>()};
	t->isInterval = true;
	t->runFunc = fn;
	t->intervalMs = milliSecond;
	t->remainMs = milliSecond;
	return t;
}

void AnimStep::start(Ref<Closure<void()>> fn) {
	update = fn;
	_start();
}

float AnimStep::nextByMs(float x, float to, float ms) {
	if (absFloat(x - to) <= 0.0001f) return to;
	float ratio = (float)prevElapsedMs / ms;
	if (ratio >= 1.0f) return to;
	float f = (x - to * ratio) / (1 - ratio);
	float nowRatio = minFloat(1.0f, (float)elapsedMs / ms);
	float nv = lerpFloat(f, to, nowRatio);
	if (nowRatio < 1.0f) {
		runningCnt++;
	}
	return nv;
}

float AnimStep::next(float x, float to, float absStep) {
	if (x == to) return to;
	float step = absStep * (to - x > 0 ? 1 : -1);
	float nv = x + step;
	float d0 = nv - to;
	float d1 = to - x;
	float m = d0 * d1;
	bool isEnd = m >= 0;
	if (isEnd) {
		nv = to;
	} else {
		runningCnt++;
	}
	return nv;
}

void AnimStep::tick() {
	int64_t nowMs = time_unixMs();
	int64_t dMs = nowMs - prevMs;
	elapsedMs = prevElapsedMs + dMs;
	runningCnt = 0;
	if (update) {
		update->invoke();
	}
	running = runningCnt > 0;
	prevElapsedMs = elapsedMs;
	prevMs = nowMs;
}

void AnimStep::_start() {
	if (running) return;
	running = true;
	elapsedMs = 0;
	prevElapsedMs = 0;
	prevMs = time_unixMs();
	requestAnimationFrame(CLOSURE([self = pinRef(this)] {
		self->tick();
		return !self->running;
	}));
}

void AnimStep::cancel() {
	running = false;
}
