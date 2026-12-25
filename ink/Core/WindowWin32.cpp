#include "Window.h"
#include "ViewBase.h"
#include "View.h"
#include "App.h"
#include "Screen.h"
#include "Canvas.h"
#include "Frame.h"
#include "Mouse.h"
#include "Keyboard.h"
#include "KeyEvent.h"
#include "../Naga/Utf8Util.h"
#include "../View/MenuNative.h"
#include "../View/SystemTrayIcon.h"
#include "../Dialog/WindowsNotification.h"

#include <windows.h>
#include <windowsx.h>
#include <utility>
#include <cstring>

#include "Defines_win.h"

#include <dwmapi.h>
#include <CommCtrl.h>

#pragma comment (lib, "dwmapi.lib")
#pragma comment (lib, "Imm32.lib")
#pragma comment(lib, "comctl32.lib")

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

#define CLASS_NAME "inkWindow"

typedef struct {
	HWND hwnd;
	float devicePixelRatio;
} WindowDataWin32;

static LRESULT CALLBACK WindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

HWND _getWindowHwnd(Window* win);

class GetAssisKey {
public:
	GetAssisKey() {
		lctrl = (GetKeyState(VK_LCONTROL) & 0x8000);
		rctrl = (GetKeyState(VK_RCONTROL) & 0x8000);
		lshift = (GetKeyState(VK_LSHIFT) & 0x8000);
		rshift = (GetKeyState(VK_RSHIFT) & 0x8000);
		lalt = (GetKeyState(VK_MENU) & 0x8000);
		ralt = (GetKeyState(VK_RMENU) & 0x8000);

		ctrl = lctrl || rctrl;
		shift = lshift || rshift;
		alt = lalt || ralt;
	}
	bool lctrl = false;
	bool rctrl = false;
	bool ctrl = false;
	bool lshift = false;
	bool rshift = false;
	bool shift = false;

	bool lalt = false;
	bool ralt = false;
	bool alt = false;
};

void _registerWinClass() {
	static bool registered = false;
	if (registered) return;
	registered = true;

	WNDCLASSW wc = {};
	wc.lpfnWndProc = WindowProc;
	wc.hInstance = GetModuleHandle(nullptr);
	wc.lpszClassName = L"inkWindow";
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hbrBackground = nullptr;
	RegisterClassW(&wc);
}

//static HWND _createWindow() {
//	_registerWinClass();
//	HWND hwnd = CreateWindowExW(
//		0,
//		L"inkWindow",
//		L"",
//		WS_OVERLAPPEDWINDOW,
//		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
//		nullptr, nullptr, GetModuleHandle(nullptr), nullptr
//	);
//	return hwnd;
//}

static const char* vkToKeyName(WPARAM vk) {
	switch (vk) {
	case VK_BACK: return "Backspace";
	case VK_TAB: return "Tab";
	case VK_RETURN: return "Enter";
	case VK_ESCAPE: return "Escape";
	case VK_DELETE: return "Delete";
	case VK_LEFT: return "Left";
	case VK_RIGHT: return "Right";
	case VK_UP: return "Up";
	case VK_DOWN: return "Down";
	case VK_HOME: return "Home";
	case VK_END: return "End";
	case VK_PRIOR: return "PageUp";
	case VK_NEXT: return "PageDown";
	case VK_SHIFT: return "Shift";
	case VK_CONTROL: return "Control";
	case VK_MENU: return "Alt";
	case VK_CAPITAL: return "CapsLock";
	case VK_SPACE: return " ";
	default: break;
	}
	if (vk >= 'A' && vk <= 'Z') {
		static char buf[2];
		buf[0] = (char)vk;
		buf[1] = 0;
		return buf;
	}
	if (vk >= '0' && vk <= '9') {
		static char buf[2];
		buf[0] = (char)vk;
		buf[1] = 0;
		return buf;
	}
	return "";
}

