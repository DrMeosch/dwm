/* Slide between neighbouring tags the way macOS slides between Spaces: one
 * override-redirect sheet covers the monitor, and every frame draws the tags on it
 * side by side, from the live pictures the compositor keeps of their windows. */
#define SLIDEGAP(m)   ((m)->mw / 28)   /* black strip between two tags, as wide as on macOS */
#define SLIDESTALL    500              /* ms without a frame before the sheet goes */
#define SLIDEMAX      2000             /* ms after the last key before it goes in any case */

typedef struct {
	Window win;
	Pixmap pix;
	Picture pic, mask;
	Region shape;        /* NULL for a rectangle */
	int x, y, w, h;      /* on the monitor, border included */
	int over;            /* has transparent parts */
	int dimmed;
	int sticky, still;   /* could stand still, does stand still */
} SlideWin;

typedef struct {
	SlideWin *wins;      /* bottom to top, NULL until captured */
	int n, bar;          /* wins[bar] is the bar, -1 without one */
} SlidePage;

static struct {
	Monitor *mon;                /* NULL when nothing slides */
	Window win;
	Pixmap buf[2];
	Picture pic[2], wall, dim;
	int busy[2], waiting;        /* buffers the server reads, frame not shown yet */
	SlidePage pages[LENGTH(tags)];
	int target;
	double x, v;                 /* position and speed in tags */
	uint64_t t, ust, msc;        /* us the movement has reached; time and number of the last frame */
	uint64_t period;             /* us between two frames */
	long long frame, key;        /* ms of the last frame and of the last key */
	xcb_special_event_t *events;
} slide;

static void
slidefreepage(SlidePage *p)
{
	int i;

	for (i = 0; i < p->n; i++) {
		XRenderFreePicture(dpy, p->wins[i].pic);
		if (p->wins[i].mask)
			XRenderFreePicture(dpy, p->wins[i].mask);
		if (p->wins[i].shape)
			XDestroyRegion(p->wins[i].shape);
		XFreePixmap(dpy, p->wins[i].pix);
	}
	free(p->wins);
	memset(p, 0, sizeof *p);
}

/* Show the desktop itself, which is on the target tag all along. */
static void
slidestop(void)
{
	size_t i;

	if (!slide.mon)
		return;
	XSetErrorHandler(xerrordummy);
	xcb_unregister_for_special_event(xcon, slide.events);
	XDestroyWindow(dpy, slide.win);
	for (i = 0; i < LENGTH(tags); i++)
		slidefreepage(&slide.pages[i]);
	for (i = 0; i < LENGTH(slide.buf); i++) {
		XRenderFreePicture(dpy, slide.pic[i]);
		XFreePixmap(dpy, slide.buf[i]);
	}
	XRenderFreePicture(dpy, slide.wall);
	XRenderFreePicture(dpy, slide.dim);
	XSync(dpy, False);
	XSetErrorHandler(xerror);
	memset(&slide, 0, sizeof slide);
}

static Picture
slideblack(double alpha)
{
	XRenderColor c = { 0, 0, 0, alpha * 0xffff };

	return XRenderCreateSolidFill(dpy, &c);
}

/* the first value of a 32-bit property, or none */
static unsigned long
slideprop(Window w, Atom prop, unsigned long none)
{
	Atom type;
	int format;
	unsigned long n, left, value = none;
	unsigned char *data = NULL;

	if (XGetWindowProperty(dpy, w, prop, 0, 1, False, AnyPropertyType,
	    &type, &format, &n, &left, &data) == Success && data) {
		if (n == 1 && format == 32)
			value = *(unsigned long *)data & 0xffffffffUL;
		XFree(data);
	}
	return value;
}

