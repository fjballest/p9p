# asymtags.awk - render the tree of asym tags (see asym(1)).
# Input: the open keys (file openf), then the tags as
# line, kind, name, scope, file, separated by tabs.
# Output: the window body; keys go to keysf, one per body
# line, as "key addr kids" (kids is 1 or 0). With all=1, it prints just the keys
# of nodes with children.
# Nodes are dirs (key D:dir), files (F:file) and symbols
# (file:line:name), under the root (key "").
BEGIN {
	FS = "\t"
}
FILENAME == openf {
	open[$0] = 1
	next
}
{
	n++
	L[n] = $1
	K[n] = $2
	N[n] = $3
	S[n] = $4
	F[n] = $5
	if(!($5 in fseen)){
		fseen[$5] = 1
		files[++nf] = $5
	}
	sep = index($4, "::") ? "::" : "."
	full = $4 == "" ? $3 : $4 sep $3
	if(!(($5, full) in byname))
		byname[$5, full] = n
}
function add(p, k, l, a){
	nk[p]++
	kid[p, nk[p]] = k
	lab[k] = l
	adr[k] = a
}
# the node for dir d (and those for its parents), made if new
function dir(d,    p, b){
	if(d == "" || d == ".")
		return ""
	if(!(("D:" d) in lab)){
		p = d
		sub(/\/?[^\/]*$/, "", p)
		b = d
		sub(/.*\//, "", b)
		add(dir(p), "D:" d, "dir " b "/", d)
	}
	return "D:" d
}
function show(p, d,    i, k, t, j){
	for(i = 1; i <= nk[p]; i++){
		k = kid[p, i]
		if(all){
			if(nk[k] > 0)
				print k
		}else{
			t = ""
			for(j = 0; j < d; j++)
				t = t "\t"
			if(nk[k] == 0)
				t = t "  "
			else if(k in open)
				t = t "▾ "
			else
				t = t "▸ "
			print t lab[k]
			print k " " adr[k] " " (nk[k] > 0) >keysf
		}
		if(nk[k] > 0 && (all || k in open))
			show(k, d+1)
	}
}
END {
	# files, sorted, under their dirs
	for(i = 2; i <= nf; i++)
		for(j = i; j > 1 && files[j-1] > files[j]; j--){
			t = files[j]
			files[j] = files[j-1]
			files[j-1] = t
		}
	for(i = 1; i <= nf; i++){
		d = files[i]
		sub(/\/?[^\/]*$/, "", d)
		b = files[i]
		sub(/.*\//, "", b)
		add(dir(d), "F:" files[i], "file " b, files[i])
	}
	# symbols, under their class (scope) or file
	for(i = 1; i <= n; i++){
		p = "F:" F[i]
		if(S[i] != "" && ((F[i], S[i]) in byname)){
			c = byname[F[i], S[i]]
			p = F[c] ":" L[c] ":" N[c]
		}
		add(p, F[i] ":" L[i] ":" N[i], K[i] " " N[i], F[i] ":" L[i])
	}
	show("", 0)
}
