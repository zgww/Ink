#include "Emitter.h"

Emitter* useEbus() {
	static Ref<Emitter> ins{gc::make<Emitter>()};
	if (ins == nullptr) {
		ins = gc::make<Emitter>();
	}
	return ins.get();
}
