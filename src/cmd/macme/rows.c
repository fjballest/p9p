#include <u.h>
#include <libc.h>
#include <draw.h>
#include <thread.h>
#include <cursor.h>
#include <mouse.h>
#include <keyboard.h>
#include <frame.h>
#include <fcall.h>
#include <bio.h>
#include <plumb.h>
#include <libsec.h>
#include "dat.h"
#include "fns.h"

static Rune Lcolhdr[] = {
	'N', 'e', 'w', 'c', 'o', 'l', ' ',
	'K', 'i', 'l', 'l', ' ',
	'P', 'u', 't', 'a', 'l', 'l', ' ',
	'D', 'u', 'm', 'p', ' ',
	'S', 'i', 'z', 'e', ' ',
	'H', 'i', 'd', 'e', ' ',
	'S', 'h', 'o', 'w', ' ',
	'E', 'x', 'i', 't', ' ',
	0
};

void
rowinit(Row *row, Rectangle r)
{
	Rectangle r1;
	Text *t;

	draw(screen, r, display->white, nil, ZP);
	row->r = r;
	row->col = nil;
	row->ncol = 0;
	r1 = r;
	r1.max.y = r1.min.y + font->height;
	t = &row->tag;
	textinit(t, fileaddtext(nil, t), r1, rfget(FALSE, FALSE, FALSE, nil), tagcols);
	t->what = Rowtag;
	t->row = row;
	t->w = nil;
	t->col = nil;
	r1.min.y = r1.max.y;
	r1.max.y += Border;
	draw(screen, r1, display->black, nil, ZP);
	textinsert(t, 0, Lcolhdr, 39, TRUE);
	textsetselect(t, t->file->b.nc, t->file->b.nc);
}

// nemo: adjust rows so they have equal widths.
void
rowsize(Row *row)
{
	Rectangle r, rr, r2;
	Column *d;
	int i, dx;

	for(i=0; i<row->ncol; i++)
		row->col[i]->hidden = FALSE;
	r = row->r;
	r.min.y = row->tag.fr.r.max.y+Border;
	draw(screen, r, display->white, nil, ZP);
	rr = r;
	dx = Dx(r)/row->ncol;
	rr.max.x = rr.min.x;
	for(i=0; i<row->ncol;i++){
		d=row->col[i];
		rr.min.x = rr.max.x;
		rr.max.x += dx;
		if(i>0){
			r2 = rr;
			r2.max.x = rr.min.x+Border;
			draw(screen, r2, display->black, nil, ZP);
			rr.min.x = r2.max.x;
		}
		colresize(d, rr);
	}
}

Column*
rowadd(Row *row, Column *c, int x)
{
	Rectangle r, r1;
	Column *d;
	int i;

	d = nil;
	r = row->r;
	r.min.y = row->tag.fr.r.max.y+Border;
	if(x<r.min.x && row->ncol>0){	/*steal 40% of last column by default */
		d = row->col[row->ncol-1];
		x = d->r.min.x + 3*Dx(d->r)/5;
	}
	/* look for column we'll land on */
	for(i=0; i<row->ncol; i++){
		d = row->col[i];
		if(x < d->r.max.x)
			break;
	}
	if(row->ncol > 0){
		if(i < row->ncol)
			i++;	/* new column will go after d */
		r = d->r;
		if(Dx(r) < 100)
			return nil;
		draw(screen, r, display->white, nil, ZP);
		r1 = r;
		r1.max.x = min(x-Border, r.max.x-50);
		if(Dx(r1) < 50)
			r1.max.x = r1.min.x+50;
		colresize(d, r1);
		r1.min.x = r1.max.x;
		r1.max.x = r1.min.x+Border;
		draw(screen, r1, display->black, nil, ZP);
		r.min.x = r1.max.x;
	}
	if(c == nil){
		c = emalloc(sizeof(Column));
		colinit(c, r);
		incref(&reffont.ref);
	}else
		colresize(c, r);
	c->row = row;
	c->tag.row = row;
	row->col = realloc(row->col, (row->ncol+1)*sizeof(Column*));
	memmove(row->col+i+1, row->col+i, (row->ncol-i)*sizeof(Column*));
	row->col[i] = c;
	row->ncol++;
	clearmouse();
	return c;
}

void
rowresize(Row *row, Rectangle r)
{
	int i, deltax;
	Rectangle or, r1, r2;
	Column *c;

	or = row->r;
	deltax = r.min.x - or.min.x;
	row->r = r;
	r1 = r;
	r1.max.y = r1.min.y + font->height;
	textresize(&row->tag, r1, TRUE);
	r1.min.y = r1.max.y;
	r1.max.y += Border;
	draw(screen, r1, display->black, nil, ZP);
	r.min.y = r1.max.y;
	r1 = r;
	r1.max.x = r1.min.x;
	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		r1.min.x = r1.max.x;
		/* the test should not be necessary, but guarantee we don't lose a pixel */
		if(i == row->ncol-1)
			r1.max.x = r.max.x;
		else
			r1.max.x = (c->r.max.x-or.min.x)*Dx(r)/Dx(or) + deltax;
		if(i > 0){
			r2 = r1;
			r2.max.x = r2.min.x+Border;
			draw(screen, r2, display->black, nil, ZP);
			r1.min.x = r2.max.x;
		}
		colresize(c, r1);
	}
}