/* Take hold of the picture the compositor keeps of a window; returns 0 without one. */
static int
slidetake(SlideWin *s, XWindowAttributes *wa)
{
	XRenderPictFormat *fmt = XRenderFindVisualFormat(dpy, wa->visual);
	xcb_generic_error_t *error;
	unsigned long opacity;
	XRectangle *r;
	Bool shaped, clip;
	int x, y, n, order;
	unsigned int w, h;

	if (!fmt)
		return 0;
	s->pix = xcb_generate_id(xcon);
	if ((error = xcb_request_check(xcon, xcb_composite_name_window_pixmap_checked(xcon, s->win, s->pix)))) {
		free(error);
		return 0;
	}
	s->pic = XRenderCreatePicture(dpy, s->pix, fmt, 0, NULL);
	s->over = fmt->type == PictTypeDirect && fmt->direct.alphaMask;
	opacity = slideprop(s->win, opacityatom, 0xffffffffUL);
	if (opacity != 0xffffffffUL) {
		s->mask = slideblack(opacity / 4294967295.0);
		s->over = 1;
	}
	if (XShapeQueryExtents(dpy, s->win, &shaped, &x, &y, &w, &h, &clip, &x, &y, &w, &h) && shaped) {
		s->shape = XCreateRegion();
		if ((r = XShapeGetRectangles(dpy, s->win, ShapeBounding, &n, &order))) {
			while (n--)
				XUnionRectWithRegion(&r[n], s->shape, s->shape);
			XFree(r);
		}
		XOffsetRegion(s->shape, wa->border_width, wa->border_width);
	}
	return 1;
}

/* Take the tag shown now, and put the sheet above the topmost client. What lies above
 * that, menus and notifications, stays above the sheet and does not move; what lies
 * below is covered by the sheet, so it is part of the page. Returns 0 without pictures. */
static int
slidecapture(SlidePage *p)
{
	Window d1, d2, *wins = NULL;
	unsigned int i, num, top = 0;
	XWindowAttributes wa;
	XWindowChanges wc = { .stack_mode = Above };
	Monitor *m = slide.mon, *b;
	SlideWin *s;
	Client *c;
	int taken = 1;

	slidefreepage(p);
	p->bar = -1;
	if (!XQueryTree(dpy, root, &d1, &d2, &wins, &num) || !wins)
		return 0;
	XSetErrorHandler(xerrordummy); /* windows can vanish while being queried */
	p->wins = ecalloc(num, sizeof *p->wins);
	for (i = 0; i < num; i++) {
		for (b = mons; b && b->barwin != wins[i]; b = b->next);
		if (b || wins[i] == dimwin || wintoclient(wins[i]))
			top = i;
	}
	wc.sibling = wins[top];
	XConfigureWindow(dpy, slide.win, CWSibling|CWStackMode, &wc);
	for (i = 0; i <= top && taken; i++) {
		c = wintoclient(wins[i]);
		if (wins[i] == slide.win || wins[i] == dimwin || (c && !ISVISIBLE(c))
		|| !XGetWindowAttributes(dpy, wins[i], &wa)
		|| wa.map_state != IsViewable || wa.class != InputOutput)
			continue;
		s = &p->wins[p->n];
		s->win = wins[i];
		s->x = wa.x - m->mx;
		s->y = wa.y - m->my;
		s->w = wa.width + 2 * wa.border_width;
		s->h = wa.height + 2 * wa.border_width;
		if (s->x >= m->mw || s->y >= m->mh || s->x + s->w <= 0 || s->y + s->h <= 0)
			continue;
		if (!(taken = slidetake(s, &wa)))
			break;
		if (s->win == m->barwin)
			p->bar = p->n;
		else
			s->sticky = !c || c->mon != m
				|| (c->issticky && (c->isfloating || !m->lt[m->sellt]->arrange));
		s->dimmed = c && c != selmon->sel && !c->isfullscreen;
		p->n++;
	}
	XSync(dpy, False);
	XSetErrorHandler(xerror);
	XFree(wins);
	return taken;
}

/* 1 when no window that moves lies over s on its page */
static int
slideuncovered(SlidePage *p, SlideWin *s)
{
	SlideWin *o;

	for (o = s + 1; o < p->wins + p->n; o++)
		if (!o->sticky && o->x < s->x + s->w && s->x < o->x + o->w
		&& o->y < s->y + s->h && s->y < o->y + o->h)
			return 0;
	return 1;
}

