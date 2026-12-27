// Just enough of Windows to run the plugin against a simulated Radiant on another system. Never used in the real build.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <chrono>
#include <strings.h>
#include <unistd.h>
#define CALLBACK
#define __fastcall
#define TRUE 1
#define FALSE 0
typedef void* HWND; typedef unsigned UINT; typedef uintptr_t WPARAM, UINT_PTR, DWORD_PTR; typedef intptr_t LPARAM, LRESULT; typedef unsigned long long ULONGLONG; typedef unsigned DWORD;
struct POINT { long x, y; }; union LARGE_INTEGER { long long QuadPart; };
typedef LRESULT (*SUBCLASSPROC)(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
enum { WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_MOUSEMOVE = 0x200, WM_CAPTURECHANGED = 0x215, WM_CANCELMODE = 0x1F, WM_KILLFOCUS = 8, WM_NCDESTROY = 0x82, MK_SHIFT = 4, VK_MENU = 0x12, VK_LBUTTON = 1, VK_RBUTTON = 2, VK_MBUTTON = 4, CP_UTF8 = 65001, MOVEFILE_REPLACE_EXISTING = 1 };
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define GET_X_LPARAM(l) ((int)(short)((l) & 0xFFFF))
#define GET_Y_LPARAM(l) ((int)(short)(((l) >> 16) & 0xFFFF))
namespace win { inline ULONGLONG clock = 1000; inline bool lmb = false, alt = false; inline POINT cursor{ 0, 0 }; inline SUBCLASSPROC proc = nullptr; inline HWND cam = (HWND)0x77, cap = nullptr; inline std::string N(const wchar_t* w) { std::string s; while (*w) s += (char)*w++; return s; } inline std::wstring pick; }
inline ULONGLONG GetTickCount64() { return win::clock; }
inline int QueryPerformanceFrequency(LARGE_INTEGER* l) { l->QuadPart = 1000000000; return 1; }
inline int QueryPerformanceCounter(LARGE_INTEGER* l) { l->QuadPart = std::chrono::steady_clock::now().time_since_epoch().count(); return 1; }
inline short GetKeyState(int k) { return (k == VK_LBUTTON ? win::lmb : k == VK_RBUTTON || k == VK_MBUTTON ? false : win::alt) ? (short)0x8000 : 0; }
inline int GetCursorPos(POINT* p) { *p = win::cursor; return 1; } inline int ScreenToClient(HWND, POINT*) { return 1; } inline HWND WindowFromPoint(POINT) { return win::cam; } inline int IsChild(HWND, HWND) { return 0; } inline int IsWindow(HWND) { return 1; }
inline HWND GetCapture() { return win::cap; } inline void SetCapture(HWND h) { win::cap = h; } inline void ReleaseCapture() { HWND h = win::cap; win::cap = nullptr; if (win::proc) win::proc(h, WM_CAPTURECHANGED, 0, 0, 0, 0); }
inline int SetWindowSubclass(HWND, SUBCLASSPROC p, UINT_PTR, DWORD_PTR) { win::proc = p; return 1; } inline int RemoveWindowSubclass(HWND, SUBCLASSPROC, UINT_PTR) { win::proc = nullptr; return 1; } inline LRESULT DefSubclassProc(HWND, UINT, WPARAM, LPARAM) { return 999; }
inline FILE* _wfopen(const wchar_t* p, const wchar_t* m) { return fopen(win::N(p).c_str(), win::N(m).c_str()); } inline int DeleteFileW(const wchar_t* p) { return remove(win::N(p).c_str()) == 0; } inline int MoveFileExW(const wchar_t* a, const wchar_t* b, int) { return rename(win::N(a).c_str(), win::N(b).c_str()) == 0; }
inline DWORD GetFileAttributesW(const wchar_t* p) { return access(win::N(p).c_str(), F_OK) ? INVALID_FILE_ATTRIBUTES : 0; }
inline int CopyFileW(const wchar_t* a, const wchar_t* b, int) { return !system(("cp '" + win::N(a) + "' '" + win::N(b) + "'").c_str()); }
inline int MultiByteToWideChar(int, int, const char* s, int, wchar_t* o, int) { int n = (int)strlen(s) + 1; if (o) for (int i = 0; i < n; ++i) o[i] = (unsigned char)s[i]; return n; }
inline int WideCharToMultiByte(int, int, const wchar_t* s, int, char* o, int, const char*, int*) { int n = (int)wcslen(s) + 1; if (o) for (int i = 0; i < n; ++i) o[i] = (char)s[i]; return n; }
struct OPENFILENAMEW { int lStructSize; HWND hwndOwner; const wchar_t* lpstrFilter; wchar_t* lpstrFile; int nMaxFile; const wchar_t* lpstrTitle; int Flags; }; enum { OFN_FILEMUSTEXIST = 1, OFN_NOCHANGEDIR = 2, OFN_HIDEREADONLY = 4 };
inline int GetOpenFileNameW(OPENFILENAMEW* o) { wcscpy(o->lpstrFile, win::pick.c_str()); return !win::pick.empty(); }
struct RECT { long left, top, right, bottom; }; struct MONITORINFO { DWORD cbSize; RECT rcMonitor, rcWork; DWORD f; }; typedef void* HMONITOR; struct INITCOMMONCONTROLSEX { DWORD a, b; };
enum { WS_EX_TOPMOST = 8, MONITOR_DEFAULTTONEAREST = 2 };
#define WS_POPUP 0x80000000u
#define RGB(r, g, b) ((r) | (g) << 8 | (b) << 16)
#define LOWORD(d) ((d) & 0xFFFF)
#define HIWORD(d) ((d) >> 16 & 0xFFFF)
#define MAKELPARAM(a, b) ((LPARAM)(((a) & 0xFFFF) | ((b) & 0xFFFF) << 16))
namespace win { inline std::string tip; inline bool tipOn = false; inline int tipX = 0, tipY = 0; }
typedef void *HINSTANCE, *HMODULE, *HDC, *HFONT, *HBRUSH, *HGDIOBJ; typedef const wchar_t* LPCWSTR; typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
enum { WM_NCHITTEST = 0x84, WM_MOUSEACTIVATE = 0x21, WM_ERASEBKGND = 0x14, WM_PAINT = 15, HTTRANSPARENT = -1, MA_NOACTIVATE = 3, TRANSPARENT = 1, DT_LEFT = 0, DT_WORDBREAK = 16, DT_NOPREFIX = 0x800, DT_CALCRECT = 0x400, SW_HIDE = 0, CS_DROPSHADOW = 0x20000, GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS = 4, GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT = 2, SPI_GETNONCLIENTMETRICS = 0x29, WS_EX_TOOLWINDOW = 0x80, WS_EX_NOACTIVATE = 0x8000000, SWP_NOACTIVATE = 16, SWP_SHOWWINDOW = 64 };
#define HWND_TOPMOST ((HWND)(intptr_t)-1)
struct PAINTSTRUCT { int x; }; struct LOGFONTW { int x; }; struct NONCLIENTMETRICSW { UINT cbSize; LOGFONTW lfMessageFont; }; struct WNDCLASSEXW { UINT cbSize, style; WNDPROC lpfnWndProc; HINSTANCE hInstance; LPCWSTR lpszClassName; };
namespace win { inline WNDPROC tipProc = nullptr; inline int objects = 0, dcs = 0; inline std::string painted; inline HWND tipWnd = nullptr; }
inline LRESULT DefWindowProcW(HWND, UINT, WPARAM, LPARAM) { return 77; } inline HDC BeginPaint(HWND, PAINTSTRUCT*) { ++win::dcs; return (HDC)1; } inline int EndPaint(HWND, PAINTSTRUCT*) { --win::dcs; return 1; } inline HDC GetDC(HWND) { ++win::dcs; return (HDC)1; } inline int ReleaseDC(HWND, HDC) { --win::dcs; return 1; }
inline int GetClientRect(HWND, RECT* r) { *r = { 0, 0, 314, 74 }; return 1; } inline HBRUSH CreateSolidBrush(unsigned) { ++win::objects; return (HBRUSH)2; } inline int DeleteObject(HGDIOBJ) { --win::objects; return 1; } inline int FillRect(HDC, RECT*, HBRUSH) { return 1; } inline int FrameRect(HDC, RECT*, HBRUSH) { return 1; } inline HGDIOBJ SelectObject(HDC, HGDIOBJ) { return (HGDIOBJ)3; }
inline int SetBkMode(HDC, int) { return 1; } inline unsigned SetTextColor(HDC, unsigned) { return 0; } inline int InflateRect(RECT* r, int x, int y) { r->left -= x; r->right += x; r->top -= y; r->bottom += y; return 1; } inline int DrawTextW(HDC, const wchar_t* t, int, RECT* r, UINT f) { if (f & DT_CALCRECT) { r->right = 300; r->bottom = 60; win::tip = win::N(t); } else win::painted = win::N(t); return 60; }
inline int ShowWindow(HWND, int s) { win::tipOn = s != 0; return 1; } inline int SetWindowPos(HWND, HWND, int x, int y, int, int, UINT) { win::tipX = x; win::tipY = y; win::tipOn = true; return 1; } inline int InvalidateRect(HWND h, const RECT*, int) { win::tipProc(h, WM_PAINT, 0, 0); return 1; }
inline int GetModuleHandleExW(DWORD, LPCWSTR, HMODULE* m) { *m = (HMODULE)0x44; return 1; } inline int RegisterClassExW(const WNDCLASSEXW* k) { win::tipProc = k->lpfnWndProc; return 1; } inline int UnregisterClassW(LPCWSTR, HINSTANCE) { win::tipProc = nullptr; return 1; } inline int SystemParametersInfoW(UINT, UINT, void*, UINT) { return 1; } inline HFONT CreateFontIndirectW(const LOGFONTW*) { ++win::objects; return (HFONT)4; }
inline HWND CreateWindowExW(DWORD, const wchar_t*, const wchar_t*, DWORD, int, int, int, int, HWND, void*, HINSTANCE, void*) { return win::tipWnd = (HWND)0x99; } inline int DestroyWindow(HWND) { win::tipOn = false; win::tipWnd = nullptr; return 1; }
inline HMONITOR MonitorFromPoint(POINT, int) { return nullptr; } inline int GetMonitorInfoW(HMONITOR, MONITORINFO* m) { m->rcWork = { 0, 0, 1920, 1040 }; return 1; }
#include <dirent.h>
#include <vector>
typedef void* HANDLE; struct WIN32_FIND_DATAW { wchar_t cFileName[260]; }; struct FakeFind { std::vector<std::string> n; size_t at = 0; };
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
inline int FindNextFileW(HANDLE h, WIN32_FIND_DATAW* d) { auto* f = (FakeFind*)h; if (f->at >= f->n.size()) return 0; const std::string& s = f->n[f->at++]; size_t i = 0; for (; i < s.size(); ++i) d->cFileName[i] = (unsigned char)s[i]; d->cFileName[i] = 0; return 1; } inline int FindClose(HANDLE h) { delete (FakeFind*)h; return 1; } inline int CreateDirectoryW(const wchar_t*, void*) { return 1; }
inline HANDLE FindFirstFileW(const wchar_t* p, WIN32_FIND_DATAW* d) { std::string s = win::N(p); size_t sl = s.rfind('/'), st = s.find('*'); std::string pre = s.substr(sl + 1, st - sl - 1), end = s.substr(st + 1); auto* f = new FakeFind; if (DIR* q = opendir(s.substr(0, sl).c_str())) { while (dirent* e = readdir(q)) { std::string n = e->d_name; if (n.size() > pre.size() + end.size() && n.compare(0, pre.size(), pre) == 0 && n.compare(n.size() - end.size(), end.size(), end) == 0) f->n.push_back(n.substr(pre.size())); } closedir(q); } if (!FindNextFileW(f, d)) { delete f; return INVALID_HANDLE_VALUE; } return f; }
#define _stricmp strcasecmp
#define _vsnwprintf vswprintf
