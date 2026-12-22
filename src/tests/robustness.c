/* X11 checks for client requests, key sequences and monitor changes that crashed
 * dwm or left it with wrong state. Each fixture gets its own dwm on two monitors. */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>

/* as in config.h */
#define NTAGS 9
#define ALLTAGS ((1UL << NTAGS) - 1)

static int failures;
static Display *dpy;
static Window root;

#define CHECK(condition, ...) do { \
	if (!(condition)) { \
		fprintf(stderr, "FAIL: "); \
		fprintf(stderr, __VA_ARGS__); \
		fputc('\n', stderr); \
		failures++; \
	} \
} while (0)

/* poll for a condition for up to 2.5 s */
#define WAIT(condition) do { \
	int tries_; \
	for (tries_ = 0; tries_ < 100 && !(condition); tries_++) \
		pause_millis(25); \
} while (0)

static void
pause_millis(long millis)
{
	struct timeval delay = { millis / 1000, (millis % 1000) * 1000 };

	select(0, NULL, NULL, NULL, &delay);
}

static int
ignore_error(Display *d, XErrorEvent *e)
{
	(void)d;
	(void)e;
	return 0;
}

/* up to max 32-bit values of a property; returns how many there are */
static unsigned long
values(Window win, const char *name, unsigned long *out, unsigned long max)
{
	Atom type;
	int format;
	unsigned long n = 0, after, i;
	unsigned char *data = NULL;

	if (XGetWindowProperty(dpy, win, XInternAtom(dpy, name, False), 0, 64, False,
	    AnyPropertyType, &type, &format, &n, &after, &data) != Success || !data)
		return 0;
	if (format != 32)
		n = 0;
	for (i = 0; i < n && i < max; i++)
		out[i] = ((unsigned long *)data)[i];
	XFree(data);
	return n;
}

/* the check window is destroyed with dwm's connection */
static int
dwm_alive(void)
{
	unsigned long win;
	XWindowAttributes wa;

	XSync(dpy, False);
	return values(root, "_NET_SUPPORTING_WM_CHECK", &win, 1) == 1
	    && XGetWindowAttributes(dpy, win, &wa);
}

static int
viewable(Window win)
{
	XWindowAttributes wa;

	return XGetWindowAttributes(dpy, win, &wa) && wa.map_state == IsViewable;
}

static int
sized(Window win, int w, int h)
{
	XWindowAttributes wa;

	return XGetWindowAttributes(dpy, win, &wa) && wa.width == w && wa.height == h;
}

static Window
focused(void)
{
	Window win;
	int revert;

	XGetInputFocus(dpy, &win, &revert);
	return win;
}

static unsigned long
tagsof(Window win)
{
	unsigned long info[2] = {0};

	return values(win, "_NET_CLIENT_INFO", info, 2) == 2 ? info[0] : 0;
}

static int
listed(const Window *wins, unsigned long count)
{
	unsigned long got[8], i;

	if (values(root, "_NET_CLIENT_LIST", got, 8) != count)
		return 0;
	for (i = 0; i < count; i++)
		if (got[i] != wins[i])
			return 0;
	return 1;
}

/* Super, optionally with Shift, and a key; dwm has handled it on return */
static void
press(KeySym sym, int shift)
{
	KeyCode super = XKeysymToKeycode(dpy, XK_Super_L);
	KeyCode shiftcode = XKeysymToKeycode(dpy, XK_Shift_L);
	KeyCode key = XKeysymToKeycode(dpy, sym);

	XTestFakeKeyEvent(dpy, super, True, CurrentTime);
	if (shift)
		XTestFakeKeyEvent(dpy, shiftcode, True, CurrentTime);
	XTestFakeKeyEvent(dpy, key, True, CurrentTime);
	XTestFakeKeyEvent(dpy, key, False, CurrentTime);
	if (shift)
		XTestFakeKeyEvent(dpy, shiftcode, False, CurrentTime);
	XTestFakeKeyEvent(dpy, super, False, CurrentTime);
	XSync(dpy, False);
	pause_millis(150);
}

static Window
create(const char *name, int dialog)
{
	Window win = XCreateSimpleWindow(dpy, root, 40, 40, 300, 200, 0, 0, 0);
	Atom type = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);

	XStoreName(dpy, win, name);
	if (dialog)
		XChangeProperty(dpy, win, XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False),
		                XA_ATOM, 32, PropModeReplace, (unsigned char *)&type, 1);
	return win;
}

