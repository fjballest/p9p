// mutool run $PLAN9/lib/apdftoc.js file
// prints the outline (table of contents) of file as lines
// "page<tab>title", the title indented with a tab per level.
// Used by apdf(1) (see macme(1)).
var doc = Document.openDocument(scriptArgs[0]);

function page(it) {
	var p = it.page;
	if (p === undefined && it.uri) {
		p = doc.resolveLink(it.uri);
		if (typeof p == "object" && p != null)
			p = p.page !== undefined ? p.page : p[1];
	}
	if (typeof p != "number" || p < 0)
		return "?";
	return p + 1;
}

function walk(items, indent) {
	if (!items)
		return;
	for (var i = 0; i < items.length; i++) {
		var it = items[i];
		print(page(it) + "\t" + indent + (it.title || "").replace(/[\r\n\t]+/g, " "));
		walk(it.down, indent + "\t");
	}
}

walk(doc.loadOutline(), "");
