/* Copyright (c) 2006 Russ Cox */

#include <u.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <stdio.h>
#include <libc.h>
#include <draw.h>
#include <mouse.h>
#include <cursor.h>
#include <drawfcall.h>
#include <mux.h>

extern Mouse _drawmouse;
int chattydrawclient = 0;

static int	drawgettag(Mux *mux, void *vmsg);
static void*	drawrecv(Mux *mux);
static int	drawnbrecv(Mux *mux, void**);
static int	drawsend(Mux *mux, void *vmsg);
static int	drawsettag(Mux *mux, void *vmsg, uint tag);
static int canreadfd(int);
static char*	devdrawpath(char*);

int
_displayconnect(Display *d, char *label)
{
	int pid, p[2], fd, nbuf, n;
	char *wsysid, *ns, *addr, *id;
	uchar *buf;
	Wsysmsg w;

	fmtinstall('W', drawfcallfmt);
	fmtinstall('H', encodefmt);

	wsysid = getenv("wsysid");
	if(wsysid != nil) {
		// Connect to running devdraw service.
		// wsysid=devdrawname/id
		id = strchr(wsysid, '/');
		if(id == nil) {
			werrstr("invalid $wsysid");
			return -1;
		}
		*id++ = '\0';
		if((ns = getns()) == nil)
			return -1;
		addr = smprint("unix!%s/%s", ns, wsysid);
		free(ns);
		if(addr == nil)
			return -1;
		fd = dial(addr, 0, 0, 0);
		free(addr);
		if(fd < 0)
			return -1;
		nbuf = strlen(id) + 500;
		buf = malloc(nbuf);
		if(buf == nil) {
			close(fd);
			return -1;
		}
		memset(&w, 0, sizeof w);
		w.type = Tctxt;
		w.id = id;
		n = convW2M(&w, buf, nbuf);
		if(write(fd, buf, n) != n) {
			close(fd);
			werrstr("wsys short write: %r");
			return -1;
		}
		n = readwsysmsg(fd, buf, nbuf);
		if(n < 0) {
			close(fd);
			werrstr("wsys short read: %r");
			return -1;
		}
		if(convM2W(buf, n, &w) <= 0) {
			close(fd);
			werrstr("wsys decode error");
			return -1;
		}
		if(w.type != Rctxt) {
			close(fd);
			if(w.type == Rerror)
				werrstr("%s", w.error);
			else
				werrstr("wsys rpc phase error (%d)", w.type);
			return -1;
		}
		d->srvfd = fd;
		return 0;
	}

	if(pipe(p) < 0)
		return -1;
	if((pid=fork()) < 0){
		close(p[0]);
		close(p[1]);
		return -1;
	}
	if(pid == 0){
		char *devdraw;

		devdraw = getenv("DEVDRAW");
		if(devdraw == nil)
			devdraw = "devdraw";
		close(p[0]);
		dup(p[1], 0);
		dup(p[1], 1);
		/* execl("strace", "strace", "-o", "drawsrv.out", "drawsrv", nil); */
		/*
		 * The argv0 has no meaning to devdraw.
		 * Pass it along only so that the various
		 * devdraws in psu -a can be distinguished.
		 * The NOLIBTHREADDAEMONIZE keeps devdraw from
		 * forking before threadmain. OS X hates it when
		 * guis fork.
		 *
		 * If client didn't use ARGBEGIN, argv0 == nil.
		 * Can't send nil through because OS X expects
		 * argv[0] to be non-nil.  Also, OS X apparently
		 * expects argv[0] to be a valid executable name,
		 * so "(argv0)" is not okay.  Use "devdraw"
		 * instead.
		 */
		putenv("NOLIBTHREADDAEMONIZE", "1");
		devdraw = getenv("DEVDRAW");
		if(devdraw == nil)
			devdraw = devdrawpath(label);
		if(argv0 == nil)
			argv0 = devdraw;
		execl(devdraw, argv0, argv0, "(devdraw)", nil);
		sysfatal("exec devdraw: %r");
	}
	close(p[1]);
	d->srvfd = p[0];
	return 0;
}

// On macOS, run the copy of devdraw in $PLAN9/mac/Devdraw.app
// (see the devdraw mkfile), so that the Dock knows its icon: a
// devdraw without a bundle vanishes from the Dock and from
// command-tab when the Dock restarts.
// nemo: the Dock and command-tab name the app after the bundle,
// so with a label, run it from a bundle named after the label,
// made as needed in ~/Library/Caches/plan9.
#ifdef __APPLE__
static int
samefile(char *a, char *b)
{
	Dir *da, *db;
	int r;

	da = dirstat(a);
	db = dirstat(b);
	r = da && db && da->qid.path == db->qid.path && da->dev == db->dev;
	free(da);
	free(db);
	return r;
}

