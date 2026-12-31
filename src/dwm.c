/* See LICENSE file for copyright and license details.
 *
 * dynamic window manager is designed like any other X client as well. It is
 * driven through handling X events. In contrast to other X clients, a window
 * manager selects for SubstructureRedirectMask on the root window, to receive
 * events about window (dis-)appearance. Only one X connection at a time is
 * allowed to select for this event mask.
 *
 * The event handlers of dwm are organized in an array which is accessed
 * whenever a new event has been fetched. This allows event dispatching
 * in O(1) time.
 *
 * Each child of the root window is called a client, except windows which have
 * set the override_redirect flag. Clients are organized in a linked client
 * list on each monitor, the focus history is remembered through a stack list
 * on each monitor. Each client contains a bit array to indicate the tags of a
 * client.
 *
 * Keys and tagging rules are organized as arrays and defined in config.h.
 *
 * To understand everything else, start reading main().
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* POSIX_SPAWN_SETSID */
#endif
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <locale.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xproto.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <X11/extensions/XInput2.h>
#ifdef XINERAMA
#include <X11/extensions/Xinerama.h>
#endif /* XINERAMA */
#include <X11/Xft/Xft.h>
#include <X11/extensions/Xrender.h>
#include <X11/Xlib-xcb.h>
#include <xcb/composite.h>
#include <xcb/present.h>
#include <xcb/res.h>
#include <xcb/xcbext.h>

#include "drw.h"
#include "borderwidth.h"
#include "selborder.h"
#include "sigusr2.h"
#include "sysmon.h"
#include "util.h"

/* macros */
#define BUTTONMASK              (ButtonPressMask|ButtonReleaseMask)
#define CLEANMASK(mask)         (mask & ~(numlockmask|LockMask) & (ShiftMask|ControlMask|Mod1Mask|Mod2Mask|Mod3Mask|Mod4Mask|Mod5Mask))
#define GETINC(X)               ((X) - 2000)
#define INC(X)                  ((X) + 2000)
#define INTERSECT(x,y,w,h,m)    (MAX(0, MIN((x)+(w),(m)->wx+(m)->ww) - MAX((x),(m)->wx)) \
                               * MAX(0, MIN((y)+(h),(m)->wy+(m)->wh) - MAX((y),(m)->wy)))
#define ISINC(X)                ((X) > 1000 && (X) < 3000)
#define ISVISIBLE(C)            ((C->tags & C->mon->tagset[C->mon->seltags]) || C->issticky)
#define PREVSEL                 3000
#define MOUSEMASK               (BUTTONMASK|PointerMotionMask)
#define MOD(N,M)                ((N)%(M) < 0 ? (N)%(M) + (M) : (N)%(M))
#define WIDTH(X)                ((X)->w + 2 * (X)->bw)
#define HEIGHT(X)               ((X)->h + 2 * (X)->bw)
#define NUMTAGS			(LENGTH(tags) + LENGTH(scratchpads))
#define TAGMASK			((1 << NUMTAGS) - 1)
#define SPTAG(i)		((1 << LENGTH(tags)) << (i))
#define SPTAGMASK		(((1 << LENGTH(scratchpads))-1) << LENGTH(tags))
#define TEXTW(X)                (drw_fontset_getwidth(drw, (X)) + lrpad)
#define SYSMONBARW              MAX(1, sysmongraph / SYSMON_HIST) /* px of a usage graph bar */
#define SYSMONGAP               "  " /* as wide as the gap before a usage graph */
#define TRUNC(X,A,B)            (MAX((A), MIN((X), (B))))

/* enums */
enum { CurNormal, CurResize, CurMove, CurLast }; /* cursor */
enum { SchemeNorm, SchemeInv, SchemeSel, SchemeStatus, SchemeSwitcher }; /* color schemes */
enum { NetSupported, NetWMName, NetWMState, NetWMCheck,
       NetWMFullscreen, NetActiveWindow, NetWMWindowType,
       NetWMWindowTypeDialog, NetClientList, NetClientInfo, NetLast }; /* EWMH atoms */
enum { WMProtocols, WMDelete, WMState, WMTakeFocus, WMLast }; /* default atoms */
enum { ClkTagBar, ClkLtSymbol, ClkStatusText, ClkWinTitle,
       ClkClientWin, ClkRootWin, ClkLast }; /* clicks */

typedef union {
	int i;
	unsigned int ui;
	float f;
	const void *v;
} Arg;

typedef struct {
	unsigned int click;
	unsigned int mask;
	unsigned int button;
	void (*func)(const Arg *arg);
	const Arg arg;
} Button;

typedef struct Monitor Monitor;
typedef struct Client Client;
struct Client {
	char name[256];
	float mina, maxa;
	int x, y, w, h;
	int oldx, oldy, oldw, oldh;
	int basew, baseh, incw, inch, maxw, maxh, minw, minh, hintsvalid;
	int bw, oldbw;
	unsigned int tags;
	int isfixed, isfloating, isurgent, neverfocus, oldstate, isfullscreen, isterminal, noswallow, issticky;
	pid_t pid;
	Client *next;
	Client *snext;
	Client *swallowing;
	Monitor *mon;
	Window win;
};

typedef struct {
	unsigned int mod;
	KeySym keysym;
	void (*func)(const Arg *);
	const Arg arg;
} Key;

typedef struct {
	const char *symbol;
	void (*arrange)(Monitor *);
} Layout;

typedef struct Pertag Pertag;
struct Monitor {
	char ltsymbol[16];
	float mfact;
	int nmaster;
	int num;
	int by;               /* bar geometry */
	int mx, my, mw, mh;   /* screen size */
	int wx, wy, ww, wh;   /* window area  */
	int px, py;           /* pointer when focusmon() last left it */
	int gappih;           /* horizontal gap between windows */
	int gappiv;           /* vertical gap between windows */
	int gappoh;           /* horizontal outer gaps */
	int gappov;           /* vertical outer gaps */
	unsigned int seltags;
	unsigned int sellt;
	unsigned int tagset[2];
	int showbar;
	int topbar;
	Client *clients;
	Client *sel;
	Client *stack;
	Monitor *next;
	Window barwin;
	const Layout *lt[2];
	Pertag *pertag;
};

typedef struct {
	const char *class;
	const char *instance;
	const char *title;
	unsigned int tags;
	int isfloating;
	int isterminal;
	int noswallow;
	int monitor;
} Rule;

/* Xresources preferences */
enum resource_type {
	STRING = 0,
	INTEGER = 1,
	FLOAT = 2
};

typedef struct {
	char *name;
	enum resource_type type;
	void *dst;
	size_t size; /* capacity of dst */
} ResourcePref;

/* function declarations */
static void applyrules(Client *c);
static int applysizehints(Client *c, int *x, int *y, int *w, int *h, int interact);
static void arrange(Monitor *m);
static void arrangemon(Monitor *m);
static void attach(Client *c);
static void attachstack(Client *c);
static int barclick(Monitor *m, int px, Arg *arg);
static void buttonpress(XEvent *e);
static void checkotherwm(void);
static void cleanup(void);
static void cleanupmon(Monitor *mon);
static void clientmessage(XEvent *e);
static void configure(Client *c);
static void configurenotify(XEvent *e);
static void configurerequest(XEvent *e);
static void copyvalidchars(char *text, const char *rawtext);
static int validcolor(const char *s);
static size_t statuscode(const char *s, size_t n);
static Monitor *createmon(void);
static Fnt *createselfonts(void);
static void destroynotify(XEvent *e);
static void detach(Client *c);
static void detachstack(Client *c);
static Monitor *dirtomon(int dir);
static void drawbar(Monitor *m);
static int sysmonbars(void);
static int sysmonbox(Monitor *m, int left, int right, int *mx, int *bars);
static void sysmondraw(int x, int w, int bars);
static void sysmonhist(int x, int bars, const int *hist, int n);
static void sysmontext(char *cpu, char *rest, char *gpu, size_t size, int widest);
static void drawbars(void);
static int drawstatus(char *text, size_t len, int x, int draw);
static void enternotify(XEvent *e);
static void expose(XEvent *e);
static void focus(Client *c);
static void focusclient(Client *c, int setinput);
static void focusin(XEvent *e);
static void focusmon(const Arg *arg);
static void focusstack(const Arg *arg);
static Atom getatomprop(Client *c, Atom prop);
static Atom *getatoms(Client *c, Atom prop, unsigned long *n);
static int getrootptr(int *x, int *y);
static long getstate(Window w);
static int gettextprop(Window w, Atom atom, char *text, unsigned int size);
static void grabbuttons(Client *c, int focused);
static void grabkeys(void);
static void incnmaster(const Arg *arg);
static void keypress(XEvent *e);
static void keyrelease(XEvent *e);
static void killclient(const Arg *arg);
static void manage(Window w, XWindowAttributes *wa);
static void mappingnotify(XEvent *e);
static void maprequest(XEvent *e);
static void monocle(Monitor *m);
static void motionnotify(XEvent *e);
static void movemouse(const Arg *arg);
static Client *nexttiled(Client *c);
static long long nowms(void);
static void pop(Client *c);
static void propertynotify(XEvent *e);
static void pushstack(const Arg *arg);
static void quit(const Arg *arg);
static Monitor *pointtomon(int x, int y);
static void raiseclient(Client *c);
static void refitfullscreen(Client *c);
static Monitor *recttomon(int x, int y, int w, int h);
static void resize(Client *c, int x, int y, int w, int h, int interact);
static void resizeclient(Client *c, int x, int y, int w, int h);
static void resizemouse(const Arg *arg);
static void restack(Monitor *m);
static void run(void);
static void reloadcolors(void);
static void updateborderwidth(void);
static int lightbarpalette(void);
static Clr *createscheme(size_t index, int light, int use_loaded_palette);
static void updatebaropacity(Monitor *m);
static void updatedim(void);
static void runAutostart(void);
static void scan(void);
static int sendevent(Client *c, Atom proto);
static void sendmon(Client *c, Monitor *m);
static void setclientstate(Client *c, long state);
static void setclienttagprop(Client *c);
static void setfocus(Client *c, int setinput);
static void setfullscreen(Client *c, int fullscreen);
static void setfullscreenstate(Client *c, int fullscreen);
static void setlayout(const Arg *arg);
static void setmfact(const Arg *arg);
static void setup(void);
static void seturgent(Client *c, int urg);
static void showhide(Client *c);
static void sigchld(int unused);
#ifndef __OpenBSD__
static int getdwmblockspid();
static int isdwmblocks(pid_t pid);
static void sigdwmblocks(const Arg *arg);
static int statusblocksig(int x, int evx);
#endif
static void sighup(int unused);
static void sigterm(int unused);
static void slideview(const Arg *arg);
static void spawn(const Arg *arg);
static int stackpos(const Arg *arg);
static void switchercancel(void);
static void switcherdraw(void);
static void updateswitcheropacity(void);
static void switcherremoved(Window win);
static void switcherevent(XEvent *e);
static void suppressenters(void);
static void tag(const Arg *arg);
static void tagmon(const Arg *arg);
static void togglebar(const Arg *arg);
static void togglesysmon(const Arg *arg);
static void togglefloating(const Arg *arg);
static void togglescratch(const Arg *arg);
static void togglesticky(const Arg *arg);
static void togglefullscr(const Arg *arg);
static void toggletag(const Arg *arg);
static void toggleview(const Arg *arg);
static void unfocus(Client *c, int setfocus);
static void unmanage(Client *c, int destroyed);
static void unmapnotify(XEvent *e);
static void updatebarpos(Monitor *m);
static void updatebars(void);
static void updateclientlist(void);
static int updategeom(void);
static void updatenumlockmask(void);
static void updatesizehints(Client *c);
static void updatestatus(void);
static void updatesysmon(void);
static void applysysmon(void);
static void checksysmon(void);
static int sysmontimeout(void);
static void updatetitle(Client *c);
static void updatewindowtype(Client *c);
static void updatewmhints(Client *c);
static void view(const Arg *arg);
static void viewmask(unsigned int mask, Client *target);
static Client *wintoclient(Window w);
static Monitor *wintomon(Window w);
static int xerror(Display *dpy, XErrorEvent *ee);
static int xerrordummy(Display *dpy, XErrorEvent *ee);
static int xerrorstart(Display *dpy, XErrorEvent *ee);
static void zoom(const Arg *arg);
static void xrdb(const Arg *arg);
static int load_xresources(void);
static void loadstatuspalette(XrmDatabase db);
static int resource_load(XrmDatabase db, char *name, enum resource_type rtype, void *dst, size_t size);

static pid_t getparentprocess(pid_t p);
static Client *swallowingclient(Window w);
static Client *termforwin(const Client *c);
static pid_t winpid(Window w);


/* variables */
static const char broken[] = "broken";
static char stext[1024]; /* status text with status2d codes, signal bytes removed */
static char rawstext[1024];
static int dwmblockssig;
pid_t dwmblockspid = 0;
static int screen;
static int sw, sh;           /* X display screen geometry width, height */
static int bh;               /* bar height */
static int lrpad;            /* sum of left and right padding for text */
static int (*xerrorxlib)(Display *, XErrorEvent *);
static unsigned int numlockmask = 0;
static void (*handler[LASTEvent]) (XEvent *) = {
	[ButtonPress] = buttonpress,
	[ClientMessage] = clientmessage,
	[ConfigureRequest] = configurerequest,
	[ConfigureNotify] = configurenotify,
	[DestroyNotify] = destroynotify,
	[EnterNotify] = enternotify,
	[Expose] = expose,
	[FocusIn] = focusin,
	[GenericEvent] = switcherevent,
	[KeyPress] = keypress,
	[KeyRelease] = keyrelease,
	[MappingNotify] = mappingnotify,
	[MapRequest] = maprequest,
	[MotionNotify] = motionnotify,
	[PropertyNotify] = propertynotify,
	[UnmapNotify] = unmapnotify
};
static Atom wmatom[WMLast], netatom[NetLast];
static Atom opacityatom, cmatom;
static Window dimwin;      /* black sheet darkening the inactive windows */
static int inactivedim;    /* its opacity in percent, 0 is off */
static int dimdirty, dimsupported;
static XKeyEvent released; /* the last key released */
static int keyrepeat;      /* the key being handled is held down */
static Atom sysmonatom, sysmonenabledatom;
static SysmonValues sysmonval = { .cpu = -1, .temp = -1, .gpu = -1 }; /* last published by dwmsysmon; -1, no fans or no samples when unknown */
static long long sysmonexpire;   /* monotonic ms at which sysmonval goes stale, 0 when none */
static int sysmonpublished = -1; /* showsysmon as last published to the sampler */
static int configuredshowsysmon = -1;
static int configuredsmartgaps = -1;
static int lightbar;
static volatile sig_atomic_t restart = 0; /* also set by signal handlers */
static volatile sig_atomic_t running = 1;
static Cur *cursor[CurLast];
static Clr **scheme;
static Display *dpy;
static Drw *drw;
static Fnt *selfonts;
static Monitor *mons, *selmon, *pointermon, *rootmotionmon;
static unsigned long enterbefore;
static unsigned long motionbefore;
static Window root, wmcheckwin;

static int switcherxi, switcherkeyboard, switcherxkb;
static unsigned long switcherungrabserial;
static struct {
	Monitor *mon;
	Window win, focus, origin;
	struct SwitcherRow {
		Window win;
		unsigned int tags;
		char title[sizeof ((Client *)0)->name];
	} *rows;
	size_t count, selected, first, shown;
	int width, rowheight;
} switcher;

static xcb_connection_t *xcon;

/* configuration, allows nested code to access above variables */
#include "config.h"
#include "slide.c"

static char appliedfg[sizeof normfgcolor], appliedbg[sizeof normbgcolor];
static char appliedswitcherfg[sizeof switcherfgcolor], appliedswitcherbg[sizeof switcherbgcolor];
static int appliedswitcheropacity;
static unsigned long baropacity, appliedbaropacity;

/* the sampler would fall back to its own interval, which dwm's staleness limit does not follow */
typedef char sysmonintervalinrange[SYSMONINTERVAL >= SYSMON_MININTERVAL
	&& SYSMONINTERVAL <= SYSMON_MAXINTERVAL ? 1 : -1];

struct Pertag {
	unsigned int curtag, prevtag; /* current and previous tag */
	int nmasters[LENGTH(tags) + 1]; /* number of windows in master area */
	float mfacts[LENGTH(tags) + 1]; /* mfacts per tag */
	unsigned int sellts[LENGTH(tags) + 1]; /* selected layouts */
	const Layout *ltidxs[LENGTH(tags) + 1][2]; /* matrix of tags and layouts indexes  */
	int showbars[LENGTH(tags) + 1]; /* display bar for the current tag */
};

/* compile-time check if all tags fit into an unsigned int bit array. */
struct NumTags { char limitexceeded[LENGTH(tags) > 31 ? -1 : 1]; };

/* function implementations */
void
applyrules(Client *c)
{
	const char *class, *instance;
	unsigned int i;
	const Rule *r;
	Monitor *m;
	XClassHint ch = { NULL, NULL };

	/* rule matching */
	c->isfloating = 0;
	c->tags = 0;
	XGetClassHint(dpy, c->win, &ch);
	class    = ch.res_class ? ch.res_class : broken;
	instance = ch.res_name  ? ch.res_name  : broken;

	for (i = 0; i < LENGTH(rules); i++) {
		r = &rules[i];
		if ((!r->title || strstr(c->name, r->title))
		&& (!r->class || strstr(class, r->class))
		&& (!r->instance || strstr(instance, r->instance)))
		{
			c->isterminal = r->isterminal;
			c->isfloating = r->isfloating;
			c->noswallow  = r->noswallow;
			c->tags |= r->tags;
			if ((r->tags & SPTAGMASK) && r->isfloating) {
				c->x = c->mon->wx + (c->mon->ww / 2 - WIDTH(c) / 2);
				c->y = c->mon->wy + (c->mon->wh / 2 - HEIGHT(c) / 2);
			}

			for (m = mons; m && m->num != r->monitor; m = m->next);
			if (m)
				c->mon = m;
		}
	}
	if (ch.res_class)
		XFree(ch.res_class);
	if (ch.res_name)
		XFree(ch.res_name);
	c->tags = c->tags & TAGMASK ? c->tags & TAGMASK : (c->mon->tagset[c->mon->seltags] & ~SPTAGMASK);
}