// nemo: width of a hidden column: its box and a bit of its tag
static int
hiddenwid(void)
{
	return Scrollwid+Scrollgap+stringwidth(font, "New ");
}

// lay out the columns: hidden ones get hiddenwid(), and
// the others share the rest in proportion to their widths
// (savew for those being shown again).
static void
rowlayout(Row *row)
{
	Rectangle r, rr, r2;
	Column *c;
	int i, nvis, avail, tot, w, last;

	nvis = 0;
	tot = 0;
	last = -1;
	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		if(!c->hidden){
			nvis++;
			if(c->savew <= 0)
				c->savew = Dx(c->r);
			tot += c->savew;
			last = i;
		}
	}
	if(nvis == 0)
		return;
	r = row->r;
	r.min.y = row->tag.fr.r.max.y+Border;
	avail = Dx(r) - (row->ncol-nvis)*hiddenwid() - (row->ncol-1)*Border;
	if(avail < nvis*(80+Scrollwid))
		return;	// no room
	draw(screen, r, display->white, nil, ZP);
	rr = r;
	rr.max.x = rr.min.x;
	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		rr.min.x = rr.max.x;
		if(i > 0){
			r2 = rr;
			r2.max.x = rr.min.x+Border;
			draw(screen, r2, display->black, nil, ZP);
			rr.min.x = r2.max.x;
		}
		if(c->hidden)
			w = hiddenwid();
		else if(i == last)	// takes what is left
			w = r.max.x - rr.min.x - (row->ncol-1-i)*(hiddenwid()+Border);
		else
			w = (vlong)c->savew*avail/tot;
		rr.max.x = rr.min.x + w;
		if(i == row->ncol-1)
			rr.max.x = r.max.x;
		colresize(c, rr);
	}
	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		if(!c->hidden)
			c->savew = 0;
	}
}

// button 1 on a column box hides the column, or shows it again
static void
rowhidecol(Row *row, Column *c)
{
	int i, nvis;

	if(c->hidden){
		c->hidden = FALSE;
		rowlayout(row);
		return;
	}
	nvis = 0;
	for(i=0; i<row->ncol; i++)
		if(!row->col[i]->hidden)
			nvis++;
	if(nvis <= 1)
		return;
	c->savew = Dx(c->r);
	c->hidden = TRUE;
	rowlayout(row);
}

// button 3 on a column box hides all other columns,
// or shows them all again if they are hidden.
static void
rowonlycol(Row *row, Column *c)
{
	int i, all, tot;
	Column *d;

	all = TRUE;
	for(i=0; i<row->ncol; i++){
		d = row->col[i];
		if(d != c && !d->hidden)
			all = FALSE;
	}
	if(all && !c->hidden){
		for(i=0; i<row->ncol; i++)
			row->col[i]->hidden = FALSE;
		// the others get back their widths, c the rest
		tot = 0;
		for(i=0; i<row->ncol; i++)
			if(row->col[i] != c)
				tot += row->col[i]->savew;
		c->savew = Dx(row->r) - tot;
		if(c->savew < 80+Scrollwid)
			c->savew = 80+Scrollwid;
		rowlayout(row);
		return;
	}
	for(i=0; i<row->ncol; i++){
		d = row->col[i];
		if(d != c && !d->hidden){
			d->savew = Dx(d->r);
			d->hidden = TRUE;
		}
	}
	c->hidden = FALSE;
	rowlayout(row);
}

