/* The slide between neighbouring tags. "slide model" runs dwm's own functions in this
 * process and looks at every frame; "slide <dwm pid>" presses the keys for a running dwm.
 * Both need two 600x800 monitors side by side, and stand in for the compositor. */
#include <X11/extensions/XTest.h>
#include <X11/Xlib-xcb.h>
#include <xcb/present.h>

static xcb_pixmap_t frame; /* the last one drawn */
static int frames;

/* xcb_present_pixmap() without the arguments that dwm leaves empty */
static void
present(xcb_connection_t *c, xcb_window_t win, xcb_pixmap_t pixmap, uint64_t msc)
{
	frame = pixmap;
	frames++;
	xcb_present_pixmap(c, win, pixmap, 0, None, None, 0, 0, None, None, None,
		XCB_PRESENT_OPTION_NONE, msc, 0, 0, 0, NULL);
}

#define xcb_present_pixmap(c, win, pixmap, serial, valid, update, x, y, crtc, wait, idle, options, msc, ...) \
	present(c, win, pixmap, msc)
#define main dwm_program_main
#include "../dwm.c"
#undef main

#define MW 600
#define MH 800
#define GAP (MW / 28)

static Display *client; /* the programs and the compositor */
static Window cm;

static void
fail(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	fputs("FAIL: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
	va_end(ap);
	exit(EXIT_FAILURE);
}

#define CHECK(condition, ...) do { if (!(condition)) fail(__VA_ARGS__); } while (0)

static void
compositor(int on)
{
	xcb_connection_t *c = XGetXCBConnection(client);
	Atom selection = XInternAtom(client, "_NET_WM_CM_S0", False);

	if (on) {
		cm = XCreateSimpleWindow(client, DefaultRootWindow(client), 0, 0, 1, 1, 0, 0, 0);
		XSetSelectionOwner(client, selection, cm, CurrentTime);
		xcb_composite_redirect_subwindows(c, DefaultRootWindow(client), XCB_COMPOSITE_REDIRECT_AUTOMATIC);
	} else {
		xcb_composite_unredirect_subwindows(c, DefaultRootWindow(client), XCB_COMPOSITE_REDIRECT_AUTOMATIC);
		XDestroyWindow(client, cm);
	}
	XSync(client, False);
}

static Window
create(unsigned long colour, int dialog, int x, int y, int w, int h)
{
	Window win = XCreateSimpleWindow(client, DefaultRootWindow(client), x, y, w, h, 0, 0, colour);
	Atom type = XInternAtom(client, "_NET_WM_WINDOW_TYPE_DIALOG", False);

	if (dialog)
		XChangeProperty(client, win, XInternAtom(client, "_NET_WM_WINDOW_TYPE", False),
			XA_ATOM, 32, PropModeReplace, (unsigned char *)&type, 1);
	return win;
}

/* model: what run() does until it would sleep */
static void
turn(void)
{
	XEvent ev;

	XSync(dpy, False);
	while (XPending(dpy)) {
		XNextEvent(dpy, &ev);
		if (handler[ev.type])
			handler[ev.type](&ev);
	}
	if (!sliderun() && dimdirty && !slide.mon)
		updatedim();
}

static void
settle(void)
{
	long long end = nowms() + 100;

	while (nowms() < end) {
		turn();
		usleep(2000);
	}
}

static Client *
manageclient(Window win)
{
	long long end = nowms() + 5000;
	Client *c;

	XMapWindow(client, win);
	XSync(client, False);
	while (!(c = wintoclient(win)) && nowms() < end)
		turn();
	CHECK(c, "a window was not managed");
	settle();
	return c;
}

static unsigned long
pixel(Drawable d, int x, int y)
{
	XImage *im = XGetImage(dpy, d, x, y, 1, 1, AllPlanes, ZPixmap);
	unsigned long p = XGetPixel(im, 0, 0) & 0xffffff;

	XDestroyImage(im);
	return p;
}

/* the macOS recurrence, one step for each 60 Hz frame */
static void
check_movement(void)
{
	double x = 0, v = 0;
	int i;

	slide.target = 1;
	for (i = 1; i <= 60; i++) {
		v = 2 * (1 - x) + .695 * v;
		x += v / 60;
		slidemove(i * 50000 / 3);
		if (i % 3 == 0) /* whole milliseconds */
			CHECK(fabs(slide.x - x) < .0001, "frame %d is at %f, on macOS at %f", i, slide.x, x);
		CHECK(i < 26 || fabs(slide.x - 1) < .01, "the slide has not arrived after %d frames", i);
	}
	slidemove(100000000);
	CHECK(slide.t >= 100000000 && slide.t < 100001000, "a pause was not skipped");
	memset(&slide, 0, sizeof slide);
}

/* Slide by one tag and look at every frame. The windows have the colours left and right
 * and lie over the middle of the monitor. */
static void
watch(int by, unsigned long left, unsigned long right, unsigned long still, unsigned long menu)
{
	Arg a = { .i = by };
	int from = ffs(selmon->tagset[selmon->seltags]) - 1, low = MIN(from, from + by);
	int off, last = by > 0 ? 0 : MW + GAP, seen = 0, x, y;
	unsigned long p;
	XImage *bar = XGetImage(dpy, root, selmon->mx, 0, MW, bh, AllPlanes, ZPixmap), *now;
	XImage *end = NULL, *desktop;

	frames = 0;
	slideview(&a);
	CHECK(slide.mon == selmon, "no slide started");
	CHECK(selmon->tagset[selmon->seltags] == 1u << (from + by), "the tag did not change at once");
	for (turn(); slide.mon; turn()) {
		if (frames == seen) {
			usleep(500);
			continue;
		}
		seen = frames;
		off = lround((slide.x - low) * (MW + GAP));
		CHECK(by > 0 ? off >= last : off <= last, "frame %d moved back", frames);
		last = off;
		x = by > 0 ? off : MW + GAP - off; /* the way it has gone */
		if (x < MW) { /* the old bar goes with the old tag */
			now = XGetImage(dpy, frame, by > 0 ? 0 : x, 0, MW - x, bh, AllPlanes, ZPixmap);
			for (y = 0; y < (MW - x) * bh; y++)
				CHECK(XGetPixel(now, y % (MW - x), y / (MW - x)) == XGetPixel(bar, y % (MW - x) + (by > 0 ? x : 0), y / (MW - x)),
					"frame %d has another bar on the old tag", frames);
			XDestroyImage(now);
		}
		if (off > 1 && off < MW / 2) {
			p = pixel(frame, MW / 2 - off, 400);
			CHECK(p == left, "frame %d shows %06lx for the left tag", frames, p);
		}
		if (off > MW / 2 + GAP && off < MW + GAP) {
			p = pixel(frame, MW / 2 - off + MW + GAP, 400);
			CHECK(p == right, "frame %d shows %06lx for the right tag", frames, p);
		}
		if (off > 0 && off < MW) {
			CHECK(!pixel(frame, MW - off, 700) && !pixel(frame, MIN(MW - off + GAP, MW) - 1, 700),
				"frame %d lacks the gap", frames);
			CHECK(pixel(frame, MW - off - 1, 700) && (off <= GAP || pixel(frame, MW - off + GAP, 700)),
				"frame %d has a gap that is too wide", frames);
		}
		CHECK(pixel(frame, 40, 600) == still, "frame %d moved the sticky window", frames);
		CHECK(!menu || pixel(root, 540, 100) == menu, "frame %d covers the menu", frames);
		if (slide.x == slide.target)
			end = XGetImage(dpy, frame, 0, 0, MW, MH, AllPlanes, ZPixmap);
	}
	CHECK(frames > 3, "only %d frames were drawn", frames);
	CHECK(end, "the slide ended before its last frame");
	XSync(dpy, False);
	desktop = XGetImage(dpy, root, selmon->mx, selmon->my, MW, MH, AllPlanes, ZPixmap);
	for (y = 0; y < MH; y++)
		for (x = 0; x < MW; x++) {
			if (menu && x >= 520 && y >= 80 && x < 560 && y < 120)
				continue; /* the menu is not on the sheet */
			p = XGetPixel(end, x, y) & 0xffffff;
			CHECK(p == (XGetPixel(desktop, x, y) & 0xffffff),
				"the last frame has %06lx at %d,%d and the desktop %06lx",
				p, x, y, XGetPixel(desktop, x, y) & 0xffffff);
		}
	XDestroyImage(bar);
	XDestroyImage(end);
	XDestroyImage(desktop);
}

static unsigned int
shown(void)
{
	return selmon->tagset[selmon->seltags];
}

static int
model(void)
{
	XSetWindowAttributes swa = { .override_redirect = True, .background_pixel = 0xffff00 };
	XEvent press = { .xkey = { .type = KeyPress, .state = ControlMask|Mod1Mask } }, release;
	Arg left = { .i = -1 }, right = { .i = +1 }, a;
	XRectangle half = { 0, 0, 60, 60 };
	Client *c, *other;
	Window menu;
	Pixmap wall;
	Atom type = XInternAtom(client, "_XROOTPMAP_ID", False);
	GC gc;
	int i;

	check_movement();

	/* the wallpaper differs at every point */
	wall = XCreatePixmap(client, DefaultRootWindow(client), 2 * MW, MH, DefaultDepth(client, 0));
	gc = XCreateGC(client, wall, 0, NULL);
	for (i = 0; i < 2 * MW; i++) {
		XSetForeground(client, gc, 0x400040 + ((i * 7 & 0xff) << 8));
		XDrawLine(client, wall, gc, i, 0, i, MH);
	}
	XSetWindowBackgroundPixmap(client, DefaultRootWindow(client), wall);
	XClearWindow(client, DefaultRootWindow(client));
	XChangeProperty(client, DefaultRootWindow(client), type, XA_PIXMAP, 32, PropModeReplace,
		(unsigned char *)&wall, 1);

	XChangeProperty(client, DefaultRootWindow(client), XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
		(const unsigned char *)"dwm.showsysmon: 0\ndwm.inactivedim: 0\n", 37);
	XWarpPointer(client, None, DefaultRootWindow(client), 0, 0, 0, 0, MW - 2, MH - 2);
	XSync(client, False);
	if (!(dpy = XOpenDisplay(NULL)) || !(xcon = XGetXCBConnection(dpy)))
		fail("cannot open the display");
	checkotherwm();
	XrmInitialize();
	load_xresources();
	setup();
	CHECK(mons->next && !mons->next->next && selmon->mw == MW, "the server does not have the two monitors");

	/* tag 1: red dialog, tag 2: a green tile, tag 3: empty; a blue sticky dialog on all */
	manageclient(create(0xff0000, 1, 200, 300, 200, 200));
	c = manageclient(create(0x0000ff, 1, 20, 580, 60, 60));
	XShapeCombineRectangles(client, c->win, ShapeBounding, 0, 0, &half, 1, ShapeSet, Unsorted);
	resize(c, 20, 580, 60, 60, 0); /* dwm centres a new dialog */
	c->issticky = 1;
	a.ui = 1 << 1;
	view(&a);
	manageclient(create(0x00ff00, 0, 0, 0, 100, 100));
	a.ui = 1 << 0;
	view(&a);
	settle();

	/* without a compositor there are no pictures: a plain switch */
	slideview(&right);
	CHECK(!slide.mon && shown() == 1 << 1, "a slide started without a compositor");
	slideview(&left);
	CHECK(!slide.mon && shown() == 1 << 0, "Left did not go to the first tag");
	compositor(1);
	settle();

	slideview(&left);
	CHECK(!slide.mon && shown() == 1 << 0, "Left on the first tag did something");
	a.ui = 1 << (LENGTH(tags) - 1);
	view(&a);
	slideview(&right);
	CHECK(!slide.mon && shown() == a.ui, "Right on the last tag did something");
	a.ui = 1 << 0;
	view(&a);
	settle();

	watch(+1, 0xff0000, 0x00ff00, 0x0000ff, 0);
	settle();
	watch(-1, 0xff0000, 0x00ff00, 0x0000ff, 0);
	settle();
	menu = XCreateWindow(client, DefaultRootWindow(client), 520, 80, 40, 40, 0, CopyFromParent,
		InputOutput, CopyFromParent, CWOverrideRedirect|CWBackPixel, &swa);
	XMapRaised(client, menu);
	XSync(client, False);
	settle();
	watch(+1, 0xff0000, 0x00ff00, 0x0000ff, 0xffff00);
	XDestroyWindow(client, menu);
	XSync(client, False);
	settle();

	/* a tile that is not focused is as dark in the last frame as under the sheet */
	inactivedim = 50;
	focus(c);
	a.ui = 1 << 0;
	view(&a);
	settle();
	slideview(&right);
	for (i = -1; slide.mon;) {
		turn();
		if (slide.mon && slide.x == slide.target)
			i = pixel(frame, 300, 400);
	}
	CHECK(i >= 0x007d00 && i <= 0x008200 && !(i & 0xff00ff), "an inactive window has the colour %06x", i);
	inactivedim = 0;
	settle();

	/* a second press goes on or turns round on the same sheet, a held key waits */
	a.ui = 1 << 0;
	view(&a);
	settle();
	slideview(&right);
	menu = slide.win;
	turn();
	slideview(&right);
	CHECK(slide.win == menu && slide.target == 2 && shown() == 1 << 2, "a second press did not go on");
	slideview(&left);
	CHECK(slide.win == menu && slide.target == 1 && shown() == 1 << 1, "a press back did not turn round");
	press.xkey.display = dpy;
	press.xkey.keycode = XKeysymToKeycode(dpy, XK_Right);
	press.xkey.time = 5000;
	release = press;
	keyrelease(&release);
	keypress(&press);
	CHECK(slide.target == 1 && shown() == 1 << 1, "a held key did not wait for the slide");
	press.xkey.time += 100;
	keypress(&press);
	CHECK(slide.target == 2 && shown() == 1 << 2, "a separate press was taken for a held key");

	/* anything else that changes the tags shows at once */
	a.ui = 1 << 4;
	view(&a);
	CHECK(!slide.mon && !slide.win, "another view did not end the slide");
	settle();
	slideview(&left);
	turn();
	a.ui = 1 << 0;
	toggleview(&a);
	CHECK(!slide.mon && !slide.win, "a toggled tag did not end the slide");
	a.ui = 1 << 4;
	view(&a);
	settle();

	/* a sheet that gets no frames goes */
	slideview(&left);
	turn();
	slide.waiting = 1;
	slide.frame -= SLIDESTALL + 1;
	CHECK(slide.mon, "no slide to stall");
	turn();
	CHECK(!slide.mon, "the sheet stayed without frames");
	settle();
	slideview(&left);
	slide.key -= SLIDEMAX + 1;
	turn();
	CHECK(!slide.mon, "the sheet stayed for ever");

	/* the other monitor stands still */
	other = c;
	other->issticky = 0;
	focusmon(&right);
	CHECK(selmon == mons->next, "the second monitor was not selected");
	slideview(&right);
	CHECK(slide.mon == mons->next && shown() == 1 << 1 && mons->tagset[mons->seltags] == 1 << 2,
		"the slide is not on the selected monitor only");
	settle();
	cleanup();
	XSync(dpy, False);
	CHECK(!slide.mon, "the sheet stayed after dwm ended");
	XCloseDisplay(dpy);
	puts("X11 slide frame checks passed");
	return EXIT_SUCCESS;
}

/* below, dwm is another process and dpy is this program's connection */
static Window sheet; /* the mapped sheet */
static int sheets;   /* how many there have been */

static void
events(void)
{
	XClassHint ch;
	XEvent ev;

	XSync(dpy, False);
	while (XPending(dpy)) {
		XNextEvent(dpy, &ev);
		if (ev.type == MapNotify && XGetClassHint(dpy, ev.xmap.window, &ch)) {
			if (!strcmp(ch.res_class, "dwm-slide")) {
				sheet = ev.xmap.window;
				sheets++;
			}
			XFree(ch.res_name);
			XFree(ch.res_class);
		} else if (ev.type == DestroyNotify && ev.xdestroywindow.window == sheet)
			sheet = None;
	}
}

#define WAIT(condition) do { \
	long long end_ = nowms() + 5000; \
	for (events(); !(condition) && nowms() < end_; events()) \
		usleep(1000); \
	CHECK(condition, "line %d: %s (tag %d)", __LINE__, #condition, tagshown(wins)); \
} while (0)

static void
key(KeySym sym, int down)
{
	XTestFakeKeyEvent(dpy, XKeysymToKeycode(dpy, sym), down, CurrentTime);
	XSync(dpy, False);
}

static void
slidekey(KeySym sym)
{
	usleep(30000); /* a press right after the release is a held key */
	key(XK_Control_L, 1);
	key(XK_Alt_L, 1);
	key(sym, 1);
	key(sym, 0);
	key(XK_Alt_L, 0);
	key(XK_Control_L, 0);
}

/* the tag on the screen: every tag has one window, and the hidden ones are off the screen */
static int
tagshown(Window *wins)
{
	XWindowAttributes wa;
	int i, found = -1;

	for (i = 0; i < (int)LENGTH(tags); i++)
		if (XGetWindowAttributes(dpy, wins[i], &wa) && wa.map_state == IsViewable && wa.x >= 0)
			found = found < 0 ? i + 1 : 0;
	return found;
}

static int
keys_on(pid_t dwm)
{
	Window wins[LENGTH(tags)];
	long info[2] = { 0, 0 };
	int i;

	dpy = client;
	root = DefaultRootWindow(dpy);
	XSetErrorHandler(xerrordummy);
	XSelectInput(dpy, root, SubstructureNotifyMask);
	for (i = 0; i < (int)LENGTH(tags); i++) {
		wins[i] = create(0x204060, 0, 0, 0, 100, 100);
		info[0] = 1 << i;
		XChangeProperty(dpy, wins[i], XInternAtom(dpy, "_NET_CLIENT_INFO", False), XA_CARDINAL, 32,
			PropModeReplace, (unsigned char *)info, 2);
		XMapWindow(dpy, wins[i]);
	}
	WAIT(tagshown(wins) == 1);
	/* into the first monitor: dwm selects it only when it saw the pointer in the other one */
	XTestFakeMotionEvent(dpy, -1, MW + 10, MH - 2, CurrentTime);
	XTestFakeMotionEvent(dpy, -1, MW - 2, MH - 2, CurrentTime);
	/* on the first key of a new keyboard dwm grabs its keys again and can miss the next one */
	key(XK_Shift_L, 1);
	key(XK_Shift_L, 0);
	usleep(300000);

	slidekey(XK_Right);
	WAIT(tagshown(wins) == 2);
	slidekey(XK_Left);
	WAIT(tagshown(wins) == 1);
	CHECK(!sheets, "a sheet was shown without a compositor");

	compositor(1);
	slidekey(XK_Left);
	usleep(200000);
	events();
	CHECK(!sheets && tagshown(wins) == 1, "Left on the first tag did something");
	slidekey(XK_Right);
	WAIT(sheet);
	WAIT(tagshown(wins) == 2);
	slidekey(XK_Right);
	WAIT(tagshown(wins) == 3);
	WAIT(!sheet);
	CHECK(sheets == 1, "a second press took %d sheets", sheets);

	/* the server repeats a held key 25 times a second */
	key(XK_Control_L, 1);
	key(XK_Alt_L, 1);
	key(XK_Right, 1);
	usleep(1400000);
	key(XK_Right, 0);
	key(XK_Alt_L, 0);
	key(XK_Control_L, 0);
	WAIT(!sheet);
	i = tagshown(wins);
	CHECK(i > 4 && i < 8, "a held key went from tag 3 to tag %d", i);

	/* the sheet never outlives what it is made of */
	slidekey(XK_Left);
	WAIT(sheet);
	compositor(0);
	WAIT(!sheet);
	compositor(1);
	slidekey(XK_Left);
	WAIT(sheet);
	CHECK(!system("xrandr --delmonitor B"), "xrandr failed");
	WAIT(!sheet);
	WAIT(tagshown(wins) == i - 2);
	CHECK(!kill(dwm, 0), "dwm ended");

	slidekey(XK_Left);
	WAIT(sheet); /* the caller ends dwm during this slide */
	XCloseDisplay(dpy);
	puts("X11 slide key checks passed");
	return EXIT_SUCCESS;
}

int
main(int argc, char *argv[])
{
	if (argc != 2 || !(client = XOpenDisplay(NULL)))
		fail("usage: slide model|<dwm pid>, on an X display");
	return strcmp(argv[1], "model") ? keys_on(atoi(argv[1])) : model();
}
