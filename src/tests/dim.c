/* Inactive window dimming: this client stands in for the compositor and reads
 * the shape and opacity of dwm's sheet. Needs two monitors side by side. */
#define _DEFAULT_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xinerama.h>
#include <X11/extensions/shape.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Display *dpy;
static Window root;
static pid_t dwm;

static void
die(const char *msg)
{
	fprintf(stderr, "FAIL: %s\n", msg);
	exit(EXIT_FAILURE);
}

/* the mapped sheet, or None */
static Window
sheet(void)
{
	Window d1, d2, *wins = NULL, found = None;
	unsigned int i, n;
	XWindowAttributes wa;
	XClassHint ch;

	if (!XQueryTree(dpy, root, &d1, &d2, &wins, &n))
		return None;
	for (i = 0; i < n; i++) {
		if (!XGetClassHint(dpy, wins[i], &ch))
			continue;
		if (!strcmp(ch.res_class, "dwm-dim")
		&& XGetWindowAttributes(dpy, wins[i], &wa) && wa.map_state == IsViewable)
			found = wins[i];
		XFree(ch.res_name);
		XFree(ch.res_class);
	}
	if (wins)
		XFree(wins);
	return found;
}

/* whether the centre of w is under the sheet */
static int
dimmed(Window w)
{
	Window s = sheet(), child;
	XWindowAttributes wa;
	XRectangle *r;
	int i, n, order, x, y, inside = 0;

	if (!s)
		return 0;
	XGetWindowAttributes(dpy, w, &wa);
	XTranslateCoordinates(dpy, w, root, wa.width / 2, wa.height / 2, &x, &y, &child);
	r = XShapeGetRectangles(dpy, s, ShapeBounding, &n, &order);
	for (i = 0; i < n; i++)
		inside |= x >= r[i].x && x < r[i].x + r[i].width
			&& y >= r[i].y && y < r[i].y + r[i].height;
	if (r)
		XFree(r);
	return inside;
}

static void
expect(Window a, int da, Window b, int db, Window c, int dc, const char *msg)
{
	int i;

	for (i = 0; i < 100; i++) {
		if (dimmed(a) == da && dimmed(b) == db && dimmed(c) == dc)
			return;
		usleep(20000);
	}
	die(msg);
}

static void
expect_hidden(const char *msg)
{
	int i;

	for (i = 0; i < 100 && sheet(); i++)
		usleep(20000);
	if (sheet())
		die(msg);
}

static void
reload(const char *resources)
{
	XChangeProperty(dpy, root, XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
	                (const unsigned char *)resources, strlen(resources));
	XSync(dpy, False);
	kill(dwm, SIGUSR2);
}

/* focus follows the pointer */
static void
point_at(Window w)
{
	XWarpPointer(dpy, None, w, 0, 0, 0, 0, 20, 20);
	XSync(dpy, False);
}

/* a menu or notification over the centre of the lower of a and b, stacked
 * between it and the other one, as a raised floating window leaves it */
static Window
popup(Window a, Window b, Window *under)
{
	XSetWindowAttributes swa = { .override_redirect = True };
	XWindowChanges wc = { .stack_mode = Above };
	XWindowAttributes wa;
	Window d1, d2, *wins = NULL, p, child;
	unsigned int i, n;
	int x, y;

	*under = None;
	XQueryTree(dpy, root, &d1, &d2, &wins, &n);
	for (i = 0; i < n && !*under; i++)
		if (wins[i] == a || wins[i] == b)
			*under = wins[i];
	XFree(wins);
	XGetWindowAttributes(dpy, *under, &wa);
	XTranslateCoordinates(dpy, *under, root, wa.width / 2, wa.height / 2, &x, &y, &child);
	p = XCreateWindow(dpy, root, x - 20, y - 20, 40, 40, 0, CopyFromParent,
		InputOutput, CopyFromParent, CWOverrideRedirect, &swa);
	XMapWindow(dpy, p);
	wc.sibling = *under;
	XConfigureWindow(dpy, p, CWSibling|CWStackMode, &wc);
	XSync(dpy, False);
	return p;
}

static Window
client(void)
{
	Window w = XCreateSimpleWindow(dpy, root, 0, 0, 100, 100, 0, 0, 0), focus;
	int i, revert;

	XMapWindow(dpy, w);
	for (i = 0; i < 100; i++) {
		XGetInputFocus(dpy, &focus, &revert);
		if (focus == w)
			return w;
		usleep(20000);
	}
	die("a new window did not get the focus");
	return None;
}