void
rowdragcol(Row *row, Column *c, int _0)
{
	Rectangle r;
	int i, b, x;
	Point p, op;
	Column *d;

	USED(_0);

	clearmouse();
	setcursor2(mousectl, &boxcursor, &boxcursor2);
	b = mouse->buttons;
	op = mouse->xy;
	while(mouse->buttons == b)
		readmouse(mousectl);
	setcursor(mousectl, nil);
	if(mouse->buttons){
		while(mouse->buttons)
			readmouse(mousectl);
		return;
	}

	for(i=0; i<row->ncol; i++)
		if(row->col[i] == c)
			goto Found;
	error("can't find column");

  Found:
	p = mouse->xy;
	if((abs(p.x-op.x)<5 && abs(p.y-op.y)<5)){
		// nemo: like window boxes, but for columns
		if(b == 1)
			rowhidecol(row, c);
		else if(b == 4)
			rowonlycol(row, c);
		return;
	}
	if((i>0 && p.x<row->col[i-1]->r.min.x) || (i<row->ncol-1 && p.x>c->r.max.x)){
		/* shuffle */
		x = c->r.min.x;
		rowclose(row, c, FALSE);
		if(rowadd(row, c, p.x) == nil)	/* whoops! */
		if(rowadd(row, c, x) == nil)		/* WHOOPS! */
		if(rowadd(row, c, -1)==nil){		/* shit! */
			rowclose(row, c, TRUE);
			return;
		}
		colmousebut(c);
		return;
	}
	if(i == 0)
		return;
	d = row->col[i-1];
	if(p.x < d->r.min.x+80+Scrollwid)
		p.x = d->r.min.x+80+Scrollwid;
	if(p.x > c->r.max.x-80-Scrollwid)
		p.x = c->r.max.x-80-Scrollwid;
	r = d->r;
	r.max.x = c->r.max.x;
	draw(screen, r, display->white, nil, ZP);
	r.max.x = p.x;
	colresize(d, r);
	r = c->r;
	r.min.x = p.x;
	r.max.x = r.min.x;
	r.max.x += Border;
	draw(screen, r, display->black, nil, ZP);
	r.min.x = r.max.x;
	r.max.x = c->r.max.x;
	colresize(c, r);
	colmousebut(c);
}

void
rowclose(Row *row, Column *c, int dofree)
{
	Rectangle r;
	int i;

	for(i=0; i<row->ncol; i++)
		if(row->col[i] == c)
			goto Found;
	error("can't find column");
  Found:
	r = c->r;
	if(dofree)
		colcloseall(c);
	row->ncol--;
	memmove(row->col+i, row->col+i+1, (row->ncol-i)*sizeof(Column*));
	row->col = realloc(row->col, row->ncol*sizeof(Column*));
	if(row->ncol == 0){
		draw(screen, r, display->white, nil, ZP);
		return;
	}
	if(i == row->ncol){		/* extend last column right */
		c = row->col[i-1];
		r.min.x = c->r.min.x;
		r.max.x = row->r.max.x;
	}else{			/* extend next window left */
		c = row->col[i];
		r.max.x = c->r.max.x;
	}
	draw(screen, r, display->white, nil, ZP);
	colresize(c, r);
}

Column*
rowwhichcol(Row *row, Point p)
{
	int i;
	Column *c;

	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		if(ptinrect(p, c->r))
			return c;
	}
	return nil;
}

Text*
rowwhich(Row *row, Point p)
{
	Column *c;

	if(ptinrect(p, row->tag.all))
		return &row->tag;
	c = rowwhichcol(row, p);
	if(c)
		return colwhich(c, p);
	return nil;
}

Text*
rowtype(Row *row, Rune r, Point p)
{
	Window *w;
	Text *t;

	if(r == 0)
		r = Runeerror;

	clearmouse();
	qlock(&row->lk);
	if(bartflag)
		t = barttext;
	else
		t = rowwhich(row, p);
	if(t!=nil && !(t->what==Tag && ptinrect(p, t->scrollr))){
		w = t->w;
		if(w == nil)
			texttype(t, r);
		else{
			winlock(w, 'K');
			wintype(w, t, r);
			/* Expand tag if necessary */
			if(t->what == Tag){
				t->w->tagsafe = FALSE;
				if(r == '\n')
					t->w->tagexpand = TRUE;
				winresize(w, w->r, TRUE, TRUE);
			}
			winunlock(w);
		}
	}
	qunlock(&row->lk);
	return t;
}

int
rowclean(Row *row)
{
	int clean;
	int i;

	clean = TRUE;
	for(i=0; i<nallcols(); i++)
		clean &= colclean(allcol(i));
	return clean;
}

// width of c, not hidden
static int
colwid(Column *c)
{
	if(c->hidden && c->savew > 0)
		return c->savew;
	return Dx(c->r);
}

