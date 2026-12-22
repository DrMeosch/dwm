/* Headless checks for every vanitygaps layout and gap branch. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define WIDTH(c) ((c)->w + 2 * (c)->bw)
#define HEIGHT(c) ((c)->h + 2 * (c)->bw)
#define False 0

typedef struct Client Client;
typedef struct Monitor Monitor;
typedef union Arg Arg;

union Arg {
	int i;
	unsigned int ui;
	float f;
	const void *v;
};

struct Client {
	int x, y, w, h, bw;
	int isfloating;
	Client *next;
};

struct Monitor {
	char ltsymbol[16];
	int wx, wy, ww, wh;
	int gappih, gappiv, gappoh, gappov;
	int nmaster;
	float mfact;
	Client *clients;
};

static int smartgaps;
static int gappih = 20, gappiv = 10, gappoh = 10, gappov = 30;
static float mfact = 0.55f;
static Monitor *selmon;
static int arrange_calls;

static Client *
nexttiled(Client *c)
{
	for (; c && c->isfloating; c = c->next)
		;
	return c;
}

static void
resize(Client *c, int x, int y, int w, int h, int interact)
{
	(void)interact;
	c->x = x;
	c->y = y;
	c->w = w;
	c->h = h;
}

static void arrange(Monitor *m);
#include "../vanitygaps.c"

static void
arrange(Monitor *m)
{
	(void)m;
	arrange_calls++;
}

static int failures;

#define CHECK(condition, ...) do { \
	if (!(condition)) { \
		fprintf(stderr, "FAIL: "); \
		fprintf(stderr, __VA_ARGS__); \
		fputc('\n', stderr); \
		failures++; \
	} \
} while (0)

static void
reset_clients(Client *clients, size_t count)
{
	size_t i;
	for (i = 0; i < count; i++) {
		clients[i].x = clients[i].y = clients[i].w = clients[i].h = -1;
		clients[i].bw = 2;
		clients[i].isfloating = 0;
		clients[i].next = i + 1 < count ? &clients[i + 1] : NULL;
	}
}

static void
check_layout(const char *name, void (*layout)(Monitor *), unsigned int count)
{
	Monitor m = {
		.wx = 100, .wy = 50, .ww = 1200, .wh = 800,
		.gappih = 20, .gappiv = 10, .gappoh = 10, .gappov = 30,
		.nmaster = 1, .mfact = 0.55f,
	};
	Client clients[6];
	Client *c;
	unsigned int i;

	CHECK(count <= sizeof clients / sizeof clients[0], "%s test is too large", name);
	reset_clients(clients, count);
	m.clients = count ? &clients[0] : NULL;
	layout(&m);
	for (i = 0, c = m.clients; c; c = c->next, i++) {
		CHECK(c->w > 0 && c->h > 0,
		      "%s produced invalid client %u geometry (%d,%d %dx%d)",
		      name, i, c->x, c->y, c->w, c->h);
		CHECK(c->x >= m.wx && c->y >= m.wy
		      && c->x + WIDTH(c) <= m.wx + m.ww
		      && c->y + HEIGHT(c) <= m.wy + m.wh,
		      "%s placed client %u outside the monitor", name, i);
	}
}

static void
test_layouts(void)
{
	check_layout("bstack", bstack, 4);
	check_layout("centeredmaster", centeredmaster, 5);
	check_layout("centeredfloatingmaster", centeredfloatingmaster, 4);
	check_layout("deck", deck, 4);
	check_layout("dwindle", dwindle, 5);
	check_layout("spiral", spiral, 5);
	check_layout("tile", tile, 4);
	check_layout("righttile", righttile, 4);
	check_layout("empty layout", tile, 0);

	CHECK(fabsf(adjustmfact(0.55f, -0.05f, righttile) - 0.60f) < 0.0001f,
	      "righttile master-factor adjustment has the wrong direction");
	CHECK(fabsf(adjustmfact(0.55f, 0.05f, tile) - 0.60f) < 0.0001f,
	      "tile master-factor adjustment has the wrong direction");
}

/* the count of stacked windows in the deck symbol, only when there are any */
static void
test_deck_symbol(void)
{
	Client c = {.bw = 2};
	Monitor m = {.ltsymbol = "[D]", .ww = 1000, .wh = 800, .nmaster = 2, .mfact = 0.5f, .clients = &c};

	deck(&m);
	CHECK(!strcmp(m.ltsymbol, "[D]"), "deck without a stack showed '%s'", m.ltsymbol);
	m.nmaster = 0;
	deck(&m);
	CHECK(!strcmp(m.ltsymbol, "D 1"), "deck with one stacked window showed '%s'", m.ltsymbol);
}