static void _build_md_for_ontrayicon(
	MouseData* md,
	HWND hwnd, WPARAM wp, LPARAM lp, int button
	, int type//0:down,1:move,2:up, 3: dblclick
) {
	// SuiCore$MouseData md = { 0 };
	auto msg = LOWORD(lp);
	auto uid = HIWORD(lp);

	//md.eventType = "mousedown";
	md->button = button;
	md->clientX = (float)GET_X_LPARAM(wp);
	md->clientY = (float)GET_Y_LPARAM(wp);
	md->windowId = (long long)hwnd;
	md->isMouseDown = type == 0;
	md->isMouseMove = type == 1;
	md->isMouseUp = type == 2;
	md->isDoubleClick = type == 3;

	GetAssisKey ak;
	md->ctrl = ak.ctrl;
	md->shift = ak.shift;
	md->alt = ak.alt;
}

static LRESULT _ontrayicon(HWND hwnd, WPARAM wp, LPARAM lp)
{
	auto msg = LOWORD(lp);
	auto uid = HIWORD(lp);
	MouseData md = { 0 };
	md.button = -1;
	md.uid = uid;

	//注意。 实际上并不会在按下时，就触发事件。而是在up时，同时触发down/up
	if (msg == WM_LBUTTONDOWN) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 1, 0); }
	if (msg == WM_MBUTTONDOWN) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 2, 0); }
	if (msg == WM_RBUTTONDOWN) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 3, 0); }

	if (msg == WM_MOUSEMOVE) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 1, 1); }

	if (msg == WM_LBUTTONUP) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 1, 2); }
	if (msg == WM_MBUTTONUP) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 2, 2); }
	if (msg == WM_RBUTTONUP) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 3, 2); }

	if (msg == WM_LBUTTONDBLCLK) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 1, 3); }
	if (msg == WM_MBUTTONDBLCLK) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 2, 3); }
	if (msg == WM_RBUTTONDBLCLK) { _build_md_for_ontrayicon(&md, hwnd, wp, lp, 3, 3); }

	if (md.button != -1) {//说明是鼠标相关事件
		// if (md.isDoubleClick){
		//     POINT pt{};
		//     GetCursorPos(&pt);//取鼠标坐标
		//     ::SetForegroundWindow(hwnd);//解决在菜单外单击左键菜单不消失的问题
		//     auto hMenu = CreatePopupMenu();//生成菜单
		//     //为托盘菜单添加两个选项
		//     AppendMenu(hMenu, MF_STRING, 1, TEXT("update"));
		//     AppendMenu(hMenu, MF_STRING, 2, TEXT("show"));
		//     AppendMenu(hMenu, MF_STRING, 3, TEXT("about"));
		//     auto id = TrackPopupMenu(hMenu, TPM_RETURNCMD, pt.x, pt.y, NULL, hwnd, NULL);
		//     printf("on menu activate:%d\n", id);
		// }
		//SuiCore$printMouseData(&md, "_mousedown");
		SystemTrayIcon_onMouseData(&md);
	}
	return 0;
}

// RegisterClassW makes both WM_CHAR and WM_IME_CHAR deliver UTF-16 code units.
static void inputChar(Window* win, wchar_t unit) {
	if (!win) return;
	wchar_t high = std::exchange(win->pendingHighSurrogate, 0);
	if (IS_HIGH_SURROGATE(unit)) {
		win->pendingHighSurrogate = unit;
		return;
	}
	if (unit < 0x20 || (IS_LOW_SURROGATE(unit) && !high)) return;
	wchar_t pair[] = { high, unit };
	bool paired = IS_LOW_SURROGATE(unit);
	char text[5]{};
	if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, paired ? pair : &unit,
		paired ? 2 : 1, text, 4, nullptr, nullptr))
		dispatchTextInputEvent(text, win->id);
}