static void
rowdump1(Row *row, Biobuf *b)
{
	int i, j, m, n, start, dumped, ci;
	double pct;
	vlong x, tot;
	uint q0, q1;
	char *buf, *a, *fontname, *fontfmt, *fontnamelo, *fontnamehi;
	Rune *r;
	Column *c;
	Window *w, *w1;
	Text *t;

	buf = fbufalloc();
	r = fbufalloc();
	Bprint(b, "%s\n", wdir);
	Bprint(b, "%s\n", fontnames[0]);
	Bprint(b, "%s\n", fontnames[1]);
	// nemo: hidden columns are dumped with the width they had
	// before hiding, and marked with C instead of c below.
	x = 0;
	for(i=0; i<row->ncol; i++)
		x += colwid(row->col[i]);
	tot = x;
	x = 0;
	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		Bprint(b, "%11.7f", 100.0*x/tot);
		x += colwid(c);
		if(i == row->ncol-1)
			Bputc(b, '\n');
		else
			Bputc(b, ' ');
	}
	for(i=0; i<nallcols(); i++){
		c = allcol(i);
		for(j=0; j<c->nw; j++)
			c->w[j]->body.file->dumpid = 0;
	}
	m = min(RBUFSIZE, row->tag.file->b.nc);
	bufread(&row->tag.file->b, 0, r, m);
	n = 0;
	while(n<m && r[n]!='\n')
		n++;
	Bprint(b, "w %.*S\n", n, r);
	for(i=0; i<row->ncol; i++){
		c = row->col[i];
		m = min(RBUFSIZE, c->tag.file->b.nc);
		bufread(&c->tag.file->b, 0, r, m);
		n = 0;
		while(n<m && r[n]!='\n')
			n++;
		Bprint(b, "%c%11d %.*S\n", c->hidden ? 'C' : 'c', i, n, r);
	}
	for(i=0; i<nallcols(); i++){
		c = allcol(i);
		for(j=0; j<c->nw; j++){
			w = c->w[j];
			wincommit(w, &w->tag);
			// hidden windows are dumped in the column they were in
			ci = i;
			pct = 100.0*(w->r.min.y-c->r.min.y)/Dy(c->r);
			if(ishidden(w)){
				for(ci=0; ci<row->ncol; ci++)
					if(row->col[ci] == w->hidecol)
						break;
				if(ci == row->ncol)
					ci = row->ncol-1;
				pct = 100.0*w->hidey;
			}
			t = &w->body;
			/* windows owned by others get special treatment */
			if(w->nopen[QWevent] > 0)
				if(w->dumpstr == nil)
					continue;
			/* zeroxes of external windows are tossed */
			if(t->file->ntext > 1)
				for(n=0; n<t->file->ntext; n++){
					w1 = t->file->text[n]->w;
					if(w == w1)
						continue;
					if(w1->nopen[QWevent])
						goto Continue2;
				}
			fontfmt = "%s";
			fontnamelo = "";
			fontnamehi = nil;
			if(t->reffont->f != font){
				fontnamelo = t->reffont->f->lodpi->name;
				if(t->reffont->f->hidpi != nil){
					fontfmt = "%s,%s";
					fontnamehi = t->reffont->f->hidpi->name;
				}
			}
			fontname = smprint(fontfmt, fontnamelo, fontnamehi);
			if(t->file->nname)
				a = runetobyte(t->file->name, t->file->nname);
			else
				a = emalloc(1);
			if(t->file->dumpid){
				dumped = FALSE;
				Bprint(b, "x%11d %11d %11d %11d %11.7f %s\n", ci, t->file->dumpid,
					w->body.q0, w->body.q1,
					pct,
					fontname);
			}else if(w->dumpstr){
				dumped = FALSE;
				Bprint(b, "e%11d %11d %11d %11d %11.7f %s\n", ci, t->file->dumpid,
					0, 0,
					pct,
					fontname);
			}else if((w->dirty==FALSE && access(a, 0)==0) || w->isdir){
				dumped = FALSE;
				t->file->dumpid = w->id;
				Bprint(b, "f%11d %11d %11d %11d %11.7f %s\n", ci, w->id,
					w->body.q0, w->body.q1,
					pct,
					fontname);
			}else{
				dumped = TRUE;
				t->file->dumpid = w->id;
				Bprint(b, "F%11d %11d %11d %11d %11.7f %11d %s\n", ci, j,
					w->body.q0, w->body.q1,
					pct,
					w->body.file->b.nc, fontname);
			}
			free(fontname);
			free(a);
			winctlprint(w, buf, 0);
			Bwrite(b, buf, strlen(buf));
			m = min(RBUFSIZE, w->tag.file->b.nc);
			bufread(&w->tag.file->b, 0, r, m);
			n = 0;
			while(n<m) {
				start = n;
				while(n<m && r[n]!='\n')
					n++;
				Bprint(b, "%.*S", n-start, r+start);
				if(n<m) {
					Bputc(b, 0xff); // \n in tag becomes 0xff byte (invalid UTF)
					n++;
				}
			}
			Bprint(b, "\n");
			if(dumped){
				q0 = 0;
				q1 = t->file->b.nc;
				while(q0 < q1){
					n = q1 - q0;
					if(n > BUFSIZE/UTFmax)
						n = BUFSIZE/UTFmax;
					bufread(&t->file->b, q0, r, n);
					Bprint(b, "%.*S", n, r);
					q0 += n;
				}
			}
			if(w->dumpstr){
				if(w->dumpdir)
					Bprint(b, "%s\n%s\n", w->dumpdir, w->dumpstr);
				else
					Bprint(b, "\n%s\n", w->dumpstr);
			}
    Continue2:;
		}
	}
	fbuffree(r);
	fbuffree(buf);
}