static void
test_fact_counts(void)
{
	Monitor m = {.nmaster = 2};
	Client clients[5];
	float mf, sf;
	int mr, sr, oh, ov, ih, iv;
	unsigned int n;

	reset_clients(clients, 5);
	clients[1].isfloating = 1;
	m.clients = clients;
	getgaps(&m, &oh, &ov, &ih, &iv, &n);
	CHECK(n == 4, "getgaps counted a floating client");
	getfacts(&m, n, 101, 203, &mf, &sf, &mr, &sr);
	CHECK(mf == 2.0f && sf == 2.0f && mr == 1 && sr == 1,
	      "getfacts did not split four tiled clients and their remainders");
	m.nmaster = 0;
	getfacts(&m, n, 101, 203, &mf, &sf, &mr, &sr);
	CHECK(mf == 0.0f && sf == 4.0f && mr == 101 && sr == 3,
	      "getfacts did not keep all tiled clients in the stack");
}

static void
test_centeredmaster_facts(void)
{
	static const struct {
		int nmaster;
		int rects[6][4];
	} cases[] = {
		{0, {{0, 0, 101, 21}, {-1, -1, -1, -1}, {0, 21, 101, 20},
		     {0, 41, 101, 20}, {0, 61, 101, 20}, {0, 81, 101, 20}}},
		{1, {{25, 0, 50, 101}, {-1, -1, -1, -1}, {75, 0, 25, 50},
		     {0, 0, 25, 51}, {75, 50, 25, 51}, {0, 51, 25, 50}}},
		{2, {{25, 0, 50, 51}, {-1, -1, -1, -1}, {25, 51, 50, 50},
		     {75, 0, 25, 50}, {0, 0, 25, 101}, {75, 50, 25, 51}}},
		{6, {{0, 0, 101, 21}, {-1, -1, -1, -1}, {0, 21, 101, 20},
		     {0, 41, 101, 20}, {0, 61, 101, 20}, {0, 81, 101, 20}}},
	};
	Monitor m = {.ww = 101, .wh = 101, .mfact = 0.5f};
	Client clients[6];
	size_t j, i;

	for (j = 0; j < sizeof cases / sizeof cases[0]; j++) {
		reset_clients(clients, 6);
		clients[1].isfloating = 1;
		for (i = 0; i < 6; i++)
			clients[i].bw = 0;
		m.clients = clients;
		m.nmaster = cases[j].nmaster;
		centeredmaster(&m);
		for (i = 0; i < 6; i++)
			CHECK(clients[i].x == cases[j].rects[i][0]
			      && clients[i].y == cases[j].rects[i][1]
			      && clients[i].w == cases[j].rects[i][2]
			      && clients[i].h == cases[j].rects[i][3],
			      "centeredmaster with %d masters changed client %zu geometry (%d,%d %dx%d)",
			      m.nmaster, i, clients[i].x, clients[i].y, clients[i].w, clients[i].h);
	}
}