int
applysizehints(Client *c, int *x, int *y, int *w, int *h, int interact)
{
	int baseismin;
	Monitor *m = c->mon;

	/* set minimum possible */
	*w = MAX(1, *w);
	*h = MAX(1, *h);
	if (interact) {
		if (*x > sw)
			*x = sw - WIDTH(c);
		if (*y > sh)
			*y = sh - HEIGHT(c);
		if (*x + *w + 2 * c->bw < 0)
			*x = 0;
		if (*y + *h + 2 * c->bw < 0)
			*y = 0;
	} else {
		if (*x >= m->wx + m->ww)
			*x = m->wx + m->ww - WIDTH(c);
		if (*y >= m->wy + m->wh)
			*y = m->wy + m->wh - HEIGHT(c);
		if (*x + *w + 2 * c->bw <= m->wx)
			*x = m->wx;
		if (*y + *h + 2 * c->bw <= m->wy)
			*y = m->wy;
	}
	if (*h < bh)
		*h = bh;
	if (*w < bh)
		*w = bh;
	if (resizehints || c->isfloating || !c->mon->lt[c->mon->sellt]->arrange) {
		if (!c->hintsvalid)
			updatesizehints(c);
		/* see last two sentences in ICCCM 4.1.2.3 */
		baseismin = c->basew == c->minw && c->baseh == c->minh;
		if (!baseismin) { /* temporarily remove base dimensions */
			*w -= c->basew;
			*h -= c->baseh;
		}
		/* adjust for aspect limits */
		if (c->mina > 0 && c->maxa > 0) {
			if (c->maxa < (float)*w / *h)
				*w = MIN(*h * c->maxa + 0.5, USHRT_MAX);
			else if (c->mina < (float)*h / *w)
				*h = MIN(*w * c->mina + 0.5, USHRT_MAX);
		}
		if (baseismin) { /* increment calculation requires this */
			*w -= c->basew;
			*h -= c->baseh;
		}
		/* adjust for increment value */
		if (c->incw)
			*w -= *w % c->incw;
		if (c->inch)
			*h -= *h % c->inch;
		/* restore base dimensions */
		*w = MAX(*w + c->basew, c->minw);
		*h = MAX(*h + c->baseh, c->minh);
		if (c->maxw)
			*w = MIN(*w, c->maxw);
		if (c->maxh)
			*h = MIN(*h, c->maxh);
		/* X sizes are 16-bit and not 0: hints that lead elsewhere end in a fatal BadValue */
		*w = MIN(MAX(*w, 1), USHRT_MAX);
		*h = MIN(MAX(*h, 1), USHRT_MAX);
	}
	return *x != c->x || *y != c->y || *w != c->w || *h != c->h;
}

void
arrange(Monitor *m)
{
	if (m) {
		showhide(m->stack);
		arrangemon(m);
		restack(m);
	} else {
		for (m = mons; m; m = m->next)
			showhide(m->stack);
		for (m = mons; m; m = m->next)
			arrangemon(m);
	}
}

void
arrangemon(Monitor *m)
{
	strncpy(m->ltsymbol, m->lt[m->sellt]->symbol, sizeof m->ltsymbol);
	if (m->lt[m->sellt]->arrange)
		m->lt[m->sellt]->arrange(m);
}

void
attach(Client *c)
{
	c->next = c->mon->clients;
	c->mon->clients = c;
}

void
attachstack(Client *c)
{
	c->snext = c->mon->stack;
	c->mon->stack = c;
}

void
swallow(Client *p, Client *c)
{
	detach(c);
	detachstack(c);

	setclientstate(c, WithdrawnState);
	switcherremoved(p->win);
	XUnmapWindow(dpy, p->win);

	p->swallowing = c;
	c->mon = p->mon;

	Window w = p->win;
	p->win = c->win;
	c->win = w;
	updatetitle(p);

	XWindowChanges wc;
	wc.border_width = p->bw;
	XConfigureWindow(dpy, p->win, CWBorderWidth, &wc);
	XMoveResizeWindow(dpy, p->win, p->x, p->y, p->w, p->h);
	XSetWindowBorder(dpy, p->win, scheme[SchemeNorm][ColBorder].pixel);

	arrange(p->mon);
	configure(p);
	updateclientlist();
}

void
unswallow(Client *c)
{
	c->win = c->swallowing->win;

	free(c->swallowing);
	c->swallowing = NULL;

	/* unfullscreen the client */
	setfullscreen(c, 0);
	updatetitle(c);
	arrange(c->mon);
	XMapWindow(dpy, c->win);

	XWindowChanges wc;
	wc.border_width = c->bw;
	XConfigureWindow(dpy, c->win, CWBorderWidth, &wc);
	XMoveResizeWindow(dpy, c->win, c->x, c->y, c->w, c->h);
	XSetWindowBorder(dpy, c->win, scheme[SchemeNorm][ColBorder].pixel);

	setclientstate(c, NormalState);
	focus(NULL);
	arrange(c->mon);
	updateclientlist();
}

int
barclick(Monitor *m, int px, Arg *arg)
{
	unsigned int i, occ = 0;
	int x = 0, left, right, mx, bars;
	Client *c;

	for (c = m->clients; c; c = c->next)
		occ |= c->tags == 255 ? 0 : c->tags;
	i = 0;
	do {
		/* do not reserve space for vacant tags */
		if (!(occ & 1 << i || m->tagset[m->seltags] & 1 << i))
			continue;
		x += TEXTW(tags[i]);
	} while (px >= x && ++i < LENGTH(tags));
	if (i < LENGTH(tags)) {
		arg->ui = 1 << i;
		return ClkTagBar;
	}
	left = x + TEXTW(m->ltsymbol);
	if (px < left)
		return ClkLtSymbol;
	right = m->ww - (drawstatus(stext, strlen(stext), 0, 0) + 2); /* 2px right padding, as in drawbar */
	if (px >= right) {
		dwmblockssig = statusblocksig(right, px);
		return ClkStatusText;
	}
	if (sysmonbox(m, left, right, &mx, &bars) && px >= mx)
		return ClkLast; /* the section and the gap up to the status have no action */
	return ClkWinTitle;
}

void
buttonpress(XEvent *e)
{
	unsigned int i, click;
	Arg arg = {0};
	Client *c;
	Monitor *m;
	XButtonPressedEvent *ev = &e->xbutton;

	click = ClkRootWin;
	/* focus monitor if necessary */
	m = ev->window == root ? pointtomon(ev->x_root, ev->y_root) : wintomon(ev->window);
	if (m && m != selmon) {
		unfocus(selmon->sel, 1);
		selmon = m;
		focus(NULL);
	}
	if (ev->window == selmon->barwin)
		click = barclick(m, ev->x, &arg);
	else if ((c = wintoclient(ev->window))) {
		focus(c);
		restack(selmon);
		XAllowEvents(dpy, ReplayPointer, CurrentTime);
		click = ClkClientWin;
	}
	for (i = 0; i < LENGTH(buttons); i++)
		if (click == buttons[i].click && buttons[i].func && buttons[i].button == ev->button
		&& CLEANMASK(buttons[i].mask) == CLEANMASK(ev->state))
			buttons[i].func(click == ClkTagBar && buttons[i].arg.i == 0 ? &arg : &buttons[i].arg);
}

void
checkotherwm(void)
{
	xerrorxlib = XSetErrorHandler(xerrorstart);
	/* this causes an error if some other window manager is running */
	XSelectInput(dpy, DefaultRootWindow(dpy), SubstructureRedirectMask);
	XSync(dpy, False);
	XSetErrorHandler(xerror);
	XSync(dpy, False);
}

void
cleanup(void)
{
	Arg a = {.ui = ~0};
	Layout foo = { "", NULL };
	Monitor *m;
	size_t i;

	switchercancel();
	slidestop();
	view(&a);
	selmon->lt[selmon->sellt] = &foo;
	for (m = mons; m; m = m->next)
		while (m->stack)
			unmanage(m->stack, 0);
	XUngrabKey(dpy, AnyKey, AnyModifier, root);
	while (mons)
		cleanupmon(mons);
	for (i = 0; i < CurLast; i++)
		drw_cur_free(drw, cursor[i]);
	for (i = 0; i < LENGTH(colors); i++)
		drw_scm_free(drw, scheme[i], 3);
	free(scheme);
	if (dimwin)
		XDestroyWindow(dpy, dimwin);
	XDestroyWindow(dpy, wmcheckwin);
	drw_fontset_free(selfonts);
	drw_free(drw);
	XSync(dpy, False);
	XSetInputFocus(dpy, PointerRoot, RevertToPointerRoot, CurrentTime);
	XDeleteProperty(dpy, root, netatom[NetActiveWindow]);
	sigusr2_cleanup();
}

void
cleanupmon(Monitor *mon)
{
	Monitor **m;

	for (m = &mons; *m != mon; m = &(*m)->next);
	*m = mon->next;
	if (mon == rootmotionmon)
		rootmotionmon = NULL;
	XUnmapWindow(dpy, mon->barwin);
	XDestroyWindow(dpy, mon->barwin);
	free(mon->pertag);
	free(mon);
}

void
clientmessage(XEvent *e)
{
	XClientMessageEvent *cme = &e->xclient;
	Client *c = wintoclient(cme->window);

	if (!c || cme->format != 32) /* EWMH requests are always 32-bit */
		return;
	if (cme->message_type == netatom[NetWMState]) {
		if (cme->data.l[0] < 0 || cme->data.l[0] > 2) /* not REMOVE, ADD or TOGGLE */
			return;
		if ((Atom)cme->data.l[1] == netatom[NetWMFullscreen]
		|| (Atom)cme->data.l[2] == netatom[NetWMFullscreen])
			setfullscreen(c, (cme->data.l[0] == 1 /* _NET_WM_STATE_ADD    */
				|| (cme->data.l[0] == 2 /* _NET_WM_STATE_TOGGLE */ && !c->isfullscreen)));
	} else if (cme->message_type == netatom[NetActiveWindow]) {
		if (c != selmon->sel && !c->isurgent)
			seturgent(c, 1);
	}
}

void
configure(Client *c)
{
	XConfigureEvent ce;

	ce.type = ConfigureNotify;
	ce.display = dpy;
	ce.event = c->win;
	ce.window = c->win;
	ce.x = c->x;
	ce.y = c->y;
	ce.width = c->w;
	ce.height = c->h;
	ce.border_width = c->bw;
	ce.above = None;
	ce.override_redirect = False;
	XSendEvent(dpy, c->win, False, StructureNotifyMask, (XEvent *)&ce);
}

void
configurenotify(XEvent *e)
{
	Monitor *m;
	Client *c;
	XConfigureEvent *ev = &e->xconfigure;
	int dirty;

	/* any other window moving or restacking can change what the sheets must cover or show */
	if (ev->window != dimwin && ev->window != slide.win)
		dimdirty = 1;
	/* TODO: updategeom handling sucks, needs to be simplified */
	if (ev->window == root) {
		if (ev->width <= 0 || ev->height <= 0)
			return;

		dirty = (sw != ev->width || sh != ev->height);
		sw = ev->width;
		sh = ev->height;
		if (updategeom() || dirty) {
			slidestop();
			switchercancel();
			drw_resize(drw, sw, bh);
			updatebars();
			for (m = mons; m; m = m->next) {
				for (c = m->clients; c; c = c->next)
					if (c->isfullscreen)
						refitfullscreen(c);
				XMoveResizeWindow(dpy, m->barwin, m->wx, m->by, m->ww, bh);
			}
			focus(NULL);
			arrange(NULL);
		}
	}
}

void
configurerequest(XEvent *e)
{
	Client *c;
	Monitor *m;
	XConfigureRequestEvent *ev = &e->xconfigurerequest;
	XWindowChanges wc;

	if ((c = wintoclient(ev->window))) {
		if (c->isfullscreen) /* keeps the monitor geometry, as ICCCM allows */
			configure(c);
		else if (ev->value_mask & CWBorderWidth)
			c->bw = ev->border_width;
		else if (c->isfloating || !selmon->lt[selmon->sellt]->arrange) {
			m = c->mon;
			if (ev->value_mask & CWX) {
				c->oldx = c->x;
				c->x = m->mx + ev->x;
			}
			if (ev->value_mask & CWY) {
				c->oldy = c->y;
				c->y = m->my + ev->y;
			}
			if (ev->value_mask & CWWidth) {
				c->oldw = c->w;
				c->w = ev->width;
			}
			if (ev->value_mask & CWHeight) {
				c->oldh = c->h;
				c->h = ev->height;
			}
			if ((c->x + c->w) > m->mx + m->mw && c->isfloating)
				c->x = m->mx + (m->mw / 2 - WIDTH(c) / 2); /* center in x direction */
			if ((c->y + c->h) > m->my + m->mh && c->isfloating)
				c->y = m->my + (m->mh / 2 - HEIGHT(c) / 2); /* center in y direction */
			if ((ev->value_mask & (CWX|CWY)) && !(ev->value_mask & (CWWidth|CWHeight)))
				configure(c);
			if (ISVISIBLE(c))
				XMoveResizeWindow(dpy, c->win, c->x, c->y, c->w, c->h);
		} else
			configure(c);
	} else {
		wc.x = ev->x;
		wc.y = ev->y;
		wc.width = ev->width;
		wc.height = ev->height;
		wc.border_width = ev->border_width;
		wc.sibling = ev->above;
		wc.stack_mode = ev->detail;
		XConfigureWindow(dpy, ev->window, ev->value_mask, &wc);
	}
	XSync(dpy, False);
}

void
copyvalidchars(char *text, const char *rawtext)
{
	for (; *rawtext; rawtext++)
		if ((unsigned char)*rawtext >= ' ')
			*text++ = *rawtext;
	*text = '\0';
}

Monitor *
createmon(void)
{
	Monitor *m;
	unsigned int i;

	m = ecalloc(1, sizeof(Monitor));
	m->tagset[0] = m->tagset[1] = 1;
	m->mfact = mfact;
	m->nmaster = nmaster;
	m->showbar = showbar;
	m->topbar = topbar;
	m->gappih = gappih;
	m->gappiv = gappiv;
	m->gappoh = gappoh;
	m->gappov = gappov;
	m->lt[0] = &layouts[defaultlayout];
	m->lt[1] = &layouts[1 % LENGTH(layouts)];
	strncpy(m->ltsymbol, layouts[defaultlayout].symbol, sizeof m->ltsymbol);
	m->pertag = ecalloc(1, sizeof(Pertag));
	m->pertag->curtag = m->pertag->prevtag = 1;

	for (i = 0; i <= LENGTH(tags); i++) {
		m->pertag->nmasters[i] = m->nmaster;
		m->pertag->mfacts[i] = m->mfact;

		m->pertag->ltidxs[i][0] = m->lt[0];
		m->pertag->ltidxs[i][1] = m->lt[1];
		m->pertag->sellts[i] = m->sellt;

		m->pertag->showbars[i] = m->showbar;
	}

	return m;
}

/* Open the configured fonts again with selfontweight added, for the selected tag. */
Fnt *
createselfonts(void)
{
	Fnt *set, *normal;
	char *names[LENGTH(fonts)];
	size_t i, len;

	if (!selfontweight || !*selfontweight)
		return NULL;
	normal = drw->fonts;
	for (i = 0; i < LENGTH(fonts); i++) {
		len = strlen(fonts[i]) + strlen(selfontweight) + sizeof(":weight=");
		names[i] = ecalloc(1, len);
		snprintf(names[i], len, "%s:weight=%s", fonts[i], selfontweight);
	}
	set = drw_fontset_create(drw, names, LENGTH(fonts));
	drw->fonts = normal;
	for (i = 0; i < LENGTH(fonts); i++)
		free(names[i]);
	return set;
}

void
destroynotify(XEvent *e)
{
	Client *c;
	XDestroyWindowEvent *ev = &e->xdestroywindow;

	dimdirty = 1; /* it may be the compositor's window */
	if ((c = wintoclient(ev->window)))
		unmanage(c, 1);

	else if ((c = swallowingclient(ev->window)))
		unmanage(c->swallowing, 1);
}

void
detach(Client *c)
{
	Client **tc;

	for (tc = &c->mon->clients; *tc && *tc != c; tc = &(*tc)->next);
	*tc = c->next;
}

void
detachstack(Client *c)
{
	Client **tc, *t;

	for (tc = &c->mon->stack; *tc && *tc != c; tc = &(*tc)->snext);
	*tc = c->snext;

	if (c == c->mon->sel) {
		for (t = c->mon->stack; t && !ISVISIBLE(t); t = t->snext);
		c->mon->sel = t;
	}
}

Monitor *
dirtomon(int dir)
{
	Monitor *m;

	if (dir > 0) {
		if (!(m = selmon->next))
			m = mons;
	} else
		for (m = mons; m->next && m->next != selmon; m = m->next);
	return m;
}

/* "#rrggbb" at s; reads up to 7 bytes, stopping at the first mismatch or NUL */
int
validcolor(const char *s)
{
	int i;

	if (s[0] != '#')
		return 0;
	for (i = 1; i < 7; i++)
		if (!isxdigit((unsigned char)s[i]))
			return 0;
	return 1;
}

/*
 * status2d: a status code is "^" <code> "^"; anything else, including a lone
 * "^", is drawn as plain text.
 *   ^c#rrggbb^ foreground     ^b#rrggbb^ background
 *   ^C<0-15>^  foreground     ^B<0-15>^  background, from dwm.color<n>
 *   ^d^        back to the status colors
 *   ^r<x>,<y>,<w>,<h>^ rectangle in the foreground color, relative to the cursor
 *   ^f<px>^    advance the cursor
 * Numbers are 1 to 4 digits. Returns the length of the code at s, of which n
 * bytes may be read, or 0 if there is none.
 */