void
rowdump(Row *row, char *file)
{
	int fd;
	Biobuf *b;
	Dir d, *od;
	char *buf, *tmp, *p;

	if(row->ncol == 0)
		return;
	tmp = nil;
	buf = nil;
	if(file == nil)
		file = dumpfile;
	if(file == nil){
		if(home == nil){
			warning(nil, "can't find file for dump: $home not defined\n");
			goto Rescue;
		}
		buf = fbufalloc();
		sprint(buf, "%s/acme.dump", home);
		file = buf;
	}
	tmp = smprint("%s.XXXXXX", file);
	fd = opentemp(tmp, OWRITE);
	if(fd < 0){
		warning(nil, "can't create temp file for %s: %r\n", file);
		goto Rescue;
	}
	b = emalloc(sizeof(Biobuf));
	Binit(b, fd, OWRITE);
	rowdump1(row, b);
	Bterm(b);
	close(fd);
	free(b);
	nulldir(&d);
	od = dirstat(file);
	if(od != nil){
		d.mode = od->mode;
		free(od);
	}
	p = strrchr(file, '/');
	d.name = p != nil ? p+1 : file;
	if(dirwstat(tmp, &d) < 0){
		warning(nil, "can't rename %s to %s: %r\n", tmp, file);
	}

   Rescue:
   	free(tmp);
	fbuffree(buf);
}

static
char*
rdline(Biobuf *b, int *linep)
{
	char *l;

	l = Brdline(b, '\n');
	if(l)
		(*linep)++;
	return l;
}

/*
 * Get font names from load file so we don't load fonts we won't use
 */
void
rowloadfonts(char *file)
{
	int i;
	Biobuf *b;
	char *l;

	b = Bopen(file, OREAD);
	if(b == nil)
		return;
	/* current directory */
	l = Brdline(b, '\n');
	if(l == nil)
		goto Return;
	/* global fonts */
	for(i=0; i<2; i++){
		l = Brdline(b, '\n');
		if(l == nil)
			goto Return;
		l[Blinelen(b)-1] = 0;
		if(*l && strcmp(l, fontnames[i])!=0){
			free(fontnames[i]);
			fontnames[i] = estrdup(l);
		}
	}
    Return:
	Bterm(b);
}

// Windows of external commands (e entries) in a loaded dump.
// The commands make their windows later, wherever acme puts
// new windows; when one sets the dump string it was loaded
// with, rowplace moves it back to where it was.
typedef struct Place Place;
struct Place
{
	char	*cmd;
	int	col;
	double	percent;
	Place	*next;
};
static Place *places;

static void
addplace(char *cmd, int col, double percent)
{
	Place *p, **pp;

	p = emalloc(sizeof *p);
	p->cmd = estrdup(cmd);
	p->col = col;
	p->percent = percent;
	for(pp=&places; *pp!=nil; pp=&(*pp)->next)
		;
	*pp = p;
}

static void
clearplaces(void)
{
	Place *p;

	while((p = places) != nil){
		places = p->next;
		free(p->cmd);
		free(p);
	}
}

static void winplace(Window*, Column*, double);

void
rowplace(Window *w)
{
	Place *p, **pp;

	if(w->dumpstr == nil || w->col == nil)
		return;
	for(pp=&places; (p=*pp)!=nil; pp=&p->next)
		if(strcmp(p->cmd, w->dumpstr) == 0)
			break;
	if(p == nil)
		return;
	*pp = p->next;
	if(p->col < row.ncol)
		winplace(w, row.col[p->col], p->percent);
	free(p->cmd);
	free(p);
}

// Move w to column c, percent of the way down (at the end if
// percent is negative). A window already in c stays in its place
// among the others, but its top moves to that height.
static void
winplace(Window *w, Column *c, double percent)
{
	Rectangle r, r1;
	Window *v;
	int i, y, ht;

	y = c->r.min.y+(percent*Dy(c->r))/100+0.5;
	if(percent<0 || y<c->r.min.y || y>=c->r.max.y)
		y = -1;
	if(w->col != c || y < 0){
		colclose(w->col, w, FALSE);
		coladd(c, w, nil, y);
		if(y < 0)
			return;
	}
	// coladd leaves the window above with just room for its
	// text: move the border between them to y, if both fit.
	for(i=0; i<c->nw; i++)
		if(c->w[i] == w)
			break;
	if(i == 0 || i == c->nw || w->r.min.y == y)
		return;
	v = c->w[i-1];
	ht = v->tag.fr.font->height + v->body.fr.font->height + Border + 1;
	if(y < v->r.min.y+ht || y > w->r.max.y-ht)
		return;
	r = v->r;
	r.max.y = y-Border;
	r.max.y = winresize(v, r, FALSE, TRUE);
	r1 = r;
	r1.min.y = r.max.y;
	r1.max.y = r1.min.y+Border;
	draw(screen, r1, display->black, nil, ZP);
	r = w->r;
	r.min.y = r1.max.y;
	winresize(w, r, FALSE, TRUE);
}