static void
map(Window win)
{
	XMapWindow(dpy, win);
	WAIT(viewable(win) && focused() == win);
	CHECK(viewable(win) && focused() == win, "a new window was not mapped and focused");
}

/* Hints that round, scale or truncate a size to zero must not reach the server. */
static void
check_size_hints(void)
{
	static const struct {
		const char *name;
		XSizeHints hints;
	} cases[] = {
		{ "an increment above the size", { .flags = PResizeInc, .width_inc = 10000, .height_inc = 10000 } },
		{ "a vanishing maximum aspect", { .flags = PAspect, .min_aspect = { 1, 1 }, .max_aspect = { 1, INT_MAX } } },
		{ "a huge minimum aspect", { .flags = PAspect, .min_aspect = { 1, INT_MAX }, .max_aspect = { INT_MAX, 1 } } },
		{ "a minimum size of 65536", { .flags = PMinSize, .min_width = 65536, .min_height = 65536 } },
		{ "a base size of 65536", { .flags = PBaseSize, .base_width = 65536, .base_height = 65536 } },
		{ "a base size of INT_MAX", { .flags = PBaseSize | PMinSize, .base_width = INT_MAX,
		                              .base_height = INT_MAX, .min_width = 1, .min_height = 1 } },
	};
	XSizeHints hints;
	Window win;
	size_t i;

	for (i = 0; i < sizeof cases / sizeof *cases; i++) {
		win = create(cases[i].name, 1);
		hints = cases[i].hints;
		XSetWMNormalHints(dpy, win, &hints);
		XMapWindow(dpy, win);
		WAIT(viewable(win));
		pause_millis(100);
		CHECK(dwm_alive(), "%s ended dwm", cases[i].name);
		if (failures)
			return;
		XDestroyWindow(dpy, win);
		XSync(dpy, False);
	}
}

/* A window that stops being sticky on another tag is hidden, so it loses focus. */
static void
check_sticky_release(void)
{
	Window win = create("sticky-release", 0);

	map(win);
	press(XK_s, 0);
	press(XK_2, 0);
	CHECK(focused() == win, "a sticky window lost focus on another tag");
	press(XK_s, 0);
	CHECK(focused() != win, "a window hidden by ending sticky kept the input focus");
	press(XK_j, 0);
	CHECK(dwm_alive(), "stepping through an empty tag after ending sticky ended dwm");
}

/* Selecting a monitor whose only window is sticky, with nothing selected on it. */
static void
check_sticky_monitor(void)
{
	Window win = create("sticky-monitor", 0);

	map(win);
	press(XK_s, 0);
	press(XK_Right, 1);
	press(XK_l, 0);
	CHECK(dwm_alive(), "selecting a monitor with only a sticky window ended dwm");
	if (!failures)
		CHECK(focused() == win, "the sticky window was not focused on its new monitor");
}

/* The advertised client list follows a terminal that comes back from swallowing. */
static void
check_swallow_list(void)
{
	XClassHint hint = { "st", "St" };
	Window term = create("terminal", 0), app = create("application", 0);

	XSetClassHint(dpy, term, &hint);
	map(term);
	map(app); /* the same process, so a descendant of the terminal */
	WAIT(!viewable(term) && listed(&app, 1));
	CHECK(!viewable(term) && listed(&app, 1), "the terminal was not swallowed");
	XMapWindow(dpy, term);
	XSync(dpy, False);
	pause_millis(150);
	CHECK(!viewable(term) && listed(&app, 1), "a swallowed terminal that maps itself was managed twice");
	XDestroyWindow(dpy, app);
	WAIT(viewable(term) && listed(&term, 1));
	CHECK(viewable(term), "the terminal did not come back");
	CHECK(listed(&term, 1), "_NET_CLIENT_LIST does not name the terminal that came back");
}

/* Only a scratchpad's own rule gives a window a scratchpad tag. */
static void
check_scratchpad_tags(void)
{
	Window first = create("first-tag", 0), last = create("last-tag", 0);

	map(first);
	press(XK_9, 0);
	map(last);
	press(XK_semicolon, 1);
	CHECK(tagsof(last) == 1, "moving a window on from the last tag gave it tags %#lx", tagsof(last));
	press(XK_1, 0);
	press(XK_0, 1);
	CHECK(tagsof(focused()) == ALLTAGS, "tagging a window with every tag gave it tags %#lx", tagsof(focused()));
	press(XK_l, 0);
	press(XK_0, 0);
	press(XK_h, 0);
	last = focused();
	press(XK_Right, 1);
	CHECK(tagsof(last) == ALLTAGS, "a monitor showing every tag gave a window tags %#lx", tagsof(last));
}