static void
test_stack_geometry(void)
{
	static const struct {
		void (*layout)(Monitor *);
		int ww, wh;
		int rects[4][4];
	} cases[] = {
		{bstack, 200, 100, {{46, 30, 182, 40}, {-1, -1, -1, -1},
		                    {46, 76, 89, 40}, {139, 76, 89, 40}}},
		{bstack, 100, 200, {{46, 30, 82, 90}, {-1, -1, -1, -1},
		                    {46, 126, 39, 90}, {89, 126, 39, 90}}},
		{centeredfloatingmaster, 200, 100, {{87, 35, 100, 76}, {-1, -1, -1, -1},
		                                    {46, 30, 89, 86}, {139, 30, 89, 86}}},
		{centeredfloatingmaster, 100, 200, {{42, 73, 90, 100}, {-1, -1, -1, -1},
		                                    {46, 30, 39, 186}, {89, 30, 39, 186}}},
	};
	Monitor m = {.wx = 37, .wy = 23, .gappih = 6, .gappiv = 4,
	             .gappoh = 7, .gappov = 9, .nmaster = 1, .mfact = 0.5f};
	Client clients[4];
	size_t i, j;

	for (j = 0; j < sizeof cases / sizeof cases[0]; j++) {
		reset_clients(clients, 4);
		clients[1].isfloating = 1;
		for (i = 0; i < 4; i++)
			clients[i].bw = 0;
		m.clients = clients;
		m.ww = cases[j].ww;
		m.wh = cases[j].wh;
		cases[j].layout(&m);
		for (i = 0; i < 4; i++)
			CHECK(clients[i].x == cases[j].rects[i][0]
			      && clients[i].y == cases[j].rects[i][1]
			      && clients[i].w == cases[j].rects[i][2]
			      && clients[i].h == cases[j].rects[i][3],
			      "stack geometry case %zu client %zu changed (%d,%d %dx%d)",
			      j, i, clients[i].x, clients[i].y, clients[i].w, clients[i].h);
	}
}

static void
test_facts_and_gaps(void)
{
	Monitor m = {.nmaster = 1, .gappih = 20, .gappiv = 10,
	             .gappoh = 30, .gappov = 40};
	Client first = {.next = NULL};
	Client second = {0};
	float mf, sf;
	int mr, sr, oh, ov, ih, iv;
	unsigned int n;
	Arg arg = {.i = -50};

	m.clients = &first;
	getfacts(&m, 1, 100, 200, &mf, &sf, &mr, &sr);
	CHECK(mf == 1.0f && sf == 0.0f && mr == 0 && sr == 200,
	      "getfacts single-master result was %.1f %.1f %d %d", mf, sf, mr, sr);

	first.next = &second;
	getfacts(&m, 2, 100, 200, &mf, &sf, &mr, &sr);
	CHECK(mf == 1.0f && sf == 1.0f && mr == 0 && sr == 0,
	      "getfacts split result was %.1f %.1f %d %d", mf, sf, mr, sr);

	selmon = &m;
	arrange_calls = 0;
	setgaps(-1, -2, 3, 4);
	CHECK(m.gappoh == 0 && m.gappov == 0 && m.gappih == 3 && m.gappiv == 4,
	      "setgaps did not clamp negative values");
	CHECK(arrange_calls == 1, "setgaps did not arrange the selected monitor");
	incrgaps(&arg);
	CHECK(m.gappoh == 0 && m.gappov == 0 && m.gappih == 0 && m.gappiv == 0,
	      "incrgaps did not use the shared increment");

	getgaps(&m, &oh, &ov, &ih, &iv, &n);
	CHECK(oh == 0 && ov == 0 && ih == 0 && iv == 0 && n == 2,
	      "getgaps returned %d %d %d %d %u", oh, ov, ih, iv, n);
	defaultgaps(NULL);
	CHECK(m.gappoh == gappoh && m.gappov == gappov
	      && m.gappih == gappih && m.gappiv == gappiv,
	      "defaultgaps did not restore configured gaps");

	arrange_calls = 0;
	togglegaps(NULL);
	getgaps(&m, &oh, &ov, &ih, &iv, &n);
	CHECK(oh == 0 && ov == 0 && ih == 0 && iv == 0,
	      "togglegaps did not disable all gaps");
	CHECK(arrange_calls == 1, "togglegaps did not arrange all monitors");
	togglegaps(NULL);
	smartgaps = 1;
	m.clients->next = NULL;
	getgaps(&m, &oh, &ov, &ih, &iv, &n);
	CHECK(oh == 0 && ov == 0 && ih == gappih && iv == gappiv,
	      "smartgaps did not remove outer gaps for one client");
	smartgaps = 0;
	selmon = NULL;
}

int
main(void)
{
	test_layouts();
	test_deck_symbol();
	test_fact_counts();
	test_centeredmaster_facts();
	test_stack_geometry();
	test_facts_and_gaps();
	if (failures)
		return EXIT_FAILURE;
	puts("layout regression checks passed");
	return EXIT_SUCCESS;
}