// The ctl message "place n percent": move w to the n-th visible
// column (from 0; from the right if n is negative), percent of
// the way down (at the end if negative), so that clients like
// apascdb can lay out their windows. Returns an error string or nil.
char*
rowmove(Window *w, int n, double percent)
{
	Column *c, *vis[64];
	int i, nvis;

	if(w->col == nil)
		return "window has no column";
	nvis = 0;
	for(i=0; i<row.ncol && nvis<nelem(vis); i++)
		if(!row.col[i]->hidden)
			vis[nvis++] = row.col[i];
	if(nvis == 0)
		return "no columns";
	if(n < 0)
		n += nvis;
	if(n < 0)
		n = 0;
	if(n >= nvis)
		n = nvis-1;
	c = vis[n];
	if(percent > 100)
		percent = 100;
	winplace(w, c, percent);
	return nil;
}

int
rowload(Row *row, char *file, int initing)
{
	int i, j, line, y, nr, nfontr, n, ns, ndumped, dumpid, x, fd, done, hidden;
	double percent;
	Biobuf *b, *bout;
	char *buf, *l, *t, *fontname;
	Rune *r, *fontr;
	int rune;
	Column *c, *c1, *c2;
	uint q0, q1;
	Rectangle r1, r2;
	Window *w;

	buf = fbufalloc();
	if(file == nil)
		file = dumpfile;
	if(file == nil){
		if(home == nil){
			warning(nil, "can't find file for load: $home not defined\n");
			goto Rescue1;
		}
		sprint(buf, "%s/acme.dump", home);
		file = buf;
	}
	b = Bopen(file, OREAD);
	if(b == nil){
		warning(nil, "can't open load file %s: %r\n", file);
		goto Rescue1;
	}
	clearplaces();
	/* current directory */
	line = 0;
	l = rdline(b, &line);
	if(l == nil)
		goto Rescue2;
	l[Blinelen(b)-1] = 0;
	if(chdir(l) < 0){
		warning(nil, "can't chdir %s\n", l);
		goto Rescue2;
	}
	/* global fonts */
	for(i=0; i<2; i++){
		l = rdline(b, &line);
		if(l == nil)
			goto Rescue2;
		l[Blinelen(b)-1] = 0;
		if(*l && strcmp(l, fontnames[i])!=0)
			rfget(i, TRUE, i==0 && initing, l);
	}
	if(initing && row->ncol==0)
		rowinit(row, screen->clipr);
	l = rdline(b, &line);
	if(l == nil)
		goto Rescue2;
	j = Blinelen(b)/12;
	if(j<=0 || j>10)
		goto Rescue2;
	for(i=0; i<row->ncol; i++)
		row->col[i]->hidden = FALSE;
	hidden = FALSE;
	for(i=0; i<j; i++){
		percent = atof(l+i*12);
		if(percent<0 || percent>=100)
			goto Rescue2;
		x = row->r.min.x+percent*Dx(row->r)/100+0.5;
		if(i < row->ncol){
			if(i == 0)
				continue;
			c1 = row->col[i-1];
			c2 = row->col[i];
			r1 = c1->r;
			r2 = c2->r;
			if(x<Border)
				x = Border;
			r1.max.x = x-Border;
			r2.min.x = x;
			if(Dx(r1) < 50 || Dx(r2) < 50)
				continue;
			draw(screen, Rpt(r1.min, r2.max), display->white, nil, ZP);
			colresize(c1, r1);
			colresize(c2, r2);
			r2.min.x = x-Border;
			r2.max.x = x;
			draw(screen, r2, display->black, nil, ZP);
		}
		if(i >= row->ncol)
			rowadd(row, nil, x);
	}
	done = 0;
	while(!done){
		l = rdline(b, &line);
		if(l == nil)
			break;
		switch(l[0]){
		case 'C':	// nemo: hidden column
		case 'c':
			l[Blinelen(b)-1] = 0;
			i = atoi(l+1+0*12);
			if(i<0 || i>=row->ncol)
				goto Rescue2;
			if(l[0] == 'C'){
				row->col[i]->hidden = TRUE;
				hidden = TRUE;
			}
			r = bytetorune(l+1*12, &nr);
			ns = -1;
			for(n=0; n<nr; n++){
				if(r[n] == '/')
					ns = n;
				if(r[n] == ' ')
					break;
			}
			textdelete(&row->col[i]->tag, 0, row->col[i]->tag.file->b.nc, TRUE);
			textinsert(&row->col[i]->tag, 0, r+n+1, nr-(n+1), TRUE);
			free(r);
			break;
		case 'w':
			l[Blinelen(b)-1] = 0;
			r = bytetorune(l+2, &nr);
			ns = -1;
			for(n=0; n<nr; n++){
				if(r[n] == '/')
					ns = n;
				if(r[n] == ' ')
					break;
			}
			textdelete(&row->tag, 0, row->tag.file->b.nc, TRUE);
			textinsert(&row->tag, 0, r, nr, TRUE);
			free(r);
			rowfixtag(row);
			break;
		default:
			done = 1;
			break;
		}
	}
	for(;;){
		if(l == nil)
			break;
		dumpid = 0;
		switch(l[0]){
		case 'e':
			if(Blinelen(b) < 1+5*12+1)
				goto Rescue2;
			i = atoi(l+1+0*12);
			percent = atof(l+1+4*12);
			l = rdline(b, &line);	/* ctl line; ignored */
			if(l == nil)
				goto Rescue2;
			l = rdline(b, &line);	/* directory */
			if(l == nil)
				goto Rescue2;
			l[Blinelen(b)-1] = 0;
			if(*l == '\0'){
				if(home == nil)
					r = bytetorune("./", &nr);
				else{
					t = emalloc(strlen(home)+1+1);
					sprint(t, "%s/", home);
					r = bytetorune(t, &nr);
					free(t);
				}
			}else
				r = bytetorune(l, &nr);
			l = rdline(b, &line);	/* command */
			if(l == nil)
				goto Rescue2;
			t = emalloc(Blinelen(b)+1);
			memmove(t, l, Blinelen(b));
			if(i>=0 && i<=10){
				l[Blinelen(b)-1] = 0;
				addplace(l, i, percent);
			}
			run(nil, t, r, nr, TRUE, nil, nil, FALSE);
			/* r is freed in run() */
			goto Nextline;
		case 'f':
			if(Blinelen(b) < 1+5*12+1)
				goto Rescue2;
			fontname = l+1+5*12;
			ndumped = -1;
			break;
		case 'F':
			if(Blinelen(b) < 1+6*12+1)
				goto Rescue2;
			fontname = l+1+6*12;
			ndumped = atoi(l+1+5*12+1);
			break;
		case 'x':
			if(Blinelen(b) < 1+5*12+1)
				goto Rescue2;
			fontname = l+1+5*12;
			ndumped = -1;
			dumpid = atoi(l+1+1*12);
			break;
		default:
			goto Rescue2;
		}
		l[Blinelen(b)-1] = 0;
		fontr = nil;
		nfontr = 0;
		if(*fontname)
			fontr = bytetorune(fontname, &nfontr);
		i = atoi(l+1+0*12);
		j = atoi(l+1+1*12);
		q0 = atoi(l+1+2*12);
		q1 = atoi(l+1+3*12);
		percent = atof(l+1+4*12);
		if(i<0 || i>10)
			goto Rescue2;
		if(i > row->ncol)
			i = row->ncol;
		c = row->col[i];
		y = c->r.min.y+(percent*Dy(c->r))/100+0.5;
		if(y<c->r.min.y || y>=c->r.max.y)
			y = -1;
		if(dumpid == 0)
			w = coladd(c, nil, nil, y);
		else
			w = coladd(c, nil, lookid(dumpid, TRUE), y);
		if(w == nil)
			goto Nextline;
		w->dumpid = j;
		l = rdline(b, &line);
		if(l == nil)
			goto Rescue2;
		l[Blinelen(b)-1] = 0;
		/* convert 0xff in multiline tag back to \n */
		for(i = 0; l[i] != 0; i++)
			if((uchar)l[i] == 0xff)
				l[i] = '\n';
		r = bytetorune(l+5*12, &nr);
		ns = -1;
		for(n=0; n<nr; n++){
			if(r[n] == '/')
				ns = n;
			if(r[n] == ' ')
				break;
		}
		if(dumpid == 0)
			winsetname(w, r, n);
		for(; n<nr; n++)
			if(r[n] == '|')
				break;
		wincleartag(w);
		textinsert(&w->tag, w->tag.file->b.nc, r+n+1, nr-(n+1), TRUE);
		if(ndumped >= 0){
			/* simplest thing is to put it in a file and load that */
			sprint(buf, "/tmp/d%d.%.4sacme", getpid(), getuser());
			fd = create(buf, OWRITE, 0600);
			if(fd < 0){
				free(r);
				warning(nil, "can't create temp file: %r\n");
				goto Rescue2;
			}
			bout = emalloc(sizeof(Biobuf));
			Binit(bout, fd, OWRITE);
			for(n=0; n<ndumped; n++){
				rune = Bgetrune(b);
				if(rune == '\n')
					line++;
				if(rune == Beof){
					free(r);
					Bterm(bout);
					free(bout);
					close(fd);
					remove(buf);
					goto Rescue2;
				}
				Bputrune(bout, rune);
			}
			Bterm(bout);
			free(bout);
			textload(&w->body, 0, buf, 1);
			remove(buf);
			close(fd);
			w->body.file->mod = TRUE;
			for(n=0; n<w->body.file->ntext; n++)
				w->body.file->text[n]->w->dirty = TRUE;
			winsettag(w);
		}else if(dumpid==0 && r[ns+1]!='+' && r[ns+1]!='-')
			get(&w->body, nil, nil, FALSE, XXX, nil, 0);
		if(fontr){
			fontx(&w->body, nil, nil, 0, 0, fontr, nfontr);
			free(fontr);
		}
		free(r);
		if(q0>w->body.file->b.nc || q1>w->body.file->b.nc || q0>q1)
			q0 = q1 = 0;
		textshow(&w->body, q0, q1, 1);
		w->maxlines = min(w->body.fr.nlines, max(w->maxlines, w->body.fr.maxlines));
		xfidlog(w, "new");
Nextline:
		l = rdline(b, &line);
	}
	Bterm(b);
	fbuffree(buf);
	if(hidden){
		for(i=0; i<row->ncol; i++)
			if(row->col[i]->hidden)
				row->col[i]->savew = Dx(row->col[i]->r);
		rowlayout(row);
	}
	rowrehide();
	// nemo: keep a ColFor somewhere (see exec.c)
	if(row->ncol > 0 && !hascolfor())
		colforadd(row->col[0]);
	return TRUE;

Rescue2:
	warning(nil, "bad load file %s:%d\n", file, line);
	Bterm(b);
Rescue1:
	fbuffree(buf);
	return FALSE;
}