static void
mkdirs(char *d)
{
	char *p;

	for(p=d+1; *p; p++)
		if(*p == '/'){
			*p = 0;
			mkdir(d, 0755);
			*p = '/';
		}
	mkdir(d, 0755);
}

// write to a temporary file and rename it as to, so that
// others starting at the same time never see half of it
static int
putfile(char *to, char *s, int n, int mode)
{
	char tmp[1024];
	int fd;

	snprint(tmp, sizeof tmp, "%s.%d", to, getpid());
	if((fd = create(tmp, OWRITE, mode)) < 0)
		return -1;
	if(write(fd, s, n) != n || rename(tmp, to) < 0){
		close(fd);
		remove(tmp);
		return -1;
	}
	close(fd);
	return 0;
}

static char*
getfile(char *f, int *np)
{
	char *s;
	int fd, n;
	Dir *d;

	if((fd = open(f, OREAD)) < 0)
		return nil;
	s = nil;
	if((d = dirfstat(fd)) != nil && (s = mallocz(d->length+1, 1)) != nil){
		n = readn(fd, s, d->length);
		if(n < 0){
			free(s);
			s = nil;
		}
		*np = n;
	}
	free(d);
	close(fd);
	return s;
}

// s with the string for key set to v
static char*
setplistkey(char *s, char *key, char *v)
{
	char *k, *e, *t;

	if(s == nil || (k = strstr(s, key)) == nil)
		return s;
	if((k = strstr(k, "<string>")) == nil || (e = strstr(k, "</string>")) == nil)
		return s;
	k += strlen("<string>");
	t = smprint("%.*s%s%s", (int)(k-s), s, v, e);
	free(s);
	return t;
}

// Info.plist from the one in Devdraw.app, named name
static int
putplist(char *to, char *from, char *name)
{
	char *s, *id, *p;
	int n;

	if((id = smprint("com.lsub.devdraw.%s", name)) == nil)
		return -1;
	for(p=id; *p; p++)
		if(!isalnum((uchar)*p) && *p != '.')
			*p = '-';
	s = getfile(from, &n);
	s = setplistkey(s, "<key>CFBundleName</key>", name);
	s = setplistkey(s, "<key>CFBundleIdentifier</key>", id);
	free(id);
	n = s ? putfile(to, s, strlen(s), 0644) : -1;
	free(s);
	return n;
}

// the devdraw in a link to it or a copy of it
static int
putexe(char *to, char *dd)
{
	char tmp[1024], *s;
	int n;

	snprint(tmp, sizeof tmp, "%s.%d", to, getpid());
	if(link(dd, tmp) == 0){
		if(rename(tmp, to) == 0)
			return 0;
		remove(tmp);
		return -1;
	}
	if((s = getfile(dd, &n)) == nil)
		return -1;
	n = putfile(to, s, n, 0755);
	free(s);
	return n;
}

static char*
labelapp(char *dd, char *label)
{
	static char exe[1024];
	char app[1024], f[1024], g[1024], *home, *name, *p;

	home = getenv("HOME");
	if(label == nil || home == nil)
		return nil;
	if((p = strrchr(label, '/')) != nil)
		label = p+1;	// eg., argv0 as the label
	if(*label == 0)
		return nil;
	if((name = strdup(label)) == nil)
		return nil;
	for(p=name; *p; p++)
		if(strchr("/<>&", *p) != nil || (uchar)*p < ' ')
			*p = '_';
	snprint(app, sizeof app, "%s/Library/Caches/plan9/%s.app", home, name);
	snprint(exe, sizeof exe, "%s/Contents/MacOS/devdraw", app);
	if(samefile(exe, dd)){
		free(name);
		return exe;
	}
	snprint(f, sizeof f, "%s/Contents/MacOS", app);
	mkdirs(f);
	snprint(f, sizeof f, "%s/Contents/Resources", app);
	snprint(g, sizeof g, "%s/mac/Devdraw.app/Contents/Resources",
		get9root());
	symlink(g, f);
	snprint(f, sizeof f, "%s/Contents/Info.plist", app);
	snprint(g, sizeof g, "%s/mac/Devdraw.app/Contents/Info.plist",
		get9root());
	p = exe;
	if(putplist(f, g, name) < 0 || putexe(exe, dd) < 0)
		p = nil;
	free(name);
	return p;
}
#endif