/* Let what is on every tag stand still, unless that makes it jump over or under
 * another window at the start or the end of the slide. */
static void
slidesticky(void)
{
	SlidePage *t = &slide.pages[slide.target], *p, *end = slide.pages + LENGTH(tags);
	SlideWin *s, *o;
	int still;

	for (s = t->wins; s < t->wins + t->n; s++) {
		still = s->sticky;
		for (p = slide.pages; p < end; p++)
			for (o = p->wins; still && o < p->wins + p->n; o++)
				if (o->win == s->win)
					still = o->sticky && o->x == s->x && o->y == s->y && slideuncovered(p, o);
		for (p = slide.pages; p < end; p++)
			for (o = p->wins; o < p->wins + p->n; o++)
				if (o->win == s->win)
					o->still = still;
	}
}

/* The bar window is about to show the next tag: keep a copy of what it shows now. */
static void
slidefreezebar(SlidePage *p)
{
	SlideWin *s = p->wins + p->bar;
	Pixmap copy;

	if (!p->n || p->bar < 0)
		return;
	copy = XCreatePixmap(dpy, root, s->w, s->h, DefaultDepth(dpy, screen));
	XCopyArea(dpy, s->pix, copy, drw->gc, 0, 0, s->w, s->h, 0, 0);
	XRenderFreePicture(dpy, s->pic);
	XFreePixmap(dpy, s->pix);
	s->pix = copy;
	s->pic = XRenderCreatePicture(dpy, copy, XRenderFindVisualFormat(dpy, DefaultVisual(dpy, screen)), 0, NULL);
}

/* Draw a page moved ox pixels to the right: what moves, or what stands still. */
static void
slidedrawpage(Picture dst, SlidePage *p, int ox, int still)
{
	Monitor *m = slide.mon;
	XRectangle r = { MAX(ox, 0), 0, m->mw - abs(ox), m->mh }, wr;
	Region page, dim, one;
	SlideWin *s;

	if (abs(ox) >= m->mw)
		return;
	page = XCreateRegion();
	XUnionRectWithRegion(&r, page, page);
	XRenderSetPictureClipRectangles(dpy, dst, 0, 0, &r, 1);
	if (!still)
		XRenderComposite(dpy, PictOpSrc, slide.wall, None, dst, m->mx, m->my, 0, 0, ox, 0, m->mw, m->mh);
	dim = XCreateRegion();
	for (s = p->wins; s < p->wins + p->n; s++) {
		if (s->still != still)
			continue;
		if (s->shape) { /* the picture has old pixels outside of it */
			one = XCreateRegion();
			XOffsetRegion(s->shape, ox + s->x, s->y);
			XIntersectRegion(s->shape, page, one);
			XOffsetRegion(s->shape, -(ox + s->x), -s->y);
			XRenderSetPictureClipRegion(dpy, dst, one);
			XDestroyRegion(one);
		}
		XRenderComposite(dpy, s->over ? PictOpOver : PictOpSrc, s->pic, s->mask, dst,
			0, 0, 0, 0, ox + s->x, s->y, s->w, s->h);
		if (s->shape)
			XRenderSetPictureClipRectangles(dpy, dst, 0, 0, &r, 1);
		/* as in updatedim() */
		wr = (XRectangle){ ox + s->x, s->y, s->w, s->h };
		one = XCreateRegion();
		XUnionRectWithRegion(&wr, one, one);
		if (s->dimmed)
			XUnionRegion(dim, one, dim);
		else
			XSubtractRegion(dim, one, dim);
		XDestroyRegion(one);
	}
	if (inactivedim && !XEmptyRegion(dim)) {
		XIntersectRegion(page, dim, dim);
		XRenderSetPictureClipRegion(dpy, dst, dim);
		XRenderComposite(dpy, PictOpOver, slide.dim, None, dst, 0, 0, 0, 0, r.x, 0, r.width, r.height);
	}
	XDestroyRegion(dim);
	XDestroyRegion(page);
}

