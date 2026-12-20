// mutool run $PLAN9/lib/apdffind.js find file page text...
//	prints the number of the first page from page on (going
//	on from the first one after the last) that has text.
//	Prints nothing if none has it.
// mutool run $PLAN9/lib/apdffind.js draw file page dpi out.png text...
//	renders page at dpi to out.png, with text highlighted,
//	and prints the y (pixels) of the first match, if any.
// Searches ignore case. Used by apdf(1) (see macme(1)).
var mode = scriptArgs[0];
var doc = Document.openDocument(scriptArgs[1]);
var pg = parseInt(scriptArgs[2]) - 1;

function text(from) {
	return scriptArgs.slice(from).join(" ");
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

function draw(dpi, out, s) {
	var page, m, pix, dev, q, i, path, y;

	page = doc.loadPage(pg);
	m = Matrix.scale(dpi / 72, dpi / 72);
	pix = page.toPixmap(m, ColorSpace.DeviceRGB, false, true);
	q = s == "" ? [] : hits(page, s);
	if (q.length > 0) {
		dev = new DrawDevice(Matrix.identity, pix);
		y = -1;
		for (i = 0; i < q.length; i++) {
			path = new Path();
			path.moveTo(q[i][0], q[i][1]);
			path.lineTo(q[i][2], q[i][3]);
			path.lineTo(q[i][6], q[i][7]);
			path.lineTo(q[i][4], q[i][5]);
			path.closePath();
			dev.fillPath(path, false, m, ColorSpace.DeviceRGB,
				[1, 0.8, 0], 0.4);
			if (y < 0)
				y = Math.floor(q[i][1] * dpi / 72);
		}
		dev.close();
		print(y);
	}
	pix.saveAsPNG(out);
}

if (mode == "find")
	find(text(3));
else if (mode == "draw")
	draw(parseFloat(scriptArgs[3]), scriptArgs[4], text(5));