/* A fullscreen window covers the monitor it is on and still knows its own size. */
static void
check_fullscreen_monitor(void)
{
	Window win = create("fullscreen-monitor", 1);
	XEvent ev;

	map(win);
	press(XK_f, 0);
	CHECK(sized(win, 1000, 750), "the window did not cover the first monitor");
	press(XK_Right, 1);
	CHECK(sized(win, 800, 600), "a fullscreen window kept the size of the monitor it left");
	memset(&ev, 0, sizeof ev);
	ev.xconfigure.type = ConfigureNotify;
	ev.xconfigure.event = ev.xconfigure.window = root;
	ev.xconfigure.width = 1001; /* a changed screen size makes dwm refit fullscreen windows */
	ev.xconfigure.height = 750;
	XSendEvent(dpy, root, False, StructureNotifyMask, &ev);
	XSync(dpy, False);
	pause_millis(150);
	press(XK_l, 0);
	press(XK_f, 0);
	CHECK(sized(win, 300, 200), "leaving fullscreen did not restore the size after monitor changes");
}

/* Only a tile that shows up beside a fullscreen window ends its fullscreen. */
static void
check_fullscreen_other_tag(void)
{
	long info[2] = { 1 << 1, 0 }; /* the second tag of the first monitor */
	Window win = create("fullscreen", 0), other = create("other-tag", 0), tile = create("tile", 0);

	map(win);
	press(XK_f, 0);
	CHECK(sized(win, 1000, 750), "the window did not cover the monitor");
	XChangeProperty(dpy, other, XInternAtom(dpy, "_NET_CLIENT_INFO", False), XA_CARDINAL, 32,
	                PropModeReplace, (unsigned char *)info, 2);
	XMapWindow(dpy, other);
	WAIT(viewable(other));
	pause_millis(150);
	CHECK(tagsof(other) == 2 && sized(win, 1000, 750) && focused() == win,
	      "a window opened on another tag ended fullscreen");
	map(tile);
	CHECK(!sized(win, 1000, 750), "a tile opened beside a fullscreen window left it fullscreen");

	XClassHint hint = { "st", "St" };
	Window term = create("terminal", 0), dialog = create("fullscreen-dialog", 1);
	Window app = create("application", 0);

	XSetClassHint(dpy, term, &hint);
	press(XK_3, 0);
	map(term);
	press(XK_4, 0);
	map(dialog); /* floating, so not swallowed */
	press(XK_f, 0);
	XMapWindow(dpy, app);
	WAIT(!viewable(term));
	pause_millis(150);
	CHECK(!viewable(term) && sized(dialog, 1000, 750),
	      "a window swallowed by a terminal on another tag ended fullscreen");
}

/* Replace the monitors A (left) and B (right) that x11.sh sets up with a single one. */
static void
unplug(void)
{
	XEvent ev;

	CHECK(system("xrandr --delmonitor A && xrandr --delmonitor B"
	             " && xrandr --setmonitor ALL 1200/300x800/200+0+0 none") == 0,
	      "xrandr could not remove the monitors");
	memset(&ev, 0, sizeof ev);
	ev.xconfigure.type = ConfigureNotify;
	ev.xconfigure.event = ev.xconfigure.window = root;
	ev.xconfigure.width = 1200;
	ev.xconfigure.height = 800;
	XSendEvent(dpy, root, False, StructureNotifyMask, &ev);
	XSync(dpy, False);
	pause_millis(300);
}

/* A sticky window moves to a monitor on which nothing is selected. */
static void
check_unplug_sticky(void)
{
	Window win = create("unplug-sticky", 0);

	press(XK_l, 0);
	map(win);
	press(XK_s, 0);
	press(XK_h, 0);
	unplug();
	CHECK(dwm_alive(), "unplugging the monitor of a sticky window ended dwm");
	if (!failures)
		CHECK(focused() == win, "the sticky window was not focused on the monitor that is left");
}