static void
slidedraw(Picture dst)
{
	XRenderColor black = { 0, 0, 0, 0xffff };
	XRectangle all = { 0, 0, slide.mon->mw, slide.mon->mh };
	int step = slide.mon->mw + SLIDEGAP(slide.mon);
	int i;

	XRenderSetPictureClipRectangles(dpy, dst, 0, 0, &all, 1);
	XRenderFillRectangle(dpy, PictOpSrc, dst, &black, 0, 0, all.width, all.height);
	for (i = 0; i < (int)LENGTH(tags); i++)
		if (slide.pages[i].wins)
			slidedrawpage(dst, &slide.pages[i], lround((i - slide.x) * step), 0);
	slidedrawpage(dst, &slide.pages[slide.target], 0, 1);
}

static int
slideextension(xcb_extension_t *id)
{
	const xcb_query_extension_reply_t *r = xcb_get_extension_data(xcon, id);

	return r && r->present;
}

/* Prepare the sheet, not shown yet. Returns 0 where a slide cannot be drawn. */
static int
slidestart(Monitor *m, int from)
{
	XSetWindowAttributes wa = { .override_redirect = True };
	XClassHint ch = { "dwm-slide", "dwm-slide" };
	XRenderPictFormat *fmt = XRenderFindVisualFormat(dpy, DefaultVisual(dpy, screen));
	XRenderPictureAttributes pa = { .repeat = RepeatNormal };
	XRenderColor grey = { 0x8080, 0x8080, 0x8080, 0xffff }; /* the compositors' choice without a wallpaper */
	Pixmap wall;
	uint32_t eid;
	int i;

	/* without a compositor a hidden window has no picture; a request to an
	 * extension the server lacks would end the connection */
	if (!dimsupported || !fmt || XGetSelectionOwner(dpy, cmatom) == None
	|| !slideextension(&xcb_composite_id) || !slideextension(&xcb_present_id))
		return 0;
	slide.mon = m;
	slide.x = slide.target = from;
	slide.period = 16667;
	slide.frame = nowms();
	XSetErrorHandler(xerrordummy);
	for (i = 0; i < (int)LENGTH(slide.buf); i++) {
		slide.buf[i] = XCreatePixmap(dpy, root, m->mw, m->mh, DefaultDepth(dpy, screen));
		slide.pic[i] = XRenderCreatePicture(dpy, slide.buf[i], fmt, 0, NULL);
	}
	if ((wall = slideprop(root, XInternAtom(dpy, "_XROOTPMAP_ID", False), None))
	|| (wall = slideprop(root, XInternAtom(dpy, "_XSETROOT_ID", False), None)))
		slide.wall = XRenderCreatePicture(dpy, wall, fmt, CPRepeat, &pa);
	else
		slide.wall = XRenderCreateSolidFill(dpy, &grey);
	slide.dim = slideblack(inactivedim / 100.0);
	wa.background_pixmap = slide.buf[0]; /* so the sheet shows the first frame as soon as it is mapped */
	slide.win = XCreateWindow(dpy, root, m->mx, m->my, m->mw, m->mh, 0, CopyFromParent,
		InputOutput, CopyFromParent, CWOverrideRedirect|CWBackPixmap, &wa);
	XSetClassHint(dpy, slide.win, &ch);
	XShapeCombineRectangles(dpy, slide.win, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
	eid = xcb_generate_id(xcon);
	slide.events = xcb_register_for_special_xge(xcon, &xcb_present_id, eid, NULL);
	xcb_present_select_input(xcon, eid, slide.win,
		XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY|XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY);
	XSync(dpy, False);
	XSetErrorHandler(xerror);
	return 1;
}

/* The Dock moves a Space by v = 2 * (target - x) + 0.695 * v, x += v / 60 in every 60 Hz
 * frame. This is the 1 ms step (the 0.06th power) of that, so the movement goes through the
 * same places whatever the refresh rate, and a late frame does not slow it down. */
static void
slidemove(uint64_t until)
{
	double d, v;

	if (slide.t + 100000 < until) /* go on after a pause, do not jump */
		slide.t = until - 100000;
	for (; slide.t < until; slide.t += 1000) {
		d = slide.x - slide.target;
		v = slide.v;
		slide.x = slide.target + 0.998813 * d + 0.000825548 * v;
		slide.v = -0.142541 * d + 0.979451 * v;
	}
}

/* Draw the next frame when the last one was shown. Called by the main loop when it has no
 * events left; returns 1 when it talked to the server, which can queue events. */
static int
sliderun(void)
{
	xcb_generic_event_t *ev;
	int b;

	if (!slide.mon)
		return 0;
	while ((ev = xcb_poll_for_special_event(xcon, slide.events))) {
		xcb_present_generic_event_t *ge = (void *)ev;

		if (ge->evtype == XCB_PRESENT_COMPLETE_NOTIFY) {
			xcb_present_complete_notify_event_t *ce = (void *)ev;

			if (!slide.msc)
				slide.t = ce->ust; /* the first frame is where the movement starts */
			else if (ce->msc > slide.msc && ce->ust > slide.ust)
				slide.period = MIN((ce->ust - slide.ust) / (ce->msc - slide.msc), 100000);
			slide.msc = ce->msc;
			slide.ust = ce->ust;
			slide.frame = nowms();
			slide.waiting = 0;
		} else if (ge->evtype == XCB_PRESENT_IDLE_NOTIFY)
			slide.busy[((xcb_present_idle_notify_event_t *)ev)->pixmap != slide.buf[0]] = 0;
		free(ev);
	}
	if (nowms() > slide.frame + SLIDESTALL || nowms() > slide.key + SLIDEMAX) {
		slidestop();
		return 1;
	}
	b = slide.busy[0];
	if (slide.waiting || slide.busy[b])
		return 0;
	if (slide.x == slide.target) { /* the frame shown now is the desktop itself */
		updatedim();
		slidestop();
		return 1;
	}
	slidemove(slide.ust + slide.period);
	/* arrived; the spring would go on by up to 0.001 and come back, which macOS cuts short too */
	if (fabs(slide.target - slide.x) < .001 && fabs(slide.v) < .05) {
		slide.x = slide.target;
		slide.v = 0;
	}
	if (dimdirty) {
		if (!slidecapture(&slide.pages[slide.target])) {
			slidestop();
			return 1;
		}
		slidesticky();
		updatedim();
	}
	XSetErrorHandler(xerrordummy);
	slidedraw(slide.pic[b]);
	xcb_present_pixmap(xcon, slide.win, slide.buf[b], 0, None, None, 0, 0, None, None, None,
		XCB_PRESENT_OPTION_NONE, slide.msc ? slide.msc + 1 : 0, 0, 0, 0, NULL);
	XSync(dpy, False);
	XSetErrorHandler(xerror);
	slide.busy[b] = slide.waiting = 1;
	return 1;
}

/* arg->i: +1 one tag to the right, -1 one to the left; stops at the first and last tag */
static void
slideview(const Arg *arg)
{
	Monitor *m = selmon;
	Arg a;
	int from, to;

	/* as on macOS, a key held down goes on when the slide has arrived */
	if (keyrepeat && slide.mon && fabs(slide.target - slide.x) > .01)
		return;
	for (from = 0; !(m->tagset[m->seltags] & 1 << from); from++);
	to = from + arg->i;
	if (to < 0 || to >= (int)LENGTH(tags))
		return;
	if (slide.mon && (slide.mon != m || slide.target != from))
		slidestop();
	if (!slide.mon && slidestart(m, from)) {
		if (slidecapture(&slide.pages[from])) {
			XSetErrorHandler(xerrordummy);
			slidedraw(slide.pic[0]);
			XMapWindow(dpy, slide.win);
			XSync(dpy, False);
			XSetErrorHandler(xerror);
		} else
			slidestop();
	} else if (slide.mon && dimdirty && !slidecapture(&slide.pages[from]))
		slidestop();
	if (slide.mon) {
		slidefreezebar(&slide.pages[from]);
		slide.target = to;
		slide.key = nowms();
	}
	a.ui = 1 << to;
	view(&a); /* below the sheet; sets dimdirty, so the next frame takes the new tag */
}