static char*
devdrawpath(char *label)
{
#ifdef __APPLE__
	char *p, *l;

	p = smprint("%s/mac/Devdraw.app/Contents/MacOS/devdraw", get9root());
	if(p != nil && access(p, AEXEC) == 0){
		if((l = labelapp(p, label)) != nil)
			return l;
		return p;
	}
	free(p);
#endif
	USED(label);
	return "devdraw";
}

int
_displaymux(Display *d)
{
	if((d->mux = mallocz(sizeof(*d->mux), 1)) == nil)
		return -1;

	d->mux->mintag = 1;
	d->mux->maxtag = 255;
	d->mux->send = drawsend;
	d->mux->recv = drawrecv;
	d->mux->nbrecv = drawnbrecv;
	d->mux->gettag = drawgettag;
	d->mux->settag = drawsettag;
	d->mux->aux = d;
	muxinit(d->mux);

	return 0;
}

static int
drawsend(Mux *mux, void *vmsg)
{
	int n;
	uchar *msg;
	Display *d;

	msg = vmsg;
	GET(msg, n);
	d = mux->aux;
	return write(d->srvfd, msg, n);
}

static int
_drawrecv(Mux *mux, int canblock, void **vp)
{
	int n;
	uchar buf[4], *p;
	Display *d;

	d = mux->aux;
	*vp = nil;
	if(!canblock && !canreadfd(d->srvfd))
		return 0;
	if((n=readn(d->srvfd, buf, 4)) != 4)
		return 1;
	GET(buf, n);
	p = malloc(n);
	if(p == nil){
		fprint(2, "out of memory allocating %d in drawrecv\n", n);
		return 1;
	}
	memmove(p, buf, 4);
	if(readn(d->srvfd, p+4, n-4) != n-4){
		free(p);
		return 1;
	}
	*vp = p;
	return 1;
}

static void*
drawrecv(Mux *mux)
{
	void *p;
	_drawrecv(mux, 1, &p);
	return p;
}

static int
drawnbrecv(Mux *mux, void **vp)
{
	return _drawrecv(mux, 0, vp);
}

static int
drawgettag(Mux *mux, void *vmsg)
{
	uchar *msg;
	USED(mux);

	msg = vmsg;
	return msg[4];
}

static int
drawsettag(Mux *mux, void *vmsg, uint tag)
{
	uchar *msg;
	USED(mux);

	msg = vmsg;
	msg[4] = tag;
	return 0;
}

static int
displayrpc(Display *d, Wsysmsg *tx, Wsysmsg *rx, void **freep)
{
	int n, nn;
	void *tpkt, *rpkt;

	n = sizeW2M(tx);
	tpkt = malloc(n);
	if(freep)
		*freep = nil;
	if(tpkt == nil)
		return -1;
	tx->tag = 0;
	if(chattydrawclient)
		fprint(2, "<- %W\n", tx);
	nn = convW2M(tx, tpkt, n);
	if(nn != n){
		free(tpkt);
		werrstr("drawclient: sizeW2M convW2M mismatch");
		fprint(2, "%r\n");
		return -1;
	}
	/*
	 * This is the only point where we might reschedule.
	 * Muxrpc might need to acquire d->mux->lk, which could
	 * be held by some other proc (e.g., the one reading from
	 * the keyboard via Trdkbd messages).  If we need to wait
	 * for the lock, don't let other threads from this proc
	 * run.  This keeps up the appearance that writes to /dev/draw
	 * don't cause rescheduling.  If you *do* allow rescheduling
	 * here, then flushimage(display, 1) happening in two different
	 * threads in the same proc can cause a buffer of commands
	 * to be written out twice, leading to interesting results
	 * on the screen.
	 *
	 * Threadpin and threadunpin were added to the thread library
	 * to solve exactly this problem.  Be careful!  They are dangerous.
	 *
	 * _pin and _unpin are aliases for threadpin and threadunpin
	 * in a threaded program and are no-ops in unthreaded programs.
	 */
	_pin();
	rpkt = muxrpc(d->mux, tpkt);
	_unpin();
	free(tpkt);
	if(rpkt == nil){
		werrstr("muxrpc: %r");
		return -1;
	}
	GET((uchar*)rpkt, n);
	nn = convM2W(rpkt, n, rx);
	if(nn != n){
		free(rpkt);
		werrstr("drawclient: convM2W packet size mismatch %d %d %.*H", n, nn, n, rpkt);
		fprint(2, "%r\n");
		return -1;
	}
	if(chattydrawclient)
		fprint(2, "-> %W\n", rx);
	if(rx->type == Rerror){
		werrstr("%s", rx->error);
		free(rpkt);
		return -1;
	}
	if(rx->type != tx->type+1){
		werrstr("packet type mismatch -- tx %d rx %d",
			tx->type, rx->type);
		free(rpkt);
		return -1;
	}
	if(freep)
		*freep = rpkt;
	else
		free(rpkt);
	return 0;
}

