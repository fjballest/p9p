// The text of PDF pages, for apdf(1) (see macme(1)).
// Pages count from 1; x, y and rectangles are in points
// (rectangles as x0 y0 x1 y1), from the top left of the page.
//
// mutool run $PLAN9/lib/apdftext.js find file page text...
//	prints the number of the first page from page on (going
//	on from the first one after the last) that has text,
//	or nothing if none has it.
// mutool run $PLAN9/lib/apdftext.js hits file page text...
//	prints the rectangles of text in page, one per line.
// mutool run $PLAN9/lib/apdftext.js select file page x y unit
//	prints the rectangles of the unit of text at x y, one per
//	line, then a line with -, then the text. The unit is word
//	(letters and digits), file (also ._-+/:@~#$, as in acme), line,
//	para (a block of text), or page (all of it).
// mutool run $PLAN9/lib/apdftext.js draw file page dpi out.png rect...
//	renders page at dpi to out.png, with the rectangles
//	highlighted.
// Searches ignore case.
var mode = scriptArgs[0];
var doc = Document.openDocument(scriptArgs[1]);
var pg = parseInt(scriptArgs[2]) - 1;

function args(from) {
	return scriptArgs.slice(from).join(" ");
}

function rect(r) {
	return [r[0], r[1], r[2], r[3]].map(function(v) {
		return Math.round(v * 10) / 10;
	}).join(" ");
}

// the bounding box of a quad (ul, ur, ll, lr)
function qbox(q) {
	return [Math.min(q[0], q[4]), Math.min(q[1], q[3]),
		Math.max(q[2], q[6]), Math.max(q[5], q[7])];
}

// the quads for the hits of s in page, as arrays of 8 numbers
// (older mutools give quads, newer ones a list of quads per hit)
function hits(page, s) {
	var r, q, i, j;

	r = page.search(s, 500);
	q = [];
	if (!r)
		return q;
	for (i = 0; i < r.length; i++) {
		if (typeof r[i][0] == "number")
			q.push(r[i]);
		else
			for (j = 0; j < r[i].length; j++)
				q.push(r[i][j]);
	}
	return q;
}

function find(s) {
	var n, i, p;

	n = doc.countPages();
	for (i = 0; i < n; i++) {
		p = (pg + i) % n;
		if (hits(doc.loadPage(p), s).length > 0) {
			print(p + 1);
			return;
		}
	}
}

function showhits(s) {
	var q, i;

	q = hits(doc.loadPage(pg), s);
	for (i = 0; i < q.length; i++)
		print(rect(qbox(q[i])));
}

// the page as blocks of lines of chars {c, box}
function blocks() {
	var b, blk, ln;

	b = [];
	doc.loadPage(pg).toStructuredText().walk({
		beginTextBlock: function(box) {
			blk = { box: box, lines: [] };
			b.push(blk);
		},
		beginLine: function(box) {
			ln = { box: box, chars: [] };
			blk.lines.push(ln);
		},
		onChar: function(c, o, font, size, q) {
			ln.chars.push({ c: c, box: qbox(q) });
		},
	});
	return b;
}

function inbox(r, x, y) {
	return r[0] <= x && x <= r[2] && r[1] <= y && y <= r[3];
}

function text(cs) {
	return cs.map(function(c) { return c.c; }).join("");
}

// the run of chars around i that match re
function run(cs, i, re) {
	var a, z;

	if (!re.test(cs[i].c))
		return [];
	for (a = i; a > 0 && re.test(cs[a - 1].c); a--)
		;
	for (z = i; z < cs.length - 1 && re.test(cs[z + 1].c); z++)
		;
	// a file name does not end in punctuation
	while (z > a && /[.:,]/.test(cs[z].c))
		z--;
	return cs.slice(a, z + 1);
}

function out(rs, t) {
	var i;

	for (i = 0; i < rs.length; i++)
		print(rect(rs[i]));
	print("-");
	print(t);
}

function lineout(lines) {
	out(lines.map(function(l) { return l.box; }),
		lines.map(function(l) { return text(l.chars); }).join("\n"));
}

function select(x, y, unit) {
	var b, i, j, k, l, cs, re, all;

	b = blocks();
	if (unit == "page") {
		all = [];
		for (i = 0; i < b.length; i++)
			all = all.concat(b[i].lines);
		lineout(all);
		return;
	}
	for (i = 0; i < b.length; i++)
	for (j = 0; j < b[i].lines.length; j++) {
		l = b[i].lines[j];
		if (!inbox(l.box, x, y))
			continue;
		if (unit == "para")
			return lineout(b[i].lines);
		if (unit == "line")
			return lineout([l]);
		re = /[A-Za-z0-9_\u00c0-\uffff]/;
		if (unit == "file")
			re = /[A-Za-z0-9_\u00c0-\uffff.\-+\/:@~#$]/;
		for (k = 0; k < l.chars.length; k++) {
			if (!inbox(l.chars[k].box, x, y))
				continue;
			cs = run(l.chars, k, re);
			if (cs.length == 0)
				return;
			return out([[cs[0].box[0], l.box[1],
				cs[cs.length - 1].box[2], l.box[3]]], text(cs));
		}
		return;
	}
}

function draw(dpi, file, rs) {
	var page, m, pix, dev, i, path, r;

	page = doc.loadPage(pg);
	m = Matrix.scale(dpi / 72, dpi / 72);
	pix = page.toPixmap(m, ColorSpace.DeviceRGB, false, true);
	if (rs.length >= 4) {
		dev = new DrawDevice(Matrix.identity, pix);
		for (i = 0; i + 3 < rs.length; i += 4) {
			r = rs.slice(i, i + 4).map(parseFloat);
			path = new Path();
			path.moveTo(r[0], r[1]);
			path.lineTo(r[2], r[1]);
			path.lineTo(r[2], r[3]);
			path.lineTo(r[0], r[3]);
			path.closePath();
			dev.fillPath(path, false, m, ColorSpace.DeviceRGB,
				[1, 0.8, 0], 0.4);
		}
		dev.close();
	}
	pix.saveAsPNG(file);
}

if (mode == "find")
	find(args(3));
else if (mode == "hits")
	showhits(args(3));
else if (mode == "select")
	select(parseFloat(scriptArgs[3]), parseFloat(scriptArgs[4]), scriptArgs[5]);
else if (mode == "draw")
	draw(parseFloat(scriptArgs[3]), scriptArgs[4], scriptArgs.slice(5));