static void
fullscreen(Window w, int on)
{
	XEvent ev = { .xclient = { .type = ClientMessage, .window = w, .format = 32 } };

	ev.xclient.message_type = XInternAtom(dpy, "_NET_WM_STATE", False);
	ev.xclient.data.l[0] = on;
	ev.xclient.data.l[1] = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
	XSendEvent(dpy, root, False, SubstructureRedirectMask, &ev);
	XSync(dpy, False);
}

int
main(int argc, char **argv)
{
	Window cm, a, b, c, s, check, menu, under;
	Atom cmatom, type;
	XRectangle *r;
	XineramaScreenInfo *screens;
	unsigned long n, left, *opacity = NULL;
	unsigned char *data = NULL;
	int i, format, count, order;

	if (argc != 2 || (dwm = atoi(argv[1])) <= 1 || !(dpy = XOpenDisplay(NULL)))
		die("usage: dim <dwm pid>");
	if (!(screens = XineramaQueryScreens(dpy, &count)) || count != 2)
		die("the server does not have two monitors");
	XFree(screens);
	root = DefaultRootWindow(dpy);
	cmatom = XInternAtom(dpy, "_NET_WM_CM_S0", False);
	check = XInternAtom(dpy, "_NET_SUPPORTING_WM_CHECK", False);
	for (i = 0, n = 0; i < 100 && !n; i++) {
		if (XGetWindowProperty(dpy, root, check, 0, 1, False, XA_WINDOW, &type,
		                       &format, &n, &left, &data) == Success && data)
			XFree(data);
		usleep(20000);
	}
	/* c is created on the second monitor, a and b on the first */
	XWarpPointer(dpy, None, root, 0, 0, 0, 0, 900, 400);
	XSync(dpy, False);
	usleep(100000);
	c = client();
	XWarpPointer(dpy, None, root, 0, 0, 0, 0, 300, 400);
	XSync(dpy, False);
	usleep(100000);
	a = client();
	b = client();

	/* b is focused; without a compositor the sheet would be solid black */
	usleep(200000);
	if (sheet())
		die("sheet shown without a compositor");

	cm = XCreateSimpleWindow(dpy, root, 0, 0, 1, 1, 0, 0, 0);
	XSetSelectionOwner(dpy, cmatom, cm, CurrentTime);
	reload("dwm.inactivedim: 15\n");
	expect(a, 1, b, 0, c, 1, "the inactive windows of both monitors are not the dimmed ones");

	s = sheet();
	if (XGetWindowProperty(dpy, s, XInternAtom(dpy, "_NET_WM_WINDOW_OPACITY", False),
	                       0, 1, False, XA_CARDINAL, &type, &format, &n, &left,
	                       (unsigned char **)&opacity) != Success || n != 1
	|| *opacity != 0xffffffffULL * 15 / 100)
		die("wrong sheet opacity");
	XFree(opacity);
	r = XShapeGetRectangles(dpy, s, ShapeInput, &count, &order);
	if (count)
		die("the sheet takes input");
	if (r)
		XFree(r);

	point_at(a);
	expect(a, 0, b, 1, c, 1, "dimming did not follow the focus");
	point_at(c);
	expect(a, 1, b, 1, c, 0, "dimming did not follow the focus to the other monitor");

	fullscreen(a, 1);
	expect(a, 0, b, 0, c, 0, "a window made fullscreen while unfocused stayed dimmed");
	fullscreen(a, 0);
	expect(a, 1, b, 1, c, 0, "a window leaving fullscreen while unfocused was not dimmed");

	reload("dwm.inactivedim: 0\n");
	expect_hidden("0 did not turn dimming off");
	reload("dwm.inactivedim: 5\n");
	expect(a, 1, b, 1, c, 0, "dimming did not come back");
	reload("dwm.inactivedim: 5%\n");
	expect_hidden("an invalid value did not turn dimming off");
	reload("dwm.inactivedim: 5\n");
	expect(a, 1, b, 1, c, 0, "dimming did not come back");

	menu = popup(a, b, &under);
	expect(a, under != a, b, under != b, c, 0, "the sheet covers a menu");
	XUnmapWindow(dpy, menu);
	XSync(dpy, False);
	expect(a, 1, b, 1, c, 0, "the window stayed uncovered after the menu closed");

	XDestroyWindow(dpy, cm);
	XSync(dpy, False);
	expect_hidden("the sheet stayed after the compositor left");

	XCloseDisplay(dpy);
	puts("X11 inactive window dimming checks passed");
	return EXIT_SUCCESS;
}