size_t
statuscode(const char *s, size_t n)
{
	size_t i = 2;
	int field, fields, digits;

	if (n < 3 || s[0] != '^')
		return 0;
	switch (s[1]) {
	case 'c':
	case 'b':
		return n >= 10 && validcolor(s + 2) && s[9] == '^' ? 10 : 0;
	case 'd':
		return s[2] == '^' ? 3 : 0;
	case 'C':
	case 'B':
	case 'f':
	case 'r':
		fields = s[1] == 'r' ? 4 : 1;
		for (field = 0; field < fields; field++) {
			if (field && (i >= n || s[i++] != ','))
				return 0;
			for (digits = 0; i < n && isdigit((unsigned char)s[i]); i++)
				if (++digits > 4)
					return 0;
			if (!digits)
				return 0;
		}
		if (i >= n || s[i] != '^')
			return 0;
		if ((s[1] == 'C' || s[1] == 'B') && (size_t)atoi(s + 2) >= LENGTH(statuspalette))
			return 0;
		return i + 1;
	}
	return 0;
}

/*
 * Measure (draw == 0) or draw (draw == 1, starting at x) the first len bytes
 * of status text, writing NULs into text temporarily. Returns the width in
 * pixels; codes take none.
 */
int
drawstatus(char *text, size_t len, int x, int draw)
{
	Clr cur[3], clr;
	int owned[2] = { 0, 0 };
	int x0 = x, w, i, v[4];
	size_t start = 0, pos, code;
	char saved, buf[COLORLEN];
	const char *name, *p;

	if (draw) {
		memcpy(cur, scheme[SchemeStatus], sizeof cur);
		drw_setscheme(drw, cur);
	}
	while (start < len) {
		/* plain text runs up to the next valid code */
		for (pos = start; pos < len; pos++)
			if (text[pos] == '^' && (code = statuscode(text + pos, len - pos)))
				break;
		if (pos > start) {
			saved = text[pos];
			text[pos] = '\0';
			w = TEXTW(text + start) - lrpad;
			if (draw && x + w > 0) /* X11 coordinates are 16-bit; skip runs pushed off the left edge */
				drw_text(drw, x, 0, w, bh, 0, text + start, 0);
			text[pos] = saved;
			x += w;
		}
		if (pos >= len)
			break;
		start = pos + code;
		p = text + pos + 2;
		switch (text[pos + 1]) {
		case 'f':
			x += atoi(p);
			break;
		case 'r':
			if (!draw)
				break;
			for (i = 0; i < 4; i++, p++)
				v[i] = (int)strtol(p, (char **)&p, 10);
			if (x + v[0] + v[2] > 0)
				drw_rect(drw, x + v[0], v[1], v[2], v[3], 1, 0);
			break;
		case 'd':
			if (!draw)
				break;
			for (i = 0; i < 2; i++)
				if (owned[i]) {
					drw_clr_free(drw, &cur[i]);
					owned[i] = 0;
				}
			memcpy(cur, scheme[SchemeStatus], sizeof cur);
			break;
		default: /* c, b, C, B */
			if (!draw)
				break;
			if (text[pos + 1] == 'c' || text[pos + 1] == 'b') {
				memcpy(buf, p, 7);
				buf[7] = '\0';
				name = buf;
			} else
				name = statuspalette[atoi(p)];
			i = text[pos + 1] == 'c' || text[pos + 1] == 'C' ? ColFg : ColBg;
			if (drw_clr_create(drw, &clr, name)) {
				if (owned[i])
					drw_clr_free(drw, &cur[i]);
				cur[i] = clr;
				owned[i] = 1;
			}
		}
	}
	for (i = 0; i < 2; i++)
		if (owned[i])
			drw_clr_free(drw, &cur[i]);
	if (draw)
		drw_setscheme(drw, scheme[SchemeNorm]);
	return x - x0;
}

/* signal byte of the status block under evx, for text starting at x */
int
statusblocksig(int x, int evx)
{
	char *start = rawstext, *p;
	int sig = 0;

	for (p = start; *p; p++)
		if ((unsigned char)*p < ' ') {
			x += drawstatus(start, p - start, 0, 0);
			if (x > evx)
				break;
			sig = *p;
			start = p + 1;
		}
	return sig;
}

/*
 * The section's text around the graphs: the CPU usage ("-" when unknown)
 * before the CPU usage graph, the temperature and every fan after it when the
 * sampler has them, and last the GPU usage, before its own graph, when the
 * sampler has a GPU (else gpu is empty). With widest set, the widest text of
 * the same fields, so the section keeps its width while the values change.
 */
void
sysmontext(char *cpu, char *rest, char *gpu, size_t size, int widest)
{
	int i, fan;

	if (sysmonval.cpu < 0 && !widest)
		snprintf(cpu, size, "CPU   - "); /* as wide as a value, so the fields after it stay put */
	else
		snprintf(cpu, size, "CPU %3d%%", widest ? 100 : sysmonval.cpu);
	rest[0] = '\0';
	if (sysmonval.temp >= 0)
		snprintf(rest, size, " %3d°C", widest ? 100 : sysmonval.temp);
	/* last in the section, so the fans need no padding to keep the other fields put */
	for (i = 0; i < sysmonval.nfan; i++) {
		fan = sysmonval.fan[i];
		snprintf(rest + strlen(rest), size - strlen(rest), "%s%d", i ? "/" : "  ",
		         widest ? (fan > 9999 ? 99999 : 9999) : fan);
	}
	if (sysmonval.nfan)
		snprintf(rest + strlen(rest), size - strlen(rest), "rpm");
	gpu[0] = '\0';
	if (sysmonval.gpu >= 0)
		snprintf(gpu, size, "  GPU %3d%%", widest ? 100 : sysmonval.gpu);
	else if (sysmonval.ngpuhist) /* a history without its value, as for the CPU */
		snprintf(gpu, size, widest ? "  GPU 100%%" : "  GPU   - ");
}

/* Bars of a graph at most: one per sample, sysmongraph pixels wide in all. */
int
sysmonbars(void)
{
	return sysmongraph > 0 ? MIN(SYSMON_HIST, sysmongraph / SYSMONBARW) : 0;
}

/*
 * Where the section sits between the layout symbol ending at left and the
 * status starting at right: centred in the bar, as wide as its widest text and
 * the graphs beside the CPU and the GPU usage. When there is not enough room,
 * the graphs give up their oldest bars, down to none, before the section is
 * left out; while they have bars, the section also keeps a graph's gap from the
 * status, so the two never read as one. Returns its width, or 0 when it is off
 * or would crowd the title or reach the status; *bars is how many bars each
 * graph has room for.
 */
int
sysmonbox(Monitor *m, int left, int right, int *mx, int *bars)
{
	char cpu[64], rest[64], gpu[64];
	int mw, tw, gap, graphs;

	if (!showsysmon)
		return 0;
	sysmontext(cpu, rest, gpu, sizeof cpu, 1);
	tw = TEXTW(cpu) + drw_fontset_getwidth(drw, rest) + drw_fontset_getwidth(drw, gpu);
	graphs = gpu[0] ? 2 : 1;
	gap = drw_fontset_getwidth(drw, SYSMONGAP);
	for (*bars = sysmonbars(); *bars >= 0; --*bars) {
		mw = tw + (*bars ? graphs * (gap + *bars * SYSMONBARW) : 0);
		*mx = (m->ww - mw) / 2;
		if (*mx - left > bh && *mx + mw + (*bars ? gap : 0) <= right)
			return mw;
	}
	*bars = 0;
	return 0;
}

/*
 * Draw a usage graph at x with room for bars of the n samples in hist, the
 * newest on the right. A sample is a bar rising from the baseline of the text
 * to at most about the height of its digits, and at least a pixel high, so idle
 * time shows as a line and a missing sample as nothing.
 */
void
sysmonhist(int x, int bars, const int *hist, int n)
{
	int i, k, base, gh, h;

	base = (bh - drw->fonts->h) / 2 + drw->fonts->xfont->ascent; /* as drw_text places the text */
	gh = MAX(1, (drw->fonts->xfont->ascent * 4 + 2) / 5); /* digits take about 4/5 of the ascent */
	k = MIN(bars, n);
	for (i = 0; i < k; i++) {
		h = MAX(1, (hist[n - k + i] * gh + 50) / 100);
		drw_rect(drw, x + (bars - k + i) * SYSMONBARW, base - h, SYSMONBARW, h, 1, 0);
	}
}

/*
 * Draw the section at x, w wide: the CPU usage and a graph of its latest
 * samples with room for bars of them, the temperature and fans, then the GPU
 * usage and its graph. Uses the current scheme.
 */
void
sysmondraw(int x, int w, int bars)
{
	char cpu[64], rest[64], gpu[64];
	int gap, gx, rx, ux, ugx;

	/* everything is placed by the widest text, so nothing moves while the values change */
	sysmontext(cpu, rest, gpu, sizeof cpu, 1);
	gap = drw_fontset_getwidth(drw, SYSMONGAP);
	rx = x + lrpad / 2 + drw_fontset_getwidth(drw, cpu);
	gx = rx + gap;
	if (bars)
		rx = gx + bars * SYSMONBARW;
	ux = rx + drw_fontset_getwidth(drw, rest);
	ugx = ux + drw_fontset_getwidth(drw, gpu) + gap;
	sysmontext(cpu, rest, gpu, sizeof cpu, 0);
	drw_text(drw, x, 0, w, bh, lrpad / 2, cpu, 0);
	drw_text(drw, rx, 0, x + w - rx, bh, 0, rest, 0);
	sysmonhist(gx, bars, sysmonval.hist, sysmonval.nhist);
	if (gpu[0]) {
		drw_text(drw, ux, 0, x + w - ux, bh, 0, gpu, 0);
		sysmonhist(ugx, bars, sysmonval.gpuhist, sysmonval.ngpuhist);
	}
}

void
drawbar(Monitor *m)
{
	int x, w, tw = 0, mw = 0, mx, end, bars;
	int boxs = drw->fonts->h / 9;
	int boxw = drw->fonts->h / 6 + 2;
	unsigned int i, occ = 0, urg = 0;
	Client *c;
	Fnt *normfonts = drw->fonts;

	if(!m->showbar)
		return;

	/* draw status first so it can be overdrawn by tags later; every monitor shows it */
	tw = drawstatus(stext, strlen(stext), 0, 0) + 2; /* 2px right padding */
	drw_setscheme(drw, scheme[SchemeStatus]);
	drw_rect(drw, MAX(0, m->ww - tw), 0, MIN(tw, m->ww), bh, 1, 1); /* X11 coordinates are 16-bit */
	drawstatus(stext, strlen(stext), m->ww - tw, 1);

	for (c = m->clients; c; c = c->next) {
		occ |= c->tags == 255 ? 0 : c->tags;
		if (c->isurgent)
			urg |= c->tags;
	}
	x = 0;
	for (i = 0; i < LENGTH(tags); i++) {
		/* do not draw vacant tags */
		if (!(occ & 1 << i || m->tagset[m->seltags] & 1 << i))
		continue;

		w = TEXTW(tags[i]);
		if (m == selmon) {
			drw_setscheme(drw, scheme[m->tagset[m->seltags] & 1 << i ? SchemeSel : SchemeNorm]);
		}
		else {
			drw_setscheme(drw, scheme[m->tagset[m->seltags] & 1 << i ? SchemeInv : SchemeNorm]);
		}
		/* the selected tag uses the heavier font only if it fits the normal width */
		if (selfonts && m == selmon && m->tagset[m->seltags] & 1 << i) {
			drw_setfontset(drw, selfonts);
			if ((int)drw_fontset_getwidth(drw, tags[i]) > w - lrpad / 2)
				drw_setfontset(drw, normfonts);
		}
		drw_text(drw, x, 0, w, bh, lrpad / 2, tags[i], urg & 1 << i);
		drw_setfontset(drw, normfonts);
		x += w;
	}
	w = TEXTW(m->ltsymbol);
	drw_setscheme(drw, scheme[SchemeNorm]);
	x = drw_text(drw, x, 0, w, bh, lrpad / 2, m->ltsymbol, 0);

	end = m->ww - tw; /* the title and the section share [x, end) */
	if ((mw = sysmonbox(m, x, end, &mx, &bars))) {
		drw_setscheme(drw, scheme[SchemeNorm]);
		sysmondraw(mx, mw, bars);
		drw_rect(drw, mx + mw, 0, end - mx - mw, bh, 1, 1); /* the gap up to the status */
		end = mx;
	}

	if ((w = end - x) > bh && m->sel) {
		drw_setscheme(drw, scheme[m == selmon ? SchemeSel : SchemeInv]);
		drw_text(drw, x, 0, w, bh, lrpad / 2, m->sel->name, 0);
		if (m->sel->isfloating)
			drw_rect(drw, x + boxs, boxs, boxw, boxw, m->sel->isfixed, 0);
	} else if (w > 0) {
		/* no title, or too narrow: clear what an earlier title left behind */
		drw_setscheme(drw, scheme[SchemeNorm]);
		drw_rect(drw, x, 0, w, bh, 1, 1);
	}
	drw_map(drw, m->barwin, 0, 0, m->ww, bh);
}

void
drawbars(void)
{
	Monitor *m;

	for (m = mons; m; m = m->next)
		drawbar(m);
}

void
enternotify(XEvent *e)
{
	Client *c;
	Monitor *m;
	XCrossingEvent *ev = &e->xcrossing;

	if (ev->serial < enterbefore) {
		if (!ev->send_event && ev->mode == NotifyNormal) {
			m = pointtomon(ev->x_root, ev->y_root);
			if (switcher.mon && m != switcher.mon && m != pointermon)
				switchercancel();
			pointermon = m;
		}
		return;
	}
	enterbefore = 0;
	pointermon = pointtomon(ev->x_root, ev->y_root);
	if ((ev->mode != NotifyNormal || ev->detail == NotifyInferior) && ev->window != root)
		return;
	c = wintoclient(ev->window);
	m = c ? c->mon : (ev->window == root ? pointermon : wintomon(ev->window));
	if (m != selmon) {
		unfocus(selmon->sel, 1);
		selmon = m;
	} else if (!c || c == selmon->sel)
		return;
	focus(c);
}

void
expose(XEvent *e)
{
	Monitor *m;
	XExposeEvent *ev = &e->xexpose;

	if (ev->count != 0)
		return;
	if (ev->window == switcher.win)
		switcherdraw();
	else if ((m = wintomon(ev->window)))
		drawbar(m);
}

void
focus(Client *c)
{
	focusclient(c, 1);
}

static void
focusclient(Client *c, int setinput)
{
	if (!c || !ISVISIBLE(c)) {
		for (c = selmon->stack; c && (!ISVISIBLE(c) || (c->issticky && !(selmon->sel && selmon->sel->issticky))); c = c->snext);

		if (!c) /* No windows found; check for available stickies */
			for (c = selmon->stack; c && !ISVISIBLE(c); c = c->snext);
	}

	if (switcher.mon && (selmon != switcher.mon || (c && c->mon != selmon)
	|| (c ? c->win : None) != switcher.origin))
		switchercancel();
	if (selmon->sel && selmon->sel != c)
		unfocus(selmon->sel, 0);
	if (c) {
		if (c->mon != selmon)
			selmon = c->mon;
		if (c->isurgent)
			seturgent(c, 0);
		detachstack(c);
		attachstack(c);
		grabbuttons(c, 1);
		XSetWindowBorder(dpy, c->win, scheme[SchemeSel][ColBorder].pixel);
		if (!switcher.mon)
			setfocus(c, setinput);
	} else if (!switcher.mon) {
		XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
		XDeleteProperty(dpy, root, netatom[NetActiveWindow]);
	}
	selmon->sel = c;
	dimdirty = 1;
	drawbars();
}

/* there are some broken focus acquiring clients needing extra handling */
void
focusin(XEvent *e)
{
	XFocusChangeEvent *ev = &e->xfocus;

	if (switcher.mon && (ev->mode == NotifyGrab || ev->mode == NotifyUngrab))
		return;
	if (selmon->sel && ev->window != selmon->sel->win) {
		switchercancel();
		setfocus(selmon->sel, 1);
	}
}

void
focusmon(const Arg *arg)
{
	Monitor *m, *p;
	int x, y;

	if (!mons->next)
		return;
	if ((m = dirtomon(arg->i)) == selmon)
		return;
	if (getrootptr(&x, &y) && (p = pointtomon(x, y)) != m) {
		p->px = x;
		p->py = y;
		XWarpPointer(dpy, None, root, 0, 0, 0, 0, m->px, m->py);
		/* motion from before now must not select a monitor that was left again */
		pointermon = rootmotionmon = m;
		motionbefore = XNextRequest(dpy);
		suppressenters(); /* keep the monitor's selected window */
	}
	unfocus(selmon->sel, 0);
	selmon = m;
	focus(NULL);
}

void
focusstack(const Arg *arg)
{
	int i = stackpos(arg);
	Client *c, *p;

	if(i < 0 || !selmon->sel || (selmon->sel->isfullscreen && lockfullscreen))
		return;

	for(p = NULL, c = selmon->clients; c && (i || !ISVISIBLE(c));
	    i -= ISVISIBLE(c) ? 1 : 0, p = c, c = c->next);
	focus(c ? c : p);
	restack(selmon);
}

Atom
getatomprop(Client *c, Atom prop)
{
	int format;
	unsigned long nitems, dl;
	unsigned char *p = NULL;
	Atom da, atom = None;

	if (XGetWindowProperty(dpy, c->win, prop, 0L, sizeof atom, False, XA_ATOM,
		&da, &format, &nitems, &dl, &p) == Success && p) {
		if (nitems > 0 && format == 32)
			atom = *(long *)p;
		XFree(p);
	}
	return atom;
}