static void updateComposition(HWND hwnd) {
	auto context = ImmGetContext(hwnd);
	if (!context) return;
	LONG bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
	std::wstring composing(bytes > 0 ? bytes / sizeof(wchar_t) : 0, L'\0');
	if (bytes > 0) bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, composing.data(), bytes);
	LONG cursor = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
	ImmReleaseContext(hwnd, context);
	if (bytes <= 0) return dispatchImeEndComposition((long long)hwnd);
	composing.resize(bytes / sizeof(wchar_t));
	std::string text(composing.size() * 3, '\0');
	text.resize(WideCharToMultiByte(CP_UTF8, 0, composing.data(), int(composing.size()),
		text.data(), int(text.size()), nullptr, nullptr));
	int start = 0;
	for (int i = 0; i < cursor && i < int(composing.size()); ++i)
		if (!IS_LOW_SURROGATE(composing[i])) ++start;
	dispatchImeComposition(text.c_str(), start, Utf8Util_length(text.c_str()) - start, (long long)hwnd);
}
static int _set_focus(HWND hwnd, WPARAM wp, LPARAM lp) {
	printf("取得窗口焦点:%p\n", hwnd);
	// WindowFocusGainedEvent().dispatch(win);
	dispatchWindowFocusGainedEvent((long long)hwnd);
	return 0;
}

static int _kill_focus(HWND hwnd, WPARAM wp, LPARAM lp) {
	printf("丢失窗口焦点:%p\n", hwnd);
	dispatchWindowFocusLostEvent((long long)hwnd);
	// WindowFocusLostEvent().dispatch(win);
	return 0;
}

void dispatchWindowFocusGainedEvent(long long windowId) {
	printf("取得窗口 焦点。。。。\n");

	auto app = pinRef(App_use());
	auto win = pinRef(app->findWindowById(windowId));

	Ref<WindowFocusEvent> e = gc::make<WindowFocusEvent>();
	e->isFocus = true;
	e->isBlur = false;
	e->window = win;

	dispatchWindowFocusEvent(e.get());
}

void dispatchWindowFocusLostEvent(long long windowId) {
	printf("丢失窗口 焦点。。。。\n");

	auto app = pinRef(App_use());
	auto win = pinRef(app->findWindowById(windowId));

	Ref<WindowFocusEvent> e = gc::make<WindowFocusEvent>();
	e->isFocus = false;
	e->isBlur = true;
	e->window = win;

	dispatchWindowFocusEvent(e.get());
}

