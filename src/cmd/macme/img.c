/*
 * macme: windows whose body shows an image.
 * A client writes an image(6) to the window's image file;
 * when the file is closed, the body shows it.  Scrolling
 * works as usual, and clicks on the image are sent to the
 * event file as "MI x y 0 1 b" (x and y in the image, b the buttons).
 * The ctl message noimage goes back to text, and pagekeys
 * makes PgUp, PgDn, Home and End come as "KX" events for
 * pgup, pgdown, home and end instead of scrolling, and sweeps
 * lets B1 sweep a rectangle, sent as "MI x0 y0 0 n 1 x1 y1".
 * With pagekeys, insisting with the wheel (or a swipe) past the
 * end or the start of the image sends pgdown or pgup, and the
 * image for pgup is shown from its end. zoomtaps makes a double
 * tap (smart zoom, from devdraw) come as zoomtap; the next image
 * keeps the tapped point under the mouse. With pagekeys, space
 * scrolls down, and sends pgdown once the end of the image is
 * shown, and backspace scrolls up, and sends pgup (shown from
 * its end) once the start is shown; digits and Return send
 * "goto n". The ctl message showat y scrolls to show the image
 * line y (e.g., a match found by the client), keep makes the next
 * image keep the scroll position (e.g., to highlight text on it),
 * and selects adds the count of B1 clicks in a row to clicks
 * ("1 n" instead of "1") and sends Cmd-A as selall.
 * Reading the image file gives the size of the panel and of
 * the image, to fit the image to the panel.
 * nemo
 */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <thread.h>
#include <cursor.h>
#include <mouse.h>
#include <keyboard.h>
#include <frame.h>
#include <fcall.h>
#include <plumb.h>
#include <libsec.h>
#include "dat.h"
#include "fns.h"

static Rectangle
imgrect(Window *w)
{
	Rectangle r;

	r = w->body.all;
	r.min.x += Scrollwid+Scrollgap;
	return r;
}

static void
imgclamp(Window *w)
{
	Rectangle r;
	int mx, my;

	r = imgrect(w);
	mx = Dx(w->img->r) - Dx(r);
	my = Dy(w->img->r) - Dy(r);
	if(w->imgoff.x > mx)
		w->imgoff.x = mx;
	if(w->imgoff.y > my)
		w->imgoff.y = my;
	if(w->imgoff.x < 0)
		w->imgoff.x = 0;
	if(w->imgoff.y < 0)
		w->imgoff.y = 0;
}

void
imgscrdraw(Window *w)
{
	Rectangle r, t;
	int tot, vis;

	if(w->img == nil)
		return;
	r = w->body.scrollr;
	if(Dy(r) <= 0)
		return;
	tot = Dy(w->img->r);
	vis = Dy(imgrect(w));
	t = r;
	if(tot > 0){
		t.min.y = r.min.y + (vlong)Dy(r)*w->imgoff.y/tot;
		t.max.y = r.min.y + (vlong)Dy(r)*(w->imgoff.y+vis)/tot;
	}
	if(t.max.y > r.max.y)
		t.max.y = r.max.y;
	if(t.max.y < t.min.y+2)
		t.max.y = t.min.y+2;
	draw(screen, r, w->body.fr.cols[BORD], nil, ZP);
	draw(screen, t, w->body.fr.cols[BACK], nil, ZP);
	t.min.x = t.max.x-1;
	draw(screen, t, w->body.fr.cols[BORD], nil, ZP);
}

void
imgdraw(Window *w)
{
	Rectangle r;

	if(w->img == nil)
		return;
	r = imgrect(w);
	if(Dx(r) <= 0 || Dy(r) <= 0)
		return;
	imgclamp(w);
	draw(screen, r, w->body.fr.cols[BACK], nil, ZP);
	draw(screen, r, w->img, nil, addpt(w->img->r.min, w->imgoff));
	imgscrdraw(w);
	flushimage(display, 1);
}

void
imgscroll(Window *w, int dy)
{
	Point o;

	if(w->img == nil)
		return;
	o = w->imgoff;
	w->imgoff.y += dy;
	imgclamp(w);
	if(!eqpt(o, w->imgoff))
		imgdraw(w);
}