void
allwindows(void (*f)(Window*, void*), void *arg)
{
	int i, j;
	Column *c;

	for(i=0; i<nallcols(); i++){
		c = allcol(i);
		for(j=0; j<c->nw; j++)
			(*f)(c->w[j], arg);
	}
}

// nemo: hidden windows (see Hide in exec.c) are kept in a column
// that is not in row.col and lies off the screen to the right, so
// they keep working (and drawing, clipped away) but are not seen.
static Column	*stashcol;

static int
tagword(Rune *r, int nr, int i, int *jp)
{
	int j;

	while(i<nr && (r[i]==' ' || r[i]=='\t' || r[i]=='\n'))
		i++;
	for(j=i; j<nr && r[j]!=' ' && r[j]!='\t' && r[j]!='\n'; j++)
		;
	*jp = j;
	return i;
}

// nemo: a loaded row tag shows the commands of an old acme
// before Newcol: put those running now there instead, and make
// sure it has Hide and Show (after Size, if it is there).
void
rowfixtag(Row *row)
{
	static Rune Lnewcol[] = { 'N', 'e', 'w', 'c', 'o', 'l', 0 };
	static Rune Lsize[] = { 'S', 'i', 'z', 'e', 0 };
	static Rune Lhide[] = { 'H', 'i', 'd', 'e', 0 };
	static Rune Lshow[] = { 'S', 'h', 'o', 'w', 0 };
	static Rune Lhideshow[] = { ' ', 'H', 'i', 'd', 'e', ' ', 'S', 'h', 'o', 'w', 0 };
	static Rune Lhidesp[] = { 'H', 'i', 'd', 'e', ' ', 0 };
	Text *t;
	Rune *r;
	Command *c;
	int nr, i, j, newcol, size, hide, show;

	t = &row->tag;
	nr = t->file->b.nc;
	r = runemalloc(nr+1);
	bufread(&t->file->b, 0, r, nr);
	newcol = size = hide = show = -1;
	for(i=0; i<nr; i=j){
		i = tagword(r, nr, i, &j);
		if(i == j)
			break;
		if(newcol<0 && runeeq(r+i, j-i, Lnewcol, 6))
			newcol = i;
		if(size<0 && runeeq(r+i, j-i, Lsize, 4))
			size = j;
		if(hide<0 && runeeq(r+i, j-i, Lhide, 4))
			hide = i;
		if(show<0 && runeeq(r+i, j-i, Lshow, 4))
			show = i;
	}
	free(r);
	// from the end, so the positions found stay good
	if(show < 0){
		if(size < 0){
			size = nr;
			while(size>0 && (textreadc(t, size-1)==' ' || textreadc(t, size-1)=='\n'))
				size--;
		}
		textinsert(t, size, Lhideshow, 10, TRUE);
	}else if(hide < 0)
		textinsert(t, show, Lhidesp, 5, TRUE);
	if(newcol > 0)
		textdelete(t, 0, newcol, TRUE);
	for(c=command; c; c=c->next)
		textinsert(t, 0, c->name, c->nname, TRUE);
	textsetselect(t, 0, 0);
}

int
nallcols(void)
{
	return row.ncol + (stashcol != nil);
}

// columns 0 to nallcols()-1: row.col, then the hidden one
Column*
allcol(int i)
{
	if(i < row.ncol)
		return row.col[i];
	return stashcol;
}

int
ishidden(Window *w)
{
	return w->col != nil && w->col == stashcol;
}

// the column for hidden windows, made if needed
Column*
rowstash(void)
{
	Rectangle r;

	if(stashcol == nil){
		r = row.r;
		r.min.y = row.tag.fr.r.max.y+Border;
		r.min.x = screen->r.max.x + 1000;
		r.max.x = r.min.x + (row.ncol > 0 ? Dx(row.r)/row.ncol : Dx(row.r));
		stashcol = emalloc(sizeof(Column));
		colinit(stashcol, r);
		incref(&reffont.ref);
		stashcol->row = &row;
		stashcol->tag.row = &row;
	}
	return stashcol;
}
