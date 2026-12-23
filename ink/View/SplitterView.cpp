#include "SplitterView.h"
#include "../Core/Cursor.h"

SplitterView::SplitterView() {

	hitTestPadding.setAll(3);
	cursor = "sizewe";

	drag->onDrag = CLOSURE([self = pinRef(this)](Drag* d) { self->updateSiblingsGrow(d); });
}

void SplitterView::updateSiblingsGrow(Drag* d) {
	auto parentView = dynamic_cast<LayoutLinear*>(parent.get());
	if (parentView == nullptr) {
		return;
	}
	std::vector<LayoutLinearCell*> cells;
	for (int i = 0; i < parentView->getChildrenCount(); i++) {
		auto cell = parentView->getChild(i)->findChildByClass<LayoutLinearCell>();
		if (cell) {
			cells.push_back(cell);
		}
	}

	bool isHor = parentView->calcIsHor();

	if (d->isDragStart) {
		//更新为所在视图的width
		for (auto cell : cells) {
			auto hostView = dynamic_cast<ViewBase*>(cell->parent.get());
			if (hostView) {
				cell->grow = isHor ? hostView->frame.width : hostView->frame.height;
			}
		}
	}
	if (d->isDragging) {
		int idx = parent->indexOf(this);

		ViewBase* prev = parentView->getChildAsView(idx - 1);
		ViewBase* next = parentView->getChildAsView(idx + 1);
		if (!prev || !next) {
			return;
		}

		LayoutLinearCell* prevCell = prev->getLayoutCellByType<LayoutLinearCell>();
		LayoutLinearCell* nextCell = next->getLayoutCellByType<LayoutLinearCell>();
		if (!prevCell || !nextCell) {
			return;
		}

		prevCell->grow += isHor ? d->deltaPos.x : d->deltaPos.y;
		nextCell->grow -= isHor ? d->deltaPos.x : d->deltaPos.y;
	}

	if (d->isDragEnd) {
		Cursor_ins()->setIsLocked(false);
	}
	parentView->invalidLayout();
}
void SplitterView::react() {
	backgroundColor = hover ? hoverBg : normalBg;

	LayoutLinear* ll = dynamic_cast<LayoutLinear*>(parent.get());
	if (ll) {
		bool isHor = ll->calcIsHor();
		cursor = isHor ? "sizewe" : "sizens";
	}

	invalidDraw();
}

void SplitterView::onEvent(Event* ev) {
	View::onEvent(ev);
	if (ev->isStopPropagation) return;

	MouseEvent* me = dynamic_cast<MouseEvent*>(ev);
	if (me && drag) {
		drag->onMouseDown(me);
	}
}

void SplitterView::onHoverChanged() {
	invalidReact();
}