// is the end of the image shown?
static int
imgatend(Window *w)
{
	return w->img == nil ||
		w->imgoff.y+Dy(imgrect(w)) >= Dy(w->img->r);
}

// the ctl message showat: scroll so that the image line y
// is shown, a third of the way down, if it is not shown
void
imgshowat(Window *w, int y)
{
	int dy;

	if(w->img == nil)
		return;
	dy = Dy(imgrect(w));
	if(y >= w->imgoff.y && y < w->imgoff.y+dy)
		return;
	imgscroll(w, y - dy/3 - w->imgoff.y);
}

// sweep a rectangle with B1, from the screen point p, within r.
// Returns 0 if the mouse did not move (a click).
static int
imgsweep(Window *w, Point p, Rectangle r, Rectangle *sr)
{
	Point q;
	int moved;

	moved = 0;
	while(mousectl->m.buttons & 1){
		readmouse(mousectl);
		q = mousectl->m.xy;
		if(q.x < r.min.x)
			q.x = r.min.x;
		if(q.x >= r.max.x)
			q.x = r.max.x-1;
		if(q.y < r.min.y)
			q.y = r.min.y;
		if(q.y >= r.max.y)
			q.y = r.max.y-1;
		if(abs(q.x-p.x) > 3 || abs(q.y-p.y) > 3)
			moved = 1;
		if(moved){
			*sr = canonrect(Rpt(p, q));
			imgdraw(w);
			border(screen, *sr, -1, w->body.fr.cols[TEXT], ZP);
			flushimage(display, 1);
		}
	}
	if(moved){
		imgdraw(w);
		flushimage(display, 1);
	}
	return moved;
}

static void
waitup(void)
{
	while(mousectl->m.buttons & 7)
		readmouse(mousectl);
}

static int imgkey(Window*, char*);
static void imgclick(Window*, Point, Point, int);

static uint
ms(void)
{
	return nsec()/1000000;
}

enum {
	Overmax = 30,	// lines past the edge to turn the page
	Overfit = 8,	// the same, when the whole image is shown
	Overgap = 400,	// ms without wheel events for a new scroll
	Zoomwait = 250,	// ms without shift-wheel events to zoom
	Busymax = 3000,	// ms to wait for the image after a gesture
	Dropwait = 400,	// ms without gestures to take them again
	Clickgap = 500,	// ms between clicks in a row (as in acme)
	Clickmax = 4,	// clicks in a row counted
};

// The client takes a while to draw the image for a gesture (a page
// turn or a zoom): gestures that come meanwhile, and the rest of the
// scroll that made them, are dropped, or they would pile up.
static int
imgbusy(Window *w)
{
	uint now;

	now = ms();
	if((w->busy && now - w->busy < Busymax) || now - w->dropt < Dropwait){
		w->dropt = now;
		return 1;
	}
	w->busy = 0;
	return 0;
}

// send a gesture to the client
static void
imggesture(Window *w, char *name)
{
	w->busy = ms();
	if(w->busy == 0)
		w->busy = 1;
	imgkey(w, name);
}

// the wheel (or a swipe) went n lines past the end (or -n past
// the start) of the image: a new scroll there (after the wheel
// stops for Overgap ms) turns the page; the rest of the scroll
// that got there, or that turned the page, does not.
static void
imgover(Window *w, int n)
{
	uint now;
	int max;

	if(!w->pagekeys)
		return;
	if(imgbusy(w))
		return;
	now = ms();
	if(now - w->overt > Overgap){
		w->overok = TRUE;
		w->over = 0;
	}
	w->overt = now;
	if(!w->overok)
		return;
	if((n < 0) != (w->over < 0))
		w->over = 0;
	w->over += n;
	max = Overmax;
	if(Dy(w->img->r) <= Dy(imgrect(w)))
		max = Overfit;
	if(w->over >= max || w->over <= -max){
		w->imgend = w->over < 0;
		w->overok = FALSE;
		w->over = 0;
		imggesture(w, w->imgend ? "pgup" : "pgdown");
	}
}