/* the whole 32-bit ATOM list, NULL with *n = 0 if there is none; XFree it */
Atom *
getatoms(Client *c, Atom prop, unsigned long *n)
{
	int format;
	unsigned long dl;
	unsigned char *p = NULL;
	Atom type;

	if (XGetWindowProperty(dpy, c->win, prop, 0L, LONG_MAX, False, XA_ATOM,
		&type, &format, n, &dl, &p) == Success && p) {
		if (type == XA_ATOM && format == 32 && *n)
			return (Atom *)p;
		XFree(p);
	}
	*n = 0;
	return NULL;
}

#ifndef __OpenBSD__
int
getdwmblockspid()
{
	char buf[16] = "";
	FILE *fp = popen("pidof -s dwmblocks", "r");
	pid_t pid = 0;

	if (fp) {
		/* no output means dwmblocks is not running: never parse stale buf */
		if (fgets(buf, sizeof(buf), fp))
			pid = strtoul(buf, NULL, 10);
		pclose(fp);
	}
	dwmblockspid = pid;
	return pid != 0 ? 0 : -1;
}

/* Whether pid still is dwmblocks: a reused PID must not get SIGUSR1, which ends most programs. */
int
isdwmblocks(pid_t pid)
{
#ifdef __linux__
	char buf[32] = "";
	FILE *fp;

	snprintf(buf, sizeof buf, "/proc/%ld/comm", (long)pid);
	if (!(fp = fopen(buf, "r")))
		return 0;
	if (!fgets(buf, sizeof buf, fp))
		buf[0] = '\0';
	fclose(fp);
	return !strcmp(buf, "dwmblocks\n");
#else
	(void)pid;
	return 1;
#endif
}
#endif

int
getrootptr(int *x, int *y)
{
	int di;
	unsigned int dui;
	Window dummy;

	return XQueryPointer(dpy, root, &dummy, &dummy, x, y, &di, &di, &dui);
}

long
getstate(Window w)
{
	int format;
	long result = -1;
	unsigned char *p = NULL;
	unsigned long n, extra;
	Atom real;

	if (XGetWindowProperty(dpy, w, wmatom[WMState], 0L, 2L, False, wmatom[WMState],
		&real, &format, &n, &extra, &p) != Success)
		return -1;
	if (n != 0 && format == 32)
		result = *(long *)p;
	XFree(p);
	return result;
}

int
gettextprop(Window w, Atom atom, char *text, unsigned int size)
{
	char **list = NULL;
	int n;
	XTextProperty name;

	if (!text || size == 0)
		return 0;
	text[0] = '\0';
	if (!XGetTextProperty(dpy, w, &name, atom))
		return 0;
	if (!name.nitems) {
		XFree(name.value);
		return 0;
	}
	if (name.encoding == XA_STRING) {
		strncpy(text, (char *)name.value, size - 1);
	} else if (XmbTextPropertyToTextList(dpy, &name, &list, &n) >= Success && n > 0 && *list) {
		strncpy(text, *list, size - 1);
		XFreeStringList(list);
	}
	text[size - 1] = '\0';
	XFree(name.value);
	return 1;
}

void
grabbuttons(Client *c, int focused)
{
	/* numlockmask is current: grabkeys() reads it at the start and on every MappingNotify */
	{
		unsigned int i, j;
		unsigned int modifiers[] = { 0, LockMask, numlockmask, numlockmask|LockMask };
		XUngrabButton(dpy, AnyButton, AnyModifier, c->win);
		if (!focused)
			XGrabButton(dpy, AnyButton, AnyModifier, c->win, False,
				BUTTONMASK, GrabModeSync, GrabModeSync, None, None);
		for (i = 0; i < LENGTH(buttons); i++)
			if (buttons[i].click == ClkClientWin)
				for (j = 0; j < LENGTH(modifiers); j++)
					XGrabButton(dpy, buttons[i].button,
						buttons[i].mask | modifiers[j],
						c->win, False, BUTTONMASK,
						GrabModeAsync, GrabModeSync, None, None);
	}
}

static KeySym
switcherkeysym(KeyCode code, int group)
{
	unsigned int consumed;
	KeySym sym;

	return XkbLookupKeySym(dpy, code, XkbBuildCoreState(0, group), &consumed, &sym) ? sym : NoSymbol;
}

static void
grabswitcherkey(void)
{
	int first, last, k;
	unsigned char bits[XIMaskLen(XI_KeyRelease)] = {0};
	XIEventMask mask = { switcherkeyboard, sizeof bits, bits };
	XIGrabModifiers any = { XIAnyModifier, 0 };
	XkbStateRec state;

	XIUngrabKeycode(dpy, switcherkeyboard, XIAnyKeycode, root, 1, &any);
	if (XkbGetState(dpy, switcherkeyboard, &state) != Success)
		return;
	XDisplayKeycodes(dpy, &first, &last);
	XISetMask(bits, XI_KeyPress);
	XISetMask(bits, XI_KeyRelease);
	for (k = first; k <= last; k++)
		if (switcherkeysym(k, state.group) == switcherkey) {
			XIGrabModifiers mods[] = {
				{ switchermod, 0 }, { switchermod | LockMask, 0 },
				{ switchermod | numlockmask, 0 }, { switchermod | numlockmask | LockMask, 0 }
			};
			XIGrabKeycode(dpy, switcherkeyboard, k, root, GrabModeSync, GrabModeAsync,
			              False, &mask, LENGTH(mods), mods);
		}
}

void
grabkeys(void)
{
	updatenumlockmask();
	{
		unsigned int i, j;
		unsigned int modifiers[] = { 0, LockMask, numlockmask, numlockmask|LockMask };
		int start, end, skip, k;
		KeySym *syms;

		XUngrabKey(dpy, AnyKey, AnyModifier, root);
		XDisplayKeycodes(dpy, &start, &end);
		syms = XGetKeyboardMapping(dpy, start, end - start + 1, &skip);
		if (!syms)
			return;
		if (switcherxi)
			grabswitcherkey();
		for (k = start; k <= end; k++) {
			for (i = 0; i < LENGTH(keys); i++)
				/* skip modifier codes, we do that ourselves */
				if (keys[i].keysym == syms[(k - start) * skip])
					for (j = 0; j < LENGTH(modifiers); j++)
						XGrabKey(dpy, k,
							 keys[i].mod | modifiers[j],
							 root, True,
							 GrabModeAsync, GrabModeAsync);
		}
		XFree(syms);
	}
}

void
incnmaster(const Arg *arg)
{
	selmon->nmaster = selmon->pertag->nmasters[selmon->pertag->curtag] = MAX(selmon->nmaster + arg->i, 0);
	arrange(selmon);
}

#ifdef XINERAMA
static int
isuniquegeom(XineramaScreenInfo *unique, size_t n, XineramaScreenInfo *info)
{
	while (n--)
		if (unique[n].x_org == info->x_org && unique[n].y_org == info->y_org
		&& unique[n].width == info->width && unique[n].height == info->height)
			return 0;
	return 1;
}
#endif /* XINERAMA */

void
keypress(XEvent *e)
{
	unsigned int i;
	KeySym keysym;
	XKeyEvent *ev;

	ev = &e->xkey;
	keysym = XKeycodeToKeysym(dpy, (KeyCode)ev->keycode, 0);
	/* a held key repeats as a release and a press at the same time, give or take a little */
	keyrepeat = ev->keycode == released.keycode && ev->time - released.time < 10;
	for (i = 0; i < LENGTH(keys); i++)
		if (keysym == keys[i].keysym
		&& CLEANMASK(keys[i].mod) == CLEANMASK(ev->state)
		&& keys[i].func)
			keys[i].func(&(keys[i].arg));
	keyrepeat = 0;
}

void
keyrelease(XEvent *e)
{
	released = e->xkey;
}

void
killclient(const Arg *arg)
{
	(void)arg;
	if (!selmon->sel)
		return;
	if (!sendevent(selmon->sel, wmatom[WMDelete])) {
		XGrabServer(dpy);
		XSetErrorHandler(xerrordummy);
		XSetCloseDownMode(dpy, DestroyAll);
		XKillClient(dpy, selmon->sel->win);
		XSync(dpy, False);
		XSetErrorHandler(xerror);
		XUngrabServer(dpy);
	}
}

void
manage(Window w, XWindowAttributes *wa)
{
	Client *c, *s, *t = NULL, *term = NULL;
	Window trans = None;
	XWindowChanges wc;

	c = ecalloc(1, sizeof(Client));
	c->win = w;
	c->pid = winpid(w);
	/* geometry */
	c->x = c->oldx = wa->x;
	c->y = c->oldy = wa->y;
	c->w = c->oldw = wa->width;
	c->h = c->oldh = wa->height;
	c->oldbw = wa->border_width;

	updatetitle(c);
	if (XGetTransientForHint(dpy, w, &trans) && (t = wintoclient(trans))) {
		c->mon = t->mon;
		c->tags = t->tags;
	} else {
		c->mon = selmon;
		applyrules(c);
		term = termforwin(c);
	}

	if (c->x + WIDTH(c) > c->mon->wx + c->mon->ww)
		c->x = c->mon->wx + c->mon->ww - WIDTH(c);
	if (c->y + HEIGHT(c) > c->mon->wy + c->mon->wh)
		c->y = c->mon->wy + c->mon->wh - HEIGHT(c);
	c->x = MAX(c->x, c->mon->wx);
	c->y = MAX(c->y, c->mon->wy);
	c->bw = borderpx;

	wc.border_width = c->bw;
	XConfigureWindow(dpy, w, CWBorderWidth, &wc);
	XSetWindowBorder(dpy, w, scheme[SchemeNorm][ColBorder].pixel);
	configure(c); /* propagates border_width, if size doesn't change */
	updatesizehints(c);
	updatewmhints(c);
	/* before updatewindowtype(), so initial fullscreen restores it on exit */
	if (!c->isfloating)
		c->isfloating = trans != None || c->isfixed;
	updatewindowtype(c);
	{
		int format;
		unsigned long *data, n, extra;
		Monitor *m;
		Atom atom;
		if (XGetWindowProperty(dpy, c->win, netatom[NetClientInfo], 0L, 2L, False, XA_CARDINAL,
				&atom, &format, &n, &extra, (unsigned char **)&data) == Success) {
			if (format == 32 && n == 2) {
				if (*data & TAGMASK)
					c->tags = *data & TAGMASK;
				for (m = mons; m; m = m->next) {
					if ((unsigned long)m->num == *(data+1)) {
						c->mon = m;
						break;
					}
				}
			}
			if (data)
				XFree(data);
		}
	}
	setclienttagprop(c);

	c->x = c->mon->mx + (c->mon->mw - WIDTH(c)) / 2;
	c->y = c->mon->my + (c->mon->mh - HEIGHT(c)) / 2;
	XSelectInput(dpy, w, EnterWindowMask|FocusChangeMask|PropertyChangeMask|StructureNotifyMask);
	grabbuttons(c, 0);
	if (c->isfloating)
		raiseclient(c);
	attach(c);
	attachstack(c);
	XChangeProperty(dpy, root, netatom[NetClientList], XA_WINDOW, 32, PropModeAppend,
		(unsigned char *) &(c->win), 1);
	XMoveResizeWindow(dpy, c->win, c->x + 2 * sw, c->y, c->w, c->h); /* some windows require this */
	setclientstate(c, NormalState);
	/* a new tile ends fullscreen where it shows up, not on other tags or monitors */
	if (c->noswallow || (!swallowfloating && c->isfloating))
		term = NULL;
	s = term ? term : c; /* a swallowed window shows up in its terminal's place */
	if (s->mon->sel && s->mon->sel->isfullscreen && !c->isfloating && ISVISIBLE(s))
		setfullscreen(s->mon->sel, 0);
	if (c->mon == selmon)
		unfocus(selmon->sel, 0);
	c->mon->sel = c;
	XMapWindow(dpy, c->win);
	if (term)
		swallow(term, c);
	arrange(c->mon);
	focus(NULL);
}

void
mappingnotify(XEvent *e)
{
	XMappingEvent *ev = &e->xmapping;
	unsigned int oldmask = numlockmask;
	Monitor *m;
	Client *c;

	XRefreshKeyboardMapping(ev);
	/* Also sent on every switch between slave keyboards, such as a physical one and
	 * xcape's XTEST device. The switcher reads keysyms and switchermod live, so it
	 * stays open. */
	if (ev->request != MappingPointer)
		grabkeys();
	if (numlockmask != oldmask)
		for (m = mons; m; m = m->next)
			for (c = m->clients; c; c = c->next)
				grabbuttons(c, c == selmon->sel);
}

void
maprequest(XEvent *e)
{
	static XWindowAttributes wa;
	XMapRequestEvent *ev = &e->xmaprequest;

	if (!XGetWindowAttributes(dpy, ev->window, &wa) || wa.override_redirect)
		return;
	/* a swallowed terminal stays hidden until its application is gone */
	if (!wintoclient(ev->window) && !swallowingclient(ev->window))
		manage(ev->window, &wa);
}

void
monocle(Monitor *m)
{
	int n;
	int oh, ov, ih, iv;
	Client *c;

	getgaps(m, &oh, &ov, &ih, &iv, &n);

	if (n > 0) /* override layout symbol */
		snprintf(m->ltsymbol, sizeof m->ltsymbol, "[%d]", n);
	for (c = nexttiled(m->clients); c; c = nexttiled(c->next))
		resize(c, m->wx + ov, m->wy + oh, m->ww - 2 * c->bw - 2 * ov, m->wh - 2 * c->bw - 2 * oh, 0);
}

void
motionnotify(XEvent *e)
{
	Monitor *m, *workmon, *target = NULL;
	XMotionEvent *ev = &e->xmotion;

	if (ev->window != root || ev->serial < motionbefore)
		return;
	m = pointtomon(ev->x_root, ev->y_root);
	workmon = recttomon(ev->x_root, ev->y_root, 1, 1);
	if (switcher.mon) {
		if (m != switcher.mon && m != pointermon)
			target = m;
	} else if (rootmotionmon && workmon != rootmotionmon) {
		target = workmon;
	}
	if (target) {
		unfocus(selmon->sel, 1);
		selmon = target;
		focus(NULL);
	}
	pointermon = m;
	rootmotionmon = workmon;
}

void
movemouse(const Arg *arg)
{
	(void)arg;
	int x, y, ocx, ocy, nx, ny;
	Client *c;
	Monitor *m;
	XEvent ev;
	Time lasttime = 0;

	slidestop(); /* nothing would draw it during the drag */
	if (!(c = selmon->sel))
		return;
	if (c->isfullscreen) /* no support moving fullscreen windows by mouse */
		return;
	restack(selmon);
	ocx = c->x;
	ocy = c->y;
	if (XGrabPointer(dpy, root, False, MOUSEMASK, GrabModeAsync, GrabModeAsync,
		None, cursor[CurMove]->cursor, CurrentTime) != GrabSuccess)
		return;
	if (!getrootptr(&x, &y)) {
		XUngrabPointer(dpy, CurrentTime);
		return;
	}
	do {
		XMaskEvent(dpy, MOUSEMASK|ExposureMask|SubstructureRedirectMask, &ev);
		switch(ev.type) {
		case ConfigureRequest:
		case Expose:
		case MapRequest:
			handler[ev.type](&ev);
			break;
		case MotionNotify:
			if ((ev.xmotion.time - lasttime) <= (Time)(1000 / refreshrate))
				continue;
			lasttime = ev.xmotion.time;

			nx = ocx + (ev.xmotion.x - x);
			ny = ocy + (ev.xmotion.y - y);
			if (abs(selmon->wx - nx) < snap)
				nx = selmon->wx;
			else if (abs((selmon->wx + selmon->ww) - (nx + WIDTH(c))) < snap)
				nx = selmon->wx + selmon->ww - WIDTH(c);
			if (abs(selmon->wy - ny) < snap)
				ny = selmon->wy;
			else if (abs((selmon->wy + selmon->wh) - (ny + HEIGHT(c))) < snap)
				ny = selmon->wy + selmon->wh - HEIGHT(c);
			if (!c->isfloating && selmon->lt[selmon->sellt]->arrange
			&& (abs(nx - c->x) > snap || abs(ny - c->y) > snap))
				togglefloating(NULL);
			if (!selmon->lt[selmon->sellt]->arrange || c->isfloating)
				resize(c, nx, ny, c->w, c->h, 1);
			break;
		}
		updatedim();
	} while (ev.type != ButtonRelease);
	XUngrabPointer(dpy, CurrentTime);
	if ((m = recttomon(c->x, c->y, c->w, c->h)) != selmon) {
		sendmon(c, m);
		selmon = m;
		focus(NULL);
	}
}

Client *
nexttiled(Client *c)
{
	for (; c && (c->isfloating || !ISVISIBLE(c)); c = c->next);
	return c;
}

void
pop(Client *c)
{
	detach(c);
	attach(c);
	focus(c);
	arrange(c->mon);
}

void
pushstack(const Arg *arg) {
	int i = stackpos(arg);
	Client *sel = selmon->sel, *c, *p;

	if(i < 0 || !sel)
		return;
	else if(i == 0) {
		detach(sel);
		attach(sel);
	}
	else {
		for(p = NULL, c = selmon->clients; c; p = c, c = c->next)
			if(!(i -= (ISVISIBLE(c) && c != sel)))
				break;
		c = c ? c : p;
		detach(sel);
		sel->next = c->next;
		c->next = sel;
	}
	arrange(selmon);
}

