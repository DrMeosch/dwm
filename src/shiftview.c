/** Function to shift the current view to the left/right
 *
 * @param: "arg->i" stores the number of tags to shift right (positive value)
 *          or left (negative value)
 */
void
shiftview(const Arg *arg)
{
	Arg shifted;
	Client *c;
	unsigned int tagmask = 0;

	for (c = selmon->clients; c; c = c->next)
		if (!(c->tags & SPTAGMASK))
			tagmask = tagmask | c->tags;

	shifted.ui = selmon->tagset[selmon->seltags] & ~SPTAGMASK;
	do {
		if (arg->i > 0) /* left circular shift */
			shifted.ui = (shifted.ui << arg->i)
			   | (shifted.ui >> (LENGTH(tags) - arg->i));
		else /* right circular shift */
			shifted.ui = (shifted.ui >> (- arg->i)
			   | shifted.ui << (LENGTH(tags) + arg->i));
		shifted.ui &= ~SPTAGMASK;
	} while (tagmask && !(shifted.ui & tagmask));

	view(&shifted);
}

void
shifttag(const Arg *arg)
{
	Arg a;
	Client *c;
	unsigned int tagmask = 0;
	int n = LENGTH(tags);
	int count = 0;
	unsigned int nextseltags = selmon->tagset[selmon->seltags] & ~SPTAGMASK;

	for (c = selmon->clients; c; c = c->next)
		tagmask |= c->tags;

	do {
		if (arg->i > 0) /* left circular shift */
			nextseltags = (nextseltags << arg->i) | (nextseltags >> (n - arg->i));
		else /* right circular shift */
			nextseltags = (nextseltags >> -arg->i) | (nextseltags << (n + arg->i));
		nextseltags &= (1U << n) - 1; /* the next bits are the scratchpads */
	} while (!(nextseltags & tagmask) && ++count < 10);

	if (count < 10) {
		a.ui = nextseltags;
		tag(&a);
	}
}