int
_displayinit(Display *d, char *label, char *winsize)
{
	Wsysmsg tx, rx;

	tx.type = Tinit;
	tx.label = label;
	tx.winsize = winsize;
	return displayrpc(d, &tx, &rx, nil);
}

int
_displayrdmouse(Display *d, Mouse *m, int *resized)
{
	Wsysmsg tx, rx;

	tx.type = Trdmouse;
	if(displayrpc(d, &tx, &rx, nil) < 0)
		return -1;
	_drawmouse = rx.mouse;
	*m = rx.mouse;
	*resized = rx.resized;
	return 0;
}

int
_displayrdkbd(Display *d, Rune *r)
{
	Wsysmsg tx, rx;

	tx.type = Trdkbd4;
	if(displayrpc(d, &tx, &rx, nil) < 0)
		return -1;
	*r = rx.rune;
	return 0;
}

int
_displaymoveto(Display *d, Point p)
{
	Wsysmsg tx, rx;

	tx.type = Tmoveto;
	tx.mouse.xy = p;
	if(displayrpc(d, &tx, &rx, nil) < 0)
		return -1;
	_drawmouse.xy = p;
	return flushimage(d, 1);
}

int
_displaycursor(Display *d, Cursor *c, Cursor2 *c2)
{
	Wsysmsg tx, rx;

	tx.type = Tcursor2;
	if(c == nil){
		memset(&tx.cursor, 0, sizeof tx.cursor);
		memset(&tx.cursor2, 0, sizeof tx.cursor2);
		tx.arrowcursor = 1;
	}else{
		tx.arrowcursor = 0;
		tx.cursor = *c;
		if(c2 != nil)
			tx.cursor2 = *c2;
		else
			scalecursor(&tx.cursor2, c);
	}
	return displayrpc(d, &tx, &rx, nil);
}

int
_displaybouncemouse(Display *d, Mouse *m)
{
	Wsysmsg tx, rx;

	tx.type = Tbouncemouse;
	tx.mouse = *m;
	return displayrpc(d, &tx, &rx, nil);
}

int
_displaylabel(Display *d, char *label)
{
	Wsysmsg tx, rx;

	tx.type = Tlabel;
	tx.label = label;
	return displayrpc(d, &tx, &rx, nil);
}

char*
_displayrdsnarf(Display *d)
{
	void *p;
	char *s;
	Wsysmsg tx, rx;

	tx.type = Trdsnarf;
	if(displayrpc(d, &tx, &rx, &p) < 0)
		return nil;
	s = strdup(rx.snarf);
	free(p);
	return s;
}

int
_displaywrsnarf(Display *d, char *snarf)
{
	Wsysmsg tx, rx;

	tx.type = Twrsnarf;
	tx.snarf = snarf;
	return displayrpc(d, &tx, &rx, nil);
}

int
_displayrddraw(Display *d, void *v, int n)
{
	void *p;
	Wsysmsg tx, rx;

	tx.type = Trddraw;
	tx.count = n;
	if(displayrpc(d, &tx, &rx, &p) < 0)
		return -1;
	memmove(v, rx.data, rx.count);
	free(p);
	return rx.count;
}

int
_displaywrdraw(Display *d, void *v, int n)
{
	Wsysmsg tx, rx;

	tx.type = Twrdraw;
	tx.count = n;
	tx.data = v;
	if(displayrpc(d, &tx, &rx, nil) < 0)
		return -1;
	return rx.count;
}

int
_displaytop(Display *d)
{
	Wsysmsg tx, rx;

	tx.type = Ttop;
	return displayrpc(d, &tx, &rx, nil);
}

int
_displayresize(Display *d, Rectangle r)
{
	Wsysmsg tx, rx;

	tx.type = Tresize;
	tx.rect = r;
	return displayrpc(d, &tx, &rx, nil);
}

static int
canreadfd(int fd)
{
	fd_set rs, ws, xs;
	struct timeval tv;

	FD_ZERO(&rs);
	FD_ZERO(&ws);
	FD_ZERO(&xs);
	FD_SET(fd, &rs);
	FD_SET(fd, &xs);
	tv.tv_sec = 0;
	tv.tv_usec = 0;
	if(select(fd+1, &rs, &ws, &xs, &tv) < 0)
		return 0;
	if(FD_ISSET(fd, &rs) || FD_ISSET(fd, &xs))
		return 1;
	return 0;
}