// shift-wheel zooms are added up, and sent as "zoomby percent"
// once the wheel stops for Zoomwait ms (see imgzoomc). The next
// image keeps the point under the mouse there.
static int zoomid;	// window being zoomed
static int zoomn;	// wheel delta so far
static uint zoomt;	// time of the last event
static Point zoomxy;	// mouse there
static Timer *zoomtimer;

static void
imgzoom(Window *w, Point xy, int n)
{
	if(imgbusy(w))
		return;
	if(zoomid != w->id)
		zoomn = 0;
	zoomid = w->id;
	zoomn += n;
	zoomt = ms();
	zoomxy = xy;
	if(zoomtimer == nil)
		zoomtimer = timerstart(Zoomwait);
}

// the channel for mousethread to wait for a zoom, or nil
Channel*
imgzoomc(void)
{
	if(zoomtimer == nil)
		return nil;
	return zoomtimer->c;
}

// the zoom timer fired: send the zoom if the wheel stopped.
// Called with the row locked.
void
imgzoomfire(void)
{
	Window *w;
	Rectangle r;
	uint dt;
	double f;
	char buf[32];

	timerstop(zoomtimer);
	zoomtimer = nil;
	dt = ms() - zoomt;
	if(dt < Zoomwait){
		zoomtimer = timerstart(Zoomwait - dt);
		return;
	}
	w = lookid(zoomid, FALSE);
	f = 100*exp(zoomn*0.002);
	zoomid = 0;
	zoomn = 0;
	if(w == nil || w->img == nil || !w->zoomtaps)
		return;
	if(f < 50)
		f = 50;
	if(f > 200)
		f = 200;
	if((int)f == 100)
		return;
	winlock(w, 'M');
	r = imgrect(w);
	if(ptinrect(zoomxy, r)){
		w->tapped = TRUE;
		w->tapscr = subpt(zoomxy, r.min);
		w->tapimg = addpt(w->tapscr, w->imgoff);
		w->tapsz = Pt(Dx(w->img->r), Dy(w->img->r));
	}
	snprint(buf, sizeof buf, "zoomby %d", (int)f);
	imggesture(w, buf);
	winunlock(w);
}