void
propertynotify(XEvent *e)
{
	Client *c;
	Window trans;
	XPropertyEvent *ev = &e->xproperty;
	char oldname[sizeof c->name];

	if ((ev->window == root) && (ev->atom == XA_WM_NAME)) {
		updatestatus();
	} else if (ev->window == root && ev->atom == sysmonatom) {
		if (showsysmon)
			updatesysmon();
	} else if ((c = wintoclient(ev->window))) {
		/* a deleted property is read back as absent */
		switch(ev->atom) {
		default: break;
		case XA_WM_TRANSIENT_FOR:
			if (!c->isfloating && (XGetTransientForHint(dpy, c->win, &trans)) &&
				(c->isfloating = (wintoclient(trans)) != NULL))
				arrange(c->mon);
			break;
		case XA_WM_NORMAL_HINTS:
			updatesizehints(c);
			break;
		case XA_WM_HINTS:
			updatewmhints(c);
			drawbars();
			break;
		}
		if (ev->atom == XA_WM_NAME || ev->atom == netatom[NetWMName]) {
			/* clients set both properties, and some repeat them: redraw once per change */
			strcpy(oldname, c->name);
			updatetitle(c);
			if (c == c->mon->sel && strcmp(oldname, c->name))
				drawbar(c->mon);
		}
		if (ev->atom == netatom[NetWMWindowType])
			updatewindowtype(c);
	}
}

void
quit(const Arg *arg)
{
	if(arg->i) restart = 1;
	running = 0;
}

static Monitor *
pointtomon(int x, int y)
{
	Monitor *m;

	for (m = mons; m; m = m->next)
		if (x >= m->mx && x < m->mx + m->mw && y >= m->my && y < m->my + m->mh)
			return m;
	return selmon;
}

Monitor *
recttomon(int x, int y, int w, int h)
{
	Monitor *m, *r = selmon;
	int a, area = 0;

	for (m = mons; m; m = m->next)
		if ((a = INTERSECT(x, y, w, h, m)) > area) {
			area = a;
			r = m;
		}
	return r;
}

void
resize(Client *c, int x, int y, int w, int h, int interact)
{
	if (applysizehints(c, &x, &y, &w, &h, interact))
		resizeclient(c, x, y, w, h);
}

void
resizeclient(Client *c, int x, int y, int w, int h)
{
	XWindowChanges wc;

	c->oldx = c->x; c->x = wc.x = x;
	c->oldy = c->y; c->y = wc.y = y;
	c->oldw = c->w; c->w = wc.width = w;
	c->oldh = c->h; c->h = wc.height = h;
	wc.border_width = c->bw;
	XConfigureWindow(dpy, c->win, CWX|CWY|CWWidth|CWHeight|CWBorderWidth, &wc);
	configure(c);
	dimdirty = 1;
	XSync(dpy, False);
}

/* Cover the monitor c is on now, keeping the geometry it returns to after fullscreen. */
void
refitfullscreen(Client *c)
{
	int x = c->oldx, y = c->oldy, w = c->oldw, h = c->oldh;

	resizeclient(c, c->mon->mx, c->mon->my, c->mon->mw, c->mon->mh);
	c->oldx = x;
	c->oldy = y;
	c->oldw = w;
	c->oldh = h;
}

static void
suppressenters(void)
{
	/* Suppress enter-driven focus in dispatch order: draining here can skip a queued switcher opener. */
	enterbefore = XNextRequest(dpy);
	XSync(dpy, False);
}

void
resizemouse(const Arg *arg)
{
	(void)arg;
	int ocx, ocy, nw, nh;
	Client *c;
	Monitor *m;
	XEvent ev;
	Time lasttime = 0;

	slidestop(); /* nothing would draw it during the drag */
	if (!(c = selmon->sel))
		return;
	if (c->isfullscreen) /* no support resizing fullscreen windows by mouse */
		return;
	restack(selmon);
	ocx = c->x;
	ocy = c->y;
	if (XGrabPointer(dpy, root, False, MOUSEMASK, GrabModeAsync, GrabModeAsync,
		None, cursor[CurResize]->cursor, CurrentTime) != GrabSuccess)
		return;
	XWarpPointer(dpy, None, c->win, 0, 0, 0, 0, c->w + c->bw - 1, c->h + c->bw - 1);
	do {
		XMaskEvent(dpy, MOUSEMASK|ExposureMask|SubstructureRedirectMask, &ev);
		switch(ev.type) {
		case ConfigureRequest:
		case Expose:
		case MapRequest:
			handler[ev.type](&ev);
			break;
		case MotionNotify:
			if ((ev.xmotion.time - lasttime) <= (Time)(1000 / refreshrate))
				continue;
			lasttime = ev.xmotion.time;

			nw = MAX(ev.xmotion.x - ocx - 2 * c->bw + 1, 1);
			nh = MAX(ev.xmotion.y - ocy - 2 * c->bw + 1, 1);
			if (c->mon->wx + nw >= selmon->wx && c->mon->wx + nw <= selmon->wx + selmon->ww
			&& c->mon->wy + nh >= selmon->wy && c->mon->wy + nh <= selmon->wy + selmon->wh)
			{
				if (!c->isfloating && selmon->lt[selmon->sellt]->arrange
				&& (abs(nw - c->w) > snap || abs(nh - c->h) > snap))
					togglefloating(NULL);
			}
			if (!selmon->lt[selmon->sellt]->arrange || c->isfloating)
				resize(c, c->x, c->y, nw, nh, 1);
			break;
		}
		updatedim();
	} while (ev.type != ButtonRelease);
	XWarpPointer(dpy, None, c->win, 0, 0, 0, 0, c->w + c->bw - 1, c->h + c->bw - 1);
	XUngrabPointer(dpy, CurrentTime);
	suppressenters();
	if ((m = recttomon(c->x, c->y, c->w, c->h)) != selmon) {
		sendmon(c, m);
		selmon = m;
		focus(NULL);
	}
}

static void
raiseclient(Client *c)
{
	/* a slide's sheet lies below the switcher */
	XWindowChanges wc = { .sibling = slide.win ? slide.win : switcher.win, .stack_mode = Below };

	if (wc.sibling)
		XConfigureWindow(dpy, c->win, CWSibling|CWStackMode, &wc);
	else
		XRaiseWindow(dpy, c->win);
}

void
restack(Monitor *m)
{
	Client *c;
	XWindowChanges wc;

	drawbar(m);
	if (!m->sel)
		return;
	if (m->sel->isfloating || !m->lt[m->sellt]->arrange)
		raiseclient(m->sel);
	if (m->lt[m->sellt]->arrange) {
		wc.stack_mode = Below;
		wc.sibling = m->barwin;
		for (c = m->stack; c; c = c->snext)
			if (!c->isfloating && ISVISIBLE(c)) {
				XConfigureWindow(dpy, c->win, CWSibling|CWStackMode, &wc);
				wc.sibling = c->win;
			}
	}
	suppressenters();
}

void
run(void)
{
	XEvent ev;
	struct pollfd fds[] = {
		{ .fd = ConnectionNumber(dpy), .events = POLLIN },
		{ .fd = sigusr2_fd(), .events = POLLIN },
	};

	/* main event loop */
	XSync(dpy, False);
	while (running) {
		if (sigusr2_dispatch(reloadcolors) < 0)
			die("dwm: signal dispatch:");
		/* before XPending: redrawing syncs with the server, which can queue events */
		checksysmon();
		/* XPending also drains events Xlib left queued in XCB, which poll cannot see. */
		while (XPending(dpy)) {
			XNextEvent(dpy, &ev);
			if (switcherxi && ev.type == switcherxkb) {
				if (((XkbEvent *)&ev)->any.xkb_type == XkbStateNotify)
					grabswitcherkey();
			} else if (ev.type < LASTEvent && handler[ev.type])
				handler[ev.type](&ev); /* call handler */
		}
		if (!running)
			break;
		if (sliderun())
			continue;
		if (dimdirty && !slide.mon) { /* a slide does this between its frames */
			updatedim();
			continue; /* its round trips can queue events */
		}
		/* looking for a shown frame can read an event into XCB's queue, where poll cannot see it */
		if (poll(fds, LENGTH(fds), slide.mon ? 4 : sysmontimeout()) < 0) {
			if (errno == EINTR)
				continue;
			die("dwm: poll:");
		}
		if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL))
			die("dwm: X connection closed");
	}
}

static void
reloadcolors(void)
{
	xrdb(NULL);
}

void
runAutostart(void) {
	int status = system("killall -q dwmblocks; dwmblocks &");

	(void)status;
}

void
scan(void)
{
	unsigned int i, num;
	Window d1, d2, *wins = NULL;
	XWindowAttributes wa;

	if (XQueryTree(dpy, root, &d1, &d2, &wins, &num)) {
		for (i = 0; i < num; i++) {
			if (!XGetWindowAttributes(dpy, wins[i], &wa)
			|| wa.override_redirect || XGetTransientForHint(dpy, wins[i], &d1))
				continue;
			if (wa.map_state == IsViewable || getstate(wins[i]) == IconicState)
				manage(wins[i], &wa);
		}
		for (i = 0; i < num; i++) { /* now the transients */
			if (!XGetWindowAttributes(dpy, wins[i], &wa))
				continue;
			if (XGetTransientForHint(dpy, wins[i], &d1)
			&& (wa.map_state == IsViewable || getstate(wins[i]) == IconicState))
				manage(wins[i], &wa);
		}
		if (wins)
			XFree(wins);
	}
}

void
sendmon(Client *c, Monitor *m)
{
	if (c->mon == m)
		return;
	switcherremoved(c->win);
	unfocus(c, 1);
	detach(c);
	detachstack(c);
	c->mon = m;
	c->tags = m->tagset[m->seltags] & ~SPTAGMASK; /* assign tags of target monitor */
	attach(c);
	attachstack(c);
	if (c->isfullscreen)
		refitfullscreen(c);
	setclienttagprop(c);
	focus(NULL);
	arrange(NULL);
}

void
setclientstate(Client *c, long state)
{
	long data[] = { state, None };

	XChangeProperty(dpy, c->win, wmatom[WMState], wmatom[WMState], 32,
		PropModeReplace, (unsigned char *)data, 2);
}

int
sendevent(Client *c, Atom proto)
{
	int n;
	Atom *protocols;
	int exists = 0;
	XEvent ev; /* sent to the client as a whole */

	memset(&ev, 0, sizeof ev);
	if (XGetWMProtocols(dpy, c->win, &protocols, &n)) {
		while (!exists && n--)
			exists = protocols[n] == proto;
		XFree(protocols);
	}
	if (exists) {
		ev.type = ClientMessage;
		ev.xclient.window = c->win;
		ev.xclient.message_type = wmatom[WMProtocols];
		ev.xclient.format = 32;
		ev.xclient.data.l[0] = proto;
		ev.xclient.data.l[1] = CurrentTime;
		XSendEvent(dpy, c->win, False, NoEventMask, &ev);
	}
	return exists;
}

void
setfocus(Client *c, int setinput)
{
	if (!c->neverfocus) {
		if (setinput)
			XSetInputFocus(dpy, c->win, RevertToPointerRoot, CurrentTime);
		XChangeProperty(dpy, root, netatom[NetActiveWindow],
			XA_WINDOW, 32, PropModeReplace,
			(unsigned char *) &(c->win), 1);
	}
	sendevent(c, wmatom[WMTakeFocus]);
}

/* replace only the fullscreen atom, keeping the client's other states */
void
setfullscreenstate(Client *c, int fullscreen)
{
	unsigned long i, n, j = 0;
	Atom *states = getatoms(c, netatom[NetWMState], &n);
	Atom *list = ecalloc(n + 1, sizeof(Atom));

	for (i = 0; i < n; i++)
		if (states[i] != netatom[NetWMFullscreen])
			list[j++] = states[i];
	if (fullscreen)
		list[j++] = netatom[NetWMFullscreen];
	XChangeProperty(dpy, c->win, netatom[NetWMState], XA_ATOM, 32,
		PropModeReplace, (unsigned char *)list, j);
	free(list);
	if (states)
		XFree(states);
}

void
setfullscreen(Client *c, int fullscreen)
{
	if (fullscreen && !c->isfullscreen) {
		if (lockfullscreen && c->win == switcher.origin)
			switchercancel();
		setfullscreenstate(c, 1);
		c->isfullscreen = 1;
		c->oldstate = c->isfloating;
		c->oldbw = c->bw;
		c->bw = 0;
		c->isfloating = 1;
		resizeclient(c, c->mon->mx, c->mon->my, c->mon->mw, c->mon->mh);
		raiseclient(c);
	} else if (!fullscreen && c->isfullscreen){
		setfullscreenstate(c, 0);
		c->isfullscreen = 0;
		c->isfloating = c->oldstate;
		c->bw = c->oldbw;
		c->x = c->oldx;
		c->y = c->oldy;
		c->w = c->oldw;
		c->h = c->oldh;
		resizeclient(c, c->x, c->y, c->w, c->h);
		arrange(c->mon);
	}
}

int
stackpos(const Arg *arg) {
	int n, i;
	Client *c, *l;

	if(!selmon->clients)
		return -1;

	if(arg->i == PREVSEL || ISINC(arg->i)) {
		if(arg->i == PREVSEL)
			for(l = selmon->stack; l && (!ISVISIBLE(l) || l == selmon->sel); l = l->snext);
		else
			l = selmon->sel;
		if(!l)
			return -1;
		for(i = 0, c = selmon->clients; c != l; i += ISVISIBLE(c) ? 1 : 0, c = c->next);
		if(arg->i == PREVSEL)
			return i;
		for(n = i; c; n += ISVISIBLE(c) ? 1 : 0, c = c->next);
		return n ? MOD(i + GETINC(arg->i), n) : -1; /* no window is visible */
	}
	else if(arg->i < 0) {
		for(i = 0, c = selmon->clients; c; i += ISVISIBLE(c) ? 1 : 0, c = c->next);
		return MAX(i + arg->i, 0);
	}
	else
		return arg->i;
}

void
setlayout(const Arg *arg)
{
	if (!arg || !arg->v || arg->v != selmon->lt[selmon->sellt])
		selmon->sellt = selmon->pertag->sellts[selmon->pertag->curtag] ^= 1;
	if (arg && arg->v)
		selmon->lt[selmon->sellt] = selmon->pertag->ltidxs[selmon->pertag->curtag][selmon->sellt] = (Layout *)arg->v;
	strncpy(selmon->ltsymbol, selmon->lt[selmon->sellt]->symbol, sizeof selmon->ltsymbol);
	if (selmon->sel)
		arrange(selmon);
	else
		drawbar(selmon);
}

/* arg > 1.0 will set mfact absolutely */
void
setmfact(const Arg *arg)
{
	float f;

	if (!arg || !selmon->lt[selmon->sellt]->arrange)
		return;
	f = adjustmfact(selmon->mfact, arg->f, selmon->lt[selmon->sellt]->arrange);
	if (f < 0.05 || f > 0.95)
		return;
	selmon->mfact = selmon->pertag->mfacts[selmon->pertag->curtag] = f;
	arrange(selmon);
}