static LRESULT CALLBACK WindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
	int64_t winId = (int64_t)hWnd;
	auto hwnd = hWnd;

	Window* win = (Window*)GetPropA(hWnd, "inkWindow");
	if (win) {
		//win->borderless = true;
	}
	switch (uMsg) {
	//case WM_CREATE:
	//	// This plays together with WM_NCALCSIZE.
	//{
	//	MARGINS m{ 0, 0, 0, 1 };
	//	DwmExtendFrameIntoClientArea(hwnd, &m);
	//	return 0;
	//}

	//case WM_NCCALCSIZE: {
	//	// Returning 0 from the message when wParam is TRUE removes the standard
	//	// frame, but keeps the window shadow.
	//	if (wParam == TRUE) {
	//		//SetWindowLong(hwnd, DWL_MSGRESULT, 0);
	//		return 0;
	//		//return TRUE;
	//	}
	//	return FALSE;
	//}
	//case WM_NCHITTEST: {
	//	// Returning HTCAPTION allows the user to move the window around by
	//	// clicking anywhere. Depending on the mouse coordinates passed in LPARAM,
	//	// you may return other values to enable resizing.
	//	//SetWindowLong(hwnd, DWL_MSGRESULT, HTCAPTION);
	//	return HTCAPTION;
	//}

		// 阴影：WM_CREATE 已 DwmExtendFrameIntoClientArea 一次。这里不再重复调用，
		// 否则每次激活/失焦都会触发 DWM 重新计算帧，无边框窗口切换窗口时会闪出边框。
		case WM_ACTIVATE:
		{
			break;
		}

		//case WM_NCPAINT:
		//{
		//	//HDC hdc;
		//	//hdc = GetDCEx(hwnd, (HRGN)wParam, DCX_WINDOW | DCX_INTERSECTRGN);
		//	//// 在此 DC 中绘制
		//	//ReleaseDC(hwnd, hdc);
  //          // 直接返回 0，阻止系统绘制任何非客户区（包括边框、滚动条等）
		//	return 0;
		//}
		//// 【关键修复 1】拦截非活动状态的重绘
		//case WM_NCACTIVATE:
		//	// wParam == FALSE 表示窗口失去焦点 (inactive)
		//	// 返回 TRUE 告诉系统：“我已经处理了，请不要绘制非活动状态的灰色边框”
		//	if (wParam == FALSE) {
		//		return TRUE;
		//	}
		//	break;
		case WM_NCACTIVATE:
		{
			if (win && win->borderless) {
				return TRUE; // 阻止 DWM 按激活状态重绘非客户区（失焦灰边/激活亮边）
			}
			break;
		}
		case WM_NCPAINT:
		{
			if (win && win->borderless) {
				return 0; // 阻止非客户区绘制：无边框窗口不画任何边框/边线
			}
			break;
		}
		case WM_NCCALCSIZE:
		{
			if (win && win->borderless) {
				return 0;//去除非客户区
			}
			break;
		}
		case WM_GETMINMAXINFO:
		{
			if (win && win->borderless) {
				auto info = reinterpret_cast<MINMAXINFO*>(lParam);
				MONITORINFO monitor{sizeof(monitor)};
				if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
					const RECT& work = monitor.rcWork;
					const RECT& area = monitor.rcMonitor;
					info->ptMaxPosition.x = work.left - area.left;
					info->ptMaxPosition.y = work.top - area.top;
					info->ptMaxSize.x = work.right - work.left;
					info->ptMaxSize.y = work.bottom - work.top;
				}
				return 0;
			}
			break;
		}

		case WM_NCHITTEST:
		{
			if (win && win->borderless) {
				POINT ptMouse = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
				RECT rcWindow;
				GetWindowRect(hwnd, &rcWindow);
				if (!IsZoomed(hwnd)) {
					constexpr LONG edge = 6;
					bool left = ptMouse.x < rcWindow.left + edge;
					bool right = ptMouse.x >= rcWindow.right - edge;
					bool top = ptMouse.y < rcWindow.top + edge;
					bool bottom = ptMouse.y >= rcWindow.bottom - edge;
					if (top && left) return HTTOPLEFT;
					if (top && right) return HTTOPRIGHT;
					if (bottom && left) return HTBOTTOMLEFT;
					if (bottom && right) return HTBOTTOMRIGHT;
					if (left) return HTLEFT;
					if (right) return HTRIGHT;
					if (top) return HTTOP;
					if (bottom) return HTBOTTOM;
				}

				POINT client = ptMouse;
				ScreenToClient(hwnd, &client);
				if (client.y >= 0 && client.y < win->borderlessTitleHeight) {
					ViewBase* hit = win->rootView ? win->rootView->hitTest(float(client.x), float(client.y)) : nullptr;
					// Buttons in the custom title bar must keep normal mouse input.
					if (!hit || std::strcmp(hit->getClassName(), "Button") != 0) return HTCAPTION;
				}
				return HTCLIENT;
			}
			break;
		}

	case WM_CLOSE:
		DestroyWindow(hWnd);
		break;
	case WM_DESTROY: {
		Window* win = (Window*)GetPropA(hWnd, "inkWindow");
		if (win) {
			win->onDestroy();
		}
		break;
	}
	case WM_PAINT:
	{
		printf("WM_PAINT\n");
		PAINTSTRUCT ps;
		BeginPaint(hwnd, &ps);
		EndPaint(hwnd, &ps);

		Window* win = (Window*)GetPropA(hWnd, "inkWindow");
		if (win) {
			win->layoutAndDraw();
		}
		break;
	}
	case WM_ERASEBKGND: {
		return 1;  // 告诉系统"我处理了"，阻止 GDI 擦除背景
	}
	case WM_SIZE: {
		printf("WM_SIZE\n");
		App_use()->invalidDraw();
		InvalidateRect(hwnd, nullptr, FALSE);
		break;
	}
	case WM_MOUSEMOVE: {
		float x = (float)GET_X_LPARAM(lParam);
		float y = (float)GET_Y_LPARAM(lParam);
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
		bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		//printf("mouse move :%f,%f  winId:%lld\n", x, y, winId);
		Mouse_onMouseMove(winId, x, y, shift, alt, ctrl);
		break;
	}
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN: {
		float x = (float)GET_X_LPARAM(lParam);
		float y = (float)GET_Y_LPARAM(lParam);
		int button = (uMsg == WM_LBUTTONDOWN) ? 0 : (uMsg == WM_RBUTTONDOWN ? 2 : 1);
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
		bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		Mouse_onMouseDown(winId, x, y, button, shift, alt, ctrl);
		SetCapture(hWnd);
		break;
	}
	case WM_LBUTTONUP:
	case WM_RBUTTONUP:
	case WM_MBUTTONUP: {
		float x = (float)GET_X_LPARAM(lParam);
		float y = (float)GET_Y_LPARAM(lParam);
		int button = (uMsg == WM_LBUTTONUP) ? 0 : (uMsg == WM_RBUTTONUP ? 2 : 1);
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
		bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		Mouse_onMouseUp(winId, x, y, button, shift, alt, ctrl);
		ReleaseCapture();
		break;
	}
	case WM_LBUTTONDBLCLK: {
		float x = (float)GET_X_LPARAM(lParam);
		float y = (float)GET_Y_LPARAM(lParam);
		Mouse_onMouseDown(winId, x, y, 0, false, false, false);
		break;
	}
	case WM_MOUSEWHEEL: {
		POINT pt;
		pt.x = GET_X_LPARAM(lParam);
		pt.y = GET_Y_LPARAM(lParam);
		ScreenToClient(hWnd, &pt);
		float x = (float)pt.x;
		float y = (float)pt.y;
		float deltaY = GET_WHEEL_DELTA_WPARAM(wParam); //-(float)GET_WHEEL_DELTA_WPARAM(wParam) / 120.0f * 40.0f;
		float deltaX = 0;
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
		bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		Mouse_onWheel(winId, x, y, deltaY, deltaX, shift, alt, ctrl);
		break;
	}
	case WM_SYSKEYDOWN:
		// Windows can deliver Shift+F10 as a system key. Keep other system shortcuts native.
		if (wParam != VK_F10 || !(GetKeyState(VK_SHIFT) & 0x8000) || (lParam & (1L << 29))) break;
		[[fallthrough]];
	case WM_KEYDOWN: {
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
		bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		const char* keyName = vkToKeyName(wParam);
		Keyboard_onKeyDown(winId, (int)wParam, keyName, shift, ctrl, alt);
		break;
	}
	case WM_KEYUP: {
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
		bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		const char* keyName = vkToKeyName(wParam);
		Keyboard_onKeyUp(winId, (int)wParam, keyName, shift, ctrl, alt);
		break;
	}
				 //case WM_CHAR: {
				 //	wchar_t wc = (wchar_t)wParam;
				 //	if (wc >= 32) {
				 //		char buf[8] = {0};
				 //		WideCharToMultiByte(CP_UTF8, 0, &wc, 1, buf, sizeof(buf), nullptr, nullptr);
				 //		if (buf[0] != 0) {
				 //			char keyStr[2] = {buf[0], 0};
				 //			Keyboard_onKeyDown(winId, (int)buf[0], keyStr, false, false, false);
				 //		}
				 //	}
				 //	break;
				 //}

							 /*
			  任意字符键
			  BACKSPACE 退格
			  ENTER（回车）
			  ESC 退出
			  SHIFT + ENTER（换行）
			  TAB*/
	case WM_CHAR:
	case WM_IME_CHAR:
		inputChar(win, static_cast<wchar_t>(wParam));
		return 0;
		//case WM_KEYUP: return _key_up(hwnd, wParam, lParam);
	case WM_SETFOCUS: return _set_focus(hwnd, wParam, lParam);
	case WM_KILLFOCUS:
		if (win) win->pendingHighSurrogate = 0;
		return _kill_focus(hwnd, wParam, lParam);

		// 输入法
	case WM_IME_STARTCOMPOSITION:
	{
		// printf("开始合成输入\n");
		// Ime::ins()->set_pos(win, { 0, 100 });
		break;
	}
	case WM_IME_ENDCOMPOSITION:
	{
		dispatchImeEndComposition(winId);
		break;
	}
	case WM_IME_COMPOSITION:
	{
		// DefWindowProc commits GCS_RESULTSTR through WM_IME_CHAR exactly once.
		if (lParam & (GCS_COMPSTR | GCS_CURSORPOS)) updateComposition(hwnd);
		break;
	}
	case WM_IME_SETCONTEXT:
	{
		// 不希望显示CompositionWindow,清除显示CompositionWindow的标记，然后交给DefWindowProc处理
		lParam = lParam & ~ISC_SHOWUICOMPOSITIONWINDOW;
		break;
	}
	case INK_WM_NOTIFICATION:
		if (win && win->notification) win->notification->handleMessage(unsigned(wParam), unsigned(lParam));
		return 0;
	case FUI_WM_TRAYICON://自定义的托盘消息
	{
		// lParam是消息类型
		return _ontrayicon(hWnd, wParam, lParam);
	}
	//case WM_NCHITTEST: {
	//	// 1. 先让系统默认处理，获取基础的命中测试结果
	//	LRESULT hit = DefWindowProc(hwnd, uMsg, wParam, lParam);

	//	// 2. 如果鼠标在客户区 (HTCLIENT) 内，我们进行自定义判断
	//	if (hit == HTCLIENT) {
	//		// 获取鼠标相对于屏幕的坐标
	//		POINT pt;
	//		pt.x = GET_X_LPARAM(lParam);
	//		pt.y = GET_Y_LPARAM(lParam);

	//		// 转换为相对于窗口客户区的坐标
	//		ScreenToClient(hwnd, &pt);

	//		// 【方案 A：顶部区域拖拽】（推荐，类似 Chrome/VSCode）
	//		// 假设窗口顶部 40 像素为拖拽区域（根据你的实际 UI 标题栏高度调整）
	//		if (pt.y < 40) {
	//			return HTCAPTION; // 告诉 Windows：这里当作标题栏处理，自动开启拖拽
	//		}

	//		// 【方案 B：整个窗口拖拽，但要避开 UI 控件】
	//		// 如果你希望点击空白处就能拖拽，但点击按钮/输入框时不拖拽，
	//		// 你需要在这里询问你的 UI 框架（如 ImGui, Qt 等）：
	//		// if (IsMouseOverUIControl(pt.x, pt.y)) {
	//		//     return HTCLIENT; // 点在控件上，正常响应点击
	//		// } else {
	//		//     return HTCAPTION; // 点在空白背景上，拖拽窗口
	//		// }
	//	}

	//	// 3. 其他区域（如边缘、系统按钮等）保持系统默认行为
	//	return hit;
	//}

	}
	return DefWindowProc(hWnd, uMsg, wParam, lParam);
}