void
imgmouse(Window *w, Mouse *m)
{
	Rectangle r, s;
	Point p;
	int n, h;
	char buf[64];

	h = w->body.fr.font->height;
	if((m->buttons & (8|16|4)) == (8|16|4)){
		// shift-wheel from devdraw: bit 0 for up, delta from bit 5
		if(w->zoomtaps && ptinrect(m->xy, imgrect(w)))
			imgzoom(w, m->xy, (m->buttons&1) ? m->buttons>>5 : -(m->buttons>>5));
		return;
	}
	if((m->buttons & (8|16|2)) == (8|16|2)){
		// double tap (smart zoom) from devdraw
		if(w->zoomtaps && ptinrect(m->xy, imgrect(w)) && !imgbusy(w)){
			r = imgrect(w);
			w->tapped = TRUE;
			w->tapscr = subpt(m->xy, r.min);
			w->tapimg = addpt(w->tapscr, w->imgoff);
			w->tapsz = Pt(Dx(w->img->r), Dy(w->img->r));
			imggesture(w, "zoomtap");
		}
		return;
	}
	if((m->buttons & (8|16)) == (8|16)){
		// horizontal swipe from devdraw: bit 0 for left, delta from bit 5
		n = m->buttons>>5;
		if(n < 1)
			n = 1;
		if(n > 30)
			n = 30;
		// the rest of a swipe that turned the page would move
		// the new one: drop it too
		if(imgbusy(w))
			return;
		p = w->imgoff;
		w->imgoff.x += (m->buttons&1) ? -n*h : n*h;
		imgclamp(w);
		if(eqpt(p, w->imgoff))
			imgover(w, (m->buttons&1) ? -n : n);
		else{
			// the rest of the swipe that got to the edge
			// does not turn the page
			w->over = 0;
			w->overok = FALSE;
			w->overt = ms();
			imgdraw(w);
		}
		return;
	}
	if(m->buttons & (8|16)){
		// devdraw on the mac sends how much to scroll (see acme)
		n = m->buttons/4;
		if(n < 0)
			n = -n;
		if(n < 1)
			n = 1;
		if(n > 30)
			n = 30;
		// the rest of a scroll that turned the page would move
		// the new one away from its top (or end): drop it too
		if(imgbusy(w))
			return;
		p = w->imgoff;
		imgscroll(w, (m->buttons&8) ? -n*h : n*h);
		if(eqpt(p, w->imgoff))
			imgover(w, (m->buttons&8) ? -n : n);
		else{
			// the rest of the scroll that got to the edge
			// does not turn the page
			w->over = 0;
			w->overok = FALSE;
			w->overt = ms();
		}
		return;
	}
	r = imgrect(w);
	s = w->body.scrollr;
	if(ptinrect(m->xy, s)){
		// as for text: 1 back, 2 absolute, 3 forward
		n = m->xy.y - s.min.y;
		if(m->buttons & 1)
			imgscroll(w, -(n > h ? n : h));
		else if(m->buttons & 2)
			imgscroll(w, (vlong)Dy(w->img->r)*n/Dy(s) - w->imgoff.y);
		else if(m->buttons & 4)
			imgscroll(w, n > h ? n : h);
		waitup();
		return;
	}
	if((m->buttons & 7) == 0 || !ptinrect(m->xy, r))
		return;
	activewin = w;
	p = addpt(addpt(subpt(m->xy, r.min), w->imgoff), w->img->r.min);
	if(w->sweeps && (m->buttons & 7) == 1){
		if(imgsweep(w, m->xy, r, &s)){
			s = rectaddpt(rectsubpt(s, r.min), addpt(w->imgoff, w->img->r.min));
			snprint(buf, sizeof buf, "1 %d %d", s.max.x, s.max.y);
			winevent(w, "I%d %d 0 %d %s\n", s.min.x, s.min.y, utflen(buf), buf);
			return;
		}
		imgclick(w, p, m->xy, 1);
		return;
	}
	imgclick(w, p, m->xy, m->buttons & 7);
}

// send a click on the image point p (at the screen point xy)
// with buttons b; with selects, B1 clicks in a row (double,
// triple...) come as "1 n".
static void
imgclick(Window *w, Point p, Point xy, int b)
{
	uint now;
	char buf[16];

	now = ms();
	if(w->selects && b == 1){
		if(now - w->clickt < Clickgap && w->nclick < Clickmax &&
		   abs(xy.x - w->clickxy.x) <= 4 && abs(xy.y - w->clickxy.y) <= 4)
			w->nclick++;
		else
			w->nclick = 1;
		w->clickt = now;
		w->clickxy = xy;
		snprint(buf, sizeof buf, "1 %d", w->nclick);
	}else
		snprint(buf, sizeof buf, "%d", b);
	// the buttons go in the text: in the flag, 2 would mean
	// an expansion follows (see acme(4))
	winevent(w, "I%d %d 0 %d %s\n", p.x, p.y, utflen(buf), buf);
	waitup();
}

// send a page key to the client as if name was executed
static int
imgkey(Window *w, char *name)
{
	w->owner = 'K';
	winevent(w, "X0 0 0 %d %s\n", utflen(name), name);
	return 1;
}

// the ctl message send: text comes to the client as if executed
void
imgsend(Window *w, char *text)
{
	imgkey(w, text);
}