void
setup(void)
{
	int event, error, major = 2, minor = 0;
	size_t i;
	XkbDeviceInfoPtr keyboard;
	XSetWindowAttributes wa;
	Atom utf8string;

	/* clean up any zombies immediately */
	sigchld(0);
	if (sigusr2_setup() < 0)
		die("dwm: SIGUSR2 setup:");

	signal(SIGHUP, sighup);
	signal(SIGTERM, sigterm);

	/* init screen */
	screen = DefaultScreen(dpy);
	sw = DisplayWidth(dpy, screen);
	sh = DisplayHeight(dpy, screen);
	root = RootWindow(dpy, screen);
	drw = drw_create(dpy, screen, root, sw, sh);
	if (!drw_fontset_create(drw, fonts, LENGTH(fonts)))
		die("no fonts could be loaded.");
	selfonts = createselfonts();
	lrpad = drw->fonts->h;
	bh = drw->fonts->h + 2;
	updategeom();
	/* init atoms */
	utf8string = XInternAtom(dpy, "UTF8_STRING", False);
	wmatom[WMProtocols] = XInternAtom(dpy, "WM_PROTOCOLS", False);
	wmatom[WMDelete] = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
	wmatom[WMState] = XInternAtom(dpy, "WM_STATE", False);
	wmatom[WMTakeFocus] = XInternAtom(dpy, "WM_TAKE_FOCUS", False);
	netatom[NetActiveWindow] = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
	netatom[NetSupported] = XInternAtom(dpy, "_NET_SUPPORTED", False);
	netatom[NetWMName] = XInternAtom(dpy, "_NET_WM_NAME", False);
	netatom[NetWMState] = XInternAtom(dpy, "_NET_WM_STATE", False);
	netatom[NetWMCheck] = XInternAtom(dpy, "_NET_SUPPORTING_WM_CHECK", False);
	netatom[NetWMFullscreen] = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
	netatom[NetWMWindowType] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
	netatom[NetWMWindowTypeDialog] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);
	netatom[NetClientList] = XInternAtom(dpy, "_NET_CLIENT_LIST", False);
	netatom[NetClientInfo] = XInternAtom(dpy, "_NET_CLIENT_INFO", False);
	sysmonatom = XInternAtom(dpy, SYSMON_ATOM, False);
	sysmonenabledatom = XInternAtom(dpy, SYSMON_ENABLED_ATOM, False);
	opacityatom = XInternAtom(dpy, "_NET_WM_WINDOW_OPACITY", False);
	{
		char name[32];
		int shapemajor, shapeminor;

		snprintf(name, sizeof name, "_NET_WM_CM_S%d", screen);
		cmatom = XInternAtom(dpy, name, False);
		/* without an input shape (Shape 1.1) the sheet would swallow every click */
		dimsupported = XShapeQueryVersion(dpy, &shapemajor, &shapeminor)
			&& (shapemajor > 1 || shapeminor >= 1);
	}
	/* init cursors */
	cursor[CurNormal] = drw_cur_create(drw, XC_left_ptr);
	cursor[CurResize] = drw_cur_create(drw, XC_sizing);
	cursor[CurMove] = drw_cur_create(drw, XC_fleur);
	/* init appearance */
	lightbar = lightbarpalette();
	scheme = ecalloc(LENGTH(colors), sizeof(Clr *));
	for (i = 0; i < LENGTH(colors); i++) {
		if (!(scheme[i] = createscheme(i, lightbar, 1))) {
			while (i > 0)
				drw_scm_free(drw, scheme[--i], 3);
			free(scheme);
			die("error, cannot allocate color scheme");
		}
	}
	strcpy(appliedfg, normfgcolor);
	strcpy(appliedbg, normbgcolor);
	strcpy(appliedswitcherfg, switcherfgcolor);
	strcpy(appliedswitcherbg, switcherbgcolor);
	appliedswitcheropacity = switcheropacity;
	appliedbaropacity = baropacity;
	/* init bars */
	updatebars();
	updatestatus();
	/* supporting window for NetWMCheck */
	wmcheckwin = XCreateSimpleWindow(dpy, root, 0, 0, 1, 1, 0, 0, 0);
	XChangeProperty(dpy, wmcheckwin, netatom[NetWMCheck], XA_WINDOW, 32,
		PropModeReplace, (unsigned char *) &wmcheckwin, 1);
	XChangeProperty(dpy, wmcheckwin, netatom[NetWMName], utf8string, 8,
		PropModeReplace, (unsigned char *) "dwm", 3);
	XChangeProperty(dpy, root, netatom[NetWMCheck], XA_WINDOW, 32,
		PropModeReplace, (unsigned char *) &wmcheckwin, 1);
	/* EWMH support per view */
	XChangeProperty(dpy, root, netatom[NetSupported], XA_ATOM, 32,
		PropModeReplace, (unsigned char *) netatom, NetLast);
	XDeleteProperty(dpy, root, netatom[NetClientList]);
	XDeleteProperty(dpy, root, netatom[NetClientInfo]);
	applysysmon();
	/* select events */
	wa.cursor = cursor[CurNormal]->cursor;
	wa.event_mask = SubstructureRedirectMask|SubstructureNotifyMask
		|ButtonPressMask|PointerMotionMask|EnterWindowMask
		|LeaveWindowMask|StructureNotifyMask|PropertyChangeMask;
	XChangeWindowAttributes(dpy, root, CWEventMask|CWCursor, &wa);
	XSelectInput(dpy, root, wa.event_mask);
	/* XI2 marks repeat presses; Shape 1.1 makes the panel transparent to input. */
	if (!XQueryExtension(dpy, "XInputExtension", &switcherxi, &event, &error)
	|| XIQueryVersion(dpy, &major, &minor) != Success
	|| !XShapeQueryVersion(dpy, &major, &minor) || (major == 1 && minor < 1)
	|| !XkbQueryExtension(dpy, NULL, &switcherxkb, NULL, NULL, NULL)
	|| !XkbSelectEventDetails(dpy, XkbUseCoreKbd, XkbStateNotify, XkbGroupStateMask, XkbGroupStateMask)
	|| !(keyboard = XkbGetDeviceInfo(dpy, 0, XkbUseCoreKbd, XkbDfltXIClass, XkbDfltXIId)))
		switcherxi = 0;
	else {
		switcherkeyboard = keyboard->device_spec;
		XkbFreeDeviceInfo(keyboard, XkbXI_AllDeviceFeaturesMask, True);
	}
	grabkeys();
	focus(NULL);
}

void
seturgent(Client *c, int urg)
{
	XWMHints *wmh;

	c->isurgent = urg;
	if (!(wmh = XGetWMHints(dpy, c->win)))
		return;
	wmh->flags = urg ? (wmh->flags | XUrgencyHint) : (wmh->flags & ~XUrgencyHint);
	XSetWMHints(dpy, c->win, wmh);
	XFree(wmh);
}

void
showhide(Client *c)
{
	if (!c)
		return;
	if (ISVISIBLE(c)) {
		if ((c->tags & SPTAGMASK) && c->isfloating) {
			c->x = c->mon->wx + (c->mon->ww / 2 - WIDTH(c) / 2);
			c->y = c->mon->wy + (c->mon->wh / 2 - HEIGHT(c) / 2);
		}
		/* show clients top down */
		XMoveWindow(dpy, c->win, c->x, c->y);
		if ((!c->mon->lt[c->mon->sellt]->arrange || c->isfloating) && !c->isfullscreen)
			resize(c, c->x, c->y, c->w, c->h, 0);
		showhide(c->snext);
	} else {
		/* hide clients bottom up */
		showhide(c->snext);
		XMoveWindow(dpy, c->win, WIDTH(c) * -2, c->y);
	}
}

void
sighup(int unused)
{
	(void)unused;
	Arg a = {.i = 1};
	quit(&a);
}

void
sigterm(int unused)
{
	(void)unused;
	Arg a = {.i = 0};
	quit(&a);
}

#ifndef __OpenBSD__
void
sigdwmblocks(const Arg *arg)
{
	union sigval sv;
	sv.sival_int = 0 | (dwmblockssig << 8) | arg->i;
	if (!dwmblockspid || !isdwmblocks(dwmblockspid))
		if (getdwmblockspid() == -1)
			return;

	if (sigqueue(dwmblockspid, SIGUSR1, sv) == -1) {
		if (errno == ESRCH) {
			if (!getdwmblockspid())
				sigqueue(dwmblockspid, SIGUSR1, sv);
		}
	}
}
#endif

void
sigchld(int unused)
{
	(void)unused;
	int saved_errno = errno;

	if (signal(SIGCHLD, sigchld) == SIG_ERR)
		die("can't install SIGCHLD handler:");
	while (0 < waitpid(-1, NULL, WNOHANG));
	errno = saved_errno;
}

extern char **environ;

void
spawn(const Arg *arg)
{
	char **argv = (char **)arg->v;
	posix_spawnattr_t attr;
	int error;

	if (!(error = posix_spawnattr_init(&attr))) {
#ifdef POSIX_SPAWN_SETSID
		/* a session of its own: signals for dwm's terminal or process group are not for it */
		posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID);
#endif
		error = posix_spawnp(NULL, argv[0], NULL, &attr, argv, environ);
		posix_spawnattr_destroy(&attr);
	}
	if (error)
		fprintf(stderr, "dwm: cannot run '%s': %s\n", argv[0], strerror(error));
}

void
setclienttagprop(Client *c)
{
	long data[] = { (long) c->tags, (long) c->mon->num };
	XChangeProperty(dpy, c->win, netatom[NetClientInfo], XA_CARDINAL, 32,
			PropModeReplace, (unsigned char *) data, 2);
}

static int
switchereligible(Client *c)
{
	return ISVISIBLE(c) || (c->tags & TAGMASK & ~SPTAGMASK);
}

static void
switcherremoved(Window win)
{
	size_t i;

	for (i = 0; i < switcher.count; i++)
		if (switcher.rows[i].win == win) {
			switchercancel();
			return;
		}
}

static void
switcherwatch(int enable)
{
	unsigned char bits[XIMaskLen(XI_FocusOut)] = {0};
	XIEventMask mask = { switcherkeyboard, sizeof bits, bits };

	if (enable)
		XISetMask(bits, XI_FocusOut);
	XISelectEvents(dpy, switcher.focus > PointerRoot ? switcher.focus : root, &mask, 1);
}

static void
switcherclose(void)
{
	switcherwatch(0);
	if (switcher.win)
		XDestroyWindow(dpy, switcher.win);
	free(switcher.rows);
	memset(&switcher, 0, sizeof switcher);
}

static void
switcherungrab(void)
{
	switcherungrabserial = XNextRequest(dpy);
	XIUngrabDevice(dpy, switcherkeyboard, CurrentTime);
}

static void
switchercancel(void)
{
	if (switcher.mon) {
		switcherungrab();
		switcherclose();
	}
}

static void
switchercommit(void)
{
	Monitor *m = switcher.mon;
	Window win = switcher.rows[switcher.selected].win, actualfocus;
	XWindowAttributes wa;
	Client *c;
	unsigned int normal;

	if (XIGetFocus(dpy, switcherkeyboard, &actualfocus) != Success
	|| actualfocus != switcher.focus || m != selmon
	|| (m->sel && m->sel->isfullscreen && lockfullscreen)
	|| !(c = wintoclient(win)) || c->mon != m || !switchereligible(c)
	|| !XGetWindowAttributes(dpy, win, &wa) || wa.map_state != IsViewable) {
		switchercancel();
		return;
	}
	if (!c->neverfocus) {
		xcb_void_cookie_t cookie = xcb_set_input_focus_checked(xcon, XCB_INPUT_FOCUS_POINTER_ROOT,
		                                                      win, XCB_CURRENT_TIME);
		xcb_generic_error_t *error = xcb_request_check(xcon, cookie);

		if (error) {
			free(error);
			switchercancel();
			return;
		}
	}
	switcherclose();
	if (!ISVISIBLE(c)) {
		normal = c->tags & TAGMASK & ~SPTAGMASK;
		viewmask(normal & -normal, c);
	} else {
		focusclient(c, 0);
		restack(m);
	}
	switcherungrab();
}

static void
switcherdraw(void)
{
	unsigned int oldw = drw->w, oldh = drw->h, w = switcher.width;
	unsigned int h = switcher.shown * switcher.rowheight;
	size_t i, j, used;
	int written;
	char label[512];
	const char *sep;
	struct SwitcherRow *row;

	if (switcher.selected < switcher.first)
		switcher.first = switcher.selected;
	else if (switcher.selected >= switcher.first + switcher.shown)
		switcher.first = switcher.selected - switcher.shown + 1;
	if (w > oldw || h > oldh)
		drw_resize(drw, w, h);
	drw_setscheme(drw, scheme[SchemeSwitcher]);
	for (i = 0; i < switcher.shown; i++) {
		row = &switcher.rows[switcher.first + i];
		label[0] = '[';
		used = 1;
		sep = "";
		for (j = 0; j < NUMTAGS; j++) {
			if (!(row->tags & (1U << j)))
				continue;
			written = snprintf(label + used, sizeof label - used, "%s%s", sep,
			                   j < LENGTH(tags) ? tags[j] : scratchpads[j - LENGTH(tags)].name);
			if (written < 0 || (size_t)written >= sizeof label - used)
				break;
			used += written;
			sep = ", ";
		}
		snprintf(label + used, sizeof label - used, "]  %s", row->title);
		drw_text(drw, 0, i * switcher.rowheight, w, switcher.rowheight, lrpad,
		         label, switcher.first + i == switcher.selected);
	}
	drw_map(drw, switcher.win, 0, 0, w, h);
	if (w > oldw || h > oldh)
		drw_resize(drw, oldw, oldh);
}