void Window::setBorderless(bool v) {
	if (borderless == v) return;
	borderless = v;
	auto hwnd = _getWindowHwnd(this);
	if (!hwnd) return;
	LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
	if (v) {
		style &= ~(WS_OVERLAPPED | WS_CAPTION | WS_BORDER);
		style |= WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
	} else {
		style &= ~(WS_POPUP | WS_THICKFRAME);
		style |= WS_OVERLAPPEDWINDOW;
	}
	SetWindowLongPtrW(hwnd, GWL_STYLE, style);
	MARGINS margins = v ? MARGINS{1, 1, 1, 1} : MARGINS{0, 0, 0, 0};
	DwmExtendFrameIntoClientArea(hwnd, &margins);
	SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
Window::Window() {

	Ref<View> defaultView{ gc::make<View>() };
	defaultView->backgroundColor = 0x00000000;
	rootView = defaultView;

	canvas = gc::make<Canvas>();

	rootView->setOwnerWindow(this);
	rootView->setMounted(true);

	App* app = App_use();
	app->addWindow(this);

	this->initData();

}

Window::~Window() = default;

void Window::setTransparent() {}

void Window::setRootView(ViewBase* v) {
	if (v == rootView) return;
	if (rootView) {
		rootView->setMounted(false);
		rootView->setOwnerWindow(nullptr);
	}
	rootView = pinRef(v);
	if (rootView) {
		rootView->setOwnerWindow(this);
		rootView->setMounted(true);
	}
}

void Window::show() {
	auto hwnd = _getWindowHwnd(this);
	ShowWindow(hwnd, SW_SHOW);
	App_use()->invalidDraw();
}

void Window::hide() {
	auto hwnd = _getWindowHwnd(this);
	ShowWindow(hwnd, SW_HIDE);
}

void Window::maximize() {
	auto hwnd = _getWindowHwnd(this);
	ShowWindow(hwnd, SW_MAXIMIZE);
}

void Window::minimize() {
	auto hwnd = _getWindowHwnd(this);
	ShowWindow(hwnd, SW_MINIMIZE);
}

void Window::normal() {
	auto hwnd = _getWindowHwnd(this);
	ShowWindow(hwnd, SW_NORMAL);
}

void Window::enable(bool enable) {
	auto hwnd = _getWindowHwnd(this);
	EnableWindow(hwnd, enable ? TRUE : FALSE);
}

void Window::close() {
	auto hwnd = _getWindowHwnd(this);
	DestroyWindow(hwnd);
}

void Window::setOwner(Window* ownerWindow) {
	auto hwnd = _getWindowHwnd(this);
	auto ownerHwnd = _getWindowHwnd(ownerWindow);
	if (data && ownerHwnd) {
		SetWindowLongPtr(hwnd, GWLP_HWNDPARENT, (LONG_PTR)ownerHwnd);
	}
}

void Window::layout() {
	auto hwnd = _getWindowHwnd(this);
	if (data && rootView) {
		Vec2 clientSize = getClientSize();
		Frame* ctx = &rootView->frame;
		ctx->setTight(clientSize.x, clientSize.y);
		rootView->layout(ctx);
	}
}

bool Window::isVisible() {
	auto hwnd = _getWindowHwnd(this);
	return IsWindowVisible(hwnd) != 0;
	return false;
}

void Window::layoutAndDraw() {
	if (!isVisible()) {
		//printf("draw Window !isVisible\n");
		return;
	}
	layoutTimes++;
	fps.startFrame();
	{
		fps.startLayout();
		layout();
		fps.endLayout();
	}
	{
		fps.startDraw();
		printf("draw Window\n");
		draw();
		fps.endDraw();
	}
	fps.endFrame();
}

void Window::onDestroy() {

	cleanData();
	App* app = App_use();
	app->removeWindow(this);
}

void Window::setTitle(const char* title) {
	auto hwnd = _getWindowHwnd(this);
	{
		int wlen = MultiByteToWideChar(CP_UTF8, 0, title, -1, nullptr, 0);
		wchar_t* wstr = new wchar_t[wlen];
		MultiByteToWideChar(CP_UTF8, 0, title, -1, wstr, wlen);
		SetWindowTextW(hwnd, wstr);
		delete[] wstr;
	}
}

std::string Window::getTitle() {
	auto hwnd = _getWindowHwnd(this);
	{
		int wlen = GetWindowTextLengthW(hwnd) + 1;
		wchar_t* wstr = new wchar_t[wlen];
		GetWindowTextW(hwnd, wstr, wlen);
		int alen = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
		std::string result(alen - 1, 0);
		WideCharToMultiByte(CP_UTF8, 0, wstr, -1, &result[0], alen, nullptr, nullptr);
		delete[] wstr;
		return result;
	}
	return "";
}

Vec2 Window::getPos() {
	auto hwnd = _getWindowHwnd(this);
	RECT rect;
	GetWindowRect(hwnd, &rect);
	return mkVec2((float)rect.left, (float)rect.top);
}

void Window::setPos(float x, float y) {
	auto hwnd = _getWindowHwnd(this);
	SetWindowPos(hwnd, nullptr, (int)x, (int)y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

Vec2 Window::getSize() {
	auto hwnd = _getWindowHwnd(this);
	RECT rect;
	GetWindowRect(hwnd, &rect);
	return mkVec2((float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
}

void Window::setSize(float x, float y) {
	auto hwnd = _getWindowHwnd(this);

	RECT rect;
	GetWindowRect(hwnd, &rect);
	int adjustedW = (int)x;
	int adjustedH = (int)y;
	AdjustWindowRect(&rect, GetWindowLong(hwnd, GWL_STYLE), FALSE);
	int nonClientW = (rect.right - rect.left) - (rect.right - rect.left);
	int nonClientH = (rect.bottom - rect.top) - (rect.bottom - rect.top);
	SetWindowPos(hwnd, nullptr, 0, 0, adjustedW, adjustedH, SWP_NOMOVE | SWP_NOZORDER);
}

void Window::setRect(float x, float y, float w, float h) {
	auto hwnd = _getWindowHwnd(this);

	SetWindowPos(hwnd, nullptr, (int)x, (int)y, (int)w, (int)h, SWP_NOZORDER);
}

Vec2 Window::getClientSize() {
	auto hwnd = _getWindowHwnd(this);

	RECT rect;
	GetClientRect(hwnd, &rect);
	return mkVec2((float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
}

Inset Window::getNonClientInset() {
	auto hwnd = _getWindowHwnd(this);

	RECT winRect, clientRect;
	GetWindowRect(hwnd, &winRect);
	GetClientRect(hwnd, &clientRect);
	POINT pt{ clientRect.left, clientRect.top };
	ClientToScreen(hwnd, &pt);
	Inset ret;
	ret.left = (float)(pt.x - winRect.left);
	ret.top = (float)(pt.y - winRect.top);
	ret.right = (float)(winRect.right - (pt.x + clientRect.right - clientRect.left));
	ret.bottom = (float)(winRect.bottom - (pt.y + clientRect.bottom - clientRect.top));
	return ret;
}

void Window::moveToCenter() {
	Vec2 screenSize = Screen_get_usable_size();
	Vec2 size = getSize();
	setPos(
		(screenSize.x - size.x) / 2.0f,
		(screenSize.y - size.y) / 2.0f
	);
}

void DragCrossWindowIndicator::_start() {}
void DragCrossWindowIndicator::_end() {}
void DragCrossWindowIndicator::_dragMove() {}

void DragCrossWindowIndicator::start() {
	dragging = true;
	_start();
	requestAnimationFrame(CLOSURE([self = pinRef(this)] {
		self->onDragMove(mkVec2(0, 0));
		return !self->dragging;
	}));
}

void DragCrossWindowIndicator::end() {
	dragging = false;
	_end();
}

void DragCrossWindowIndicator::onDragMove(Vec2 clientPos) {
	_dragMove();
}
