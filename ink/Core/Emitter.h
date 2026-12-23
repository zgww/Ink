#pragma once

#include "Predef.h"
#include "Event.h"

class Emitter;

class Listener : public GuiObject {
public:
	virtual void onListenerEvent(Event* event) {}

	virtual const char* getClassName() const { return "Listener"; }
};

class Emitter : public Listener {

public:
	Ref<RefList<Listener>> listeners{this, gc::make<RefList<Listener>>()};
	Ref<Listener> listener{this};
	Ref<Closure<void(Event*)>> cbOnEvent{this};

	void addListenerOnce(Listener* l) {
		listeners->push_once(l);
	}
	void addListener(Listener* l) {
		listeners->push(l);
	}
	void removeListener(Listener* l) {
		listeners->remove(l);
	}

	virtual void onEvent(Event* event) {}

	void emit(Event* event) {
		if (cbOnEvent != nullptr) {
			cbOnEvent->invoke(event);
		}

		if (event->isStopPropagation == 2) return;

		onEvent(event);

		if (event->isStopPropagation == 2) return;

		if (listener != nullptr) {
			listener->onListenerEvent(event);
		}

		if (event->isStopPropagation == 2) return;

		std::vector<Ref<Listener>> snapshot;
		for (int i = 0; i < listeners->size(); ++i) snapshot.push_back(listeners->at(i));
		for (auto& l : snapshot) {
			if (l) {
				l->onListenerEvent(event);
				if (event->isStopPropagation == 2) return;
			}
		}
	}

	virtual const char* getClassName() const { return "Emitter"; }
};

Emitter* useEbus();