static void
switcherstart(XIDeviceEvent *ev)
{
	Monitor *m = selmon;
	Client *c;
	XSetWindowAttributes wa = {
		.override_redirect = True,
		.event_mask = ExposureMask,
		.background_pixel = scheme[SchemeSwitcher][ColBg].pixel,
		.border_pixel = scheme[SchemeSwitcher][ColBorder].pixel
	};
	unsigned char bits[XIMaskLen(XI_KeyRelease)] = {0};
	XIEventMask mask = { ev->deviceid, sizeof bits, bits };
	size_t count = 0, i;
	int w, h, rowheight = bh + 6;

	if (ev->flags & XIKeyRepeat || CLEANMASK(ev->mods.effective) != switchermod
	|| !(ev->mods.base & switchermod) || m->mw < 3 || m->mh < rowheight + 2
	|| (m->sel && m->sel->isfullscreen && lockfullscreen))
		goto refuse;
	for (c = m->stack; c; c = c->snext)
		if (switchereligible(c))
			count++;
	if (!count)
		goto refuse;
	XISetMask(bits, XI_KeyPress);
	XISetMask(bits, XI_KeyRelease);
	/* Replacing the passive grab prevents the key release from ending navigation. */
	if (XIGetFocus(dpy, ev->deviceid, &switcher.focus) != Success
	|| XIGrabDevice(dpy, ev->deviceid, root, ev->time, None, GrabModeSync,
	                GrabModeAsync, False, &mask) != GrabSuccess)
		goto refuse;
	switcher.mon = m;
	switcher.origin = m->sel ? m->sel->win : None;
	switcherwatch(1);

	switcher.rows = ecalloc(count, sizeof *switcher.rows);
	switcher.count = count;
	for (i = 0, c = m->stack; c; c = c->snext) {
		if (!switchereligible(c))
			continue;
		switcher.rows[i].win = c->win;
		switcher.rows[i].tags = c->tags;
		memcpy(switcher.rows[i++].title, c->name, sizeof c->name);
	}
	switcher.selected = count > 1 && m->sel && switcher.rows[0].win == m->sel->win;
	switcher.width = w = MIN(640, MAX(3, m->mw * 3 / 4)) - 2;
	switcher.rowheight = rowheight;
	switcher.shown = MIN(count, (size_t)MAX(1, (m->mh * 3 / 4 - 2) / rowheight));
	h = switcher.shown * rowheight;
	switcher.win = XCreateWindow(dpy, root, m->mx + (m->mw - w - 2) / 2,
	                            m->my + (m->mh - h - 2) / 2, w, h, 1,
	                            CopyFromParent, InputOutput, CopyFromParent,
	                            CWOverrideRedirect|CWEventMask|CWBackPixel|CWBorderPixel, &wa);
	updateswitcheropacity();
	/* Opening or dismissing under the pointer must not generate focus-follows-mouse. */
	XShapeCombineRectangles(dpy, switcher.win, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
	XMapRaised(dpy, switcher.win);
	switcherdraw();
	return;

refuse:
	XIUngrabDevice(dpy, ev->deviceid, ev->time);
}

static void
switcherevent(XEvent *e)
{
	XGenericEventCookie *cookie = &e->xcookie;
	XIDeviceEvent *ev;
	KeySym sym;
	XkbStateRec state;

	if (!switcherxi || cookie->extension != switcherxi || !XGetEventData(dpy, cookie))
		return;
	if (cookie->evtype == XI_FocusOut) {
		XIFocusOutEvent *out = cookie->data;
		if (switcher.mon
		&& out->event == (switcher.focus > PointerRoot ? switcher.focus : root)
		&& (out->mode == XINotifyNormal || out->mode == XINotifyWhileGrabbed)
		&& out->detail != XINotifyPointer)
			switchercancel();
		goto done;
	}
	if (cookie->evtype != XI_KeyPress && cookie->evtype != XI_KeyRelease)
		goto done;
	ev = cookie->data;
	if (ev->serial < switcherungrabserial)
		goto done;
	switcherungrabserial = 0;
	sym = switcherkeysym((KeyCode)ev->detail, ev->group.effective);
	if (!switcher.mon) {
		if (ev->evtype == XI_KeyPress && sym == switcherkey)
			switcherstart(ev);
		else if (ev->evtype == XI_KeyPress)
			XIAllowEvents(dpy, ev->deviceid, XIReplayDevice, ev->time);
	} else if (ev->evtype == XI_KeyRelease) {
		if (XkbGetState(dpy, ev->deviceid, &state) != Success)
			switchercancel();
		else if (!(state.base_mods & switchermod))
			switchercommit();
	} else if ((sym == switcherkey && CLEANMASK(ev->mods.effective) == (switchermod | ShiftMask))
	           || (sym == XK_Escape && switcherkey != XK_Escape)) {
		switchercancel();
	} else if (sym == XK_j || (sym == switcherkey && !(ev->flags & XIKeyRepeat)
	           && CLEANMASK(ev->mods.effective) == switchermod && (ev->mods.base & switchermod))) {
		switcher.selected = (switcher.selected + 1) % switcher.count;
		switcherdraw();
	} else if (sym == XK_k) {
		switcher.selected = switcher.selected ? switcher.selected - 1 : switcher.count - 1;
		switcherdraw();
	}
	if (switcher.mon)
		XIAllowEvents(dpy, ev->deviceid, XISyncDevice, ev->time);
done:
	XFreeEventData(dpy, cookie);
}

void
tag(const Arg *arg)
{
	Client *c;
	unsigned int newtags = arg->ui & TAGMASK;

	/* "every tag" does not make a window a scratchpad */
	if (newtags & ~SPTAGMASK)
		newtags &= ~SPTAGMASK;
	if (selmon->sel && newtags) {
		c = selmon->sel;
		c->tags = newtags;
		setclienttagprop(c);
		focus(NULL);
		arrange(selmon);
	}
}

void
tagmon(const Arg *arg)
{
	if (!selmon->sel || !mons->next)
		return;
	sendmon(selmon->sel, dirtomon(arg->i));
}

void
togglebar(const Arg *arg)
{
	(void)arg;
	selmon->showbar = selmon->pertag->showbars[selmon->pertag->curtag] = !selmon->showbar;
	updatebarpos(selmon);
	XMoveResizeWindow(dpy, selmon->barwin, selmon->wx, selmon->by, selmon->ww, bh);
	arrange(selmon);
}

void
togglefloating(const Arg *arg)
{
	(void)arg;
	if (!selmon->sel)
		return;
	if (selmon->sel->isfullscreen) /* no support for fullscreen windows */
		return;
	selmon->sel->isfloating = !selmon->sel->isfloating || selmon->sel->isfixed;
	if (selmon->sel->isfloating)
		resize(selmon->sel, selmon->sel->x, selmon->sel->y,
			selmon->sel->w, selmon->sel->h, 0);
	arrange(selmon);
}

void
togglefullscr(const Arg *arg)
{
	(void)arg;
  if(selmon->sel)
    setfullscreen(selmon->sel, !selmon->sel->isfullscreen);
}

void
togglesticky(const Arg *arg)
{
	(void)arg;
	if (!selmon->sel)
		return;
	selmon->sel->issticky = !selmon->sel->issticky;
	focus(NULL); /* it may be hidden now */
	arrange(selmon);
}

void
togglescratch(const Arg *arg)
{
	Client *c;
	unsigned int scratchtag = SPTAG(arg->ui);
	Arg sparg = {.v = scratchpads[arg->ui].cmd};

	for (c = selmon->clients; c && !(c->tags & scratchtag); c = c->next);
	if (c) {
		unsigned int newtagset = selmon->tagset[selmon->seltags] ^ scratchtag;
		if (newtagset) {
			selmon->tagset[selmon->seltags] = newtagset;
			focus(NULL);
			arrange(selmon);
		}
		if (ISVISIBLE(c)) {
			focus(c);
			restack(selmon);
		}
	} else {
		selmon->tagset[selmon->seltags] |= scratchtag;
		spawn(&sparg);
	}
}

void
toggletag(const Arg *arg)
{
	unsigned int newtags;

	if (!selmon->sel)
		return;
	newtags = selmon->sel->tags ^ (arg->ui & TAGMASK);
	if (newtags) {
		selmon->sel->tags = newtags;
		setclienttagprop(selmon->sel);
		focus(NULL);
		arrange(selmon);
	}
}

static void
applypertag(Client *target)
{
	Pertag *p = selmon->pertag;
	unsigned int tag = p->curtag;

	selmon->nmaster = p->nmasters[tag];
	selmon->mfact = p->mfacts[tag];
	selmon->sellt = p->sellts[tag];
	selmon->lt[0] = p->ltidxs[tag][0];
	selmon->lt[1] = p->ltidxs[tag][1];

	if (selmon->showbar != p->showbars[tag])
		togglebar(NULL);

	focusclient(target, !target);
	arrange(selmon);
	if (slide.mon == selmon && selmon->tagset[selmon->seltags] != 1u << slide.target)
		slidestop(); /* any other view shows at once */
}

void
toggleview(const Arg *arg)
{
	unsigned int newtagset = selmon->tagset[selmon->seltags] ^ (arg->ui & TAGMASK);
	int i;

	/* scratchpad tags have no per-tag slot; keep at least one normal tag */
	if (newtagset & ~SPTAGMASK) {
		selmon->tagset[selmon->seltags] = newtagset;

		if (newtagset == ~0U) {
			selmon->pertag->prevtag = selmon->pertag->curtag;
			selmon->pertag->curtag = 0;
		}

		/* test if the user did not select the same tag */
		if (!selmon->pertag->curtag || !(newtagset & 1 << (selmon->pertag->curtag - 1))) {
			selmon->pertag->prevtag = selmon->pertag->curtag;
			for (i = 0; !(newtagset & 1 << i); i++) ;
			selmon->pertag->curtag = i + 1;
		}

		applypertag(NULL);
	}
}

void
unfocus(Client *c, int setfocus)
{
	if (!c)
		return;
	grabbuttons(c, 0);
	XSetWindowBorder(dpy, c->win, scheme[SchemeNorm][ColBorder].pixel);
	if (setfocus) {
		XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
		XDeleteProperty(dpy, root, netatom[NetActiveWindow]);
	}
}

void
unmanage(Client *c, int destroyed)
{
	Monitor *m = c->mon;
	XWindowChanges wc;

	switcherremoved(c->win);
	if (c->swallowing) {
		unswallow(c);
		return;
	}

	Client *s = swallowingclient(c->win);
	if (s) {
		free(s->swallowing);
		s->swallowing = NULL;
		arrange(s->mon); /* the swallowed client's own monitor may be gone */
		focus(NULL);
		return;
	}

	detach(c);
	detachstack(c);
	if (!destroyed) {
		wc.border_width = c->oldbw;
		XGrabServer(dpy); /* avoid race conditions */
		XSetErrorHandler(xerrordummy);
		XSelectInput(dpy, c->win, NoEventMask);
		XConfigureWindow(dpy, c->win, CWBorderWidth, &wc); /* restore border */
		XUngrabButton(dpy, AnyButton, AnyModifier, c->win);
		setclientstate(c, WithdrawnState);
		XSync(dpy, False);
		XSetErrorHandler(xerror);
		XUngrabServer(dpy);
	}
	free(c);

	arrange(m);
	focus(NULL);
	updateclientlist();
}

void
unmapnotify(XEvent *e)
{
	Client *c;
	XUnmapEvent *ev = &e->xunmap;

	if ((c = wintoclient(ev->window))) {
		if (ev->send_event)
			setclientstate(c, WithdrawnState);
		else
			unmanage(c, 0);
	}
	dimdirty = 1; /* a closed menu leaves a hole in the sheet */
}

/* Darken every visible window but the focused and fullscreen ones: one black,
 * click-through sheet above the top client, shaped to what is to be dimmed. */
static void
updatedim(void)
{
	Window d1, d2, top = None, *wins = NULL;
	unsigned int i, num;
	unsigned long opacity = 0xffffffffULL * inactivedim / 100;
	XWindowChanges wc = { .stack_mode = Above };
	XSetWindowAttributes wa = { .override_redirect = True };
	XWindowAttributes other;
	XClassHint ch = { "dwm-dim", "dwm-dim" };
	Region dim, one;
	Monitor *m;
	Client *c;

	if (!dimdirty)
		return;
	dimdirty = 0;
	/* with no compositor the sheet would be solid black */
	if (!inactivedim || !dimsupported || XGetSelectionOwner(dpy, cmatom) == None) {
		if (dimwin)
			XUnmapWindow(dpy, dimwin);
		return;
	}
	dim = XCreateRegion();
	if (XQueryTree(dpy, root, &d1, &d2, &wins, &num)) {
		XSetErrorHandler(xerrordummy); /* a menu can vanish while being queried */
		for (i = 0; i < num; i++) { /* bottom to top */
			XRectangle r;
			int bright = 0;

			if ((c = wintoclient(wins[i])) && ISVISIBLE(c)) {
				r = (XRectangle){ c->x, c->y, WIDTH(c), HEIGHT(c) };
				bright = c == selmon->sel || c->isfullscreen;
				top = c->win;
			} else {
				for (m = mons; m && m->barwin != wins[i]; m = m->next);
				if (m)
					r = (XRectangle){ m->wx, m->by, m->ww, bh };
				else if (wins[i] != dimwin && wins[i] != slide.win
				&& XGetWindowAttributes(dpy, wins[i], &other)
				&& other.override_redirect && other.class == InputOutput
				&& other.map_state == IsViewable) /* menus, notifications */
					r = (XRectangle){ other.x, other.y, other.width + 2 * other.border_width,
					                  other.height + 2 * other.border_width };
				else
					continue;
				bright = 1;
			}
			one = XCreateRegion();
			XUnionRectWithRegion(&r, one, one);
			if (bright)
				XSubtractRegion(dim, one, dim);
			else
				XUnionRegion(dim, one, dim);
			XDestroyRegion(one);
		}
		XSync(dpy, False);
		XSetErrorHandler(xerror);
		if (wins)
			XFree(wins);
	}
	if (XEmptyRegion(dim)) {
		if (dimwin)
			XUnmapWindow(dpy, dimwin);
	} else {
		if (!dimwin) {
			wa.background_pixel = BlackPixel(dpy, screen);
			dimwin = XCreateWindow(dpy, root, 0, 0, sw, sh, 0, CopyFromParent,
				InputOutput, CopyFromParent, CWOverrideRedirect|CWBackPixel, &wa);
			XSetClassHint(dpy, dimwin, &ch);
			XShapeCombineRectangles(dpy, dimwin, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
		}
		XChangeProperty(dpy, dimwin, opacityatom, XA_CARDINAL, 32,
		                PropModeReplace, (const unsigned char *)&opacity, 1);
		XShapeCombineRegion(dpy, dimwin, ShapeBounding, 0, 0, dim, ShapeSet);
		wc.width = sw;
		wc.height = sh;
		wc.sibling = top;
		XConfigureWindow(dpy, dimwin, CWWidth|CWHeight|CWSibling|CWStackMode, &wc);
		XMapWindow(dpy, dimwin);
	}
	XDestroyRegion(dim);
}

void
updatebars(void)
{
	Monitor *m;
	XSetWindowAttributes wa = {
		.override_redirect = True,
		.background_pixmap = ParentRelative,
		.event_mask = ButtonPressMask|ExposureMask
	};
	XClassHint ch = {"dwm", "dwm"};
	for (m = mons; m; m = m->next) {
		if (m->barwin)
			continue;
		m->barwin = XCreateWindow(dpy, root, m->wx, m->by, m->ww, bh, 0, DefaultDepth(dpy, screen),
				CopyFromParent, DefaultVisual(dpy, screen),
				CWOverrideRedirect|CWBackPixmap|CWEventMask, &wa);
		XDefineCursor(dpy, m->barwin, cursor[CurNormal]->cursor);
		updatebaropacity(m);
		XMapRaised(dpy, m->barwin);
		XSetClassHint(dpy, m->barwin, &ch);
	}
}

void
updatebarpos(Monitor *m)
{
	m->wy = m->my;
	m->wh = m->mh;
	if (m->showbar) {
		m->wh -= bh;
		m->by = m->topbar ? m->wy : m->wy + m->wh;
		m->wy = m->topbar ? m->wy + bh : m->wy;
	} else
		m->by = -bh;
}

void
updateclientlist(void)
{
	Client *c;
	Monitor *m;
	Window *wins;
	int n = 0;

	for (m = mons; m; m = m->next)
		for (c = m->clients; c; c = c->next)
			n++;
	/* in one request, so that no reader sees a partial list */
	wins = ecalloc(n + 1, sizeof *wins);
	for (n = 0, m = mons; m; m = m->next)
		for (c = m->clients; c; c = c->next)
			wins[n++] = c->win;
	XChangeProperty(dpy, root, netatom[NetClientList], XA_WINDOW, 32,
		PropModeReplace, (unsigned char *)wins, n);
	free(wins);
}

int
updategeom(void)
{
	int dirty = 0;

#ifdef XINERAMA
	int nn = 0;
	XineramaScreenInfo *info = XineramaIsActive(dpy) ? XineramaQueryScreens(dpy, &nn) : NULL;

	/* the last output can go between the two requests: never end up without a monitor */
	if (info && nn > 0) {
		int i, j, n;
		Client *c;
		Monitor *m;
		XineramaScreenInfo *unique = NULL;

		for (n = 0, m = mons; m; m = m->next, n++);
		/* only consider unique geometries as separate screens */
		unique = ecalloc(nn, sizeof(XineramaScreenInfo));
		for (i = 0, j = 0; i < nn; i++)
			if (isuniquegeom(unique, j, &info[i]))
				memcpy(&unique[j++], &info[i], sizeof(XineramaScreenInfo));
		XFree(info);
		nn = j;

		/* new monitors if nn > n */
		for (i = n; i < nn; i++) {
			for (m = mons; m && m->next; m = m->next);
			if (m)
				m->next = createmon();
			else
				mons = createmon();
		}
		for (i = 0, m = mons; i < nn && m; m = m->next, i++)
			if (i >= n
			|| unique[i].x_org != m->mx || unique[i].y_org != m->my
			|| unique[i].width != m->mw || unique[i].height != m->mh)
			{
				dirty = 1;
				m->num = i;
				m->mx = m->wx = unique[i].x_org;
				m->my = m->wy = unique[i].y_org;
				m->mw = m->ww = unique[i].width;
				m->mh = m->wh = unique[i].height;
				m->px = m->mx + m->mw / 2;
				m->py = m->my + m->mh / 2;
				updatebarpos(m);
			}
		/* removed monitors if n > nn */
		for (i = nn; i < n; i++) {
			dirty = 1;
			for (m = mons; m && m->next; m = m->next);
			if (m == switcher.mon)
				switchercancel();
			while ((c = m->clients)) {
				m->clients = c->next;
				detachstack(c);
				c->mon = mons;
				attach(c);
				attachstack(c);
			}
			if (m == selmon)
				selmon = mons;
			cleanupmon(m);
		}
		free(unique);
	} else
#endif /* XINERAMA */
	{ /* default monitor setup */
#ifdef XINERAMA
		if (info)
			XFree(info);
#endif /* XINERAMA */
		if (!mons)
			mons = createmon();
		if (mons->mw != sw || mons->mh != sh) {
			dirty = 1;
			mons->mw = mons->ww = sw;
			mons->mh = mons->wh = sh;
			updatebarpos(mons);
		}
	}
	if (dirty) {
		int x, y;

		pointermon = selmon = mons;
		if (getrootptr(&x, &y)) {
			pointermon = pointtomon(x, y);
			selmon = recttomon(x, y, 1, 1);
		}
	}
	return dirty;
}

void
updatenumlockmask(void)
{
	int i, j;
	XModifierKeymap *modmap;
	KeyCode numlock = XKeysymToKeycode(dpy, XK_Num_Lock);

	numlockmask = 0;
	if (!numlock || !(modmap = XGetModifierMapping(dpy)))
		return;
	for (i = 0; i < 8; i++)
		for (j = 0; j < modmap->max_keypermod; j++)
			if (modmap->modifiermap[i * modmap->max_keypermod + j] == numlock)
				numlockmask = (1 << i);
	XFreeModifiermap(modmap);
}

void
updatesizehints(Client *c)
{
	long msize;
	XSizeHints size;

	if (!XGetWMNormalHints(dpy, c->win, &size, &msize))
		/* size is uninitialized, ensure that size.flags aren't used */
		size.flags = PSize;
	if (size.flags & PBaseSize) {
		c->basew = MAX(0, size.base_width);
		c->baseh = MAX(0, size.base_height);
	} else if (size.flags & PMinSize) {
		c->basew = MAX(0, size.min_width);
		c->baseh = MAX(0, size.min_height);
	} else
		c->basew = c->baseh = 0;
	if (size.flags & PResizeInc) {
		c->incw = MAX(0, size.width_inc);
		c->inch = MAX(0, size.height_inc);
	} else
		c->incw = c->inch = 0;
	if (size.flags & PMaxSize) {
		c->maxw = MAX(0, size.max_width);
		c->maxh = MAX(0, size.max_height);
	} else
		c->maxw = c->maxh = 0;
	if (size.flags & PMinSize) {
		c->minw = MAX(0, size.min_width);
		c->minh = MAX(0, size.min_height);
	} else if (size.flags & PBaseSize) {
		c->minw = MAX(0, size.base_width);
		c->minh = MAX(0, size.base_height);
	} else
		c->minw = c->minh = 0;
	if ((size.flags & PAspect) && size.min_aspect.x > 0 && size.max_aspect.y > 0) {
		c->mina = (float)size.min_aspect.y / size.min_aspect.x;
		c->maxa = (float)size.max_aspect.x / size.max_aspect.y;
	} else
		c->maxa = c->mina = 0.0;
	c->isfixed = (c->maxw && c->maxh && c->maxw == c->minw && c->maxh == c->minh);
	c->hintsvalid = 1;
}

void
updatestatus(void)
{
	if (!gettextprop(root, XA_WM_NAME, rawstext, sizeof(rawstext)))
		strcpy(stext, "dwm-"VERSION);
	else
		copyvalidchars(stext, rawstext);
	drawbars();
}

static long long
nowms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/*
 * Take over the values dwmsysmon last published. The sampler is a separate
 * process, so the property may be missing, stale or anything at all: whatever
 * is not exactly a short, well-formed string counts as "no value", and so does
 * a field that is not well-formed.
 */
void
updatesysmon(void)
{
	Atom type;
	int format, have = -1;
	unsigned long n, after;
	unsigned char *data = NULL;
	SysmonValues v;

	sysmon_clear(&v);
	if (XGetWindowProperty(dpy, root, sysmonatom, 0, SYSMON_MAXLEN / 4, False,
	    XA_STRING, &type, &format, &n, &after, &data) == Success && data) {
		if (type == XA_STRING && format == 8 && !after)
			have = sysmon_decode((char *)data, n, &v);
		XFree(data);
	}
	sysmonexpire = have < 0 ? 0 : nowms() + MAX(sysmonstale, 500);
	if (memcmp(&v, &sysmonval, sizeof v)) {
		sysmonval = v;
		drawbars();
	}
}

/*
 * Tell the sampler whether the section is shown, and forget the value when that
 * changes. Showing it starts this display's sampler; hiding it makes the sampler
 * exit by itself, so dwm never signals or waits for one. A sampler that misses
 * the flag, stuck in a sensor read, is retired by the next one started.
 */
void
applysysmon(void)
{
	unsigned long on[3];

	showsysmon = showsysmon != 0;
	if (showsysmon == sysmonpublished)
		return;
	sysmonpublished = showsysmon;
	on[0] = showsysmon;
	on[1] = wmcheckwin; /* the sampler leaves when this window goes with dwm */
	on[2] = SYSMONINTERVAL;
	XChangeProperty(dpy, root, sysmonenabledatom, XA_CARDINAL, 32,
		PropModeReplace, (unsigned char *)on, 3);
	XSync(dpy, False); /* a sampler started now must find the flag set */
	sysmon_clear(&sysmonval);
	sysmonexpire = 0;
	if (showsysmon)
		spawn(&(Arg){ .v = sysmoncmd });
}

/* A value the sampler stopped refreshing is dropped once it is stale. */
void
checksysmon(void)
{
	if (sysmonexpire && nowms() >= sysmonexpire) {
		sysmonexpire = 0;
		sysmon_clear(&sysmonval);
		drawbars();
	}
}

/* poll timeout: only a held value needs a wakeup, so hidden or sampler-less dwm sleeps. */
int
sysmontimeout(void)
{
	long long t;

	if (!sysmonexpire)
		return -1;
	t = sysmonexpire - nowms();
	return t > 0 ? (int)t : 0;
}

void
togglesysmon(const Arg *arg)
{
	(void)arg;
	showsysmon = !showsysmon;
	applysysmon();
	drawbars();
}

void
updatetitle(Client *c)
{
	if (!gettextprop(c->win, netatom[NetWMName], c->name, sizeof c->name))
		gettextprop(c->win, XA_WM_NAME, c->name, sizeof c->name);
	if (c->name[0] == '\0') /* hack to mark broken clients */
		strcpy(c->name, broken);
}

void
updatewindowtype(Client *c)
{
	unsigned long i, n;
	Atom *states = getatoms(c, netatom[NetWMState], &n);
	Atom wtype = getatomprop(c, netatom[NetWMWindowType]);
	int fullscreen = 0;

	/* any position in the list, see EWMH _NET_WM_STATE */
	for (i = 0; i < n; i++)
		fullscreen |= states[i] == netatom[NetWMFullscreen];
	if (states)
		XFree(states);
	if (wtype == netatom[NetWMWindowTypeDialog])
		c->isfloating = 1;
	if (fullscreen)
		setfullscreen(c, 1);
}

void
updatewmhints(Client *c)
{
	XWMHints *wmh;

	if ((wmh = XGetWMHints(dpy, c->win))) {
		if (c == selmon->sel && wmh->flags & XUrgencyHint) {
			wmh->flags &= ~XUrgencyHint;
			XSetWMHints(dpy, c->win, wmh);
		} else
			c->isurgent = (wmh->flags & XUrgencyHint) ? 1 : 0;
		if (wmh->flags & InputHint)
			c->neverfocus = !wmh->input;
		else
			c->neverfocus = 0;
		XFree(wmh);
	} else
		c->isurgent = c->neverfocus = 0;
}

void
view(const Arg *arg)
{
	viewmask(arg->ui, NULL);
}

static void
viewmask(unsigned int mask, Client *target)
{
	int i;
	unsigned int tmptag;

	if ((mask & TAGMASK) == selmon->tagset[selmon->seltags])
		return;
	/* scratchpad tags have no per-tag slot */
	if ((mask & TAGMASK) && !(mask & TAGMASK & ~SPTAGMASK))
		return;
	selmon->seltags ^= 1; /* toggle sel tagset */
	if (mask & TAGMASK) {
		selmon->tagset[selmon->seltags] = mask & TAGMASK;
		selmon->pertag->prevtag = selmon->pertag->curtag;

		if (mask == ~0U)
			selmon->pertag->curtag = 0;
		else {
			for (i = 0; !(mask & 1 << i); i++) ;
			selmon->pertag->curtag = i + 1;
		}
	} else {
		tmptag = selmon->pertag->prevtag;
		selmon->pertag->prevtag = selmon->pertag->curtag;
		selmon->pertag->curtag = tmptag;
	}

	applypertag(target);
}

pid_t
winpid(Window w)
{
	pid_t result = 0;

	xcb_res_client_id_spec_t spec = {0};
	spec.client = w;
	spec.mask = XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID;

	xcb_generic_error_t *e = NULL;
	xcb_res_query_client_ids_cookie_t c = xcb_res_query_client_ids(xcon, 1, &spec);
	xcb_res_query_client_ids_reply_t *r = xcb_res_query_client_ids_reply(xcon, c, &e);

	if (!r)
		return (pid_t)0;

	xcb_res_client_id_value_iterator_t i = xcb_res_query_client_ids_ids_iterator(r);
	for (; i.rem; xcb_res_client_id_value_next(&i)) {
		spec = i.data->spec;
		if (spec.mask & XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID) {
			uint32_t *t = xcb_res_client_id_value_value(i.data);
			result = *t;
			break;
		}
	}

	free(r);

	if (result == (pid_t)-1)
		result = 0;
	return result;
}

pid_t
getparentprocess(pid_t p)
{
	unsigned int v = 0;

#if defined(__linux__)
	FILE *f;
	char buf[256], *s;
	snprintf(buf, sizeof(buf) - 1, "/proc/%u/stat", (unsigned)p);

	if (!(f = fopen(buf, "r")))
		return (pid_t)0;

	/* the name in parentheses may hold spaces and ')': read after the last one */
	if (!fgets(buf, sizeof buf, f) || !(s = strrchr(buf, ')'))
	|| sscanf(s + 1, " %*c %u", &v) != 1)
		v = 0;
	fclose(f);
#elif defined(__FreeBSD__)
	struct kinfo_proc *proc = kinfo_getproc(p);
	if (!proc)
		return (pid_t)0;

	v = proc->ki_ppid;
	free(proc);
#endif
	return (pid_t)v;
}

Client *
termforwin(const Client *w)
{
	Client *c;
	Monitor *m;
	pid_t pid;

	if (w->isterminal)
		return NULL;

	/* up from the window's process, so a terminal started in another one is found first */
	for (pid = w->pid; pid; pid = getparentprocess(pid))
		for (m = mons; m; m = m->next)
			for (c = m->clients; c; c = c->next)
				if (c->isterminal && !c->swallowing && c->pid == pid)
					return c;

	return NULL;
}

Client *
swallowingclient(Window w)
{
	Client *c;
	Monitor *m;

	for (m = mons; m; m = m->next) {
		for (c = m->clients; c; c = c->next) {
			if (c->swallowing && c->swallowing->win == w)
				return c;
		}
	}

	return NULL;
}

Client *
wintoclient(Window w)
{
	Client *c;
	Monitor *m;

	for (m = mons; m; m = m->next)
		for (c = m->clients; c; c = c->next)
			if (c->win == w)
				return c;
	return NULL;
}

Monitor *
wintomon(Window w)
{
	Client *c;
	Monitor *m;

	for (m = mons; m; m = m->next)
		if (w == m->barwin)
			return m;
	if ((c = wintoclient(w)))
		return c->mon;
	return selmon;
}

/* There's no way to check accesses to destroyed windows, thus those cases are
 * ignored (especially on UnmapNotify's). Other types of errors call Xlibs
 * default error handler, which may call exit. */
int
xerror(Display *dpy, XErrorEvent *ee)
{
	if (ee->error_code == BadWindow
	|| (ee->request_code == X_SetInputFocus && ee->error_code == BadMatch)
	|| (ee->request_code == X_PolyText8 && ee->error_code == BadDrawable)
	|| (ee->request_code == X_PolyFillRectangle && ee->error_code == BadDrawable)
	|| (ee->request_code == X_PolySegment && ee->error_code == BadDrawable)
	|| (ee->request_code == X_ConfigureWindow && ee->error_code == BadMatch)
	|| (ee->request_code == X_GrabButton && ee->error_code == BadAccess)
	|| (ee->request_code == X_GrabKey && ee->error_code == BadAccess)
	|| (ee->request_code == X_CopyArea && ee->error_code == BadDrawable))
		return 0;
	fprintf(stderr, "dwm: fatal error: request code=%d, error code=%d\n",
		ee->request_code, ee->error_code);
	return xerrorxlib(dpy, ee); /* may call exit */
}

int
xerrordummy(Display *dpy, XErrorEvent *ee)
{
	(void)dpy;
	(void)ee;
	return 0;
}

/* Startup Error handler to check if another window manager
 * is already running. */
int
xerrorstart(Display *dpy, XErrorEvent *ee)
{
	(void)dpy;
	(void)ee;
	die("dwm: another window manager is already running");
	return -1;
}

void
zoom(const Arg *arg)
{
	(void)arg;
	Client *c = selmon->sel;

	if (!selmon->lt[selmon->sellt]->arrange || !c || c->isfloating)
		return;
	if (c == nexttiled(selmon->clients) && !(c = nexttiled(c->next)))
		return;
	pop(c);
}

void
xrdb(const Arg *arg)
{
	Clr *new_scheme[LENGTH(colors)];
	Monitor *m;
	size_t first, i;
	int refresh, new_lightbar;

	(void)arg;
	dimdirty = 1;
	refresh = load_xresources() || baropacity != appliedbaropacity
	          || (switcheropacity == appliedswitcheropacity
	          && !strcasecmp(switcherfgcolor, appliedswitcherfg)
	          && !strcasecmp(switcherbgcolor, appliedswitcherbg));
	if (refresh) {
		if (configuredshowsysmon >= 0)
			showsysmon = configuredshowsysmon;
		if (configuredsmartgaps >= 0)
			smartgaps = configuredsmartgaps;
		applysysmon();
		updateborderwidth();
	}
	new_lightbar = refresh ? lightbarpalette() : lightbar;
	first = refresh ? 0 : SchemeSwitcher;
	for (i = first; i < LENGTH(colors); i++) {
		if (!(new_scheme[i] = createscheme(i, new_lightbar, refresh))) {
			while (i > first)
				drw_scm_free(drw, new_scheme[--i], 3);
			return;
		}
	}

	for (i = first; i < LENGTH(colors); i++) {
		drw_scm_free(drw, scheme[i], 3);
		scheme[i] = new_scheme[i];
	}
	strcpy(appliedswitcherfg, switcherfgcolor);
	strcpy(appliedswitcherbg, switcherbgcolor);
	appliedswitcheropacity = switcheropacity;
	if (switcher.win) {
		XSetWindowBackground(dpy, switcher.win, scheme[SchemeSwitcher][ColBg].pixel);
		XSetWindowBorder(dpy, switcher.win, scheme[SchemeSwitcher][ColBorder].pixel);
		updateswitcheropacity();
		switcherdraw();
	}

	if (!refresh)
		return;
	strcpy(appliedfg, normfgcolor);
	strcpy(appliedbg, normbgcolor);
	lightbar = new_lightbar;
	appliedbaropacity = baropacity;
	for (m = mons; m; m = m->next)
		updatebaropacity(m);
	focus(NULL);
	arrange(NULL);
}

static int
lightbarpalette(void)
{
	XColor bg;

	/* Follow color0 on startup and SIGUSR2; no separate theme toggle. */
	if (!XParseColor(dpy, DefaultColormap(dpy, DefaultScreen(dpy)), normbgcolor, &bg))
		return 0;
	return 299UL * bg.red + 587UL * bg.green + 114UL * bg.blue > 32767UL * 1000;
}

static Clr *
createscheme(size_t index, int light, int use_loaded_palette)
{
	char *fg = use_loaded_palette ? normfgcolor : appliedfg;
	char *bg = use_loaded_palette ? normbgcolor : appliedbg;
	char *palette[] = {
		light || index != SchemeSel ? fg : selfgcolor,
		light ? lightbarbg : bg,
		colors[index][ColBorder]
	};

	if (index == SchemeSwitcher) {
		if (switcherfgcolor[0])
			palette[ColFg] = switcherfgcolor;
		if (switcherbgcolor[0])
			palette[ColBg] = switcherbgcolor;
		palette[ColBorder] = palette[ColFg];
	}
	return drw_scm_create(drw, palette, LENGTH(palette));
}

static void
updatebaropacity(Monitor *m)
{
	unsigned long opacity = appliedbaropacity ? appliedbaropacity : lightbaropacity;

	if (appliedbaropacity || lightbar)
		XChangeProperty(dpy, m->barwin, opacityatom, XA_CARDINAL, 32,
		                PropModeReplace, (const unsigned char *)&opacity, 1);
	else
		/* Restore the compositor's original handling, including its own rules. */
		XDeleteProperty(dpy, m->barwin, opacityatom);
}

static void
updateswitcheropacity(void)
{
	if (appliedswitcheropacity >= 0) {
		unsigned long opacity = 0xffffffffULL * appliedswitcheropacity / 100;

		XChangeProperty(dpy, switcher.win, opacityatom, XA_CARDINAL, 32,
		                PropModeReplace, (const unsigned char *)&opacity, 1);
	} else {
		XDeleteProperty(dpy, switcher.win, opacityatom);
	}
}

static void
updateborderwidth(void)
{
	Monitor *m;
	Client *c;
	XWindowChanges wc;

	for (m = mons; m; m = m->next) {
		for (c = m->clients; c; c = c->next) {
			if (c->isfullscreen) {
				c->oldbw = borderpx;
				continue;
			}
			c->bw = borderpx;
			wc.border_width = c->bw;
			XConfigureWindow(dpy, c->win, CWBorderWidth, &wc);
		}
	}
}

int
resource_load(XrmDatabase db, char *name, enum resource_type rtype, void *dst, size_t size)
{
	char fullname[256], *type;
	XrmValue ret;
	size_t len;

	snprintf(fullname, sizeof fullname, "dwm.%s", name);
	if (!XrmGetResource(db, fullname, "*", &type, &ret)
	|| !ret.addr || strncmp("String", type, 64))
		return 0;

	switch (rtype) {
	case STRING:
		len = strlen(ret.addr);
		if (len >= size)
			return 0;
		memcpy(dst, ret.addr, len + 1);
		break;
	case INTEGER:
		*(int *)dst = strtoul(ret.addr, NULL, 10);
		break;
	case FLOAT:
		*(float *)dst = strtof(ret.addr, NULL);
		break;
	}
	return 1;
}

/* status2d palette: dwm.color<n> replaces the default only if exactly #rrggbb */
void
loadstatuspalette(XrmDatabase db)
{
	char name[16];
	size_t i;

	for (i = 0; i < LENGTH(statuspalette); i++) {
		strcpy(statuspalette[i], statuspalette_default[i]);
		if (!db)
			continue;
		snprintf(name, sizeof name, "color%d", (int)i);
		resource_load(db, name, STRING, statuspalette[i], sizeof statuspalette[i]);
		if (!validcolor(statuspalette[i]) || statuspalette[i][7])
			strcpy(statuspalette[i], statuspalette_default[i]);
	}
}

/* a whole percent from 0 to 100, or -1 when missing or anything else */
static int
loadpercent(XrmDatabase db, const char *name, const char *class)
{
	XrmValue value;
	char *type, *end;
	long percent;

	if (!db || !XrmGetResource(db, name, class, &type, &value)
	|| !value.addr || strcmp(type, "String"))
		return -1;
	percent = strtol(value.addr, &end, 10);
	if (end == value.addr)
		return -1;
	while (isspace((unsigned char)*end))
		end++;
	return !*end && percent >= 0 && percent <= 100 ? percent : -1;
}

int
load_xresources(void)
{
	Display *display = XOpenDisplay(NULL);
	char *resm, *bartype;
	XrmDatabase db = NULL;
	XrmValue barvalue;
	ResourcePref *p;
	char oldborder[sizeof selbordercolor], oldstatus[sizeof statuspalette];
	unsigned int oldwidth = borderpx;
	int changed = 0, value, configured, *previous;

	if (display && (resm = XResourceManagerString(display)))
		db = XrmGetStringDatabase(resm);
	for (p = resources; p < resources + LENGTH(resources); p++) {
		unsigned char old[p->size];

		if (p->dst == &showsysmon || p->dst == &smartgaps) {
			previous = p->dst == &showsysmon ? &configuredshowsysmon : &configuredsmartgaps;
			configured = db && resource_load(db, p->name, p->type, &value, sizeof value) ? value != 0 : -1;
			changed |= *previous != configured;
			*previous = configured;
			continue;
		}
		memcpy(old, p->dst, p->size);
		/* Missing color resources must restore the compiled palette on every reload. */
		if (p->dst == normbgcolor)
			strcpy(normbgcolor, NORMBGCOLOR_DEFAULT);
		else if (p->dst == normfgcolor)
			strcpy(normfgcolor, NORMFGCOLOR_DEFAULT);
		if (db)
			resource_load(db, p->name, p->type, p->dst, p->size);
		changed |= p->type == STRING ? strcmp((char *)old, p->dst) != 0
		                            : memcmp(old, p->dst, p->size) != 0;
	}
	strcpy(oldborder, selbordercolor);
	memcpy(oldstatus, statuspalette, sizeof oldstatus);
	(void)borderwidth_load(db, BORDERPX_DEFAULT, &borderpx);
	(void)selborder_load(db, SELBORDERCOLOR, selbordercolor, sizeof selbordercolor);
	loadstatuspalette(db);

	switcherfgcolor[0] = switcherbgcolor[0] = '\0';
	baropacity = 0;
	switcheropacity = loadpercent(db, "dwm.switcheropacity", "Dwm.Switcheropacity");
	inactivedim = MAX(loadpercent(db, "dwm.inactivedim", "Dwm.Inactivedim"), 0);
	if (db) {
		if (XrmGetResource(db, "dwm.baropacity", "Dwm.Baropacity", &bartype, &barvalue)
		&& barvalue.addr && !strcmp(bartype, "String") && !strcmp(barvalue.addr, "90"))
			baropacity = 0xffffffffULL * 90 / 100;
		resource_load(db, "switcherfgcolor", STRING, switcherfgcolor, sizeof switcherfgcolor);
		resource_load(db, "switcherbgcolor", STRING, switcherbgcolor, sizeof switcherbgcolor);
		if (!validcolor(switcherfgcolor) || switcherfgcolor[7])
			switcherfgcolor[0] = '\0';
		if (!validcolor(switcherbgcolor) || switcherbgcolor[7])
			switcherbgcolor[0] = '\0';
		XrmDestroyDatabase(db);
	}
	if (display)
		XCloseDisplay(display);
	return changed || oldwidth != borderpx || strcmp(oldborder, selbordercolor)
	       || memcmp(oldstatus, statuspalette, sizeof oldstatus);
}

int
main(int argc, char *argv[])
{
	if (argc == 2 && !strcmp("-v", argv[1]))
		die("dwm-"VERSION);
	else if (argc != 1)
		die("usage: dwm [-v]");
	if (!setlocale(LC_CTYPE, "") || !XSupportsLocale())
		fputs("warning: no locale support\n", stderr);
	if (!(dpy = XOpenDisplay(NULL)))
		die("dwm: cannot open display");
	if (!(xcon = XGetXCBConnection(dpy)))
		die("dwm: cannot get xcb connection\n");
	checkotherwm();
	XrmInitialize();
	load_xresources();
	if (configuredshowsysmon >= 0)
		showsysmon = configuredshowsysmon;
	if (configuredsmartgaps >= 0)
		smartgaps = configuredsmartgaps;
	setup();
#ifdef __OpenBSD__
	if (pledge("stdio rpath proc exec", NULL) == -1)
		die("pledge");
#endif /* __OpenBSD__ */
	scan();
#ifndef DWM_TEST
	runAutostart();
#endif
	run();
	if(restart) execvp(argv[0], argv);
	cleanup();
	XCloseDisplay(dpy);
	return EXIT_SUCCESS;
}