int
imgtype(Window *w, Rune r)
{
	int h, page;
	char buf[32];

	if(w->pagekeys)
		switch(r){
		case Kpgup:
			return imgkey(w, "pgup");
		case Kpgdown:
			return imgkey(w, "pgdown");
		case Khome:
			return imgkey(w, "home");
		case Kend:
			return imgkey(w, "end");
		case ' ':
			if(!imgatend(w))
				break;
			if(!imgbusy(w))
				imggesture(w, "pgdown");
			return 1;
		case Kbs:
			if(w->npageno > 0){
				w->pageno /= 10;
				w->npageno--;
				return 1;
			}
			if(w->imgoff.y > 0)
				break;
			if(!imgbusy(w)){
				w->imgend = TRUE;
				w->overt = ms();
				imggesture(w, "pgup");
			}
			return 1;
		case '\n':
			if(w->npageno == 0)
				return 1;
			snprint(buf, sizeof buf, "goto %d", w->pageno);
			w->pageno = 0;
			w->npageno = 0;
			return imgkey(w, buf);
		case Kesc:
			w->pageno = 0;
			w->npageno = 0;
			return 1;
		default:
			if(r >= '0' && r <= '9' && w->npageno < 6){
				w->pageno = 10*w->pageno + r - '0';
				w->npageno++;
				return 1;
			}
		}
	if(w->selects && r == Kcmd+'a')
		return imgkey(w, "selall");
	h = w->body.fr.font->height;
	page = Dy(imgrect(w)) - h;
	switch(r){
	case Kdown:
	case Kscrollonedown:
		imgscroll(w, 3*h);
		break;
	case Kup:
	case Kscrolloneup:
		imgscroll(w, -3*h);
		break;
	case Kpgdown:
	case ' ':
		imgscroll(w, page);
		break;
	case Kpgup:
	case Kbs:
		imgscroll(w, -page);
		break;
	case Khome:
		imgscroll(w, -w->imgoff.y);
		break;
	case Kend:
		imgscroll(w, Dy(w->img->r));
		break;
	case Kleft:
		w->imgoff.x -= 3*h;
		imgdraw(w);
		break;
	case Kright:
		w->imgoff.x += 3*h;
		imgdraw(w);
		break;
	default:
		return 0;
	}
	return 1;
}

// show the image written to the image file
char*
imgload(Window *w)
{
	static char err[ERRMAX];
	Image *i;
	int fd;

	fd = tempfile();
	if(fd < 0)
		return "can't create temp file";
	if(write(fd, w->imgbuf, w->nimgbuf) != w->nimgbuf){
		close(fd);
		return "can't write temp file";
	}
	free(w->imgbuf);
	w->imgbuf = nil;
	w->nimgbuf = 0;
	seek(fd, 0, 0);
	i = readimage(display, fd, 0);
	close(fd);
	if(i == nil){
		snprint(err, sizeof err, "bad image: %r");
		return err;
	}
	// the offset is clamped when drawn
	if(!w->keepoff){
		w->imgoff = ZP;
		if(w->tapped && w->img != nil && Dx(w->img->r) > 0 && Dy(w->img->r) > 0){
			w->imgoff.x = (vlong)w->tapimg.x*Dx(i->r)/w->tapsz.x - w->tapscr.x;
			w->imgoff.y = (vlong)w->tapimg.y*Dy(i->r)/w->tapsz.y - w->tapscr.y;
		}else if(w->imgend && ms() - w->overt < 5000)
			w->imgoff.y = Dy(i->r);
	}
	w->tapped = FALSE;
	w->imgend = FALSE;
	w->keepoff = FALSE;
	w->busy = 0;
	if(w->img != nil)
		freeimage(w->img);
	w->img = i;
	winresize(w, w->r, FALSE, TRUE);
	flushimage(display, 1);
	return nil;
}

void
imgfree(Window *w)
{
	if(w->img != nil)
		freeimage(w->img);
	w->img = nil;
	free(w->imgbuf);
	w->imgbuf = nil;
	w->nimgbuf = 0;
	w->pagekeys = FALSE;
	w->sweeps = FALSE;
	w->zoomtaps = FALSE;
	w->selects = FALSE;
	w->tapped = FALSE;
	w->imgend = FALSE;
	w->keepoff = FALSE;
	w->npageno = 0;
	w->pageno = 0;
}

// panel and image sizes, for the image file
void
imgsize(Window *w, char *buf)
{
	Rectangle r;
	int dx, dy;

	r = imgrect(w);
	dx = dy = 0;
	if(w->img != nil){
		dx = Dx(w->img->r);
		dy = Dy(w->img->r);
	}
	sprint(buf, "%11d %11d %11d %11d ", Dx(r), Dy(r), dx, dy);
}