/* The terminal hidden behind an application outlives its monitor, then exits. */
static void
check_unplug_swallowed(void)
{
	XClassHint hint = { "st", "St" };
	Window term = create("terminal", 0), app = create("application", 0);

	XSetClassHint(dpy, term, &hint);
	press(XK_l, 0);
	map(term);
	map(app);
	CHECK(!viewable(term), "the terminal was not swallowed");
	unplug();
	XDestroyWindow(dpy, term);
	XSync(dpy, False);
	pause_millis(150);
	CHECK(dwm_alive() && viewable(app) && listed(&app, 1),
	      "the application did not outlive its terminal after its monitor was unplugged");
}

/* Protocol messages carry the protocol and a time, and nothing from dwm's stack. */
static void
check_protocol_messages(void)
{
	Window win = create("protocol-messages", 0);
	Atom take = XInternAtom(dpy, "WM_TAKE_FOCUS", False);
	XEvent ev;
	int i, seen = 0;

	XSetWMProtocols(dpy, win, &take, 1);
	map(win);
	for (i = 0; i < 5; i++) {
		press(XK_2, 0);
		press(XK_1, 0);
	}
	while (XCheckTypedWindowEvent(dpy, win, ClientMessage, &ev)) {
		seen++;
		CHECK((Atom)ev.xclient.data.l[0] == take && !ev.xclient.data.l[2]
		      && !ev.xclient.data.l[3] && !ev.xclient.data.l[4],
		      "WM_TAKE_FOCUS carried stray data %#lx %#lx %#lx", ev.xclient.data.l[2],
		      ev.xclient.data.l[3], ev.xclient.data.l[4]);
	}
	CHECK(seen, "no WM_TAKE_FOCUS message arrived");
}

/* The st stub writes its PID and session ID to a file: a program is its own session leader. */
static void
check_spawn_session(void)
{
	const char *path = getenv("DWM_SPAWN_LOG");
	long pid = 0, sid = 0;
	FILE *fp;
	int i;
	Window ready = create("ready", 0);

	/* dwm names itself before it grabs its keys: a managed window shows that it has them */
	map(ready);
	WAIT(listed(&ready, 1));
	press(XK_Return, 0);
	for (i = 0; path && i < 100 && !sid; i++) {
		if ((fp = fopen(path, "r"))) {
			if (fscanf(fp, "%ld %ld", &pid, &sid) != 2)
				sid = 0;
			fclose(fp);
		}
		pause_millis(25);
	}
	CHECK(sid, "the terminal stub did not run");
	CHECK(pid == sid, "a program started by dwm (%ld) stayed in session %ld", pid, sid);
}

int
main(int argc, char *argv[])
{
	static const struct {
		const char *name;
		void (*check)(void);
	} fixtures[] = {
		{ "size-hints", check_size_hints },
		{ "sticky-release", check_sticky_release },
		{ "sticky-monitor", check_sticky_monitor },
		{ "swallow-list", check_swallow_list },
		{ "scratchpad-tags", check_scratchpad_tags },
		{ "fullscreen-monitor", check_fullscreen_monitor },
		{ "fullscreen-other-tag", check_fullscreen_other_tag },
		{ "protocol-messages", check_protocol_messages },
		{ "spawn-session", check_spawn_session },
		{ "unplug-sticky", check_unplug_sticky },
		{ "unplug-swallowed", check_unplug_swallowed },
	};
	size_t i;

	if (argc != 2 || !(dpy = XOpenDisplay(NULL))) {
		fputs("usage: robustness <fixture>, on an X display\n", stderr);
		return EXIT_FAILURE;
	}
	XSetErrorHandler(ignore_error);
	root = DefaultRootWindow(dpy);
	/* away from every window, so that the pointer never moves the focus */
	XTestFakeMotionEvent(dpy, -1, 998, 748, CurrentTime);
	XSync(dpy, False);
	for (i = 0; i < sizeof fixtures / sizeof *fixtures; i++)
		if (!strcmp(argv[1], fixtures[i].name)) {
			WAIT(dwm_alive());
			fixtures[i].check();
			CHECK(dwm_alive(), "dwm did not survive the %s checks", argv[1]);
			XCloseDisplay(dpy);
			return failures ? EXIT_FAILURE : EXIT_SUCCESS;
		}
	fprintf(stderr, "unknown fixture: %s\n", argv[1]);
	return EXIT_FAILURE;
}
